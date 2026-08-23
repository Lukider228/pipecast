#!/usr/bin/env bash
#
# Ставит pipecast-hotkeyd — службу сквозных горячих клавиш.
#
# Зачем она нужна и чем платит, коротко:
#
#   Композитор Wayland, назначая глобальную клавишу, ЗАБИРАЕТ её себе.
#   Повесил «стоп всех звуков» на Num 0 — и ноль перестал печататься во
#   всей системе. Эта служба читает /dev/input и о нажатии только
#   СООБЩАЕТ, поэтому клавиша продолжает доходить до окна с фокусом.
#
#   Цена: чтение /dev/input — это доступ ко всему, что ты набираешь.
#   Поэтому служба вынесена в отдельную программу без Qt и без сети, а
#   наружу отдаёт только те коды клавиш, которые ты сам назначил.
#   Исходник — src/hotkeyd/main.cpp, около трёхсот строк, читается целиком.
#
# Использование:
#   sudo ./scripts/install-hotkeyd.sh              поставить
#   sudo ./scripts/install-hotkeyd.sh --status     как оно там
#   sudo ./scripts/install-hotkeyd.sh --uninstall  снести

set -euo pipefail

ROOT="$(dirname "$(readlink -f "$0")")/.."
LIBEXEC="/usr/local/libexec/pipecast"
UNIT_DIR="/etc/systemd/system"
UNIT="pipecast-hotkeyd.service"

bold()  { printf '\033[1;32m==>\033[0m %s\n' "$*"; }
warn()  { printf '\033[1;33m==>\033[0m %s\n' "$*"; }
die()   { printf '\033[1;31m==>\033[0m %s\n' "$*" >&2; exit 1; }

[ "$(id -u)" -eq 0 ] || die "Нужен root: sudo $0 $*"

# Ставим для того, кто вызвал sudo, а не для root — иначе служба будет
# ждать подключения от пользователя, который никогда не запустит Pipecast.
TARGET_UID="${SUDO_UID:-}"
TARGET_USER="${SUDO_USER:-}"

case "${1:-}" in
--status)
    systemctl status "$UNIT" --no-pager || true
    echo
    if [ -S /run/pipecast/hotkeyd.sock ]; then
        bold "Сокет на месте:"
        ls -l /run/pipecast/hotkeyd.sock
    else
        warn "Сокета нет — служба не запущена."
    fi
    exit 0
    ;;
--uninstall)
    bold "Останавливаю службу"
    systemctl disable --now "$UNIT" 2>/dev/null || true
    rm -f "$UNIT_DIR/$UNIT"
    rm -f "$LIBEXEC/pipecast-hotkeyd"
    rmdir "$LIBEXEC" 2>/dev/null || true
    systemctl daemon-reload
    bold "Снесено. Клавиши больше не читаются."
    exit 0
    ;;
esac

[ -n "$TARGET_UID" ] || die "Запускай через sudo от своего пользователя, не под чистым root."

BINARY="$ROOT/build/bin/pipecast-hotkeyd"
[ -x "$BINARY" ] || BINARY="$ROOT/build/pipecast-hotkeyd"
[ -x "$BINARY" ] || die "Не нашёл собранный pipecast-hotkeyd. Сначала: cmake --build build"

bold "Ставлю службу для пользователя $TARGET_USER (uid $TARGET_UID)"

install -Dm755 "$BINARY" "$LIBEXEC/pipecast-hotkeyd"

# Подставляем uid в юнит: служба должна разговаривать ровно с одним
# пользователем, и это решается здесь, а не в рантайме.
sed "s|@UID@|$TARGET_UID|g" "$ROOT/systemd/$UNIT" > "$UNIT_DIR/$UNIT"
chmod 644 "$UNIT_DIR/$UNIT"

systemctl daemon-reload
# Если прошлая версия падала, systemd мог упереться в лимит перезапусков
# и отказывается стартовать до сброса. Переустановка должна чинить, а не
# упираться в след предыдущей поломки.
systemctl reset-failed "$UNIT" 2>/dev/null || true
systemctl enable "$UNIT"
# Именно restart, а не «enable --now»: тот запускает службу только если
# она стоит, а на уже работающей молчит. Переустановка при этом копирует
# новый бинарник, но в памяти продолжает крутиться старый — и правки
# выглядят как не подействовавшие.
systemctl restart "$UNIT"

sleep 1
if systemctl is-active --quiet "$UNIT"; then
    bold "Готово, служба работает."
    echo
    echo "Дальше — в Pipecast: Настройки → Клавиши,"
    echo "включи «Клавиши продолжают печататься» и назначь что нужно."
    echo
    echo "Снести в любой момент: sudo $0 --uninstall"
else
    warn "Служба не поднялась. Что случилось:"
    systemctl status "$UNIT" --no-pager || true
    exit 1
fi
