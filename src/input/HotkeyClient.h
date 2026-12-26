#pragma once

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QString>

class QLocalSocket;
class QTimer;

namespace sp {

/// The link to pipecast-hotkeyd, the pass-through hotkey service.
///
/// The only source of global keys in Pipecast. The xdg portal used to live
/// alongside it, but the portal TAKES the key for itself — you could no
/// longer type with it, individual sounds could not be bound through it,
/// and everything depended on what had been set up in KDE. The service, by
/// contrast, only reports a press: it still reaches the focused window.
///
/// If the service is absent, the class silently stays switched off: the
/// application works as before, just without pass-through keys.
class HotkeyClient : public QObject {
    Q_OBJECT

public:
    explicit HotkeyClient(QObject *parent = nullptr);

    /// Whether the service is installed. Checked by the presence of the
    /// socket.
    static bool serviceInstalled();
    /// What to type to get the service, and to see why it is silent. It is
    /// brought by a package or by our own script, and called differently.
    static QString installCommand();
    /// Whether a package has brought the service. Then it only has to be switched on.
    static bool isPackaged();
    /// The installer that lies beside an installed copy, together with the service
    /// itself. Empty if there is none.
    static QString installScript();
    static QString statusCommand();

    /// The path to the socket — needed by the diagnostics in the settings.
    static QString socketPath();

    void start();
    void stop();
    bool isConnected() const;

    /// Assign actions to combinations. The key is an action id
    /// ("stop-all", "sound:/data/…"), the value is "ctrl+82".
    ///
    /// Only the key codes from this list are sent to the service:
    /// everything else you type, it never tells us about.
    void setBindings(const QHash<QString, QString> &bindings);

    /// Ask the service to report the next press — that is how the user
    /// assigns a key, simply by pressing it. The answer arrives as a
    /// keyLearned() signal, or after 10 seconds, or on Esc, as
    /// learnTimedOut().
    void learnKey();
    void cancelLearn();

    /// Whether to skip numeric keypad presses while Num Lock is off.
    ///
    /// People steer with the numpad in games — a helicopter in GTA, for
    /// instance — and Num Lock is switched off there. Without this, every
    /// movement would fire a sound.
    void setNumpadNeedsNumLock(bool required);

Q_SIGNALS:
    void connected();
    void disconnected();
    void failed(const QString &reason);

    /// An assigned action has fired.
    void activated(const QString &actionId);

    void keyLearned(int code, int mods);
    void learnTimedOut();

private Q_SLOTS:
    void onReadyRead();
    void onSocketError();

private:
    void sendWatchList();
    void handleLine(const QString &line);

    /// Ask the file system to report when the socket appears, and try to
    /// connect if it is there already.
    void awaitService();

    QLocalSocket *m_socket = nullptr;
    QTimer       *m_retry  = nullptr;
    /// Attempts left in the current burst, see kRetryMs.
    int           m_attemptsLeft = 0;
    /// Watches /run and /run/pipecast while there is no connection.
    QFileSystemWatcher m_watcher;

    /// Action → combination, as the user set it.
    QHash<QString, QString> m_bindings;
    /// Key code → a list of (modifiers, action). The same key with
    /// different modifiers means different actions.
    struct Bound {
        int     mods = 0;
        QString actionId;
    };
    QHash<int, QList<Bound>> m_byCode;

    bool m_ready = false;
    bool m_numpadNeedsNumLock = false;
};

} // namespace sp
