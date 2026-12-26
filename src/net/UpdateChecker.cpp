#include "net/UpdateChecker.h"

#include <QCoreApplication>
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

bool UpdateChecker::installedByPackage()
{
    // Packages install into /usr; install.sh goes to ~/.local, and /usr/local
    // is for what was built by hand.
    const QString path = QCoreApplication::applicationFilePath();
    return path.startsWith(QLatin1String("/usr/"))
        && !path.startsWith(QLatin1String("/usr/local/"));
}

void UpdateChecker::check()
{
    if (m_running) {
        return;
    }
    m_running = true;

    QNetworkRequest request(m_endpoint);
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Pipecast/") + currentVersion());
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
            Q_EMIT updateAvailable(latest.toString());
        } else {
            Q_EMIT upToDate();
        }
    });
}

} // namespace sp
