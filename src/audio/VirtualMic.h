#pragma once

#include <QList>
#include <QObject>
#include <QString>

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

    /// Whether the PipeWire config is installed.
    static bool configInstalled();
    static QString configPath();

    /// Install the config and restart PipeWire. Returns false and fills
    /// in error if something went wrong.
    ///
    /// `realMicSource` is the name of the real source (by default the
    /// current default one is taken, which here is easyeffects_source, so
    /// that all the processing is preserved).
    bool install(const QString &realMicSource, QString *error);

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

    /// Whatever is written down as the source now is what goes on the air.
    static QString configuredSource();

    /// Change the source. It takes effect after the bridge is restarted.
    static bool setConfiguredSource(const QString &name, QString *error);

    /// Restart the bridge so the change takes effect. The microphone
    /// disappears for a second while this happens, so asking permission is
    /// mandatory.
    static bool restartBridge(QString *error);

Q_SIGNALS:
    void statusChanged(Status status);

private:
    PipeWireGraph *m_graph = nullptr;
    Status         m_status = Status::Unknown;
};

} // namespace sp
