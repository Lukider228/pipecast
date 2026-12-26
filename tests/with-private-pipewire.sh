#!/usr/bin/env bash
#
# Runs a command inside a PipeWire of its own.
#
#   with-private-pipewire.sh <command> [arguments]
#
# The tests play sounds and make the microphone come and go. None of that may
# reach the real one: somebody may be in a conversation. So a second server is
# started in a temporary directory, with two silent outputs and without any
# hardware — WirePlumber's "policy" profile does not look for devices at all.
set -u

DIR="$(mktemp -d)"
chmod 700 "$DIR"
trap 'kill "${WP:-}" "${PW:-}" 2>/dev/null; wait 2>/dev/null; rm -rf "$DIR"' EXIT

# The trash is only used if the folder it lies in is there.
mkdir -p "$DIR/config/pipewire/pipewire.conf.d" "$DIR/data" "$DIR/home"
cat > "$DIR/config/pipewire/pipewire.conf.d/10-test.conf" <<'CONF'
context.objects = [
  { factory = adapter args = {
      factory.name = support.null-audio-sink  node.name = test_headphones
      media.class = Audio/Sink  audio.position = [ FL FR ]  priority.session = 1000 } }
  { factory = adapter args = {
      factory.name = support.null-audio-sink  node.name = pipecast_mic_sink
      media.class = Audio/Sink  audio.position = [ FL FR ]  priority.session = 10 } }
]
CONF

export XDG_RUNTIME_DIR="$DIR" PIPEWIRE_RUNTIME_DIR="$DIR"
export XDG_CONFIG_HOME="$DIR/config" XDG_STATE_HOME="$DIR/state" XDG_DATA_HOME="$DIR/data"
export XDG_CACHE_HOME="$DIR/cache" HOME="$DIR/home"
export DBUS_SESSION_BUS_ADDRESS="unix:path=$DIR/no-bus"
export PIPECAST_HOTKEYD_SOCKET="$DIR/hotkeyd.sock"
# Nothing here goes online by accident; whoever needs a site brings their own.
export PIPECAST_CATALOG_URL=http://127.0.0.1:9 PIPECAST_PICTURE_SITE=http://127.0.0.1:9
export PIPECAST_UPDATE_SITE=http://127.0.0.1:9
export PIPECAST_TEST_PIPEWIRE=1 QT_QPA_PLATFORM=offscreen
unset PIPEWIRE_REMOTE PULSE_SERVER

pipewire >"$DIR/pipewire.log" 2>&1 & PW=$!
for _ in $(seq 50); do [[ -S "$DIR/pipewire-0" ]] && break; sleep 0.1; done
wireplumber -p policy >"$DIR/wireplumber.log" 2>&1 & WP=$!
sleep 1

"$@"
