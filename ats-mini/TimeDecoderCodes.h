#ifndef TIME_DECODER_CODES_H
#define TIME_DECODER_CODES_H

#include <cstdint>

#include "TimeSignals.h"

// What one whole minute of a station's code says. Every code gives the time
// of the minute that follows the one it is sent in.
struct TimeMinute
{
  int64_t utc;            // Unix time at which the next minute begins
  int16_t localMinutes;   // the station's own time less UTC
  int8_t change;          // clock change still to come: +1, -1 hour, or 0
  bool holiday, holidayNext;
  bool fault;
  bool ut1Valid;
  int8_t ut1Hundredths;
  float certainty;        // of the least certain bits: 1 is enough
};

// The bits of seconds 0 to 59: MSF and RBU send two a second. The margin is the
// natural logarithm of how much more likely the bit is than its opposite.
struct TimeBits
{
  uint8_t bit[2][60];
  float margin[2][60];
};

// False when a check fails: the fixed bits, parity, the digits' ranges, the
// calendar or the weekday. The time holds only with a certainty of 1 or more:
// parity finds one wrong bit in its group, so two wrong bits must be unlikely.
bool timeMinuteMsf(const TimeBits &bits, TimeMinute &out);
bool timeMinuteDcf77(const TimeBits &bits, TimeMinute &out);
bool timeMinuteAls162(const TimeBits &bits, TimeMinute &out);
bool timeMinuteRbu(const TimeBits &bits, TimeMinute &out);

// Days from 1 January 1970 to a date.
int32_t timeDays(int year, int month, int day);

// Ends what a report says besides the time when its hour or day is over at the
// Unix time `utc`: a holiday and a clock change, which gives the new local time.
// An outage ends when it must be over, or when it must have begun and the
// station is heard.
void timeItemsEnd(TimeStationId station, TimeReport &report, int64_t utc);

#endif
