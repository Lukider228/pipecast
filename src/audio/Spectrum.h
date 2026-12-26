#pragma once

#include <vector>

namespace sp {

/// How loud a sound is at each pitch, low ones first, the way an equaliser shows
/// it: equal steps to the ear, not equal numbers of hertz.
class Spectrum {
public:
    /// How much of the sound is looked at: 85 ms, enough to tell one bass note
    /// from another.
    static constexpr int kFrames = 4096;

    explicit Spectrum(int bands) { setBands(bands); }
    void setBands(int bands);
    int  bands() const { return int(m_levels.size()); }

    /// `samples` holds the last kFrames ones, mono, the oldest first. Returns
    /// 0…1 for every band.
    const std::vector<float> &of(const float *samples);

    /// The middle of a band, in hertz.
    float pitchOf(int band) const;

private:
    void transform();

    std::vector<float> m_window;
    std::vector<int>   m_place;               ///< where each sample goes at the start
    std::vector<float> m_real;
    std::vector<float> m_imag;
    std::vector<float> m_turnReal;            ///< the roots of one, stage after stage
    std::vector<float> m_turnImag;
    std::vector<float> m_edges;               ///< in bins, one more than bands
    std::vector<float> m_levels;
};

} // namespace sp
