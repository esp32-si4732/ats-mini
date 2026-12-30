#ifndef TIME_DECODER_MINUTES_H
#define TIME_DECODER_MINUTES_H

#include "TimeDecoderCodes.h"

// Adds up the last minutes of RBU's code, for a signal too weak to read from
// one minute. The date stays the same from minute to minute, and the hour and
// the minute go on in a known way.
class RbuMinutes
{
  public:
    static constexpr int MOST = 15;

    void clear() { count = 0; }

    // The minute whose first second is `first`. A value above 0 is a 1, and its
    // size is the natural logarithm of how much more likely that is than a 0.
    // A second that was not received has 0.
    void add(int32_t first, const float (&values)[2][60]);

    // The code of the last minute as all of them give it, to be checked like a
    // code from one minute. False when the hour and the minute are not clear.
    bool combine(TimeBits &out) const;

  private:
    struct Minute
    {
      int32_t first;
      float values[2][60];
      float hours[24], minutes[60];     // how well each value fits
    };

    // Back from the last minute, 0 to count - 1.
    const Minute &before(int back) const { return kept[(newest + MOST - back) % MOST]; }

    Minute kept[MOST];
    int count, newest;
};

#endif
