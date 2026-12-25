#include "core/Search.h"

namespace sp {
namespace {

const QString kLatin    = QStringLiteral("qwertyuiop[]asdfghjkl;'zxcvbnm,.`");
const QString kCyrillic = QStringLiteral("йцукенгшщзхъфывапролджэячсмитьбюё");

/// Case and "ё" make no difference to what a person is looking for.
QString flat(const QString &text)
{
    QString result = text.toLower();
    result.replace(QChar(0x0451), QChar(0x0435));
    return result;
}

} // namespace

QString inOtherLayout(const QString &query)
{
    const QString lower = query.toLower();
    bool cyrillic = false;
    for (const QChar c : lower) {
        cyrillic = cyrillic || c.script() == QChar::Script_Cyrillic;
    }
    const QString &from = cyrillic ? kCyrillic : kLatin;
    const QString &to = cyrillic ? kLatin : kCyrillic;
    QString result;
    for (const QChar c : lower) {
        const qsizetype at = from.indexOf(c);
        result.append(at >= 0 ? to.at(at) : c);
    }
    return result;
}

bool nameMatches(const QString &name, const QString &query)
{
    const QString wanted = flat(query.trimmed());
    if (wanted.isEmpty()) {
        return true;
    }
    const QString where = flat(name);
    return where.contains(wanted) || where.contains(flat(inOtherLayout(wanted)));
}

} // namespace sp
