#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;

namespace sp {

/// The Myinstants sound catalog.
///
/// Pipecast has no catalog of its own and is not going to: that would mean
/// a server, money and moderation.
///
/// Until December 2026 this asked the site's interface for programs. It was
/// closed and now answers everybody with 401, and there is nothing to log in
/// with. So the ordinary pages are read, the ones a browser gets. The site's
/// robots.txt leaves them open to programs; this one says who it is, and
/// fetches a page only when a person has asked for one.
///
/// That is more fragile than an interface: the day they change their layout,
/// this stops working. It is made to notice: a page in which nothing can be
/// recognised is reported as changed() and not passed off as "nothing found".
///
/// The site does not say how many hits there are, so neither do we until the
/// last page has been seen.
class SoundCatalog : public QObject {
    Q_OBJECT

public:
    /// How many hits the site puts on a page, and the last page it gives out,
    /// whatever one asks for. Measured: page 50 is full, page 51 is not there.
    static constexpr int kPageSize = 36;
    static constexpr int kLastPage = 50;

    /// One hit.
    struct Entry {
        QString name;     ///< what it is called
        QString soundUrl; ///< a direct link to the mp3
        QString color;    ///< "FF0000", the button's colour on their site
        QString slug;     ///< for linking to the sound's page
    };

    explicit SoundCatalog(QObject *parent = nullptr);
    ~SoundCatalog() override;

    /// Search by name. An empty query gives what is popular on the site now.
    /// Always opens the first page.
    void search(const QString &query);
    /// Go to a page, counting from one.
    void openPage(int page);

    /// The page that is being shown; it changes when the new one has arrived.
    int  currentPage() const { return m_shown; }
    bool hasNext() const { return m_shown < m_last && m_full; }
    /// The number of the last page, or 0 while it is not known.
    int  lastPage() const { return m_full && m_shown < m_last ? 0 : m_shown; }

    /// Download a sound into the given folder. The file name is made from
    /// the title.
    void download(const Entry &entry, const QString &targetDir);
    /// Download into a temporary file, to listen before adding.
    void fetchForPreview(const Entry &entry);

    /// Turn a title into a usable file name.
    static QString fileNameFor(const QString &name, const QString &sourceUrl);
    /// The sound's own page.
    static QUrl pageUrlFor(const Entry &entry);
    /// The page a query is answered with; what a browser would open.
    static QUrl searchUrl(const QString &query, int page = 1);
    /// Take the hits out of a page.
    static QList<Entry> parse(const QString &html, const QUrl &from);

Q_SIGNALS:
    void results(const QList<Entry> &entries);
    /// The page asked for is past the end. What was shown before stays.
    void noMorePages();
    void failed(const QString &reason);
    /// The site is there but does not let us in.
    void refused();
    /// The site answers, and its page is not what it used to be.
    void changed();

    // Each names the sound by its address in the catalog: several can be on
    // their way at once, and their titles may be the same.
    void downloaded(const QString &soundUrl, const QString &path);
    void downloadFailed(const QString &soundUrl, const QString &reason);
    void previewReady(const QString &soundUrl, const QString &path);
    void previewFailed(const QString &soundUrl, const QString &reason);

private:
    static QString previewFolder();
    void fetchSound(const Entry &entry, const std::function<QString()> &where,
                    const std::function<void(const QString &)> &done,
                    const std::function<void(const QString &)> &gaveUp);
    void fetch(int page);
    void handle(QNetworkReply *reply, int page);

    QNetworkAccessManager  *m_network = nullptr;
    QPointer<QNetworkReply> m_reply; ///< the page on its way, if any

    QString m_query;
    int     m_shown = 1;
    int     m_last = kLastPage;
    bool    m_full = false; ///< the shown page is full, so there may be more
};

} // namespace sp
