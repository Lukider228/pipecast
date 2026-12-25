#pragma once

#include <KSharedConfig>

#include <QHash>
#include <QObject>
#include <QString>

namespace sp {

/// The application's settings. They live in ~/.config/pipecastrc and are
/// written straight away, so that a crash or a killed process does not eat
/// a volume that was just set.
class Settings : public QObject {
    Q_OBJECT

public:
    explicit Settings(QObject *parent = nullptr);

    QString soundFolder() const;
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

    /// How much memory is given over to decoded sounds, in megabytes.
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

    /// Whether the speech bar was open. Opening it again at every start
    /// is an extra move for someone who uses it all the time.
    bool speechBarOpen() const;
    void setSpeechBarOpen(bool open);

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

    /// The tile style: "rows" is full-width rows, "squares" is squares
    /// with pictures. An unknown value falls back to rows.
    QString tileStyle() const;
    void setTileStyle(const QString &style);

    /// The colour scheme, an id from Theme::schemes(). An unknown value
    /// silently returns to the default.
    QString colorScheme() const;
    void setColorScheme(const QString &id);

    /// Whether closing the window leaves the program in the tray, with the
    /// keys and the relay working.
    bool keepInTray() const;
    void setKeepInTray(bool keep);

    /// Whether the person has been told, once, that closing the window does
    /// not end the program.
    bool trayNoticeShown() const;
    void setTrayNoticeShown(bool shown);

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

Q_SIGNALS:
    void volumesChanged();
    void soundFolderChanged();

private:
    KSharedConfig::Ptr m_config;
    bool               m_nuclear = false;
};

} // namespace sp
