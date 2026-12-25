#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

#include <array>
#include <atomic>
#include <memory>

class QThreadPool;

namespace sp {

/// A sound's portrait: what is needed to draw it small and to level its
/// volume, without keeping the sound itself.
struct WaveThumb {
    static constexpr int kBins = 192;

    /// The height of the wave, 0…255, see waveShape().
    std::array<uint8_t, kBins> level{};
    qint64 durationMs = 0;
    float  lufs       = -100.0f;
};
using WaveThumbPtr = std::shared_ptr<const WaveThumb>;

/// Portraits of the sounds, made once and kept on disk.
///
/// Every tile shows its wave, and to know it the whole file has to be
/// decoded. Doing that at each start for a library of any size would be
/// exactly the pointless work in the background this program avoids. So a
/// portrait is made once per file and remembered along with the file's size
/// and time: a file replaced under the same name gets a new one.
///
/// Only what has been asked for is ever decoded, one file at a time, on a
/// thread that gives way to everything else in the system.
class WaveCache : public QObject {
    Q_OBJECT

public:
    explicit WaveCache(QObject *parent = nullptr);
    ~WaveCache() override;

    /// The portrait, or null if there is none yet — then it is being made,
    /// and ready() will follow. A file that cannot be read stays null.
    WaveThumbPtr get(const QString &path);

    /// The file has moved, its contents have not.
    void followMoves(const QHash<QString, QString> &moved);

    bool isBusy() const { return !m_waiting.isEmpty(); }

Q_SIGNALS:
    void ready(const QString &path);

private:
    struct Stamp {
        qint64 size = -1;
        qint64 timeMs = 0;
        bool operator==(const Stamp &) const = default;
    };
    struct Entry {
        Stamp        stamp;
        WaveThumbPtr thumb; ///< null: tried, and could not be read
    };

    static Stamp stampOf(const QString &path);
    static QString fileFor(const QString &path);
    static WaveThumbPtr readFile(const QString &path, const Stamp &stamp);
    static void writeFile(const QString &path, const Stamp &stamp, const WaveThumb &thumb);
    static WaveThumbPtr make(const QString &path, const std::atomic<bool> &cancel);

    void accept(const QString &path, const Stamp &stamp, const WaveThumbPtr &thumb);

    QHash<QString, Entry> m_entries;
    QSet<QString>         m_waiting;
    QThreadPool          *m_pool = nullptr;
    std::atomic<bool>     m_cancel{false};
};

} // namespace sp
