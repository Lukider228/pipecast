#pragma once

#include <KSharedConfig>

#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>

namespace sp {

/// How many times louder the overdrive makes everything: the sounds and the
/// programs on the air alike.
inline constexpr float kBoost = 6.0f;

/// The application's settings. They live in ~/.config/pipecastrc and are
/// written straight away, so that a crash or a killed process does not eat
/// a volume that was just set.
class Settings : public QObject {
    Q_OBJECT

public:
    explicit Settings(QObject *parent = nullptr);
    ~Settings() override;

    QString soundFolder() const;
    /// Whether somebody has chosen it, as opposed to it being the usual one.
    bool    hasSoundFolder() const;
    void setSoundFolder(const QString &path);

    /// The volume of what the person on the other end hears (0.0…2.0).
    float micVolume() const;
    void setMicVolume(float value);

    /// The volume of what you hear yourself (0.0…2.0).
    float monitorVolume() const;
    void setMonitorVolume(float value);

    /// Whether the sliders are linked. Yes by default — so that your own
    /// volume tells you how loud the sound goes out to the other end. The
    /// link can be broken when you want to quieten things for yourself
    /// without touching the air.
    bool volumesLinked() const;
    void setVolumesLinked(bool linked);

    /// How much memory is given over to decoded sounds that nobody needs at the
    /// moment, in megabytes. See DecodeManager.
    int memoryBudgetMb() const;
    void setMemoryBudgetMb(int mb);

    /// Whether to play the sound into your own headphones (independently
    /// of the microphone).
    bool monitorEnabled() const;
    void setMonitorEnabled(bool enabled);

    /// Whether to stop the previous sound when a new one starts.
    bool singleSoundMode() const;
    void setSingleSoundMode(bool enabled);

    /// The category tab that was open last time. An empty string means
    /// "All". No entry at all means "nothing has been chosen yet" — then
    /// the main folder opens rather than "All".
    QString lastCategory() const;
    bool hasLastCategory() const;
    void setLastCategory(const QString &category);

    /// The order of the category tabs, arranged by hand.
    QStringList categoryOrder() const;
    void setCategoryOrder(const QStringList &order);

    /// The window's size and position, so it opens where it was closed.
    QByteArray windowGeometry() const;
    void setWindowGeometry(const QByteArray &geometry);

    /// The broadcast level in percent. Ours, not the system's: PipeWire
    /// applies an application's volume at the sink's input, while we take
    /// the signal from the output — that is, before the control. "The same
    /// as in the speakers" cannot be reproduced that way, so the level is
    /// set here.
    int broadcastLevel() const;
    void setBroadcastLevel(int percent);

    /// The speech synthesis rate in words per minute. espeak's default is
    /// 175, and in Russian that is an unintelligible gabble.
    int speechRate() const;
    void setSpeechRate(int wordsPerMinute);

    /// The chosen synthesis voice.
    QString speechVoice() const;
    void setSpeechVoice(const QString &id);

    /// The phrases spoken most recently. They are there so you can repeat
    /// them with the up arrow, as in a command line.
    QStringList speechHistory() const;
    void setSpeechHistory(const QStringList &phrases);

    /// The applications allowed on the relay's air.
    ///
    /// Allowed, note, not forbidden. A new program does not reach the air
    /// until it is switched on by hand: a list of forbidden ones would
    /// mean that any freshly started application begins broadcasting
    /// without its owner's knowledge — and through the microphone that
    /// goes out to whoever is listening.
    QStringList broadcastAllowed() const;
    void setBroadcastAllowed(const QStringList &apps);

    /// The outrageous-volume mode. Deliberately not kept between runs:
    /// people forget it is on and find out mid-conversation.
    bool nuclearMode() const { return m_nuclear; }
    void setNuclearMode(bool on) { m_nuclear = on; }

    /// Do not let numeric keypad keys fire while Num Lock is off. People
    /// steer with the numpad in games, and Num Lock is off there — without
    /// this, every movement would fire a sound.
    ///
    /// OFF by default, and that is a deliberate choice. The state is read
    /// from the keyboard's LED, and the LED can disagree with the layout:
    /// on Wayland the compositor decides between digits and arrows while
    /// the light lives a life of its own. When they disagree, the keys go
    /// silent for no visible reason — the worst kind of breakage. Better
    /// that whoever needs it switches it on.
    bool numpadNeedsNumLock() const;
    void setNumpadNeedsNumLock(bool required);

    /// The preview volume in the catalog, 0…150 %. Separate from the
    /// rest: there sounds are listened to in passing and one after
    /// another, and meme recordings are mastered to the limit and hit the
    /// ears by default.
    int catalogVolume() const;
    void setCatalogVolume(int percent);

    /// How the sounds are shown: "tiles", or "rows" across the whole width.
    /// An unknown value means tiles.
    QString soundView() const;
    void setSoundView(const QString &view);

    /// The theme, an id from Theme::looks(). An unknown value silently means
    /// the first one.
    QString theme() const;
    void setTheme(const QString &id);
    /// An accent of one's own, "#rrggbb"; empty means the theme's.
    QString accent() const;
    void setAccent(const QString &color);
    /// The colour of the program's icon; empty means like the accent.
    QString iconColour() const;
    void setIconColour(const QString &color);

    /// Whether a sound that has just arrived is brought to the loudness of its
    /// neighbours. Recordings from the net differ by 20 dB and more, and
    /// turning each one down by hand was what adding a sound mostly consisted
    /// of.
    bool levelNewSounds() const;
    void setLevelNewSounds(bool on);

    /// The colour of every category, as a number of a hue. Remembered: a
    /// category is recognised by it, and a colour worked out from its place in
    /// the list would jump at every rearrangement.
    QHash<QString, int> categoryHues() const;
    void setCategoryHues(const QHash<QString, int> &hues);

    /// Whether closing the window leaves the program in the tray, with the
    /// keys and the relay working.
    bool keepInTray() const;
    void setKeepInTray(bool keep);

    /// Whether the person has been told, once, that closing the window does
    /// not end the program.
    bool trayNoticeShown() const;
    void setTrayNoticeShown(bool shown);

    /// Whether the first steps have been gone through, or put aside. Those who had
    /// the program before there were any count as having done so.
    bool isWelcomed() const;
    void setWelcomed(bool done);

    /// The interface language: "en", "ru", or an empty string for "as in
    /// the system". Empty by default: the program should open in the
    /// system's language rather than ask about it on first start.
    QString language() const;
    void setLanguage(const QString &code);

    /// Action → combination, for example "stop-all" → "82",
    /// "play-selected" → "ctrl+82". The format is parsed by parseCombo()
    /// from input/KeyNames.h.
    QHash<QString, QString> hotkeyBindings() const;
    void setHotkeyBindings(const QHash<QString, QString> &bindings);

    /// Give a key to an action; an empty combination takes the key away.
    /// Returns the action that had this key before, if any: one key does one
    /// thing, otherwise a press would do two at once with nothing to tell why.
    QString bindKey(const QString &actionId, const QString &combo);

Q_SIGNALS:
    void hotkeysChanged();
    void volumesChanged();
    void soundFolderChanged();

private:
    /// Have the changes written to the disk, once, a moment after the last of
    /// them.
    ///
    /// A write waits for the disk: 44 ms in the middle, 122 at worst, measured,
    /// and the whole interface waits with it. A volume slider used to make a
    /// hundred of them on its way across, and opening a category stumbled over
    /// one just as its tiles began to move.
    void store();
    void storeNow();

    KSharedConfig::Ptr m_config;
    QTimer             m_storeTimer;
    bool               m_nuclear = false;
    bool m_newcomer = false; ///< there were no settings when the program started
};

} // namespace sp
