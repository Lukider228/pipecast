#include "audio/DecodeManager.h"

#include "audio/Decoder.h"

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <tuple>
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

void DecodeManager::seeOff(std::vector<Entry> &&entries)
{
    if (entries.empty()) {
        return;
    }
    for (const Entry &e : entries) {
        e.cancel->store(true, std::memory_order_relaxed);
    }
    std::lock_guard lock(m_mutex);
    std::erase_if(m_leaving, [](const std::future<void> &one) {
        return one.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    });
    m_leaving.push_back(std::async(std::launch::async,
        [entries = std::move(entries)]() mutable { finishAll(entries); }));
}

AudioDataPtr DecodeManager::acquire(const std::string &path)
{
    return take(path, false);
}

void DecodeManager::preload(const std::string &path)
{
    take(path, true);
}

AudioDataPtr DecodeManager::take(const std::string &path, bool hasKey)
{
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
                it->second.hasKey = it->second.hasKey || hasKey;
                return it->second.data;
            }
        }

        Entry entry;
        entry.data    = std::make_shared<AudioData>();
        entry.cancel  = std::make_shared<std::atomic<bool>>(false);
        entry.lastUse = ++m_clock;
        entry.stamp   = stamp;
        entry.hasKey  = hasKey;

        // The data is lent to the thread, not given to it: by how many hold a
        // sound we tell whether anybody needs it. The entry outlives the thread.
        entry.worker = std::thread([path, data = entry.data.get(), cancel = entry.cancel] {
            Decoder decoder;
            if (!decoder.open(path)) {
                data->m_failed.store(true, std::memory_order_release);
                data->m_complete.store(true, std::memory_order_release);
                return;
            }
            decoder.run(AudioDataPtr(AudioDataPtr(), data), *cancel);
        });

        result = entry.data;
        m_entries.emplace(path, std::move(entry));

        // Room is made only after the new sound has been taken on: throwing
        // out the file that was just asked for would make no sense.
        makeRoom(retired, m_clock);
    }

    seeOff(std::move(retired));
    return result;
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
    seeOff(std::move(retired));
}

void DecodeManager::trim()
{
    std::vector<Entry> retired;
    {
        std::lock_guard lock(m_mutex);
        makeRoom(retired, 0);
    }
    seeOff(std::move(retired));
}

void DecodeManager::setBudget(size_t bytes)
{
    std::vector<Entry> retired;
    {
        std::lock_guard lock(m_mutex);
        m_budget = bytes;
        makeRoom(retired, 0);
    }
    seeOff(std::move(retired));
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

void DecodeManager::makeRoom(std::vector<Entry> &retired, uint64_t spared)
{
    // What somebody holds would not make any room: the memory would stay taken
    // for as long as it is played, and the next press would decode it a second
    // time beside the first.
    size_t total = 0;
    std::vector<std::unordered_map<std::string, Entry>::iterator> idle;
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        const Entry &e = it->second;
        if (!e.isIdle() || e.lastUse == spared) {
            ++it;
        } else if (!e.hasKey && !e.data->isComplete()) {
            // Passed by before it was even decoded. An hour-long mix used to be
            // decoded to its end for nobody.
            retired.push_back(std::move(it->second));
            it = m_entries.erase(it);
        } else {
            total += e.data->memoryBytes();
            idle.push_back(it++);
        }
    }

    const size_t longOne = m_budget / 4;
    std::sort(idle.begin(), idle.end(), [longOne](const auto &a, const auto &b) {
        const auto turn = [longOne](const Entry &e) {
            return std::tuple(e.hasKey, e.data->memoryBytes() <= longOne, e.lastUse);
        };
        return turn(a->second) < turn(b->second);
    });
    for (const auto &it : idle) {
        if (total <= m_budget) {
            break;
        }
        total -= it->second.data->memoryBytes();
        retired.push_back(std::move(it->second));
        m_entries.erase(it);
    }
}

} // namespace sp
