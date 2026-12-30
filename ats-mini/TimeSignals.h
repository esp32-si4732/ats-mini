#ifndef TIME_SIGNALS_H
#define TIME_SIGNALS_H

#include <cstdint>

enum TimeStationId : uint8_t { TIME_MSF, TIME_ALS162, TIME_DCF77, TIME_RBU, TIME_WWVB, TIME_JJY40,
                               TIME_JJY60, TIME_BPC, TIME_STATIONS };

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
  int8_t outageStart;     // JJY: 0 none, 1 within 7 days, 2 within 3 to 6 days, 3 within 2 days,
                          // 4 within 24 h, 5 within 12 h, 6 within 2 h
  int8_t outageDays;      // JJY: 0 not known, 1 under 2 days, 2 for 2 to 6 days, 3 for 7 days or longer
  bool outageDaytime;     // JJY: in daytime only
  bool summer;            // WWVB: US summer time
  int64_t itemsUtc;       // Unix time at which localMinutes, change and the items were last right,
                          // 0 before they were received. JJY: the outage.
};

// A time runs on from its last mark for so many seconds: the radio's crystal could then be off by
// more than the time is worth.
constexpr int64_t TIME_AGE_MOST = 3600;

// The stations come in two plans, one for Europe and one for America and Asia,
// that are received in turn until one gives a time.
extern uint8_t timePlanIdx;      // the plan that last gave one, a setting

const char *timeSignalsStart();  // mutes, loads the kernel; nullptr, or what went wrong in words that
                                 // fit one line of the display
void timeSignalsTick();          // from loop(): reads the chip and runs the decoders
void timeSignalsStop();          // the radio's mode and patch are back when it returns; safe after a
                                 // failed start
const TimeReport &timeSignalsReport(TimeStationId station);
bool timeSignalsSetClock(TimeStationId station);  // false when the station's time is not valid

#endif
