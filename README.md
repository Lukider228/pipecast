# Pipecast

A soundboard and system audio relay for PipeWire. Written for KDE Plasma on
Wayland, because after moving over from Windows it turned out that the
Soundpad I was used to does not exist here, and Soundux kept losing the
microphone in Discord in the middle of a conversation.

*Читать по-русски: [README.ru.md](README.ru.md).*

The program has two halves. The first is an ordinary soundboard: tiles of
sounds, categories, cue points, hotkeys. The second is a relay: it sends
whatever is playing on the computer into the microphone, and lets you choose
which applications go on the air and which do not.

## Why the microphone does not drop out

This is the main thing the whole project was started for, and the main
difference from what I used before.

Soundux creates and removes PipeWire virtual devices on the fly. While the
program is alive the device is there; the program restarts and the device
disappears for a second — and a client that was holding it open has lost its
input until you log back in.

Here the device is created not by the application but by a separate systemd
service. It comes up when you log in and lives until you log out. Pipecast
only connects its playback stream to it: close it, crash it, rebuild it,
rename it, and the microphone is still in place with your voice going
through it.

A second service hooks the live voice in. If the source disappears — because
EasyEffects restarted, say — the bridge deliberately fails instead of
grabbing the first device it can find, and systemd brings it back up. It
waits for the source to return on its own, with no human involved.

PipeWire is not restarted during installation. That matters more than it
sounds: the first version put a config into `pipewire.conf.d` and restarted
the audio server — which brought EasyEffects down, and the microphone died
silently until the people on the other end mentioned it.

## Installing

Dependencies on Arch and its derivatives:

```bash
sudo pacman -S --needed cmake extra-cmake-modules qt6-base qt6-tools kf6-kconfig kf6-kcoreaddons kf6-ki18n kf6-kwidgetsaddons kf6-kiconthemes kf6-knotifications pipewire ffmpeg
```

Build and install into `~/.local`, no root needed:

```bash
./scripts/install.sh
```

Then the virtual microphone, once:

```bash
./scripts/install-virtual-mic.sh
```

The script takes the current default source. If you use EasyEffects, that
will be its output, and all the processing is preserved. PipeWire is not
restarted, and nothing is interrupted.

After that, choose the input device **Pipecast Microphone** in Discord or in
a game.

To check that everything came up: `./scripts/install-virtual-mic.sh
--status`. To remove: `--uninstall` on either script.

## Using it

The sounds folder is set in the settings. Subfolders become tabs — and it
works both ways: create a folder in a file manager and a tab appears; rename
a tab in the program and the folder is renamed. Files can simply be copied
into the folder behind the program's back, and it picks them up.

The format is determined from the contents rather than the extension, so
files with no extension are read too.

**Double click** plays a sound, **right click** previews it in your own
headphones without sending it to the other end. Below the list are the
selected sound's volume, a waveform with cue points, and the playback
buttons.

**Cue points** are there so a long track does not have to be scrubbed every
time. A right click on the waveform places a named marker, and another click
on it makes it the default start — from then on the sound always begins
there.

**Editing mode** (the pencil on the toolbar) switches the tiles into a state
where they are dragged and renamed rather than fired. The order is saved. It
is a separate mode so that a click that slips does not rearrange sounds
during ordinary use.

The "To them" and "To me" volumes are linked by default — that way your own
volume tells you how loud it turned out at their end. The ⛓ button breaks
the link.

The red ☢ button multiplies the volume by six, and everything that does not
fit is clipped by the limiter. The result is not "louder", it is dirty
overdrive. It is not kept between runs — that sort of thing gets switched on
and forgotten.

### Hotkeys

Global keys go through `pipecast-hotkeyd`, a small service of its own:

```bash
sudo ./scripts/install-hotkeyd.sh
```

**The keys keep typing.** A key bound to "stop all sounds" fires the action
*and* still types its character, in any window. That is the whole reason the
service exists: a Wayland compositor, when it takes a global shortcut, keeps
the key for itself — bind Num 0 through the portal and the zero stops typing
anywhere in the system. That has already cost three keys once.

The service reads `/dev/input`, which is access to everything you type, so
it is a separate program: no Qt, no network, no dependency beyond libc,
one file you can read in one sitting
(`src/hotkeyd/main.cpp`). The only key codes it ever gives out are the ones
you assigned yourself, and it only talks to the user it was installed for.

Without the service the program works as before, just without pass-through
keys. Everything is assigned in **Settings → Keys**; individual sounds get
their keys from the tile menu in editing mode.

## The relay

The program's second half, on the button in the toolbar.

It sends the audio of applications into the microphone by splitting their
streams: an application keeps playing to the speakers while a copy goes to
the broadcast bus at the same time. That is the only way anyone can be
excluded — in the monitor of the system output everything is already mixed,
and Discord cannot be subtracted back out of it.

Excluding Discord is essential, or the people you are talking to will hear
their own echo. Nothing goes on the air until you switch it on by hand, so a
freshly started program never starts broadcasting without your knowledge.

The broadcast volume has a control of its own and depends on neither the
system volume nor the application's. "The same as in the speakers" cannot be
reproduced technically: PipeWire applies an application's volume at the
sink's input, while the links are taken from the output — that is, before
the control. The default was chosen by ear so that the other end hears
roughly what you do.

## What is inside

The engine is two independent PipeWire streams: one into the virtual
microphone, the other into the headphones, with separate volumes. The
realtime thread contains not a single allocation, no mutexes and no disk
access: commands arrive through a lock-free queue, and voices that have
finished travel back to an ordinary thread to be disposed of.

Audio is decoded into memory in full, but can be played at once — the voice
starts when the first frames are ready and the rest streams in behind it. An
hour-long mix takes about 700 MB and starts within a millisecond; the
buffers are deliberately not zeroed on allocation, because zeroing 700 MB is
a quarter of a second of delay between the press and the sound.

The graph of the audio system is mirrored through libpipewire's registry:
the system reports a node, a port or a link appearing or disappearing, and
nothing runs when nothing happens. There are no background timers, no
polling and no spawned processes — at idle the program takes about 0.3 % of
one core. The links for the broadcast are created through the library
directly rather than by running `pw-link`.

The tile grid is written by hand rather than on `QListView`: in icon mode
that one can neither drag a tile along with the cursor nor part to make room
for it.

The interface is written in English; Russian lives as a translation in
`translations/pipecast_ru.ts` and is built into the binary. The language is
chosen in **Settings → Appearance**, and by default follows the desktop.

## What is missing and what has not been checked

The application was written for one particular system, and it shows:

- The default sounds folder is hard-wired to my own path.
- `pactl` is still called for one thing: listing the input sources when the
  settings are opened or the microphone is reinstalled
  (`src/audio/VirtualMic.cpp`). Until it is gone the program cannot be
  packaged as a Flatpak: the tool does not exist in the sandbox.
- Only Russian is translated. Other languages need someone who speaks them.
- Tested on one machine, on Arch with KDE Plasma on Wayland.

## Tests

```bash
cmake -B build-tests -DPIPECAST_TESTS=ON && cmake --build build-tests && ctest --test-dir build-tests
```

They play sounds, but into a PipeWire of their own with no hardware behind it
(`tests/with-private-pipewire.sh`). Your speakers and your microphone are not
touched.

## Diagnostics

Whether you can be heard in the virtual microphone:

```bash
parec -d pipecast_mic --file-format=wav /tmp/test.wav
```

The links in the graph:

```bash
pw-link -l | grep pipecast
```

The engine on its own, without the interface — it prints whether the streams
connected and how fast the decoder outruns playback:

```bash
g++ -std=c++20 -O2 -Isrc $(pkg-config --cflags --libs libpipewire-0.3 libavformat libavcodec libavutil libswresample) tests/engine_smoke.cpp src/audio/AudioEngine.cpp src/audio/Decoder.cpp -lpthread -o /tmp/engine_smoke
/tmp/engine_smoke /path/to/sound.mp3 3
```

## Licence

GPL-3.0. The project is unofficial and has nothing to do with PipeWire,
despite the name.
