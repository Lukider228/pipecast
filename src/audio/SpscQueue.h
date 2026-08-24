#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <utility>

namespace sp {

/// A lock-free queue for one writer and one reader.
///
/// It exists for exactly one purpose: to hand commands from the interface
/// thread to the PipeWire realtime thread without ever taking a mutex. If
/// the realtime thread ever waited on a lock held by waveform drawing, the
/// audio would stutter — and that stutter is precisely the "soundboard
/// that keeps dropping out" we are getting away from.
///
/// The slots are constructed up front and never destroyed inside the
/// queue: values are moved in and out, so the realtime thread never makes
/// a single allocator call.
template <typename T, size_t Capacity>
class SpscQueue {
    static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");

public:
    /// Called from the writer thread only.
    bool push(T value)
    {
        const size_t head = m_head.load(std::memory_order_relaxed);
        const size_t next = (head + 1) & kMask;

        if (next == m_tail.load(std::memory_order_acquire)) {
            return false; // queue is full
        }

        m_slots[head] = std::move(value);
        m_head.store(next, std::memory_order_release);
        return true;
    }

    /// Called from the reader thread only.
    bool pop(T &out)
    {
        const size_t tail = m_tail.load(std::memory_order_relaxed);
        if (tail == m_head.load(std::memory_order_acquire)) {
            return false; // empty
        }

        out = std::move(m_slots[tail]);
        m_tail.store((tail + 1) & kMask, std::memory_order_release);
        return true;
    }

    bool empty() const
    {
        return m_head.load(std::memory_order_acquire) == m_tail.load(std::memory_order_acquire);
    }

private:
    static constexpr size_t kMask = Capacity - 1;

    std::array<T, Capacity> m_slots{};
    std::atomic<size_t>     m_head{0};
    std::atomic<size_t>     m_tail{0};
};

} // namespace sp
