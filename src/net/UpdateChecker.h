#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;

namespace sp {

/// Asks the project's repository which version is the latest.
///
/// Only when a person asks. Nothing is checked at start or on a schedule: a
/// program that goes online by itself has to say so, and there is nothing
/// here worth saying it for.
class UpdateChecker : public QObject {
    Q_OBJECT

public:
    explicit UpdateChecker(QObject *parent = nullptr);

    /// Where to ask. Only the tests need another place; so does
    /// PIPECAST_UPDATE_SITE, for the whole way through.
    void setEndpoint(const QUrl &url) { m_endpoint = url; }

    void check();
    bool isRunning() const { return m_running; }
    /// The newer version the last answer spoke of. Empty if there is none, or
    /// nobody has asked yet.
    QString newer() const { return m_newer; }

    static QString currentVersion();
    /// By numbers, not by letters: 1.10 comes after 1.9.
    static bool isNewer(const QString &version, const QString &than);
    /// The page of the latest release, for a person. Our own constant rather
    /// than an address out of the answer.
    static QUrl releasePage();
Q_SIGNALS:
    void updateAvailable(const QString &version);
    void upToDate();
    /// The repository answered, but nothing has been released there yet.
    void noReleases();
    void failed(const QString &reason);

private:
    QNetworkAccessManager *m_network = nullptr;
    QUrl                   m_endpoint;
    bool                   m_running = false;
    QString                m_newer;
};

} // namespace sp
