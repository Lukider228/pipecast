#!/usr/bin/env bash
# Собирает Pipecast и ставит его в меню приложений — без root,
# всё уезжает в ~/.local.
#
#   ./scripts/install.sh              собрать и установить
#   ./scripts/install.sh --uninstall  удалить
#
# Виртуальный микрофон ставится отдельно (scripts/install-virtual-mic.sh
# или кнопкой в самом приложении) — он трогает PipeWire и требует
# перезапуска звукового сервера.

set -euo pipefail

ROOT="$(dirname "$(readlink -f "$0")")/.."
PREFIX="${PREFIX:-$HOME/.local}"

BIN_DIR="$PREFIX/bin"
APP_DIR="$PREFIX/share/applications"
ICON_ROOT="$PREFIX/share/icons/hicolor"
DATA_DIR="$PREFIX/share/pipecast"

DESKTOP_FILE="io.github.pipecast.desktop"

info() { printf '\033[1;32m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m==>\033[0m %s\n' "$*"; }
die()  { printf '\033[1;31m==>\033[0m %s\n' "$*" >&2; exit 1; }

refresh_caches() {
    # Без этого Plasma не увидит ни новую иконку, ни новый пункт меню.
    if command -v gtk-update-icon-cache >/dev/null; then
        gtk-update-icon-cache -q -t -f "$ICON_ROOT" 2>/dev/null || true
    fi
    if command -v update-desktop-database >/dev/null; then
        update-desktop-database -q "$APP_DIR" 2>/dev/null || true
    fi
    if command -v kbuildsycoca6 >/dev/null; then
        kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
    fi
}

# ---------------------------------------------------------------------------
# Удаление
# ---------------------------------------------------------------------------
if [[ "${1:-}" == "--uninstall" ]]; then
    rm -f "$BIN_DIR/pipecast"
    rm -f "$APP_DIR/$DESKTOP_FILE"
    rm -rf "$DATA_DIR"
    find "$ICON_ROOT" -name 'pipecast.*' -delete 2>/dev/null || true
    refresh_caches
    info "Pipecast удалён из меню и из $PREFIX."
    warn "Виртуальный микрофон остался. Убрать: ./scripts/install-virtual-mic.sh --uninstall"
    warn "Настройки и точки старта остались в ~/.config/pipecast*."
    exit 0
fi

# ---------------------------------------------------------------------------
# Сборка
# ---------------------------------------------------------------------------
BINARY=""

if command -v cmake >/dev/null; then
    info "Сборка через cmake"
    cmake -S "$ROOT" -B "$ROOT/build" -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
    cmake --build "$ROOT/build" -j"$(nproc)"
    BINARY="$ROOT/build/bin/pipecast"
    [[ -x "$BINARY" ]] || BINARY="$ROOT/build/pipecast"
else
    warn "cmake не найден, собираю запасным скриптом"
    bash "$ROOT/scripts/build-without-cmake.sh" >/dev/null
    BINARY="$ROOT/build-manual/pipecast"
fi

[[ -x "$BINARY" ]] || die "Сборка не дала исполняемого файла"

# ---------------------------------------------------------------------------
# Установка
# ---------------------------------------------------------------------------
info "Ставлю в $PREFIX"

install -Dm755 "$BINARY" "$BIN_DIR/pipecast"

# Скрипт установки виртуального микрофона и его systemd-юниты.
# Раскладка scripts/ + systemd/ сохраняется: скрипт ищет юниты в соседней
# папке относительно себя.
install -Dm755 "$ROOT/scripts/install-virtual-mic.sh" \
               "$DATA_DIR/scripts/install-virtual-mic.sh"
for unit in pipecast-virtualmic pipecast-micbridge; do
    install -Dm755 "$ROOT/systemd/$unit"         "$DATA_DIR/systemd/$unit"
    install -Dm644 "$ROOT/systemd/$unit.service" "$DATA_DIR/systemd/$unit.service"
done

# --- иконки ----------------------------------------------------------------
# Подробный вариант для крупных размеров, упрощённый для мелких:
# на 16–32 px столбики вейвформы и метка старта схлопываются в грязь.
install -Dm644 "$ROOT/data/icons/pipecast.svg" \
               "$ICON_ROOT/scalable/apps/pipecast.svg"

if command -v rsvg-convert >/dev/null; then
    for size in 16 22 24 32; do
        install -d "$ICON_ROOT/${size}x${size}/apps"
        rsvg-convert -w "$size" -h "$size" \
            "$ROOT/data/icons/pipecast-small.svg" \
            -o "$ICON_ROOT/${size}x${size}/apps/pipecast.png"
    done
    for size in 48 64 128 256; do
        install -d "$ICON_ROOT/${size}x${size}/apps"
        rsvg-convert -w "$size" -h "$size" \
            "$ROOT/data/icons/pipecast.svg" \
            -o "$ICON_ROOT/${size}x${size}/apps/pipecast.png"
    done
else
    warn "rsvg-convert не найден — ставлю только векторную иконку."
fi

# --- пункт меню ------------------------------------------------------------
install -Dm644 "$ROOT/data/$DESKTOP_FILE" "$APP_DIR/$DESKTOP_FILE"

refresh_caches

# ---------------------------------------------------------------------------
info "Готово."

if [[ ":$PATH:" != *":$BIN_DIR:"* ]]; then
    warn "$BIN_DIR не в PATH — из меню запустится, из терминала нет."
    warn "Добавь в ~/.config/fish/config.fish:  fish_add_path $BIN_DIR"
fi

# Скрипты запущенного виртуального микрофона живут отдельно, в libexec,
# и запускаются оттуда службой. Раньше install.sh их не трогал: правка
# в systemd/pipecast-virtualmic попадала только в share/, а работал
# по-прежнему старый файл — выглядело как «правка не подействовала».
LIBEXEC_DIR="$PREFIX/libexec/pipecast"
if [[ -f "$LIBEXEC_DIR/pipecast-virtualmic" ]]; then
    changed=0
    for unit in pipecast-virtualmic pipecast-micbridge; do
        if ! cmp -s "$ROOT/systemd/$unit" "$LIBEXEC_DIR/$unit"; then
            install -Dm755 "$ROOT/systemd/$unit" "$LIBEXEC_DIR/$unit"
            changed=1
        fi
    done

    if [[ "$changed" -eq 1 ]]; then
        echo
        # Перезапуск делаем НЕ сами: он на секунду обрывает микрофон, а
        # человек может быть в разговоре прямо сейчас.
        warn "Скрипты виртуального микрофона обновлены."
        warn "Чтобы правки подействовали, перезапусти службу — но не в эфире:"
        warn "    systemctl --user restart pipecast-virtualmic"
    fi
fi

if [[ ! -f "$HOME/.config/systemd/user/pipecast-virtualmic.service" ]]; then
    echo
    warn "Виртуальный микрофон ещё не установлен."
    warn "В приложении: Настройки → Микрофон → «Установить виртуальный микрофон»."
    warn "Либо из терминала:  ./scripts/install-virtual-mic.sh"
fi

echo
echo "Ищи «Pipecast» в меню приложений."
