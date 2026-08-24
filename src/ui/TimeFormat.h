#pragma once

#include <QChar>
#include <QString>

namespace sp {

/// Время в виде «М:СС», а от часа и больше — «Ч:ММ:СС».
///
/// Лежит отдельно, потому что писалось трижды: в главном окне, в
/// вейвформе и в каталоге. Три копии одной строки — три места, где формат
/// разойдётся, когда его однажды поправят в одном из них. Так и вышло:
/// две копии не умели часы, и часовой микс подписывался как «60:00».
inline QString formatClock(qint64 ms)
{
    // Округляем к ближайшей секунде, а не отбрасываем: иначе запись на
    // 1,9 секунды подписывалась одной.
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

/// Длительность записи. Пусто, если она ещё не известна: показывать
/// «0:00» там, где длину просто не успели узнать, — врать числом.
inline QString formatDuration(qint64 ms)
{
    return ms > 0 ? formatClock(ms) : QString();
}

/// Положение внутри записи. Здесь ноль — это законное значение: звук
/// стоит в начале, и подпись обязана это показывать.
inline QString formatPosition(qint64 ms)
{
    return formatClock(ms > 0 ? ms : 0);
}

} // namespace sp
