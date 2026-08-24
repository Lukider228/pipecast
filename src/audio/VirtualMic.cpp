#include "audio/VirtualMic.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QEventLoop>
#include <QProcess>
#include <QTimer>
#include <QStandardPaths>

#include <algorithm>

namespace sp {
namespace {

/// The node names from systemd/pipecast-virtualmic.
constexpr const char *kMicSource   = "pipecast_mic";
constexpr const char *kPassthrough = "pipecast_passthru_out";

/// Runs a command and returns its output. An empty string means it did
/// not run.
QString run(const QString &program, const QStringList &args, int timeoutMs = 3000)
{
    QProcess process;
    process.start(program, args);
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(500);
        return {};
    }
    return QString::fromUtf8(process.readAllStandardOutput());
}

} // namespace

VirtualMic::VirtualMic(QObject *parent)
    : QObject(parent)
{
}

QList<VirtualMic::SourceInfo> VirtualMic::inputSources()
{
    const QString output = run(QStringLiteral("pactl"),
                               {QStringLiteral("list"), QStringLiteral("sources")});

    QList<SourceInfo> sources;
    SourceInfo current;

    for (const QString &raw : output.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();

        if (line.startsWith(QLatin1String("Name:"))) {
            current = SourceInfo{};
            current.name = line.mid(5).trimmed();
        } else if (line.startsWith(QLatin1String("Description:")) && !current.name.isEmpty()) {
            current.description = line.mid(12).trimmed();

            const bool isMonitor = current.name.endsWith(QLatin1String(".monitor"));
            const bool isOurs = current.name.startsWith(QLatin1String("pipecast"));

            if (!isMonitor && !isOurs) {
                // Processing is identified by the chain's name, not by
                // guesswork from the description.
                current.processed = current.name.contains(QLatin1String("easyeffects"))
                                 || current.name.contains(QLatin1String("noise"))
                                 || current.name.contains(QLatin1String("filter"));
                sources.append(current);
            }
            current = SourceInfo{};
        }
    }

    // Processed ones to the top: those are what should be chosen in the
    // ordinary case.
    std::stable_sort(sources.begin(), sources.end(),
                     [](const SourceInfo &a, const SourceInfo &b) {
        return a.processed && !b.processed;
    });

    return sources;
}

QString VirtualMic::configuredSource()
{
    QFile file(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
               + QStringLiteral("/pipecast/micsource"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromUtf8(file.readAll()).trimmed();
}

bool VirtualMic::setConfiguredSource(const QString &name, QString *error)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                        + QStringLiteral("/pipecast");
    QDir().mkpath(dir);

    QFile file(dir + QStringLiteral("/micsource"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (error) {
            *error = QObject::tr("Could not write %1").arg(file.fileName());
        }
        return false;
    }
    file.write(name.toUtf8() + '\n');
    return true;
}

bool VirtualMic::restartBridge(QString *error)
{
    QProcess process;
    process.start(QStringLiteral("systemctl"),
                  {QStringLiteral("--user"), QStringLiteral("restart"),
                   QStringLiteral("pipecast-micbridge")});
    process.waitForFinished(10000);

    if (process.exitCode() != 0) {
        if (error) {
            *error = QString::fromUtf8(process.readAllStandardError()).trimmed();
            if (error->isEmpty()) {
                *error = QObject::tr("systemctl returned code %1").arg(process.exitCode());
            }
        }
        return false;
    }
    return true;
}

QStringList VirtualMic::sourceNames()
{
    const QString output = run(QStringLiteral("pactl"),
                               {QStringLiteral("list"), QStringLiteral("short"),
                                QStringLiteral("sources")});
    if (output.isEmpty()) {
        return {};
    }

    QStringList names;
    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() >= 2) {
            names.append(fields.at(1));
        }
    }
    return names;
}

bool VirtualMic::passthroughLinked()
{
    // Passing the live voice through is a separate question from the
    // device existing. The microphone can be in place and yet silent if
    // EasyEffects did not come up: then the other end hears the sounds and
    // does not hear you.
    const QString output = run(QStringLiteral("pw-link"), {QStringLiteral("-l")});
    return output.contains(QLatin1String(kPassthrough));
}

QString VirtualMic::defaultSource()
{
    return run(QStringLiteral("pactl"), {QStringLiteral("get-default-source")}).trimmed();
}

VirtualMic::Status VirtualMic::check()
{
    const QStringList sources = sourceNames();

    Status status;
    if (sources.isEmpty()) {
        status = Status::NoPipeWire;
    } else if (!sources.contains(QLatin1String(kMicSource))) {
        status = Status::Missing;
    } else if (!passthroughLinked()) {
        status = Status::NoPassthrough;
    } else {
        status = Status::Ready;
    }

    if (status != m_status) {
        m_status = status;
        Q_EMIT statusChanged(status);
    }
    return status;
}

QString VirtualMic::describe(Status status)
{
    switch (status) {
    case Status::Ready:
        return QObject::tr("The virtual microphone is working");
    case Status::NoPassthrough:
        return QObject::tr("The sounds reach the other end, but your voice does not. "
                           "It looks like EasyEffects is not running.");
    case Status::Missing:
        return QObject::tr("The virtual microphone is not installed");
    case Status::NoPipeWire:
        return QObject::tr("PipeWire could not be queried");
    }
    return {};
}

QString VirtualMic::configPath()
{
    // The virtual microphone lives as a systemd service rather than a
    // PipeWire config. That way it can be brought up and taken away
    // without restarting the audio server — and it was precisely that
    // restart which brought EasyEffects down.
    return QDir::homePath()
         + QStringLiteral("/.config/systemd/user/pipecast-virtualmic.service");
}

bool VirtualMic::configInstalled()
{
    return QFile::exists(configPath());
}

bool VirtualMic::install(const QString &realMicSource, QString *error)
{
    auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return false;
    };

    QString source = realMicSource.trimmed();
    if (source.isEmpty()) {
        source = defaultSource();
    }
    if (source.isEmpty()) {
        return fail(tr("The microphone could not be determined: PipeWire is not answering."));
    }
    if (source == QLatin1String(kMicSource)) {
        return fail(tr("Pipecast's own virtual microphone has been chosen as the source — "
                       "that would make a loop. Point at a real microphone."));
    }

    // The install script may sit next to the installed application
    // (share/pipecast) or in the source tree — we look in turn. The
    // relative layout of scripts/ + systemd/ is preserved either way,
    // because the script itself refers to the neighbouring systemd
    // folder.
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QStandardPaths::locate(QStandardPaths::AppDataLocation,
                               QStringLiteral("scripts/install-virtual-mic.sh")),
        appDir + QStringLiteral("/../share/pipecast/scripts/install-virtual-mic.sh"),
        appDir + QStringLiteral("/../scripts/install-virtual-mic.sh"),
        appDir + QStringLiteral("/../../scripts/install-virtual-mic.sh"),
    };

    QString script;
    for (const QString &candidate : candidates) {
        if (!candidate.isEmpty() && QFile::exists(candidate)) {
            script = candidate;
            break;
        }
    }
    if (script.isEmpty()) {
        return fail(tr("The install-virtual-mic.sh script was not found."));
    }

    // Install the services. PipeWire is deliberately left alone:
    // restarting it brought EasyEffects down and left the user without a
    // microphone until they noticed for themselves.
    QProcess process;
    process.start(QStringLiteral("bash"), {script, source});

    // The wait is blocking, and deliberately so: the installation runs on
    // an explicit command from the user, and there is nothing to do in the
    // application until it ends. But the window has to stay alive
    // meanwhile — otherwise for a minute and a half it looks hung, and
    // gets killed halfway, leaving the microphone in a half-finished
    // state.
    QEventLoop waiter;
    QObject::connect(&process, &QProcess::finished, &waiter, &QEventLoop::quit);
    QTimer limit;
    limit.setSingleShot(true);
    limit.setInterval(90000);
    QObject::connect(&limit, &QTimer::timeout, &waiter, &QEventLoop::quit);
    limit.start();
    if (process.state() != QProcess::NotRunning) {
        waiter.exec();
    }

    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(1000);
        return fail(tr("The installation hung and was interrupted."));
    }

    if (process.exitCode() != 0) {
        const QString output = QString::fromUtf8(process.readAllStandardError()).trimmed();
        return fail(output.isEmpty()
            ? tr("The install script finished with an error.")
            : output);
    }

    return true;
}

} // namespace sp
