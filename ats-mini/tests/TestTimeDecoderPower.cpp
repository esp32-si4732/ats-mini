#include "../TimeDecoderPower.h"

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

static int64_t epoch(const Date &d) { return ((int64_t(timeDays(d.year, d.month, d.day)) * 24 + d.hour) * 60 + d.minute) * 60; }

struct Extra
{
  int tenths = -3;                          // WWVB: UT1 less UTC
  bool today = false, tomorrow = false;     // WWVB: summer time at the end and at the start of this UTC day
  int leap = 0;
  int outageStart = 0, outageLength = 0;    // JJY: as sent
  bool outageDaytime = false;
};

static const TimeStationId codes[] = {TIME_WWVB, TIME_JJY40, TIME_JJY60, TIME_BPC};

static bool isJjy(TimeStationId station) { return station == TIME_JJY40 || station == TIME_JJY60; }
static int zoneOf(TimeStationId station) { return station == TIME_WWVB ? 0 : station == TIME_BPC ? 480 : 540; }
static int lengthOf(TimeStationId station) { return station == TIME_BPC ? 20 : 60; }

// Bits of a value, the most significant first.
static void put(uint8_t *symbols, int count, int value)
{
  for(int i = count - 1; i >= 0; i--, value >>= 1) symbols[i] = value & 1;
}

static uint8_t ones(const uint8_t *symbols, int from, int to)
{
  uint8_t sum = 0;
  for(int i = from; i <= to; i++) sum ^= symbols[i] & 1;
  return sum;
}

static void putFours(uint8_t *symbols, int count, int value)
{
  for(int i = count - 1; i >= 0; i--, value >>= 2) symbols[i] = value & 3;
}

static uint8_t onesFours(const uint8_t *symbols, int count)
{
  int sum = 0;
  for(int i = 0; i < count; i++) sum += (symbols[i] & 1) + (symbols[i] >> 1);
  return sum & 1;
}

static constexpr uint8_t MARKER = 2, NO_DROP = 4;

// The frame that begins at a time.
static std::vector<uint8_t> makeFrame(TimeStationId station, int64_t start, const Extra &x)
{
  const int64_t local = start + 60 * zoneOf(station);
  const int days = local / 86400, hour = local % 86400 / 3600, minute = local % 3600 / 60;
  int year = 1970, month = 1;
  while(timeDays(year + 1, 1, 1) <= days) year++;
  while(month < 12 && timeDays(year, month + 1, 1) <= days) month++;
  const int day = days - timeDays(year, month, 1) + 1, yearDay = days - timeDays(year, 1, 1) + 1, weekday = (days + 4) % 7;

  std::vector<uint8_t> code(lengthOf(station), 0);
  uint8_t *const q = code.data();
  if(station == TIME_BPC)
  {
    q[0] = NO_DROP;
    q[1] = local % 60 / 20;
    putFours(q + 3, 2, hour % 12);
    putFours(q + 5, 3, minute);
    putFours(q + 8, 2, weekday ? weekday : 7);
    q[10] = (hour >= 12) * 2 + onesFours(q + 1, 9);
    putFours(q + 11, 3, day);
    putFours(q + 14, 2, month);
    putFours(q + 16, 3, year % 100 % 64);
    q[19] = year % 100 / 64 * 2 + onesFours(q + 11, 8);
    return code;
  }
  for(int i = 9; i < 60; i += 10) q[i] = MARKER;
  q[0] = MARKER;
  put(q + 1, 3, minute / 10);
  put(q + 5, 4, minute % 10);
  put(q + 12, 2, hour / 10);
  put(q + 15, 4, hour % 10);
  put(q + 22, 2, yearDay / 100);
  put(q + 25, 4, yearDay / 10 % 10);
  put(q + 30, 4, yearDay % 10);
  if(station == TIME_WWVB)
  {
    put(q + 36, 3, x.tenths < 0 ? 2 : 5);
    put(q + 40, 4, std::abs(x.tenths));
    put(q + 45, 4, year % 100 / 10);
    put(q + 50, 4, year % 10);
    q[55] = year % 4 == 0;
    q[56] = x.leap != 0;
    q[57] = x.today;
    q[58] = x.tomorrow;
    return code;
  }
  q[36] = ones(q, 12, 18);
  q[37] = ones(q, 1, 8);
  if(minute == 15 || minute == 45)
  {
    // The call sign in Morse code, about the same as this
    for(int i = 40; i < 49; i++) q[i] = i % 3;
    put(q + 50, 3, x.outageStart);
    q[53] = x.outageDaytime;
    put(q + 54, 2, x.outageLength);
    return code;
  }
  put(q + 41, 4, year % 100 / 10);
  put(q + 45, 4, year % 10);
  put(q + 50, 3, weekday);
  put(q + 53, 2, x.leap > 0 ? 3 : x.leap < 0 ? 2 : 0);
  return code;
}

static bool read(TimeStationId station, const std::vector<uint8_t> &code, TimeFrame &out) { return timeReadFrame(station, code.data(), out); }

static void testFrames()
{
  static const Date dates[] =
  {
    {2026, 12, 31, 23, 59}, {2027, 1, 1, 0, 0}, {2028, 2, 28, 23, 59}, {2028, 2, 29, 12, 34}, {2028, 3, 1, 0, 0}, {2028, 2, 29, 15, 1},
    {2027, 2, 28, 23, 59}, {2027, 3, 1, 0, 0}, {2028, 12, 31, 14, 58}, {2063, 12, 31, 15, 58}, {2064, 1, 1, 0, 1}, {2099, 12, 30, 20, 59}
  };
  TimeFrame f;
  for(TimeStationId station : codes)
  {
    const Extra x;
    for(const Date &date : dates)
      for(int i = 0; i < 60; i += lengthOf(station))
      {
        const std::vector<uint8_t> code = makeFrame(station, epoch(date) + i, x);
        assert(read(station, code, f) && f.utc == epoch(date) + i && !f.callSign);
        for(size_t j = 0; j < code.size(); j++)
        {
          const uint8_t fixed = timeFixedSymbol(station, j, false);
          assert(fixed == TIME_SYMBOL_ANY || fixed == code[j]);
        }
      }
    // Every frame of three days
    for(int64_t t = epoch({2028, 2, 28, 0, 0}); t < epoch({2028, 3, 2, 0, 0}); t += lengthOf(station))
    {
      const bool callSign = isJjy(station) && (t / 60 % 60 == 15 || t / 60 % 60 == 45);
      const std::vector<uint8_t> code = makeFrame(station, t, x);
      assert(read(station, code, f) && f.callSign == callSign && timeIsCallSign(station, code.data()) == callSign);
      const int64_t local = t + 9 * 3600;
      assert(callSign ? f.utc == local % 86400 && f.dayOfYear == timeDayOfYear(local / 86400) : f.utc == t);
    }
  }
}

static void testExtras()
{
  TimeFrame f;
  Extra x;
  const int64_t t = epoch({2027, 7, 13, 12, 1}), call = epoch({2027, 7, 13, 12, 45});
  for(x.tenths = -9; x.tenths <= 9; x.tenths++) assert(read(TIME_WWVB, makeFrame(TIME_WWVB, t, x), f) && f.ut1Hundredths == 10 * x.tenths);
  // Summer time: winter, the day it starts, summer, the day it ends
  static const struct { bool today, tomorrow, summer; int change; } days[] = {{false, false, false, 0}, {true, false, false, 1}, {true, true, true, 0}, {false, true, true, -1}};
  x = Extra();
  for(const auto &d : days)
  {
    x.today = d.today;
    x.tomorrow = d.tomorrow;
    assert(read(TIME_WWVB, makeFrame(TIME_WWVB, t, x), f) && f.summer == d.summer && f.change == d.change);
  }
  for(x.leap = -1; x.leap <= 1; x.leap++) assert(read(TIME_JJY40, makeFrame(TIME_JJY40, t, x), f) && f.leap == x.leap);
  x.leap = 1;
  assert(read(TIME_WWVB, makeFrame(TIME_WWVB, t, x), f) && f.leap == 1);
  // Every outage
  static const int lengths[] = {0, 0, 2, 1};    // in the report, by the code
  for(x.outageStart = 0; x.outageStart < 8; x.outageStart++)
    for(x.outageLength = 0; x.outageLength < 4; x.outageLength++)
      for(int daytime = 0; daytime < 2; daytime++)
      {
        x.outageDaytime = daytime;
        const bool right = x.outageStart == 0 ? !x.outageLength && !daytime : x.outageStart < 7 && x.outageLength;
        assert(read(TIME_JJY60, makeFrame(TIME_JJY60, call, x), f) == right);
        if(right) assert(f.callSign && f.outageStart == x.outageStart && f.outageDays == lengths[x.outageLength] && f.outageDaytime == x.outageDaytime);
      }
}

static void testDamage()
{
  // The seconds that the checks cover
  static const struct { TimeStationId station; int from, to; } covered[] =
    {{TIME_JJY40, 1, 8}, {TIME_JJY40, 12, 18}, {TIME_JJY40, 22, 33}, {TIME_JJY40, 36, 37}, {TIME_JJY40, 41, 52}, {TIME_WWVB, 36, 38}, {TIME_WWVB, 55, 55}, {TIME_BPC, 1, 1}, {TIME_BPC, 3, 19}};
  TimeFrame f;
  const Extra x;
  const int64_t t = epoch({2027, 11, 16, 17, 38});
  for(const auto &c : covered)
    for(int i = c.from; i <= c.to; i++)
    {
      std::vector<uint8_t> code = makeFrame(c.station, t, x);
      if(code[i] == MARKER && c.station != TIME_BPC) continue;
      code[i] ^= 1;
      if(timeFixedSymbol(c.station, i, false) == TIME_SYMBOL_ANY) assert(!read(c.station, code, f));
    }
  // Day 366 of a year of 365 days
  std::vector<uint8_t> code = makeFrame(TIME_WWVB, epoch({2028, 12, 31, 3, 4}), x), other = makeFrame(TIME_WWVB, t, x);
  std::copy(other.begin() + 45, other.end(), code.begin() + 45);
  assert(!read(TIME_WWVB, code, f));
}

// ------------------------------------------------------------ signals

static constexpr double TAU = 6.283185307179586;
static constexpr float BLOCK = 0.018125942f;
static constexpr int PARTS = 16;            // steps in which a block is added up

struct Signal
{
  TimeStationId station;                    // that sends
  double snr;                               // dB in 1 Hz
  TimeStationId decoder;
  double hertz = 0.8;                       // the receiver's error at the carrier
  double fast = 0;                          // how much faster its clock runs
  double mark = 0.317;                      // of the first second
  int64_t first = 0;                        // Unix time of the first second
  Extra extra;
  double damage = 0;                        // chance of each second to be sent as another
  double movedAt = 0;                       // until then the marks are 0.4 s early
  double lost = 0;                          // chance of each block to be lost
  double lostFrom = 0, lostTo = 0;          // no blocks between these times
  double jumpAt = 1e9;                      // from then on the code is this many seconds ahead
  int jump = 0;
  bool still = false;                       // no code, the carrier stays
  Signal(TimeStationId s, double level, int64_t start) : station(s), snr(level), decoder(s), first(start) {}
};

struct Sender
{
  const Signal &s;
  std::mt19937 random;
  int64_t frameStart = -1, second = -1;
  std::vector<uint8_t> frame;
  uint8_t symbol = 0;
  bool negative = false;                    // WWVB: the carrier's sign
  Sender(const Signal &signal, unsigned seed) : s(signal), random(seed) {}

  // The carrier at a time since the first mark.
  double operator()(double since, double t)
  {
    if(s.still) return 1;
    int64_t now = s.first + int64_t(std::floor(since));
    const double u = since - std::floor(since);
    if(t >= s.jumpAt) now += s.jump;
    if(now != second)
    {
      second = now;
      const int length = lengthOf(s.station);
      if(now - now % length != frameStart || frame.empty())
      {
        frameStart = now - now % length;
        frame = makeFrame(s.station, frameStart, s.extra);
      }
      symbol = frame[now - frameStart];
      const int count = s.station == TIME_BPC ? 5 : 3;
      if(s.damage > 0 && std::uniform_real_distribution<>()(random) < s.damage) symbol = (symbol + 1 + random() % (count - 1)) % count;
      flip = s.station == TIME_WWVB && (random() & 1);
    }
    if(u >= 0.1) negative = flip;
    double size = 1;
    if(s.station == TIME_WWVB) size = u < (symbol == 0 ? 0.2 : symbol == 1 ? 0.5 : 0.8) ? 0.141 : 1;
    else if(s.station == TIME_BPC) size = symbol != NO_DROP && u < 0.1 * (symbol + 1) ? 0.316 : 1;
    else size = u < (symbol == 0 ? 0.8 : symbol == 1 ? 0.5 : 0.2) ? 1 : 0.316;
    return negative ? -size : size;
  }
  bool flip = false;
};

struct Result
{
  TimeReport report;
  double mark, markWanted;
  int firstValid = -1;                      // seconds until the first time, -1 for none
  int wrong = 0;                            // reports with a wrong time
  int heard = 0, reports = 0, valid = 0;
};

static Result receive(const Signal &s, double seconds, unsigned seed = 1)
{
  Sender send(s, seed);
  std::mt19937 random(seed + 1000);
  std::normal_distribution<float> normal(0, 1);
  std::uniform_real_distribution<> chance;
  std::unique_ptr<TimeDecoderPower> decoder(new TimeDecoderPower);
  decoder->begin(s.decoder, BLOCK);
  const float noise = std::sqrt(std::pow(10, -s.snr / 10) / BLOCK / 2);
  Result result;
  double told = 0;
  for(uint32_t n = 0; n * BLOCK < seconds; n++)
  {
    double size = 0;
    const double start = double(n) * BLOCK / (1 + s.fast), length = BLOCK / (1 + s.fast);
    for(int p = 0; p < PARTS; p++)
    {
      const double t = start + (p + 0.5) / PARTS * length;
      size += send(t - s.mark + (t < s.movedAt ? 0.4 : 0), t) / PARTS;
    }
    const double angle = TAU * std::fmod(s.hertz * (start + length / 2), 1.0);
    TimeSample sum = {float(size * std::cos(angle)) + noise * normal(random), float(size * std::sin(angle)) + noise * normal(random)};
    if((s.lost > 0 && chance(random) < s.lost) || (start >= s.lostFrom && start < s.lostTo)) continue;
    decoder->block(n, &sum);

    const double now = (n + 1.0) * BLOCK;
    if(now < told + 0.25) continue;
    told = now;
    result.report = decoder->report(now);
    result.mark = decoder->mark();
    result.reports++;
    result.heard += result.report.heard;
    result.valid += result.report.valid;
    if(result.mark < 0) continue;
    const double since = result.mark / (1 + s.fast) - s.mark;
    result.markWanted = (std::floor(since + 0.5) + s.mark) * (1 + s.fast);
    if(!result.report.valid) continue;
    if(result.firstValid < 0) result.firstValid = now;
    if(result.report.utc != s.first + std::llround(since) + (now > s.jumpAt ? s.jump : 0)) result.wrong++;
  }
  // The time ends an hour after its last mark.
  if(result.report.valid) assert(decoder->report(decoder->mark() + 3599).valid && !decoder->report(decoder->mark() + 3601).valid);
  return result;
}

// Levels at which nearly every minute is read.
static double levelOf(TimeStationId station) { return station == TIME_BPC ? 32 : 28; }
// Seconds until the time after the first frame begins, at the most.
static int waitOf(TimeStationId station) { return station == TIME_BPC ? 65 : 125; }

static void testSignals()
{
  for(TimeStationId station : codes)
    for(double hertz : {-9.0, 0.0, 9.0})
    {
      Signal s(station, levelOf(station), epoch({2027, 12, 31, 22, 58}) + 23);
      s.hertz = hertz;
      s.extra.today = true;
      const Result r = receive(s, 290);
      assert(r.report.heard && r.report.valid && !r.wrong);
      assert(std::abs(r.report.snr - s.snr) <= 3);
      assert(r.firstValid > (station == TIME_BPC ? 57 : 157) && r.firstValid <= 40 + waitOf(station));
      assert(std::fabs(r.mark - r.markWanted) < 0.015);
      assert(r.report.localMinutes == zoneOf(station));
      assert(r.report.change == (station == TIME_WWVB) && !r.report.summer);
      assert(r.report.ut1Valid == (station == TIME_WWVB));
      if(r.report.ut1Valid) assert(r.report.ut1Hundredths == -30);

      // The present minute as it was sent
      const int64_t now = s.first + int64_t(std::floor(290 - s.mark)), minute = now - now % 60;
      assert(std::abs(r.report.second - now % 60) <= 1);
      int seen = 0;
      for(int i = 0; i < 60; i++)
      {
        if(r.report.code[i] == 255) continue;
        seen++;
        const int length = lengthOf(station);
        const uint8_t wanted = makeFrame(station, minute + i - i % length, s.extra)[i % length];
        assert(r.report.code[i] == (wanted == NO_DROP ? 0 : wanted));
      }
      assert(seen >= r.report.second - 4 && seen <= r.report.second + 1);
    }
}

static void testStarts()
{
  // Every second of the minute, at any place in the second
  for(TimeStationId station : codes)
    for(int i = 0; i < 60; i++)
    {
      Signal s(station, 35, epoch({2028, 2, 29, 23, 57}) + i);
      s.mark = std::fmod(0.05 + 0.617 * i, 1.0);
      const Result r = receive(s, 200, i + 1);
      const int length = lengthOf(station);
      assert(r.report.valid && !r.wrong && r.firstValid <= (length - i % length) % length + waitOf(station) + 1);
    }
}

static void testMinutePlace()
{
  // The present second is known before the time is.
  for(TimeStationId station : codes)
  {
    Signal s(station, 35, epoch({2027, 5, 5, 5, 5}) + 45);
    const Result r = receive(s, 40);
    const int64_t now = s.first + int64_t(std::floor(40 - s.mark));
    assert(r.report.heard && !r.report.valid && r.report.second == now % 60);
  }
}

static void testOutages()
{
  // Kept after the call sign's minute, which also shows no call sign as code.
  Signal s(TIME_JJY40, 32, epoch({2027, 5, 5, 5, 42}) + 30);
  s.extra.outageStart = 3;
  s.extra.outageLength = 2;
  s.extra.outageDaytime = true;
  Result r = receive(s, 145);
  assert(r.report.valid == false && r.report.outageStart == 0);
  r = receive(s, 202);
  assert(r.report.valid && !r.wrong && r.report.outageStart == 0 && r.report.second == 51);
  for(int i = 40; i < 49; i++) assert(r.report.code[i] == 255);
  r = receive(s, 360);
  assert(r.report.valid && !r.wrong && r.report.outageStart == 3 && r.report.outageDays == 2 && r.report.outageDaytime);
  // The call sign's minute alone gives no time and no outage.
  s.first = epoch({2027, 5, 5, 5, 44}) + 30;
  r = receive(s, 95);
  assert(!r.report.valid && !r.report.outageStart);
}

static void testClock()
{
  // 150 parts in a million, over more than half a second of drift
  for(TimeStationId station : codes)
    for(int sign : {-1, 1})
    {
      Signal s(station, 32, epoch({2027, 12, 31, 14, 20}) + 23);
      s.fast = sign * 150e-6;
      s.hertz = sign * 9;
      const Result r = receive(s, 5400);
      assert(r.report.valid && !r.wrong && r.valid > 0.95 * r.reports);
      assert(std::fabs(r.mark - r.markWanted) < 0.025);
    }
}

static void testLostBlocks()
{
  for(TimeStationId station : codes)
  {
    // One in fifty
    Signal s(station, 35, epoch({2027, 5, 5, 5, 5}) + 23);
    s.lost = 0.02;
    Result r = receive(s, 400);
    assert(r.report.valid && !r.wrong && r.firstValid <= 40 + 2 * waitOf(station));
    // A gap: the time goes on after it.
    for(double gap : {0.7, 1.9, 2.5, 40.0, 1000.0})
    {
      s.lost = 0;
      s.lostFrom = 250;
      s.lostTo = 250 + gap;
      r = receive(s, 250 + gap + 200);
      assert(r.report.heard && r.report.valid && !r.wrong && r.valid > 0.95 * (r.reports - 4 * r.firstValid));
    }
  }
}

static void testLongGap()
{
  // More than an hour without blocks: the time is read anew.
  for(TimeStationId station : codes)
  {
    Signal s(station, 35, epoch({2027, 5, 5, 5, 5}) + 23);
    s.lostFrom = 250;
    s.lostTo = 4000;
    Result r = receive(s, 4010);
    assert(!r.wrong && !r.report.valid);
    r = receive(s, 4400);
    assert(!r.wrong && r.report.valid);
  }
}

static void testMovedMarks()
{
  // The marks move: they are followed, and no time is lost for good.
  for(TimeStationId station : codes)
  {
    Signal s(station, 35, epoch({2027, 5, 5, 5, 5}) + 23);
    s.movedAt = 30;
    const Result r = receive(s, 300);
    assert(r.report.valid && !r.wrong);
  }
}

static void testOtherTime()
{
  // The station's time is 7 minutes ahead from one moment on. The old time goes
  // when frames that agree tell another, and that one needs one more.
  for(TimeStationId station : codes)
  {
    Signal s(station, 35, epoch({2027, 5, 5, 5, 5}));
    s.jumpAt = 240 + s.mark;
    s.jump = 420;
    const Result r = receive(s, 540);
    assert(r.report.valid && r.report.utc == s.first + std::llround(r.mark - s.mark) + s.jump);
    // The old time is still told until then.
    assert(r.wrong > 0 && r.wrong <= 4 * (station == TIME_BPC ? 48 : 128));
    assert(r.valid < r.reports - 4 * r.firstValid);
  }
}

static void testDamagedSignals()
{
  // One second in 25 is sent as another: few frames are read, none wrong.
  for(TimeStationId station : codes)
  {
    Signal s(station, 35, epoch({2028, 2, 29, 11, 0}));
    s.damage = 0.04;
    for(unsigned seed = 1; seed <= 3; seed++) assert(!receive(s, 3600, seed).wrong);
  }
}

static void testWeakSignals()
{
  static const struct { TimeStationId station; double snr; } levels[] = {{TIME_WWVB, 23}, {TIME_JJY40, 23}, {TIME_BPC, 26}};
  for(const auto &c : levels)
  {
    int offered = 0;
    for(unsigned seed = 1; seed <= 5; seed++)
    {
      const Result r = receive(Signal(c.station, c.snr, epoch({2027, 12, 31, 22, 53}) + 23), 900, seed);
      assert(!r.wrong);
      offered += r.firstValid >= 0;
    }
    assert(offered >= 4);
  }
}

// Numbers that go back or jump far ahead: the time by the old ones ends, and
// no call may take long.
static void testNumbers()
{
  for(TimeStationId station : codes)
  {
    const std::unique_ptr<TimeDecoderPower> decoder(new TimeDecoderPower);
    decoder->begin(station, BLOCK);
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
  for(TimeStationId decoder : codes)
  {
    Signal s(decoder, -20, epoch({2027, 5, 5, 5, 5}));
    Result r = receive(s, 1800);
    assert(!r.heard && r.firstValid < 0);
    s.still = true;
    s.snr = 35;
    assert(receive(s, 1800).firstValid < 0);
    // The other stations' codes give no time, and on 60 kHz they are not taken
    // for the station.
    for(TimeStationId station : codes)
    {
      if(station == decoder || (isJjy(station) && isJjy(decoder))) continue;
      Signal o(station, 35, epoch({2027, 5, 5, 5, 5}));
      o.decoder = decoder;
      r = receive(o, 1800);
      assert(r.firstValid < 0 && (decoder == TIME_JJY40 || decoder == TIME_BPC || !r.heard));
    }
  }
}

int main()
{
  testFrames();
  testExtras();
  testDamage();
  testSignals();
  testStarts();
  testMinutePlace();
  testOutages();
  testClock();
  testLostBlocks();
  testLongGap();
  testMovedMarks();
  testOtherTime();
  testDamagedSignals();
  testWeakSignals();
  testNumbers();
  testNoise();
  puts("Power code decoder tests passed");
}
