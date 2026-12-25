#pragma once

#include <QChar>
#include <QString>

namespace sp {

/// Time as "M:SS", and from an hour up as "H:MM:SS".
///
/// It lives on its own because it was written three times over: in the
/// main window, in the waveform and in the catalog. Three copies of one
/// line are three places for the format to drift apart the day someone
/// fixes it in just one of them. Which is what happened: two copies could
/// not do hours, and an hour-long mix was labelled "60:00".
inline QString formatClock(qint64 ms)
{
    // Round to the nearest second rather than truncating: otherwise a
    // 1.9-second clip was labelled as one second.
    const qint64 total = (ms + 500) / 1000;
    const qint64 minutes = total / 60;
    const qint64 seconds = total % 60;

    if (minutes >= 60) {
        return QStringLiteral("%1:%2:%3")
            .arg(minutes / 60)
            .arg(minutes % 60, 2, 10, QLatin1Char('0'))
            .arg(seconds, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(minutes).arg(seconds, 2, 10, QLatin1Char('0'));
}

/// The length of a recording. Empty while it is still unknown: showing
/// "0:00" where the length simply has not been read yet is lying with a
/// number.
///
/// Never "0:00" either: half of the memes are shorter than a second, and that
/// says there is nothing there.
inline QString formatDuration(qint64 ms)
{
    return ms > 0 ? formatClock(ms < 500 ? 500 : ms) : QString();
}

/// The position inside a recording. Here zero is a legitimate value: the
/// sound is sitting at the start, and the label has to say so.
inline QString formatPosition(qint64 ms)
{
    return formatClock(ms > 0 ? ms : 0);
}

} // namespace sp
