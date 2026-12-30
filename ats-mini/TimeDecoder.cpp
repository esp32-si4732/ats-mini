#include "TimeDecoder.h"

#include <algorithm>
#include <cmath>
#include <cstring>

static constexpr float TURN = 6.28318531f;
static constexpr float CLOCK_ERROR = 150e-6f;       // the most the receiver's clock may be off
static constexpr float HEARD_DB = 12;               // in 1 Hz, for three looks in a row
static constexpr float SYNC_SECONDS = 8;            // of signal before the second's mark is looked for
static constexpr float SYNC_QUALITY = 0.5f;
static constexpr float RBU_MARK_DB = 17;            // its marks are not certain below this
static constexpr int MARKS_LEAST = 10;              // clear ones, before the place of new marks is used
static constexpr float SAME_PLACE = 0.03f;          // seconds between marks found at the same place
static constexpr int MISSES_MOST = 60;              // seconds without a clear mark: the clock carries them
static constexpr int WRONG_PLACE = 4;               // seconds that a clear mark at another place counts for
static constexpr int UNDECODED_MOST = 300;          // seconds without a whole minute: search again
static constexpr int UNDECODED_RBU = 1200;          // its minutes are added up
static constexpr float FOLD_DECAY = 0.95f;          // a second
static constexpr float MARKER_MARGIN = 3;           // 20 times as likely as no marker
static constexpr float DCF77_LOW = 0.15f;           // the reduced carrier
static constexpr float ALS162_SLOPE = 40;           // radians a second
static constexpr float RBU_TONE = 0.08f, RBU_TONE_AT = 0.01f;   // a tone's length and start in its 0.1 s
static constexpr float RBU_DEPTH = 0.745f;          // two sidebands of the 0.698 radian tone over the carrier

static const float carrierHz[TIME_STATIONS] = {60000, 162000, 77500, 66666.667f};

static inline TimeSample times(TimeSample a, TimeSample b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
static inline TimeSample conjugate(TimeSample a) { return {a.re, -a.im}; }
static inline float power(TimeSample a) { return a.re * a.re + a.im * a.im; }
static inline float mix(float old, float now, float share) { return old + share * (now - old); }

// ------------------------------------------------------------ the carrier

// In place, 128 points.
static void transform(TimeSample *x)
{
  constexpr int N = 128;
  static TimeSample root[N / 2];
  if(root[0].re == 0)
    for(int i = 0; i < N / 2; i++) root[i] = {std::cos(TURN * i / N), -std::sin(TURN * i / N)};
  for(int i = 1, j = 0; i < N; i++)
  {
    int bit = N >> 1;
    for(; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if(i < j) std::swap(x[i], x[j]);
  }
  for(int size = 2; size <= N; size *= 2)
    for(int start = 0; start < N; start += size)
      for(int i = 0; i < size / 2; i++)
      {
        TimeSample &a = x[start + i], &b = x[start + i + size / 2];
        const TimeSample t = times(b, root[i * (N / size)]);
        b = {a.re - t.re, a.im - t.im};
        a = {a.re + t.re, a.im + t.im};
      }
}

void TimeDecoder::begin(TimeStationId id, float blockSeconds)
{
  memset(this, 0, sizeof(*this));
  station = id;
  blockLength = blockSeconds;
  binsPerBlock = BINS * blockSeconds;
  minuteAt = -1;
  for(Second &s : seconds) s.index = -1;
  out.second = -1;
}

void TimeDecoder::restart()
{
  synced = false;
  misses = undecoded = 0;
  minuteAt = -1;
  minutes.clear();
  hasUnsure = false;
  memset(fold, 0, sizeof(fold));
  memset(foldWeight, 0, sizeof(foldWeight));
  memset(markerSum, 0, sizeof(markerSum));
  memset(tonePhase, 0, sizeof(tonePhase));
  toneError = 1;
  for(Second &s : seconds) s.index = -1;
}

void TimeDecoder::block(uint32_t number, const TimeSample *samples)
{
  if(number > TIME_NUMBER_MOST) return;
  if(started && (number <= newest || (number - newest) * blockLength > TIME_AGE_MOST)) begin(station, blockLength);
  newest = number;
  if(!started || (number > next && number - next > HISTORY / 8))
  {
    // The first block, or too many lost: the time already read stays.
    restart();
    memset(history, 0, sizeof(history));
    started = true;
    looks = heardFor = 0;
    firstBlock = next = turnedTo = referredTo = foldedTo = (number + STEP - 1) / STEP * STEP;
    foldBin = uint32_t(next * blockLength * BINS) + 1;
  }
  for(; next <= number; next++)
  {
    Block &b = at(next);
    b.received = next == number;
    for(int i = 0; i < sums(station); i++) b.raw[i] = b.received ? samples[i] : TimeSample{0, 0};
    if((next + 1) % STEP == 0)
    {
      looks++;
      next++;
      if(looks * STEP >= FFT_SIZE) takeFrequency();
      next--;
    }
  }
}

// Every STEP blocks: the carrier's frequency and level over the last 2 s, then
// everything that can be done with the blocks about their middle.
void TimeDecoder::takeFrequency()
{
  constexpr float WINDOW_POWER = 0.375f * FFT_SIZE;
  static TimeSample x[FFT_SIZE];
  static float p[FFT_SIZE], sorted[FFT_SIZE];
  for(int i = 0; i < FFT_SIZE; i++)
  {
    const float w = 0.5f - 0.5f * std::cos(TURN * i / FFT_SIZE);
    const TimeSample &s = at(next - FFT_SIZE + i).raw[0];
    x[i] = {s.re * w, s.im * w};
  }
  transform(x);
  for(int i = 0; i < FFT_SIZE; i++) p[i] = power(x[i]);

  const int reach = std::min(FFT_SIZE / 2 - 4, int(std::ceil(carrierHz[station] * CLOCK_ERROR * blockLength * FFT_SIZE)) + 1);
  // Only a peak counts: the slope of a tone beside the range is no carrier.
  int best = 0;
  bool found = false;
  for(int i = -reach; i <= reach; i++)
  {
    const float here = p[i & (FFT_SIZE - 1)];
    if(here < p[(i - 1) & (FFT_SIZE - 1)] || here < p[(i + 1) & (FFT_SIZE - 1)]) continue;
    if(!found || here > p[best & (FFT_SIZE - 1)]) best = i;
    found = true;
  }
  const auto side = [&](int i) { return std::sqrt(p[(best + i) & (FFT_SIZE - 1)]); };
  float around = 0;
  for(int i = -2; i <= 2; i++) around += p[(best + i) & (FFT_SIZE - 1)];
  int count = 0;
  for(int i = 4; i < FFT_SIZE - 3; i++) sorted[count++] = p[(best + i) & (FFT_SIZE - 1)];
  std::nth_element(sorted, sorted + count / 2, sorted + count);
  const float floor = sorted[count / 2] / 0.693f / WINDOW_POWER;    // the noise's power in a block

  if(around > 0)
  {
    const bool up = side(1) > side(-1);
    const float ratio = side(up ? 1 : -1) / side(0);
    const float part = (2 * ratio - 1) / (ratio + 1);
    frequency = (best + (up ? part : -part)) / FFT_SIZE;
  }
  const float strength = std::max(0.0f, around / (FFT_SIZE * WINDOW_POWER) - 5 * floor / FFT_SIZE);
  const float share = heardFor || looks * STEP > 4 * FFT_SIZE ? 0.2f : 1;
  carrier = mix(carrier, strength, share);
  noise = mix(noise, floor, share);
  const float db = noise > 0 ? 10 * std::log10(std::max(carrier / (noise * float(blockLength)), 1e-3f)) : 0;
  heardFor = db >= HEARD_DB ? std::min(heardFor + 1, 1000) : 0;
  if(!synced || station == TIME_RBU) snrDb = db;

  turn(turnedTo, next - FFT_SIZE / 2 + STEP / 2);
  follow();
}

void TimeDecoder::turn(uint32_t from, uint32_t to)
{
  for(uint32_t n = from; n < to; n++)
  {
    Block &b = at(n);
    phase += frequency;
    phase -= std::floor(phase);
    const TimeSample back = {std::cos(TURN * phase), -std::sin(TURN * phase)};
    for(int i = 0; i < sums(station); i++) b.turned[i] = times(b.raw[i], back);
  }
  turnedTo = to;

  const uint32_t reach = station == TIME_RBU ? 31 : 16;
  for(; referredTo + reach < turnedTo; referredTo++) refer(referredTo);
  if(station == TIME_RBU)
    for(; (foldBin + RBU_TONE * BINS + 1) / BINS < referredTo * blockLength; foldBin++) foldTones(foldBin);
  else
    for(; foldedTo < referredTo; foldedTo++) foldValue(foldedTo);
}

// The carrier's phase about a block, and what the block holds against it.
void TimeDecoder::refer(uint32_t number)
{
  const uint32_t reach = station == TIME_RBU ? 31 : 16;
  TimeSample sum = {0, 0};
  int count = 0;
  for(uint32_t n = number - reach; n != number + reach + 1; n++)
  {
    const Block &b = at(n);
    if(!b.received) continue;
    sum.re += b.turned[0].re;
    sum.im += b.turned[0].im;
    count++;
  }
  Block &b = at(number);
  const float size = std::sqrt(power(sum));
  if(!count || !size) b.received = false;
  if(!b.received) return;
  b.reference = {sum.re / count, sum.im / count};
  const TimeSample back = {sum.re / size, -sum.im / size};
  const TimeSample own = times(b.turned[0], back);
  const float mean = size / count;
  if(station == TIME_ALS162) b.value = std::max(-1.5f, std::min(1.5f, own.im / mean));
  else b.value = own.re;
  if(station == TIME_RBU)
    for(int i = 0; i < 2; i++)
    {
      const TimeSample upper = times(b.turned[1 + 2 * i], back), lower = conjugate(times(b.turned[2 + 2 * i], back));
      const float scale = 1 / (RBU_DEPTH * mean);
      b.tone[i] = {(upper.re - lower.re) * scale, (upper.im - lower.im) * scale};
    }
}

// ------------------------------------------------------------ the second's mark

// How much of a block lies between two times counted from its start, 0 to 1.
float TimeDecoder::overlap(float from, float to) const
{
  const float share = std::min(to / float(blockLength), 1.0f) - std::max(from / float(blockLength), 0.0f);
  return std::max(share, 0.0f);
}

void TimeDecoder::addFold(uint32_t bin, float value, float weight)
{
  fold[bin % BINS] += value * weight;
  foldWeight[bin % BINS] += weight;
}

void TimeDecoder::foldValue(uint32_t number)
{
  const Block &b = at(number);
  if(!b.received) return;
  const double first = number * blockLength * BINS;
  uint32_t bin = first;
  float left = binsPerBlock, room = 1 - float(first - bin);
  while(left > 0)
  {
    addFold(bin++, b.value, std::min(room, left));
    left -= room;
    room = 1;
  }
}

// RBU: how much more of 312.5 Hz than of 100 Hz the 80 ms from a place hold.
void TimeDecoder::foldTones(uint32_t bin)
{
  TimeSample sum[2];
  if(toneSums(double(bin) / BINS, sum) > 0) addFold(bin, std::sqrt(power(sum[1])) - std::sqrt(power(sum[0])), 1);
}

// RBU: how much of each tone the 80 ms from a time hold, 1 for a whole one.
// Gives the part of them that was received.
float TimeDecoder::toneSums(double from, TimeSample *sum) const
{
  sum[0] = sum[1] = {0, 0};
  const float length = blockLength;
  uint32_t n = from / blockLength;
  float weight = 0, received = 0, start = from - n * blockLength;     // of the tone, counted from the block's
  for(; start + RBU_TONE > 0; n++, start -= length)
  {
    const Block &b = at(n);
    if(!b.received) continue;
    const float w = overlap(start, start + RBU_TONE);
    received += w;
    // A block's sum over part of a tone is that part of the whole.
    weight += w * w;
    for(int i = 0; i < 2; i++)
    {
      sum[i].re += w * b.tone[i].re;
      sum[i].im += w * b.tone[i].im;
    }
  }
  if(weight <= 0) return 0;
  for(int i = 0; i < 2; i++) sum[i] = {sum[i].re / weight, sum[i].im / weight};
  return received * length / RBU_TONE;
}

// The fold's mean between two places, in seconds.
float TimeDecoder::foldMean(float from, float to) const
{
  const int a = int(std::lround(from * BINS)), b = int(std::lround(to * BINS));
  float sum = 0, weight = 0;
  for(int i = a; i < b; i++)
  {
    const int bin = (i + 2 * BINS) % BINS;
    sum += fold[bin];
    weight += foldWeight[bin];
  }
  return weight > 0 ? sum / weight : 0;
}

// The place of the second's mark, in seconds, and how well it stands out: 1 for
// a signal without noise.
float TimeDecoder::findMark(float &quality) const
{
  float score[BINS];
  int best = 0;
  for(int i = 0; i < BINS; i++)
  {
    const float o = float(i) / BINS;
    switch(station)
    {
      case TIME_ALS162:
        score[i] = 0;
        for(int j = -10; j < 10; j++)
        {
          const float u = (j + 0.5f) / BINS;
          const float size = std::fabs(u) < 0.025f ? std::fabs(u) * ALS162_SLOPE : (0.05f - std::fabs(u)) * ALS162_SLOPE;
          const int bin = (i + j + BINS) % BINS;
          if(foldWeight[bin] > 0) score[i] += (u < 0 ? size : -size) * fold[bin] / foldWeight[bin];
        }
        score[i] /= 6;
        break;
      case TIME_RBU:
        score[i] = foldMean(o + 0.9f, o + 0.905f);
        for(int j = 2; j < 7; j++) score[i] -= foldMean(o + 0.1f * j, o + 0.1f * j + 0.005f) / 5;
        score[i] /= 2;
        break;
      default:
        score[i] = foldMean(o + 0.35f, o + 0.95f) - foldMean(o, o + 0.1f);
    }
    if(score[i] > score[best]) best = i;
  }

  const float o = float(best) / BINS;
  quality = score[best];
  if(station == TIME_ALS162)
  {
    const float middle = foldMean(o - 0.015f, o + 0.015f);
    return o + std::max(-0.01f, std::min(0.01f, middle / ALS162_SLOPE));
  }
  if(station == TIME_RBU)
  {
    // The middle between the places where the score has fallen to the same part of its peak.
    float edge[2];
    for(int way = 0; way < 2; way++)
    {
      const int step = way ? 1 : -1;
      int i = 0;
      while(i < 15 && score[(best + step * (i + 1) + BINS) % BINS] > 0.6f * score[best]) i++;
      const float a = score[(best + step * i + BINS) % BINS], b = score[(best + step * (i + 1) + BINS) % BINS];
      edge[way] = step * (i + (a > b ? (a - 0.6f * score[best]) / (a - b) : 0));
    }
    return o + (edge[0] + edge[1]) / 2 / BINS - RBU_TONE_AT;
  }
  const float high = foldMean(o + 0.35f, o + 0.95f);
  quality = high > 0 ? quality / high : 0;
  const float before = foldMean(o - 0.2f, o - 0.05f), low = foldMean(o + 0.025f, o + 0.075f);
  const float edge = before > low ? (foldMean(o - 0.05f, o + 0.05f) - low) / (before - low) * 0.1f - 0.05f : 0;
  return o + std::max(-0.02f, std::min(0.02f, edge));
}

bool TimeDecoder::marksCertain() const { return station != TIME_RBU || snrDb >= RBU_MARK_DB; }

// The time read before goes on when the new marks are where the old ones would
// be. If not, one of them is wrong, and a new minute has to say.
void TimeDecoder::carryTime()
{
  const double since = nextMark - lastMark, whole = std::floor(since + 0.5);
  if(std::fabs(since - whole) > SAME_PLACE + CLOCK_ERROR * std::fabs(since)) valid = false;
  utcZero = out.utc + int64_t(whole) - markIndex;
  hasOther = false;
}

void TimeDecoder::follow()
{
  const double done = (station == TIME_RBU ? double(foldBin) / BINS : foldedTo * blockLength) - 0.02;
  if(!synced)
  {
    for(int i = 0; i < BINS; i++) { fold[i] *= 0.975f; foldWeight[i] *= 0.975f; }
    if(heardFor < 3 || !marksCertain()) return;
    float weight = 0, quality;
    for(float w : foldWeight) weight += w;
    if(weight < SYNC_SECONDS * BINS) return;
    const float place = findMark(quality);
    if(quality < SYNC_QUALITY) return;
    synced = true;
    misses = clearMarks = 0;
    markIndex = 0;
    // The seconds that are still in the history are read as well. A second
    // needs the 0.4 s before its mark.
    const uint32_t kept = next - HISTORY + 2 * STEP;
    const double oldest = (next - firstBlock < HISTORY ? firstBlock : kept) * blockLength + 0.45;
    nextMark = std::ceil(oldest - place) + place;
    return;
  }

  // Older seconds are caught up with a few at a time, to keep each step short.
  for(int count = 0; count < 2 && nextMark + 1 < done; count++)
  {
    for(int i = 0; i < BINS; i++) { fold[i] *= FOLD_DECAY; foldWeight[i] *= FOLD_DECAY; }
    float quality;
    double off = findMark(quality) - nextMark;
    off -= std::floor(off + 0.5);
    const bool good = heardFor && marksCertain() && quality > 0.7f * SYNC_QUALITY && std::fabs(off) < SAME_PLACE;
    if(good) nextMark += std::max(-0.005, std::min(0.005, off));
    misses = good ? 0 : misses + (quality > SYNC_QUALITY ? WRONG_PLACE : 1);
    if(misses > MISSES_MOST || ++undecoded > (station == TIME_RBU ? UNDECODED_RBU : UNDECODED_MOST))
    {
      restart();
      return;
    }
    Second second;
    if(good && station != TIME_RBU) takeLevel(nextMark);
    if(good && ++clearMarks >= MARKS_LEAST)
    {
      if(clearMarks == MARKS_LEAST && valid) carryTime();
      lastMark = nextMark;
      if(valid) out.utc = utcZero + markIndex;
    }
    if(readSecond(nextMark, second)) takeSecond(second);
    markIndex++;
    nextMark += 1;
  }
}

// The carrier over the noise by the part of the second in which nothing is sent
// on it: the noise from the change between neighbours.
void TimeDecoder::takeLevel(double mark)
{
  const float from = station == TIME_ALS162 ? 0.85f : station == TIME_MSF ? 0.55f : 0.25f;
  float change = 0, sum = 0;
  int count = 0;
  for(uint32_t n = uint32_t((mark + from) / blockLength) + 1; (n + 2) * blockLength < mark + 0.95; n++)
  {
    const Block &a = at(n), &b = at(n + 1);
    if(!a.received || !b.received) continue;
    change += power({b.turned[0].re - a.turned[0].re, b.turned[0].im - a.turned[0].im}) / 2;
    sum += power(a.turned[0]);
    count++;
  }
  if(!count) return;
  const float share = levelNoise > 0 ? 0.1f : 1;
  levelNoise = mix(levelNoise, change / count, share);
  levelCarrier = mix(levelCarrier, sum / count, share);
  if(levelNoise > 0)
    snrDb = 10 * std::log10(std::max((levelCarrier - levelNoise) / (levelNoise * float(blockLength)), 1.0f));
}

// ------------------------------------------------------------ a second's symbol

bool TimeDecoder::readSecond(double mark, Second &s)
{
  s.index = markIndex;
  return station == TIME_RBU ? readTones(mark, s) : station == TIME_ALS162 ? readPhase(mark, s) : readKeyed(mark, s);
}

// MSF: off for 0.1 s, then a bit in each of the next two tenths, off for 1; the
// minute's first second off for 0.5 s. DCF77: reduced for 0.1 s (0) or 0.2 s
// (1), the minute's last second not reduced.
bool TimeDecoder::readKeyed(double mark, Second &s)
{
  static const uint8_t msf[][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
  const bool isMsf = station == TIME_MSF;
  const int symbols = isMsf ? 5 : 3;
  const float low = isMsf ? 0 : DCF77_LOW, end = isMsf ? 0.55f : 0.3f;

  // The full carrier before and after the code.
  float high = 0, highWeight = 0;
  for(uint32_t n = uint32_t((mark - 0.4) / blockLength); n * blockLength < mark + 0.95; n++)
  {
    const float from = n * blockLength - mark;
    const Block &b = at(n);
    if(!b.received || from + blockLength > 0.95 || (from + blockLength > -0.03 && from < end)) continue;
    high += b.value;
    highWeight++;
  }
  if(highWeight < 20 || high <= 0) return false;
  high /= highWeight;

  float cost[5] = {0, 0, 0, 0, 0}, open = 0, openWeight = 0;
  int count = 0;
  for(uint32_t n = uint32_t((mark - 0.04) / blockLength); n * blockLength < mark + end; n++)
  {
    const Block &b = at(n);
    if(!b.received) continue;
    count++;
    const float x = b.value / high, from = mark - n * blockLength;
    const auto part = [&](float a, float z) { return overlap(from + a, from + z); };
    const float first = part(0, 0.1f), second = part(0.1f, 0.2f), third = part(0.2f, 0.3f), rest = part(0.3f, 0.5f);
    for(int i = 0; i < symbols; i++)
    {
      float off;
      if(isMsf) off = i == 4 ? first + second + third + rest : first + msf[i][0] * second + msf[i][1] * third;
      else off = i == 2 ? 0 : first + i * second;
      const float d = x - (1 - (1 - low) * off);
      cost[i] += d * d;
    }
    const float w = isMsf ? rest : first;
    open += w * x;
    openWeight += w;
  }
  if(count * blockLength < end || openWeight <= 0) return false;
  open /= openWeight;

  const float variance = std::max(noise / (2 * high * high), 0.005f);
  int best = 0;
  for(int i = 1; i < symbols; i++) if(cost[i] < cost[best]) best = i;
  float next = 1e9f;
  for(int i = 0; i < symbols; i++) if(i != best) next = std::min(next, cost[i]);
  s.margin[0] = s.margin[1] = s.markerMargin = (next - cost[best]) / (2 * variance);
  s.markerBits = best == symbols - 1;
  s.marker = isMsf ? 1 - open : (open - low) / (1 - low);
  s.bits[0] = isMsf ? best == 4 || msf[best][0] : best == 1;
  s.bits[1] = isMsf ? best == 4 || msf[best][1] : 0;
  return true;
}

// The integral of the sine of ALS162's pattern, from its start: a phase that
// rises to 1 radian in 25 ms, falls to -1 in 50 ms and returns in 25 ms.
static float patternSum(float u)
{
  if(u <= 0 || u >= 0.1f) return 0;
  const float x = u < 0.025f ? 1 - std::cos(ALS162_SLOPE * u)
    : u < 0.075f ? 1 - 2 * std::cos(1.0f) + std::cos(ALS162_SLOPE * (0.05f - u))
    : 1 - std::cos(ALS162_SLOPE * (u - 0.1f));
  return x / ALS162_SLOPE;
}

// ALS162: one pattern whose middle is the mark (0) or two in a row (1), none in
// the minute's last second.
bool TimeDecoder::readPhase(double mark, Second &s)
{
  const float length = blockLength;
  float cost[3] = {0, 0, 0}, found = 0, whole = 0, carrierHere = 0;
  int count = 0;
  for(uint32_t n = uint32_t((mark - 0.07) / blockLength); n * blockLength < mark + 0.16; n++)
  {
    const Block &b = at(n);
    if(!b.received) continue;
    count++;
    const float from = n * blockLength - mark;
    const float one = (patternSum(from + length + 0.05f) - patternSum(from + 0.05f)) / length;
    const float two = (patternSum(from + length - 0.05f) - patternSum(from - 0.05f)) / length;
    const float wanted[3] = {one, one + two, 0};
    for(int i = 0; i < 3; i++) cost[i] += (b.value - wanted[i]) * (b.value - wanted[i]);
    found += b.value * one;
    whole += one * one;
    carrierHere += power(b.reference);
  }
  if(count * length < 0.2f || whole <= 0 || carrierHere <= 0) return false;
  const float variance = std::max(noise * count / (2 * carrierHere), 0.01f);
  const int best = cost[0] <= cost[1] && cost[0] <= cost[2] ? 0 : cost[1] <= cost[2] ? 1 : 2;
  float next = 1e9f;
  for(int i = 0; i < 3; i++) if(i != best) next = std::min(next, cost[i]);
  s.margin[0] = s.margin[1] = s.markerMargin = (next - cost[best]) / (2 * variance);
  s.markerBits = best == 2;
  s.marker = 1 - found / whole;
  s.bits[0] = best == 1;
  s.bits[1] = 0;
  return true;
}

// RBU: ten tones a second, 100 Hz for 0 and 312.5 Hz for 1. Two bits of the
// code, five zeros, two that are 1 before a new minute, and a 1. Each tone
// begins with the same phase, which the zeros and the 1 give.
bool TimeDecoder::readTones(double mark, Second &s)
{
  constexpr int SLOTS = 10, LAST = SLOTS - 1;
  static const TimeSample quarter[4] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
  TimeSample tone[SLOTS][2];
  for(TimeSample &p : tonePhase) p = {0.92f * p.re, 0.92f * p.im};
  for(int i = 0; i < SLOTS; i++)
  {
    if(toneSums(mark + RBU_TONE_AT + 0.1 * i, tone[i]) < 0.9f) return false;
    // 312.5 Hz moves on by 31 1/4 cycles from one tone to the next.
    tone[i][1] = times(tone[i][1], quarter[(SLOTS * markIndex + i) & 3]);
    const int known = i == LAST ? 1 : i >= 2 && i < 7 ? 0 : -1;
    if(known < 0) continue;
    tonePhase[known].re += tone[i][known].re;
    tonePhase[known].im += tone[i][known].im;
  }
  const float size[2] = {std::sqrt(power(tonePhase[0])), std::sqrt(power(tonePhase[1]))};
  if(size[0] <= 0 || size[1] <= 0) return false;
  float bit[SLOTS];
  for(int i = 0; i < SLOTS; i++)
    bit[i] = times(tone[i][1], conjugate(tonePhase[1])).re / size[1] - times(tone[i][0], conjugate(tonePhase[0])).re / size[0];

  float error = 0;
  for(int i = 2; i < 7; i++) error += (bit[i] + 1) * (bit[i] + 1) / 5;
  toneError = mix(toneError, error, 0.1f);
  const float scale = 2 / std::max(toneError, 0.05f), end = bit[7] + bit[8];
  for(int i = 0; i < 2; i++)
  {
    s.bits[i] = bit[i] > 0;
    s.margin[i] = scale * std::fabs(bit[i]);
  }
  s.marker = (end + 2) / 4;
  s.markerBits = end > 0;
  s.markerMargin = scale * std::fabs(end);
  return true;
}

// ------------------------------------------------------------ the minute

void TimeDecoder::takeSecond(const Second &s)
{
  seconds[s.index % SECONDS] = s;
  const int place = s.index % 60;
  markerSum[place] = 0.7f * markerSum[place] + std::max(-0.5f, std::min(1.2f, s.marker));

  int best = 0;
  for(int i = 1; i < 60; i++) if(markerSum[i] > markerSum[best]) best = i;
  float next = 0;
  for(int i = 0; i < 60; i++) if(i != best) next = std::max(next, markerSum[i]);
  // MSF marks the minute's first second, the others its last.
  minuteAt = markerSum[best] > 0.7f && next < 0.6f * markerSum[best] ? (best + (station == TIME_MSF ? 0 : 1)) % 60 : -1;
  if(minuteAt >= 0 && (s.index + 1 - minuteAt) % 60 == 0 && s.index >= 59) takeMinute(s.index - 59);
}

// The bits of a whole minute whose markers are in place.
bool TimeDecoder::minuteBits(int32_t first, TimeBits &bits) const
{
  for(int i = 0; i < 60; i++)
  {
    const Second &s = seconds[(first + i) % SECONDS];
    if(s.index != first + i) return false;
    const bool marked = i == (station == TIME_MSF ? 0 : 59);
    if(s.markerBits != marked && (marked || s.markerMargin >= MARKER_MARGIN)) return false;
    for(int row = 0; row < 2; row++)
    {
      bits.bit[row][i] = s.bits[row];
      bits.margin[row][i] = s.margin[row];
    }
  }
  return true;
}

// A minute that passes every check but is not certain enough is kept. The next
// ones add to its certainty when they say the same, each one minute later.
bool TimeDecoder::addCertainty(int32_t first, TimeMinute &minute)
{
  const int64_t zero = minute.utc - (first + 60);
  if(hasUnsure && zero == unsureZero && minute.localMinutes == unsure.localMinutes && minute.change == unsure.change &&
     minute.holiday == unsure.holiday && minute.holidayNext == unsure.holidayNext && minute.fault == unsure.fault)
    minute.certainty += unsure.certainty;
  unsure = minute;
  unsureZero = zero;
  hasUnsure = minute.certainty < 1;
  return !hasUnsure;
}

bool TimeDecoder::readMinute(int32_t first, TimeMinute &minute)
{
  TimeBits bits;
  const bool whole = minuteBits(first, bits);
  const float marker = seconds[(first + (station == TIME_MSF ? 0 : 59)) % SECONDS].markerMargin / MARKER_MARGIN;
  if(station != TIME_RBU)
  {
    if(!whole || !(station == TIME_MSF ? timeMinuteMsf(bits, minute) : station == TIME_ALS162 ? timeMinuteAls162(bits, minute) : timeMinuteDcf77(bits, minute)))
      return false;
    minute.certainty = std::min(minute.certainty, marker);
    return addCertainty(first, minute);
  }

  float values[2][60];
  for(int i = 0; i < 60; i++)
  {
    const Second &s = seconds[(first + i) % SECONDS];
    for(int row = 0; row < 2; row++) values[row][i] = s.index != first + i ? 0 : s.bits[row] ? s.margin[row] : -s.margin[row];
  }
  minutes.add(first, values);
  return (whole && marker >= 1 && timeMinuteRbu(bits, minute) && minute.certainty >= 1) ||
         (minutes.combine(bits) && timeMinuteRbu(bits, minute) && minute.certainty >= 1);
}

void TimeDecoder::takeMinute(int32_t first)
{
  TimeMinute minute;
  const bool good = readMinute(first, minute);
  if(!good || clearMarks < MARKS_LEAST) return;
  undecoded = 0;

  const int64_t zero = minute.utc - (first + 60);
  if(valid && zero != utcZero && !(hasOther && other == zero))
  {
    // Two whole minutes do not agree: no time until the next one says which is right.
    valid = false;
    hasOther = true;
    other = zero;
    return;
  }
  if(!valid && hasOther && zero != other && zero != utcZero)
  {
    other = zero;
    return;
  }
  hasOther = false;
  valid = true;
  utcZero = zero;
  // The last clear mark may be some seconds old.
  out.utc = zero + markIndex - int64_t(std::llround(nextMark - lastMark));
  out.itemsUtc = minute.utc;
  out.localMinutes = minute.localMinutes;
  out.change = minute.change;
  out.holiday = minute.holiday;
  out.holidayNext = minute.holidayNext;
  out.fault = minute.fault;
  if(minute.ut1Valid)
  {
    out.ut1Valid = true;
    out.ut1Hundredths = minute.ut1Hundredths;
  }
}

const TimeReport &TimeDecoder::report(double now)
{
  out.heard = heardFor >= 3;
  out.snr = out.heard ? std::max(0.0f, std::min(99.0f, snrDb + 0.5f)) : 0;
  if(now - lastMark > TIME_AGE_MOST) valid = hasOther = false;
  out.valid = valid;
  out.second = -1;
  memset(out.code, 255, sizeof(out.code));
  if(synced && minuteAt >= 0)
  {
    const int32_t index = markIndex + int32_t(std::floor(now - nextMark));
    out.second = ((index - minuteAt) % 60 + 60) % 60;
    for(int i = 0; i <= out.second; i++)
    {
      const int32_t wanted = index - out.second + i;
      const Second &s = seconds[uint32_t(wanted) % SECONDS];
      if(wanted < 0 || s.index != wanted) continue;
      // RBU's marker is beside the two bits of its second.
      out.code[i] = s.markerBits && station != TIME_RBU ? 2 : s.bits[0] + 2 * s.bits[1];
    }
  }
  return out;
}
