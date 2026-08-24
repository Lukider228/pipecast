#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

class QTimer;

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
/// The bus volume follows the system one, so the other end hears exactly
/// what you hear: turn it down to 40 % and they get 40 %.
class BroadcastRouter : public QObject {
    Q_OBJECT

public:
    explicit BroadcastRouter(Settings *settings, QObject *parent = nullptr);
    ~BroadcastRouter() override;

    bool isEnabled() const { return m_enabled; }
    void setEnabled(bool on);

    /// Whether the user is looking at the relay page.
    ///
    /// The polling rate of the graph used to depend on this. There is no
    /// polling any more — the graph reports changes itself — so the method
    /// only remains in order to refresh the list when the page is
    /// opened.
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

    void setAllowed(const QString &key, bool allowed);
    bool isAllowed(const QString &key) const;

Q_SIGNALS:
    void appsChanged();
    /// The PipeWire graph has changed. Passed outwards so that everything
    /// else depending on the state of the audio system does not start
    /// polling of its own: there is one live mirror of the graph in the
    /// application.
    void graphChanged();
    /// The current signal peak on the air, 0…1. Arrives several times a
    /// second.
    void levelChanged(float peak);
    void enabledChanged(bool on);
    void failed(const QString &reason);

private:
    /// Rebuild the list of applications and the links from the current
    /// state of the graph. Called not on a timer, but when PipeWire has
    /// reported a change.
    void rebuild();

    /// Our own nodes, which must not be let on the air: otherwise the
    /// soundboard's sounds would double up and the voice would go round in
    /// a loop.
    static bool isOwnNode(const QString &nodeName, const QString &appName);

    Settings       *m_settings = nullptr;
    PipeWireGraph  *m_graph = nullptr;
    /// The node the broadcast passes through. Not a system device — which
    /// is exactly why it is absent from the list of headphones.
    BroadcastMixer *m_mixer = nullptr;
    /// Refreshing the level meter. The only timer in the relay, and it
    /// lives ONLY while the broadcast is running. The level is a
    /// continuous quantity and cannot be subscribed to: it changes every
    /// quantum of audio, and the only question is how often to show it to
    /// the eye.
    QTimer         *m_meterTick = nullptr;
    bool            m_watching = false;

    bool m_enabled = false;

    QSet<QString>       m_allowed;
    QHash<QString, AudioApp> m_apps;
};

} // namespace sp
