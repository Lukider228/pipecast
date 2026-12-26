#pragma once

#include <QString>

namespace sp {

/// Starting together with the session: no window, only the icon in the tray,
/// and the keys work from the first second.
///
/// It is an ordinary file in ~/.config/autostart, as every desktop has it, and
/// can be seen and switched off in the system settings too. That is why the file
/// itself is asked and nothing about it is kept in our own settings: two memories
/// of one thing disagree sooner or later.
namespace Autostart {

/// The option the program is started with then: "--tray".
inline constexpr const char *kTrayOption = "tray";

QString filePath();
bool isOn();
bool set(bool on, QString *error = nullptr);

/// Point the entry at this copy of the program if the one it names is no longer
/// there: a package may have taken the place of what was in the home folder.
void repair();

/// A path as the Exec line wants it.
QString quoted(const QString &path);

} // namespace Autostart
} // namespace sp
