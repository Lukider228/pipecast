#!/usr/bin/env bash
# Installs the Pipecast virtual microphone as a pair of systemd services.
#
#   ./install-virtual-mic.sh [microphone-source]
#   ./install-virtual-mic.sh --uninstall
#   ./install-virtual-mic.sh --status
#
# With no argument the current default source is taken (usually
# easyeffects_source — then the voice goes on the air already processed).
#
# IMPORTANT: PipeWire is NOT restarted here. The previous version of this
# script restarted it, which brought EasyEffects down and silently left the
# user without a microphone. The services come up on top of a running audio
# server without knocking anything over.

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
# Status
# ---------------------------------------------------------------------------
if [[ "${1:-}" == "--status" ]]; then
    echo "Services:"
    for unit in "${SERVICES[@]}"; do
        printf '  %-32s %s\n' "$unit" "$(systemctl --user is-active "$unit" 2>/dev/null || echo inactive)"
    done
    echo
    echo "Devices:"
    pactl list short sources 2>/dev/null | grep pipecast || echo "  there is no virtual microphone"
    echo
    echo "Live voice hooked up:"
    pw-link -l 2>/dev/null | grep -q pipecast_passthru_out && echo "  yes" || echo "  NO"
    echo
    echo "Source: $(cat "$SOURCE_FILE" 2>/dev/null || echo 'not set')"
    exit 0
fi

# ---------------------------------------------------------------------------
# Removal
# ---------------------------------------------------------------------------
if [[ "${1:-}" == "--uninstall" ]]; then
    systemctl --user disable --now "${SERVICES[@]}" 2>/dev/null || true
    rm -f "${SERVICES[@]/#/$UNIT_DIR/}"
    rm -rf "$LIBEXEC"
    systemctl --user daemon-reload
    info "The virtual microphone services have been removed."

    if [[ -f "$OLD_PW_CONF" ]]; then
        rm -f "$OLD_PW_CONF"
        warn "The old PipeWire config has been removed too. Its nodes will be gone"
        warn "after you log back in — there is no need to restart PipeWire for that."
    fi
    exit 0
fi

# ---------------------------------------------------------------------------
# Installation
# ---------------------------------------------------------------------------
command -v pw-loopback >/dev/null || die "pw-loopback not found — is PipeWire installed?"
command -v pactl >/dev/null || die "pactl not found."

# --- choosing the real microphone ------------------------------------------
SOURCE="${1:-}"

# We prefer a processed source if there is one.
#
# The system's default microphone is the hardware: raw audio with no noise
# suppression. Meanwhile the user listens to themselves through EasyEffects
# and is sure the other end hears the same. What they hear is the clatter of
# a keyboard. That is exactly what happened: for six months unprocessed
# audio went on the air, and it was noticed only when a friend said so.
#
# We will not substitute silently — we say out loud what was chosen and why.
if [[ -z "$SOURCE" ]]; then
    for processed in easyeffects_source; do
        if pactl list short sources 2>/dev/null | awk '{print $2}' | grep -qx "$processed"; then
            SOURCE="$processed"
            info "Found a processed source \"$processed\" — taking it."
            info "The voice on the air will be the processed one, as you hear yourself."
            info "Want the hardware directly? Reinstall with an explicit name:"
            info "    $0 alsa_input.…"
            break
        fi
    done
fi

[[ -n "$SOURCE" ]] || SOURCE="$(pactl get-default-source 2>/dev/null || true)"

[[ -n "$SOURCE" ]] || die "The microphone could not be determined."
[[ "$SOURCE" != "pipecast_mic" ]] || die \
"Pipecast's own virtual microphone has been chosen as the source — that would make a loop.
     Name a real microphone explicitly, for example:
       $0 easyeffects_source"

info "Real microphone: $SOURCE"

mkdir -p "$CONFIG_DIR"
printf '%s\n' "$SOURCE" > "$SOURCE_FILE"

# --- the old PipeWire config -----------------------------------------------
# It created the same nodes when the session started. Leaving it means two
# sets of devices and a doubled voice after the next log-in.
if [[ -f "$OLD_PW_CONF" ]]; then
    rm -f "$OLD_PW_CONF"
    warn "The old config $OLD_PW_CONF has been removed (otherwise the devices"
    warn "would have doubled up after the next log-in)."
fi

# --- installing the scripts and units --------------------------------------
install -Dm755 "$ROOT/systemd/pipecast-virtualmic" "$LIBEXEC/pipecast-virtualmic"
install -Dm755 "$ROOT/systemd/pipecast-micbridge"  "$LIBEXEC/pipecast-micbridge"

mkdir -p "$UNIT_DIR"
for unit in "${SERVICES[@]}"; do
    sed "s|@LIBEXEC@|$LIBEXEC|g" "$ROOT/systemd/$unit" > "$UNIT_DIR/$unit"
done

systemctl --user daemon-reload

# --- no doubled devices ----------------------------------------------------
# If the nodes are already there from the old config, the services must not
# be brought up right now: that would give two virtual microphones and a
# doubled voice.
if pactl list short sources 2>/dev/null | awk '{print $2}' | grep -qx pipecast_mic \
   && ! systemctl --user is-active --quiet pipecast-virtualmic.service; then
    systemctl --user enable "${SERVICES[@]}" >/dev/null 2>&1
    warn "The virtual microphone is already up the old way and is running now."
    warn "The services are enabled and will take it over after the next log-in."
    warn "Switching over right now would take a PipeWire restart,"
    warn "and that restart is exactly what brings EasyEffects down."
    exit 0
fi

info "Starting the services (PipeWire is left alone)"
# The bridge need not wait as it does at the start of a session, see there.
touch "${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/pipecast-bridge-now" 2>/dev/null || true
systemctl --user enable --now "${SERVICES[@]}"

# --- checking --------------------------------------------------------------
for _ in $(seq 1 20); do
    sleep 0.5
    pactl list short sources 2>/dev/null | awk '{print $2}' | grep -qx pipecast_mic && break
done

echo
if pactl list short sources 2>/dev/null | awk '{print $2}' | grep -qx pipecast_mic; then
    info "The \"Pipecast Microphone\" device is up."
else
    die "The microphone did not appear. Look at: systemctl --user status pipecast-virtualmic"
fi

for _ in $(seq 1 20); do
    sleep 0.5
    pw-link -l 2>/dev/null | grep -q pipecast_passthru_out && break
done

if pw-link -l 2>/dev/null | grep -q pipecast_passthru_out; then
    info "The live voice is hooked into the virtual microphone."
else
    warn "The voice is not hooked up yet — is the source '$SOURCE' not running?"
    warn "The bridge will connect by itself as soon as the source appears."
fi

cat <<EOF

What next:
  • In Discord or a game, choose the input device "Pipecast Microphone".
  • Check the status:  $0 --status
  • Remove it all:     $0 --uninstall

EOF
