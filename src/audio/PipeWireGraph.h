#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

#include <atomic>
#include <mutex>

struct pw_thread_loop;
struct pw_context;
struct pw_core;
struct pw_registry;
struct pw_proxy;
/// Declared in the global namespace: inside namespace sp the compiler
/// would make up a separate type sp::spa_dict, and the PipeWire callbacks
/// would stop matching by signature.
struct spa_dict;

namespace sp {

/// A live mirror of the PipeWire audio graph.
///
/// There used to be a timer in this place: once a second it started a
/// `pw-dump` process, which handed back seven hundred kilobytes of JSON
/// describing the entire audio system; we read three lines we needed out
/// of it and threw the rest away. A second later — again, whether anything
/// had changed or not.
///
/// Here it is the other way round. We subscribe to the PipeWire registry
/// once and then keep quiet. The system wakes us up at exactly the moment
/// a node, a port or a link appears or disappears. Nothing happens —
/// nothing runs: no timers, no processes, no JSON parsing.
///
/// Links are also created through the library directly rather than by
/// running `pw-link` — that used to start a separate process for every
/// application connected to the broadcast.
///
/// How the threads work: PipeWire's callbacks arrive on their own thread,
/// so the data is protected by a mutex, and what goes outwards is a single
/// changed() signal queued to the interface thread.
class PipeWireGraph : public QObject {
    Q_OBJECT

public:
    /// A node of the graph — an application, a device or our own sink.
    struct Node {
        QString appName;    ///< application.name, «Firefox»
        QString nodeName;   ///< node.name, «pipecast_broadcast»
        QString mediaClass; ///< "Stream/Output/Audio" and the like
    };

    /// The registry callbacks. Public not by choice but by necessity:
    /// their addresses are taken by PipeWire's event table, which lives
    /// outside the class.
    static void onGlobal(void *data, uint32_t id, uint32_t permissions,
                         const char *type, uint32_t version,
                         const ::spa_dict *props);
    static void onGlobalRemove(void *data, uint32_t id);
    /// PipeWire answers our sync request. It shows that the initial
    /// enumeration of the graph has finished.
    static void onCoreDone(void *data, uint32_t id, int seq);

    explicit PipeWireGraph(QObject *parent = nullptr);
    ~PipeWireGraph() override;

    bool start(QString *error = nullptr);
    void stop();
    bool isRunning() const { return m_loop != nullptr; }

    /// Whether the initial enumeration has finished. Until then "there is
    /// no such node" only means "it has not been listed yet".
    bool isReady() const { return m_ready.load(std::memory_order_acquire); }

    /// A snapshot of the nodes. By copy, not by reference: the graph
    /// lives on someone else's thread.
    QHash<quint32, Node> nodes() const;

    /// A node's ports in channel order: left first, then right.
    QList<quint32> outputPorts(quint32 nodeId) const;
    QList<quint32> inputPorts(quint32 nodeId) const;

    /// Find a node by node.name. 0 means not found (PipeWire never hands
    /// out zero).
    quint32 findNode(const QString &nodeName) const;

    bool isLinked(quint32 outputPort, quint32 inputPort) const;

    /// Whether at least one link leaves this node.
    bool hasLinksFrom(quint32 nodeId) const;

    /// The nodes this one is linked to, each of them once.
    QList<Node> fedBy(quint32 nodeId) const;

    /// Connect and disconnect. Both go through the library, synchronously
    /// from the caller's point of view but without waiting for an
    /// answer.
    void link(quint32 outputPort, quint32 inputPort);
    void unlink(quint32 outputPort, quint32 inputPort);

    /// Break every link we created. Called when leaving the air: other
    /// people's links are left alone.
    void unlinkAll();

Q_SIGNALS:
    /// The graph has changed. The signals collapse: a burst of events at
    /// start-up yields one signal, not two hundred.
    void changed();

private:
    struct Port {
        quint32 nodeId  = 0;
        bool    output  = false;
        /// The port's number within the node: for stereo 0 is left, 1 is
        /// right. This is what the channel order is built from; the global
        /// id is no good for it, as it is handed out any old way.
        int     channel = -1;
    };

    /// Note that the make-up of the graph has changed, and wake the
    /// interface.
    void scheduleChanged();
    QList<quint32> portsOf(quint32 nodeId, bool output) const;

    pw_thread_loop *m_loop     = nullptr;
    pw_context     *m_context  = nullptr;
    pw_core        *m_core     = nullptr;
    pw_registry    *m_registry = nullptr;
    /// spa_hooks, but without dragging the PipeWire headers in here.
    void           *m_hook     = nullptr;
    void           *m_coreHook = nullptr;

    /// While the initial enumeration is under way, nothing is reported
    /// outwards.
    ///
    /// On connection the registry dumps the whole graph at once — getting
    /// on for a hundred objects. Without this shutter the list of
    /// applications would be rebuilt eighty times in a row for nothing. We
    /// wait for the answer to the sync request and send exactly one
    /// signal.
    std::atomic<bool> m_ready{false};
    int  m_initialSeq  = 0;

    mutable std::mutex        m_mutex;
    QHash<quint32, Node>      m_nodes;
    QHash<quint32, Port>      m_ports;
    /// A link by its id — needed to tell what has disappeared.
    QHash<quint32, QPair<quint32, quint32>> m_links;
    /// A quick "is there a link" check: (output, input).
    QSet<QPair<quint32, quint32>>           m_linkSet;

    /// The links we created — those and only those we have the right to
    /// break.
    QHash<QPair<quint32, quint32>, pw_proxy *> m_ours;

    /// A signal is already queued: do not send a second one.
    bool m_notifyPending = false;
};

} // namespace sp
