#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace sp {

/// Формат, в котором живёт всё внутри движка. Один раз приводим к нему
/// при декодировании, дальше нигде не пересчитываем — микшер работает
/// без ресемплинга и без сюрпризов.
inline constexpr int kSampleRate = 48000;
inline constexpr int kChannels   = 2;

/// Сколько кадров сворачивается в одну пару пиков вейвформы.
/// 512 кадров ≈ 10.7 мс, то есть ~93 пика в секунду: часовой микс даёт
/// около 1 МБ пиков — рисуется мгновенно на любом зуме.
inline constexpr int kPeakBlock = 512;

struct Peak {
    int16_t min;
    int16_t max;
};

/// Декодированный звук в памяти.
///
/// Заполняется фоновым потоком декодера, читается realtime-потоком
/// PipeWire и потоком интерфейса (для вейвформы). Договор такой:
///
///   • буферы выделяются один раз на полную длину и никогда не
///     перевыделяются — значит указатели стабильны, и читатели могут
///     работать вообще без блокировок;
///   • декодер сначала пишет данные, и только потом двигает счётчик
///     (release); читатели берут счётчик (acquire) и трогают только то,
///     что ниже него.
///
/// Поэтому длинный файл (часовой phonk-микс) стартует мгновенно: голос
/// начинает играть, когда готовы первые доли секунды, а остальное
/// дотекает в фоне сильно быстрее реального времени.
///
/// Буферы принципиально не обнуляются при выделении: занулить 700 МБ
/// стоит четверть секунды, а это ровно та задержка между нажатием и
/// звуком, которой в саундпаде быть не должно. Читать неинициализированный
/// хвост никто не может — счётчики этого не позволяют.
class AudioData {
public:
    AudioData() = default;

    /// Полная длина в кадрах. До конца декодирования — оценка из
    /// контейнера, после — точное значение (VBR-mp3 регулярно врёт).
    int64_t totalFrames() const { return m_totalFrames.load(std::memory_order_acquire); }

    /// Сколько кадров уже декодировано и безопасно для чтения.
    int64_t availableFrames() const { return m_availableFrames.load(std::memory_order_acquire); }

    bool isComplete() const { return m_complete.load(std::memory_order_acquire); }
    bool isFailed() const { return m_failed.load(std::memory_order_acquire); }

    /// Интерливленные s16-семплы, kChannels на кадр.
    /// Валидны кадры [0, availableFrames()).
    const int16_t *samples() const { return m_samples.get(); }

    int64_t durationMs() const { return totalFrames() * 1000 / kSampleRate; }

    /// Пики вейвформы. Валидны элементы [0, peakCount()).
    const Peak *peaks() const { return m_peaks.get(); }
    size_t peakCount() const { return m_peakCount.load(std::memory_order_acquire); }

    /// Занимаемая память — для учёта в бюджете DecodeManager.
    size_t memoryBytes() const
    {
        return m_sampleCapacity * sizeof(int16_t) + m_peakCapacity * sizeof(Peak);
    }

private:
    friend class Decoder;
    friend class DecodeManager; // помечает файл как непрочитавшийся

    std::unique_ptr<int16_t[]> m_samples;
    std::unique_ptr<Peak[]>    m_peaks;

    size_t m_sampleCapacity = 0;
    size_t m_peakCapacity   = 0;

    std::atomic<int64_t> m_totalFrames{0};
    std::atomic<int64_t> m_availableFrames{0};
    std::atomic<size_t>  m_peakCount{0};
    std::atomic<bool>    m_complete{false};
    std::atomic<bool>    m_failed{false};
};

using AudioDataPtr = std::shared_ptr<AudioData>;

} // namespace sp
