#pragma once

#include "audio/AudioData.h"

#include <atomic>
#include <cstdint>
#include <future>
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
/// instantly. What is playing or lies in the timeline is there in any case;
/// the budget is for the rest, for what nobody needs at the moment. Past it
/// the long ones go first, and then whatever has gone untouched the longest.
class DecodeManager {
public:
    /// Eleven minutes of sound: all the short ones there are, and a few songs.
    ///
    /// It used to be a gigabyte, for an hour-long mix and the whole library
    /// besides. Two such mixes looked at in turn, and the program took 1.7 GB
    /// and kept them in the tray, while the game beside it was pushed out into
    /// the swap. A long one gains nothing from being kept: it is played while it
    /// is being decoded, and starts from the disk just as soon.
    static constexpr size_t kDefaultBudget = 128ull * 1024 * 1024;

    explicit DecodeManager(size_t budgetBytes = kDefaultBudget);
    ~DecodeManager();

    DecodeManager(const DecodeManager &) = delete;
    DecodeManager &operator=(const DecodeManager &) = delete;

    /// Returns the sound's data, starting a decode if there is none yet.
    /// It returns immediately — playback can start at once, and the
    /// decoder catches up on its own from there.
    AudioDataPtr acquire(const std::string &path);

    /// Warm a sound up in advance: one that has a key. It goes on being decoded
    /// though nobody holds it, and is the last to make room for others.
    void preload(const std::string &path);

    /// Forget one particular file (because it changed on disk, say).
    void forget(const std::string &path);

    /// To be called whenever somebody has let go of a sound: it may have been
    /// the last one who needed it.
    void trim();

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
        bool                               hasKey = false;

        /// Nobody but the cache holds it: it neither plays nor is shown.
        bool isIdle() const { return data.use_count() == 1; }
    };

    AudioDataPtr take(const std::string &path, bool hasKey);

    /// Called with the mutex held; `spared` is the use that has just been made.
    /// Whatever has to go is put into `retired`, to be seen off without the lock.
    void makeRoom(std::vector<Entry> &retired, uint64_t spared);

    /// Stop decoding them and give the memory back, aside from the window: a
    /// thread is waited for, and 700 MB are not given back in an instant.
    void seeOff(std::vector<Entry> &&entries);

    /// Stop the background decode and join the thread. The entry may be
    /// destroyed only after that: its thread writes into the data it holds.
    static void finish(Entry &e);
    static void finishAll(std::vector<Entry> &entries);

    mutable std::mutex                       m_mutex;
    std::vector<std::future<void>>           m_leaving;
    std::unordered_map<std::string, Entry>   m_entries;
    size_t                                   m_budget = kDefaultBudget;
    uint64_t                                 m_clock  = 0;
};

} // namespace sp
