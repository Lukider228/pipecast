#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

#include <array>
#include <cstdint>


namespace sp {

class BroadcastMixer;
class PipeWireGraph;
class Settings;

/// One sounding application in the relay's list.
struct AudioApp {
    QString key;      ///< the stable key (application name) — exclusions go by it
    QString label;    ///< what to show a human
    int     streams = 0;
    /// Whether this application is allowed on the air. Not by default.
    bool    allowed = false;
    bool    live = false; ///< actually connected to the air right now
    /// Heard already, together with a screen that is being shared. Switched on here
    /// as well, it would be heard twice.
    bool    shared = false;
};

/// The relay: sends the audio of applications into the virtual
/// microphone.
///
/// It works by splitting the streams rather than through the monitor of
/// the system output. That is fundamental: in the monitor everything is
/// already mixed, and Discord cannot be subtracted back out of it — the
/// people you are talking to would hear their own echo, and you would hear
/// your own voice from the EasyEffects self-monitoring.
///
///     Firefox ─┬→ speakers (as usual)
///              └→ pipecast_broadcast → pipecast_mic_sink → microphone
///     Discord ─X  (excluded — speakers only)
///
/// Nothing is on the air when the program starts, whatever was there before.
/// What was is remembered only to be brought back in one go, from the tray.
class BroadcastRouter : public QObject {
    Q_OBJECT

public:
    /// `graph` has to outlive this object.
    BroadcastRouter(Settings *settings, PipeWireGraph *graph, QObject *parent = nullptr);
    ~BroadcastRouter() override;

    bool isEnabled() const { return m_enabled; }
    void setEnabled(bool on);

    /// Whether the user is looking at the relay page.
    ///
    /// The level meter runs only while they are: with the window in the tray
    /// the relay may be on air for hours, and there is nobody to show it
    /// to.
    void setWatching(bool on);

    /// What is sounding right now, together with the state of the
    /// exclusions.
    QList<AudioApp> apps() const;

    /// The default broadcast level — chosen by ear, it matches what you
    /// hear yourself.
    static constexpr int kDefaultLevel = 100;

    /// The broadcast level in percent.
    int level() const;
    void setLevel(int percent);
    /// The overdrive: the programs as many times louder as the sounds.
    void setBoost(bool on);
    bool boost() const { return m_boost; }

    void setAllowed(const QString &key, bool allowed);
    bool isAllowed(const QString &key) const;

    /// Let the others hear this program, or stop it. That is the whole of it:
    /// the first program switches the relay on, the last one switches it off.
    ///
    /// There used to be two steps, choosing the programs and going on the air,
    /// and a program could be switched on and unheard at the same time. Nobody
    /// could tell from the page which of the two it was.
    void setOnAir(const QString &key, bool on);
    bool isOnAir(const QString &key) const { return m_enabled && m_allowed.contains(key); }
    /// The last samples the others have heard from the programs, for the
    /// equaliser. Silence while nothing is on the air.
    void lastHeard(float *out, int count) const;
    /// The level is a continuous quantity, and nobody can be told when it changes:
    /// it has to be looked at, with every frame it is drawn in, and only while
    /// there is something on the air and somebody looking.
    bool isMetering() const { return m_enabled && m_watching; }
    void step();
    /// The programs that are being heard, or would be if they made a sound.
    QStringList onAir() const;
    /// Whether there is anything to bring back by setEnabled(true).
    bool hasLast() const { return !m_allowed.isEmpty(); }

Q_SIGNALS:
    void appsChanged();
    /// The level is being looked at from now on: step() has to be called.
    void meteringStarted();
    /// How loud it is on the air, 0…1. One for every step().
    void levelChanged(float peak);
    void enabledChanged(bool on);
    void failed(const QString &reason);

private:
    /// Rebuild the list of applications and the links from the current
    /// state of the graph. Called not on a timer, but when PipeWire has
    /// reported a change.
    void rebuild();
    void updateMeter();

    /// Our own nodes, which must not be let on the air: otherwise the
    /// soundboard's sounds would double up and the voice would go round in
    /// a loop.
    static bool isOwnNode(const QString &nodeName, const QString &appName);
    /// Vesktop and its relatives share a screen with its sound by copying every
    /// program that sounds into a sink of their own. The copies look like programs
    /// too, called venmic-loopback-playback-265-295, and nobody knew what they were.
    static bool isCopyForAScreen(const QString &nodeName);

    Settings       *m_settings = nullptr;
    /// The one live mirror of the graph in the application, shared with
    /// VirtualMic. Not ours to delete.
    PipeWireGraph  *m_graph = nullptr;
    /// The node the broadcast passes through. Not a system device — which
    /// is exactly why it is absent from the list of headphones.
    BroadcastMixer *m_mixer = nullptr;
    /// What the last glances have found, and the loudest of them is the level. The
    /// sound comes in portions, twenty milliseconds long and at times eighty; a
    /// glance between two of them finds nothing at all, and shown as it was, a
    /// steady tone made the stripe in the slider flicker.
    struct Glance {
        float  level = 0;
        qint64 at = -1000;
    };
    std::array<Glance, 64> m_glances{};
    size_t          m_glance = 0;
    /// When the last new portion was seen, and which it was. After a while without
    /// one the sound system has stopped passing them on, and what lies in the
    /// mixer is old.
    uint32_t        m_heardAt = 0;
    qint64          m_portionAt = 0;
    QElapsedTimer   m_clock;
    bool            m_watching = false;

    void applyLevel();

    bool m_enabled = false;
    bool m_boost = false;

    QSet<QString>       m_allowed;
    QHash<QString, AudioApp> m_apps;
};

} // namespace sp
