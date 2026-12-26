#pragma once

#include "audio/MicListener.h"
#include "ui/Icons.h"

#include <QElapsedTimer>
#include <QList>
#include <QPoint>
#include <QString>
#include <QWidget>

#include <functional>
#include <optional>

class QBoxLayout;
class QLayout;

namespace sp {

class Button;
class Choice;
class Equalizer;
class HotkeyClient;
class KeyService;
class PageStack;
class SettingRow;
class Settings;
class VirtualMic;
class VoiceWay;

/// The first minute with the program: its look, the microphone, the keys and the
/// first sounds, one thing at a time and any of them to be passed over.
///
/// Nothing here is a picture of how things ought to be. The way of the voice is
/// the way as it is, whoever is shown listening has really chosen our microphone,
/// the lamps light up at the very voice the others get, and the key goes down when
/// it is pressed. What is in its place already is said to be.
class Welcome : public QWidget {
    Q_OBJECT

public:
    enum Step { Appearance, Microphone, Keys, Sounds };

    Welcome(Settings *settings, VirtualMic *mic, HotkeyClient *hotkeys, KeyService *service, QWidget *over);
    ~Welcome() override;

    Step step() const { return m_step; }
    void go(int step);
    /// There are more of them, or fewer: what is to be pressed may have changed.
    void refreshSounds();
    /// The row at the foot; what floats above it has to know.
    static constexpr int kFoot = 72;

    /// How many sounds there are already.
    std::function<int()> soundCount;

Q_SIGNALS:
    void themeChosen(const QString &id, const QPoint &from);
    void keyRequested(const QString &action, const QString &name);
    void catalogWanted();
    void filesWanted();
    void folderWanted();
    /// `whole`: gone through to the end and not put aside.
    void finished(bool whole);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    bool focusNextPrevChild(bool next) override;

private:
    class Dot;
    class KeyWay;
    class Door;

    /// A step: what it is about, and underneath what there is to do.
    QWidget *sheet(std::optional<Icon> sign, const QString &title, const QString &about,
                   const QList<QWidget *> &rows);
    QWidget *microphoneSheet();
    QWidget *keySheet();
    QWidget *soundSheet();
    void arrange();
    void next();
    /// One button at a time says "press me", and Enter presses it.
    void point();

    void refreshSources();
    void refreshMicrophone();
    void refreshKeys();
    void refresh();
    void chooseSource();
    /// Listen to the microphone while it is being looked at, and only then.
    void listen();
    /// A run of light through the lamps: something has come right.
    void flourish();
    void feedLamps();
    bool isLit() const;

    Settings     *m_settings;
    VirtualMic   *m_mic;
    HotkeyClient *m_hotkeys;
    KeyService   *m_service;

    Step             m_step = Appearance;
    PageStack       *m_pages = nullptr;
    QList<QWidget *> m_sheets;
    QList<QLayout *> m_columns; ///< what is on them
    QList<Dot *>     m_dots;
    Button          *m_skip = nullptr;
    Button          *m_next = nullptr;
    Button          *m_pressMe = nullptr;
    Equalizer       *m_lamps = nullptr;

    VoiceWay   *m_way = nullptr;
    Choice     *m_source = nullptr;
    SettingRow *m_sourceRow = nullptr;
    SettingRow *m_micRow = nullptr;
    Button     *m_micButton = nullptr;
    QString     m_micTrouble;
    bool        m_micAsked = false; ///< it is being put in place at our request
    /// Since another source has been chosen; the voice follows a moment later.
    QElapsedTimer m_voiceAsked;
    bool        m_wasHeard = false;
    MicListener m_ears;

    KeyWay     *m_keyWay = nullptr;
    SettingRow *m_keyRow = nullptr;
    Button     *m_keyButton = nullptr;
    bool        m_keyTried = false;
    /// Since the service has been put in place; it answers a moment later.
    QElapsedTimer m_served;

    QBoxLayout   *m_doorRow = nullptr;
    QList<Door *> m_doors;

    QElapsedTimer m_run; ///< since the last run of light began
};

} // namespace sp
