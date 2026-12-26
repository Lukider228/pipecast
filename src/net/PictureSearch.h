#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace sp {

/// Still pictures from Tenor.
///
/// Its interface for programs was closed to everybody in June 2026. So its
/// ordinary pages are read, like those of the sound catalog and by the same
/// rules: the site's robots.txt leaves them open to programs, this one says who
/// it is, and it fetches a page only when a person has asked for one.
///
/// Next to every moving picture the site keeps a still one, and only that is ever
/// asked for: a tile that moves would take the eye away from those that play.
class PictureSearch : public QObject {
    Q_OBJECT

public:
    struct Hit {
        QString url;   ///< the still picture
        QSize   size;
        QString words; ///< what is to be seen on it, for whoever cannot see it
    };

    explicit PictureSearch(QObject *parent = nullptr);

    void search(const QString &query);
    /// Get one of the pictures; arrived() or lost() follows. Asked for twice, it
    /// is fetched once.
    void fetch(const QString &url);
    /// Nobody waits for any of it any more.
    void stop();

    /// What a browser would open for these words.
    static QUrl pageFor(const QString &query);
    /// What to look for, going by the name of a sound: without brackets, numbers
    /// of copies and underscores.
    static QString wordsOf(const QString &title);
    /// `ok` says whether it is the page we know, hits or no hits.
    static QList<Hit> parse(const QString &html, bool *ok = nullptr);

Q_SIGNALS:
    void found(const QList<Hit> &hits);
    void failed(const QString &reason);
    /// The site is there but does not let us in.
    void refused();
    /// It answers, and its page is not what it used to be.
    void changed();
    void arrived(const QString &url, const QByteArray &picture);
    void lost(const QString &url);

private:
    QNetworkAccessManager  *m_network = nullptr;
    QPointer<QNetworkReply> m_page;
    QHash<QString, QPointer<QNetworkReply>> m_pictures;
};

} // namespace sp
