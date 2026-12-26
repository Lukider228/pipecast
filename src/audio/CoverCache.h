#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

class QThreadPool;

namespace sp {

/// The pictures that lie inside sound files: the cover of a record, the still of
/// a clip, whatever the program that made the file has put there.
///
/// Each is taken out once, made small and kept as a file of its own next to the
/// waves, together with the news that there is none. Only the beginning of a
/// sound has to be read for it, and that on a thread that gives way to
/// everything else.
class CoverCache : public QObject {
    Q_OBJECT

public:
    explicit CoverCache(QObject *parent = nullptr);
    ~CoverCache() override;

    /// The picture out of this sound. Empty if it has none, or if that is not
    /// known yet: then found() follows, should there be one.
    QString get(const QString &path);

Q_SIGNALS:
    void found(const QString &path);

private:
    static QString nameFor(const QString &path);
    static bool takeOut(const QString &path, const QString &into);

    /// Under which name it lies, and whether there is anything in it.
    struct Entry {
        QString file;
        bool    any = false;
    };
    QHash<QString, Entry> m_known;
    QSet<QString>         m_waiting;
    QThreadPool          *m_pool = nullptr;
};

} // namespace sp
