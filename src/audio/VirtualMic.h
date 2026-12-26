#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QProcess;

namespace sp {

class PipeWireGraph;

/// Keeping an eye on the virtual microphone.
///
/// The devices themselves are created by two systemd services — the
/// application neither creates nor removes them. This class only watches
/// whether everything is in place, and can install the services if they are
/// not there yet.
///
/// The separation matters: as long as Pipecast creates nothing on the fly,
/// it has nothing to break either. The microphone in Discord cannot
/// disappear because the application was restarted, because the
/// application has no part in its existence.
class VirtualMic : public QObject {
    Q_OBJECT

public:
    enum class Status {
        Ready,           ///< both the microphone and the voice passthrough are there
        NoPassthrough,   ///< the microphone is there, but no live voice goes into it
        Missing,         ///< there is no virtual microphone at all
        NoPipeWire,      ///< the audio server could not be queried
        Unknown,         ///< the graph has not finished listing itself yet
    };
    Q_ENUM(Status)

    /// `graph` has to outlive this object. The status follows it by itself.
    explicit VirtualMic(PipeWireGraph *graph, QObject *parent = nullptr);

    /// Work the status out from the mirror of the graph.
    ///
    /// This used to run `pactl` and `pw-link` and wait for both on the
    /// interface thread — on every change of the graph, that is, every time
    /// any application started or stopped a sound. Everything they were
    /// asked is already known here.
    Status check();
    Status lastStatus() const { return m_status; }

    /// A human description of what is wrong right now.
    static QString describe(Status status);

    /// The programs that are taking it for their microphone at this moment. It is
    /// the only honest answer to "have I chosen it in Discord".
    QStringList listeners() const { return m_listeners; }

    /// Whether the PipeWire config is installed.
    static bool configInstalled();
    static QString configPath();

    /// Put the services in place. It takes a few seconds, and installed() tells
    /// how it went. Asked for again meanwhile, it changes nothing.
    ///
    /// `realMicSource` is the name of the real source, see sourceToUse().
    void install(const QString &realMicSource);
    bool isInstalling() const { return !m_installer.isNull(); }

    /// The name of the default source right now.
    static QString defaultSource();

    /// One audio source fit to serve as the real microphone.
    struct SourceInfo {
        QString name;        ///< the system name, which is what goes into the setting
        QString description; ///< what it is called for a human
        /// Whether the audio has been through processing. Those are shown
        /// first: they are what a person hears in their own monitoring and
        /// expects others to hear too.
        bool    processed = false;
    };

    /// The real inputs: output monitors and pipecast_mic itself are
    /// discarded. An output monitor is what is playing in the speakers and
    /// cannot be a microphone; and our own virtual microphone would make a
    /// loop.
    static QList<SourceInfo> inputSources();
    /// The one to take the voice from: whichever has been chosen, even if it is away
    /// just now. For six months one was quietly taken in the place of another. If
    /// nobody has chosen yet, a processed one, for that is what people hear of
    /// themselves, and otherwise the default. Empty if there is none at all: the
    /// default is then what comes out of the speakers.
    static QString sourceToUse(const QList<SourceInfo> &among);

    /// Whatever is written down as the source now is what goes on the air.
    static QString configuredSource();
    /// Write another one down. By itself that changes nothing yet.
    static bool setConfiguredSource(const QString &name, QString *error);

    /// Take the voice from this one from now on. The bridge is restarted, and
    /// nobody is heard for a second: only where somebody has asked for it. If it
    /// does not work, everything stays as it was.
    static bool changeSource(const QString &name, QString *error);

Q_SIGNALS:
    void statusChanged(Status status);
    void listenersChanged();
    /// A microphone has been plugged in, or pulled out.
    void sourcesChanged();
    /// `trouble` says for a person what has gone wrong; empty, nothing has.
    void installed(const QString &trouble);

private:
    PipeWireGraph *m_graph = nullptr;
    Status         m_status = Status::Unknown;
    QStringList    m_listeners;
    QStringList    m_inputs; ///< the real ones, by their node names
    QPointer<QProcess> m_installer;

    static bool restartBridge(QString *error);
};

} // namespace sp
