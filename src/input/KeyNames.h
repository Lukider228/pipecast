#pragma once

#include <QString>

namespace sp {

/// Modifiers exactly as pipecast-hotkeyd sends them.
/// The values must match enum Mods in src/hotkeyd/main.cpp.
enum KeyMods {
    ModNone  = 0,
    ModShift = 1 << 0,
    ModCtrl  = 1 << 1,
    ModAlt   = 1 << 2,
    ModMeta  = 1 << 3,
};

/// The id of a "play this particular sound" action: "sound:/path/to/file".
/// General actions ("stop-all" and the rest) live without a prefix.
inline constexpr const char *kSoundActionPrefix = "sound:";
/// The action that silences everything.
inline constexpr const char *kStopAllAction = "stop-all";

/// Is this a key from the numeric keypad?
///
/// At the /dev/input level Num Lock changes nothing: the same code arrives
/// either way, and "0 or Insert" is decided by a layer above. So deciding
/// whether to fire with Num Lock off is left to us — and for that we have
/// to know the key is on the numpad.
bool isNumpadKey(int code);

/// A readable name for an evdev key code: 82 → "Num 0".
/// An unknown code is shown as "Key 245" — better that than nothing.
QString keyName(int code);

/// The full name of a combination: "Ctrl + Num 0".
QString comboName(int code, int mods);
/// The same for one as it is kept in the settings. Empty if it is none.
QString comboText(const QString &combo);

/// The string kept in the settings, for example "ctrl+82". Parsed back by
/// parseCombo(). The format is deliberately simple and human-readable:
/// people do look into the config by hand now and then.
QString comboToString(int code, int mods);
bool    parseCombo(const QString &text, int *code, int *mods);

} // namespace sp
