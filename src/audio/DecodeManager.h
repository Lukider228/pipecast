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

/// Keeps decoded sounds in memory and makes sure they do not eat it all.
///
/// The logic is simple: a sound pressed once is almost certain to be
/// pressed again, so it stays in memory and the next press fires
/// instantly. When the total size runs past the budget, whatever has gone
/// untouched the longest drops out of the cache.
///
/// Dropping out of the cache does not cut playback short: if the sound is
/// playing right now, the engine holds a reference of its own, and the
/// data lives exactly to the end.
class DecodeManager {
public:
    /// The default budget. An hour-long mix from /data/pipecast/phonk
    /// takes about 700 MB, so the allowance is sized for "one such monster
    /// plus the whole rest of the library".
    static constexpr size_t kDefaultBudget = 1024ull * 1024 * 1024;

    explicit DecodeManager(size_t budgetBytes = kDefaultBudget);
    ~DecodeManager();

    DecodeManager(const DecodeManager &) = delete;
    DecodeManager &operator=(const DecodeManager &) = delete;

    /// Returns the sound's data, starting a decode if there is none yet.
    /// It returns immediately — playback can start at once, and the
    /// decoder catches up on its own from there.
    AudioDataPtr acquire(const std::string &path);

    /// Warm a sound up in advance without starting it. Triggered when the
    /// user has merely selected a row in the list.
    void preload(const std::string &path);

    /// Forget one particular file (because it changed on disk, say).
    void forget(const std::string &path);

    void setBudget(size_t bytes);
    size_t budget() const;
    size_t usedBytes() const;

    /// Throw everything out. Sounds that are playing are not cut short.
    void clear();

private:
    /// A fingerprint of the file on disk: size and modification time. It
    /// shows when a file has been swapped for another — the name stayed
    /// the same, but the contents are new.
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

    /// Called with the mutex held. It does not destroy evicted entries on
    /// the spot but puts them into `retired`: their background threads
    /// have to be joined, and that cannot be done under the lock — the
    /// window would freeze on a click while a huge file finished up.
    void evictIfNeeded(std::vector<Entry> &retired);

    /// Stop the background decode and join the thread.
    /// OUTSIDE the mutex: a join under the lock blocks everyone else.
    static void finish(Entry &e);
    static void finishAll(std::vector<Entry> &entries);

    mutable std::mutex                       m_mutex;
    std::unordered_map<std::string, Entry>   m_entries;
    size_t                                   m_budget = kDefaultBudget;
    uint64_t                                 m_clock  = 0;
};

} // namespace sp
