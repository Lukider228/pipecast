#pragma once

#include <QObject>
#include <QString>

class QLocalServer;

namespace sp {

/// How a second start finds the copy that is already running.
///
/// The window may be hidden in the tray. Someone who starts the program from
/// the menu then wants their window, and "Pipecast is already running" was an
/// answer to a question nobody had asked.
class SingleInstance : public QObject {
    Q_OBJECT

public:
    explicit SingleInstance(QObject *parent = nullptr);

    /// For the copy that holds the lock. Whatever is left of a crashed
    /// predecessor's socket is removed: the lock says it is dead.
    void listen(const QString &socketPath);

    /// For the second copy: ask the first one to show its window. False if
    /// nobody answered — the caller has to explain the refusal itself then.
    static bool askToShow(const QString &socketPath);

Q_SIGNALS:
    void showRequested();

private:
    QLocalServer *m_server = nullptr;
};

} // namespace sp
