#include "TimeDecoderMinutes.h"

#include <algorithm>
#include <cmath>
#include <cstring>

static constexpr float CLEAR_MARGIN = 8;    // of the best hour and minute over the next
static constexpr int DAY = 24 * 60;

// A number in decimal digits with its even parity, the first bit lowest.
struct Pattern
{
  uint8_t bits, size;
  Pattern(int value, int tens) : bits(0), size(tens + 5)
  {
    const int code = value / 10 << 4 | value % 10;
    for(int i = 0; i < size - 1; i++)
    {
      const uint8_t bit = code >> (size - 2 - i) & 1;
      bits |= bit << i;
      bits ^= bit << (size - 1);
    }
  }
  bool operator[](int i) const { return bits >> i & 1; }
};

static constexpr int HOUR_TENS = 2, MINUTE_TENS = 3;
static constexpr int HOUR_FIRST = 47, HOUR_PARITY = 57, MINUTE_FIRST = 53, MINUTE_PARITY = 58;

// How well the values fit an hour or a minute, whose last bit is the parity's.
static float fit(const float (&values)[2][60], const Pattern &pattern, int first, int parity)
{
  float sum = 0;
  for(int i = 0; i < pattern.size; i++)
  {
    const float value = i < pattern.size - 1 ? values[0][first + i] : values[1][parity];
    sum += pattern[i] ? value : -value;
  }
  return sum / 2;
}

void RbuMinutes::add(int32_t first, const float (&values)[2][60])
{
  if(count && first <= kept[newest].first) clear();
  newest = count ? (newest + 1) % MOST : 0;
  count = std::min(count + 1, int(MOST));
  Minute &m = kept[newest];
  m.first = first;
  memcpy(m.values, values, sizeof(m.values));
  for(int i = 0; i < 24; i++) m.hours[i] = fit(values, Pattern(i, HOUR_TENS), HOUR_FIRST, HOUR_PARITY);
  for(int i = 0; i < 60; i++) m.minutes[i] = fit(values, Pattern(i, MINUTE_TENS), MINUTE_FIRST, MINUTE_PARITY);
}

bool RbuMinutes::combine(TimeBits &out) const
{
  if(!count) return false;
  const int32_t last = before(0).first;
  int ago[MOST];                      // minutes from each to the last
  int used = 0;
  while(used < count && (last - before(used).first) / 60 < DAY)
  {
    ago[used] = (last - before(used).first) / 60;
    used++;
  }

  // The time of day of the last minute's code
  int best = 0;
  float most = -1e9f, next = -1e9f;
  for(int time = 0; time < DAY; time++)
  {
    float sum = 0;
    for(int i = 0; i < used; i++)
    {
      const int then = (time - ago[i] + DAY) % DAY;
      sum += before(i).hours[then / 60] + before(i).minutes[then % 60];
    }
    if(sum > most)
    {
      next = most;
      most = sum;
      best = time;
    }
    else next = std::max(next, sum);
  }
  if(most - next < CLEAR_MARGIN) return false;

  // Everything that stays the same. A date holds from the midnight before.
  float sums[2][60];
  memset(sums, 0, sizeof(sums));
  for(int i = 0; i < used && ago[i] <= best; i++)
    for(int row = 0; row < 2; row++)
      for(int second = 0; second < 60; second++) sums[row][second] += before(i).values[row][second];

  // The day number changes with the date in UTC.
  int zone = 0;
  for(int second = 19; second < 24; second++) zone += sums[0][second] > 0 ? (second == 19 ? 10 : 1 << (23 - second)) : 0;
  if(sums[0][18] > 0) zone = -zone;
  const int universal = ((best - 60 * zone) % DAY + DAY) % DAY;
  static const uint8_t dayNumber[] = {18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 49, 50};
  for(uint8_t second : dayNumber)
  {
    sums[1][second] = 0;
    for(int i = 0; i < used && ago[i] <= universal; i++) sums[1][second] += before(i).values[1][second];
  }

  // The hour and the minute: each bit of an earlier minute is turned round
  // where the last minute has the opposite.
  static const struct { uint8_t tens, first, parity; } fields[] = {{HOUR_TENS, HOUR_FIRST, HOUR_PARITY}, {MINUTE_TENS, MINUTE_FIRST, MINUTE_PARITY}};
  for(int f = 0; f < 2; f++)
  {
    const Pattern now(f ? best % 60 : best / 60, fields[f].tens);
    for(int i = 0; i < now.size; i++)
    {
      const int row = i < now.size - 1 ? 0 : 1, second = row ? fields[f].parity : fields[f].first + i;
      sums[row][second] = 0;
      for(int j = 0; j < used; j++)
      {
        const int time = (best - ago[j] + DAY) % DAY;
        const Pattern then(f ? time % 60 : time / 60, fields[f].tens);
        sums[row][second] += then[i] == now[i] ? before(j).values[row][second] : -before(j).values[row][second];
      }
    }
  }

  for(int row = 0; row < 2; row++)
    for(int second = 0; second < 60; second++)
    {
      out.bit[row][second] = sums[row][second] > 0;
      out.margin[row][second] = std::fabs(sums[row][second]);
    }
  return true;
}
