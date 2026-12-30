#ifndef TIME_DECODER_H
#define TIME_DECODER_H

#include "TimeSignals.h"
#include "TimeDecoderCodes.h"
#include "TimeDecoderMinutes.h"

// Reads a longwave time station's code from sums of its carrier over short
// blocks. No Arduino or chip calls.

// The most a block's number may be: 110 days of blocks of 18 ms.
constexpr uint32_t TIME_NUMBER_MOST = 1u << 29;

struct TimeSample
{
  float re, im;
};

class TimeDecoder
{
  public:
    static constexpr int SUMS_MOST = 5;

    // Complex sums a block of a station has: the carrier, and for RBU also the
    // sums 100 Hz above and below it and 312.5 Hz above and below it.
    static int sums(TimeStationId station) { return station == TIME_RBU ? SUMS_MOST : 1; }

    // blockSeconds: the length of a block, by the clock that `now` below is in.
    void begin(TimeStationId station, float blockSeconds);

    // The block that begins at number * blockSeconds. Numbers rise; a missing
    // number is a lost block. The carrier may turn by the error of the
    // receiver's clock, up to about 150 parts in a million. Numbers that go back
    // or jump by an hour or more begin a new clock, without the time read before.
    void block(uint32_t number, const TimeSample *sums);

    // The report at the time `now`, in seconds as the blocks' own times. markUs
    // is left alone: mark() gives the second mark that `utc` belongs to.
    const TimeReport &report(double now);
    // The last second mark received, in seconds, or a negative number.
    double mark() const { return synced || valid ? lastMark : -1; }

  private:
    static constexpr int FFT_SIZE = 128;        // blocks, 2 s
    static constexpr int STEP = 32;             // blocks between two looks at the carrier's frequency
    static constexpr int HISTORY = 1024;        // blocks kept, 16 s, a power of two
    static constexpr int BINS = 200;            // places in a second at which a second may begin
    static constexpr int SECONDS = 64;          // seconds kept, a power of two

    struct Block
    {
      TimeSample raw[SUMS_MOST];
      TimeSample turned[SUMS_MOST];             // without the carrier's turning
      TimeSample reference;                     // the carrier about this block
      float value;                              // what the station's code changes
      TimeSample tone[2];                       // RBU: the phase's part at 100 and 312.5 Hz
      bool received;
    };

    struct Second
    {
      int32_t index;                            // counted from the first mark
      uint8_t bits[2];
      float margin[2];                          // how much more likely than the opposite, natural logarithm
      float marker;                             // 1: the minute's marker, 0: none
      float markerMargin;
      bool markerBits;                          // the marker is the likeliest
    };

    Block &at(uint32_t number) { return history[number % HISTORY]; }
    const Block &at(uint32_t number) const { return history[number % HISTORY]; }
    float overlap(float from, float to) const;
    void takeFrequency();
    void turn(uint32_t from, uint32_t to);
    void refer(uint32_t number);
    void foldValue(uint32_t number);
    void foldTones(uint32_t number);
    void addFold(uint32_t bin, float value, float weight);
    float foldMean(float from, float to) const;
    float findMark(float &quality) const;
    bool marksCertain() const;
    void carryTime();
    void follow();
    void restart();
    bool readSecond(double mark, Second &out);
    bool readKeyed(double mark, Second &out);
    bool readPhase(double mark, Second &out);
    bool readTones(double mark, Second &out);
    float toneSums(double from, TimeSample *sum) const;
    void takeSecond(const Second &second);
    void takeMinute(int32_t first);
    bool readMinute(int32_t first, TimeMinute &minute);
    bool minuteBits(int32_t first, TimeBits &bits) const;
    bool addCertainty(int32_t first, TimeMinute &minute);
    void takeLevel(double mark);

    Block history[HISTORY];
    float fold[BINS], foldWeight[BINS];
    Second seconds[SECONDS];
    float markerSum[60];

    TimeStationId station;
    double blockLength;
    float binsPerBlock;
    uint32_t next, firstBlock;                  // number of the next block, and of the first one
    uint32_t newest;                            // number given last
    uint32_t turnedTo, referredTo, foldedTo;    // blocks done by each step
    uint32_t foldBin;                           // RBU: the next place in time, in bins, to be folded
    bool started;
    float phase, frequency;                     // cycles, cycles a block
    float carrier, noise;                       // powers a block, by the spectrum
    float levelCarrier, levelNoise;             // by the unmodulated part of each second
    float snrDb;
    uint16_t heardFor;
    uint32_t looks;

    TimeSample tonePhase[2];                    // RBU: mean phase of each tone at a symbol's start
    float toneError;                            // RBU: mean square error of a symbol, whose size is 1

    bool synced;
    int misses, clearMarks;
    int undecoded;                              // seconds since the last whole minute
    double nextMark, lastMark;
    int32_t markIndex;                          // of nextMark
    int minuteAt;                               // index modulo 60 of the minute's first second, -1 when not known

    RbuMinutes minutes;
    TimeMinute unsure;                          // the last minute that was not certain enough
    int64_t unsureZero;                         // Unix time of index 0 by it
    bool hasUnsure;
    bool valid;
    int64_t utcZero;                            // Unix time of index 0
    int64_t other;                              // the same by a code that does not agree
    bool hasOther;
    TimeReport out;
};

#endif
