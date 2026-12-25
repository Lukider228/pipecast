#include "audio/LoudnessMeter.h"

#include "audio/AudioData.h"

#include <cmath>

namespace sp {
namespace {

constexpr int kStep = kSampleRate / 10;

// b0, b1, b2, a1, a2 — the standard's own coefficients for 48 kHz.
constexpr double kShelf[5] = {1.53512485958697, -2.69169618940638, 1.19839281085285,
                              -1.69065929318241, 0.73248077421585};
constexpr double kHighPass[5] = {1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621};

double toLufs(double energy) { return -0.691 + 10.0 * std::log10(energy); }

} // namespace

double LoudnessMeter::Biquad::run(double x, const double (&c)[5])
{
    const double y = c[0] * x + c[1] * x1 + c[2] * x2 - c[3] * y1 - c[4] * y2;
    x2 = x1;
    x1 = x;
    y2 = y1;
    y1 = y;
    return y;
}

void LoudnessMeter::add(const int16_t *samples, int frames)
{
    for (int i = 0; i < frames; ++i) {
        double energy = 0;
        for (int ch = 0; ch < kChannels; ++ch) {
            const double x = samples[i * kChannels + ch] / 32768.0;
            const double y = m_highPass[ch].run(m_shelf[ch].run(x, kShelf), kHighPass);
            energy += y * y;
        }
        m_energy += energy;
        m_total += energy;
        if (++m_filled == kStep) {
            m_steps.push_back(m_energy / kStep);
            m_energy = 0;
            m_filled = 0;
        }
    }
    m_frames += frames;
}

double LoudnessMeter::lufs() const
{
    constexpr double kSilence = -100.0;
    if (m_frames == 0 || m_total <= 0) {
        return kSilence;
    }

    std::vector<double> blocks;
    for (size_t i = 3; i < m_steps.size(); ++i) {
        blocks.push_back((m_steps[i] + m_steps[i - 1] + m_steps[i - 2] + m_steps[i - 3]) / 4);
    }
    if (blocks.empty()) {
        // Half of all meme sounds are shorter than a block and a half.
        blocks.push_back(m_total / double(m_frames));
    }

    // Two passes of gating: first what is silence outright, then what is
    // silence next to the rest of the recording.
    auto meanAbove = [&blocks](double threshold) {
        double sum = 0;
        int count = 0;
        for (double e : blocks) {
            if (e > 0 && toLufs(e) > threshold) {
                sum += e;
                ++count;
            }
        }
        return count ? sum / count : 0.0;
    };
    const double loud = meanAbove(-70.0);
    if (loud <= 0) {
        return kSilence;
    }
    const double gated = meanAbove(toLufs(loud) - 10.0);
    return toLufs(gated > 0 ? gated : loud);
}

} // namespace sp
