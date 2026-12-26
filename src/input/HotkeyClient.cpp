#include "input/HotkeyClient.h"

#include "input/KeyNames.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QLocalSocket>
#include <QTimer>

#include <unistd.h>

namespace sp {

namespace {
/// Between the socket appearing and the service answering on it there is a
/// moment: it still has to change the owner and start listening. That moment
/// is covered by a short burst of attempts.
///
/// A burst, not a loop. There used to be an attempt every three seconds for
/// as long as the program ran — which, for everyone who never installed the
/// service, meant for ever.
constexpr int kRetryMs  = 300;
constexpr int kAttempts = 10;
} // namespace

HotkeyClient::HotkeyClient(QObject *parent)
    : QObject(parent)
    , m_socket(new QLocalSocket(this))
    , m_retry(new QTimer(this))
{
    m_retry->setInterval(kRetryMs);

    connect(m_socket, &QLocalSocket::readyRead, this, &HotkeyClient::onReadyRead);
    connect(m_socket, &QLocalSocket::errorOccurred, this, &HotkeyClient::onSocketError);
    connect(m_socket, &QLocalSocket::disconnected, this, [this] {
        m_ready = false;
        Q_EMIT disconnected();
        // The service restarts by itself, and the socket disappears for a
        // couple of seconds while it does. We wait for it quietly instead
        // of complaining.
        //
        // Not from in here: Qt is still taking the old connection apart while
        // it tells about it, and it took the new one apart as well. The next
        // thing written to it brought the whole program down.
        QMetaObject::invokeMethod(this, &HotkeyClient::awaitService, Qt::QueuedConnection);
    });
    connect(m_retry, &QTimer::timeout, this, [this] {
        if (m_ready || m_attemptsLeft <= 0 || !serviceInstalled()) {
            m_retry->stop(); // the watcher will wake us if anything changes
            return;
        }
        --m_attemptsLeft;
        if (m_socket->state() == QLocalSocket::UnconnectedState) {
            m_socket->connectToServer(socketPath());
        }
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (!m_ready) {
            awaitService();
        }
    });
}

QString HotkeyClient::socketPath()
{
    // The tests bring a service of their own. Without that they would be
    // listening to the keyboard of whoever happens to run them.
    static const QString own = qEnvironmentVariable("PIPECAST_HOTKEYD_SOCKET");
    return own.isEmpty() ? QStringLiteral("/run/pipecast/hotkeyd.sock") : own;
}

bool HotkeyClient::serviceInstalled()
{
    return QFileInfo::exists(socketPath());
}

namespace {
/// The tests bring an installer of their own as well. Whatever is installed on the
/// machine they run on is none of their business.
QString installerOfTests() { return qEnvironmentVariable("PIPECAST_HOTKEYD_INSTALLER"); }
} // namespace

bool HotkeyClient::isPackaged()
{
    // The unit it brings. It serves whichever user it is switched on for.
    return installerOfTests().isEmpty()
        && QFileInfo::exists(QStringLiteral("/usr/lib/systemd/system/pipecast-hotkeyd@.service"));
}

QString HotkeyClient::installScript()
{
    const QString other = installerOfTests();
    const QFileInfo script(other.isEmpty() ? QCoreApplication::applicationDirPath()
                                                 + QStringLiteral("/../share/pipecast/scripts/install-hotkeyd.sh") : other);
    // Without the service beside it there is nothing for it to install.
    return script.exists() && QFileInfo::exists(script.path() + QStringLiteral("/../bin/pipecast-hotkeyd"))
         ? script.canonicalFilePath() : QString();
}

QString HotkeyClient::installCommand()
{
    if (isPackaged()) {
        return QStringLiteral("sudo systemctl enable --now pipecast-hotkeyd@%1").arg(getuid());
    }
    const QString script = installScript();
    return script.isEmpty() ? QStringLiteral("sudo ./scripts/install-hotkeyd.sh")
         : script.contains(QLatin1Char(' ')) ? QStringLiteral("sudo '%1'").arg(script)
                                             : QStringLiteral("sudo ") + script;
}

QString HotkeyClient::statusCommand()
{
    return isPackaged() ? QStringLiteral("systemctl status pipecast-hotkeyd@%1").arg(getuid())
                        : QStringLiteral("systemctl status pipecast-hotkeyd");
}

void HotkeyClient::start()
{
    if (m_socket->state() != QLocalSocket::UnconnectedState) {
        return;
    }
    awaitService();
}

void HotkeyClient::awaitService()
{
    // Both levels: the service's own directory comes and goes together with
    // it, so at first there may be only the parent to watch. A path that is
    // already watched, or does not exist, is simply not added.
    const QString dir = QFileInfo(socketPath()).path();
    for (const QString &path : {QFileInfo(dir).path(), dir}) {
        if (QFileInfo(path).isDir() && !m_watcher.directories().contains(path)) {
            m_watcher.addPath(path);
        }
    }

    // Checked after the watch is in place: the other way round, a socket
    // created in between would go unnoticed.
    if (serviceInstalled()) {
        m_attemptsLeft = kAttempts;
        if (m_socket->state() == QLocalSocket::UnconnectedState) {
            m_socket->connectToServer(socketPath());
        }
        m_retry->start();
    }
}

void HotkeyClient::stop()
{
    m_retry->stop();
    m_attemptsLeft = 0;
    if (!m_watcher.directories().isEmpty()) {
        m_watcher.removePaths(m_watcher.directories());
    }
    m_ready = false;
    m_socket->abort();
}

bool HotkeyClient::isConnected() const
{
    return m_ready;
}

void HotkeyClient::setBindings(const QHash<QString, QString> &bindings)
{
    m_bindings = bindings;

    m_byCode.clear();
    for (auto it = m_bindings.constBegin(); it != m_bindings.constEnd(); ++it) {
        int code = 0;
        int mods = 0;
        if (!parseCombo(it.value(), &code, &mods)) {
            continue;
        }
        m_byCode[code].append({mods, it.key()});
    }

    sendWatchList();
}

void HotkeyClient::sendWatchList()
{
    if (!m_ready) {
        return;
    }

    QStringList codes;
    codes.reserve(m_byCode.size());
    for (auto it = m_byCode.constBegin(); it != m_byCode.constEnd(); ++it) {
        codes << QString::number(it.key());
    }

    const QString line = QStringLiteral("WATCH ") + codes.join(QLatin1Char(' '))
                       + QLatin1Char('\n');
    m_socket->write(line.toUtf8());
}

void HotkeyClient::setNumpadNeedsNumLock(bool required)
{
    m_numpadNeedsNumLock = required;
}

void HotkeyClient::learnKey()
{
    if (m_ready) {
        m_socket->write("LEARN\n");
    }
}

void HotkeyClient::cancelLearn()
{
    if (m_ready) {
        m_socket->write("CANCEL\n");
    }
}

void HotkeyClient::onReadyRead()
{
    while (m_socket->canReadLine()) {
        handleLine(QString::fromUtf8(m_socket->readLine()).trimmed());
    }
}

void HotkeyClient::handleLine(const QString &line)
{
    if (line.startsWith(QLatin1String("HELLO"))) {
        m_ready = true;
        m_retry->stop();
        // While the connection holds, its loss is reported by the socket
        // itself, and other people's files in /run are none of our business.
        if (!m_watcher.directories().isEmpty()) {
            m_watcher.removePaths(m_watcher.directories());
        }
        // The key list is sent again on every connection: the service may
        // have restarted and forgotten everything.
        sendWatchList();
        Q_EMIT connected();
        return;
    }

    if (line.startsWith(QLatin1String("DOWN"))) {
        const QStringList parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() < 3) {
            return;
        }
        const int code = parts.at(1).toInt();
        const int mods = parts.at(2).toInt();
        // The fourth field appeared in the second version of the
        // protocol; if the service is an old one, we take Num Lock to be
        // on.
        const bool numLock = parts.size() < 4 || parts.at(3).toInt() != 0;

        if (m_numpadNeedsNumLock && !numLock && isNumpadKey(code)) {
            return;
        }

        // A combination with a modifier has to beat the bare key: if one
        // action hangs on Num 0 and another on Ctrl+Num 0, then with Ctrl
        // held down the second is wanted. So we look for an exact match
        // first and only then for the variant without modifiers.
        const QList<Bound> &bound = m_byCode.value(code);
        for (const Bound &b : bound) {
            if (b.mods == mods) {
                Q_EMIT activated(b.actionId);
                return;
            }
        }
        for (const Bound &b : bound) {
            if (b.mods == ModNone) {
                Q_EMIT activated(b.actionId);
                return;
            }
        }
        return;
    }

    if (line.startsWith(QLatin1String("LEARNED"))) {
        const QStringList parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 3) {
            // Esc is the way out of the question, not an answer to it. The
            // service does not know that and reports it like any other key.
            constexpr int kEsc = 1;
            if (parts.at(1).toInt() == kEsc) {
                Q_EMIT learnTimedOut();
            } else {
                Q_EMIT keyLearned(parts.at(1).toInt(), parts.at(2).toInt());
            }
        }
        return;
    }

    if (line.startsWith(QLatin1String("TIMEOUT"))) {
        Q_EMIT learnTimedOut();
        return;
    }
}

void HotkeyClient::onSocketError()
{
    m_ready = false;

    // A missing socket is not an error but the ordinary "the service is
    // not installed". It must not be complained about: most people do not
    // need it anyway.
    if (m_socket->error() != QLocalSocket::ServerNotFoundError
        && m_socket->error() != QLocalSocket::ConnectionRefusedError) {
        Q_EMIT failed(m_socket->errorString());
    }
}

} // namespace sp
