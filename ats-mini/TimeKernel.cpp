#include "TimeKernel.h"
#include "TimeKernelDataEast.h"

#include <cmath>
#include <cstring>

namespace timeKernelWest
{
#include "TimeKernelData.h"
}

#define SAME_IN_BOTH(name) \
  using timeKernelWest::name; \
  static_assert(timeKernelWest::name == timeKernelEast::name, #name " differs between the plans")

SAME_IN_BOTH(TIME_KERNEL_LEFT);
SAME_IN_BOTH(TIME_KERNEL_NUMBER);
SAME_IN_BOTH(TIME_KERNEL_WRITE);
SAME_IN_BOTH(TIME_KERNEL_PROGRAM);
SAME_IN_BOTH(TIME_KERNEL_WORDS);
SAME_IN_BOTH(TIME_KERNEL_TUNE_KHZ);
SAME_IN_BOTH(TIME_RING_FIRST);
SAME_IN_BOTH(TIME_BLOCK_PASSES);
SAME_IN_BOTH(TIME_PASS_SECONDS);

// What differs
struct Plan
{
  const uint16_t *tables, *cleared;
  const uint32_t *program;
  size_t tableWords, clearedWords, programWords;
  const TimeKernelSum *layout;
  const TimeStationId (*shared)[2];
  uint8_t sharedCount, sums, blocks;
};

static const Plan plans[TIME_PLANS] =
{
  {
    timeKernelWest::timeKernelTables, timeKernelWest::timeKernelCleared, timeKernelWest::timeKernelProgram,
    sizeof(timeKernelWest::timeKernelTables) / 2, sizeof(timeKernelWest::timeKernelCleared) / 2, sizeof(timeKernelWest::timeKernelProgram) / 4,
    timeKernelWest::timeKernelLayout, nullptr, 0, timeKernelWest::TIME_RING_SUMS, timeKernelWest::TIME_RING_BLOCKS
  },
  {
    timeKernelEast::timeKernelTables, timeKernelEast::timeKernelCleared, timeKernelEast::timeKernelProgram,
    sizeof(timeKernelEast::timeKernelTables) / 2, sizeof(timeKernelEast::timeKernelCleared) / 2, sizeof(timeKernelEast::timeKernelProgram) / 4,
    timeKernelEast::timeKernelLayout, timeKernelEast::timeKernelShared, sizeof(timeKernelEast::timeKernelShared) / sizeof(*timeKernelEast::timeKernelShared),
    timeKernelEast::TIME_RING_SUMS, timeKernelEast::TIME_RING_BLOCKS
  },
};
static const Plan *plan = plans;

static_assert(timeKernelWest::TIME_RING_SUMS <= TIME_SUMS_MOST && timeKernelWest::TIME_RING_BLOCKS <= TimeRing::MOST &&
              timeKernelEast::TIME_RING_SUMS <= TIME_SUMS_MOST && timeKernelEast::TIME_RING_BLOCKS <= TimeRing::MOST, "a read must hold the ring");

static constexpr uint8_t CHIP_ERROR = 0x40;     // status bits
static constexpr uint8_t TUNE_COMPLETE = 0x01;
static constexpr uint16_t LEFT_LEAST = 300;     // fewer passes left: the block may end during the read

template<size_t SIZE> static bool send(const TimeBus &bus, const uint8_t (&command)[SIZE], uint8_t *reply = nullptr, size_t length = 1)
{
  uint8_t status[8];
  if(!reply) reply = status;
  return bus.exchange(command, SIZE, reply, length) && !(reply[0] & CHIP_ERROR);
}

static bool writeWord(const TimeBus &bus, uint16_t address, uint16_t value)
{
  const uint8_t command[] = {0xf1, 2, uint8_t(address >> 8), uint8_t(address), uint8_t(value), uint8_t(value >> 8)};
  return send(bus, command);
}

static bool readBytes(const TimeBus &bus, uint16_t address, uint8_t *out, size_t count)
{
  while(count)
  {
    const uint8_t n = count < 3 ? count : 3;
    const uint8_t command[] = {0xf0, n, uint8_t(address >> 8), uint8_t(address)};
    uint8_t reply[4];
    if(!send(bus, command, reply, n + 1)) return false;
    memcpy(out, reply + 1, n);
    address += n;
    out += n;
    count -= n;
  }
  return true;
}

static bool readWord(const TimeBus &bus, uint16_t address, uint16_t &value)
{
  uint8_t bytes[2];
  if(!readBytes(bus, address, bytes, 2)) return false;
  value = bytes[0] | bytes[1] << 8;
  return true;
}

static bool powerUp(const TimeBus &bus)
{
  static const uint8_t down[] = {0x11}, up[] = {0x01, 0x11, 0x05};    // AM, analog audio, crystal
  static const uint8_t volume[] = {0x12, 0, 0x40, 0x00, 0, 0}, mute[] = {0x12, 0, 0x40, 0x01, 0, 3};
  bus.wait(20);         // for the command before
  if(!send(bus, down)) return false;
  bus.wait(200);
  if(!send(bus, up)) return false;
  bus.wait(600);
  return send(bus, volume) && send(bus, mute);
}

static bool writeKernel(const TimeBus &bus)
{
  for(const uint16_t *t = plan->tables; t < plan->tables + plan->tableWords; t += 2 + t[1])
    for(int i = 0; i < t[1]; i++) if(!writeWord(bus, t[0] + 2 * i, t[2 + i])) return false;
  for(size_t c = 0; c < plan->clearedWords; c += 2)
    for(int i = 0; i < plan->cleared[c + 1]; i++) if(!writeWord(bus, plan->cleared[c] + 2 * i, 0)) return false;
  uint16_t address = TIME_KERNEL_PROGRAM;
  for(size_t i = 0; i < plan->programWords; i++)
  {
    const uint32_t word = plan->program[i];
    // A word takes effect with its high half.
    if(!writeWord(bus, address, word) || !writeWord(bus, address + 2, word >> 16)) return false;
    address += 4;
  }
  return true;
}

static bool sameTables(const TimeBus &bus)
{
  for(const uint16_t *t = plan->tables; t < plan->tables + plan->tableWords; t += 2 + t[1])
    for(int i = 0; i < t[1]; i += 32)
    {
      const int words = t[1] - i < 32 ? t[1] - i : 32;
      uint8_t bytes[64];
      if(!readBytes(bus, t[0] + 2 * i, bytes, 2 * words)) return false;
      for(int j = 0; j < words; j++) if((bytes[2 * j] | bytes[2 * j + 1] << 8) != t[2 + i + j]) return false;
    }
  return true;
}

static bool tune(const TimeBus &bus)
{
  static const uint8_t limits[][7] =
  {
    {0xf1, 3, 0x21, 0xd9, 0, 0, 0}, {0xf1, 1, 0x21, 0xdc, 0}, {0xf1, 3, 0x21, 0xdd, 0xff, 0xff, 0xff}, {0xf1, 1, 0x21, 0xe0, 0xff}
  };
  uint8_t reply[8];
  for(const auto &limit : limits)
    if(!bus.exchange(limit, 4 + limit[1], reply, 1) || (reply[0] & CHIP_ERROR)) return false;

  static const uint8_t frequency[] = {0x40, 0, TIME_KERNEL_TUNE_KHZ >> 8, TIME_KERNEL_TUNE_KHZ & 0xff, 0, 0};
  static const uint8_t status[] = {0x14}, tuned[] = {0x42, 1}, gainHeld[] = {0x48, 1, 0}, gain[] = {0x47};
  if(!send(bus, frequency)) return false;
  int tries = 0;
  do
  {
    if(tries++ == 60) return false;
    bus.wait(50);
    if(!send(bus, status, reply)) return false;
  } while(!(reply[0] & TUNE_COMPLETE));
  if(!send(bus, tuned, reply, 4) || (reply[2] << 8 | reply[3]) != TIME_KERNEL_TUNE_KHZ) return false;
  if(!send(bus, gainHeld)) return false;
  bus.wait(500);
  return send(bus, gain, reply, 3) && (reply[1] & 1) && !reply[2];
}

const char *timeKernelStart(const TimeBus &bus, TimeKernelPlan wanted)
{
  plan = &plans[wanted];
  if(!powerUp(bus)) return "Chip does not start";
  if(!writeKernel(bus)) return "Chip refused the program";
  if(!sameTables(bus)) return "Program tables damaged";
  if(!tune(bus)) return "Chip does not tune";
  uint16_t before, after;
  if(!readWord(bus, TIME_KERNEL_NUMBER, before)) return "Chip does not answer";
  bus.wait(100);
  if(!readWord(bus, TIME_KERNEL_NUMBER, after)) return "Chip does not answer";
  const uint16_t blocks = after - before;
  return blocks >= 4 && blocks <= 20 ? nullptr : "Program does not run";
}

double timeKernelBlockSeconds() { return TIME_BLOCK_PASSES * TIME_PASS_SECONDS; }

// The station whose sums a station takes: its own, or another's on the same frequency.
static TimeStationId sumsOf(TimeStationId station)
{
  for(int i = 0; i < plan->sharedCount; i++) if(plan->shared[i][0] == station) return plan->shared[i][1];
  return station;
}

double timeKernelLate(TimeStationId station)
{
  station = sumsOf(station);
  for(int i = 0; i < plan->sums; i++) if(plan->layout[i].station == station) return plan->layout[i].late * TIME_PASS_SECONDS;
  return 0;
}

bool timeKernelSums(TimeStationId station, const TimeBlock &block, TimeSample *out)
{
  station = sumsOf(station);
  bool found = false;
  for(int i = 0; i < plan->sums; i++)
  {
    const TimeKernelSum &s = plan->layout[i];
    if(s.station != station) continue;
    found = true;
    // The spectrum in the chip is reversed.
    const float angle = int32_t(s.start + s.turn * block.number) * (6.28318531f / 4294967296.0f);
    const float c = cosf(angle) * s.scale, d = sinf(angle) * s.scale;
    const float re = block.sums[i][0], im = block.sums[i][1];
    out[s.index] = {re * c + im * d, re * d - im * c};
  }
  return found;
}

bool TimeCounter::read(const TimeBus &bus)
{
  if(isLost) return false;
  uint16_t number, passes, again;
  int64_t at;
  int tries = 0;
  do
  {
    if(tries++ == 3) return false;
    if(!readWord(bus, TIME_KERNEL_NUMBER, number) || !readWord(bus, TIME_KERNEL_LEFT, passes)) return false;
    at = bus.now();
    if(!readWord(bus, TIME_KERNEL_NUMBER, again)) return false;
  } while(number != again || passes > TIME_BLOCK_PASSES);
  if(any && at - readAt > plan->blocks * timeKernelBlockSeconds() * 1e6)
  {
    isLost = true;
    return false;
  }
  running += uint16_t(number - uint16_t(running));
  left = passes;
  readAt = at;
  any = true;
  return true;
}

bool TimeCounter::position(double &seconds, int64_t &at) const
{
  if(left < LEFT_LEAST) return false;
  seconds = ((running + 1) * TIME_BLOCK_PASSES - left) * TIME_PASS_SECONDS;
  at = readAt;
  return true;
}

int TimeRing::read(const TimeBus &bus, TimeCounter &counter, TimeBlock *out)
{
  const int words = 1 + 2 * plan->sums;
  const uint16_t ringEnd = TIME_RING_FIRST + words * plan->blocks;
  uint16_t write, again;
  // A block that ends between the two is brought by the next read.
  if(!readWord(bus, TIME_KERNEL_WRITE, write) || !counter.read(bus)) return FAILED;
  if(write < TIME_RING_FIRST || write >= ringEnd || (write - TIME_RING_FIRST) % words) return FAILED;

  uint16_t from = next ? next : TIME_RING_FIRST;
  const int count = (write >= from ? write - from : write + ringEnd - TIME_RING_FIRST - from) / words;
  const uint64_t running = counter.block();
  int stored = 0;
  for(int i = 0; i < count; i++)
  {
    uint8_t b[2 * (1 + 2 * TIME_SUMS_MOST)];
    // After a failure the next read brings these blocks again.
    if(!readBytes(bus, TIME_KERNEL_WORDS + 2 * from, b, 2 * words)) return FAILED;
    const uint16_t number = b[0] | b[1] << 8;
    from += words;
    if(from == ringEnd) from = TIME_RING_FIRST;
    // A block written over during this read has a later number; the next read brings it again.
    const uint16_t back = running - 1 - number;
    if(back >= plan->blocks || back >= running) continue;
    TimeBlock &block = out[stored++];
    block.number = running - 1 - back;
    for(int j = 0; j < plan->sums; j++)
      for(int k = 0; k < 2; k++) block.sums[j][k] = b[2 + 4 * j + 2 * k] | b[3 + 4 * j + 2 * k] << 8;
  }

  // The block that the program wrote next may have been read half old, half new.
  if(!readWord(bus, TIME_KERNEL_NUMBER, again)) return FAILED;
  next = from;
  const uint64_t begun = counter.whole(again);
  int kept = 0;
  for(int i = 0; i < stored; i++) if(uint64_t(out[i].number) + plan->blocks > begun) out[kept++] = out[i];
  return kept;
}
