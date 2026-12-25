#pragma once

#include <QColor>
#include <QHash>
#include <QList>
#include <QWidget>

#include <functional>

class QLabel;
class QVBoxLayout;

namespace sp {

class Button;
class Choice;
class ColourRow;
class HotkeyClient;
class KeyButton;
class Label;
class LookPreview;
class NavButton;
class PageStack;
class Settings;
class SettingRow;
class Segmented;
class Switch;
class VirtualMic;
class VoiceWay;

/// Everything that is set once and left alone.
///
/// The whole window over: the sections in a column at the left, the open one
/// beside them, a cross in the corner that closes it, and so does Esc. The way
/// it is done in Discord, asked for by name: the previous version was five tabs
/// in a page among the others, and looked like one more page.
///
/// Every line is made alike: what it is, a word about it underneath, the one
/// control that sets it at the right. The bar with the sound stays below, for
/// one has to hear what has changed.
class SettingsPage : public QWidget {
    Q_OBJECT

public:
    SettingsPage(Settings *settings, VirtualMic *mic, HotkeyClient *hotkeys,
                 QWidget *parent = nullptr);

    /// The page has been opened: look at what may have changed meanwhile.
    void refresh();
    /// Whether it is waiting for a key; then the key is not for anyone else.
    bool isWaitingForKey() const { return !m_waiting.isEmpty(); }
    /// Give up asking for a key.
    void stopWaiting();
    void setCheckingForUpdates(bool on);
    /// Open at the microphone: that is where the red banner leads.
    void showMicrophone() { openSection(1); }
    enum { Sounds, Microphone, Keys, Looks, Program };
    void openSection(int index);
    /// The overall volume. It stands at the foot of the sidebar, and the
    /// settings cover the sidebar. Null: it is wanted elsewhere again.
    void setFoot(QWidget *foot);

    /// What to call the sound with this path. Null if there is none.
    std::function<QString(const QString &path)> soundName;

Q_SIGNALS:
    void folderChanged(const QString &path);
    void openFolderRequested();
    void closeRequested();
    void themeChosen(const QString &id);
    /// An invalid colour is the one of the theme. `finished`: not being dragged
    /// about any more.
    void accentChosen(const QColor &colour, bool finished);
    /// An invalid colour is the same as the accent.
    void iconColourChosen(const QColor &colour, bool finished);
    void soundViewChanged(const QString &view);
    void microphoneChanged();
    void updateCheckRequested();
    void message(const QString &text);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void arrange();
    QWidget *soundsPage();
    QWidget *microphonePage();
    QWidget *keysPage();
    QWidget *lookPage();
    QWidget *programPage();

    void refreshMicrophone();
    void refreshSources();
    void refreshKeys();
    void waitForKey(const QString &actionId, KeyButton *button);
    void repair();
    void changeSource();

    Settings     *m_settings = nullptr;
    VirtualMic   *m_mic = nullptr;
    HotkeyClient *m_hotkeys = nullptr;

    QWidget            *m_nav = nullptr;
    QVBoxLayout        *m_navLayout = nullptr;
    QList<NavButton *>  m_sections;
    /// Stands in for the column when the window is too narrow for both.
    Choice             *m_sectionChoice = nullptr;
    Label              *m_title = nullptr;
    QWidget            *m_close = nullptr;
    PageStack          *m_pages = nullptr;
    QList<QWidget *>    m_sheets;
    QWidget            *m_foot = nullptr;
    int                 m_edge = 0; ///< where the column of sections ends
    LookPreview        *m_preview = nullptr;

    SettingRow *m_folder = nullptr;
    Segmented  *m_mode = nullptr;

    VoiceWay   *m_way = nullptr;
    Choice     *m_source = nullptr;
    SettingRow *m_sourceRow = nullptr;
    QWidget    *m_confirm = nullptr;
    SettingRow *m_broken = nullptr;

    SettingRow  *m_service = nullptr;
    QWidget     *m_keyArea = nullptr;
    QHash<QString, KeyButton *> m_actionKeys;
    QHash<QString, Button *>    m_actionClear;
    QVBoxLayout *m_soundKeys = nullptr;
    QLabel      *m_noSoundKeys = nullptr;
    Switch      *m_numLock = nullptr;
    QString      m_waiting;
    KeyButton   *m_waitingButton = nullptr;

    Button *m_updates = nullptr;
};

} // namespace sp
