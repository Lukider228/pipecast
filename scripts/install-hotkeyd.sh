#!/usr/bin/env bash
#
# Installs pipecast-hotkeyd, the pass-through hotkey service.
#
# What it is for and what it costs, briefly:
#
#   A Wayland compositor, when it assigns a global key, TAKES it for
#   itself. Bind "stop all sounds" to Num 0 and the zero stops typing
#   anywhere in the system. This service reads /dev/input and only
#   REPORTS a press, so the key still reaches the focused window.
#
#   The cost: reading /dev/input means access to everything you type.
#   That is why the service is a separate program with no Qt and no
#   network, and the only key codes it gives out are the ones you
#   assigned yourself. The source is src/hotkeyd/main.cpp, about three
#   hundred lines, readable in full.
#
# Usage:
#   sudo ./scripts/install-hotkeyd.sh              install
#   sudo ./scripts/install-hotkeyd.sh --status     how it is doing
#   sudo ./scripts/install-hotkeyd.sh --uninstall  remove

set -euo pipefail

ROOT="$(dirname "$(readlink -f "$0")")/.."
LIBEXEC="/usr/local/libexec/pipecast"
UNIT_DIR="/etc/systemd/system"
UNIT="pipecast-hotkeyd.service"

bold()  { printf '\033[1;32m==>\033[0m %s\n' "$*"; }
warn()  { printf '\033[1;33m==>\033[0m %s\n' "$*"; }
die()   { printf '\033[1;31m==>\033[0m %s\n' "$*" >&2; exit 1; }

[ "$(id -u)" -eq 0 ] || die "Root is needed: sudo $0 $*"

# Installed for whoever called sudo rather than for root — otherwise the
# service would wait for a connection from a user who will never start
# Pipecast. pkexec, by which the program itself calls us, tells it otherwise.
TARGET_UID="${SUDO_UID:-${PKEXEC_UID:-}}"
TARGET_USER="$(id -nu "$TARGET_UID" 2>/dev/null || true)"

case "${1:-}" in
--status)
    systemctl status "$UNIT" --no-pager || true
    echo
    if [ -S /run/pipecast/hotkeyd.sock ]; then
        bold "The socket is in place:"
        ls -l /run/pipecast/hotkeyd.sock
    else
        warn "There is no socket — the service is not running."
    fi
    exit 0
    ;;
--uninstall)
    bold "Stopping the service"
    systemctl disable --now "$UNIT" 2>/dev/null || true
    rm -f "$UNIT_DIR/$UNIT"
    rm -f "$LIBEXEC/pipecast-hotkeyd"
    rmdir "$LIBEXEC" 2>/dev/null || true
    systemctl daemon-reload
    bold "Removed. The keyboard is no longer being read."
    exit 0
    ;;
esac

[ -n "$TARGET_UID" ] || die "Run it through sudo as your own user, not as bare root."

# Beside an installed copy, or in the source after a build.
BINARY="$ROOT/bin/pipecast-hotkeyd"
[ -x "$BINARY" ] || BINARY="$ROOT/build/bin/pipecast-hotkeyd"
[ -x "$BINARY" ] || BINARY="$ROOT/build/pipecast-hotkeyd"
[ -x "$BINARY" ] || die "Could not find a built pipecast-hotkeyd. First: cmake --build build"

bold "Installing the service for the user $TARGET_USER (uid $TARGET_UID)"

install -Dm755 "$BINARY" "$LIBEXEC/pipecast-hotkeyd"

# The uid is put into the unit: the service must talk to exactly one
# user, and that is decided here rather than at runtime.
sed "s|@UID@|$TARGET_UID|g" "$ROOT/systemd/$UNIT" > "$UNIT_DIR/$UNIT"
chmod 644 "$UNIT_DIR/$UNIT"

systemctl daemon-reload
# If the previous version was crashing, systemd may have hit the restart
# limit and refuses to start until it is reset. A reinstall should fix
# things rather than run into the traces of the previous breakage.
systemctl reset-failed "$UNIT" 2>/dev/null || true
systemctl enable "$UNIT"
# restart specifically, not "enable --now": that one starts the service
# only if it is stopped and says nothing if it is already running. A
# reinstall then copies the new binary while the old one keeps running in
# memory — and the changes look as though they had no effect.
systemctl restart "$UNIT"

sleep 1
if systemctl is-active --quiet "$UNIT"; then
    bold "Done, the service is running."
    echo
    echo "Next, in Pipecast: Settings → Keys,"
    echo "assign whatever keys you need there."
    echo
    echo "Remove it at any time: sudo $0 --uninstall"
else
    warn "The service did not come up. What happened:"
    systemctl status "$UNIT" --no-pager || true
    exit 1
fi
