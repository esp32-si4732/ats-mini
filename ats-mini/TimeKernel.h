#ifndef TIME_KERNEL_H
#define TIME_KERNEL_H

#include <cstddef>
#include <cstdint>

#include "TimeDecoder.h"

// The signal processor's program for the time stations: loads it into the
// receiver chip and reads its results. The chip is reached through these
// functions.
struct TimeBus
{
  // Send a command and read the reply, status byte first. False when the chip does not answer.
  bool (*exchange)(const uint8_t *command, size_t size, uint8_t *reply, size_t length);
  void (*wait)(uint32_t ms);
  int64_t (*now)();         // microseconds
};

// What a complex sum of a block is. Its phase turns by `turn` a block, from
// `start` at block 0, in 2^-32 of a cycle; block 0 begins `late` passes after pass 0.
struct TimeKernelSum
{
  TimeStationId station;
  uint8_t index;            // of the station's sums, as the decoder takes them
  uint32_t turn, start;
  float scale, late;
};

constexpr int TIME_SUMS_MOST = 8;

// The time stations are received in two sets, each with a program of its own.
enum TimeKernelPlan : uint8_t { TIME_PLAN_WEST, TIME_PLAN_EAST, TIME_PLANS };

struct TimeBlock
{
  uint32_t number;          // from 0 at the program's start, enough for two years
  int16_t sums[TIME_SUMS_MOST][2];
};

// Powers the chip up in AM, loads the plan's program, tunes and checks that it runs.
// -> nullptr, or what went wrong.
const char *timeKernelStart(const TimeBus &bus, TimeKernelPlan plan);

// From here on: of the plan that was started last.

// The length of a block.
double timeKernelBlockSeconds();
// The start of a station's block 0, in seconds after the program's start.
double timeKernelLate(TimeStationId station);
// Takes a station's sums out of a block. False when the program does not receive the station.
bool timeKernelSums(TimeStationId station, const TimeBlock &block, TimeSample *out);

// Counts what the running program has done since its start. The chip has only
// the last 16 bits of a block's number. Each start of a program needs a new one.
class TimeCounter
{
  public:
    // False when the chip did not answer, and when the counter is lost.
    bool read(const TimeBus &bus);

    // The reads were farther apart than the ring of blocks is long: blocks are
    // missing, and the program has to be started anew.
    bool lost() const { return isLost; }

    uint64_t block() const { return running; }  // number of the running block
    // The number of the block near the running one that has these last 16 bits.
    uint64_t whole(uint16_t number) const { return running + int16_t(number - uint16_t(running)); }

    // The program's own time, in seconds since its start, at the time `at` of
    // the bus. False when the last read did not give it.
    bool position(double &seconds, int64_t &at) const;

  private:
    uint64_t running = 0;
    uint16_t left = 0;      // passes left in the running block, 0: not read yet
    int64_t readAt = 0;
    bool any = false, isLost = false;
};

// Reads the blocks finished since the last read. Each start of a program needs
// a new one.
class TimeRing
{
  public:
    static constexpr int MOST = 53;     // blocks a read can bring
    static constexpr int FAILED = -1;

    // -> the number of blocks put in `out`, or FAILED when the chip did not
    // answer or the counter is lost.
    int read(const TimeBus &bus, TimeCounter &counter, TimeBlock *out);

  private:
    uint16_t next = 0;      // word address of the next block to read; 0: not started
};

#endif
