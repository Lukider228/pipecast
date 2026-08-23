#pragma once

#include <QString>

namespace sp {

/// Модификаторы в том виде, в каком их присылает pipecast-hotkeyd.
/// Значения должны совпадать с enum Mods в src/hotkeyd/main.cpp.
enum KeyMods {
    ModNone  = 0,
    ModShift = 1 << 0,
    ModCtrl  = 1 << 1,
    ModAlt   = 1 << 2,
    ModMeta  = 1 << 3,
};

/// Идентификатор действия «сыграть вот этот звук»: «sound:/путь/к/файлу».
/// Общие действия («stop-all» и прочие) живут без префикса.
inline constexpr const char *kSoundActionPrefix = "sound:";

/// Клавиша с цифрового блока?
///
/// На уровне /dev/input Num Lock ничего не меняет: код приходит один и
/// тот же, а «0 или Insert» решает раскладка слоем выше. Поэтому решать,
/// стрелять ли при выключенном Num Lock, приходится нам самим — а для
/// этого надо знать, что клавиша с нампада.
bool isNumpadKey(int code);

/// Читаемое имя клавиши по коду evdev: 82 → «Num 0».
/// Незнакомый код показывается как «Клавиша 245» — лучше так, чем пусто.
QString keyName(int code);

/// Полное имя сочетания: «Ctrl + Num 0».
QString comboName(int code, int mods);

/// Строка для хранения в настройках, например «ctrl+82». Разбирается
/// обратно parseCombo(). Формат нарочно простой и человекочитаемый:
/// в конфиг иногда заглядывают руками.
QString comboToString(int code, int mods);
bool    parseCombo(const QString &text, int *code, int *mods);

} // namespace sp
