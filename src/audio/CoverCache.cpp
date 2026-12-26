#include "audio/CoverCache.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>

#include <algorithm>

extern "C" {
#include <libavformat/avformat.h>
}

namespace sp {
namespace {

/// As large as it is ever shown, on a dense screen too.
constexpr int kSide = 720;

QString folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
         + QStringLiteral("/pipecast/covers");
}

QByteArray pictureIn(const QString &path)
{
    AVFormatContext *file = nullptr;
    if (avformat_open_input(&file, path.toUtf8().constData(), nullptr, nullptr) < 0) {
        return {};
    }
    QByteArray picture;
    for (unsigned i = 0; i < file->nb_streams && picture.isEmpty(); ++i) {
        const AVStream *stream = file->streams[i];
        if (stream->disposition & AV_DISPOSITION_ATTACHED_PIC) {
            const AVPacket &whole = stream->attached_pic;
            picture = QByteArray(reinterpret_cast<const char *>(whole.data), whole.size);
        }
    }
    avformat_close_input(&file);
    return picture;
}

} // namespace

CoverCache::CoverCache(QObject *parent)
    : QObject(parent)
    , m_pool(new QThreadPool(this))
{
    m_pool->setMaxThreadCount(1);
    m_pool->setThreadPriority(QThread::LowestPriority);
}

CoverCache::~CoverCache()
{
    m_pool->clear();
    m_pool->waitForDone();
}

/// The name carries the size and the time of the sound: replaced by another file
/// of the same name, it is looked into again.
QString CoverCache::nameFor(const QString &path)
{
    const QFileInfo info(path);
    if (!info.isFile()) {
        return {};
    }
    const QByteArray name = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QStringLiteral("%1/%2-%3-%4").arg(folder(), QLatin1String(name)).arg(info.size(), 0, 36)
        .arg(info.lastModified().toMSecsSinceEpoch(), 0, 36);
}

bool CoverCache::takeOut(const QString &path, const QString &into)
{
    QByteArray bytes = pictureIn(path);
    QBuffer buffer(&bytes);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (size.isValid() && std::max(size.width(), size.height()) > kSide) {
        reader.setScaledSize(size.scaled(kSide, kSide, Qt::KeepAspectRatio));
    }
    const QImage picture = bytes.isEmpty() ? QImage() : reader.read();

    QDir().mkpath(folder());
    // What this sound had before it was changed is of no more use.
    const QFileInfo target(into);
    for (const QString &old : target.dir().entryList({target.fileName().section(QLatin1Char('-'), 0, 0) + QStringLiteral("-*")})) {
        QFile::remove(target.dir().filePath(old));
    }
    QSaveFile file(into);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    if (!picture.isNull()) {
        picture.save(&file, picture.hasAlphaChannel() ? "PNG" : "JPG", 92);
    }
    return file.commit() && !picture.isNull(); // an empty one says: looked, there is none
}

QString CoverCache::get(const QString &path)
{
    const QString name = nameFor(path);
    if (name.isEmpty() || m_waiting.contains(path)) {
        return {};
    }
    const auto known = m_known.constFind(path);
    if (known != m_known.constEnd() && known->file == name) {
        return known->any ? name : QString();
    }
    if (const QFileInfo kept(name); kept.exists()) {
        m_known.insert(path, {name, kept.size() > 0});
        return kept.size() > 0 ? name : QString();
    }
    m_waiting.insert(path);
    m_pool->start([this, path, name] {
        const bool any = takeOut(path, name);
        QMetaObject::invokeMethod(this, [this, path, name, any] {
            m_waiting.remove(path);
            m_known.insert(path, {name, any});
            if (any) {
                Q_EMIT found(path);
            }
        }, Qt::QueuedConnection);
    });
    return {};
}

} // namespace sp
