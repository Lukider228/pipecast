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

BroadcastRouter::BroadcastRouter(Settings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    const QStringList saved = m_settings->broadcastAllowed();
    m_allowed = QSet<QString>(saved.begin(), saved.end());

    // Смеситель эфира. Это НЕ системное устройство: узел-фильтр без
    // media.class в списке наушников не появляется, ради чего он и
    // заведён вместо прежнего null-sink.
    m_mixer = new BroadcastMixer();

    // Показометр. Единственный таймер здесь, и он заводится только на
    // время эфира: уровень — величина непрерывная, подписаться на неё
    // нельзя, вопрос лишь в частоте показа.
    m_meterTick = new QTimer(this);
    m_meterTick->setInterval(60);
    connect(m_meterTick, &QTimer::timeout, this, [this] {
        Q_EMIT levelChanged(m_mixer->takePeak());
    });

    // Никаких таймеров. Граф сам сообщает, когда появилось или пропало
    // приложение со звуком, и только тогда мы что-то делаем.
    m_graph = new PipeWireGraph(this);
    connect(m_graph, &PipeWireGraph::changed, this, &BroadcastRouter::rebuild);
    connect(m_graph, &PipeWireGraph::changed, this, &BroadcastRouter::graphChanged);

    QString error;
    if (!m_graph->start(&error)) {
        Q_EMIT failed(error);
    }
}

void BroadcastRouter::setWatching(bool on)
{
    if (m_watching == on) {
        return;
    }
    m_watching = on;
    if (on) {
        // Список уже актуален — просто отдаём его странице.
        Q_EMIT appsChanged();
    }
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
    // Наши собственные потоки в эфир пускать нельзя:
    //  • pipecast-monitor  — звуки саундпада, они и так идут в микрофон,
    //                        а через эфир пришли бы вторым экземпляром;
    //  • pipecast_broadcast_out — сама шина, это была бы петля.
    return nodeName.startsWith(QLatin1String("pipecast"))
        || appName.compare(QLatin1String("Pipecast"), Qt::CaseInsensitive) == 0;
}

// ---------------------------------------------------------------------------
// Шина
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
        // Уровень ставим безусловно: он мог не меняться с прошлого раза,
        // и проверка «изменилось ли» пропустила бы его.
        m_mixer->setLevel(m_settings->broadcastLevel());
        m_meterTick->start();
        rebuild();
    } else {
        m_enabled = false;
        m_meterTick->stop();
        // Связи рвём сами: узел исчезнет следом, но порядок важен —
        // сперва отпускаем чужие приложения, потом убираем себя.
        m_graph->unlinkAll();
        m_mixer->stop();
        Q_EMIT levelChanged(0.0f);
        rebuild();
    }

    Q_EMIT enabledChanged(m_enabled);
}

// ---------------------------------------------------------------------------
// Громкость
// ---------------------------------------------------------------------------

int BroadcastRouter::level() const
{
    return m_settings->broadcastLevel();
}

void BroadcastRouter::setLevel(int percent)
{
    m_settings->setBroadcastLevel(percent);
    if (m_enabled) {
        m_mixer->setLevel(percent);
    }
}

// ---------------------------------------------------------------------------
// Пересборка связей
// ---------------------------------------------------------------------------

void BroadcastRouter::rebuild()
{
    if (!m_graph || !m_graph->isRunning()) {
        return;
    }

    const quint32 busNode = m_graph->findNode(QLatin1String(BroadcastMixer::nodeName()));
    const quint32 micNode = m_graph->findNode(QLatin1String(kMicSink));

    const QList<quint32> busIn = busNode ? m_graph->inputPorts(busNode) : QList<quint32>();

    // Выход шины в микрофон — такая же связь, как и все остальные.
    if (m_enabled && busNode && micNode) {
        const QList<quint32> busOut = m_graph->outputPorts(busNode);
        const QList<quint32> micIn  = m_graph->inputPorts(micNode);

        for (int channel = 0; channel < busOut.size() && channel < micIn.size()
                              && channel < 2; ++channel) {
            m_graph->link(busOut.at(channel), micIn.at(channel));
        }
    }

    const bool routing = m_enabled && busIn.size() >= 2;

    // --- решаем, кого пускать в эфир ---------------------------------------
    const QHash<quint32, PipeWireGraph::Node> nodes = m_graph->nodes();

    QHash<QString, AudioApp> seen;

    for (auto it = nodes.constBegin(); it != nodes.constEnd(); ++it) {
        if (it->mediaClass != QLatin1String("Stream/Output/Audio")) {
            continue;
        }

        const QString app = it->appName.isEmpty() ? it->nodeName : it->appName;
        if (app.isEmpty() || isOwnNode(it->nodeName, app)) {
            continue;
        }

        AudioApp &entry = seen[app];
        entry.key = app;
        entry.label = app;
        entry.allowed = m_allowed.contains(app);
        entry.streams += 1;

        if (!routing) {
            continue; // вне эфира только показываем список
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

    // Сигнал шлём только когда что-то действительно изменилось.
    // Сравнение QHash::keys() ненадёжно — порядок произвольный, и список
    // «менялся» на каждом событии, из-за чего интерфейс пересобирался под
    // курсором и клики уходили не туда.
    bool changed = seen.size() != m_apps.size();
    if (!changed) {
        for (auto it = seen.begin(); it != seen.end() && !changed; ++it) {
            const auto previous = m_apps.constFind(it.key());
            changed = previous == m_apps.constEnd()
                   || previous->live != it->live
                   || previous->allowed != it->allowed
                   || previous->streams != it->streams;
        }
    }

    m_apps = seen;
    if (changed) {
        Q_EMIT appsChanged();
    }
}

// ---------------------------------------------------------------------------

QList<AudioApp> BroadcastRouter::apps() const
{
    QList<AudioApp> result = m_apps.values();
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

    // Состояние меняем немедленно, чтобы переключатель отзывался сразу,
    // а пересборку связей отпускаем в следующий оборот цикла событий —
    // иначе окно замирало прямо в момент нажатия.
    if (auto it = m_apps.find(key); it != m_apps.end()) {
        it->allowed = allowed;
        if (!allowed) {
            it->live = false;
        }
    }
    Q_EMIT appsChanged();

    if (m_enabled) {
        // Пересборку отпускаем в следующий оборот цикла событий: иначе
        // окно замирало прямо в момент нажатия переключателя.
        QTimer::singleShot(0, this, &BroadcastRouter::rebuild);
    }
}

} // namespace sp
