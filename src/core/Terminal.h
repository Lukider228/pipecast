#pragma once

#include <QByteArray>
#include <QRegularExpression>
#include <QString>

namespace sp {

/// What a script of ours has said, for a window. It speaks to a terminal: with
/// colours, and an arrow before every line.
inline QString withoutColours(const QByteArray &said)
{
    static const QRegularExpression colours(QStringLiteral("\x1b\\[[0-9;]*m"));
    static const QRegularExpression arrows(QStringLiteral("^==> "), QRegularExpression::MultilineOption);
    return QString::fromUtf8(said).remove(colours).remove(arrows).trimmed();
}

/// Its last line: that is where it says what has gone wrong.
inline QString lastLine(const QString &text) { return text.section(QLatin1Char('\n'), -1).trimmed(); }

} // namespace sp
