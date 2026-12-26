#include "net/PictureSearch.h"

#include "net/Request.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>

#include <functional>
#include <utility>

namespace sp {
namespace {

/// The tests have a site of their own.
QUrl site()
{
    const QString own = qEnvironmentVariable("PIPECAST_PICTURE_SITE");
    return QUrl(own.isEmpty() ? QStringLiteral("https://tenor.com") : own);
}

/// A still of theirs takes a hundred kilobytes.
constexpr qint64 kMostBytes = 8 * 1024 * 1024;

} // namespace

PictureSearch::PictureSearch(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

QUrl PictureSearch::pageFor(const QString &query)
{
    // Their addresses are made of words with hyphens in between.
    static const QRegularExpression between(QStringLiteral("[^\\p{L}\\p{N}]+"),
                                            QRegularExpression::UseUnicodePropertiesOption);
    QUrl url = site();
    url.setPath(QStringLiteral("/search/%1-gifs").arg(query.split(between, Qt::SkipEmptyParts).join(QLatin1Char('-'))));
    return url;
}

QString PictureSearch::wordsOf(const QString &title)
{
    static const QRegularExpression brackets(QStringLiteral("\\([^)]*\\)|\\[[^\\]]*\\]"));
    static const QRegularExpression between(QStringLiteral("[^\\p{L}\\p{N}'’]+"),
                                            QRegularExpression::UseUnicodePropertiesOption);
    for (const QString &words : {QString(title).remove(brackets), title}) {
        const QStringList parts = words.split(between, Qt::SkipEmptyParts);
        if (!parts.isEmpty()) {
            return parts.mid(0, 6).join(QLatin1Char(' ')); // a whole sentence finds nothing
        }
    }
    return {};
}

void PictureSearch::stop()
{
    const auto drop = [this](QNetworkReply *reply) {
        if (reply) {
            reply->disconnect(this);
            reply->abort();
            reply->deleteLater();
        }
    };
    drop(m_page);
    m_page = nullptr;
    for (const QPointer<QNetworkReply> &reply : std::exchange(m_pictures, {})) {
        drop(reply);
    }
}

void PictureSearch::search(const QString &query)
{
    stop();
    const QUrl url = pageFor(query);
    if (url.path() == QLatin1String("/search/-gifs")) {
        Q_EMIT found({});
        return;
    }
    QNetworkReply *reply = m_network->get(politeRequest(url));
    m_page = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 401 || status == 403 || status == 429 || status == 503) {
            Q_EMIT refused();
        } else if (status == 404) {
            Q_EMIT found({});
        } else if (reply->error() != QNetworkReply::NoError) {
            Q_EMIT failed(reply->errorString());
        } else {
            bool ok = false;
            const QList<Hit> hits = parse(QString::fromUtf8(reply->read(kMostBytes)), &ok);
            if (ok) {
                Q_EMIT found(hits);
            } else {
                Q_EMIT changed();
            }
        }
    });
}

QList<PictureSearch::Hit> PictureSearch::parse(const QString &html, bool *ok)
{
    // The page carries everything it shows once more as data, in a script. Where
    // in there a hit lies is not relied upon, only what one looks like.
    static const QRegularExpression data(QStringLiteral("<script[^>]*\\bid=\"store-cache\"[^>]*>(.*?)</script>"),
                                         QRegularExpression::DotMatchesEverythingOption);
    const QJsonDocument page = QJsonDocument::fromJson(data.match(html).captured(1).toUtf8());
    if (ok) {
        *ok = page.isObject();
    }
    QList<Hit> hits;
    QSet<QString> seen;
    const std::function<void(const QJsonValue &, int)> look = [&](const QJsonValue &value, int depth) {
        if (depth > 12) {
            return;
        }
        if (value.isArray()) {
            for (const QJsonValue &one : value.toArray()) {
                look(one, depth + 1);
            }
            return;
        }
        const QJsonObject object = value.toObject();
        const QJsonObject still = object.value(QStringLiteral("media_formats")).toObject()
                                      .value(QStringLiteral("gifpreview")).toObject();
        const QUrl url(still.value(QStringLiteral("url")).toString());
        if (url.isValid() && url.scheme().startsWith(QLatin1String("http"))) {
            const QJsonArray size = still.value(QStringLiteral("dims")).toArray();
            QString words = object.value(QStringLiteral("content_description")).toString();
            if (words.isEmpty()) {
                words = object.value(QStringLiteral("title")).toString();
            }
            if (!seen.contains(url.toString())) {
                seen.insert(url.toString());
                hits.append({url.toString(QUrl::FullyEncoded), QSize(size.at(0).toInt(), size.at(1).toInt()), words.simplified()});
            }
            return;
        }
        for (const QJsonValue &one : object) {
            look(one, depth + 1);
        }
    };
    look(page.object(), 0);
    return hits;
}

void PictureSearch::fetch(const QString &url)
{
    if (m_pictures.contains(url)) {
        return;
    }
    QNetworkReply *reply = m_network->get(politeRequest(QUrl(url)));
    m_pictures.insert(url, reply);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > kMostBytes) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        reply->deleteLater();
        m_pictures.remove(url);
        const QByteArray bytes = reply->readAll();
        if (reply->error() == QNetworkReply::NoError && !bytes.isEmpty()) {
            Q_EMIT arrived(url, bytes);
        } else {
            Q_EMIT lost(url);
        }
    });
}

} // namespace sp
