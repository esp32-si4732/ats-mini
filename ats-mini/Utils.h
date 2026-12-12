#ifndef UTILS_H
#define UTILS_H

#include "Common.h"

#define MUTE_FORCE   1
#define MUTE_MAIN    2
#define MUTE_SQUELCH 3
#define MUTE_TEMP    4

#define CLOCK_MIN_YEAR 2026

// Get firmware version
const char *getVersion(bool shorter = false);

// HTTP User-Agent for downloads
String getUserAgent();

// Hardware info
const char *getMACAddress();

// Convert RSSI to signal strength
int getStrength(int rssi);

// Rescale an 8-bit level with nearest rounding; sourceMax must be nonzero.
inline uint8_t scaleLevel(uint8_t level, uint8_t sourceMax, uint8_t targetMax)
{
  return ((uint32_t)level * targetMax + sourceMax / 2) / sourceMax;
}

// Set, reset, toggle, or query switches
bool sleepOn(int x = 2);
bool muteOn(uint8_t mode, int x = 2, bool muteAmp = false);
void receiverShutdown();
// Power the SI4732 up again after a sleep mode turned it off. Defined in ats-mini.ino.
void receiverPowerUp();
void enableAmp();
// The active-low LILYGO board uses a fixed Class D VA2101.
constexpr bool ampClassFixedD = AMP_ENABLE_LEVEL == LOW;
extern std::atomic<bool> ampClassD;
bool setAmpClassD(bool classD);

// Configured duration is saved; a fresh countdown starts on power-up.
extern uint16_t offTimerMinutes;
void offTimerRestart();
uint16_t offTimerRemainingMinutes();
void offTimerTick();

// Main task only. Strings are copied; duration 0 keeps the status until replaced or cleared.
// Pass nullptr for both lines to clear the status.
void statusShow(const char *line1, const char *line2 = nullptr, uint32_t duration = 2000);
bool statusTick(uint32_t now);
// Display reads these buffers directly; use statusShow() to update them.
extern char statusLines[2][96];

// Wall clock functions
const char *clockGet();
bool clockAvailable();
bool clockGetHM(uint8_t *hours, uint8_t *minutes);
bool clockGetDate(uint16_t *year, uint8_t *month, uint8_t *day, uint8_t *weekday);
bool clockUTCDateTimeToEpoch(int year, int month, int day, int hour, int minute, int second, uint32_t *epoch);
bool clockSetEpoch(uint32_t epoch);
// Local time in minutes since midnight, or -1 if the clock is not set
int clockGetLocalMinutes();
void clockReset();
void clockTimeSynchronized();
bool clockUpdate();

// Helpers to convert from/to Hz
uint16_t freqFromHz(uint32_t freq, uint8_t mode);
uint32_t freqToHz(uint16_t freq, uint8_t mode);

// Check if given frequency in Hz belongs to a band
bool isFreqInBand(const Band *band, uint32_t freqHz);

#endif // UTILS_H
