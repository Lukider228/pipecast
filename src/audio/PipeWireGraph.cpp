#include "audio/PipeWireGraph.h"

#include <pipewire/pipewire.h>

#include <QMetaObject>

#include <cstring>

#include <algorithm>

namespace sp {
namespace {

/// Pull a string out of a global object's properties.
QString prop(const ::spa_dict *props, const char *key)
{
    if (!props) {
        return {};
    }
    const char *value = spa_dict_lookup(props, key);
    return value ? QString::fromUtf8(value) : QString();
}

int propInt(const ::spa_dict *props, const char *key, int fallback)
{
    const QString text = prop(props, key);
    bool ok = false;
    const int value = text.toInt(&ok);
    return ok ? value : fallback;
}

const pw_core_events kCoreEvents = {
    .version = PW_VERSION_CORE_EVENTS,
    .done    = &PipeWireGraph::onCoreDone,
};

const pw_registry_events kRegistryEvents = {
    .version       = PW_VERSION_REGISTRY_EVENTS,
    .global        = &PipeWireGraph::onGlobal,
    .global_remove = &PipeWireGraph::onGlobalRemove,
};

} // namespace

PipeWireGraph::PipeWireGraph(QObject *parent)
    : QObject(parent)
{
    m_hook = new spa_hook{};
    m_coreHook = new spa_hook{};
}

PipeWireGraph::~PipeWireGraph()
{
    stop();
    delete static_cast<spa_hook *>(m_hook);
    delete static_cast<spa_hook *>(m_coreHook);
}

bool PipeWireGraph::start(QString *error)
{
    if (m_loop) {
        return true;
    }

    // pw_init may be called more than once: the library counts the calls,
    // and the playback engine initialises it independently of us.
    pw_init(nullptr, nullptr);

    m_loop = pw_thread_loop_new("pipecast-graph", nullptr);
    if (!m_loop) {
        if (error) *error = tr("Could not create the PipeWire thread.");
        return false;
    }

    pw_thread_loop_lock(m_loop);

    m_context = pw_context_new(pw_thread_loop_get_loop(m_loop), nullptr, 0);
    if (m_context) {
        m_core = pw_context_connect(m_context, nullptr, 0);
    }
    if (m_core) {
        m_registry = pw_core_get_registry(m_core, PW_VERSION_REGISTRY, 0);
    }

    if (!m_registry) {
        pw_thread_loop_unlock(m_loop);
        stop();
        if (error) *error = tr("Could not connect to PipeWire.");
        return false;
    }

    pw_registry_add_listener(m_registry, static_cast<spa_hook *>(m_hook),
                             &kRegistryEvents, this);

    pw_core_add_listener(m_core, static_cast<spa_hook *>(m_coreHook),
                         &kCoreEvents, this);

    // A sync request: the answer to it arrives after the registry has
    // enumerated everything that already exists. Until then we keep
    // quiet.
    m_initialSeq = pw_core_sync(m_core, PW_ID_CORE, 0);

    pw_thread_loop_unlock(m_loop);

    if (pw_thread_loop_start(m_loop) < 0) {
        stop();
        if (error) *error = tr("Could not start the PipeWire thread.");
        return false;
    }

    return true;
}

void PipeWireGraph::stop()
{
    if (!m_loop) {
        return;
    }

    unlinkAll();

    pw_thread_loop_stop(m_loop);

    if (m_registry) {
        pw_proxy_destroy(reinterpret_cast<pw_proxy *>(m_registry));
        m_registry = nullptr;
    }
    if (m_core) {
        pw_core_disconnect(m_core);
        m_core = nullptr;
    }
    if (m_context) {
        pw_context_destroy(m_context);
        m_context = nullptr;
    }

    pw_thread_loop_destroy(m_loop);
    m_loop = nullptr;
    m_ready = false;

    const std::lock_guard lock(m_mutex);
    m_nodes.clear();
    m_ports.clear();
    m_links.clear();
    m_linkSet.clear();
}

// ---------------------------------------------------------------------------
// Registry events. They arrive on the PipeWire thread.
// ---------------------------------------------------------------------------

void PipeWireGraph::onGlobal(void *data, uint32_t id, uint32_t /*permissions*/,
                             const char *type, uint32_t /*version*/,
                             const ::spa_dict *props)
{
    auto *self = static_cast<PipeWireGraph *>(data);
    if (!type) {
        return;
    }

    if (std::strcmp(type, PW_TYPE_INTERFACE_Node) == 0) {
        Node node;
        node.appName    = prop(props, PW_KEY_APP_NAME);
        node.nodeName   = prop(props, PW_KEY_NODE_NAME);
        node.mediaClass = prop(props, PW_KEY_MEDIA_CLASS);

        const std::lock_guard lock(self->m_mutex);
        self->m_nodes.insert(id, node);

    } else if (std::strcmp(type, PW_TYPE_INTERFACE_Port) == 0) {
        Port port;
        port.nodeId  = quint32(propInt(props, PW_KEY_NODE_ID, 0));
        port.output  = prop(props, PW_KEY_PORT_DIRECTION) == QLatin1String("out");
        port.channel = propInt(props, PW_KEY_PORT_ID, -1);

        const std::lock_guard lock(self->m_mutex);
        self->m_ports.insert(id, port);

    } else if (std::strcmp(type, PW_TYPE_INTERFACE_Link) == 0) {
        const auto pair = qMakePair(quint32(propInt(props, PW_KEY_LINK_OUTPUT_PORT, 0)),
                                    quint32(propInt(props, PW_KEY_LINK_INPUT_PORT, 0)));

        const std::lock_guard lock(self->m_mutex);
        self->m_links.insert(id, pair);
        self->m_linkSet.insert(pair);

    } else {
        return; // the rest is none of our business — and does not wake us
    }

    self->scheduleChanged();
}

void PipeWireGraph::onGlobalRemove(void *data, uint32_t id)
{
    auto *self = static_cast<PipeWireGraph *>(data);

    bool touched = false;
    {
        const std::lock_guard lock(self->m_mutex);

        if (self->m_nodes.remove(id) > 0) {
            touched = true;
        }
        if (self->m_ports.remove(id) > 0) {
            touched = true;
        }
        if (const auto it = self->m_links.constFind(id); it != self->m_links.constEnd()) {
            self->m_linkSet.remove(*it);
            self->m_ours.remove(*it);
            self->m_links.erase(it);
            touched = true;
        }
    }

    if (touched) {
        self->scheduleChanged();
    }
}

void PipeWireGraph::onCoreDone(void *data, uint32_t id, int seq)
{
    auto *self = static_cast<PipeWireGraph *>(data);
    if (id != PW_ID_CORE || seq != self->m_initialSeq || self->m_ready) {
        return;
    }
    self->m_ready = true;
    self->scheduleChanged();
}

void PipeWireGraph::scheduleChanged()
{
    if (!m_ready) {
        return; // the initial enumeration is still under way
    }

    // Collapse the bursts. On connection the registry dumps hundreds of
    // objects in a row, and without this the interface would be rebuilt a
    // hundred times in an instant.
    {
        const std::lock_guard lock(m_mutex);
        if (m_notifyPending) {
            return;
        }
        m_notifyPending = true;
    }

    QMetaObject::invokeMethod(this, [this] {
        {
            const std::lock_guard lock(m_mutex);
            m_notifyPending = false;
        }
        Q_EMIT changed();
    }, Qt::QueuedConnection);
}

// ---------------------------------------------------------------------------
// Snapshots
// ---------------------------------------------------------------------------

QHash<quint32, PipeWireGraph::Node> PipeWireGraph::nodes() const
{
    const std::lock_guard lock(m_mutex);
    return m_nodes;
}

QList<quint32> PipeWireGraph::portsOf(quint32 nodeId, bool output) const
{
    const std::lock_guard lock(m_mutex);

    QList<QPair<int, quint32>> found;
    for (auto it = m_ports.constBegin(); it != m_ports.constEnd(); ++it) {
        if (it->nodeId == nodeId && it->output == output) {
            found.append({it->channel, it.key()});
        }
    }

    // By the port's number within the node rather than by the global id:
    // the left channel has to end up in the left one, and PipeWire hands
    // out global numbers in creation order, which has nothing to do with
    // channels.
    std::sort(found.begin(), found.end());

    QList<quint32> result;
    result.reserve(found.size());
    for (const auto &[channel, portId] : found) {
        result.append(portId);
    }
    return result;
}

QList<quint32> PipeWireGraph::outputPorts(quint32 nodeId) const
{
    return portsOf(nodeId, true);
}

QList<quint32> PipeWireGraph::inputPorts(quint32 nodeId) const
{
    return portsOf(nodeId, false);
}

quint32 PipeWireGraph::findNode(const QString &nodeName) const
{
    const std::lock_guard lock(m_mutex);
    for (auto it = m_nodes.constBegin(); it != m_nodes.constEnd(); ++it) {
        if (it->nodeName == nodeName) {
            return it.key();
        }
    }
    return 0;
}

bool PipeWireGraph::hasLinksFrom(quint32 nodeId) const
{
    const std::lock_guard lock(m_mutex);
    for (const auto &[from, to] : m_linkSet) {
        if (const auto port = m_ports.constFind(from);
            port != m_ports.constEnd() && port->nodeId == nodeId) {
            return true;
        }
    }
    return false;
}

QList<PipeWireGraph::Node> PipeWireGraph::fedBy(quint32 nodeId) const
{
    const std::lock_guard lock(m_mutex);
    QSet<quint32> seen;
    QList<Node> result;
    for (const auto &[from, to] : m_linkSet) {
        if (m_ports.value(from).nodeId != nodeId || nodeId == 0) {
            continue;
        }
        const quint32 other = m_ports.value(to).nodeId;
        if (other != 0 && !seen.contains(other)) {
            seen.insert(other);
            result.append(m_nodes.value(other));
        }
    }
    return result;
}

bool PipeWireGraph::isLinked(quint32 outputPort, quint32 inputPort) const
{
    const std::lock_guard lock(m_mutex);
    return m_linkSet.contains(qMakePair(outputPort, inputPort));
}

// ---------------------------------------------------------------------------
// Links
// ---------------------------------------------------------------------------

void PipeWireGraph::link(quint32 outputPort, quint32 inputPort)
{
    if (!m_core || outputPort == 0 || inputPort == 0) {
        return;
    }

    const auto pair = qMakePair(outputPort, inputPort);
    {
        const std::lock_guard lock(m_mutex);
        if (m_ours.contains(pair) || m_linkSet.contains(pair)) {
            return;
        }
    }

    pw_thread_loop_lock(m_loop);

    // object.linger=false: if Pipecast crashes, the links die with it and
    // do not leave applications broadcasting into the microphone without
    // their owner's knowledge.
    pw_properties *props = pw_properties_new(
        PW_KEY_LINK_OUTPUT_PORT, qPrintable(QString::number(outputPort)),
        PW_KEY_LINK_INPUT_PORT,  qPrintable(QString::number(inputPort)),
        PW_KEY_OBJECT_LINGER,    "false",
        nullptr);

    auto *proxy = static_cast<pw_proxy *>(
        pw_core_create_object(m_core, "link-factory", PW_TYPE_INTERFACE_Link,
                              PW_VERSION_LINK, &props->dict, 0));
    pw_properties_free(props);

    pw_thread_loop_unlock(m_loop);

    if (proxy) {
        const std::lock_guard lock(m_mutex);
        m_ours.insert(pair, proxy);
    }
}

void PipeWireGraph::unlink(quint32 outputPort, quint32 inputPort)
{
    const auto pair = qMakePair(outputPort, inputPort);

    pw_proxy *proxy = nullptr;
    {
        const std::lock_guard lock(m_mutex);
        proxy = m_ours.take(pair);
    }

    if (!proxy) {
        return; // other people's links are not our business
    }

    pw_thread_loop_lock(m_loop);
    pw_proxy_destroy(proxy);
    pw_thread_loop_unlock(m_loop);
}

void PipeWireGraph::unlinkAll()
{
    if (!m_loop) {
        return;
    }

    QList<pw_proxy *> proxies;
    {
        const std::lock_guard lock(m_mutex);
        proxies = m_ours.values();
        m_ours.clear();
    }

    if (proxies.isEmpty()) {
        return;
    }

    pw_thread_loop_lock(m_loop);
    for (pw_proxy *proxy : proxies) {
        pw_proxy_destroy(proxy);
    }
    pw_thread_loop_unlock(m_loop);
}

} // namespace sp
