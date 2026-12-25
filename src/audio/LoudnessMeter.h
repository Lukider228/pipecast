#pragma once

#include <cstdint>
#include <vector>

namespace sp {

/// Measures how loud a recording is to the ear, in LUFS (ITU-R BS.1770).
///
/// Neither the peak nor the average level answers that. A quiet voice with
/// one click has a high peak, and a second of sound followed by a second of
/// silence has a low average. The standard weighs frequencies the way hearing
/// does, looks at 400 ms at a time, and leaves the silence out.
///
/// Expects 48 kHz stereo — the format everything here is decoded into.
class LoudnessMeter {
public:
    void add(const int16_t *samples, int frames);

    /// −100 when there is nothing but silence.
    double lufs() const;

private:
    struct Biquad {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        double run(double x, const double (&c)[5]);
    };

    Biquad m_shelf[2];
    Biquad m_highPass[2];

    /// The energy of consecutive 100 ms steps; four of them make a block.
    std::vector<double> m_steps;
    double  m_energy = 0;
    int     m_filled = 0;
    /// The whole recording at once, for what is shorter than a block.
    double  m_total = 0;
    int64_t m_frames = 0;
};

} // namespace sp
