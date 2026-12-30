#ifndef TIME_SIGNALS_H
#define TIME_SIGNALS_H

#include <cstdint>

enum TimeStationId : uint8_t { TIME_MSF, TIME_ALS162, TIME_DCF77, TIME_RBU, TIME_STATIONS };

struct TimeReport
{
  bool heard;             // the carrier stands over the noise
  int8_t snr;             // dB in 1 Hz
  bool valid;             // a whole minute has passed every check of its code
  int64_t utc;            // Unix time of the second that began at markUs, when valid
  int64_t markUs;         // esp_timer time of a recent second mark, 0 when none
  int16_t localMinutes;   // the station's own time less UTC, as sent
  int8_t change;          // clock change announced: +1, -1 hour, or 0
  int8_t second;          // second of the minute being received, -1 when not known
  uint8_t code[60];       // the present minute so far, one value a second, 255 not received.
                          // ALS162, DCF77: 0 or 1, 2 for the minute marker. MSF, RBU: bit 0 is the
                          // first bit of the second and bit 1 the second bit; MSF's second 0 is 2.
  bool holiday, holidayNext;  // ALS162
  bool fault;                 // DCF77's transmitter bit
  bool ut1Valid;              // MSF, RBU
  int8_t ut1Hundredths;       // UT1 less UTC in 0.01 s
  int64_t itemsUtc;       // Unix time at which localMinutes, change and the items were last right,
                          // 0 before they were received.
};

// A time runs on from its last mark for so many seconds: the radio's crystal could then be off by
// more than the time is worth.
constexpr int64_t TIME_AGE_MOST = 3600;

#endif
