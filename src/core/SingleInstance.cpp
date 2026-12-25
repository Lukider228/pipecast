#include "core/SingleInstance.h"

#include <QLocalServer>
#include <QLocalSocket>

namespace sp {
namespace {

constexpr int kTimeoutMs = 1000;

/// Wayland does not let a program put itself in front. The right to do so is
/// a token given to whoever was clicked — here that is the second copy, and
/// the window belongs to the first. So the token travels with the request.
constexpr const char *kTokenVariable = "XDG_ACTIVATION_TOKEN";

} // namespace

SingleInstance::SingleInstance(QObject *parent)
    : QObject(parent)
    , m_server(new QLocalServer(this))
{
    m_server->setSocketOptions(QLocalServer::UserAccessOption);

    connect(m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *socket = m_server->nextPendingConnection()) {
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
                if (!socket->canReadLine()) {
                    return;
                }
                const QByteArray token = socket->readLine().trimmed().mid(4).trimmed();
                if (!token.isEmpty()) {
                    // Qt picks it up from here on the next activateWindow().
                    qputenv(kTokenVariable, token);
                }
                socket->write("OK\n");
                socket->flush();
                Q_EMIT showRequested();
            });
        }
    });
}

void SingleInstance::listen(const QString &socketPath)
{
    QLocalServer::removeServer(socketPath);
    m_server->listen(socketPath);
}

bool SingleInstance::askToShow(const QString &socketPath)
{
    QLocalSocket socket;
    socket.connectToServer(socketPath);
    if (!socket.waitForConnected(kTimeoutMs)) {
        return false;
    }
    socket.write("SHOW " + qgetenv(kTokenVariable) + '\n');
    return socket.waitForReadyRead(kTimeoutMs) && socket.readAll().startsWith("OK");
}

} // namespace sp
