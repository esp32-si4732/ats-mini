#include "TimeDecoderPower.h"

#include <algorithm>
#include <cmath>
#include <cstring>

static constexpr float TURN = 6.28318531f;
static constexpr float LINE_STEP = 0.5f;            // Hz
static constexpr int LINE_REACH = 11;               // Hz: the most the receiver may be off
static constexpr float STEP_DECAY = 0.975f;         // of the spectrum
static constexpr float FOLD_SECONDS = 60;
static constexpr float CLEAR_MARK = 6;              // times the noise
static constexpr float HEARD_DB = 12;               // in 1 Hz, for three seconds in a row
static constexpr float MISFIT_MOST = 3;             // that a second counts for
static constexpr float MISFIT_CODE = 2;             // the mean above which this is another station's code
static constexpr int FIRST_SECONDS = 8;             // read before a whole frame is in
static constexpr int LOST_MOST = 128;               // blocks
static constexpr int HOLD = 3;                      // WWVB: blocks to both sides that give the sign

static inline TimeSample times(TimeSample a, TimeSample b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
static inline TimeSample conjugate(TimeSample a) { return {a.re, -a.im}; }
static inline float power(TimeSample a) { return a.re * a.re + a.im * a.im; }
static inline void add(TimeSample &a, TimeSample b) { a.re += b.re; a.im += b.im; }
static inline void take(TimeSample &a, TimeSample b) { a.re -= b.re; a.im -= b.im; }
static inline TimeSample unit(float angle) { return {std::cos(angle), std::sin(angle)}; }
static inline TimeSample scaled(TimeSample a, float by) { return {a.re * by, a.im * by}; }

void TimeDecoderPower::begin(TimeStationId id, float blockSeconds)
{
  memset(this, 0, sizeof(*this));
  station = id;
  keying = &timeKeying(id);
  blockLength = blockSeconds;
  stepBlocks = int(0.5f / blockSeconds);
  windowBlocks = int(10 / blockSeconds) / stepBlocks * stepBlocks;
  // WWVB's squares turn twice as fast.
  lines = 2 * int((station == TIME_WWVB ? 2 : 1) * LINE_REACH / LINE_STEP) + 1;
  for(int i = 0; i < lines; i++) lineTurn[i] = unit(-TURN * (i - lines / 2) * LINE_STEP * blockSeconds);
  minuteAt = -1;
  lastMark = -1;
  for(Symbol &s : symbols) s.index = INT32_MIN;
  out.second = -1;
}

// Looks for the signal anew. The time already read stays.
void TimeDecoderPower::restart(uint32_t number)
{
  started = true;
  framed = false;
  first = next = ready = lined = valued = number;
  stage = NO_WORK;
  heardFor = 0;
  frameStart = first * blockLength + 0.5;
  memset(line, 0, sizeof(line));
  lagged = {0, 0};
  noise = 0;
}

void TimeDecoderPower::block(uint32_t number, const TimeSample *sum)
{
  if(number > TIME_NUMBER_MOST) return;
  if(started && (number < next || (number - next) * blockLength > TIME_AGE_MOST)) begin(station, blockLength);
  if(!started || number - next > LOST_MOST) restart(number);
  for(; next <= number; next++)
  {
    // One part of the work a block, to keep each call short.
    work();

    const int i = next % RAW;
    received[i] = next == number;
    raw[i] = received[i] ? *sum : TimeSample{0, 0};
    const uint32_t have = next + 1 - first;
    if(have % stepBlocks == 0 && have >= uint32_t(windowBlocks)) cutStatic(next + 1);
  }
}

// The work on half a second of new blocks, or on the first 10 s, in parts that
// are done before the next half second is in.
void TimeDecoderPower::work()
{
  switch(stage)
  {
    case LINES_LEFT:
      for(int i = 0; i < 2 && lined != ready; i++)
      {
        lined += stepBlocks;
        if(lined - first >= uint32_t(2 * stepBlocks)) takeLine(lined);
      }
      if(lined != ready) return;
      findCarrier();
      break;
    case VALUES_LEFT:
      takeValues(std::min(valued + 2 * stepBlocks, ready - stepBlocks));
      if(valued != ready - stepBlocks) return;
      break;
    case MARK_LEFT:
      findMark();
      break;
    case SECONDS_LEFT:
      readSeconds();
      break;
    default:
      return;
  }
  stage = Stage((stage + 1) % STAGES);
}

// ------------------------------------------------------------ the carrier

// Static in the half second before a block, or in the first 10 s, is cut at the
// median size of the last 10 s. Every block but the last half second then gets
// its value.
void TimeDecoderPower::cutStatic(uint32_t end)
{
  const uint32_t window = end - windowBlocks;
  int count = 0;
  for(uint32_t n = window; n != end; n++) if(received[n % RAW]) scratch[count++] = std::sqrt(power(raw[n % RAW]));
  std::nth_element(scratch, scratch + count / 2, scratch + count);
  const float limit = count ? scratch[count / 2] : 0;
  for(uint32_t n = window == first ? first : end - stepBlocks; n != end; n++)
  {
    const float size = std::sqrt(power(raw[n % RAW]));
    cut[n % RAW] = size > limit ? scaled(raw[n % RAW], limit / size) : raw[n % RAW];
  }
  ready = end;
  stage = LINES_LEFT;
}

// WWVB's code also turns the carrier's sign, which its square does not show.
TimeSample TimeDecoderPower::carrierOf(uint32_t number) const
{
  const TimeSample &y = cut[number % RAW];
  if(station != TIME_WWVB) return y;
  const float size = std::sqrt(power(y));
  return size > 0 ? scaled(times(y, y), 1 / size) : y;
}

// Adds the second before a block to the spectrum.
void TimeDecoderPower::takeLine(uint32_t end)
{
  const int count = 2 * stepBlocks, lag = stepBlocks + 1;
  TimeSample *const u = turned;
  for(int i = 0; i < count; i++) u[i] = carrierOf(end - count + i);
  for(int i = 0; i < lines; i++)
  {
    const TimeSample z = lineTurn[i];
    TimeSample sum = {0, 0};
    for(int k = count - 1; k >= 0; k--)
    {
      sum = times(sum, z);
      add(sum, u[k]);
    }
    line[i] = STEP_DECAY * line[i] + power(sum);
  }
  lagged = scaled(lagged, STEP_DECAY);
  for(int i = lag; i < count; i++) add(lagged, times(u[i], conjugate(u[i - lag])));
}

void TimeDecoderPower::findCarrier()
{
  const int best = std::max_element(line, line + lines) - line, lag = stepBlocks + 1;
  const float a = std::sqrt(line[std::max(best - 1, 0)]), b = std::sqrt(line[best]), c = std::sqrt(line[std::min(best + 1, lines - 1)]);
  const float bend = 2 * b - a - c;
  const float off = bend > 0 ? (c - a) / bend / 2 : 0;
  turn = TURN * (best - lines / 2 + off) * LINE_STEP * float(blockLength);
  // The turn over half a second is finer, but known only up to whole cycles.
  const TimeSample rest = times(lagged, unit(-turn * lag));
  if(power(rest) > 0) turn += std::atan2(rest.im, rest.re) / lag;
}

// Each block's part along the mean carrier of half a second to both sides.
void TimeDecoderPower::takeValues(uint32_t to)
{
  const bool flips = station == TIME_WWVB;
  const uint32_t reach = stepBlocks, from = valued, begin = from - first < reach ? first : from - reach;
  for(uint32_t n = begin; n != to + reach; n++) turned[n % RAW] = times(carrierOf(n), unit(-turn * (n - begin)));
  TimeSample sum = {0, 0};
  for(uint32_t n = begin; n != from + reach; n++) add(sum, turned[n % RAW]);
  const float own = flips ? turn / 2 : turn;
  TimeSample hold[2 * HOLD + 1];
  for(int i = -HOLD; i <= HOLD; i++) hold[i + HOLD] = unit(-own * i);

  int count = 0;
  for(; valued != to; valued++)
  {
    const uint32_t n = valued;
    add(sum, turned[(n + reach) % RAW]);
    if(n - begin > reach) take(sum, turned[(n - reach - 1) % RAW]);
    float &value = values[n % VALUES];
    value = NAN;
    const float size = std::sqrt(power(sum));
    if(!received[n % RAW] || size <= 0) continue;
    TimeSample back = scaled(conjugate(sum), 1 / size);
    if(flips)
    {
      // Half the angle
      const float re = std::sqrt(std::max(0.0f, (1 + back.re) / 2)), im = std::sqrt(std::max(0.0f, (1 - back.re) / 2));
      back = {re, back.im < 0 ? -im : im};
    }
    back = times(back, unit(-own * (n - begin)));
    value = times(cut[n % RAW], back).re;
    scratch[count++] = std::fabs(times(raw[n % RAW], back).im);
    if(!flips) continue;
    float around = 0;
    for(int i = -std::min(n - first, uint32_t(HOLD)); i <= HOLD; i++) around += times(cut[(n + i) % RAW], times(back, hold[i + HOLD])).re;
    if(around < 0) value = -value;
  }
  if(!count) return;
  std::nth_element(scratch, scratch + count / 2, scratch + count);
  const float sigma = scratch[count / 2] / 0.6745f;
  noise += (noise > 0 ? 0.1f : 1) * (2 * sigma * sigma - noise);
}

// ------------------------------------------------------------ the second's mark

// Folds the last 60 s to one second. The mark is where the power changes most
// from the tenths before it to those after it.
void TimeDecoderPower::findMark()
{
  const uint32_t have = std::min(valued - first, uint32_t(FOLD_SECONDS / float(blockLength))), from = valued - have;
  const uint32_t block = std::lround(blockLength * 4294967296.0);     // in 2^-32 s
  constexpr int SUMS = 3 * BINS + 1;                                    // running sums over three seconds, all the same
  static_assert(2 * SUMS <= RAW, "no room for the sums");
  float *const sum = scratch, *const weight = scratch + SUMS, *const bins = sum + 1, *const blocks = weight + 1;
  std::fill(scratch, scratch + 2 * SUMS, 0.0f);
  uint32_t middle = block / 2;                                          // of a block, the whole seconds left out
  for(uint32_t n = from; n != valued; n++, middle += block)
  {
    const float value = values[n % VALUES];
    if(std::isnan(value)) continue;
    const int bin = uint64_t(middle) * BINS >> 32;
    bins[bin] += value;
    blocks[bin]++;
  }
  for(int i = BINS; i < 3 * BINS; i++) { bins[i] = bins[i - BINS]; blocks[i] = blocks[i - BINS]; }
  for(int i = 0; i < 3 * BINS; i++) { sum[i + 1] += sum[i]; weight[i + 1] += weight[i]; }

  const int width = keying->edge * BINS / 10;
  const auto mean = [&](int a, int b) { return (sum[b] - sum[a]) / std::max(weight[b] - weight[a], 1.0f); };
  float change[BINS];
  int best = 0;
  for(int i = 0; i < BINS; i++)
  {
    const int at = i + BINS;
    change[i] = mean(at, at + width) - mean(at - width, at);
    if(!keying->rises) change[i] = -change[i];
    if(change[i] > change[best]) best = i;
  }
  // The middle of the peak's upper half
  float moment = 0, area = 0;
  for(int j = -width; j <= width; j++)
  {
    const float over = std::max(change[(best + j + BINS) % BINS] - change[best] / 2, 0.0f);
    moment += j * over;
    area += over;
  }
  place = from * blockLength + (best + (area > 0 ? moment / area : 0)) / BINS;
  clear = change[best] > CLEAR_MARK * std::sqrt(noise * BINS / std::max(have * width, uint32_t(1)));
}

int32_t TimeDecoderPower::indexAt(double time) const { return lastIndex + int32_t(std::lround(time - lastMark)); }

// ------------------------------------------------------------ the seconds

// Means over the tenths of `count` seconds.
void TimeDecoderPower::takeTenths(double start, int count)
{
  const double begin = start / blockLength;
  uint32_t n = begin;
  const float tenth = 0.1f / float(blockLength);
  float left = 1 - float(begin - n);                // of block n
  for(int second = 0; second < count; second++)
  {
    whole[second] = true;
    for(int i = 0; i < 10; i++)
    {
      float need = tenth, sum = 0, weight = 0;
      while(need > 0)
      {
        const float part = std::min(need, left), value = values[n % VALUES];
        if(!std::isnan(value))
        {
          sum += part * value;
          weight += part;
        }
        need -= part;
        left -= part;
        if(left > 1e-6f) continue;
        n++;
        left = 1;
      }
      if(weight < tenth / 2) whole[second] = false;
      tenths[second][i] = weight > 0 ? sum / weight : 0;
    }
  }
}

// The misfit of every symbol to every second, against the levels of the 11 s
// around it. The seconds with the call sign tell nothing.
void TimeDecoderPower::compare(int count, bool callSign)
{
  const TimeKeying &k = *keying;
  float full[60], low[60];
  const auto level = [&](int second, int from, int to)
  {
    float sum = 0;
    for(int i = from; i < to; i++) sum += tenths[second][i];
    return sum / (to - from);
  };
  for(int i = 0; i < count; i++)
  {
    if(callSign && i >= 40 && i < 49) whole[i] = false;
    full[i] = level(i, k.highFrom, k.highTo);
    low[i] = level(i, k.lowFrom, k.lowTo);
  }
  for(int i = 0; i < count; i++)
  {
    float upper = 0, lower = 0, most = -1e30f;
    int used = 0;
    for(int j = std::max(i - 5, 0); j < std::min(i + 6, count); j++)
    {
      if(!whole[j]) continue;
      upper += full[j];
      lower += low[j];
      most = std::max(most, low[j]);
      used++;
    }
    if(station == TIME_BPC && used > 1)
    {
      // One second in 20 has no drop.
      lower -= most;
      lower *= float(used) / (used - 1);
    }
    if(used)
    {
      upper /= used;
      lower /= used;
    }
    high = upper;
    const float step = std::max(upper - lower, 1e-9f + 0.02f * std::fabs(upper));
    for(int s = 0; s < k.symbols; s++)
    {
      float sum = 0;
      for(int t = 0; t < 10; t++)
      {
        const float off = (tenths[i][t] - lower) / step - (k.shape[s] >> t & 1);
        sum += off * off;
      }
      misfit[i][s] = sum;
    }
  }
}

// How much better symbol a fits than symbol b: 1 for a signal without noise.
float TimeDecoderPower::lead(int second, int a, int b) const
{
  int tenthsApart = 0;
  for(unsigned apart = keying->shape[a] ^ keying->shape[b]; apart; apart &= apart - 1) tenthsApart++;
  return (misfit[second][b] - misfit[second][a]) / tenthsApart;
}

// The symbol that fits best, and the next one. `data`: a marker is not possible.
void TimeDecoderPower::bestSymbols(int second, bool data, int (&best)[2]) const
{
  best[0] = best[1] = -1;
  for(int s = 0; s < keying->symbols; s++)
  {
    if(data && s == keying->marker) continue;
    if(best[0] < 0 || misfit[second][s] < misfit[second][best[0]])
    {
      best[1] = best[0];
      best[0] = s;
    }
    else if(best[1] < 0 || misfit[second][s] < misfit[second][best[1]]) best[1] = s;
  }
}

// The work of half a second: reads the frame that ends with the last whole
// second, or the seconds there are before the first frame is whole.
void TimeDecoderPower::readSeconds()
{
  const double end = valued * blockLength;
  const bool frameIn = frameStart + keying->seconds + 1 <= end;
  double start = place - frameStart;
  start = frameStart + start - std::floor(start + 0.5);
  const int count = frameIn ? keying->seconds : framed ? 0 : int(end - 1 - start);
  if(count < FIRST_SECONDS || count > keying->seconds) return;
  if(frameIn)
  {
    framed = true;
    frameStart = start + 1;
  }
  if(!clear || start < first * blockLength)
  {
    heardFor = 0;
    return;
  }
  if(lastMark < 0) lastIndex = count;
  else lastIndex = indexAt(start + count);
  lastMark = start + count;

  takeTenths(start, count);
  compare(count, false);
  const float density = noise * float(blockLength);
  snrDb = high <= 0 ? 0 : density > 0 ? 10 * std::log10(std::max(high * high / density, 1.0f)) : 99;
  heardFor = snrDb >= HEARD_DB ? std::min(heardFor + 1, 1000) : 0;
  float strayed = 0;
  for(int i = 0; i < count; i++)
  {
    int best[2];
    bestSymbols(i, false, best);
    strayed += std::min(misfit[i][best[0]], MISFIT_MOST) / count;
    const int32_t index = lastIndex - count + i;
    symbols[uint32_t(index) % SECONDS] = {index, whole[i] ? uint8_t(best[0]) : TIME_SYMBOL_ANY};
  }
  findMinute();
  const bool ownCode = strayed <= MISFIT_CODE;
  if(!ownCode) minuteAt = -1;

  TimeFrame frame;
  if(!frameIn || !ownCode || !readFrame(frame)) return;
  frame.at = start;
  takeFrame(frame);
}

// The place of the minute, by the seconds that never change and the markers,
// which stand nowhere else.
void TimeDecoderPower::findMinute()
{
  int best = 0, next = -100, bestAt = -1, bestKnown = 0;
  bool any = false;
  for(int at = 0; at < 60; at++)
  {
    int score = 0, known = 0;
    for(int back = 1; back <= 60; back++)
    {
      const int32_t index = lastIndex - back;
      const Symbol &s = symbols[uint32_t(index) % SECONDS];
      if(s.index != index || s.value == TIME_SYMBOL_ANY) continue;
      const int second = ((index - at) % 60 + 60) % 60, inFrame = second % keying->seconds;
      uint8_t wanted = timeFixedSymbol(station, inFrame, false);
      if(station == TIME_BPC && inFrame == 1) wanted = second / keying->seconds;
      if(wanted != TIME_SYMBOL_ANY)
      {
        known++;
        score += s.value == wanted ? 1 : -1;
      }
      else if(s.value == keying->marker) score--;
    }
    if(!any || score > best)
    {
      if(any) next = best;
      best = score;
      bestAt = at;
      bestKnown = known;
      any = true;
    }
    else next = std::max(next, score);
  }
  minuteAt = best >= 3 && best >= next + 2 && 10 * best >= 6 * bestKnown ? bestAt : -1;
}

// ------------------------------------------------------------ the frame

bool TimeDecoderPower::readFrame(TimeFrame &frame)
{
  const TimeKeying &k = *keying;
  uint8_t found[60];
  bool callSign = false;
  float margin = 1e9f;
  for(;;)
  {
    float doubt = 0;
    margin = 1e9f;
    for(int i = 0; i < k.seconds; i++)
    {
      const uint8_t fixed = timeFixedSymbol(station, i, callSign);
      int best[2];
      bestSymbols(i, fixed == TIME_SYMBOL_ANY, best);
      found[i] = fixed == TIME_SYMBOL_ANY ? best[0] : fixed;
      if(callSign && i >= 40 && i < 49) continue;
      if(fixed == TIME_SYMBOL_ANY)
      {
        margin = std::min(margin, whole[i] ? lead(i, best[0], best[1]) : 0);
        // A marker that fits better than the data
        if(whole[i] && misfit[i][k.marker] < misfit[i][best[0]]) doubt += lead(i, k.marker, best[0]);
      }
      else if(whole[i] && best[0] != fixed) doubt += lead(i, best[0], fixed);
    }
    if(!callSign && timeIsCallSign(station, found))
    {
      callSign = true;
      compare(k.seconds, true);
      continue;
    }
    if(doubt > k.doubt) return false;
    break;
  }
  if(!timeReadFrame(station, found, frame) || frame.callSign != callSign) return false;
  frame.margin = margin;
  return margin >= k.certain;
}

void TimeDecoderPower::takeFrame(const TimeFrame &frame)
{
  const int64_t zero = frame.utc - indexAt(frame.at);
  if(frame.callSign)
  {
    // It has no year and no weekday, so it counts only when it fits the time.
    const int64_t local = utcZero + indexAt(frame.at) + 9 * 3600;
    if(!valid || local % 86400 != frame.utc || timeDayOfYear(local / 86400) != frame.dayOfYear) return;
    out.outageStart = frame.outageStart;
    out.outageDays = frame.outageDays;
    out.outageDaytime = frame.outageDaytime;
    out.itemsUtc = utcZero + indexAt(frame.at);
    return;
  }

  int agreeing = 0;
  bool sure = false, sameItems = false;
  for(int i = 0; i < std::min(pastCount, int(PAST)); i++)
  {
    const TimeFrame &p = past[i];
    if(frame.at - p.at >= keying->agreeSeconds || std::fabs(double(frame.utc - p.utc) - (frame.at - p.at)) >= 0.1) continue;
    agreeing++;
    sure |= p.margin > keying->sure;
    sameItems |= p.ut1Hundredths == frame.ut1Hundredths && p.leap == frame.leap && p.summer == frame.summer && p.change == frame.change;
  }
  past[pastCount++ % PAST] = frame;

  int need = keying->agreeing;
  if(!sure || frame.margin <= keying->sure) need++;
  // The minute that may end in a leap second is no start to count on from.
  if(agreeing < need || (frame.leap && frame.utc % 86400 == 86340)) return;
  if((valid || doubted) && zero != utcZero && agreeing < keying->replacing)
  {
    // No time until it is clear which one is right.
    valid = false;
    doubted = true;
    return;
  }
  valid = true;
  doubted = false;
  utcZero = zero;
  out.localMinutes = station == TIME_WWVB ? 0 : station == TIME_BPC ? 480 : 540;
  if(station != TIME_WWVB || !sameItems) return;
  // Nothing in the code guards these.
  out.ut1Valid = true;
  out.ut1Hundredths = frame.ut1Hundredths;
  out.summer = frame.summer;
  out.change = frame.change;
  out.itemsUtc = frame.utc;
}

const TimeReport &TimeDecoderPower::report(double now)
{
  // Several stations share 60 kHz: there the code tells which one it is.
  const bool shared = station == TIME_WWVB || station == TIME_JJY60;
  out.heard = heardFor >= 3 && (minuteAt >= 0 || !shared);
  out.snr = out.heard ? std::max(0.0f, std::min(99.0f, snrDb + 0.5f)) : 0;
  if(now - lastMark > TIME_AGE_MOST) valid = doubted = false;
  out.valid = valid;
  if(valid) out.utc = utcZero + lastIndex;
  out.second = -1;
  memset(out.code, 255, sizeof(out.code));
  if(lastMark < 0 || (minuteAt < 0 && !valid)) return out;

  const int32_t index = lastIndex + int32_t(std::floor(now - lastMark));
  const int minute = valid ? (utcZero + index) / 60 % 60 : 0;
  const bool callSign = keying->rises && (minute == 15 || minute == 45);
  out.second = valid ? (utcZero + index) % 60 : ((index - minuteAt) % 60 + 60) % 60;
  for(int i = 0; i <= out.second; i++)
  {
    const int32_t wanted = index - out.second + i;
    const Symbol &s = symbols[uint32_t(wanted) % SECONDS];
    if(s.index != wanted || s.value == TIME_SYMBOL_ANY || (callSign && i >= 40 && i < 49)) continue;
    // BPC's second without a drop has no value.
    out.code[i] = station == TIME_BPC && s.value == keying->marker ? 0 : s.value;
  }
  return out;
}
