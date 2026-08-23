#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <utility>

namespace sp {

/// Очередь на одного писателя и одного читателя без блокировок.
///
/// Нужна ровно для одного: передать команды из потока интерфейса в
/// realtime-поток PipeWire, ни разу не взяв мьютекс. Если бы realtime-поток
/// ждал на блокировке, занятой отрисовкой вейвформы, звук бы заикался —
/// а на слух это ровно тот «отваливающийся саундпад», от которого мы уходим.
///
/// Слоты сконструированы заранее и никогда не разрушаются внутри очереди:
/// значения переносятся move-ом, поэтому в realtime-потоке нет ни одного
/// вызова аллокатора.
template <typename T, size_t Capacity>
class SpscQueue {
    static_assert((Capacity & (Capacity - 1)) == 0, "Capacity должна быть степенью двойки");

public:
    /// Вызывается только из потока-писателя.
    bool push(T value)
    {
        const size_t head = m_head.load(std::memory_order_relaxed);
        const size_t next = (head + 1) & kMask;

        if (next == m_tail.load(std::memory_order_acquire)) {
            return false; // очередь забита
        }

        m_slots[head] = std::move(value);
        m_head.store(next, std::memory_order_release);
        return true;
    }

    /// Вызывается только из потока-читателя.
    bool pop(T &out)
    {
        const size_t tail = m_tail.load(std::memory_order_relaxed);
        if (tail == m_head.load(std::memory_order_acquire)) {
            return false; // пусто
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
