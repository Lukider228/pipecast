#include "ui/Pictures.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>

#include <algorithm>

namespace sp {
namespace {

/// Boxes come in these steps: while a window is being resized, a new cut for
/// every pixel would be work for nothing.
constexpr int kGrid = 32;
constexpr int kShelfKb = 64 * 1024;
/// As large as a picture is ever shown.
constexpr int kKept = 900;

QImage readFor(QImageReader &reader, const QSize &box)
{
    reader.setAutoTransform(true); // a phone writes "turn it" next to the picture
    const QSize size = reader.size();
    if (size.isValid() && !reader.transformation().testFlag(QImageIOHandler::TransformationRotate90)) {
        const QSize enough = size.scaled(box, Qt::KeepAspectRatioByExpanding);
        if (enough.width() < size.width()) {
            reader.setScaledSize(enough);
        }
    }
    return reader.read();
}

QImage cut(const QString &file, const QSize &box)
{
    QImageReader reader(file);
    QImage whole = readFor(reader, box);
    if (whole.isNull()) {
        return {};
    }
    whole = whole.scaled(box, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    return whole.copy((whole.width() - box.width()) / 2, (whole.height() - box.height()) / 2, box.width(), box.height())
        .convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QString keptFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
         + QStringLiteral("/pipecast/pictures");
}

} // namespace

Pictures &Pictures::shelf()
{
    static auto *one = new Pictures;
    return *one;
}

Pictures::Pictures()
    : QObject(qApp)
    , m_cut(kShelfKb)
    , m_pool(new QThreadPool(this))
{
    m_pool->setMaxThreadCount(3);
    m_pool->setThreadPriority(QThread::LowPriority);
}

QPixmap Pictures::get(const QString &file, const QSize &wanted)
{
    const QFileInfo info(file);
    if (file.isEmpty() || wanted.isEmpty() || !info.isFile()) {
        return {};
    }
    const auto step = [](int px) { return (px + kGrid - 1) / kGrid * kGrid; };
    const QSize box(step(wanted.width()), step(wanted.height()));
    const QString key = QStringLiteral("%1x%2 %3 %4").arg(box.width()).arg(box.height())
                            .arg(info.lastModified().toMSecsSinceEpoch()).arg(file);
    if (const QPixmap *known = m_cut.object(key)) {
        return *known;
    }
    if (!m_waiting.contains(key)) {
        m_waiting.insert(key);
        m_pool->start([this, file, box, key] {
            const QImage picture = cut(file, box);
            QMetaObject::invokeMethod(this, [this, file, key, picture] {
                m_waiting.remove(key);
                m_cut.insert(key, new QPixmap(QPixmap::fromImage(picture)), std::max<qsizetype>(1, picture.sizeInBytes() / 1024));
                if (!picture.isNull()) {
                    Q_EMIT ready(file);
                }
            }, Qt::QueuedConnection);
        });
    }
    return {};
}

void Pictures::paint(QPainter &painter, const QRectF &box, const QPixmap &picture)
{
    // Of the shape of the box, whatever shape the picture has; as large as it is
    // if it was cut for this one.
    const qreal ratio = painter.device()->devicePixelRatioF();
    const QSizeF want = box.size() * ratio;
    const QSizeF have = picture.size();
    const qreal scale = std::max({1.0, want.width() / have.width(), want.height() / have.height()});
    const QSizeF part = want / scale;
    painter.drawPixmap(box, picture, QRectF(QPointF((have.width() - part.width()) / 2, (have.height() - part.height()) / 2), part));
}

QString Pictures::keep(const QImage &picture)
{
    if (picture.isNull()) {
        return {};
    }
    const QImage small = std::max(picture.width(), picture.height()) > kKept
        ? picture.scaled(kKept, kKept, Qt::KeepAspectRatio, Qt::SmoothTransformation) : picture;
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!small.save(&buffer, small.hasAlphaChannel() ? "PNG" : "JPG", 92)) {
        return {};
    }
    // Called by its contents: the same one chosen for two sounds is one file.
    const QString path = QStringLiteral("%1/%2").arg(keptFolder(),
        QLatin1String(QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex()));
    if (QFile::exists(path)) {
        return path;
    }
    QDir().mkpath(keptFolder());
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit() ? path : QString();
}

QString Pictures::keep(const QByteArray &bytes)
{
    QByteArray copy = bytes;
    QBuffer buffer(&copy);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (size.isValid() && std::max(size.width(), size.height()) > kKept * 2) {
        reader.setScaledSize(size.scaled(kKept, kKept, Qt::KeepAspectRatio));
    }
    return keep(reader.read());
}

void Pictures::letGo(const QString &file)
{
    if (file.startsWith(keptFolder() + QLatin1Char('/'))) {
        QFile::remove(file);
    }
}

} // namespace sp
