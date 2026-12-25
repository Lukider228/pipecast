#pragma once

#include <QObject>

class QAction;
class QMenu;
class QSystemTrayIcon;

namespace sp {

/// The icon in the tray: how to get back to a closed window, and what is worth
/// reaching without one.
///
/// It knows nothing about the rest of the program and only reports what was
/// asked for.
class TrayIcon : public QObject {
    Q_OBJECT

public:
    explicit TrayIcon(QObject *parent = nullptr);
    ~TrayIcon() override;

    /// Whether the desktop has a tray at all. Where it has none, a window
    /// closed "into the tray" could never be found again.
    static bool isAvailable();

    /// Show that system audio is going into the microphone.
    ///
    /// Not decoration. With the window closed this is the only sign of it,
    /// and broadcasting without knowing is the worst thing the program can do
    /// to its owner.
    void setOnAir(bool on);

    void showNotice(const QString &title, const QString &text);

Q_SIGNALS:
    /// A left click.
    void toggleRequested();
    void openRequested();
    void stopRequested();
    void relayRequested(bool on);
    void catalogRequested();
    void settingsRequested();
    void updateCheckRequested();
    void quitRequested();

private:
    QSystemTrayIcon *m_icon = nullptr;
    QMenu           *m_menu = nullptr;
    QAction         *m_relay = nullptr;
};

} // namespace sp
