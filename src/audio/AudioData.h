#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace sp {

/// The format everything inside the engine lives in. We convert to it once
/// while decoding and never convert again anywhere: the mixer runs with no
/// resampling and no surprises.
inline constexpr int kSampleRate = 48000;
inline constexpr int kChannels   = 2;

/// How many frames collapse into a single waveform peak pair.
/// 512 frames ≈ 10.7 ms, so ~93 peaks per second: an hour-long mix comes
/// to about 1 MB of peaks — drawn instantly at any zoom level.
inline constexpr int kPeakBlock = 512;

struct Peak {
    int16_t  min;
    int16_t  max;
    /// The effective level of the block. The extremes say how far the wave
    /// reaches; this says how loud it is to the ear. A recording mastered to
    /// the limit touches the ceiling all the way through, and by its extremes
    /// alone it would be a solid bar.
    uint16_t rms;
};

/// A decoded sound held in memory.
///
/// Filled by the decoder's background thread, read by the PipeWire
/// realtime thread and by the interface thread (for the waveform). The
/// contract is:
///
///   • buffers are allocated once at full length and never reallocated —
///     so the pointers are stable, and readers can work with no locking
///     whatsoever;
///   • the decoder writes the data first and only then advances the
///     counter (release); readers take the counter (acquire) and touch
///     only what lies below it.
///
/// That is why a long file (an hour-long phonk mix) starts instantly: the
/// voice begins playing once the first fractions of a second are ready,
/// and the rest streams in behind it far faster than realtime.
///
/// The buffers are deliberately not zeroed on allocation: zeroing 700 MB
/// costs a quarter of a second, and that is exactly the delay between
/// press and sound that a soundboard must not have. Nobody can read the
/// uninitialised tail — the counters do not allow it.
class AudioData {
public:
    AudioData() = default;

    /// Full length in frames. Until decoding finishes it is the estimate
    /// from the container, after that the exact value (VBR mp3 lies about
    /// this routinely).
    int64_t totalFrames() const { return m_totalFrames.load(std::memory_order_acquire); }

    /// How many frames are decoded and safe to read.
    int64_t availableFrames() const { return m_availableFrames.load(std::memory_order_acquire); }

    bool isComplete() const { return m_complete.load(std::memory_order_acquire); }
    bool isFailed() const { return m_failed.load(std::memory_order_acquire); }

    /// Interleaved s16 samples, kChannels per frame.
    /// Frames [0, availableFrames()) are valid.
    const int16_t *samples() const { return m_samples.get(); }

    int64_t durationMs() const { return totalFrames() * 1000 / kSampleRate; }

    /// Waveform peaks. Elements [0, peakCount()) are valid.
    const Peak *peaks() const { return m_peaks.get(); }
    size_t peakCount() const { return m_peakCount.load(std::memory_order_acquire); }

    /// Memory footprint — for DecodeManager's budget accounting.
    size_t memoryBytes() const
    {
        return m_sampleCapacity.load(std::memory_order_relaxed) * sizeof(int16_t)
             + m_peakCapacity.load(std::memory_order_relaxed) * sizeof(Peak);
    }

private:
    friend class Decoder;
    friend class DecodeManager; // marks a file as having failed to load

    std::unique_ptr<int16_t[]> m_samples;
    std::unique_ptr<Peak[]>    m_peaks;

    std::atomic<size_t> m_sampleCapacity{0};
    std::atomic<size_t> m_peakCapacity{0};

    std::atomic<int64_t> m_totalFrames{0};
    std::atomic<int64_t> m_availableFrames{0};
    std::atomic<size_t>  m_peakCount{0};
    std::atomic<bool>    m_complete{false};
    std::atomic<bool>    m_failed{false};
};

using AudioDataPtr = std::shared_ptr<AudioData>;

} // namespace sp
