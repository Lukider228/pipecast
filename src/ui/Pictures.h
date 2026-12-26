#pragma once

#include <QCache>
#include <QImage>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QString>

class QThreadPool;

namespace sp {

/// Pictures for the sounds, read and cut to size aside from the window. A
/// category of twenty covers read right there held everything still for as long
/// as it took.
class Pictures : public QObject {
    Q_OBJECT

public:
    static Pictures &shelf();

    /// The picture in this file, cut to fill a box of so many pixels of the
    /// screen; it may be a little larger, see paint(). Null while it is being
    /// read, and ready() follows; null for good if it cannot be read.
    QPixmap get(const QString &file, const QSize &box);
    /// Fill the box with it, from its middle.
    static void paint(QPainter &painter, const QRectF &box, const QPixmap &picture);

    /// Keep a picture for good, made small, and tell where. Chosen from the web it
    /// has no file at all, and chosen on the disk it may be thrown away or moved
    /// the day after. Empty if it cannot be kept.
    static QString keep(const QImage &picture);
    static QString keep(const QByteArray &bytes);
    /// One that has been kept and that nobody needs any more. Others are left alone.
    static void letGo(const QString &file);

Q_SIGNALS:
    void ready(const QString &file);

private:
    Pictures();

    QCache<QString, QPixmap> m_cut;
    QSet<QString>            m_waiting;
    QThreadPool             *m_pool = nullptr;
};

} // namespace sp
