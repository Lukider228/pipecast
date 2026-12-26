#include "audio/Spectrum.h"

#include "audio/AudioData.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sp {
namespace {

constexpr double kLowest  = 45;    ///< hertz; below it is felt rather than heard
constexpr double kHighest = 15000;

/// What is shown as nothing and as everything, in decibels.
constexpr float kFloor = -60;
constexpr float kTop   = -6;
/// Music has less and less in it towards the top. Shown as it is, the right half
/// would hardly ever light up.
constexpr float kTilt = 3.2f; ///< decibels per octave

} // namespace

void Spectrum::setBands(int bands)
{
    m_levels.assign(size_t(std::max(1, bands)), 0.0f);
    m_edges.resize(m_levels.size() + 1);
    for (size_t i = 0; i < m_edges.size(); ++i) {
        const double pitch = kLowest * std::pow(kHighest / kLowest, double(i) / double(m_levels.size()));
        m_edges[i] = float(pitch * kFrames / kSampleRate);
    }
    if (m_window.empty()) {
        m_window.resize(kFrames);
        m_place.resize(kFrames);
        for (std::vector<float> *numbers : {&m_real, &m_imag, &m_turnReal, &m_turnImag}) {
            numbers->resize(kFrames);
        }
        for (int i = 0, place = 0; i < kFrames; ++i) {
            m_window[size_t(i)] = float(0.5 - 0.5 * std::cos(2 * std::numbers::pi * i / (kFrames - 1)));
            m_place[size_t(i)] = place;
            int bit = kFrames >> 1;
            for (; place & bit; bit >>= 1) {
                place ^= bit;
            }
            place ^= bit;
        }
        for (int half = 1; half < kFrames; half *= 2) {
            for (int k = 0; k < half; ++k) {
                m_turnReal[size_t(half + k)] = float(std::cos(std::numbers::pi * k / half));
                m_turnImag[size_t(half + k)] = float(-std::sin(std::numbers::pi * k / half));
            }
        }
    }
}

float Spectrum::pitchOf(int band) const
{
    return std::sqrt(m_edges[size_t(band)] * m_edges[size_t(band) + 1]) * float(kSampleRate) / kFrames;
}

/// The fast Fourier transform, in place, of what lies in the order of m_place.
/// Thirty lines of it are less than a library to depend on.
///
/// Real and imaginary halves apart, and the turns of every stage in a row: with
/// std::complex, which looks for infinities after every product, this took three
/// and a half times as long and was most of what the equaliser cost.
void Spectrum::transform()
{
    for (int half = 1; half < kFrames; half *= 2) {
        const float *turnReal = &m_turnReal[size_t(half)];
        const float *turnImag = &m_turnImag[size_t(half)];
        for (int start = 0; start < kFrames; start += half * 2) {
            float *__restrict evenReal = &m_real[size_t(start)];
            float *__restrict evenImag = &m_imag[size_t(start)];
            float *__restrict oddReal = evenReal + half;
            float *__restrict oddImag = evenImag + half;
            for (int k = 0; k < half; ++k) {
                const float real = oddReal[k] * turnReal[k] - oddImag[k] * turnImag[k];
                const float imag = oddReal[k] * turnImag[k] + oddImag[k] * turnReal[k];
                oddReal[k] = evenReal[k] - real;
                oddImag[k] = evenImag[k] - imag;
                evenReal[k] += real;
                evenImag[k] += imag;
            }
        }
    }
}

const std::vector<float> &Spectrum::of(const float *samples)
{
    for (int i = 0; i < kFrames; ++i) {
        m_real[size_t(m_place[size_t(i)])] = samples[i] * m_window[size_t(i)];
    }
    std::fill(m_imag.begin(), m_imag.end(), 0.0f);
    transform();

    // A sine of full height comes out as one: half of it is in the mirrored part,
    // and the window takes another half.
    const auto height = [this](int bin) {
        const float real = m_real[size_t(bin)];
        const float imag = m_imag[size_t(bin)];
        return std::sqrt(real * real + imag * imag) * 4 / kFrames;
    };
    for (size_t band = 0; band < m_levels.size(); ++band) {
        const float from = m_edges[band];
        const float to = m_edges[band + 1];
        float top = 0;
        if (int(from) == int(to)) {
            // Low down a band is narrower than what can be told apart. In between
            // is what is between the neighbours, or they would move in lockstep.
            const float middle = (from + to) / 2 - 0.5f;
            const int bin = std::max(1, int(middle));
            const float part = std::clamp(middle - float(bin), 0.0f, 1.0f);
            top = height(bin) * (1 - part) + height(bin + 1) * part;
        } else {
            for (int bin = std::max(1, int(from)); bin <= int(to) && bin < kFrames / 2; ++bin) {
                top = std::max(top, height(bin));
            }
        }
        const float octaves = std::log2(pitchOf(int(band)) / 1000.0f);
        const float level = 20 * std::log10(std::max(top, 1e-7f)) + kTilt * octaves;
        m_levels[band] = top < 1e-6f ? 0.0f : std::clamp((level - kFloor) / (kTop - kFloor), 0.0f, 1.0f);
    }
    return m_levels;
}

} // namespace sp
