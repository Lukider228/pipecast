#include "net/SoundCatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

namespace sp {
namespace {

constexpr const char *kApiList = "https://www.myinstants.com/api/v1/instants/";

/// Nothing in a catalog of meme sounds runs past twenty megabytes: a
/// typical file is twenty kilobytes. The ceiling is there in case a link
/// turns out to point at something else entirely, not to restrict
/// anyone.
constexpr qint64 kMaxBytes = 20 * 1024 * 1024;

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
    return request;
}

} // namespace

SoundCatalog::SoundCatalog(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

void SoundCatalog::search(const QString &query)
{
    m_query = query.trimmed();
    m_page = 1;
    m_total = 0;
    fetchPage();
}

void SoundCatalog::openPage(int page)
{
    m_page = qBound(1, page, qMax(1, m_pageCount));
    fetchPage();
}

void SoundCatalog::abortPending()
{
    for (QNetworkReply *reply : m_replies) {
        if (reply) {
            reply->abort();
            reply->deleteLater();
        }
    }
    m_replies.clear();
    m_slots.clear();
    m_pending = 0;
}

void SoundCatalog::fetchPage()
{
    // The previous page is dropped: while a person types or pages
    // through, the answers come back in a different order from the one
    // they went out in, and without cancelling, the list ended up showing
    // the results of the press before last.
    abortPending();

    m_slots.resize(kChunksPerPage);
    m_replies.resize(kChunksPerPage);
    m_pending = kChunksPerPage;

    for (int slot = 0; slot < kChunksPerPage; ++slot) {
        // Braces rather than parentheses: with parentheses this is a
        // function declaration rather than a variable — that is exactly
        // how the compiler reads it.
        QUrl url{QString::fromLatin1(kApiList)};
        QUrlQuery params;
        if (!m_query.isEmpty()) {
            // name specifically: search, q, sort, category and tags are
            // silently ignored by this interface, which hands back
            // everything regardless — verified.
            params.addQueryItem(QStringLiteral("name"), m_query);
        }
        params.addQueryItem(QStringLiteral("page"),
                            QString::number((m_page - 1) * kChunksPerPage + slot + 1));
        url.setQuery(params);

        QNetworkReply *reply = m_network->get(makeRequest(url));
        m_replies[slot] = reply;
        connect(reply, &QNetworkReply::finished, this, [this, reply, slot] {
            handleChunk(reply, slot);
        });
    }
}

void SoundCatalog::handleChunk(QNetworkReply *reply, int slot)
{
    // A piece may arrive after the page has already changed: its place is
    // then taken by another request, and the result is of no use to us.
    if (slot >= m_replies.size() || m_replies.at(slot) != reply) {
        reply->deleteLater();
        return;
    }

    m_replies[slot] = nullptr;
    reply->deleteLater();
    --m_pending;

    if (reply->error() == QNetworkReply::OperationCanceledError) {
        return; // we cancelled it ourselves, this is not a breakage
    }

    if (reply->error() != QNetworkReply::NoError) {
        // One page out of five failing to arrive is no reason to bury the
        // whole result: we show what did come. We complain only if nothing
        // arrived at all.
        if (m_pending == 0) {
            finishPageIfReady();
        }
        return;
    }

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(reply->readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (m_pending == 0) {
            finishPageIfReady();
        }
        return;
    }

    const QJsonObject root = document.object();
    if (m_total == 0) {
        m_total = root.value(QStringLiteral("count")).toInt();
    }

    QList<Entry> entries;
    for (const QJsonValue &value : root.value(QStringLiteral("results")).toArray()) {
        const QJsonObject object = value.toObject();

        Entry entry;
        entry.name        = object.value(QStringLiteral("name")).toString().trimmed();
        entry.soundUrl    = object.value(QStringLiteral("sound")).toString();
        entry.description = object.value(QStringLiteral("description")).toString().trimmed();
        entry.tags        = object.value(QStringLiteral("tags")).toString().trimmed();
        entry.color       = object.value(QStringLiteral("color")).toString().trimmed();
        entry.slug        = object.value(QStringLiteral("slug")).toString().trimmed();
        entry.imageUrl    = object.value(QStringLiteral("image")).toString().trimmed();
        // In the JSON a missing picture arrives as the word "None" rather
        // than as emptiness.
        if (entry.imageUrl == QLatin1String("None")) {
            entry.imageUrl.clear();
        }

        // An entry with no link to a sound is useless: showing it means
        // offering something to press that will do nothing.
        if (!entry.name.isEmpty() && entry.soundUrl.startsWith(QLatin1String("http"))) {
            entries.append(entry);
        }
    }
    m_slots[slot] = entries;

    finishPageIfReady();
}

void SoundCatalog::finishPageIfReady()
{
    if (m_pending > 0) {
        return;
    }

    QList<Entry> page;
    for (const QList<Entry> &chunk : m_slots) {
        page.append(chunk);
    }

    m_pageCount = m_total > 0 ? (m_total + kPageSize - 1) / kPageSize : 1;

    if (page.isEmpty() && m_total == 0) {
        Q_EMIT failed(tr("The catalog did not answer."));
        return;
    }

    Q_EMIT results(page, m_page, m_pageCount);
}

QString SoundCatalog::pageUrlFor(const Entry &entry)
{
    if (entry.slug.isEmpty()) {
        return {};
    }
    return QStringLiteral("https://www.myinstants.com/instant/%1/").arg(entry.slug);
}

void SoundCatalog::fetchImage(const QString &url)
{
    if (url.isEmpty()) {
        return;
    }

    QNetworkReply *reply = m_network->get(makeRequest(QUrl(url)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            return; // a picture is decoration, no reason to make noise over it
        }
        const QByteArray body = reply->readAll();
        if (!body.isEmpty() && body.size() <= kMaxBytes) {
            Q_EMIT imageReady(url, body);
        }
    });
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

void SoundCatalog::download(const Entry &entry, const QString &targetDir)
{
    QDir().mkpath(targetDir);

    QString path = QDir(targetDir).filePath(fileNameFor(entry.name, entry.soundUrl));

    // Do not overwrite anyone else's: if the name is taken, append a
    // number. Otherwise a second "BRUH" would silently eat the first.
    if (QFile::exists(path)) {
        const QFileInfo info(path);
        for (int n = 2; n < 1000; ++n) {
            const QString candidate = QDir(targetDir).filePath(
                QStringLiteral("%1 (%2).%3").arg(info.completeBaseName())
                                            .arg(n).arg(info.suffix()));
            if (!QFile::exists(candidate)) {
                path = candidate;
                break;
            }
        }
    }

    QNetworkReply *reply = m_network->get(makeRequest(QUrl(entry.soundUrl)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, path] {
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError) {
            Q_EMIT downloadFailed(reply->errorString());
            return;
        }

        const QByteArray body = reply->readAll();
        if (body.isEmpty() || body.size() > kMaxBytes) {
            Q_EMIT downloadFailed(tr("What arrived from the link was not what was expected."));
            return;
        }

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            Q_EMIT downloadFailed(tr("Could not write the file: %1").arg(path));
            return;
        }
        file.write(body);
        file.close();

        Q_EMIT downloaded(path);
    });
}

void SoundCatalog::fetchForPreview(const Entry &entry)
{
    // Into the runtime directory rather than the sounds folder: what was
    // listened to and not added should not settle into the collection.
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty()) {
        base = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    }
    const QString dir = base + QStringLiteral("/pipecast-catalog");
    QDir().mkpath(dir);

    const QString path = QDir(dir).filePath(fileNameFor(entry.name, entry.soundUrl));

    // Already downloaded — we play what is there and do not go to the
    // network a second time.
    if (QFile::exists(path)) {
        Q_EMIT previewReady(path);
        return;
    }

    QNetworkReply *reply = m_network->get(makeRequest(QUrl(entry.soundUrl)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, path] {
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError) {
            Q_EMIT downloadFailed(reply->errorString());
            return;
        }

        const QByteArray body = reply->readAll();
        if (body.isEmpty() || body.size() > kMaxBytes) {
            Q_EMIT downloadFailed(tr("What arrived from the link was not what was expected."));
            return;
        }

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            Q_EMIT downloadFailed(tr("Could not write the temporary file."));
            return;
        }
        file.write(body);
        file.close();

        Q_EMIT previewReady(path);
    });
}

} // namespace sp
