#pragma once

#include <array>
#include <atomic>
#include <cstdint>

struct pw_stream;
struct pw_thread_loop;

namespace sp {

/// Hears what comes out of the virtual microphone, the very thing Discord gets.
///
/// For the eye only: lamps that light up at one's own voice say more than any
/// "the microphone works". It listens while somebody is looking at them and not a
/// moment longer, and keeps no more than the last sixth of a second.
class MicListener {
public:
    MicListener() = default;
    ~MicListener();

    MicListener(const MicListener &) = delete;
    MicListener &operator=(const MicListener &) = delete;

    bool start();
    void stop();
    bool isRunning() const { return m_stream != nullptr; }

    /// The last `count` samples, both channels in one, the oldest first.
    void lastHeard(float *out, int count) const;
    /// Counts up with every portion of sound; stands still while none comes.
    uint32_t heardSoFar() const { return m_at.load(std::memory_order_acquire); }

    /// A PipeWire callback; public because its address is taken from outside.
    static void onProcess(void *data);

private:
    static constexpr uint32_t kKept = 8192; ///< a power of two

    pw_thread_loop *m_loop   = nullptr;
    pw_stream      *m_stream = nullptr;
    std::array<std::atomic<float>, kKept> m_heard{};
    std::atomic<uint32_t>                 m_at{0};
};

} // namespace sp
