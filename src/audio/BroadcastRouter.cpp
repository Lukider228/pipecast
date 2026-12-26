#include "audio/BroadcastRouter.h"

#include "audio/BroadcastMixer.h"
#include "audio/PipeWireGraph.h"
#include "core/Settings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace sp {
namespace {

constexpr const char *kMicSink   = "pipecast_mic_sink";

} // namespace

BroadcastRouter::BroadcastRouter(Settings *settings, PipeWireGraph *graph, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_graph(graph)
{
    const QStringList saved = m_settings->broadcastAllowed();
    m_allowed = QSet<QString>(saved.begin(), saved.end());

    // The broadcast mixer. This is NOT a system device: a filter node
    // with no media.class does not appear in the list of headphones, which
    // is exactly why it was made to replace the old null-sink.
    m_mixer = new BroadcastMixer();

    // No timers. The graph itself reports when an application with audio
    // has appeared or gone, and only then do we do anything.
    connect(m_graph, &PipeWireGraph::changed, this, &BroadcastRouter::rebuild);
    rebuild();
}

void BroadcastRouter::setWatching(bool on)
{
    if (m_watching == on) {
        return;
    }
    m_watching = on;
    updateMeter();
    if (on) {
        // The list is already current — just hand it to the page.
        Q_EMIT appsChanged();
    }
}

void BroadcastRouter::updateMeter()
{
    m_mixer->setObserved(isMetering());
    if (isMetering()) {
        m_mixer->takePeak(); // whatever piled up while nobody was looking
        m_glances.fill({});
        m_clock.start();
        m_portionAt = 0;
        Q_EMIT meteringStarted();
    }
}

void BroadcastRouter::step()
{
    constexpr qint64 kPortion = 130; // the longest there is, and some more
    const qint64 now = m_clock.elapsed();
    m_glances[m_glance++ % m_glances.size()] = {m_mixer->takePeak(), now};
    if (const uint32_t at = m_mixer->heardSoFar(); at != m_heardAt) {
        m_heardAt = at;
        m_portionAt = now;
    }
    float level = 0;
    for (const Glance &glance : m_glances) {
        level = now - glance.at < kPortion ? std::max(level, glance.level) : level;
    }
    Q_EMIT levelChanged(level);
}

BroadcastRouter::~BroadcastRouter()
{
    if (m_enabled) {
        m_graph->unlinkAll();
    }
    delete m_mixer;
}

bool BroadcastRouter::isOwnNode(const QString &nodeName, const QString &appName)
{
    // Our own streams must not be let on the air:
    //  • pipecast-monitor  — the soundboard's sounds; they already go to
    //                        the microphone, and through the broadcast
    //                        they would arrive as a second copy;
    //  • pipecast_broadcast_out — the bus itself, which would be a loop.
    return nodeName.startsWith(QLatin1String("pipecast"))
        || appName.compare(QLatin1String("Pipecast"), Qt::CaseInsensitive) == 0;
}

bool BroadcastRouter::isCopyForAScreen(const QString &nodeName)
{
    return nodeName.startsWith(QLatin1String("venmic-loopback"));
}

// ---------------------------------------------------------------------------
// The bus
// ---------------------------------------------------------------------------

void BroadcastRouter::setEnabled(bool on)
{
    if (m_enabled == on) {
        return;
    }

    if (on) {
        QString error;
        if (!m_mixer->start(&error)) {
            Q_EMIT failed(error);
            return;
        }
        m_enabled = true;
        // The level is set unconditionally: it may not have changed since
        // last time, and a "has it changed" check would skip it.
        applyLevel();
        updateMeter();
        rebuild();
    } else {
        m_enabled = false;
        updateMeter();
        // We break the links ourselves: the node disappears right after,
        // but the order matters — first let other people's applications
        // go, then take ourselves away.
        m_graph->unlinkAll();
        m_mixer->stop();
        Q_EMIT levelChanged(0.0f);
        rebuild();
    }

    Q_EMIT enabledChanged(m_enabled);
}

void BroadcastRouter::lastHeard(float *out, int count) const
{
    if (m_enabled && m_clock.elapsed() - m_portionAt < 250) {
        m_mixer->lastHeard(out, count);
    } else {
        std::fill_n(out, count, 0.0f);
    }
}

// ---------------------------------------------------------------------------
// Volume
// ---------------------------------------------------------------------------

int BroadcastRouter::level() const
{
    return m_settings->broadcastLevel();
}

void BroadcastRouter::setLevel(int percent)
{
    m_settings->setBroadcastLevel(percent);
    applyLevel();
}

void BroadcastRouter::setBoost(bool on)
{
    m_boost = on;
    applyLevel();
    Q_EMIT appsChanged(); // the page says how loud they are
}

void BroadcastRouter::applyLevel()
{
    m_mixer->setLevel(m_settings->broadcastLevel(), m_boost ? kBoost : 1.0f);
}

// ---------------------------------------------------------------------------
// Rebuilding the links
// ---------------------------------------------------------------------------

void BroadcastRouter::rebuild()
{
    if (!m_graph || !m_graph->isRunning()) {
        return;
    }

    const quint32 busNode = m_graph->findNode(QLatin1String(BroadcastMixer::nodeName()));
    const quint32 micNode = m_graph->findNode(QLatin1String(kMicSink));

    const QList<quint32> busIn = busNode ? m_graph->inputPorts(busNode) : QList<quint32>();

    // The bus output into the microphone is a link like any other.
    if (m_enabled && busNode && micNode) {
        const QList<quint32> busOut = m_graph->outputPorts(busNode);
        const QList<quint32> micIn  = m_graph->inputPorts(micNode);

        for (int channel = 0; channel < busOut.size() && channel < micIn.size()
                              && channel < 2; ++channel) {
            m_graph->link(busOut.at(channel), micIn.at(channel));
        }
    }

    const bool routing = m_enabled && busIn.size() >= 2;

    // --- decide who is allowed on the air ----------------------------------
    const QHash<quint32, PipeWireGraph::Node> nodes = m_graph->nodes();

    QHash<QString, AudioApp> seen;

    for (auto it = nodes.constBegin(); it != nodes.constEnd(); ++it) {
        if (it->mediaClass != QLatin1String("Stream/Output/Audio")) {
            continue;
        }

        const QString app = it->appName.isEmpty() ? it->nodeName : it->appName;
        if (app.isEmpty() || isOwnNode(it->nodeName, app) || isCopyForAScreen(it->nodeName)) {
            continue;
        }

        AudioApp &entry = seen[app];
        entry.key = app;
        entry.label = app;
        entry.allowed = m_allowed.contains(app);
        entry.streams += 1;
        const QList<PipeWireGraph::Node> goesTo = m_graph->fedBy(it.key());
        entry.shared = entry.shared || std::any_of(goesTo.begin(), goesTo.end(), [](const PipeWireGraph::Node &node) {
            return isCopyForAScreen(node.nodeName);
        });

        if (!routing) {
            continue; // off the air we only show the list
        }

        const QList<quint32> ports = m_graph->outputPorts(it.key());

        for (int channel = 0; channel < ports.size() && channel < 2; ++channel) {
            const quint32 from = ports.at(channel);
            const quint32 to   = busIn.at(channel);
            const bool linked  = m_graph->isLinked(from, to);

            if (!entry.allowed && linked) {
                m_graph->unlink(from, to);
            } else if (entry.allowed && !linked) {
                m_graph->link(from, to);
                entry.live = true;
            } else if (linked) {
                entry.live = true;
            }
        }
    }

    // The signal is sent only when something has actually changed.
    // Comparing QHash::keys() is unreliable — the order is arbitrary, and
    // the list "changed" on every event, which rebuilt the interface under
    // the cursor and sent clicks to the wrong place.
    bool changed = seen.size() != m_apps.size();
    if (!changed) {
        for (auto it = seen.begin(); it != seen.end() && !changed; ++it) {
            const auto previous = m_apps.constFind(it.key());
            changed = previous == m_apps.constEnd()
                   || previous->live != it->live
                   || previous->allowed != it->allowed
                   || previous->streams != it->streams
                   || previous->shared != it->shared;
        }
    }

    m_apps = seen;
    if (changed) {
        Q_EMIT appsChanged();
    }
}

// ---------------------------------------------------------------------------

QStringList BroadcastRouter::onAir() const
{
    QStringList keys;
    if (m_enabled) {
        keys = QStringList(m_allowed.begin(), m_allowed.end());
        keys.sort(Qt::CaseInsensitive);
    }
    return keys;
}

void BroadcastRouter::setOnAir(const QString &key, bool on)
{
    if (on == isOnAir(key)) {
        return;
    }
    if (on) {
        if (!m_enabled) {
            // One program has been asked for. Those of last time are not
            // brought back along with it.
            m_allowed.clear();
        }
        setAllowed(key, true);
        setEnabled(true);
    } else if (m_allowed.size() == 1) {
        setEnabled(false); // and it stays the one to bring back
    } else {
        setAllowed(key, false);
    }
    Q_EMIT appsChanged(); // also after a refusal: the switch has moved already
}

QList<AudioApp> BroadcastRouter::apps() const
{
    QList<AudioApp> result = m_apps.values();
    // One that is on the air and has just fallen silent stays in the list. A
    // video that is paused takes its stream away, and with it would go the
    // only switch by which its owner could stop it from being heard.
    for (const QString &key : onAir()) {
        if (!m_apps.contains(key)) {
            AudioApp silent;
            silent.key = key;
            silent.label = key;
            silent.allowed = true;
            result.append(silent);
        }
    }
    std::sort(result.begin(), result.end(), [](const AudioApp &a, const AudioApp &b) {
        return a.label.localeAwareCompare(b.label) < 0;
    });
    return result;
}

bool BroadcastRouter::isAllowed(const QString &key) const
{
    return m_allowed.contains(key);
}

void BroadcastRouter::setAllowed(const QString &key, bool allowed)
{
    if (allowed) {
        m_allowed.insert(key);
    } else {
        m_allowed.remove(key);
    }

    m_settings->setBroadcastAllowed(QStringList(m_allowed.begin(), m_allowed.end()));

    // The state is changed immediately so the switch answers at once,
    // while rebuilding the links is left to the next turn of the event
    // loop — otherwise the window froze at the very moment of the press.
    if (auto it = m_apps.find(key); it != m_apps.end()) {
        it->allowed = allowed;
        if (!allowed) {
            it->live = false;
        }
    }
    Q_EMIT appsChanged();

    if (m_enabled) {
        // Rebuilding is left to the next turn of the event loop:
        // otherwise the window froze at the very moment the switch was
        // pressed.
        QTimer::singleShot(0, this, &BroadcastRouter::rebuild);
    }
}

} // namespace sp
