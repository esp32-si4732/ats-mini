#include "TimeDecoderCodes.h"

#include <algorithm>

static constexpr int YEAR_MIN = 2026;             // no earlier time can be received
static constexpr int32_t MODIFIED_JULIAN = 40587; // of 1 January 1970
static constexpr float BIT_MARGIN = 3;            // of a bit without parity
static constexpr float PAIR_MARGIN = 6;           // of the two least certain bits of a parity group

int32_t timeDays(int year, int month, int day)
{
  // Years counted from March, so that the leap day comes last.
  const int y = month > 2 ? year : year - 1;
  const int dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
  return y * 365 + y / 4 - y / 100 + y / 400 + dayOfYear - 719468;
}

struct Fields
{
  int year, month, day, weekday, hour, minute;    // weekday 1 (Monday) to 7
};

// The calendar and the weekday agree. Gives the minutes since 1970 in local time.
static bool localTime(const Fields &f, int32_t &minutes)
{
  static const uint8_t lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if(f.year < YEAR_MIN || f.month < 1 || f.month > 12 || f.day < 1 || f.hour > 23 || f.minute > 59) return false;
  const bool leapDay = f.month == 2 && f.year % 4 == 0;    // to 2099
  if(f.day > lengths[f.month - 1] + leapDay) return false;
  const int32_t days = timeDays(f.year, f.month, f.day);
  if((days + 3) % 7 + 1 != f.weekday) return false;
  minutes = (days * 24 + f.hour) * 60 + f.minute;
  return true;
}

// One of the two rows of bits a code sends.
struct Row
{
  const uint8_t *bit;
  const float *margin;
  Row(const TimeBits &bits, int row) : bit(bits.bit[row]), margin(bits.margin[row]) {}
  uint8_t operator[](int second) const { return bit[second]; }
};

static bool parity(const Row &row, int from, int to, const Row &checkRow, int check, bool odd)
{
  uint8_t sum = checkRow[check];
  for(int i = from; i <= to; i++) sum ^= row[i];
  return sum == odd;
}

// How certain the bits are, 1 for enough: a group with parity, and bits without.
static float pairCertainty(const Row &row, int from, int to, const Row &checkRow, int check)
{
  float least = checkRow.margin[check], next = 1e9f;
  for(int i = from; i <= to; i++)
  {
    next = std::min(next, std::max(least, row.margin[i]));
    least = std::min(least, row.margin[i]);
  }
  return (least + next) / PAIR_MARGIN;
}

static float certainty(const Row &row, int from, int to)
{
  float least = row.margin[from];
  for(int i = from; i <= to; i++) least = std::min(least, row.margin[i]);
  return least / BIT_MARGIN;
}

static bool certain(const Row &row, int from, int to) { return certainty(row, from, to) >= 1; }

// A number in decimal digits of up to 4 bits: `tens` bits for the tens, then 4
// for the units. -1 when a digit is over 9.
static int digits(const uint8_t *bits, int tens, bool lowFirst)
{
  int unit = 0, ten = 0;
  if(lowFirst)
  {
    for(int i = 3; i >= 0; i--) unit = unit * 2 + bits[i];
    for(int i = tens - 1; i >= 0; i--) ten = ten * 2 + bits[4 + i];
  }
  else
  {
    for(int i = 0; i < tens; i++) ten = ten * 2 + bits[i];
    for(int i = 0; i < 4; i++) unit = unit * 2 + bits[tens + i];
  }
  return unit > 9 || ten > 9 ? -1 : ten * 10 + unit;
}

// Three bits, the most significant first.
static int octal(const uint8_t *bits) { return bits[0] * 4 + bits[1] * 2 + bits[2]; }

// Eight bits for +1 to +8 and eight for -1 to -8: as many as the value are set.
static bool unary(const uint8_t *bits, int &value)
{
  int count[2] = {0, 0};
  for(int side = 0; side < 2; side++)
  {
    const uint8_t *b = bits + 8 * side;
    while(count[side] < 8 && b[count[side]]) count[side]++;
    for(int i = count[side]; i < 8; i++) if(b[i]) return false;
  }
  if(count[0] && count[1]) return false;
  value = count[0] - count[1];
  return true;
}

// The clocks of Europe change at 01:00 UTC. The last code with the announcement
// already gives the time after the change.
static int8_t changeToCome(bool announced, bool summer, int64_t utc)
{
  if(!announced || utc % 86400 == 3600) return 0;
  return summer ? -1 : 1;
}

bool timeMinuteMsf(const TimeBits &bits, TimeMinute &out)
{
  const Row a(bits, 0), b(bits, 1);
  static const uint8_t identifier[] = {0, 1, 1, 1, 1, 1, 1, 0};
  for(int i = 0; i < 8; i++) if(a[52 + i] != identifier[i]) return false;
  static const uint8_t groups[][3] = {{17, 24, 54}, {25, 35, 55}, {36, 38, 56}, {39, 51, 57}};
  float sure = std::min(certainty(b, 53, 53), certainty(b, 58, 58));
  for(const auto &g : groups)
  {
    if(!parity(a, g[0], g[1], b, g[2], true)) return false;
    sure = std::min(sure, pairCertainty(a, g[0], g[1], b, g[2]));
  }

  const int year = digits(a.bit + 17, 4, false), weekday = octal(a.bit + 36);
  const Fields f = {2000 + year, digits(a.bit + 25, 1, false), digits(a.bit + 30, 2, false), weekday ? weekday : 7,
                    digits(a.bit + 39, 2, false), digits(a.bit + 45, 3, false)};
  int32_t local;
  if(weekday > 6 || year < 0 || f.hour < 0 || f.minute < 0 || !localTime(f, local)) return false;

  out = TimeMinute();
  out.certainty = sure;
  out.localMinutes = b[58] ? 60 : 0;
  out.utc = int64_t(local - out.localMinutes) * 60;
  out.change = changeToCome(b[53], b[58], out.utc);
  int tenths;
  out.ut1Valid = unary(b.bit + 1, tenths) && certain(b, 1, 16);
  if(out.ut1Valid) out.ut1Hundredths = tenths * 10;
  return true;
}

// The part that DCF77 and ALS162 share.
static bool minuteEuropean(const Row &row, TimeMinute &out)
{
  const uint8_t *const bits = row.bit;
  if(bits[0] || !bits[20] || bits[17] == bits[18]) return false;
  static const uint8_t groups[][2] = {{21, 28}, {29, 35}, {36, 58}};
  float sure = certainty(row, 16, 18);
  for(const auto &g : groups)
  {
    if(!parity(row, g[0], g[1] - 1, row, g[1], false)) return false;
    sure = std::min(sure, pairCertainty(row, g[0], g[1] - 1, row, g[1]));
  }

  const int year = digits(bits + 50, 4, true);
  const Fields f = {2000 + year, digits(bits + 45, 1, true), digits(bits + 36, 2, true),
                    bits[42] + 2 * bits[43] + 4 * bits[44], digits(bits + 29, 2, true), digits(bits + 21, 3, true)};
  int32_t local;
  if(year < 0 || f.hour < 0 || f.minute < 0 || !localTime(f, local)) return false;

  out = TimeMinute();
  out.certainty = sure;
  out.localMinutes = bits[17] ? 120 : 60;
  out.utc = int64_t(local - out.localMinutes) * 60;
  out.change = changeToCome(bits[16], bits[17], out.utc);
  return true;
}

bool timeMinuteDcf77(const TimeBits &bits, TimeMinute &out)
{
  const Row row(bits, 0);
  if(!minuteEuropean(row, out)) return false;
  out.certainty = std::min(out.certainty, certainty(row, 15, 15));
  out.fault = row[15];
  return true;
}

bool timeMinuteAls162(const TimeBits &all, TimeMinute &out)
{
  const Row bits(all, 0);
  // Seconds 3 to 6 count the ones of seconds 21 to 58, which is an even number.
  int ones = 0;
  for(int i = 21; i <= 58; i++) ones += bits[i];
  if(ones != 2 * (bits[3] + 2 * bits[4] + 4 * bits[5] + 8 * bits[6])) return false;
  if(!minuteEuropean(bits, out)) return false;
  out.certainty = std::min(out.certainty, certainty(bits, 13, 14));
  out.holidayNext = bits[13];
  out.holiday = bits[14];
  return true;
}

// RBU's finer part of UT1: four bits of 0.02 s each, then the sign.
static bool unaryFine(const uint8_t *bits, int &hundredths)
{
  int count = 0;
  while(count < 4 && bits[count]) count++;
  for(int i = count; i < 4; i++) if(bits[i]) return false;
  hundredths = bits[4] ? -2 * count : 2 * count;
  return true;
}

bool timeMinuteRbu(const TimeBits &bits, TimeMinute &out)
{
  const Row first(bits, 0), second(bits, 1);
  if(!first[0] || !second[0]) return false;
  // The date is sent twice, as a date and as a day number, so two wrong bits
  // show there. Nothing but parity guards the offset, the hour and the minute.
  static const struct { bool second; uint8_t from, to, check; bool alone; } groups[] =
  {
    {true, 18, 25, 49, false}, {true, 26, 33, 50, false}, {false, 18, 24, 53, true}, {false, 25, 32, 54, false},
    {false, 33, 40, 55, false}, {false, 41, 46, 56, false}, {false, 47, 52, 57, true}, {false, 53, 59, 58, true}
  };
  float sure = 1;
  for(const auto &g : groups)
  {
    const Row &row = g.second ? second : first;
    if(!parity(row, g.from, g.to, second, g.check, false)) return false;
    if(g.alone) sure = std::min(sure, pairCertainty(row, g.from, g.to, second, g.check));
  }

  const int year = digits(first.bit + 25, 4, false);
  const Fields f = {2000 + year, digits(first.bit + 33, 1, false), digits(first.bit + 41, 2, false), octal(first.bit + 38),
                    digits(first.bit + 47, 2, false), digits(first.bit + 53, 3, false)};
  const int zone = digits(first.bit + 19, 1, false);
  const int dayHigh = digits(second.bit + 18, 4, false), dayLow = digits(second.bit + 26, 4, false);
  int32_t local;
  if(year < 0 || f.hour < 0 || f.minute < 0 || zone < 0 || zone > 14 || dayHigh < 0 || dayLow < 0 || !localTime(f, local)) return false;

  out = TimeMinute();
  out.certainty = sure;
  out.localMinutes = first[18] ? -60 * zone : 60 * zone;
  out.utc = int64_t(local - out.localMinutes) * 60;
  // The day number is that of the date in UTC.
  if((out.utc / 86400 + MODIFIED_JULIAN) % 10000 != dayHigh * 100 + dayLow) return false;
  // Seconds 11 to 15 have room for a second copy of the finer part, but stay empty.
  int tenths, fine;
  out.ut1Valid = unary(second.bit + 1, tenths) && certain(second, 1, 16) && unaryFine(first.bit + 3, fine) && certain(first, 3, 7);
  if(out.ut1Valid) out.ut1Hundredths = tenths * 10 + fine;
  return true;
}

void timeItemsEnd(TimeStationId station, TimeReport &r, int64_t utc)
{
  static constexpr int HOUR = 3600, DAY = 86400;
  static constexpr int JAPAN = 9 * HOUR;
  if(!r.itemsUtc || utc <= r.itemsUtc) return;
  // JJY gives the outage's start as one of the next days or hours. The outage
  // may last the longest time after the last of them. 0: that has no end.
  static const struct { uint8_t days, hours; } starts[] = {{7, 0}, {6, 0}, {2, 0}, {0, 24}, {0, 12}, {0, 2}};
  static const uint8_t longest[] = {0, 2, 6, 0};
  if(r.outageStart)
  {
    const auto &most = starts[r.outageStart - 1];
    const int64_t begun = most.days ? ((r.itemsUtc + JAPAN) / DAY + most.days + 1) * DAY - JAPAN : (r.itemsUtc / HOUR + most.hours + 1) * HOUR;
    const int days = longest[r.outageDays];
    if(utc < begun || (!r.heard && (!days || utc < begun + days * DAY))) return;
    r.outageStart = r.outageDays = 0;
    r.outageDaytime = false;
  }
  // The holidays are days of the local time that was sent.
  const int64_t days = (utc + r.localMinutes * 60) / DAY - (r.itemsUtc + r.localMinutes * 60) / DAY;
  if(days)
  {
    r.holiday = days == 1 && r.holidayNext;
    r.holidayNext = false;
  }
  // WWVB announces a change for the day, the others for the hour.
  const int announced = station == TIME_WWVB ? DAY : HOUR;
  if(r.change && utc / announced != r.itemsUtc / announced)
  {
    if(station == TIME_WWVB) r.summer = r.change > 0;
    else r.localMinutes += 60 * r.change;
    r.change = 0;
  }
  r.itemsUtc = utc;
}
