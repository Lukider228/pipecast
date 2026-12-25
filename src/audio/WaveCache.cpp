#include "audio/WaveCache.h"

#include "audio/AudioData.h"
#include "audio/Decoder.h"
#include "audio/LoudnessMeter.h"
#include "audio/WaveShape.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>

#include <algorithm>
#include <cmath>
#include <vector>

namespace sp {
namespace {

constexpr quint32 kMagic   = 0x50435756; // "PCWV"
/// Raised whenever the shape or the measuring changes: old portraits are then
/// made anew rather than mixed with the new ones.
constexpr quint32 kVersion = 1;

/// A step fine enough for a third-of-a-second sound to fill all the bins. An
/// hour-long mix then takes some twenty megabytes, for the few seconds while
/// it is being measured.
constexpr int kGrain = 64;

} // namespace

WaveCache::WaveCache(QObject *parent)
    : QObject(parent)
    , m_pool(new QThreadPool(this))
{
    m_pool->setMaxThreadCount(1);
    m_pool->setThreadPriority(QThread::LowestPriority);
}

WaveCache::~WaveCache()
{
    m_cancel.store(true, std::memory_order_relaxed);
    m_pool->clear();
    m_pool->waitForDone();
}

WaveCache::Stamp WaveCache::stampOf(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() ? Stamp{info.size(), info.lastModified().toMSecsSinceEpoch()} : Stamp{};
}

QString WaveCache::fileFor(const QString &path)
{
    const QByteArray name =
        QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
         + QStringLiteral("/pipecast/waves/") + QString::fromLatin1(name);
}

WaveThumbPtr WaveCache::readFile(const QString &path, const Stamp &stamp)
{
    QFile file(fileFor(path));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QDataStream in(&file);
    quint32 magic = 0;
    quint32 version = 0;
    Stamp written;
    auto thumb = std::make_shared<WaveThumb>();
    in >> magic >> version >> written.size >> written.timeMs >> thumb->durationMs >> thumb->lufs;
    if (magic != kMagic || version != kVersion || !(written == stamp)) {
        return {};
    }
    const int got = in.readRawData(reinterpret_cast<char *>(thumb->level.data()),
                                   int(thumb->level.size()));
    return got == int(thumb->level.size()) ? thumb : WaveThumbPtr{};
}

void WaveCache::writeFile(const QString &path, const Stamp &stamp, const WaveThumb &thumb)
{
    const QString name = fileFor(path);
    QDir().mkpath(QFileInfo(name).path());
    QSaveFile file(name);
    if (!file.open(QIODevice::WriteOnly)) {
        return; // no cache is slower, not wrong
    }
    QDataStream out(&file);
    out << kMagic << kVersion << stamp.size << stamp.timeMs << thumb.durationMs << thumb.lufs;
    out.writeRawData(reinterpret_cast<const char *>(thumb.level.data()), int(thumb.level.size()));
    file.commit();
}

WaveThumbPtr WaveCache::make(const QString &path, const std::atomic<bool> &cancel)
{
    Decoder decoder;
    if (!decoder.open(path.toStdString())) {
        return {};
    }

    struct Grain {
        float peak = 0;
        float energy = 0;
    };
    std::vector<Grain> grains;
    LoudnessMeter meter;
    Grain grain;
    int   filled = 0;
    qint64 frames = 0;

    const bool finished = decoder.pump([&](const int16_t *samples, int count) {
        meter.add(samples, count);
        frames += count;
        for (int i = 0; i < count; ++i) {
            const float l = samples[i * kChannels] / 32768.0f;
            const float r = samples[i * kChannels + 1] / 32768.0f;
            grain.peak = std::max({grain.peak, std::abs(l), std::abs(r)});
            grain.energy += (l * l + r * r) / 2;
            if (++filled == kGrain) {
                grain.energy /= kGrain;
                grains.push_back(grain);
                grain = {};
                filled = 0;
            }
        }
    }, cancel);
    if (!finished || grains.empty()) {
        return {};
    }

    auto thumb = std::make_shared<WaveThumb>();
    thumb->durationMs = frames * 1000 / kSampleRate;
    thumb->lufs = float(meter.lufs());

    // The window is never narrower than ten milliseconds: below that it stops
    // being an outline and starts following the oscillation itself.
    const double width = double(grains.size()) / WaveThumb::kBins;
    const double half = std::max(width, 480.0 / kGrain) / 2;
    for (int bin = 0; bin < WaveThumb::kBins; ++bin) {
        const double centre = (bin + 0.5) * width;
        const auto from = size_t(std::max(0.0, centre - half));
        const auto to = std::min(grains.size(), size_t(centre + half) + 1);
        float peak = 0;
        double energy = 0;
        for (size_t i = from; i < to; ++i) {
            peak = std::max(peak, grains[i].peak);
            energy += grains[i].energy;
        }
        const float rms = to > from ? std::sqrt(float(energy / double(to - from))) : 0.0f;
        thumb->level[size_t(bin)] = uint8_t(waveShape(peak, rms) * 255.0f + 0.5f);
    }
    return thumb;
}

WaveThumbPtr WaveCache::get(const QString &path)
{
    const Stamp stamp = stampOf(path);
    if (stamp.size < 0) {
        return {};
    }
    const auto known = m_entries.constFind(path);
    if (known != m_entries.constEnd() && known->stamp == stamp) {
        return known->thumb;
    }
    if (m_waiting.contains(path)) {
        return {};
    }
    if (const WaveThumbPtr saved = readFile(path, stamp)) {
        m_entries.insert(path, {stamp, saved});
        return saved;
    }

    m_waiting.insert(path);
    m_pool->start([this, path, stamp] {
        const WaveThumbPtr thumb = make(path, m_cancel);
        if (m_cancel.load(std::memory_order_relaxed)) {
            return; // the object is on its way out, and there is nobody to tell
        }
        if (thumb) {
            writeFile(path, stamp, *thumb);
        }
        QMetaObject::invokeMethod(this, [this, path, stamp, thumb] { accept(path, stamp, thumb); },
                                  Qt::QueuedConnection);
    });
    return {};
}

void WaveCache::accept(const QString &path, const Stamp &stamp, const WaveThumbPtr &thumb)
{
    m_waiting.remove(path);
    m_entries.insert(path, {stamp, thumb});
    Q_EMIT ready(path);
}

void WaveCache::followMoves(const QHash<QString, QString> &moved)
{
    for (auto it = moved.constBegin(); it != moved.constEnd(); ++it) {
        if (m_entries.contains(it.key())) {
            const Entry entry = m_entries.take(it.key());
            m_entries.insert(it.value(), entry);
            // A rename keeps the file's time, so the portrait stays true;
            // only the name it is kept under has to change.
            QFile::remove(fileFor(it.value()));
            QFile::rename(fileFor(it.key()), fileFor(it.value()));
        }
    }
}

} // namespace sp
