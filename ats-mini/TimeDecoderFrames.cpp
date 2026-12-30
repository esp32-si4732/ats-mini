#include "TimeDecoderFrames.h"
#include "TimeDecoderCodes.h"

#include <cstring>

static constexpr uint8_t ANY = TIME_SYMBOL_ANY, M = 2, NONE = 4;    // M: a marker, NONE: BPC's second without a drop

static const TimeKeying wwvb = {false, 2, 60, 8, 10, 0, 2, 3, M, {0x3fc, 0x3e0, 0x300}, 0.25f, 0.6f, 0, 1, 2, 310};
static const TimeKeying jjy = {true, 2, 60, 0, 2, 8, 10, 3, M, {0x0ff, 0x01f, 0x003}, 0.15f, 0.6f, 0, 1, 2, 310};
static const TimeKeying bpc = {false, 1, 20, 4, 10, 0, 1, 5, NONE, {0x3fe, 0x3fc, 0x3f8, 0x3f0, 0x3ff}, 0.15f, 0.4f, 0.25f, 1, 2, 130};

const TimeKeying &timeKeying(TimeStationId station)
{
  return station == TIME_WWVB ? wwvb : station == TIME_BPC ? bpc : jjy;
}

uint8_t timeFixedSymbol(TimeStationId station, int second, bool callSign)
{
  if(station == TIME_BPC) return second == 0 ? NONE : second == 2 ? 0 : ANY;
  if(second == 0 || second % 10 == 9) return M;
  switch(second)
  {
    case 4: case 10: case 11: case 14: case 20: case 21: case 24: case 34: case 35: return 0;
    case 44: case 54: return station == TIME_WWVB ? 0 : ANY;
    case 55: return station == TIME_WWVB || callSign ? ANY : 0;
    case 56: case 57: case 58: return station == TIME_WWVB ? ANY : 0;
    default: return ANY;
  }
}

int timeDayOfYear(int32_t days)
{
  int year = 1970 + days / 366;
  while(timeDays(year + 1, 1, 1) <= days) year++;
  return days - timeDays(year, 1, 1) + 1;
}

// ------------------------------------------------------------ JJY and WWVB

// Bits, the most significant first.
static int bits(const uint8_t *symbols, int count)
{
  int value = 0;
  for(int i = 0; i < count; i++) value = value * 2 + (symbols[i] == 1);
  return value;
}

// Decimal digits as bits. -1 when one is over 9.
static int decimal(int hundreds, int tens, int units)
{
  return tens > 9 || units > 9 ? -1 : hundreds * 100 + tens * 10 + units;
}

static bool odd(const uint8_t *symbols, int from, int to)
{
  bool sum = false;
  for(int i = from; i <= to; i++) sum ^= symbols[i] == 1;
  return sum;
}

static int minuteOf(const uint8_t *q) { return decimal(0, bits(q + 1, 3), bits(q + 5, 4)); }

bool timeIsCallSign(TimeStationId station, const uint8_t *q)
{
  const int minute = station == TIME_JJY40 || station == TIME_JJY60 ? minuteOf(q) : -1;
  return minute == 15 || minute == 45;
}

static bool leapYear(int year) { return year % 4 == 0; }    // to 2099

static bool readJjy(const uint8_t *q, int minute, int hour, int day, TimeFrame &out)
{
  if(odd(q, 12, 18) != q[36] || odd(q, 1, 8) != q[37]) return false;
  out.callSign = timeIsCallSign(TIME_JJY40, q);
  if(out.callSign)
  {
    const int start = bits(q + 50, 3), length = bits(q + 54, 2);
    if(start == 7 || !start != !length || (!start && q[53])) return false;
    // 1 stands for 7 days or longer as well as for a length that is not known.
    static const int8_t days[] = {0, 0, 2, 1};
    out.outageStart = start;
    out.outageDays = days[length];
    out.outageDaytime = q[53];
    return true;
  }
  const int year = decimal(0, bits(q + 41, 4), bits(q + 45, 4)), leap = bits(q + 53, 2);
  if(year < 0 || day > 365 + leapYear(year) || leap == 1) return false;
  const int32_t days = timeDays(2000 + year, 1, 1) + day - 1;
  if((days + 4) % 7 != bits(q + 50, 3)) return false;
  out.leap = leap == 3 ? 1 : leap == 2 ? -1 : 0;
  out.utc = (int64_t(days) * 24 + hour - 9) * 3600 + minute * 60;
  return true;
}

// The code has no parity and no weekday, only the year's length is sent twice.
static bool readWwvb(const uint8_t *q, int minute, int hour, int day, TimeFrame &out)
{
  const int year = decimal(0, bits(q + 45, 4), bits(q + 50, 4)), tenths = bits(q + 40, 4), sign = bits(q + 36, 3);
  if(year < 0 || tenths > 9 || (sign != 5 && sign != 2) || leapYear(year) != q[55] || day > 365 + q[55]) return false;
  out.utc = (int64_t(timeDays(2000 + year, 1, 1) + day - 1) * 24 + hour) * 3600 + minute * 60;
  out.leap = q[56];
  out.ut1Hundredths = sign == 5 ? 10 * tenths : -10 * tenths;
  // The first bit changes at 0:00 UTC of the day of the clocks' change, the second a day later.
  out.summer = q[58];
  out.change = q[57] - q[58];
  return true;
}

// ------------------------------------------------------------ BPC

static int quaternary(const uint8_t *symbols, int count)
{
  int value = 0;
  for(int i = 0; i < count; i++) value = value * 4 + symbols[i];
  return value;
}

static bool oddBits(const uint8_t *symbols, int count)
{
  uint8_t sum = 0;
  for(int i = 0; i < count; i++) sum ^= symbols[i];
  return (sum ^ sum >> 1) & 1;
}

static bool readBpc(const uint8_t *q, TimeFrame &out)
{
  if(oddBits(q + 1, 9) != (q[10] & 1) || oddBits(q + 11, 8) != (q[19] & 1)) return false;
  const int hour = quaternary(q + 3, 2), minute = quaternary(q + 5, 3), weekday = quaternary(q + 8, 2);
  const int day = quaternary(q + 11, 3), month = quaternary(q + 14, 2), year = 2000 + quaternary(q + 16, 3) + 64 * (q[19] >> 1);
  if(q[1] > 2 || hour > 11 || minute > 59 || day < 1 || month < 1 || month > 12) return false;
  const int32_t days = timeDays(year, month, day);
  if(days >= (month < 12 ? timeDays(year, month + 1, 1) : timeDays(year + 1, 1, 1)) || (days + 3) % 7 + 1 != weekday) return false;
  out.utc = (int64_t(days) * 24 + hour + 12 * (q[10] >> 1) - 8) * 3600 + minute * 60 + q[1] * 20;
  return true;
}

bool timeReadFrame(TimeStationId station, const uint8_t *q, TimeFrame &out)
{
  memset(&out, 0, sizeof(out));
  if(station == TIME_BPC) return readBpc(q, out);
  const int minute = minuteOf(q), hour = decimal(0, bits(q + 12, 2), bits(q + 15, 4));
  const int day = decimal(bits(q + 22, 2), bits(q + 25, 4), bits(q + 30, 4));
  if(minute < 0 || minute > 59 || hour < 0 || hour > 23 || day < 1 || day > 366) return false;
  out.dayOfYear = day;
  out.utc = hour * 3600 + minute * 60;      // of the station's day, until the date is known
  return station == TIME_WWVB ? readWwvb(q, minute, hour, day, out) : readJjy(q, minute, hour, day, out);
}
