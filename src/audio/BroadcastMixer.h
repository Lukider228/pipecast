#pragma once

#include <QString>

#include <array>
#include <atomic>
#include <cstdint>

struct pw_thread_loop;
struct pw_filter;
/// In the global namespace rather than inside namespace sp: otherwise the
/// compiler makes up a separate type sp::spa_io_position, and the PipeWire
/// callback stops matching by signature.
struct spa_io_position;

namespace sp {

/// The broadcast mixer: the node the audio of the selected applications
/// flows into, and out of which it goes on to the virtual microphone.
///
/// This used to be a system sink created with `pactl load-module
/// module-null-sink`. It worked, but it was a REAL audio device — and so
/// it pushed its way into the list of headphones alongside the speakers
/// and the headset. It cannot be hidden: PulseAudio, through which the
/// desktop shows devices, has no notion of a "hidden sink" at all —
/// verified against every property that looked promising.
///
/// Here the node is not a device but a filter. It has inputs and outputs
/// but no `media.class = Audio/Sink`, so it does not appear among the
/// headphones at all. An application should leave no traces in other
/// people's lists.
///
/// Gone along with it: loading and unloading a module through `pactl`, a
/// separate `parec` process for the level meter, and volume control
/// through an external command. The level is now computed in the same
/// place the audio passes through.
class BroadcastMixer {
public:
    BroadcastMixer();
    ~BroadcastMixer();

    BroadcastMixer(const BroadcastMixer &) = delete;
    BroadcastMixer &operator=(const BroadcastMixer &) = delete;

    /// The node's name in the graph. BroadcastRouter finds its ports by it.
    static const char *nodeName();

    bool start(QString *error = nullptr);
    void stop();
    bool isRunning() const { return m_filter != nullptr; }

    /// The broadcast level, 0…150 %, and how many times over. Applied to the
    /// audio passing through; what does not fit is cut off at the ceiling.
    void setLevel(int percent, float times = 1.0f);

    /// A PipeWire callback. Public out of necessity: its address is taken
    /// by the event table, which lives outside the class.
    static void onProcess(void *data, ::spa_io_position *position);

    /// The peak level since the last request, 0…1. Read it from the
    /// interface thread: the value is published atomically and reset on
    /// read, so the meter falls back when the sound stops.
    float takePeak();

    /// The last `count` samples that have gone out, both channels in one, the
    /// oldest first. For the eye only: while they are being copied new ones may
    /// arrive, and a picture sixty times a second does not mind.
    void lastHeard(float *out, int count) const;
    static constexpr int kHeard = 8192; ///< a power of two
    /// Counts up with every portion of sound; stands still while none comes.
    uint32_t heardSoFar() const { return m_heardAt.load(std::memory_order_acquire); }
    /// Whether anybody looks at them. Nothing is written down for nobody.
    void setObserved(bool on) { m_observed.store(on, std::memory_order_relaxed); }

private:
    pw_thread_loop *m_loop   = nullptr;
    pw_filter      *m_filter = nullptr;

    /// The ports. Mono per channel — that is how PipeWire's DSP ports work.
    void *m_in[2]  = {nullptr, nullptr};
    void *m_out[2] = {nullptr, nullptr};

    /// Read in the realtime thread on every quantum, hence an atomic
    /// rather than a plain number: an ordinary write from the interface
    /// could land in the middle of a read.
    std::atomic<float> m_gain{1.0f};
    std::atomic<float> m_peak{0.0f};

    std::array<std::atomic<float>, kHeard> m_heard{};
    std::atomic<uint32_t> m_heardAt{0};
    std::atomic<bool>     m_observed{false};
};

} // namespace sp
