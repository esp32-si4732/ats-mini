#ifndef TIME_DECODER_FRAMES_H
#define TIME_DECODER_FRAMES_H

#include "TimeSignals.h"

// How a station keys its carrier's power. A second is one symbol, cut into
// tenths of full or low power.
struct TimeKeying
{
  static constexpr int SYMBOLS_MOST = 5;

  bool rises;                       // at the second's start the power rises, or else drops
  uint8_t edge;                     // tenths on both sides of the start with a known power
  uint8_t seconds;                  // in a frame
  uint8_t highFrom, highTo;         // from, to: tenths that always have full power
  uint8_t lowFrom, lowTo;           // the same for low power
  uint8_t symbols;                  // how many there are
  uint8_t marker;                   // the symbol that stands at fixed places only
  uint16_t shape[SYMBOLS_MOST];     // bit i: full power in tenth i
  float certain;                    // the least margin of a second with data
  float doubt;                      // the most the fixed seconds together may lean to other symbols
  float sure;                       // a margin below this asks for one more frame that agrees
  uint8_t agreeing;                 // other frames that must tell the same time
  uint8_t replacing;                // and to replace another time
  uint16_t agreeSeconds;            // how long before
};

const TimeKeying &timeKeying(TimeStationId station);

// What one frame says. It gives the time of its own start.
struct TimeFrame
{
  double at;                        // when it began, by the decoder's clock
  float margin;                     // of its least certain second, 1: no noise
  int64_t utc;                      // Unix time
  bool callSign;                    // JJY at 15 and 45 minutes past the hour: `utc` is the time of a year not known
  uint16_t dayOfYear;               // JJY
  int8_t leap;                      // leap second at the end of the month
  int8_t change;                    // as in TimeReport from here on
  bool summer;
  int8_t ut1Hundredths;
  int8_t outageStart, outageDays;
  bool outageDaytime;
};

constexpr uint8_t TIME_SYMBOL_ANY = 255;

// The symbol that a second of a frame always has, or TIME_SYMBOL_ANY.
uint8_t timeFixedSymbol(TimeStationId station, int second, bool callSign);

// A JJY frame with the call sign in place of seconds 40 to 48.
bool timeIsCallSign(TimeStationId station, const uint8_t *symbols);

// False when a check fails: parity, the digits' ranges, the calendar or the
// weekday. Seconds with a fixed symbol are not looked at.
bool timeReadFrame(TimeStationId station, const uint8_t *symbols, TimeFrame &out);

// The day of the year, from 1, of days since 1 January 1970.
int timeDayOfYear(int32_t days);

#endif
