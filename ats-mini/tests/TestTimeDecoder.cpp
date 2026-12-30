#include "../TimeDecoder.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

// ------------------------------------------------------------ codes

struct Date
{
  int year, month, day, hour, minute;
};

static constexpr int STATIONS = TIME_RBU + 1;    // that TimeDecoder reads

static int64_t epoch(const Date &d) { return ((int64_t(timeDays(d.year, d.month, d.day)) * 24 + d.hour) * 60 + d.minute) * 60; }

// Local fields of a time: weekday 1 (Monday) to 7.
struct Local
{
  int year, month, day, weekday, hour, minute;
  explicit Local(int64_t time)
  {
    const int days = time / 86400;
    hour = time % 86400 / 3600;
    minute = time % 3600 / 60;
    weekday = (days + 3) % 7 + 1;
    year = 1970;
    while(timeDays(year + 1, 1, 1) <= days) year++;
    month = 1;
    while(month < 12 && timeDays(year, month + 1, 1) <= days) month++;
    day = days - timeDays(year, month, 1) + 1;
  }
};

static void put(uint8_t *bits, int count, int value)
{
  for(int i = count - 1; i >= 0; i--, value >>= 1) bits[i] = value & 1;
}

static void putDigits(uint8_t *bits, int tens, int value)
{
  put(bits, tens, value / 10);
  put(bits + tens, 4, value % 10);
}

static void putLowFirst(uint8_t *bits, int count, int value)
{
  for(int i = 0; i < count; i++) bits[i] = value >> i & 1;
}

static uint8_t sum(const uint8_t *bits, int from, int to)
{
  uint8_t s = 0;
  for(int i = from; i <= to; i++) s ^= bits[i];
  return s;
}

struct Extra
{
  int offset = 60;          // minutes of the local time
  bool change = false, holiday = false, holidayNext = false, fault = false;
  int tenths = 0, fine = 0;
};

static void putUnary(uint8_t *bits, int tenths)
{
  for(int i = 0; i < std::abs(tenths); i++) bits[(tenths < 0 ? 8 : 0) + i] = 1;
}

// The code of the minute before `next`.
static TimeBits makeCode(TimeStationId station, int64_t next, const Extra &x)
{
  TimeBits code;
  memset(&code, 0, sizeof(code));
  for(auto &row : code.margin) for(float &m : row) m = 20;
  uint8_t *a = code.bit[0], *b = code.bit[1];
  const Local t(next + x.offset * 60);
  switch(station)
  {
    case TIME_MSF:
      a[0] = b[0] = 1;
      putDigits(a + 17, 4, t.year % 100);
      putDigits(a + 25, 1, t.month);
      putDigits(a + 30, 2, t.day);
      put(a + 36, 3, t.weekday % 7);
      putDigits(a + 39, 2, t.hour);
      putDigits(a + 45, 3, t.minute);
      put(a + 52, 8, 0x7e);
      putUnary(b + 1, x.tenths);
      b[53] = x.change;
      b[54] = !sum(a, 17, 24);
      b[55] = !sum(a, 25, 35);
      b[56] = !sum(a, 36, 38);
      b[57] = !sum(a, 39, 51);
      b[58] = x.offset == 60;
      break;
    case TIME_RBU:
      a[0] = b[0] = 1;
      putUnary(b + 1, x.tenths);
      for(int i = 0; i < std::abs(x.fine) / 2; i++) a[3 + i] = 1;
      a[7] = x.fine < 0;
      a[18] = x.offset < 0;
      putDigits(a + 19, 1, std::abs(x.offset) / 60);
      putDigits(a + 25, 4, t.year % 100);
      putDigits(a + 33, 1, t.month);
      put(a + 38, 3, t.weekday);
      putDigits(a + 41, 2, t.day);
      putDigits(a + 47, 2, t.hour);
      putDigits(a + 53, 3, t.minute);
      putDigits(b + 18, 4, (next / 86400 + 40587) % 10000 / 100);     // of the date in UTC
      putDigits(b + 26, 4, (next / 86400 + 40587) % 100);
      b[49] = sum(b, 18, 25);
      b[50] = sum(b, 26, 33);
      b[53] = sum(a, 18, 24);
      b[54] = sum(a, 25, 32);
      b[55] = sum(a, 33, 40);
      b[56] = sum(a, 41, 46);
      b[57] = sum(a, 47, 52);
      b[58] = sum(a, 53, 59);
      break;
    default:
      a[13] = station == TIME_ALS162 && x.holidayNext;
      a[14] = station == TIME_ALS162 && x.holiday;
      a[15] = x.fault;
      a[16] = x.change;
      a[17] = x.offset == 120;
      a[18] = !a[17];
      a[20] = 1;
      putLowFirst(a + 21, 4, t.minute % 10);
      putLowFirst(a + 25, 3, t.minute / 10);
      a[28] = sum(a, 21, 27);
      putLowFirst(a + 29, 4, t.hour % 10);
      putLowFirst(a + 33, 2, t.hour / 10);
      a[35] = sum(a, 29, 34);
      putLowFirst(a + 36, 4, t.day % 10);
      putLowFirst(a + 40, 2, t.day / 10);
      putLowFirst(a + 42, 3, t.weekday);
      putLowFirst(a + 45, 4, t.month % 10);
      a[49] = t.month / 10;
      putLowFirst(a + 50, 4, t.year % 10);
      putLowFirst(a + 54, 4, t.year % 100 / 10);
      a[58] = sum(a, 36, 57);
      if(station == TIME_ALS162)
      {
        int ones = 0;
        for(int i = 21; i <= 58; i++) ones += a[i];
        putLowFirst(a + 3, 4, ones / 2);
      }
  }
  return code;
}

static bool readUnsure(TimeStationId station, const TimeBits &code, TimeMinute &out)
{
  switch(station)
  {
    case TIME_MSF:    return timeMinuteMsf(code, out);
    case TIME_ALS162: return timeMinuteAls162(code, out);
    case TIME_DCF77:  return timeMinuteDcf77(code, out);
    default:          return timeMinuteRbu(code, out);
  }
}

static bool read(TimeStationId station, const TimeBits &code, TimeMinute &out)
{
  return readUnsure(station, code, out) && out.certainty >= 1;
}

static int winterOffset(TimeStationId station) { return station == TIME_MSF ? 0 : station == TIME_RBU ? 180 : 60; }

static void testMinutes()
{
  for(int s = 0; s < STATIONS; s++)
  {
    const TimeStationId station = TimeStationId(s);
    Extra x;
    x.offset = winterOffset(station);
    // The year's change, 29 February and the day after it, months' ends, both ends of the years.
    static const Date dates[] =
    {
      {2026, 12, 31, 23, 59}, {2027, 1, 1, 0, 0}, {2028, 2, 28, 23, 0}, {2028, 2, 29, 12, 34}, {2028, 3, 1, 0, 0},
      {2027, 2, 28, 23, 59}, {2027, 3, 1, 0, 0}, {2030, 11, 30, 21, 0}, {2099, 12, 31, 20, 59}, {2026, 1, 2, 3, 4}
    };
    for(const Date &date : dates)
    {
      TimeMinute m;
      assert(read(station, makeCode(station, epoch(date), x), m));
      assert(m.utc == epoch(date) && m.localMinutes == x.offset && !m.change && !m.holiday && !m.holidayNext && !m.fault);
    }
    // Every minute of two days
    for(int i = 0; i < 2880; i++)
    {
      TimeMinute m;
      const int64_t next = epoch({2028, 2, 28, 0, 0}) + 60 * i;
      assert(read(station, makeCode(station, next, x), m) && m.utc == next);
    }
  }
}

static void testClockChange()
{
  for(TimeStationId station : {TIME_MSF, TIME_ALS162, TIME_DCF77})
  {
    TimeMinute m;
    Extra x;
    const int winter = winterOffset(station);
    // The clocks go forward on 28 March 2027 and back on 31 October 2027, at 01:00 UTC.
    for(int way = 0; way < 2; way++)
    {
      const int64_t at = way ? epoch({2027, 10, 31, 1, 0}) : epoch({2027, 3, 28, 1, 0});
      x.change = true;
      x.offset = way ? winter + 60 : winter;
      for(int minutes = 1; minutes < 60; minutes++)
      {
        assert(read(station, makeCode(station, at - 60 * minutes, x), m));
        assert(m.change == (way ? -1 : 1) && m.localMinutes == x.offset && m.utc == at - 60 * minutes);
      }
      x.offset = way ? winter : winter + 60;    // the minute before the change gives the new time
      assert(read(station, makeCode(station, at, x), m));
      assert(!m.change && m.localMinutes == x.offset && m.utc == at);
      x.change = false;
      assert(read(station, makeCode(station, at + 60, x), m));
      assert(!m.change && m.localMinutes == x.offset && m.utc == at + 60);
    }
  }
}

static void testExtras()
{
  TimeMinute m;
  Extra x;
  const int64_t next = epoch({2027, 7, 13, 12, 1});
  x.offset = 120;
  x.holidayNext = true;
  assert(timeMinuteAls162(makeCode(TIME_ALS162, next, x), m) && m.holidayNext && !m.holiday);
  x.holidayNext = false;
  x.holiday = true;
  assert(timeMinuteAls162(makeCode(TIME_ALS162, next, x), m) && !m.holidayNext && m.holiday);
  x.fault = true;
  assert(timeMinuteDcf77(makeCode(TIME_DCF77, next, x), m) && m.fault && !m.holiday);
  for(int tenths = -8; tenths <= 8; tenths++)
  {
    x.tenths = tenths;
    x.offset = 0;
    assert(timeMinuteMsf(makeCode(TIME_MSF, next, x), m) && m.ut1Valid && m.ut1Hundredths == 10 * tenths);
    x.offset = 180;
    for(x.fine = -8; x.fine <= 8; x.fine += 2)
      assert(timeMinuteRbu(makeCode(TIME_RBU, next, x), m) && m.ut1Valid && m.ut1Hundredths == 10 * tenths + x.fine);
  }
  // A damaged difference costs only the difference.
  x = Extra();
  x.offset = 0;
  TimeBits code = makeCode(TIME_MSF, next, x);
  code.bit[1][5] = 1;
  assert(timeMinuteMsf(code, m) && !m.ut1Valid && m.utc == next);
}

static void testDamage()
{
  // The bits that the checks cover
  static const struct { TimeStationId station; uint8_t row, from, to; } covered[] =
  {
    {TIME_MSF, 0, 17, 59}, {TIME_MSF, 1, 54, 57}, {TIME_ALS162, 0, 17, 18}, {TIME_ALS162, 0, 20, 58}, {TIME_ALS162, 0, 3, 6},
    {TIME_DCF77, 0, 17, 18}, {TIME_DCF77, 0, 20, 58}, {TIME_RBU, 0, 18, 59}, {TIME_RBU, 1, 18, 33}, {TIME_RBU, 1, 49, 50},
    {TIME_RBU, 1, 53, 58}
  };
  const int64_t next = epoch({2027, 11, 16, 17, 38});
  TimeMinute m;
  for(const auto &c : covered)
  {
    Extra x;
    x.offset = winterOffset(c.station);
    for(int i = c.from; i <= c.to; i++)
    {
      TimeBits code = makeCode(c.station, next, x);
      code.bit[c.row][i] ^= 1;
      assert(!read(c.station, code, m));
    }
  }

  // Two uncertain bits in the group of the minute: the parity cannot tell.
  static const struct { TimeStationId station; uint8_t second; } minutes[] = {{TIME_MSF, 45}, {TIME_ALS162, 21}, {TIME_DCF77, 21}, {TIME_RBU, 53}};
  for(const auto &c : minutes)
  {
    Extra x;
    x.offset = winterOffset(c.station);
    TimeBits code = makeCode(c.station, next, x);
    code.margin[0][c.second] = 1;
    assert(read(c.station, code, m) && m.utc == next);
    code.margin[0][c.second + 3] = 1;
    assert(readUnsure(c.station, code, m) && m.certainty < 1);
  }

  // Codes with right parities and wrong contents
  Extra x;
  const int64_t bad = epoch({2025, 6, 1, 0, 0});    // before any time that can be received
  for(int s = 0; s < STATIONS; s++) assert(!read(TimeStationId(s), makeCode(TimeStationId(s), bad, x), m));
  TimeBits code = makeCode(TIME_DCF77, next, x);    // the weekday, with its parity
  code.bit[0][42] ^= 1;
  code.bit[0][58] ^= 1;
  assert(!timeMinuteDcf77(code, m));
  x.offset = 180;
  code = makeCode(TIME_RBU, next, x);               // the day number, with its parity
  code.bit[1][33] ^= 1;
  code.bit[1][50] ^= 1;
  assert(!timeMinuteRbu(code, m));
}

static void testRandomCodes()
{
  std::mt19937 random(1);
  TimeMinute m;
  for(int s = 0; s < STATIONS; s++)
  {
    int taken = 0;
    for(int i = 0; i < 10000; i++)
    {
      TimeBits code;
      for(int row = 0; row < 2; row++)
        for(int j = 0; j < 60; j++)
        {
          code.bit[row][j] = random() & 1;
          code.margin[row][j] = 20;
        }
      taken += read(TimeStationId(s), code, m);
    }
    assert(!taken);
  }
}

// ------------------------------------------------------------ signals

static constexpr double TAU = 6.283185307179586;
static constexpr float BLOCK = 0.018125942f;
static constexpr int PARTS = 16;            // steps in which a block is added up

struct Signal
{
  TimeStationId station;
  double snr;                               // dB in 1 Hz
  double hertz = 0.8;                       // the receiver's error at the carrier
  double mark = 0.317;                      // of the first second
  int64_t first = 0;                        // Unix time of the first second
  Extra extra;
  int damagedMinute = -1;                   // in which two seconds are sent as others
  bool random = false;                      // random bits, with the markers in place
  bool repeated = false;                    // the first minute's code again and again
  double fadeFrom = 0, fadeTo = 0, fadeSnr = 0;   // a time with another level
  double movedAt = 0;                       // until then the marks are 0.4 s early
};

// The carrier `u` seconds after the mark of a second with the bits a and b.
static void carrier(TimeStationId station, double u, bool a, bool b, int second, double &size, double &phase)
{
  size = 1;
  phase = 0;
  switch(station)
  {
    case TIME_MSF:
      if(u < 0.1 || (second ? (u < 0.2 && a) || (u >= 0.2 && u < 0.3 && b) : u < 0.5)) size = 0;
      break;
    case TIME_DCF77:
      if(second != 59 && u < (a ? 0.2 : 0.1)) size = 0.15;
      break;
    case TIME_ALS162:
    {
      const auto ramp = [](double v) { return v < 0 || v > 0.1 ? 0 : v < 0.025 ? 40 * v : v < 0.075 ? 2 - 40 * v : 40 * v - 4; };
      if(u >= 0.95) phase = second != 58 ? ramp(u - 0.95) : 0;     // the next second's pattern has begun
      else if(second != 59) phase = ramp(u + 0.05) + (a ? ramp(u - 0.05) : 0);
      break;
    }
    default:
    {
      const int slot = std::min(int(u * 10), 9);
      const double v = u - 0.1 * slot;
      const bool one = slot == 0 ? a : slot == 1 ? b : slot == 9 || (slot >= 7 && second == 59);
      if(v >= 0.095) size = 0;
      else if(v >= 0.01 && v < 0.09) phase = 0.698 * std::sin(TAU * (one ? 312.5 : 100) * (v - 0.01));
    }
  }
}

struct Result
{
  TimeReport report;
  double mark, markWanted;
  int64_t utcWanted;
  int firstValid;                           // seconds until the first time, -1 for none
  int wrong;                                // reports with a wrong time
  double worst;                             // error of the mark beside a time, in seconds
};

static Result receive(const Signal &s, double seconds, unsigned seed = 1)
{
  std::mt19937 random(seed);
  std::normal_distribution<float> normal(0, 1);
  std::unique_ptr<TimeDecoder> decoder(new TimeDecoder);
  decoder->begin(s.station, BLOCK);
  const int sums = TimeDecoder::sums(s.station);
  static const double tones[] = {0, 100, -100, 312.5, -312.5};
  const float usual = std::sqrt(std::pow(10, -s.snr / 10) / BLOCK / 2), faded = std::sqrt(std::pow(10, -s.fadeSnr / 10) / BLOCK / 2);
  TimeBits code;
  int64_t codeMinute = -1;
  Result result = Result();
  result.firstValid = -1;
  double told = 0;
  for(uint32_t n = 0; n * BLOCK < seconds; n++)
  {
    TimeSample out[TimeDecoder::SUMS_MOST] = {};
    for(int p = 0; p < PARTS; p++)
    {
      const double t = (n + (p + 0.5) / PARTS) * BLOCK, since = t - s.mark + (t < s.movedAt ? 0.4 : 0);
      const int64_t second = s.first + int64_t(std::floor(since)), minute = second / 60;
      if(minute != codeMinute && !(s.repeated && codeMinute >= 0))
      {
        codeMinute = minute;
        code = makeCode(s.station, (minute + 1) * 60, s.extra);
        const int number = minute - s.first / 60;
        if(number == s.damagedMinute) for(int i : {30, 40}) code.bit[0][i] ^= 1;
        if(s.random) for(auto &row : code.bit) for(uint8_t &bit : row) bit = random() & 1;
      }
      double size, phase;
      const int at = second % 60;
      carrier(s.station, since - std::floor(since), code.bit[0][at], code.bit[1][at], at, size, phase);
      for(int i = 0; i < sums; i++)
      {
        const double angle = phase + TAU * std::fmod((s.hertz - tones[i]) * t, 1.0);
        out[i].re += size * std::cos(angle) / PARTS;
        out[i].im += size * std::sin(angle) / PARTS;
      }
    }
    const float noise = n * BLOCK >= s.fadeFrom && n * BLOCK < s.fadeTo ? faded : usual;
    for(int i = 0; i < sums; i++)
    {
      out[i].re += noise * normal(random);
      out[i].im += noise * normal(random);
    }
    decoder->block(n, out);

    const double now = (n + 1.0) * BLOCK;
    if(now < told + 0.25) continue;
    told = now;
    result.report = decoder->report(now);
    result.mark = decoder->mark();
    result.markWanted = std::floor(result.mark - s.mark + 0.5) + s.mark;
    result.utcWanted = s.first + std::llround(result.mark - s.mark);
    if(!result.report.valid) continue;
    if(result.firstValid < 0) result.firstValid = now;
    result.worst = std::max(result.worst, std::fabs(result.mark - result.markWanted));
    if(result.report.utc != result.utcWanted) result.wrong++;
  }
  // The time ends an hour after its last mark.
  if(result.report.valid) assert(decoder->report(decoder->mark() + 3599).valid && !decoder->report(decoder->mark() + 3601).valid);
  return result;
}

static void testSignals()
{
  // The levels leave RBU less room than the others.
  static const struct { TimeStationId station; double snr; } stations[] = {{TIME_MSF, 28}, {TIME_ALS162, 32}, {TIME_DCF77, 25}, {TIME_RBU, 27}};
  for(const auto &c : stations)
    for(double hertz : {-3.2, 0.0, 2.1})
    {
      Signal s;
      s.station = c.station;
      s.snr = c.snr;
      s.hertz = hertz;
      s.first = epoch({2027, 12, 31, 22, 58}) + 23;     // the first whole minute begins at 37 s
      s.extra.offset = winterOffset(c.station);
      s.extra.tenths = -3;
      s.extra.fine = 4;
      s.extra.holidayNext = s.extra.fault = true;
      const Result r = receive(s, 250);
      assert(r.report.heard && r.report.valid && !r.wrong);
      assert(std::abs(r.report.snr - s.snr) <= 3);
      assert(r.firstValid > 97 && r.firstValid <= 160);
      assert(std::fabs(r.mark - r.markWanted) < 0.005);
      assert(r.report.localMinutes == s.extra.offset && !r.report.change);
      assert(r.report.holidayNext == (c.station == TIME_ALS162) && !r.report.holiday);
      assert(r.report.fault == (c.station == TIME_DCF77));
      assert(r.report.ut1Valid == (c.station == TIME_MSF || c.station == TIME_RBU));
      if(r.report.ut1Valid) assert(r.report.ut1Hundredths == (c.station == TIME_MSF ? -30 : -26));

      // The present minute as it was sent
      const int64_t now = s.first + int64_t(std::floor(250 - s.mark));
      const TimeBits code = makeCode(c.station, (now / 60 + 1) * 60, s.extra);
      assert(std::abs(r.report.second - now % 60) <= 1);
      int seen = 0;
      for(int i = 0; i < 60; i++)
      {
        if(r.report.code[i] == 255) continue;
        seen++;
        const bool two = c.station == TIME_MSF || c.station == TIME_RBU;
        const int wanted = c.station == TIME_MSF && !i ? 2 : code.bit[0][i] + (two ? 2 * code.bit[1][i] : 0);
        assert(r.report.code[i] == wanted);
      }
      assert(seen >= r.report.second - 4 && seen <= r.report.second + 1);
    }
}

static void testDamagedSignals()
{
  // Two seconds sent wrong: that minute gives no time, the next one does.
  for(int i = 0; i < STATIONS; i++)
  {
    Signal s;
    s.station = TimeStationId(i);
    s.snr = 35;
    s.first = epoch({2028, 2, 29, 11, 0});
    s.extra.offset = winterOffset(s.station);
    assert(receive(s, 130).firstValid > 119);     // the first minute has no complete first second
    s.damagedMinute = 1;
    const Result r = receive(s, 190);
    assert(r.firstValid > 179 && !r.wrong);
  }
}

static void testClockError()
{
  // 120 parts in a million at the carrier
  static const struct { TimeStationId station; double snr, hertz; } stations[] = {{TIME_MSF, 28, 7.2}, {TIME_ALS162, 35, 19.4}, {TIME_DCF77, 28, 9.3}, {TIME_RBU, 28, 8}};
  for(const auto &c : stations)
    for(int sign : {-1, 1})
    {
      Signal s;
      s.station = c.station;
      s.snr = c.snr;
      s.hertz = sign * c.hertz;
      s.first = epoch({2027, 5, 5, 5, 5}) + 23;
      s.extra.offset = winterOffset(c.station);
      const Result r = receive(s, 170);
      assert(r.report.valid && !r.wrong);
    }
}

static void testMovedMarks()
{
  // The seconds were found at a wrong place: they are looked for again.
  for(int i = 0; i < STATIONS; i++)
  {
    Signal s;
    s.station = TimeStationId(i);
    s.snr = 35;
    s.first = epoch({2027, 5, 5, 5, 5}) + 23;
    s.extra.offset = winterOffset(s.station);
    s.movedAt = 30;
    const Result r = receive(s, 240);
    assert(r.report.valid && !r.wrong);
  }
}

static void testFade()
{
  // Marks found in the noise must not move the time that was read before.
  for(int i = 0; i < STATIONS; i++)
    for(double level : {10, 13, 16})
      for(unsigned seed = 1; seed <= 3; seed++)
      {
        Signal s;
        s.station = TimeStationId(i);
        s.snr = 33;
        s.first = epoch({2027, 5, 5, 5, 5}) + 23;
        s.extra.offset = winterOffset(s.station);
        s.fadeFrom = 200;
        s.fadeTo = 800;
        s.fadeSnr = level;
        const Result r = receive(s, 1000, seed);
        assert(r.report.valid && !r.wrong && r.worst < 0.03);
      }
}

static void testUnsureMinutes()
{
  // One minute is seldom certain enough, but the next ones say the same.
  static const struct { TimeStationId station; double snr; } stations[] = {{TIME_MSF, 21}, {TIME_ALS162, 27}, {TIME_DCF77, 22}};
  for(const auto &c : stations)
  {
    int offered = 0, first = 0;
    for(unsigned seed = 1; seed <= 5; seed++)
    {
      Signal s;
      s.station = c.station;
      s.snr = c.snr;
      s.first = epoch({2027, 12, 31, 22, 53}) + 23;
      s.extra.offset = winterOffset(c.station);
      const Result r = receive(s, 600, seed);
      assert(!r.wrong);
      offered += r.firstValid >= 0;
      first += r.firstValid >= 0 && r.firstValid < 110;
    }
    assert(offered >= 4 && first <= 2);
  }
}

static void testWeakRbu()
{
  // Too weak for one minute: several are added up, also over the midnights of
  // Moscow and of UTC.
  for(const Date &start : {Date{2027, 5, 5, 5, 5}, Date{2027, 12, 31, 20, 53}, Date{2027, 12, 31, 23, 53}})
  {
    Signal s;
    s.station = TIME_RBU;
    s.first = epoch(start) + 23;
    s.extra.offset = 180;
    s.extra.tenths = -1;
    for(unsigned seed = 115; seed <= 117; seed++)
    {
      s.snr = 20;
      const Result r = receive(s, 1200, seed);
      assert(r.report.valid && !r.wrong && r.firstValid > 150);
      s.snr = 18;                           // the marks are often unclear
      assert(!receive(s, 1200, seed).wrong);
    }
  }
}

static void testItemsEnd()
{
  // A holiday tomorrow is one today after the station's midnight, for a day.
  TimeReport r = TimeReport();
  r.localMinutes = 60;
  r.holidayNext = true;
  r.itemsUtc = epoch({2027, 12, 31, 22, 30});
  timeItemsEnd(TIME_ALS162, r, epoch({2027, 12, 31, 22, 59}) + 59);
  assert(!r.holiday && r.holidayNext);
  TimeReport later = r;
  timeItemsEnd(TIME_ALS162, r, epoch({2027, 12, 31, 23, 0}));
  assert(r.holiday && !r.holidayNext);
  timeItemsEnd(TIME_ALS162, r, epoch({2028, 1, 1, 22, 59}));
  assert(r.holiday);
  timeItemsEnd(TIME_ALS162, r, epoch({2028, 1, 1, 23, 0}));
  assert(!r.holiday);
  timeItemsEnd(TIME_ALS162, later, epoch({2028, 1, 1, 23, 0}));
  assert(!later.holiday && !later.holidayNext);

  // The clocks change at the hour's end, and with them the local time.
  for(int change : {-1, 1})
  {
    r = TimeReport();
    r.localMinutes = 60;
    r.change = change;
    r.itemsUtc = epoch({2027, 3, 28, 0, 0});
    timeItemsEnd(TIME_DCF77, r, epoch({2027, 3, 28, 0, 59}) + 59);
    assert(r.change == change && r.localMinutes == 60);
    for(int minute : {0, 1})
    {
      timeItemsEnd(TIME_DCF77, r, epoch({2027, 3, 28, 1, minute}));
      assert(!r.change && r.localMinutes == 60 + 60 * change);
    }
    // WWVB has it for the day.
    r = TimeReport();
    r.change = change;
    r.summer = change < 0;
    r.itemsUtc = epoch({2027, 3, 14, 0, 5});
    timeItemsEnd(TIME_WWVB, r, epoch({2027, 3, 14, 23, 59}));
    assert(r.change == change && r.summer == (change < 0));
    timeItemsEnd(TIME_WWVB, r, epoch({2027, 3, 15, 0, 0}));
    assert(!r.change && r.summer == (change > 0) && !r.localMinutes);
  }

  // An outage has begun by the end of the announced day in Japan or hour. It is
  // kept for the longest time after that, or until the station is heard.
  static const struct { int start; Date last, begun; } outages[] =
  {
    {1, {2027, 5, 12, 14, 59}, {2027, 5, 12, 15, 0}}, {2, {2027, 5, 11, 14, 59}, {2027, 5, 11, 15, 0}}, {3, {2027, 5, 7, 14, 59}, {2027, 5, 7, 15, 0}},
    {4, {2027, 5, 6, 5, 59}, {2027, 5, 6, 6, 0}}, {5, {2027, 5, 5, 17, 59}, {2027, 5, 5, 18, 0}}, {6, {2027, 5, 5, 7, 59}, {2027, 5, 5, 8, 0}}
  };
  for(const auto &o : outages)
  {
    // Not known, under 2 days, 2 to 6 days, 7 days or longer
    static const int longest[] = {0, 2, 6, 0};
    for(int length = 0; length < 4; length++)
    {
      TimeReport sent = TimeReport();
      sent.localMinutes = 540;
      sent.outageStart = o.start;
      sent.outageDays = length;
      sent.outageDaytime = true;
      sent.itemsUtc = epoch({2027, 5, 5, 5, 45});
      const int64_t end = epoch(o.begun) + (longest[length] ? longest[length] : 60) * 86400LL;
      r = sent;
      for(int64_t utc : {epoch(o.last), epoch(o.begun), end - 1})
      {
        timeItemsEnd(TIME_JJY40, r, utc);
        assert(r.outageStart == o.start && r.outageDays == length && r.outageDaytime);
      }
      timeItemsEnd(TIME_JJY40, r, end);
      assert(!r.outageStart == (longest[length] != 0));
      if(longest[length]) assert(!r.outageDays && !r.outageDaytime);

      r = sent;
      r.heard = true;
      timeItemsEnd(TIME_JJY40, r, epoch(o.last));
      assert(r.outageStart == o.start && r.outageDays == length && r.outageDaytime);
      timeItemsEnd(TIME_JJY40, r, epoch(o.begun));
      assert(!r.outageStart && !r.outageDays && !r.outageDaytime);
    }
  }
}

// Numbers that go back or jump far ahead: the time by the old ones ends, and
// no call may take long.
static void testNumbers()
{
  for(int i = 0; i < STATIONS; i++)
  {
    const std::unique_ptr<TimeDecoder> decoder(new TimeDecoder);
    decoder->begin(TimeStationId(i), BLOCK);
    const auto feed = [&](uint32_t from, int count)
    {
      const TimeSample sums[TimeDecoder::SUMS_MOST] = {{100, 0}, {1, 0}, {0, 1}, {1, 1}, {2, 1}};
      for(int i = 0; i < count; i++) decoder->block(from + i, sums);
      decoder->report(double(from) * BLOCK);
    };
    for(uint32_t from : {0u, 65500u, 7000u, 4294941083u, 4294967200u, 500u, 1u << 29, 536000000u, 0u}) feed(from, 7000);
    assert(!decoder->report(7000 * BLOCK).valid);
  }
}

static void testNoise()
{
  // Noise alone, and a carrier with random bits in a frame that is right.
  for(int i = 0; i < STATIONS; i++)
  {
    Signal s;
    s.station = TimeStationId(i);
    s.extra.offset = winterOffset(s.station);
    s.first = epoch({2027, 5, 5, 5, 5});
    s.snr = -20;
    Result r = receive(s, 1800);
    assert(!r.report.heard && r.firstValid < 0);
    s.random = true;
    for(bool repeated : {false, true})
      for(double snr : {15, 20, 40})
      {
        s.snr = snr;
        s.repeated = repeated;
        assert(receive(s, 1800).firstValid < 0);
      }
  }
}

int main()
{
  testMinutes();
  testClockChange();
  testExtras();
  testDamage();
  testRandomCodes();
  testSignals();
  testDamagedSignals();
  testClockError();
  testMovedMarks();
  testFade();
  testUnsureMinutes();
  testWeakRbu();
  testItemsEnd();
  testNumbers();
  testNoise();
  puts("Time decoder tests passed");
}
