#ifndef TIME_DECODER_POWER_H
#define TIME_DECODER_POWER_H

#include "TimeDecoder.h"
#include "TimeDecoderFrames.h"

// Reads the code of a longwave time station that keys its carrier between full
// and low power for tenths of a second: WWVB, JJY and BPC. Input and calls are
// those of TimeDecoder. No Arduino or chip calls.
class TimeDecoderPower
{
  public:
    // blockSeconds: the length of a block, at least 16 ms, by the clock that `now`
    // below is in.
    void begin(TimeStationId station, float blockSeconds);

    // The block that begins at number * blockSeconds. Numbers rise; a missing
    // number is a lost block. Numbers that go back or jump by an hour or more
    // begin a new clock, without the time read before.
    void block(uint32_t number, const TimeSample *sum);

    // The report at the time `now`, in seconds as the blocks' own times. markUs
    // is left alone: mark() gives the second mark that `utc` belongs to.
    const TimeReport &report(double now);
    // The last clear second mark, in seconds, or a negative number.
    double mark() const { return lastMark; }

  private:
    static constexpr int RAW = 1024;            // blocks kept as received, a power of two
    static constexpr int VALUES = 4096;         // blocks kept without the carrier, 63 s, a power of two
    static constexpr int LINES = 89;            // places in the spectrum, 0.5 Hz apart
    static constexpr int BINS = 100;            // places in a second at which a second may begin
    static constexpr int SECONDS = 64;          // symbols kept, a power of two
    static constexpr int PAST = 8;              // frames kept

    // What is left to do with the blocks before `ready`.
    enum Stage { NO_WORK, LINES_LEFT, VALUES_LEFT, MARK_LEFT, SECONDS_LEFT, STAGES };

    struct Symbol
    {
      int32_t index;                            // of the second, counted from the first mark
      uint8_t value;
    };

    void restart(uint32_t number);
    void cutStatic(uint32_t end);
    void work();
    void takeLine(uint32_t end);
    void findCarrier();
    void takeValues(uint32_t to);
    void findMark();
    void readSeconds();
    void takeTenths(double start, int count);
    void compare(int count, bool callSign);
    float lead(int second, int a, int b) const;
    void bestSymbols(int second, bool data, int (&best)[2]) const;
    bool readFrame(TimeFrame &frame);
    void takeFrame(const TimeFrame &frame);
    void findMinute();
    TimeSample carrierOf(uint32_t number) const;
    int32_t indexAt(double time) const;

    TimeSample raw[RAW], cut[RAW];              // cut: with static limited
    bool received[RAW];
    TimeSample turned[RAW];                     // the carrier without its turning
    float scratch[RAW];
    float values[VALUES];                       // the carrier's size; not a number: lost

    float tenths[60][10];                       // means of the values
    bool whole[60];                             // enough blocks of the second were received
    float misfit[60][TimeKeying::SYMBOLS_MOST]; // of each symbol to each second
    float high;                                 // the last seconds' full power, as a value

    Symbol symbols[SECONDS];
    TimeFrame past[PAST];

    TimeStationId station;
    const TimeKeying *keying;
    double blockLength;
    int stepBlocks, windowBlocks;               // in half a second and in 10 s
    Stage stage;
    bool started;
    uint32_t first, next;                       // numbers of the first block and of the next one
    uint32_t ready, lined, valued;              // blocks before these are without static, in the spectrum, and have a value

    float line[LINES];                          // the spectrum's powers
    TimeSample lineTurn[LINES];                 // a block's turn at each place
    int lines;
    TimeSample lagged;                          // the carrier's turn over a little more than half a second
    float turn;                                 // of the carrier, radians a block
    float noise;                                // power in a block
    float snrDb;
    uint16_t heardFor;

    double place;                               // a second mark
    bool clear;                                 // it stands out of the noise
    double frameStart;                          // of the frame to be read next
    bool framed;                                // a whole frame has been looked at
    double lastMark;                            // the last clear one
    int32_t lastIndex;
    int minuteAt;                               // index modulo 60 of the minute's first second, -1 when not known
    int pastCount;

    bool valid, doubted;                        // doubted: other frames told another time
    int64_t utcZero;                            // Unix time of index 0
    TimeReport out;
};

#endif
