#pragma once

#include <QList>
#include <QString>
#include <QUrl>

namespace sp::Support {

/// Where whoever likes the program can support its author.
struct Place {
    QString name;
    QUrl    url;
};

/// Without any, nothing about it is shown anywhere. The same places are named in
/// README.md, README.ru.md, .github/FUNDING.yml and the metainfo, and a test sees to
/// it that they are the same.
inline QList<Place> &places()
{
    static QList<Place> all = {
        {QStringLiteral("DonationAlerts"), QUrl(QStringLiteral("https://www.donationalerts.com/r/lukider228"))},
    };
    return all;
}

} // namespace sp::Support
