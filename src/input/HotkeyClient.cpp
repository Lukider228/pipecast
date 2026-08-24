#include "input/HotkeyClient.h"

#include "input/KeyNames.h"

#include <QFileInfo>
#include <QLocalSocket>
#include <QTimer>

namespace sp {

namespace {
/// The service restarts by itself, and the socket disappears for a second
/// while it does. We wait quietly and reconnect instead of complaining.
constexpr int kRetryMs = 3000;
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
        m_retry->start();
    });
    connect(m_retry, &QTimer::timeout, this, [this] {
        if (m_socket->state() == QLocalSocket::UnconnectedState) {
            m_socket->connectToServer(socketPath());
        }
    });
}

QString HotkeyClient::socketPath()
{
    return QStringLiteral("/run/pipecast/hotkeyd.sock");
}

bool HotkeyClient::serviceInstalled()
{
    return QFileInfo::exists(socketPath());
}

void HotkeyClient::start()
{
    if (m_socket->state() != QLocalSocket::UnconnectedState) {
        return;
    }
    m_socket->connectToServer(socketPath());
    m_retry->start();
}

void HotkeyClient::stop()
{
    m_retry->stop();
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
            Q_EMIT keyLearned(parts.at(1).toInt(), parts.at(2).toInt());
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

    m_retry->start();
}

} // namespace sp
