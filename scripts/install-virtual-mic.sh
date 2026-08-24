#!/usr/bin/env bash
# Ставит виртуальный микрофон Pipecast как пару systemd-сервисов.
#
#   ./install-virtual-mic.sh [источник-микрофона]
#   ./install-virtual-mic.sh --uninstall
#   ./install-virtual-mic.sh --status
#
# Без аргумента берётся текущий источник по умолчанию (обычно
# easyeffects_source — тогда в эфир идёт голос уже после обработки).
#
# ВАЖНО: PipeWire здесь НЕ перезапускается. Прошлая версия скрипта его
# перезапускала, из-за чего падал EasyEffects и пользователь молча
# оставался без микрофона. Сервисы поднимаются поверх работающего
# звукового сервера, ничего не роняя.

set -euo pipefail

ROOT="$(dirname "$(readlink -f "$0")")/.."
PREFIX="${PREFIX:-$HOME/.local}"

LIBEXEC="$PREFIX/libexec/pipecast"
UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
CONFIG_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/pipecast"
SOURCE_FILE="$CONFIG_DIR/micsource"

OLD_PW_CONF="${XDG_CONFIG_HOME:-$HOME/.config}/pipewire/pipewire.conf.d/99-pipecast.conf"

SERVICES=(pipecast-virtualmic.service pipecast-micbridge.service)

info() { printf '\033[1;32m==>\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m==>\033[0m %s\n' "$*"; }
die()  { printf '\033[1;31m==>\033[0m %s\n' "$*" >&2; exit 1; }

# ---------------------------------------------------------------------------
# Состояние
# ---------------------------------------------------------------------------
if [[ "${1:-}" == "--status" ]]; then
    echo "Сервисы:"
    for unit in "${SERVICES[@]}"; do
        printf '  %-32s %s\n' "$unit" "$(systemctl --user is-active "$unit" 2>/dev/null || echo неактивен)"
    done
    echo
    echo "Устройства:"
    pactl list short sources 2>/dev/null | grep pipecast || echo "  виртуального микрофона нет"
    echo
    echo "Живой голос заведён:"
    pw-link -l 2>/dev/null | grep -q pipecast_passthru_out && echo "  да" || echo "  НЕТ"
    echo
    echo "Источник: $(cat "$SOURCE_FILE" 2>/dev/null || echo 'не задан')"
    exit 0
fi

# ---------------------------------------------------------------------------
# Удаление
# ---------------------------------------------------------------------------
if [[ "${1:-}" == "--uninstall" ]]; then
    systemctl --user disable --now "${SERVICES[@]}" 2>/dev/null || true
    rm -f "${SERVICES[@]/#/$UNIT_DIR/}"
    rm -rf "$LIBEXEC"
    systemctl --user daemon-reload
    info "Сервисы виртуального микрофона удалены."

    if [[ -f "$OLD_PW_CONF" ]]; then
        rm -f "$OLD_PW_CONF"
        warn "Убран и старый конфиг PipeWire. Узлы из него исчезнут после"
        warn "перезахода в систему — перезапускать PipeWire ради этого не надо."
    fi
    exit 0
fi

# ---------------------------------------------------------------------------
# Установка
# ---------------------------------------------------------------------------
command -v pw-loopback >/dev/null || die "pw-loopback не найден — PipeWire не установлен?"
command -v pactl >/dev/null || die "pactl не найден."

# --- выбираем реальный микрофон -------------------------------------------
SOURCE="${1:-}"

# Предпочитаем обработанный источник, если он есть.
#
# Системный микрофон по умолчанию — это железка, сырой звук без шумодава.
# Человек при этом слушает себя через EasyEffects и уверен, что собеседники
# слышат то же самое. Они слышат стук клавиатуры. Так и случилось: полгода
# в эфир шёл необработанный звук, и заметили это только со слов друга.
#
# Молча подменять не будем — скажем вслух, что и почему выбрали.
if [[ -z "$SOURCE" ]]; then
    for processed in easyeffects_source; do
        if pactl list short sources 2>/dev/null | awk '{print $2}' | grep -qx "$processed"; then
            SOURCE="$processed"
            info "Найден обработанный источник «$processed» — беру его."
            info "В эфир пойдёт голос после обработки, как ты слышишь себя сам."
            info "Нужна железка напрямую? Переустанови с явным именем:"
            info "    $0 alsa_input.…"
            break
        fi
    done
fi

[[ -n "$SOURCE" ]] || SOURCE="$(pactl get-default-source 2>/dev/null || true)"

[[ -n "$SOURCE" ]] || die "Не удалось определить микрофон."
[[ "$SOURCE" != "pipecast_mic" ]] || die \
"Источником выбран сам виртуальный микрофон Pipecast — получилась бы петля.
     Укажи настоящий микрофон явно, например:
       $0 easyeffects_source"

info "Реальный микрофон: $SOURCE"

mkdir -p "$CONFIG_DIR"
printf '%s\n' "$SOURCE" > "$SOURCE_FILE"

# --- старый конфиг PipeWire ------------------------------------------------
# Он создавал те же узлы при старте сессии. Оставить его — значит получить
# после перезахода два комплекта устройств и удвоенный голос.
if [[ -f "$OLD_PW_CONF" ]]; then
    rm -f "$OLD_PW_CONF"
    warn "Удалён старый конфиг $OLD_PW_CONF (иначе после перезахода"
    warn "устройства задвоились бы)."
fi

# --- ставим скрипты и юниты ------------------------------------------------
install -Dm755 "$ROOT/systemd/pipecast-virtualmic" "$LIBEXEC/pipecast-virtualmic"
install -Dm755 "$ROOT/systemd/pipecast-micbridge"  "$LIBEXEC/pipecast-micbridge"

mkdir -p "$UNIT_DIR"
for unit in "${SERVICES[@]}"; do
    sed "s|@LIBEXEC@|$LIBEXEC|g" "$ROOT/systemd/$unit" > "$UNIT_DIR/$unit"
done

systemctl --user daemon-reload

# --- не задваиваем устройства ----------------------------------------------
# Если узлы уже есть от старого конфига, поднимать сервисы прямо сейчас
# нельзя: получится два виртуальных микрофона и двойной голос.
if pactl list short sources 2>/dev/null | awk '{print $2}' | grep -qx pipecast_mic \
   && ! systemctl --user is-active --quiet pipecast-virtualmic.service; then
    systemctl --user enable "${SERVICES[@]}" >/dev/null 2>&1
    warn "Виртуальный микрофон уже поднят старым способом и сейчас работает."
    warn "Сервисы включены и подхватят его после перезахода в систему."
    warn "Переключиться прямо сейчас нельзя, не перезапустив PipeWire,"
    warn "а этот перезапуск как раз и роняет EasyEffects."
    exit 0
fi

info "Запускаю сервисы (PipeWire не трогаем)"
systemctl --user enable --now "${SERVICES[@]}"

# --- проверяем -------------------------------------------------------------
for _ in $(seq 1 20); do
    sleep 0.5
    pactl list short sources 2>/dev/null | awk '{print $2}' | grep -qx pipecast_mic && break
done

echo
if pactl list short sources 2>/dev/null | awk '{print $2}' | grep -qx pipecast_mic; then
    info "Устройство «Pipecast Microphone» поднято."
else
    die "Микрофон не появился. Смотри: systemctl --user status pipecast-virtualmic"
fi

for _ in $(seq 1 20); do
    sleep 0.5
    pw-link -l 2>/dev/null | grep -q pipecast_passthru_out && break
done

if pw-link -l 2>/dev/null | grep -q pipecast_passthru_out; then
    info "Живой голос заведён в виртуальный микрофон."
else
    warn "Голос пока не заведён — источник '$SOURCE' не запущен?"
    warn "Мост сам подключится, как только источник появится."
fi

cat <<EOF

Что дальше:
  • В Discord / игре выбери устройство ввода "Pipecast Microphone".
  • Проверить состояние:  $0 --status
  • Убрать целиком:       $0 --uninstall

EOF
