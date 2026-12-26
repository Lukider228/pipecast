#include "net/UpdateChecker.h"

#include "net/Request.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QVersionNumber>

namespace sp {
namespace {

constexpr const char *kLatestRelease =
    "https://api.github.com/repos/Lukider228/pipecast/releases/latest";
constexpr const char *kReleasePage =
    "https://github.com/Lukider228/pipecast/releases/latest";
constexpr int kTimeoutMs = 10000;

} // namespace

UpdateChecker::UpdateChecker(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_endpoint(QString::fromLatin1(kLatestRelease))
{
    if (const QString own = qEnvironmentVariable("PIPECAST_UPDATE_SITE"); !own.isEmpty()) {
        m_endpoint = QUrl(own + QStringLiteral("/latest"));
    }
}

bool UpdateChecker::isNewer(const QString &version, const QString &than)
{
    return QVersionNumber::fromString(version) > QVersionNumber::fromString(than);
}

QString UpdateChecker::currentVersion()
{
    return QStringLiteral(PIPECAST_VERSION);
}

QUrl UpdateChecker::releasePage()
{
    return QUrl(QString::fromLatin1(kReleasePage));
}

void UpdateChecker::check()
{
    if (m_running) {
        return;
    }
    m_running = true;
    m_newer.clear();

    QNetworkRequest request = politeRequest(m_endpoint);
    request.setTransferTimeout(kTimeoutMs);

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_running = false;

        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404) {
            Q_EMIT noReleases();
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            Q_EMIT failed(reply->errorString());
            return;
        }

        QString tag = QJsonDocument::fromJson(reply->readAll())
                          .object().value(QStringLiteral("tag_name")).toString();
        if (tag.startsWith(QLatin1Char('v'))) {
            tag.remove(0, 1);
        }
        const QVersionNumber latest = QVersionNumber::fromString(tag);
        if (latest.isNull()) {
            Q_EMIT failed(tr("the answer makes no sense"));
        } else if (isNewer(tag, currentVersion())) {
            // The parsed number rather than the text: it goes on the screen.
            m_newer = latest.toString();
            Q_EMIT updateAvailable(m_newer);
        } else {
            Q_EMIT upToDate();
        }
    });
}

} // namespace sp
