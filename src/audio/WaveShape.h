#pragma once

#include <algorithm>
#include <cmath>

namespace sp {

/// How tall a stretch of sound is drawn, 0…1, from its highest peak and its
/// effective level, both 0…1.
///
/// Neither will do alone. Peaks turn every recording mastered to the limit
/// into a solid bar, and nearly all meme sounds are: there is nothing to see
/// in them. The effective level loses short sharp hits. Between the two the
/// outline keeps both, and the loud part of a loud recording still stands out
/// from the rest of it.
///
/// One function for the tiles and for the timeline: the same sound must not
/// look like two different ones.
inline float waveShape(float peak, float rms)
{
    return std::min(1.0f, std::sqrt(peak * rms * 1.35f));
}

} // namespace sp
