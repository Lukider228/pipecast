#include "core/Autostart.h"

#include <KConfig>
#include <KConfigGroup>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace sp {
namespace {

/// What the entry says about itself, read the way a desktop reads it.
KConfigGroup entry(const KConfig &file)
{
    return file.group(QStringLiteral("Desktop Entry"));
}

} // namespace

QString Autostart::filePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
         + QStringLiteral("/autostart/io.github.pipecast.desktop");
}

bool Autostart::isOn()
{
    if (!QFileInfo::exists(filePath())) {
        return false;
    }
    // The system settings switch an entry off without deleting it.
    const KConfig file(filePath(), KConfig::SimpleConfig);
    return !entry(file).readEntry("Hidden", false)
        && entry(file).readEntry("X-GNOME-Autostart-enabled", true);
}

QString Autostart::quoted(const QString &path)
{
    QString result;
    for (const QChar c : path) {
        // First the rules of a quoted argument, then those of any string in such
        // a file, where a backslash is written twice; and a percent sign is the
        // beginning of something else.
        if (c == QLatin1Char('"') || c == QLatin1Char('`') || c == QLatin1Char('$')) {
            result += QStringLiteral("\\\\") + c;
        } else if (c == QLatin1Char('\\')) {
            result += QStringLiteral("\\\\\\\\");
        } else if (c == QLatin1Char('%')) {
            result += QStringLiteral("%%");
        } else {
            result += c;
        }
    }
    return QLatin1Char('"') + result + QLatin1Char('"');
}

bool Autostart::set(bool on, QString *error)
{
    const QString path = filePath();
    if (!on) {
        if (QFileInfo::exists(path) && !QFile::remove(path)) {
            if (error) {
                *error = QCoreApplication::translate("QObject", "Could not write %1").arg(path);
            }
            return false;
        }
        return true;
    }

    // The full path: at this point of the start ~/.local/bin may not be among
    // the places programs are looked for in.
    const QString program = QCoreApplication::applicationFilePath();
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    const QByteArray text = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=Pipecast\n"
        "Icon=pipecast\n"
        "Exec=%1 --%2\n"
        "TryExec=%3\n"
        "Terminal=false\n"
        "StartupNotify=false\n")
            .arg(quoted(program), QLatin1String(kTrayOption),
                 QString(program).replace(QLatin1Char('\\'), QStringLiteral("\\\\"))).toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size() || !file.commit()) {
        if (error) {
            *error = QCoreApplication::translate("QObject", "Could not write %1").arg(path);
        }
        return false;
    }
    return true;
}

void Autostart::repair()
{
    if (!isOn()) {
        return;
    }
    const KConfig file(filePath(), KConfig::SimpleConfig);
    const QString program = entry(file).readEntry("TryExec", QString());
    if (!program.isEmpty() && !QFileInfo::exists(program)) {
        set(true);
    }
}

} // namespace sp
