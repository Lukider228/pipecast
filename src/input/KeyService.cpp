#include "input/KeyService.h"

#include "core/Terminal.h"
#include "input/HotkeyClient.h"

#include <QProcess>
#include <QStandardPaths>

#include <unistd.h>

namespace sp {

KeyService::KeyService(QObject *parent)
    : QObject(parent)
{
}

KeyService::~KeyService()
{
    // Past the password it belongs to root and cannot be ended from here; to wait
    // for it would hold the program for half a minute on its way out.
    if (m_process) {
        m_process->disconnect(this);
        m_process->setParent(nullptr);
    }
}

QStringList KeyService::command()
{
    if (QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty()) {
        return {};
    }
    if (HotkeyClient::isPackaged()) {
        return {QStringLiteral("systemctl"), QStringLiteral("enable"), QStringLiteral("--now"),
                QStringLiteral("pipecast-hotkeyd@%1").arg(getuid())};
    }
    const QString script = HotkeyClient::installScript();
    return script.isEmpty() ? QStringList() : QStringList{QStringLiteral("bash"), script};
}

void KeyService::install()
{
    const QStringList what = command();
    if (m_process || what.isEmpty()) {
        return;
    }
    m_trouble.clear();
    auto *process = new QProcess(this);
    m_process = process;
    process->setProcessChannelMode(QProcess::MergedChannels);
    process->setStandardInputFile(QProcess::nullDevice());
    const auto end = [this, process](int code) {
        if (code == 126 || code == 127) { // the window was closed, or there is none to ask
            m_trouble = tr("Without the password nothing has been changed");
        } else if (code != 0) {
            m_trouble = tr("It did not work: %1").arg(lastLine(withoutColours(process->readAll())));
        }
        process->deleteLater();
        m_process = nullptr;
        Q_EMIT changed();
    };
    connect(process, &QProcess::finished, this,
            [end](int code, QProcess::ExitStatus status) { end(status == QProcess::NormalExit ? code : 1); });
    connect(process, &QProcess::errorOccurred, this, [end](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            end(1);
        }
    });
    process->start(QStringLiteral("pkexec"), what);
    Q_EMIT changed();
}

} // namespace sp
