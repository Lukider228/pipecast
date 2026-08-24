#pragma once

#include <QWidget>
#include <QHash>
#include <QString>

class QCheckBox;
class QLabel;
class QPushButton;

namespace sp {

class HotkeyClient;
class Settings;

/// Everything about keys in one place: a list of what already works, and
/// the assignment of global keys.
///
/// A page, not a window. The settings used to open it as a separate dialog
/// on top of themselves, and changing a single key meant closing two
/// windows in a row. Now it lives as a section inside the settings.
///
/// Global keys used to be assigned in KDE's System Settings, and that
/// solved the task badly: the compositor TAKES the key for itself, so a
/// "stop all sounds" bound to Num 0 took the zero away from the whole
/// system. Here the same thing is done through pipecast-hotkeyd — it only
/// reports the press, and the key carries on typing.
class ShortcutsPage : public QWidget {
    Q_OBJECT

public:
    ShortcutsPage(Settings *settings, HotkeyClient *hotkeys, QWidget *parent = nullptr);

    /// Ask for a key by having it pressed. Returns "ctrl+82", or an empty
    /// string if the user changed their mind or the service is silent. It
    /// lives here rather than in MainWindow because a key is asked for
    /// from two places: this panel and the tile menu.
    static QString captureKey(HotkeyClient *hotkeys, QWidget *parent);

    /// Bind a key to one particular sound. Shows the capture dialog and
    /// saves the result. Returns true if the bindings changed.
    static bool assignToSound(Settings *settings, HotkeyClient *hotkeys,
                              const QString &soundPath, const QString &title,
                              QWidget *parent);

Q_SIGNALS:
    /// The bindings changed — they have to be reread and sent to the
    /// service.
    void bindingsChanged();

private:
    struct Row {
        QString      actionId;
        QPushButton *button = nullptr;
        QPushButton *clear  = nullptr;
    };

    QWidget *buildCheatSheet();
    QWidget *buildBindings();
    QWidget *buildSoundBindings();
    void     refreshSoundList();

    void startLearning(int rowIndex);
    void stopLearning();
    void applyBinding(int rowIndex, const QString &combo);
    void refreshRow(int rowIndex);
    void refreshStatus();
    void setControlsEnabled(bool enabled);

    Settings     *m_settings = nullptr;
    HotkeyClient *m_hotkeys  = nullptr;

    QCheckBox   *m_numLockBox  = nullptr;
    QLabel      *m_status      = nullptr;
    QLabel      *m_installHint = nullptr;
    QWidget     *m_bindingArea = nullptr;
    QWidget     *m_soundGroup  = nullptr;
    QWidget     *m_soundList   = nullptr;
    QLabel      *m_soundEmpty  = nullptr;

    QList<Row>              m_rows;
    QHash<QString, QString> m_bindings;
    int                     m_learningRow = -1;
};

} // namespace sp
