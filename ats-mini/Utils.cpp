#include <driver/rtc_io.h>
#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_timer.h>
#include "Storage.h"
#include "BleMode.h"
#include "Common.h"
#include "Themes.h"
#include "Button.h"
#include "Utils.h"
#include "Menu.h"
#include "Draw.h"
#include "Patches.h"

#include <sys/time.h>
#include <time.h>

extern ButtonTracker pb1;

// Current sleep status, returned by sleepOn()
static bool sleep_on = false;

// Alarm time in minutes since local midnight
uint16_t alarmTime = ALARM_DEFAULT_TIME;
// What the Alarm sleep mode shows on the display
uint8_t alarmDisplayIdx = ALARM_DISPLAY_OFF;
// Backlight level of the sleep clock
uint8_t alarmClockBrt = ALARM_CLOCK_BRIGHTNESS;

static bool sleepIsAlarmMode();

// esp_timer includes time spent in light sleep and is independent of the clock.
uint16_t offTimerMinutes = 0;
static int64_t offTimerDeadline = 0;

static int64_t offTimerRemainingUs()
{
  int64_t remaining = offTimerDeadline - esp_timer_get_time();
  return offTimerDeadline && remaining > 0 ? remaining : 0;
}

void offTimerRestart()
{
  offTimerDeadline = offTimerMinutes ? esp_timer_get_time() + (int64_t)offTimerMinutes * 60000000 : 0;
}

uint16_t offTimerRemainingMinutes()
{
  return (offTimerRemainingUs() + 59999999) / 60000000;
}

static void holdOutput(int pin, int level)
{
  if(pin < 0) return;
  pinMode(pin, OUTPUT);
  digitalWrite(pin, level);
  gpio_hold_en((gpio_num_t)pin);
}

void receiverShutdown()
{
  muteOn(MUTE_FORCE, true, true);
  netStop();
  bleStop();
  prefsSave();
  rx.powerDown();
  ledcWrite(PIN_LCD_BL, 0);
  tft.sleep();
  delay(120);

  // Keep the receiver supply, amplifier, and backlight off in deep sleep.
  ledcDetach(PIN_LCD_BL);
  holdOutput(PIN_LCD_BL, LOW);
  holdOutput(PIN_AMP_EN, !AMP_ENABLE_LEVEL);
  holdOutput(PIN_POWER_ON, LOW);
  gpio_deep_sleep_hold_en();

  // Discard both the encoder wake and any pending light-sleep timer wake.
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  rtc_gpio_pullup_dis((gpio_num_t)ENCODER_PUSH_BUTTON);
  rtc_gpio_pulldown_dis((gpio_num_t)ENCODER_PUSH_BUTTON);
  rtc_gpio_deinit((gpio_num_t)ENCODER_PUSH_BUTTON);
  pinMode(ENCODER_PUSH_BUTTON, INPUT);
  pinMode(ENCODER_PIN_A, INPUT);
  pinMode(ENCODER_PIN_B, INPUT);
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_OFF);
  esp_deep_sleep_start();
}

void offTimerTick()
{
  if(!offTimerDeadline || offTimerRemainingUs()) return;

  if(sleepIsAlarmMode())
  {
    // Go to the Alarm or Clock sleep mode instead of shutting down
    offTimerDeadline = 0;
    if(!sleep_on) sleepOn(true);
    return;
  }

  receiverShutdown();
}

// Time
static bool clockHasBeenSet = false;

// Status is owned by the main task, including updates from network operations.
char statusLines[2][96];
static bool statusDirty = false;
static uint32_t statusStarted;
static uint32_t statusDuration;

void statusShow(const char *line1, const char *line2, uint32_t duration)
{
  strlcpy(statusLines[0], line1? line1 : "", sizeof(statusLines[0]));
  strlcpy(statusLines[1], line2? line2 : "", sizeof(statusLines[1]));
  statusStarted = millis();
  statusDuration = (statusLines[0][0] || statusLines[1][0])? duration : 0;
  statusDirty = true;
}

bool statusTick(uint32_t now)
{
  if(statusDuration && (uint32_t)(now - statusStarted) >= statusDuration)
  {
    statusLines[0][0] = statusLines[1][0] = '\0';
    statusDuration = 0;
    statusDirty = true;
  }

  bool changed = statusDirty;
  statusDirty = false;
  return(changed);
}

//
// Get firmware version and build time, as a string
//
const char *getVersion(bool shorter)
{
  static char versionString[35] = "\0";

  sprintf(versionString, "%s%sv%1.1d.%2.2d %s",
    shorter ? "" : RECEIVER_NAME,
    shorter ? "" : " ",
    VER_APP / 100,
    VER_APP % 100,
    __DATE__
  );

  return(versionString);
}

//
// HTTP User-Agent for downloads
//
String getUserAgent()
{
  return("ATS-Mini/" + String(getVersion(true)) + " (+" FIRMWARE_URL ")");
}

//
// Get MAC address
//
const char *getMACAddress()
{
  static char macString[20] = "\0";

  if(!macString[0])
  {
    uint64_t mac = ESP.getEfuseMac();
    sprintf(
      macString,
      "%02X:%02X:%02X:%02X:%02X:%02X",
      (uint8_t)mac,
      (uint8_t)(mac >> 8),
      (uint8_t)(mac >> 16),
      (uint8_t)(mac >> 24),
      (uint8_t)(mac >> 32),
      (uint8_t)(mac >> 40)
    );
  }
  return(macString);
}

std::atomic<bool> ampClassD{ampClassFixedD};

// Startup and hardware mute both hold the amp off for more than 100 us.
void enableAmp()
{
  if(digitalRead(PIN_AMP_EN) == AMP_ENABLE_LEVEL) return;
  if(!ampClassFixedD && ampClassD)
  {
    // NS4160 Class D needs two rising edges with short HIGH and LOW intervals.
    // See the NS4160 datasheet: https://esp32-si4732.github.io/ats-mini/hardware.html#datasheets
    noInterrupts();
    gpio_set_level((gpio_num_t)PIN_AMP_EN, HIGH);
    delayMicroseconds(5);
    gpio_set_level((gpio_num_t)PIN_AMP_EN, LOW);
    delayMicroseconds(5);
    gpio_set_level((gpio_num_t)PIN_AMP_EN, HIGH);
    interrupts();
  }
  else digitalWrite(PIN_AMP_EN, AMP_ENABLE_LEVEL);
}

bool setAmpClassD(bool classD)
{
  if(ampClassFixedD || ampClassD == classD) return false;
  ampClassD = classD;
  if(digitalRead(PIN_AMP_EN) == AMP_ENABLE_LEVEL)
  {
    digitalWrite(PIN_AMP_EN, !AMP_ENABLE_LEVEL);
    delayMicroseconds(200);
    enableAmp();
  }
  return true;
}

//
// Mute sound on (x=1) or off (x=0), or get current status (x=2)
// With a hardware clamp, leave the amplifier powered to avoid an enable thump.
//
bool muteOn(uint8_t mode, int x, bool muteAmp)
{
  static bool manual = false;
  static bool squelch = false;
  static bool muted = false;

  if(x==0 || x==1)
  {
    if(mode == MUTE_MAIN) manual = x;
    if(mode == MUTE_SQUELCH) squelch = x;

    bool next = manual || squelch;
    if(mode == MUTE_FORCE) next = x;
    if(mode == MUTE_TEMP && x) next = true;

    // Reconfiguration can reset chip mute. Always reapply it for temporary and forced mutes.
    if(next != muted || mode == MUTE_TEMP || mode == MUTE_FORCE)
    {
      muted = next;
      const bool hasClamp = AUDIO_MUTE >= 0 && audioClamp;
      const bool ampOff = muted && (muteAmp || !hasClamp);
      if(ampOff) digitalWrite(PIN_AMP_EN, !AMP_ENABLE_LEVEL);
      if(AUDIO_MUTE >= 0) digitalWrite(AUDIO_MUTE, muted && hasClamp ? HIGH : LOW);
      delay(50);
      rx.setAudioMute(muted);
      if(!ampOff) enableAmp();
    }
  }

  if(mode == MUTE_MAIN) return manual;
  if(mode == MUTE_SQUELCH) return squelch;
  return muted;
}

//
// Alarm, Alarmclock and Clock sleep modes
//

static bool sleepIsAlarmMode()
{
  return(sleepModeIdx == SLEEP_ALARM || sleepModeIdx == SLEEP_CLOCK);
}

// Time until the next minute starts, with a small margin to land after it
static int64_t usUntilNextMinute()
{
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return((int64_t)(59 - tv.tv_sec % 60) * 1000000 + (1000000 - tv.tv_usec) + 50000);
}

// The regular backlight PWM stops in light sleep. While the clock is shown,
// drive the backlight from the RC_FAST clock, which keeps running in light sleep.
#define SLEEP_BL_MODE    LEDC_LOW_SPEED_MODE
#define SLEEP_BL_TIMER   LEDC_TIMER_3
#define SLEEP_BL_CHANNEL LEDC_CHANNEL_7

static bool sleepBacklightOn(uint8_t level)
{
  ledcDetach(PIN_LCD_BL);

  ledc_timer_config_t timer = {};
  timer.speed_mode = SLEEP_BL_MODE;
  timer.duty_resolution = LEDC_TIMER_8_BIT;
  timer.timer_num = SLEEP_BL_TIMER;
  timer.freq_hz = 16000;
  timer.clk_cfg = LEDC_USE_RC_FAST_CLK;

  ledc_channel_config_t channel = {};
  channel.gpio_num = PIN_LCD_BL;
  channel.speed_mode = SLEEP_BL_MODE;
  channel.channel = SLEEP_BL_CHANNEL;
  channel.timer_sel = SLEEP_BL_TIMER;
  channel.duty = level;
  channel.sleep_mode = LEDC_SLEEP_MODE_KEEP_ALIVE;

  if(ledc_timer_config(&timer) == ESP_OK && ledc_channel_config(&channel) == ESP_OK)
    return(true);

  // Could not keep the backlight on in light sleep, restore the regular PWM
  ledcAttach(PIN_LCD_BL, 16000, 8);
  ledcWrite(PIN_LCD_BL, level);
  return(false);
}

static void sleepBacklightOff()
{
  ledc_channel_config_t channel = {};
  channel.gpio_num = PIN_LCD_BL;
  channel.speed_mode = SLEEP_BL_MODE;
  channel.channel = SLEEP_BL_CHANNEL;
  channel.timer_sel = SLEEP_BL_TIMER;
  channel.duty = 0;
  channel.sleep_mode = LEDC_SLEEP_MODE_NO_ALIVE_NO_PD;
  ledc_channel_config(&channel);
  ledc_stop(SLEEP_BL_MODE, SLEEP_BL_CHANNEL, 0);
  ledc_timer_pause(SLEEP_BL_MODE, SLEEP_BL_TIMER);

  ledc_timer_config_t timer = {};
  timer.speed_mode = SLEEP_BL_MODE;
  timer.timer_num = SLEEP_BL_TIMER;
  timer.deconfigure = true;
  ledc_timer_config(&timer);

  // Hand the pin back to the regular backlight PWM
  ledcAttach(PIN_LCD_BL, 16000, 8);
  ledcWrite(PIN_LCD_BL, 0);
}

// Wait for a long press after a button wake. Returns true if the receiver should wake up.
static bool sleepButtonWake()
{
  if(currentSleep) return(true); // Short click is enough to exit from sleep if timeout is enabled

  pb1.reset(); // Reset the button state (its timers could be stale due to CPU sleep)

  bool wasLongPressed = false;
  while(true)
  {
    ButtonTracker::State pb1st = pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW, 0);
    wasLongPressed |= pb1st.isLongPressed;
    if(wasLongPressed || !pb1st.isPressed) break;
    delay(100);
  }

  return(wasLongPressed);
}

static void sleepAlarmLoop()
{
  const bool useAlarm = sleepModeIdx == SLEEP_ALARM;
  const bool showClock = !useAlarm || alarmDisplayIdx == ALARM_DISPLAY_CLOCK;
  // Do not fire the alarm in the minute the sleep has started
  int lastMinute = clockGetLocalMinutes();
  bool lightSleep = true;

  netStop();

  // Turn the receiver and the amplifier off
  muteOn(MUTE_FORCE, true, true);
  rx.powerDown();

  if(showClock)
  {
    tft.wakeup();
    delay(120);
    drawSleepClock(clockGet(), useAlarm);
    lightSleep = sleepBacklightOn(alarmClockBrt);
  }

  while(true)
  {
    bool buttonWake = false;

    // An expiring off timer keeps this sleep mode
    offTimerTick();
    if(lightSleep)
    {
      esp_sleep_enable_timer_wakeup(usUntilNextMinute());
      esp_sleep_enable_ext0_wakeup((gpio_num_t)ENCODER_PUSH_BUTTON, LOW);
      rtc_gpio_pullup_en((gpio_num_t)ENCODER_PUSH_BUTTON);
      rtc_gpio_pulldown_dis((gpio_num_t)ENCODER_PUSH_BUTTON);
      esp_light_sleep_start();
      esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
      buttonWake = esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_TIMER;
    }
    else
    {
      // Fallback without light sleep: poll the button, the receiver stays off
      delay(50);
      buttonWake = digitalRead(ENCODER_PUSH_BUTTON) == LOW;
    }

    if(buttonWake)
    {
      if(sleepButtonWake()) break;
      continue;
    }

    int minute = clockGetLocalMinutes();
    if(minute == lastMinute) continue;
    lastMinute = minute;

    if(showClock) drawSleepClock(clockGet(), useAlarm);
    if(useAlarm && minute >= 0 && minute == alarmTime) break;
  }

  // Reenable the pin as well as the display
  if(lightSleep)
  {
    rtc_gpio_pullup_dis((gpio_num_t)ENCODER_PUSH_BUTTON);
    rtc_gpio_pulldown_dis((gpio_num_t)ENCODER_PUSH_BUTTON);
    rtc_gpio_deinit((gpio_num_t)ENCODER_PUSH_BUTTON);
    pinMode(ENCODER_PUSH_BUTTON, INPUT_PULLUP);
  }
  if(showClock)
  {
    if(lightSleep) sleepBacklightOff();
    else ledcWrite(PIN_LCD_BL, 0);
  }

  // Turn the receiver back on, restoring the current band and frequency
  receiverPowerUp();
  muteOn(MUTE_FORCE, muteOn(MUTE_MAIN) || muteOn(MUTE_SQUELCH));

  // Start a fresh off timer countdown using the configured duration
  offTimerRestart();

  sleepOn(false);
  // Enable WiFi
  netInit(wifiModeIdx);
}

//
// Turn sleep on (1) or off (0), or get current status (2)
//
bool sleepOn(int x)
{
  if((x==1) && !sleep_on)
  {
    sleep_on = true;
    ledcWrite(PIN_LCD_BL, 0);
    spr.fillSprite(TFT_BLACK);
    spr.pushSprite(0, 0);
    tft.sleep();
    delay(120); // Allow sleep entry before a possible immediate wake.

    // Wait till the button is released to prevent immediate wakeup
    while(pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW).isPressed)
      delay(100);

    if(sleepIsAlarmMode())
    {
      sleepAlarmLoop();
    }
    else if(sleepModeIdx == SLEEP_LIGHT)
    {
      // Disable WiFi
      netStop();

      // Unmute squelch
      if(muteOn(MUTE_SQUELCH) && !muteOn(MUTE_MAIN)) muteOn(MUTE_FORCE, false);

      while(true)
      {
        offTimerTick();
        bool timedWake = offTimerDeadline != 0;
        // Never miss expiry if the deadline passes between this and the tick.
        if(timedWake) esp_sleep_enable_timer_wakeup(max(offTimerRemainingUs(), (int64_t)1));
        esp_sleep_enable_ext0_wakeup((gpio_num_t)ENCODER_PUSH_BUTTON, LOW);
        rtc_gpio_pullup_en((gpio_num_t)ENCODER_PUSH_BUTTON);
        rtc_gpio_pulldown_dis((gpio_num_t)ENCODER_PUSH_BUTTON);
        esp_light_sleep_start();

        // A timer wake shuts down without restoring the display or networking.
        if(timedWake) esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
        offTimerTick();
        if(esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) continue;
        if(currentSleep) break; // Short click is enough to exit from sleep if timeout is enabled

        // Wait for a long press, otherwise enter the sleep again
        pb1.reset(); // Reset the button state (its timers could be stale due to CPU sleep)

        bool wasLongPressed = false;
        while(true)
        {
          ButtonTracker::State pb1st = pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW, 0);
          wasLongPressed |= pb1st.isLongPressed;
          if(wasLongPressed || !pb1st.isPressed) break;
          delay(100);
        }

        if(wasLongPressed) break;
      }
      // Reenable the pin as well as the display
      rtc_gpio_pullup_dis((gpio_num_t)ENCODER_PUSH_BUTTON);
      rtc_gpio_pulldown_dis((gpio_num_t)ENCODER_PUSH_BUTTON);
      rtc_gpio_deinit((gpio_num_t)ENCODER_PUSH_BUTTON);
      pinMode(ENCODER_PUSH_BUTTON, INPUT_PULLUP);
      if(muteOn(MUTE_SQUELCH) && !muteOn(MUTE_MAIN)) muteOn(MUTE_FORCE, true);
      sleepOn(false);
      // Enable WiFi
      netInit(wifiModeIdx);
    }
  }
  else if((x==0) && sleep_on)
  {
    sleep_on = false;
    tft.wakeup();
    delay(120); // Let the panel stabilize before redrawing and enabling the backlight.
    drawScreen();
    ledcWrite(PIN_LCD_BL, currentBrt);
    // Wait till the button is released to prevent the main loop clicks
    pb1.reset(); // Reset the button state (its timers could be stale due to CPU sleep)
    while(pb1.update(digitalRead(ENCODER_PUSH_BUTTON) == LOW, 0).isPressed)
      delay(100);
  }

  return(sleep_on);
}

//
// Set and count time
//

bool clockAvailable()
{
  return(clockHasBeenSet);
}

const char *clockGet()
{
  static char text[6];
  if(switchThemeEditor()) return("00:00");
  if(!clockHasBeenSet) return(NULL);

  time_t now = time(NULL) + getCurrentUTCOffset() * 15 * 60;
  struct tm tm;
  gmtime_r(&now, &tm);
  sprintf(text, "%02d:%02d", tm.tm_hour, tm.tm_min);
  return(text);
}

int clockGetLocalMinutes()
{
  if(!clockHasBeenSet) return(-1);

  time_t now = time(NULL) + getCurrentUTCOffset() * 15 * 60;
  struct tm tm;
  gmtime_r(&now, &tm);
  return(tm.tm_hour * 60 + tm.tm_min);
}

bool clockGetHM(uint8_t *hours, uint8_t *minutes)
{
  if(!clockHasBeenSet) return(false);

  time_t now = time(NULL);
  struct tm tm;
  gmtime_r(&now, &tm);

  if(hours) *hours = tm.tm_hour;
  if(minutes) *minutes = tm.tm_min;
  return(true);
}

bool clockGetDate(uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *weekday)
{
  if(!clockHasBeenSet) return(false);

  time_t now = time(NULL);
  struct tm tm;
  gmtime_r(&now, &tm);
  if(tm.tm_year + 1900 < CLOCK_MIN_YEAR) return(false);

  now += getCurrentUTCOffset() * 15 * 60;
  gmtime_r(&now, &tm);

  if(year) *year = tm.tm_year + 1900;
  if(month) *month = tm.tm_mon + 1;
  if(day) *day = tm.tm_mday;
  if(weekday) *weekday = tm.tm_wday == 0? 7 : tm.tm_wday;
  return(true);
}

bool clockUTCDateTimeToEpoch(int year, int month, int day, int hour, int minute, int second, uint32_t *epoch)
{
  if(!epoch || year < CLOCK_MIN_YEAR) return(false);

  struct tm fields = {};
  fields.tm_year = year - 1900;
  fields.tm_mon = month - 1;
  fields.tm_mday = day;
  fields.tm_hour = hour;
  fields.tm_min = minute;
  fields.tm_sec = second;

  time_t value = mktime(&fields);
  if(value < 0 || value > UINT32_MAX ||
     fields.tm_year != year - 1900 || fields.tm_mon != month - 1 || fields.tm_mday != day ||
     fields.tm_hour != hour || fields.tm_min != minute || fields.tm_sec != second)
    return(false);

  *epoch = value;
  return(true);
}

// SNTP has already updated system time; do not set it again from a stale sample.
void clockTimeSynchronized()
{
  clockHasBeenSet = true;
  identifyFrequency(currentFrequency);
}

void clockReset()
{
  clockHasBeenSet = false;
}

bool clockUpdate()
{
  static time_t lastMinute = -1;
  if(!clockHasBeenSet) return(false);

  time_t minute = time(NULL) / 60;
  if(minute == lastMinute) return(false);

  lastMinute = minute;
  return(true);
}

bool clockSetEpoch(uint32_t epoch)
{
  time_t now = epoch;
  bool changed = !clockHasBeenSet || time(NULL) / 60 != now / 60;
  struct timeval tv = { now, 0 };

  if(settimeofday(&tv, NULL)) return(false);
  clockHasBeenSet = true;

  if(changed)
    identifyFrequency(currentFrequency);

  return(changed);
}

//
// Check if given frequency in Hz belongs to given band
//
bool isFreqInBand(const Band *band, uint32_t freqHz)
{
  return((freqHz>=band->minimumFreq) && (freqHz<=band->maximumFreq));
}

//
// Convert a frequency from Hz to mode-specific units
//
uint16_t freqFromHz(uint32_t freq, uint8_t mode)
{
  return(mode == FM ? freq / 10000 : freq / 1000);
}

//
// Convert a frequency from mode-specific units to Hz
//
uint32_t freqToHz(uint16_t freq, uint8_t mode)
{
  return(mode == FM ? freq * 10000 : freq * 1000);
}

//
// Get S-level signal strength from RSSI value
//
int getStrength(int rssi)
{
  // Preview normal, strong-signal and empty bar colors together.
  if(switchThemeEditor()) return(13);

  if(currentMode!=FM)
  {
    // dBuV to S point conversion HF
    if (rssi <=  1) return  1; // S0
    if (rssi <=  2) return  2; // S1
    if (rssi <=  3) return  3; // S2
    if (rssi <=  4) return  4; // S3
    if (rssi <= 10) return  5; // S4
    if (rssi <= 16) return  6; // S5
    if (rssi <= 22) return  7; // S6
    if (rssi <= 28) return  8; // S7
    if (rssi <= 34) return  9; // S8
    if (rssi <= 44) return 10; // S9
    if (rssi <= 54) return 11; // S9 +10
    if (rssi <= 64) return 12; // S9 +20
    if (rssi <= 74) return 13; // S9 +30
    if (rssi <= 84) return 14; // S9 +40
    if (rssi <= 94) return 15; // S9 +50
    if (rssi <= 95) return 16; // S9 +60
    return                 17; //>S9 +60
  }
  else
  {
    // dBuV to S point conversion FM
    if (rssi <=  1) return  1; // S0
    if (rssi <=  2) return  7; // S6
    if (rssi <=  8) return  8; // S7
    if (rssi <= 14) return  9; // S8
    if (rssi <= 24) return 10; // S9
    if (rssi <= 34) return 11; // S9 +10
    if (rssi <= 44) return 12; // S9 +20
    if (rssi <= 54) return 13; // S9 +30
    if (rssi <= 64) return 14; // S9 +40
    if (rssi <= 74) return 15; // S9 +50
    if (rssi <= 76) return 16; // S9 +60
    return                 17; //>S9 +60
  }
}
