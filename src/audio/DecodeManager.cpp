#include "audio/DecodeManager.h"

#include "audio/Decoder.h"

#include <sys/stat.h>

#include <algorithm>
#include <vector>

namespace sp {

DecodeManager::Stamp DecodeManager::stampOf(const std::string &path)
{
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0) {
        // Файла нет. Отпечаток по умолчанию ни с чем не совпадёт, и кэш
        // честно сходит на диск ещё раз — там уже выяснится, что читать
        // нечего.
        return {};
    }
    return {int64_t(st.st_size), int64_t(st.st_mtim.tv_sec), int64_t(st.st_mtim.tv_nsec)};
}

DecodeManager::DecodeManager(size_t budgetBytes)
    : m_budget(budgetBytes)
{
}

DecodeManager::~DecodeManager()
{
    clear();
}

void DecodeManager::finishAll(std::vector<Entry> &entries)
{
    for (Entry &e : entries) {
        finish(e);
    }
    entries.clear();
}

void DecodeManager::finish(Entry &e)
{
    if (e.cancel) {
        e.cancel->store(true, std::memory_order_relaxed);
    }
    if (e.worker.joinable()) {
        e.worker.join();
    }
}

AudioDataPtr DecodeManager::acquire(const std::string &path)
{
    // Записи, чьи потоки надо дождаться. Уничтожаются в конце функции,
    // когда мьютекс уже отпущен.
    std::vector<Entry> retired;
    AudioDataPtr result;

    {
    std::lock_guard lock(m_mutex);

    const Stamp stamp = stampOf(path);

    auto it = m_entries.find(path);
    if (it != m_entries.end()) {
        // Неудачное декодирование не кэшируем: файл могли починить или
        // дописать, и повторная попытка должна честно попробовать снова.
        //
        // Разошедшийся отпечаток означает, что на этом месте лежит уже
        // другой файл — звук удалили и положили новый под тем же именем.
        // Без этой проверки кнопка играла бы прежнюю запись до перезапуска
        // приложения.
        if (it->second.data->isFailed() || !(it->second.stamp == stamp)) {
            retired.push_back(std::move(it->second));
            m_entries.erase(it);
        } else {
            it->second.lastUse = ++m_clock;
            return it->second.data;
        }
    }

    Entry entry;
    entry.data    = std::make_shared<AudioData>();
    entry.cancel  = std::make_shared<std::atomic<bool>>(false);
    entry.lastUse = ++m_clock;
    entry.stamp   = stamp;

    auto data   = entry.data;
    auto cancel = entry.cancel;

    entry.worker = std::thread([path, data, cancel] {
        Decoder decoder;
        if (!decoder.open(path)) {
            data->m_failed.store(true, std::memory_order_release);
            data->m_complete.store(true, std::memory_order_release);
            return;
        }
        decoder.run(data, *cancel);
    });

    auto [inserted, ok] = m_entries.emplace(path, std::move(entry));
    (void)ok;

    // Место освобождаем уже после того, как новый звук взят в работу:
    // выкинуть только что запрошенный файл было бы бессмысленно.
    evictIfNeeded(retired);

    result = inserted->second.data;
    }

    finishAll(retired);
    return result;
}

void DecodeManager::preload(const std::string &path)
{
    acquire(path);
}

void DecodeManager::forget(const std::string &path)
{
    std::vector<Entry> retired;
    {
        std::lock_guard lock(m_mutex);
        auto it = m_entries.find(path);
        if (it != m_entries.end()) {
            retired.push_back(std::move(it->second));
            m_entries.erase(it);
        }
    }
    finishAll(retired);
}

void DecodeManager::setBudget(size_t bytes)
{
    std::vector<Entry> retired;
    {
        std::lock_guard lock(m_mutex);
        m_budget = bytes;
        evictIfNeeded(retired);
    }
    finishAll(retired);
}

size_t DecodeManager::budget() const
{
    std::lock_guard lock(m_mutex);
    return m_budget;
}

size_t DecodeManager::usedBytes() const
{
    std::lock_guard lock(m_mutex);
    size_t total = 0;
    for (const auto &[path, entry] : m_entries) {
        total += entry.data->memoryBytes();
    }
    return total;
}

void DecodeManager::clear()
{
    std::vector<Entry> retired;
    {
        std::lock_guard lock(m_mutex);
        retired.reserve(m_entries.size());
        for (auto &[path, entry] : m_entries) {
            retired.push_back(std::move(entry));
        }
        m_entries.clear();
    }
    finishAll(retired);
}

void DecodeManager::evictIfNeeded(std::vector<Entry> &retired)
{
    size_t total = 0;
    for (const auto &[path, entry] : m_entries) {
        total += entry.data->memoryBytes();
    }
    if (total <= m_budget) {
        return;
    }

    // От самых давно не использованных к свежим.
    std::vector<const std::string *> order;
    order.reserve(m_entries.size());
    for (const auto &[path, entry] : m_entries) {
        order.push_back(&path);
    }
    std::sort(order.begin(), order.end(), [this](const std::string *a, const std::string *b) {
        return m_entries.at(*a).lastUse < m_entries.at(*b).lastUse;
    });

    const uint64_t newest = m_clock;
    for (const std::string *path : order) {
        if (total <= m_budget) {
            break;
        }
        auto it = m_entries.find(*path);
        if (it == m_entries.end() || it->second.lastUse == newest) {
            continue; // только что запрошенный не трогаем
        }

        const size_t freed = it->second.data->memoryBytes();
        // shared_ptr отпускается вместе с записью уже вне замка; если звук
        // сейчас играет, движок держит свою копию, и данные доживут до
        // конца воспроизведения.
        retired.push_back(std::move(it->second));
        m_entries.erase(it);
        total -= freed;
    }
}

} // namespace sp
