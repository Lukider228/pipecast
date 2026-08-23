#include "audio/VirtualMic.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QEventLoop>
#include <QProcess>
#include <QTimer>
#include <QStandardPaths>

namespace sp {
namespace {

/// Имена узлов из systemd/pipecast-virtualmic.
constexpr const char *kMicSource   = "pipecast_mic";
constexpr const char *kPassthrough = "pipecast_passthru_out";

/// Запускает команду и возвращает её вывод. Пустая строка — не запустилось.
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
    // Проброс живого голоса — отдельный вопрос от существования устройства.
    // Микрофон может быть на месте, но молчать, если EasyEffects не
    // поднялся: тогда собеседник слышит звуки и не слышит тебя.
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
        return QObject::tr("Виртуальный микрофон работает");
    case Status::NoPassthrough:
        return QObject::tr("Звуки уходят собеседнику, но твой голос — нет. "
                           "Похоже, не запущен EasyEffects.");
    case Status::Missing:
        return QObject::tr("Виртуальный микрофон не установлен");
    case Status::NoPipeWire:
        return QObject::tr("Не удалось опросить PipeWire");
    }
    return {};
}

QString VirtualMic::configPath()
{
    // Виртуальный микрофон живёт systemd-сервисом, а не конфигом PipeWire.
    // Так его можно поднять и убрать, не перезапуская звуковой сервер, —
    // а именно тот перезапуск ронял EasyEffects.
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
        return fail(tr("Не удалось определить микрофон: PipeWire не отвечает."));
    }
    if (source == QLatin1String(kMicSource)) {
        return fail(tr("Источником выбран сам виртуальный микрофон Pipecast — "
                       "получилась бы петля. Укажи настоящий микрофон."));
    }

    // Скрипт установки может лежать рядом с установленным приложением
    // (share/pipecast) или в дереве исходников — ищем по очереди.
    // Относительная раскладка scripts/ + systemd/ при этом сохраняется,
    // потому что сам скрипт ссылается на соседнюю папку systemd.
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
        return fail(tr("Не найден скрипт install-virtual-mic.sh."));
    }

    // Ставим сервисы. PipeWire намеренно не трогаем: его перезапуск ронял
    // EasyEffects и оставлял без микрофона до тех пор, пока пользователь
    // сам не замечал.
    QProcess process;
    process.start(QStringLiteral("bash"), {script, source});

    // Ожидание блокирующее, и это осознанно: установка идёт по явной
    // команде пользователя, и до её конца делать в приложении нечего.
    // Но окно на это время должно оставаться живым — иначе полторы
    // минуты оно выглядит как зависшее, и его прибивают на середине,
    // оставляя микрофон в половинчатом состоянии.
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
        return fail(tr("Установка зависла и была прервана."));
    }

    if (process.exitCode() != 0) {
        const QString output = QString::fromUtf8(process.readAllStandardError()).trimmed();
        return fail(output.isEmpty()
            ? tr("Скрипт установки завершился с ошибкой.")
            : output);
    }

    return true;
}

} // namespace sp
