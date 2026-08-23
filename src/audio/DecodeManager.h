#pragma once

#include "audio/AudioData.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <unordered_map>

namespace sp {

/// Держит декодированные звуки в памяти и следит, чтобы они её не съели.
///
/// Логика простая: раз нажатый звук почти наверняка нажмут ещё раз, поэтому
/// он остаётся в памяти и повторное нажатие срабатывает мгновенно. Когда
/// суммарный объём переваливает за бюджет, из кэша вылетают те, которых
/// дольше всех не трогали.
///
/// Вылет из кэша не обрывает воспроизведение: если звук сейчас играет,
/// движок держит на него свою ссылку, и данные живут ровно до конца.
class DecodeManager {
public:
    /// Бюджет по умолчанию. Часовой микс из /data/pipecast/phonk занимает
    /// около 700 МБ, поэтому запас взят с расчётом «один такой монстр
    /// плюс вся остальная библиотека».
    static constexpr size_t kDefaultBudget = 1024ull * 1024 * 1024;

    explicit DecodeManager(size_t budgetBytes = kDefaultBudget);
    ~DecodeManager();

    DecodeManager(const DecodeManager &) = delete;
    DecodeManager &operator=(const DecodeManager &) = delete;

    /// Возвращает данные звука, запуская декодирование, если его ещё нет.
    /// Возврат немедленный — воспроизведение можно начинать сразу, дальше
    /// декодер сам догоняет.
    AudioDataPtr acquire(const std::string &path);

    /// Заранее прогреть звук, не начиная его играть. Дёргается, когда
    /// пользователь просто выделил строку в списке.
    void preload(const std::string &path);

    /// Забыть конкретный файл (например, он изменился на диске).
    void forget(const std::string &path);

    void setBudget(size_t bytes);
    size_t budget() const;
    size_t usedBytes() const;

    /// Выкинуть всё. Играющие звуки при этом не обрываются.
    void clear();

private:
    /// Отпечаток файла на диске: размер и время правки. По нему видно, что
    /// файл подменили другим — имя осталось прежним, а содержимое новое.
    struct Stamp {
        int64_t size      = -1;
        int64_t mtimeSec  = 0;
        int64_t mtimeNsec = 0;

        bool operator==(const Stamp &other) const = default;
    };

    static Stamp stampOf(const std::string &path);

    struct Entry {
        AudioDataPtr                       data;
        std::shared_ptr<std::atomic<bool>> cancel;
        std::thread                        worker;
        uint64_t                           lastUse = 0;
        Stamp                              stamp;
    };

    /// Вызывается под захваченным мьютексом. Вытесненные записи не
    /// уничтожает на месте, а складывает в `retired`: их фоновые потоки
    /// надо дождаться, а делать это под замком нельзя — окно замирало бы
    /// на щелчке, пока доедет огромный файл.
    void evictIfNeeded(std::vector<Entry> &retired);

    /// Остановить фоновое декодирование и дождаться потока.
    /// ВНЕ мьютекса: join под замком блокирует всех остальных.
    static void finish(Entry &e);
    static void finishAll(std::vector<Entry> &entries);

    mutable std::mutex                       m_mutex;
    std::unordered_map<std::string, Entry>   m_entries;
    size_t                                   m_budget = kDefaultBudget;
    uint64_t                                 m_clock  = 0;
};

} // namespace sp
