#pragma once

#include <QList>
#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;

namespace sp {

/// The Myinstants sound catalog.
///
/// Pipecast has no catalog of its own and is not going to: that would mean
/// a server, money and moderation. Myinstants, though, has an official
/// interface that describes itself at /api/v1/ — this is not scraping
/// someone's pages but a documented way of asking, so it will not break
/// with every tweak they make to their markup.
///
/// What that interface CAN do: search by name, and a page number.
/// What it CANNOT do, although the site has it: sorting, sections, and
/// tags as a filter. The sort, ordering, category and tags parameters are
/// swallowed silently and give back the same results — verified, the
/// output never changed. So building them on our side would be a
/// pretence.
///
/// Their page size is fixed at ten entries and cannot be raised
/// (page_size, limit, per_page — all ignored). Ten to a window is a
/// half-empty list, so ONE of our pages is stitched together from several
/// of theirs.
///
/// No timers and no polling: a request goes out on a person's action, and
/// the answer arrives as an event.
class SoundCatalog : public QObject {
    Q_OBJECT

public:
    /// How many of their pages go into one of ours.
    static constexpr int kChunksPerPage = 5;
    /// How many hits end up on one of our pages.
    static constexpr int kPageSize = 10 * kChunksPerPage;

    /// The ceiling on results. Measured: any broad query ("meme",
    /// "sound", "the", "a") and an empty query all give exactly 1800, no
    /// matter how much the site actually holds. So this is NOT a count but
    /// a cut-off, and it must not be passed off as the search's total.
    static constexpr int kResultCap = 1800;

    /// One hit.
    struct Entry {
        QString name;        ///< what it is called
        QString soundUrl;    ///< a direct link to the mp3
        QString description; ///< can be empty
        QString tags;        ///< can be empty
        QString color;       ///< "FF0000", the button colour on their site
        QString slug;        ///< for linking to the sound's page in the catalog
        QString imageUrl;    ///< about one entry in ten has one
    };

    /// A link to this sound's page in the catalog.
    static QString pageUrlFor(const Entry &entry);

    explicit SoundCatalog(QObject *parent = nullptr);

    /// Search by name. An empty query gives back what the catalog shows on
    /// its front page. Always opens the first page.
    void search(const QString &query);

    /// Go to a page, counting from one.
    void openPage(int page);

    int currentPage() const { return m_page; }
    int pageCount() const { return m_pageCount; }
    /// How many were found in total. Showing it is mandatory: without
    /// that number there is no telling whether the query narrowed the
    /// results or the catalog handed back everything — and the page count
    /// cannot distinguish the two.
    int totalFound() const { return m_total; }
    /// Whether we hit the ceiling — in which case the number of hits
    /// means nothing.
    bool isCapped() const { return m_total >= kResultCap; }
    bool isBusy() const { return m_pending > 0; }

    /// Download a sound into the given folder. The file name is made from
    /// the title.
    void download(const Entry &entry, const QString &targetDir);

    /// Download into a temporary file, to listen before adding.
    void fetchForPreview(const Entry &entry);

    /// Fetch an entry's picture. The answer arrives as an imageReady()
    /// signal. Far from every entry has one, so they are requested one at
    /// a time rather than in a batch for the whole page.
    void fetchImage(const QString &url);

    /// Turn a title into a usable file name.
    static QString fileNameFor(const QString &name, const QString &sourceUrl);

Q_SIGNALS:
    /// A whole page has arrived, stitched together from several requests.
    void results(const QList<Entry> &entries, int page, int pageCount);
    void failed(const QString &reason);

    void downloaded(const QString &path);
    void previewReady(const QString &path);
    void imageReady(const QString &url, const QByteArray &data);
    void downloadFailed(const QString &reason);

private:
    void fetchPage();
    void handleChunk(QNetworkReply *reply, int slot);
    void finishPageIfReady();
    void abortPending();

    QNetworkAccessManager *m_network = nullptr;

    QString m_query;
    int     m_page      = 1;
    int     m_pageCount = 1;

    /// The pieces of the page being built. Kept by position rather than
    /// in the order the answers arrive: the requests go out together and
    /// come back in any order, while the list has to stay in the order the
    /// catalog gives it.
    QList<QList<Entry>>   m_slots;
    QList<QNetworkReply *> m_replies;
    int m_pending = 0;
    /// The total number of entries is taken from the very first answer:
    /// it is the same in every piece.
    int m_total = 0;
};

} // namespace sp
