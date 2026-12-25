#include "net/SoundCatalog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace sp {
namespace {

/// The tests have a site of their own: they must neither go online nor depend
/// on what somebody else's server feels like answering today.
QUrl site()
{
    const QString own = qEnvironmentVariable("PIPECAST_CATALOG_URL");
    return QUrl(own.isEmpty() ? QStringLiteral("https://www.myinstants.com") : own);
}

/// Nothing in a catalog of meme sounds runs past twenty megabytes: a
/// typical file is twenty kilobytes. The ceiling is there in case a link
/// turns out to point at something else entirely, not to restrict
/// anyone.
constexpr qint64 kMaxBytes = 20 * 1024 * 1024;

/// Without it a connection that has died silently leaves "searching…" on the
/// screen for good.
constexpr int kTimeoutMs = 20000;

QNetworkRequest makeRequest(const QUrl &url)
{
    QNetworkRequest request(url);
    // We introduce ourselves honestly: the name shows who came calling,
    // and we can be told apart from a browser in their logs if anyone
    // cares to.
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Pipecast/0.1 (+https://github.com/Lukider228/pipecast)"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(kTimeoutMs);
    return request;
}

/// "Rock &amp; roll" as a person would write it.
QString withoutEntities(QString text)
{
    static const QRegularExpression number(QStringLiteral("&#(x?)([0-9a-fA-F]{1,6});"));
    for (QRegularExpressionMatch m = number.match(text); m.hasMatch(); m = number.match(text)) {
        bool ok = false;
        const char32_t code = m.captured(2).toUInt(&ok, m.captured(1).isEmpty() ? 10 : 16);
        const bool usable = ok && code > 0 && code <= 0x10FFFF && !(code >= 0xD800 && code < 0xE000);
        text.replace(m.capturedStart(), m.capturedLength(),
                     usable ? QString::fromUcs4(&code, 1) : QString());
    }
    static const struct { const char *name; QChar sign; } kNamed[] = {
        {"&lt;", QLatin1Char('<')}, {"&gt;", QLatin1Char('>')}, {"&quot;", QLatin1Char('"')},
        {"&apos;", QLatin1Char('\'')}, {"&nbsp;", QLatin1Char(' ')},
        {"&amp;", QLatin1Char('&')}, // the last one, or "&amp;lt;" would turn into "<"
    };
    for (const auto &named : kNamed) {
        text.replace(QLatin1String(named.name), QString(named.sign));
    }
    return text.simplified();
}

} // namespace

SoundCatalog::SoundCatalog(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

SoundCatalog::~SoundCatalog()
{
    // The runtime directory is memory, and it lives until the end of the
    // session. Nobody will ask for these again.
    QDir(previewFolder()).removeRecursively();
}

QUrl SoundCatalog::searchUrl(const QString &query, int page)
{
    QUrl url = site();
    QString rest;
    if (query.isEmpty()) {
        url.setPath(QStringLiteral("/en/index/us/"));
    } else {
        url.setPath(QStringLiteral("/en/search/"));
        // Encoded by hand: QUrlQuery leaves a plus alone, and on the other end
        // it means a space.
        rest = QStringLiteral("name=") + QString::fromLatin1(QUrl::toPercentEncoding(query));
    }
    if (page > 1) {
        rest += (rest.isEmpty() ? QString() : QStringLiteral("&"))
              + QStringLiteral("page=") + QString::number(page);
    }
    url.setQuery(rest.isEmpty() ? QString() : rest);
    return url;
}

QUrl SoundCatalog::pageUrlFor(const Entry &entry)
{
    if (entry.slug.isEmpty()) {
        return {};
    }
    QUrl url = site();
    url.setPath(QStringLiteral("/en/instant/%1/").arg(entry.slug));
    return url;
}

void SoundCatalog::search(const QString &query)
{
    m_query = query.trimmed();
    m_last = kLastPage;
    fetch(1);
}

void SoundCatalog::openPage(int page)
{
    fetch(std::clamp(page, 1, m_last));
}

void SoundCatalog::fetch(int page)
{
    // The previous request is dropped: while a person types or pages through,
    // the answers come back in a different order from the one they went out in,
    // and without this the list ended up showing the results of the press
    // before last.
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
    }
    QNetworkReply *reply = m_network->get(makeRequest(searchUrl(m_query, page)));
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, page] { handle(reply, page); });
}

void SoundCatalog::handle(QNetworkReply *reply, int page)
{
    m_reply = nullptr;
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    if (status == 404) {
        // Their way of saying "nothing": for a query without hits and for a
        // page past the last one alike.
        if (page == 1) {
            m_shown = m_last = 1;
            m_full = false;
            Q_EMIT results({});
        } else {
            m_last = std::max(m_shown, std::min(m_last, page - 1));
            Q_EMIT noMorePages();
        }
        return;
    }
    if (status == 401 || status == 403 || status == 429 || status == 503) {
        // Not to be argued with. Pretending to be a browser would get us in,
        // and it would be a lie told to people who have asked not to come.
        Q_EMIT refused();
        return;
    }
    if (reply->error() != QNetworkReply::NoError) {
        Q_EMIT failed(reply->errorString());
        return;
    }

    const QList<Entry> entries = parse(QString::fromUtf8(reply->read(kMaxBytes)), reply->url());
    if (entries.isEmpty()) {
        Q_EMIT changed();
        return;
    }
    m_shown = page;
    m_full = entries.size() >= kPageSize;
    if (!m_full) {
        m_last = page;
    }
    Q_EMIT results(entries);
}

QList<SoundCatalog::Entry> SoundCatalog::parse(const QString &html, const QUrl &from)
{
    // Each hit is a block of its own, and what is needed from it is looked for
    // one by one, in any order: the less is expected of somebody else's
    // markup, the longer this lives.
    static const QRegularExpression block(QStringLiteral("<div[^>]*class=\"instant\"[^>]*>"));
    static const QRegularExpression sound(QStringLiteral("play\\(\\s*['\"]([^'\"]+)['\"]"));
    static const QRegularExpression link(QStringLiteral(
        "<a[^>]*href=\"[^\"]*/instant/([^/\"]+)/?\"[^>]*class=\"[^\"]*instant-link[^\"]*\"[^>]*>([^<]*)<"));
    static const QRegularExpression color(QStringLiteral("background-color:\\s*#([0-9a-fA-F]{6})"));

    QList<Entry> entries;
    QRegularExpressionMatchIterator it = block.globalMatch(html);
    while (it.hasNext()) {
        const qsizetype start = it.next().capturedEnd();
        const qsizetype end = it.hasNext() ? it.peekNext().capturedStart() : html.size();
        const QString piece = html.mid(start, end - start);

        Entry entry;
        const QRegularExpressionMatch named = link.match(piece);
        entry.slug = named.captured(1);
        entry.name = withoutEntities(named.captured(2));
        entry.color = color.match(piece).captured(1);
        const QUrl url = from.resolved(QUrl(withoutEntities(sound.match(piece).captured(1))));
        // Nothing to call it by, or nothing to play: showing it would mean
        // offering something to press that does nothing.
        if (entry.name.isEmpty() || url.path().size() < 2
            || (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))
            || !sound.match(piece).hasMatch()) {
            continue;
        }
        entry.soundUrl = url.toString(QUrl::FullyEncoded);
        entries.append(entry);
    }
    return entries;
}

QString SoundCatalog::fileNameFor(const QString &name, const QString &sourceUrl)
{
    QString base = name;

    // Everything that breaks paths or gets in the way in a file manager.
    // Non-Latin scripts and spaces are kept: our sound names are in
    // whatever language anyway.
    static const QString forbidden = QStringLiteral("/\\:*?\"<>|");
    for (const QChar &bad : forbidden) {
        base.replace(bad, QLatin1Char('_'));
    }
    base.removeIf([](QChar c) { return !c.isPrint() && !c.isSpace(); });
    base = base.simplified();

    // A leading dot would hide the file, and an empty name is no name at
    // all.
    while (base.startsWith(QLatin1Char('.'))) {
        base.remove(0, 1);
    }
    if (base.isEmpty()) {
        base = QStringLiteral("sound");
    }
    base.truncate(80);

    QString suffix = QFileInfo(QUrl(sourceUrl).path()).suffix().toLower();
    if (suffix.isEmpty() || suffix.size() > 5) {
        suffix = QStringLiteral("mp3");
    }

    return base + QLatin1Char('.') + suffix;
}

QString SoundCatalog::previewFolder()
{
    // The runtime directory rather than the sounds folder: what was listened to
    // and not added should not settle into the collection.
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty()) {
        base = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    }
    return base + QStringLiteral("/pipecast-catalog");
}

void SoundCatalog::fetchSound(const Entry &entry, const std::function<QString()> &where,
                              const std::function<void(const QString &)> &done,
                              const std::function<void(const QString &)> &gaveUp)
{
    QNetworkReply *reply = m_network->get(makeRequest(QUrl(entry.soundUrl)));
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kMaxBytes) {
            reply->abort(); // whatever it is, it is no meme
        }
    });
    connect(reply, &QNetworkReply::finished, this, [reply, where, done, gaveUp] {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        // A page instead of a sound is what one gets from a server that has
        // something to say; saved as an mp3 it would only be a riddle.
        const bool page = reply->header(QNetworkRequest::ContentTypeHeader).toString()
                              .startsWith(QLatin1String("text/"));
        if (reply->error() != QNetworkReply::NoError && body.size() <= kMaxBytes) {
            gaveUp(reply->errorString());
            return;
        }
        if (body.isEmpty() || body.size() > kMaxBytes || page) {
            gaveUp(tr("What arrived from the link was not what was expected."));
            return;
        }
        // The place is chosen now and not when the request went out: two sounds
        // of one name asked for together would otherwise get the same one. And
        // the file appears whole or not at all.
        const QString path = where();
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(body) != body.size() || !file.commit()) {
            gaveUp(tr("Could not write the file: %1").arg(path));
            return;
        }
        done(path);
    });
}

void SoundCatalog::download(const Entry &entry, const QString &targetDir)
{
    const auto where = [entry, targetDir] {
        QDir().mkpath(targetDir);
        const QFileInfo wanted(QDir(targetDir).filePath(fileNameFor(entry.name, entry.soundUrl)));
        QString path = wanted.filePath();
        // Do not overwrite anyone else's: if the name is taken, append a
        // number. Otherwise a second "BRUH" would silently eat the first.
        for (int n = 2; QFile::exists(path) && n < 1000; ++n) {
            path = QDir(targetDir).filePath(QStringLiteral("%1 (%2).%3")
                       .arg(wanted.completeBaseName()).arg(n).arg(wanted.suffix()));
        }
        return path;
    };
    fetchSound(entry, where,
               [this, url = entry.soundUrl](const QString &path) { Q_EMIT downloaded(url, path); },
               [this, url = entry.soundUrl](const QString &why) { Q_EMIT downloadFailed(url, why); });
}

void SoundCatalog::fetchForPreview(const Entry &entry)
{
    // Called after its address and not after its title: half the catalog is
    // called "Vine boom", and the second one must not play the first.
    const QString suffix = QFileInfo(fileNameFor(entry.name, entry.soundUrl)).suffix();
    const QString path = previewFolder() + QLatin1Char('/')
        + QString::fromLatin1(QCryptographicHash::hash(entry.soundUrl.toUtf8(),
                                                       QCryptographicHash::Sha1).toHex())
        + QLatin1Char('.') + suffix;

    // Already downloaded — we play what is there and do not go to the
    // network a second time.
    if (QFile::exists(path)) {
        Q_EMIT previewReady(entry.soundUrl, path);
        return;
    }
    fetchSound(entry, [path] { QDir().mkpath(previewFolder()); return path; },
               [this, url = entry.soundUrl](const QString &p) { Q_EMIT previewReady(url, p); },
               [this, url = entry.soundUrl](const QString &why) { Q_EMIT previewFailed(url, why); });
}

} // namespace sp
