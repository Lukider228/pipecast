#!/usr/bin/env bash
# Builds Pipecast and puts it into the application menu — no root needed,
# everything goes into ~/.local.
#
#   ./scripts/install.sh              build and install
#   ./scripts/install.sh --uninstall  remove
#
# The virtual microphone and the service of the keys are installed separately, by
# buttons in the application itself or by scripts/install-virtual-mic.sh and
# scripts/install-hotkeyd.sh: they are services of their own, and live on without
# the program.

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
    # Without this Plasma sees neither the new icon nor the new menu entry.
    if command -v gtk-update-icon-cache >/dev/null; then
        gtk-update-icon-cache -q -t -f "$ICON_ROOT" 2>/dev/null || true
    fi
    if command -v update-desktop-database >/dev/null; then
        update-desktop-database -q "$APP_DIR" 2>/dev/null || true
    fi
    if command -v kbuildsycoca6 >/dev/null; then
        kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
    fi
    # The panel reads its icons once and keeps them. This tells it to look
    # again; without it the old icon stays there until the next log-in.
    if command -v dbus-send >/dev/null; then
        for group in 0 3; do
            dbus-send --session --type=signal /KIconLoader \
                org.kde.KIconLoader.iconChanged "int32:$group" 2>/dev/null || true
        done
    fi
}

# ---------------------------------------------------------------------------
# Removal
# ---------------------------------------------------------------------------
if [[ "${1:-}" == "--uninstall" ]]; then
    rm -f "$BIN_DIR/pipecast"
    rm -f "$APP_DIR/$DESKTOP_FILE"
    # And the entry that starts it with the session, if there is one.
    rm -f "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/$DESKTOP_FILE"
    rm -rf "$DATA_DIR"
    find "$ICON_ROOT" -name 'pipecast.*' -delete 2>/dev/null || true
    refresh_caches
    info "Pipecast has been removed from the menu and from $PREFIX."
    warn "The virtual microphone is still there. To remove it: ./scripts/install-virtual-mic.sh --uninstall"
    if [[ -f /etc/systemd/system/pipecast-hotkeyd.service ]]; then
        warn "So is the key service. To remove it: sudo ./scripts/install-hotkeyd.sh --uninstall"
    fi
    warn "The settings and cue points are still in ~/.config/pipecast*."
    exit 0
fi

# ---------------------------------------------------------------------------
# The build
# ---------------------------------------------------------------------------
BINARY=""

if command -v cmake >/dev/null; then
    info "Building with cmake"
    cmake -S "$ROOT" -B "$ROOT/build" -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
    cmake --build "$ROOT/build" -j"${JOBS:-$(nproc)}"
    BINARY="$ROOT/build/bin/pipecast"
    [[ -x "$BINARY" ]] || BINARY="$ROOT/build/pipecast"
else
    die "cmake is needed for the build; the list of what else is, is in README.md"
fi

[[ -x "$BINARY" ]] || die "The build produced no executable"

# ---------------------------------------------------------------------------
# Installation
# ---------------------------------------------------------------------------
info "Installing into $PREFIX"

install -Dm755 "$BINARY" "$BIN_DIR/pipecast"

# The virtual microphone's install script and its systemd units.
# The scripts/ + systemd/ layout is preserved: the script looks for the
# units in a folder next to itself.
install -Dm755 "$ROOT/scripts/install-virtual-mic.sh" \
               "$DATA_DIR/scripts/install-virtual-mic.sh"
for unit in pipecast-virtualmic pipecast-micbridge; do
    install -Dm755 "$ROOT/systemd/$unit"         "$DATA_DIR/systemd/$unit"
    install -Dm644 "$ROOT/systemd/$unit.service" "$DATA_DIR/systemd/$unit.service"
done

# The key service is put in its place by the program, on request and with the
# system's own question for the password: it runs as root. Here it only lies ready.
# It used to be found nowhere but in the source, and that is often gone by then.
install -Dm755 "$(dirname "$BINARY")/pipecast-hotkeyd" "$DATA_DIR/bin/pipecast-hotkeyd"
install -Dm755 "$ROOT/scripts/install-hotkeyd.sh" "$DATA_DIR/scripts/install-hotkeyd.sh"
install -Dm644 "$ROOT/systemd/pipecast-hotkeyd.service" "$DATA_DIR/systemd/pipecast-hotkeyd.service"

# --- the icons -------------------------------------------------------------
# The detailed version for the large sizes, the simplified one for the
# small: at 16–32 px the waveform bars and the cue marker collapse into
# mush.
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
    warn "rsvg-convert not found — installing the vector icon only."
fi

# --- the menu entry --------------------------------------------------------
install -Dm644 "$ROOT/data/$DESKTOP_FILE" "$APP_DIR/$DESKTOP_FILE"

refresh_caches

# ---------------------------------------------------------------------------
info "Done."

if [[ ":$PATH:" != *":$BIN_DIR:"* ]]; then
    warn "$BIN_DIR is not in PATH — it will start from the menu but not from a terminal."
    warn "Add to ~/.config/fish/config.fish:  fish_add_path $BIN_DIR"
fi

# The scripts of a running virtual microphone live apart, in libexec, and
# are started from there by the service. install.sh used not to touch
# them: an edit in systemd/pipecast-virtualmic reached share/ only, while
# the old file kept running — it looked like "the edit had no effect".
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
        # We do NOT restart it ourselves: that cuts the microphone off for
        # a second, and the person may be in a conversation right now.
        warn "The virtual microphone's scripts have been updated."
        warn "For the changes to take effect, restart the service — but not while on air:"
        warn "    systemctl --user restart pipecast-virtualmic"
    fi
fi

if [[ ! -f "$HOME/.config/systemd/user/pipecast-virtualmic.service" ]]; then
    echo
    warn "The virtual microphone is not installed yet. Pipecast offers it by itself"
    warn "the first time it starts, and in Settings → Program → The first steps."
    warn "Or from a terminal:  ./scripts/install-virtual-mic.sh"
fi

echo
echo "Look for \"Pipecast\" in the application menu."
