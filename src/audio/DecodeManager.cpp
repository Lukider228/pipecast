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
        // There is no file. The default fingerprint will match nothing,
        // so the cache honestly goes to disk once more — and that is where
        // it turns out there is nothing to read.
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
    // Entries whose threads have to be joined. They are destroyed at the
    // end of the function, once the mutex has been released.
    std::vector<Entry> retired;
    AudioDataPtr result;

    {
    std::lock_guard lock(m_mutex);

    const Stamp stamp = stampOf(path);

    auto it = m_entries.find(path);
    if (it != m_entries.end()) {
        // A failed decode is not cached: the file may have been fixed or
        // finished off, and a second attempt should honestly try again.
        //
        // A fingerprint that no longer matches means a different file is
        // sitting in that place — the sound was deleted and a new one put
        // there under the same name. Without this check the button would
        // play the previous recording until the application was
        // restarted.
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

    // Room is freed only after the new sound has been taken on: throwing
    // out the file that was just asked for would make no sense.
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

    // From the longest untouched to the freshest.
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
            continue; // leave the one just asked for alone
        }
        // One that is still being decoded has only just been wanted, and is
        // most likely playing. Thrown out now, its decoding would be cut short
        // and the sound with it: an hour-long mix used to end where it had got
        // to when some other key was pressed.
        if (!it->second.data->isComplete()) {
            continue;
        }

        const size_t freed = it->second.data->memoryBytes();
        // The shared_ptr is released along with the entry outside the
        // lock; if the sound is playing right now, the engine holds a copy
        // of its own, and the data lives until playback ends.
        retired.push_back(std::move(it->second));
        m_entries.erase(it);
        total -= freed;
    }
}

} // namespace sp
