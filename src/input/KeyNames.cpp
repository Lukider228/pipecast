#include "input/KeyNames.h"

#include <linux/input-event-codes.h>

#include <QCoreApplication>
#include <QHash>
#include <QStringList>

namespace sp {

namespace {

struct Named {
    int         code;
    const char *name;
};

/// The keys worth showing by name. Everything else comes out as "Key N":
/// keyboards carry things that have no name to give anyway.
///
/// The codes are taken as macros from the kernel header rather than as
/// numbers: that way the table cannot drift if something changes, and it
/// can be read with the naked eye.
const Named kNames[] = {
    {KEY_ESC, "Esc"},         {KEY_TAB, "Tab"},         {KEY_CAPSLOCK, "Caps Lock"},
    {KEY_BACKSPACE, QT_TRANSLATE_NOOP("KeyNames", "Backspace")},
    {KEY_ENTER, QT_TRANSLATE_NOOP("KeyNames", "Enter")},
    {KEY_SPACE, QT_TRANSLATE_NOOP("KeyNames", "Space")},

    {KEY_1, "1"}, {KEY_2, "2"}, {KEY_3, "3"}, {KEY_4, "4"}, {KEY_5, "5"},
    {KEY_6, "6"}, {KEY_7, "7"}, {KEY_8, "8"}, {KEY_9, "9"}, {KEY_0, "0"},
    {KEY_MINUS, "-"}, {KEY_EQUAL, "="},

    {KEY_A, "A"}, {KEY_B, "B"}, {KEY_C, "C"}, {KEY_D, "D"}, {KEY_E, "E"},
    {KEY_F, "F"}, {KEY_G, "G"}, {KEY_H, "H"}, {KEY_I, "I"}, {KEY_J, "J"},
    {KEY_K, "K"}, {KEY_L, "L"}, {KEY_M, "M"}, {KEY_N, "N"}, {KEY_O, "O"},
    {KEY_P, "P"}, {KEY_Q, "Q"}, {KEY_R, "R"}, {KEY_S, "S"}, {KEY_T, "T"},
    {KEY_U, "U"}, {KEY_V, "V"}, {KEY_W, "W"}, {KEY_X, "X"}, {KEY_Y, "Y"},
    {KEY_Z, "Z"},

    {KEY_LEFTBRACE, "["}, {KEY_RIGHTBRACE, "]"}, {KEY_SEMICOLON, ";"},
    {KEY_APOSTROPHE, "'"}, {KEY_GRAVE, "`"}, {KEY_BACKSLASH, "\\"},
    {KEY_COMMA, ","}, {KEY_DOT, "."}, {KEY_SLASH, "/"},

    {KEY_F1, "F1"},   {KEY_F2, "F2"},   {KEY_F3, "F3"},   {KEY_F4, "F4"},
    {KEY_F5, "F5"},   {KEY_F6, "F6"},   {KEY_F7, "F7"},   {KEY_F8, "F8"},
    {KEY_F9, "F9"},   {KEY_F10, "F10"}, {KEY_F11, "F11"}, {KEY_F12, "F12"},
    {KEY_F13, "F13"}, {KEY_F14, "F14"}, {KEY_F15, "F15"}, {KEY_F16, "F16"},
    {KEY_F17, "F17"}, {KEY_F18, "F18"}, {KEY_F19, "F19"}, {KEY_F20, "F20"},
    {KEY_F21, "F21"}, {KEY_F22, "F22"}, {KEY_F23, "F23"}, {KEY_F24, "F24"},

    // The numeric keypad. It is what the whole thing was started for:
    // "Num 0" has to both stop the sounds and type a zero.
    {KEY_KP0, QT_TRANSLATE_NOOP("KeyNames", "Num 0")},
    {KEY_KP1, QT_TRANSLATE_NOOP("KeyNames", "Num 1")},
    {KEY_KP2, QT_TRANSLATE_NOOP("KeyNames", "Num 2")},
    {KEY_KP3, QT_TRANSLATE_NOOP("KeyNames", "Num 3")},
    {KEY_KP4, QT_TRANSLATE_NOOP("KeyNames", "Num 4")},
    {KEY_KP5, QT_TRANSLATE_NOOP("KeyNames", "Num 5")},
    {KEY_KP6, QT_TRANSLATE_NOOP("KeyNames", "Num 6")},
    {KEY_KP7, QT_TRANSLATE_NOOP("KeyNames", "Num 7")},
    {KEY_KP8, QT_TRANSLATE_NOOP("KeyNames", "Num 8")},
    {KEY_KP9, QT_TRANSLATE_NOOP("KeyNames", "Num 9")},
    {KEY_KPDOT, QT_TRANSLATE_NOOP("KeyNames", "Num .")},
    {KEY_KPPLUS, QT_TRANSLATE_NOOP("KeyNames", "Num +")},
    {KEY_KPMINUS, QT_TRANSLATE_NOOP("KeyNames", "Num −")},
    {KEY_KPASTERISK, QT_TRANSLATE_NOOP("KeyNames", "Num *")},
    {KEY_KPSLASH, QT_TRANSLATE_NOOP("KeyNames", "Num /")},
    {KEY_KPENTER, QT_TRANSLATE_NOOP("KeyNames", "Num Enter")},
    {KEY_NUMLOCK, "Num Lock"},

    {KEY_INSERT, "Insert"}, {KEY_DELETE, "Delete"}, {KEY_HOME, "Home"},
    {KEY_END, "End"}, {KEY_PAGEUP, "Page Up"}, {KEY_PAGEDOWN, "Page Down"},
    {KEY_UP, "↑"}, {KEY_DOWN, "↓"}, {KEY_LEFT, "←"}, {KEY_RIGHT, "→"},
    {KEY_SYSRQ, "Print Screen"}, {KEY_SCROLLLOCK, "Scroll Lock"},
    {KEY_PAUSE, "Pause"}, {KEY_MENU, "Menu"},
};

const QHash<int, QString> &table()
{
    static const QHash<int, QString> map = [] {
        QHash<int, QString> m;
        for (const Named &n : kNames) {
            m.insert(n.code, QCoreApplication::translate("KeyNames", n.name));
        }
        return m;
    }();
    return map;
}

} // namespace

bool isNumpadKey(int code)
{
    switch (code) {
    case KEY_KP0: case KEY_KP1: case KEY_KP2: case KEY_KP3: case KEY_KP4:
    case KEY_KP5: case KEY_KP6: case KEY_KP7: case KEY_KP8: case KEY_KP9:
    case KEY_KPDOT: case KEY_KPENTER: case KEY_KPPLUS: case KEY_KPMINUS:
    case KEY_KPASTERISK: case KEY_KPSLASH:
        return true;
    default:
        return false;
    }
}

QString keyName(int code)
{
    const auto it = table().constFind(code);
    if (it != table().constEnd()) {
        return *it;
    }
    return QCoreApplication::translate("KeyNames", "Key %1").arg(code);
}

QString comboName(int code, int mods)
{
    QStringList parts;
    if (mods & ModCtrl)  parts << QStringLiteral("Ctrl");
    if (mods & ModAlt)   parts << QStringLiteral("Alt");
    if (mods & ModShift) parts << QStringLiteral("Shift");
    if (mods & ModMeta)  parts << QStringLiteral("Meta");
    parts << keyName(code);
    return parts.join(QStringLiteral(" + "));
}

QString comboText(const QString &combo)
{
    int code = 0;
    int mods = 0;
    return !combo.isEmpty() && parseCombo(combo, &code, &mods) ? comboName(code, mods) : QString();
}

QString comboToString(int code, int mods)
{
    if (code <= 0) {
        return {};
    }

    QStringList parts;
    if (mods & ModCtrl)  parts << QStringLiteral("ctrl");
    if (mods & ModAlt)   parts << QStringLiteral("alt");
    if (mods & ModShift) parts << QStringLiteral("shift");
    if (mods & ModMeta)  parts << QStringLiteral("meta");
    parts << QString::number(code);
    return parts.join(QLatin1Char('+'));
}

bool parseCombo(const QString &text, int *code, int *mods)
{
    if (text.isEmpty()) {
        return false;
    }

    int outCode = 0;
    int outMods = ModNone;

    const QStringList parts = text.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString token = part.trimmed().toLower();
        if (token == QLatin1String("ctrl")) {
            outMods |= ModCtrl;
        } else if (token == QLatin1String("alt")) {
            outMods |= ModAlt;
        } else if (token == QLatin1String("shift")) {
            outMods |= ModShift;
        } else if (token == QLatin1String("meta")) {
            outMods |= ModMeta;
        } else {
            bool ok = false;
            const int value = token.toInt(&ok);
            if (!ok || value <= 0) {
                return false;
            }
            outCode = value;
        }
    }

    if (outCode <= 0) {
        return false;
    }

    if (code) *code = outCode;
    if (mods) *mods = outMods;
    return true;
}

} // namespace sp
