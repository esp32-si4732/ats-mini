#include "Common.h"
#include "Themes.h"
#include "Utils.h"
#include "Menu.h"
#include "Draw.h"
#include "TimeSignals.h"
#include "TimeMap.h"
#include "TimeScreens.h"

#include <esp_timer.h>
#include <math.h>
#include <time.h>

#define MAP_TOP          23     // Map vertical offset
#define WEAK_SNR         15     // A weaker signal cannot be decoded
#define RIPPLE_INTERVAL  100000 // Time between two steps of the ripples (us)
#define SECOND_US        1000000

// Seconds [from, to) of the minute that carry one part of the time
struct TimeField
{
  uint8_t from, to;
  const char *name;
};

struct TimeStation
{
  const char *name;
  const char *country;
  const char *place;
  const char *khz;
  float longitude, latitude;
  uint8_t rows;             // Codes sent side by side
  uint8_t highest;          // Highest value of a second
  TimeField fields[6];
};

// Indexed by TimeStationId
static const TimeStation stations[TIME_STATIONS] =
{
  { "MSF",    "UK",      "Anthorn",      "60",     -3.3, 54.9, 2, 1, {{17, 25, "Year"}, {25, 30, "Mon"}, {30, 36, "Day"}, {39, 45, "Hour"}, {45, 52, "Min"}} },
  { "ALS162", "France",  "Allouis",      "162",     2.2, 47.2, 1, 1, {{21, 28, "Min"}, {29, 35, "Hour"}, {36, 42, "Day"}, {45, 50, "Mon"}, {50, 58, "Year"}} },
  { "DCF77",  "Germany", "Mainflingen",  "77.5",    9.0, 50.0, 1, 1, {{21, 28, "Min"}, {29, 35, "Hour"}, {36, 42, "Day"}, {45, 50, "Mon"}, {50, 58, "Year"}} },
  { "RBU",    "Russia",  "Taldom",       "66.67",  37.7, 56.7, 2, 1, {{25, 33, "Year"}, {33, 38, "Mon"}, {41, 47, "Day"}, {47, 53, "Hour"}, {53, 60, "Min"}} },
  { "WWVB",   "USA",     "Fort Collins", "60",   -105.0, 40.7, 1, 1, {{1, 9, "Min"}, {12, 19, "Hour"}, {22, 34, "Day"}, {45, 54, "Year"}} },
  { "JJY",    "Japan",   "Fukushima",    "40",    140.8, 37.4, 1, 1, {{1, 9, "Min"}, {12, 19, "Hour"}, {22, 34, "Day"}, {41, 49, "Year"}} },
  { "JJY",    "Japan",   "Kyushu",       "60",    130.2, 33.5, 1, 1, {{1, 9, "Min"}, {12, 19, "Hour"}, {22, 34, "Day"}, {41, 49, "Year"}} },
  { "BPC",    "China",   "Shangqiu",     "68.5",  115.8, 34.5, 1, 3, {{3, 8, "Time"}, {11, 19, "Date"}, {23, 28, "Time"}, {31, 39, "Date"}, {43, 48, "Time"}, {51, 59, "Date"}} },
};

// JJY sends its outages instead of the year at 15 and 45 minutes past the hour
static const TimeField outageFields[6] = {{1, 9, "Min"}, {12, 19, "Hour"}, {22, 34, "Day"}, {50, 56, "Outage"}};

// What the knob can select: the stations by their TimeStationId, and these
#define ITEM_BACK    TIME_STATIONS
#define ITEM_BUTTON  (TIME_STATIONS + 1)       // Opens the list from the map and the map from the list
#define ITEM_MOST    (TIME_STATIONS + 2)

enum View : uint8_t { VIEW_MAP, VIEW_LIST, VIEW_STATION };

struct MapDot
{
  uint8_t item;
  int16_t x, y;
  float longitude;
};

static bool isOpen = false;
static View view;
static View stationFrom;               // Where the station's page leads back to
static uint8_t selected;               // ITEM_*, on a station's page that station
static bool setClockSelected;          // On that page, otherwise the way back
static int64_t receivedAt[TIME_STATIONS]; // When the station's time came in, 0 before that

//
// Station data
//

static inline const TimeReport &getReport(uint8_t item)
{
  return timeSignalsReport((TimeStationId)item);
}

static inline bool isWeak(const TimeReport &report)
{
  return !report.heard || report.snr < WEAK_SNR;
}

static time_t stationTime(const TimeReport &report)
{
  return report.utc + (esp_timer_get_time() - report.markUs) / SECOND_US;
}

// Current UTC from a station, or from the radio's clock before one is received
static bool currentTime(time_t *now)
{
  for(int i = 0; i < TIME_STATIONS; i++)
  {
    const TimeReport &report = getReport(i);
    if(!report.valid) continue;
    *now = stationTime(report);
    return true;
  }
  *now = time(NULL);
  return clockGetDate(NULL, NULL, NULL, NULL);
}

static void formatTime(char (&text)[40], const char *format, time_t t)
{
  struct tm tm;
  gmtime_r(&t, &tm);
  snprintf(text, sizeof(text), format, tm.tm_hour, tm.tm_min, tm.tm_sec);
}

// Station time in the radio's local time
static void formatLocalTime(char (&text)[40], const TimeReport &report)
{
  if(report.valid)
    formatTime(text, "%02d:%02d", stationTime(report) + getCurrentUTCOffset() * 15 * 60);
  else
    strlcpy(text, "--:--", sizeof(text));
}

// JJY's announced outage: when it starts, and how long it lasts if asked for.
// The announcement is kept, so an outage can be told from a weak signal.
static bool formatOutage(char (&text)[40], uint8_t item, bool duration)
{
  static const char *const starts[] = { "within 7 days", "in 3-6 days", "within 2 days", "within 24 h", "within 12 h", "within 2 h" };
  static const char *const days[] = { "", ", for <2 days", ", for 2-6 days", ", for 7+ days" };
  static const char *const daytimes[] = { ", in daytime", ", <2 daytimes", ", 2-6 daytimes", ", 7+ daytimes" };

  if(item != TIME_JJY40 && item != TIME_JJY60) return false;
  const TimeReport &report = getReport(item);
  if(report.outageStart < 1 || report.outageStart > (int)ITEM_COUNT(starts)) return false;

  if(isWeak(report))
    strlcpy(text, "Planned outage", sizeof(text));
  else
    snprintf(text, sizeof(text), "Off %s%s", starts[report.outageStart - 1],
             !duration || report.outageDays < 0 || report.outageDays >= (int)ITEM_COUNT(days) ? "" :
             report.outageDaytime ? daytimes[report.outageDays] : days[report.outageDays]);
  return true;
}

// What a station sends besides the time. Return true for news.
static bool formatExtra(char (&text)[40], TimeStationId id, const TimeReport &report)
{
  text[0] = '\0';

  // European clocks change at 01:00 UTC
  if(report.change && (id == TIME_MSF || id == TIME_ALS162 || id == TIME_DCF77))
  {
    snprintf(text, sizeof(text), "Clock %+d h at %02d:00", report.change, 1 + report.localMinutes / 60);
    return true;
  }

  switch(id)
  {
    case TIME_ALS162:
      strlcpy(text, report.holiday ? "Holiday today" : report.holidayNext ? "Holiday tomorrow" : "No holiday", sizeof(text));
      return report.holiday || report.holidayNext;
    case TIME_DCF77:
      strlcpy(text, report.fault ? "Transmitter fault" : "Transmitter OK", sizeof(text));
      return report.fault;
    case TIME_MSF:
      if(report.ut1Valid) snprintf(text, sizeof(text), "UT1 %+.1f s", report.ut1Hundredths / 100.0f);
      break;
    case TIME_RBU:
      if(report.ut1Valid) snprintf(text, sizeof(text), "UT1 %+.2f s", report.ut1Hundredths / 100.0f);
      break;
    case TIME_WWVB:
      strlcpy(text, report.summer ? "US summer time" : "US winter time", sizeof(text));
      break;
    case TIME_JJY40:
    case TIME_JJY60:
      strlcpy(text, "No outage planned", sizeof(text));
      break;
    default:
      break;
  }
  return false;
}

//
// Order of the stations
//

// Every station's dot on the map, from west to east
static void getDots(MapDot (&dots)[TIME_STATIONS])
{
  for(int item = 0; item < TIME_STATIONS; item++)
  {
    const TimeStation &station = stations[item];
    MapDot dot;
    dot.item = item;
    dot.longitude = station.longitude;
    dot.x = (station.longitude - TIME_MAP_WEST) * TIME_MAP_X_SCALE;
    dot.y = MAP_TOP + (int)((TIME_MAP_NORTH - station.latitude) * TIME_MAP_Y_SCALE);

    int i = item;
    for(; i && dots[i - 1].longitude > dot.longitude; i--) dots[i] = dots[i - 1];
    dots[i] = dot;
  }
}

// Everything the knob goes over on the map or the list
static void getItems(uint8_t (&items)[ITEM_MOST])
{
  MapDot dots[TIME_STATIONS];
  getDots(dots);
  items[0] = ITEM_BACK;
  for(int i = 0; i < TIME_STATIONS; i++) items[i + 1] = dots[i].item;
  items[TIME_STATIONS + 1] = ITEM_BUTTON;
}

//
// Drawing
//

static void drawText(const char *text, int x, int y, uint16_t color, const lgfx::IFont *font = FONT_SMALL, lgfx::textdatum_t datum = TL_DATUM)
{
  spr.setTextDatum(datum);
  spr.setTextColor(color);
  spr.drawString(text, x, y, font);
}

static void drawButton(const char *text, int x, int y, int width, bool highlight, uint16_t border)
{
  if(highlight)
    spr.fillRoundRect(x, y, width, 17, 3, TH.menu_hl_bg);
  else
    spr.drawRoundRect(x, y, width, 17, 3, border);
  drawText(text, x + width / 2, y + 1, highlight ? TH.menu_hl_text : TH.text, FONT_SMALL, TC_DATUM);
}

// The title leads back
static void drawTitle(const char *text, bool highlight)
{
  const uint16_t color = highlight ? TH.menu_hl_text : TH.text_muted;
  if(highlight) spr.fillRoundRect(2, 0, spr.textWidth(text, FONT_SMALL) + 20, 17, 2, TH.menu_hl_bg);
  spr.fillTriangle(6, 8, 11, 3, 11, 13, color);
  drawText(text, 16, 0, color);
}

// Signal bars, one to four; a single one is grey, too weak to decode
static void drawSignal(const TimeReport &report, int x, int y, int width, int height, uint16_t color, uint16_t empty)
{
  const int bars = !report.heard ? 0 : isWeak(report) ? 1 : report.snr < 29 ? 2 : report.snr < 37 ? 3 : 4;
  if(bars == 1) color = TH.scan_grid;

  for(int i = 0; i < 4; i++)
  {
    const int bar = height * (i + 1) / 4;
    spr.fillRect(x + i * (width + 1), y + height - bar, width, bar, i < bars ? color : empty);
  }
}

// Progress of the first whole minute, the same one for every station
static void drawProgress()
{
  int progress = 0;
  for(int i = 0; i < TIME_STATIONS; i++)
  {
    const TimeReport &report = getReport(i);
    if(report.valid) return;
    if(report.second > progress && report.code[0] != 255) progress = report.second;
  }
  spr.fillRect(6, 19, 308, 3, TH.smeter_bar_empty);
  spr.fillRect(6, 19, 308 * progress / 60, 3, TH.text);
}

// Land with day and night, inside the clipping rectangle
static void drawLand()
{
  const int turn = lroundf(360 * TIME_MAP_X_SCALE); // Pixels around the Earth
  const uint16_t dayColor = TH.scan_grid, nightColor = TH.smeter_bar_empty;
  const float rad = (float)M_PI / 180;
  float noon = 0, tanDeclination = 0;
  time_t now;
  const bool known = currentTime(&now);

  if(known)
  {
    struct tm tm;
    gmtime_r(&now, &tm);
    // Longitude under the sun, and its latitude
    noon = 180 - (tm.tm_hour * 60 + tm.tm_min) / 4.0f;
    tanDeclination = tanf(-23.44f * rad * cosf(2 * (float)M_PI / 365 * (tm.tm_yday + 10)));
  }

  int32_t left, top, width, height;
  spr.getClipRect(&left, &top, &width, &height);
  const int right = min<int>(left + width, TIME_MAP_WIDTH);
  const int bottom = min<int>(top + height, MAP_TOP + TIME_MAP_HEIGHT);

  for(int y = max<int>(top, MAP_TOP); y < bottom; y++)
  {
    // Half the length of the day at this latitude, as an angle
    const float latitude = TIME_MAP_NORTH - (y - MAP_TOP) / TIME_MAP_Y_SCALE;
    const float half = known ? acosf(constrain(-tanf(latitude * rad) * tanDeclination, -1.0f, 1.0f)) / rad : 0;
    const int length = lroundf(2 * half * TIME_MAP_X_SCALE);
    int sinceDawn = left - (int)lroundf((noon - half - TIME_MAP_WEST) * TIME_MAP_X_SCALE);
    sinceDawn = (sinceDawn % turn + turn) % turn;

    const uint8_t *land = timeMapLand[y - MAP_TOP];
    int start = left, kind = 0; // 0: sea, 1: night, 2: day
    for(int x = left; x <= right; x++)
    {
      // Skip eight pixels at once while nothing changes
      if(x % 8 == 0 && x + 8 <= right && sinceDawn + 8 < turn)
      {
        const uint8_t bits = land[x / 8];
        if(bits ? bits == 0xFF && kind == 1 + (sinceDawn < length) && kind == 1 + (sinceDawn + 7 < length) : !kind)
        {
          x += 7;
          sinceDawn += 8;
          continue;
        }
      }

      const int next = x < right && (land[x / 8] >> (7 - x % 8) & 1) ? 1 + (sinceDawn < length) : 0;
      if(next != kind)
      {
        if(kind) spr.drawFastHLine(start, y, x - start, kind == 2 ? dayColor : nightColor);
        start = x;
        kind = next;
      }
      if(++sinceDawn == turn) sinceDawn = 0;
    }
  }
}

static void drawDots(const MapDot (&dots)[TIME_STATIONS])
{
  for(int i = 0; i < TIME_STATIONS; i++)
  {
    if(dots[i].item == selected) continue;
    spr.fillCircle(dots[i].x, dots[i].y, 4, TH.bg);
    spr.fillCircle(dots[i].x, dots[i].y, 3, getReport(dots[i].item).valid ? TH.text : TH.scan_grid);
  }

  // The selected station is on top of its neighbours
  for(int i = 0; i < TIME_STATIONS; i++)
  {
    if(dots[i].item != selected) continue;
    spr.fillCircle(dots[i].x, dots[i].y, 8, TH.bg);
    spr.fillCircle(dots[i].x, dots[i].y, 7, TH.text);
    spr.fillCircle(dots[i].x, dots[i].y, 5, TH.menu_hl_bg);
  }
}

// Mix two RGB565 colors, alpha is 0 to 32
static uint16_t mixColors(uint16_t from, uint16_t to, uint32_t alpha)
{
  const uint32_t mask = 0x07E0F81F;
  const uint32_t a = (from | (uint32_t)from << 16) & mask;
  const uint32_t b = (to | (uint32_t)to << 16) & mask;
  const uint32_t mix = ((a * (32 - alpha) + b * alpha) >> 5) & mask;
  return mix | mix >> 16;
}

// A ripple a second around a station, and a larger one when its time comes in.
// Return its radius, 0 when there is none now.
static int getRipple(uint8_t item, int64_t now, uint32_t *alpha)
{
  const TimeReport &report = getReport(item);
  const bool large = receivedAt[item] && now - receivedAt[item] < SECOND_US;
  if(!large && (!report.heard || !report.markUs)) return 0;

  const int tenths = (now - (large ? receivedAt[item] : report.markUs)) % SECOND_US / RIPPLE_INTERVAL;
  const int end = large ? 10 : 6;
  if(tenths >= end) return 0;

  *alpha = 32 - 26 * tenths / end;
  return 6 + (large ? 24 : 9) * tenths / end;
}

static void drawRipples(const MapDot (&dots)[TIME_STATIONS], int64_t now)
{
  for(int i = 0; i < TIME_STATIONS; i++)
  {
    uint32_t alpha;
    const int radius = getRipple(dots[i].item, now, &alpha);
    if(!radius) continue;

    const int x = dots[i].x, y = dots[i].y;
    const int inner = radius * (radius - 1), outer = radius * (radius + 1);
    for(int dy = -radius; dy <= radius; dy++)
    {
      if(y + dy < MAP_TOP || y + dy >= MAP_TOP + TIME_MAP_HEIGHT) continue;
      for(int dx = -radius; dx <= radius; dx++)
      {
        const int square = dx * dx + dy * dy;
        if(square <= inner || square > outer) continue;
        spr.drawPixel(x + dx, y + dy, mixColors(spr.readPixel(x + dx, y + dy), TH.text, alpha));
      }
    }
  }
}

// Radius of each station's ripple as last drawn
static uint8_t rippleRadius[TIME_STATIONS];

// Redraw only the part of the map where ripples are or were
static void animateRipples(int64_t now)
{
  MapDot dots[TIME_STATIONS];
  getDots(dots);
  int left = TIME_MAP_WIDTH, top = MAP_TOP + TIME_MAP_HEIGHT, right = 0, bottom = MAP_TOP;

  for(int i = 0; i < TIME_STATIONS; i++)
  {
    uint32_t alpha;
    const int radius = getRipple(dots[i].item, now, &alpha);
    const int reach = max(radius, (int)rippleRadius[dots[i].item]);
    rippleRadius[dots[i].item] = radius;
    if(!reach) continue;

    left   = min(left, max(dots[i].x - reach, 0));
    top    = min(top, max(dots[i].y - reach, MAP_TOP));
    right  = max(right, min(dots[i].x + reach + 1, TIME_MAP_WIDTH));
    bottom = max(bottom, min(dots[i].y + reach + 1, MAP_TOP + TIME_MAP_HEIGHT));
  }
  if(left >= right) return;

  spr.setClipRect(left, top, right - left, bottom - top);
  spr.fillRect(left, top, right - left, bottom - top, TH.bg);
  drawLand();
  drawDots(dots);
  drawRipples(dots, now);
  spr.clearClipRect();

  tft.setClipRect(left, top, right - left, bottom - top);
  spr.pushSprite(0, 0);
  tft.clearClipRect();
}

static void drawMap()
{
  MapDot dots[TIME_STATIONS];
  getDots(dots);
  const int64_t now = esp_timer_get_time();
  drawLand();
  drawDots(dots);
  drawRipples(dots, now);
  for(int i = 0; i < TIME_STATIONS; i++)
  {
    uint32_t alpha;
    rippleRadius[dots[i].item] = getRipple(dots[i].item, now, &alpha);
  }

  if(selected >= TIME_STATIONS) return;

  const TimeStation &station = stations[selected];
  const TimeReport &report = getReport(selected);
  char text[40];
  formatLocalTime(text, report);
  drawText(text, 8, 139, report.valid ? TH.text : TH.scan_grid, FONT_LARGE);
  snprintf(text, sizeof(text), "%s, %s", station.name, station.country);
  drawText(text, 92, 135, TH.text);
  const bool outage = formatOutage(text, selected, false);
  if(!outage) snprintf(text, sizeof(text), "%s, %s kHz", station.place, station.khz);
  drawText(text, 92, 152, outage ? TH.text : TH.text_muted);
  drawSignal(report, 280, 141, 7, 24, TH.text, TH.smeter_bar_empty);
}

// Four stations in a row
static void drawList()
{
  MapDot dots[TIME_STATIONS];
  getDots(dots);
  for(int i = 0; i < TIME_STATIONS; i++)
  {
    const uint8_t item = dots[i].item;
    const TimeStation &station = stations[item];
    const TimeReport &report = getReport(item);
    const bool highlight = item == selected, weak = isWeak(report);
    const int x = 6 + i % 4 * 79, y = 27 + i / 4 * 73;
    char text[40];

    formatLocalTime(text, report);
    drawText(text, x, y, report.valid ? TH.text : TH.scan_grid, FONT_LARGE);
    if(highlight) spr.fillRoundRect(x - 4, y + 29, 77, 36, 3, TH.menu_hl_bg);
    drawText(station.name, x, y + 30, highlight ? TH.menu_hl_text : weak ? TH.scan_grid : TH.text);
    drawText(station.place, x, y + 47, highlight ? TH.menu_hl_text : weak ? TH.scan_grid : TH.text_muted);
    drawSignal(report, x + 52, y + 32, 3, 12, highlight ? TH.menu_hl_text : TH.text, highlight ? TH.menu_hl_bg : TH.smeter_bar_empty);
  }
}

static void drawOverview()
{
  char text[40];

  drawTitle("Time Signals", selected == ITEM_BACK);
  drawButton(view == VIEW_LIST ? "Map" : "List", 108, 0, 44, selected == ITEM_BUTTON, TH.scan_grid);

  // The radio's own clock, grey until it is set from a station
  if(clockAvailable())
    formatTime(text, "%02d:%02d:%02d", time(NULL) + getCurrentUTCOffset() * 15 * 60);
  else
    strlcpy(text, "--:--:--", sizeof(text));
  drawText(text, 220, 0, clockFromStation() ? TH.text : TH.scan_grid, FONT_SMALL, TR_DATUM);

  drawProgress();
  if(view == VIEW_MAP) drawMap(); else drawList();
}

// The code of the present minute, a bar a second: tall for a 1, half for a
// marker, with its parts named below
static void drawCode(const TimeStation &station, const TimeField (&fields)[6], const TimeReport &report)
{
  const int left = 10;

  for(int row = 0; row < station.rows; row++)
  {
    const int base = station.rows > 1 && !row ? 118 : 142;
    const int tall = station.rows > 1 ? 20 : 44;

    for(int i = 0; i < 60; i++)
    {
      const int x = left + i * 5;
      const uint8_t value = report.code[i];
      if(i > report.second)
      {
        spr.fillRect(x, base - 1, 4, 1, TH.smeter_bar_empty);
        continue;
      }
      if(value == 255 && i != report.second) continue;

      int height = 3;
      if(station.highest > 1) height = value != 255 && value ? tall * min(value, station.highest) / station.highest : 3;
      else if(value == 2 && (station.rows == 1 || !i)) height = row ? 3 : tall / 2;
      else if(value != 255 && (value >> row & 1)) height = tall;

      bool named = false;
      for(const TimeField &field : fields) named |= i >= field.from && i < field.to;
      spr.fillRect(x, base - height, 4, height, i == report.second ? TH.scale_pointer : named ? TH.text : TH.scan_grid);
    }
  }

  for(const TimeField &field : fields)
    if(field.name) drawText(field.name, left + (field.from + field.to) * 5 / 2, 148, TH.text_muted, FONT_SMALL, TC_DATUM);
}

static void drawStation()
{
  const TimeStation &station = stations[selected];
  const TimeReport &report = getReport(selected);
  char text[40];

  snprintf(text, sizeof(text), "%s, %s, %s", station.name, station.place, station.country);
  drawTitle(text, !setClockSelected);

  // The time as the station sends it
  const time_t t = report.valid ? stationTime(report) + report.localMinutes * 60 : 0;
  if(report.valid)
    formatTime(text, "%02d:%02d", t);
  else
    strlcpy(text, "--:--", sizeof(text));
  drawText(text, 6, 24, report.valid ? TH.freq_text : TH.scan_grid, FONT_DIGITS);

  drawSignal(report, 168, 28, 7, 28, TH.text, TH.smeter_bar_empty);
  if(report.heard)
    snprintf(text, sizeof(text), "%d dB", report.snr);
  else
    strlcpy(text, "-- dB", sizeof(text));
  drawText(text, 184, 60, TH.text_muted, FONT_SMALL, TC_DATUM);
  snprintf(text, sizeof(text), "%s kHz", station.khz);
  drawText(text, 312, 27, TH.text_muted, FONT_SMALL, TR_DATUM);

  const bool outage = formatOutage(text, selected, true);
  if(outage) drawText(text, report.valid ? 102 : 8, 76, TH.text);

  if(report.valid)
  {
    drawButton("Set clock", 8, 75, 84, setClockSelected, TH.text_muted);

    if(!outage)
    {
      struct tm tm;
      char weekday[4], month[4];
      gmtime_r(&t, &tm);
      strftime(weekday, sizeof(weekday), "%a", &tm);
      strftime(month, sizeof(month), "%b", &tm);
      snprintf(text, sizeof(text), "%s %d %s", weekday, tm.tm_mday, month);
      drawText(text, 102, 76, TH.text);

      const bool news = formatExtra(text, (TimeStationId)selected, report);
      drawText(text, 312, 76, news ? TH.text : TH.text_muted, FONT_SMALL, TR_DATUM);
    }

    if(report.localMinutes)
      snprintf(text, sizeof(text), "UTC%+d", report.localMinutes / 60);
    else
      strlcpy(text, "UTC", sizeof(text));
    drawText(text, 312, 48, TH.text, FONT_LARGE, TR_DATUM);
  }

  const bool japan = selected == TIME_JJY40 || selected == TIME_JJY60;
  const bool announces = japan && report.valid && t / 60 % 30 == 15;
  drawCode(station, announces ? outageFields : station.fields, report);
}

void drawTimeScreens()
{
  const bool voltage = drawBattery(BATT_OFFSET_X, BATT_OFFSET_Y);
  drawWiFiIndicator(voltage ? WIFI_OFFSET_X : BATT_OFFSET_X - 13, WIFI_OFFSET_Y);
  if(view == VIEW_STATION) drawStation();
  else drawOverview();
}

//
// Opening, leaving and the knob
//

void timeScreensOpen()
{
  drawMessage("Loading");
  const char *error = timeSignalsStart();
  if(error)
  {
    timeSignalsStop();
    statusShow("Time Signals failed", error, 4000);
    return;
  }

  memset(receivedAt, 0, sizeof(receivedAt));
  isOpen = true;
  rx.lend(timeScreensClose);
  view = VIEW_MAP;
  currentCmd = CMD_TIMESIGNALS;

  // Start with the westernmost station of Europe, where the first plan is received
  selected = TIME_MSF;
}

void timeScreensClose()
{
  if(!isOpen) return;
  // Stopping retunes the radio, which gets here again.
  isOpen = false;
  rx.lend(nullptr);
  if(currentCmd == CMD_TIMESIGNALS) currentCmd = CMD_NONE;
  timeSignalsStop();
}

void timeScreensTurn(int16_t enc)
{
  if(view == VIEW_STATION)
  {
    if(enc % 2 && getReport(selected).valid) setClockSelected = !setClockSelected;
    return;
  }

  uint8_t items[ITEM_MOST];
  getItems(items);
  int position = 0;
  for(int i = 0; i < ITEM_MOST; i++) if(items[i] == selected) position = i;
  selected = items[((position + enc) % ITEM_MOST + ITEM_MOST) % ITEM_MOST];
}

void timeScreensClick()
{
  if(view == VIEW_STATION)
  {
    if(!setClockSelected || timeSignalsSetClock((TimeStationId)selected)) view = stationFrom;
  }
  else if(selected == ITEM_BACK) timeScreensClose();
  else if(selected == ITEM_BUTTON) view = view == VIEW_MAP ? VIEW_LIST : VIEW_MAP;
  else
  {
    stationFrom = view;
    view = VIEW_STATION;
    setClockSelected = false;
  }
}

bool timeScreensTick()
{
  if(!isOpen) return false;
  if(currentCmd != CMD_TIMESIGNALS)
  {
    // Another function took over the display
    timeScreensClose();
    return true;
  }

  timeSignalsTick();

  // Everything but the ripples changes with a second or with the reception
  static uint32_t lastState;
  static time_t lastClock, lastTime;
  const int64_t now = esp_timer_get_time();
  uint32_t state = 0;
  for(int i = 0; i < TIME_STATIONS; i++)
  {
    const TimeReport &report = getReport(i);
    if(!report.valid) receivedAt[i] = 0;
    else if(!receivedAt[i]) receivedAt[i] = now;
    state = state * 31 + (report.heard << 1 | report.valid);
  }
  if(view == VIEW_STATION)
  {
    const TimeReport &report = getReport(selected);
    if(!report.valid) setClockSelected = false;
    state = state * 31 + report.second;
  }

  if(sleepOn()) return false;

  time_t stationNow;
  currentTime(&stationNow);
  const time_t clock = time(NULL);
  if(state != lastState || clock != lastClock || stationNow != lastTime)
  {
    lastState = state;
    lastClock = clock;
    lastTime = stationNow;
    return true;
  }

  static int64_t lastRipple;
  if(view == VIEW_MAP && now - lastRipple >= RIPPLE_INTERVAL)
  {
    lastRipple = now;
    animateRipples(now);
  }
  return false;
}
