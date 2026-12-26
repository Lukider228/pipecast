# Pipecast

A soundboard and system audio relay for PipeWire. Written for KDE Plasma on
Wayland, because after moving over from Windows it turned out that the
Soundpad I was used to does not exist here, and Soundux kept losing the
microphone in Discord in the middle of a conversation.

*Читать по-русски: [README.ru.md](README.ru.md).*

![The window with several sounds playing at once](data/screenshots/main.png)

The program has two halves. The first is an ordinary soundboard: tiles of
sounds, categories, marks, hotkeys. The second is a relay: it sends
whatever is playing on the computer into the microphone, and lets you choose
which programs go on the air and which do not.

- **The microphone does not drop out**, whatever happens to the program.
- **Global keys that keep typing**: a key with a sound on it still types.
- **One sound at a time, or on top of each other**, the same one included.
- **A catalog** to find new sounds in and hear them before adding.
- **Speech**: type a phrase, and it is said into the microphone.
- **The relay**: music or a game into the conversation, without an echo.
- **Marks**, so a long track begins where it should.
- Fifteen themes, an accent and an icon of any colour. Nothing in the
  background: about 0.2 % of one core while nothing plays.

## Why the microphone does not drop out

This is the main thing the whole project was started for, and the main
difference from what I used before.

Soundux creates and removes PipeWire virtual devices on the fly. While the
program is alive the device is there; the program restarts and the device
disappears for a second, and a client that was holding it open has lost its
input until you log back in.

Here the device is created not by the application but by a separate systemd
service. It comes up when you log in and lives until you log out. Pipecast
only connects its playback stream to it: close it, crash it, rebuild it,
rename it, and the microphone is still in place with your voice going
through it.

A second service hooks the live voice in. If the source disappears (because
EasyEffects restarted, say), the bridge deliberately fails instead of
grabbing the first device it can find, and systemd brings it back up. It
waits for the source to return on its own, with no human involved.

PipeWire is not restarted during installation. That matters more than it
sounds: the first version put a config into `pipewire.conf.d` and restarted
the audio server. That brought EasyEffects down, and the microphone died
silently until the people on the other end mentioned it.

## Installing

### Arch and its derivatives

As a package, so that `pacman` knows about it and can remove it:

```bash
git clone https://github.com/Lukider228/pipecast.git
cd pipecast/packaging/aur/pipecast
makepkg -si
```

Or with `paru`, which takes recipes from any repository. This goes at the end of
`/etc/paru.conf`:

```ini
[pipecast]
Url = https://github.com/Lukider228/pipecast
Path = packaging/aur/pipecast
SkipReview
```

```bash
paru -Sy --pkgbuilds && paru -S --pkgbuilds pipecast
```

From then on new versions come with an ordinary `paru`, together with those of the
system. `SkipReview` is there because `paru` would otherwise show the whole source
for review; the recipe itself is [short](packaging/aur/pipecast/PKGBUILD). There
is no package in the AUR yet.

Then start Pipecast from the menu. The first time it leads you through its look,
the microphone, the keys and the first sounds. The microphone needs no root, and
PipeWire is not restarted; for the service of the [global keys](#hotkeys) the
system asks for your password. Whatever you skip is found again in **Settings →
Program → The first steps**.

![The microphone step: a voice goes through, and Discord is listening](data/screenshots/first-steps.png)

### Without a package

What is needed for the build, by the names Arch has for it:

```bash
sudo pacman -S --needed base-devel cmake extra-cmake-modules qt6-base qt6-svg qt6-tools kconfig kcoreaddons ki18n libpipewire pipewire-audio libpulse ffmpeg ttf-fira-sans
```

Qt 6.7 or newer and a compiler with C++20. The last one is the font the
interface is drawn for: everything works without it, only the letters come from
the system's own.

Build and install into `~/.local`, no root needed:

```bash
./scripts/install.sh
```

The rest is offered at the first start, as above. The microphone can be set up
from a terminal as well:

```bash
./scripts/install-virtual-mic.sh
```

The script takes the current default source, or the output of EasyEffects if you
use it, and then all the processing is preserved. PipeWire is not restarted, and
nothing is interrupted.

After that, choose the input device **Pipecast Microphone** in Discord or in
a game.

To check that everything came up: `./scripts/install-virtual-mic.sh
--status`. To remove: `--uninstall` on either script.

### Updating

**Settings → Program → Check for updates**. If there is a new version, the button
**Update** appears in the same place: the program fetches it, builds it in the
background and offers to restart. The sounds, the settings and the virtual
microphone stay as they were. Unless you press it, the program does not go online
for that.

If you have installed a package, the program builds a new one and hands it to
`pacman`, and the system asks for your password.

The same from a terminal, in the folder with the source: `git pull`, and then once
more `makepkg -si` or `./scripts/install.sh`, whichever it was.

## Using it

The sounds folder is set in the settings. The folders inside it become
categories, and it works both ways: create a folder in a file manager and a
category appears; rename a category in the program and the folder is renamed.
Files can simply be copied there behind the program's back, and it picks them
up; or drop them on the window.

The format is determined from the contents rather than the extension, so
files with no extension are read too.

A **click** shows the sound at the bottom, a **double click** plays it. The
headphones on a tile play it to you alone. The right button, or the three
dots, open everything else: volume, key, name, category, picture. A deleted
sound goes to the trash and comes back with one press. In a wide window all of
that stands in a panel at the right.

**One at a time or overlapping** is chosen in the settings. Overlapping means
the same sound too: pressed three times, it is heard three times, and its tile
says ×3. One of several sounds is stopped with the right button on its tile. A
coloured equaliser moves at the bottom of a wide window.

The **timeline** draws the real loudness of the recording: where it is loud
and where there is next to nothing. Click on it or drag along it while the
sound plays.

**Marks** are there so a long track does not have to be scrubbed every time. A
click on the strip under the wave puts one, and the first becomes the
beginning at once: from then on the sound always starts there. Marks are moved
with the mouse; their name and the rest are under the right button.

Both sounds and categories can be **dragged**, and the order is saved. A sound
dropped on a category moves into it.

Its **picture** comes out of the file itself if there is one in it, like the cover
of a song. Another one can be found on Tenor, taken from the computer, or dropped
on the tile straight from a file manager. Only still pictures are used. Tenor gets
the words in the search field, and the name of the sound stands there to begin
with; that request goes out when you open the choice of a picture and at no other
time.

The **search** does not have to be opened: just start typing. It looks in every
category and understands words typed in the wrong keyboard layout.

The **overall volume** stands at the foot of the sidebar on every page. It is
one for everybody, so your own tells you how loud it turned out at their end.
The link icon divides it in two: "they hear" and "I hear".

The **colour of a category** is chosen by pressing its coloured square. The same
square marks every sound where categories stand side by side: in "All sounds" and in
what a search has found.

**Themes** are in **Settings → Look**, together with the accent and the colour
of the icon. The two are apart: a green window may have a pink icon. The black
and gold one is after [Lboard](https://github.com/Lukider228/Lboard), a keyboard
by the same author.

![One window in five of the fifteen themes](data/screenshots/themes.png)

The **×6** button multiplies the volume by six, and everything that does not fit
is clipped by the limiter. The result is not "louder", it is dirty overdrive. It
multiplies honestly: a sound at 4 % becomes one at 24 %, and one that is turned off
stays off. You hear what the others hear, unless you have set the two volumes apart
with the link.
It is not kept between runs: that sort of thing gets switched on and
forgotten. It drives the programs on the air as well as the sounds, and while it
is on, nobody will overlook it:

![The window with the ×6 button pressed](data/screenshots/overdrive.png)

**Together with the system** Pipecast starts if that is switched on in
**Settings → Program**: without a window, in the tray, and the keys work from the
beginning. It is an ordinary autostart entry and can be seen in the settings of
the desktop too.

### Hotkeys

Global keys go through `pipecast-hotkeyd`, a small service of its own. A button
switches it on, at the first start or in **Settings → Keys**, and the system asks
for your password. The same from a terminal, if you have installed a package:

```bash
sudo systemctl enable --now pipecast-hotkeyd@$(id -u)
```

And without one:

```bash
sudo ./scripts/install-hotkeyd.sh
```

**The keys keep typing.** A key bound to "stop all sounds" fires the action
*and* still types its character, in any window. That is the whole reason the
service exists: a Wayland compositor, when it takes a global shortcut, keeps
the key for itself. Bind Num 0 through the portal and the zero stops typing
anywhere in the system. That has already cost three keys once.

The service reads `/dev/input`, which is access to everything you type, so
it is a separate program: no Qt, no network, no dependency beyond libc,
one file you can read in one sitting
(`src/hotkeyd/main.cpp`). The only key codes it ever gives out are the ones
you assigned yourself, and it only talks to the user it was installed for.

Without the service the program works as before, just without pass-through
keys. A sound gets its key from its menu or in **Settings → Keys**: press the
one you want, or Esc to leave it. If it belonged to another sound, the program says to which, and
lets you take it back.

## The relay

The program's second half, on the **On air** page.

It sends the audio of applications into the microphone by splitting their
streams: an application keeps playing to the speakers while a copy goes to
the broadcast bus at the same time. That is the only way anyone can be
excluded: in the monitor of the system output everything is already mixed,
and Discord cannot be subtracted back out of it.

The page lists what is playing now, and every program has one switch: while it
is on, they hear it. Discord must stay off, or the people you are talking to
would hear themselves; its row says so. While you share a screen with its sound
from Vesktop, the programs that go with it say "heard with the screen already", and
need not be switched on a second time. After Pipecast starts everything is
off, whatever was on the last time, so it never begins broadcasting by itself.

At 100 % a program is heard exactly as it leaves for your headphones; that has
been measured. Turn it down, in the program itself or in the mixer, and it becomes
quieter for them as well. The volume of the system does not affect them: it is
applied after that.

What goes out is seen on the equaliser of the same page. It draws the real sound,
after its volume, and runs only while somebody is looking.

![The relay with a browser on the air](data/screenshots/relay.png)

## What is inside

The engine is two independent PipeWire streams: one into the virtual
microphone, the other into the headphones, with separate volumes. The
realtime thread contains not a single allocation, no mutexes and no disk
access: commands arrive through a lock-free queue, and voices that have
finished travel back to an ordinary thread to be disposed of.

Audio is decoded into memory in full, but can be played at once: the voice
starts when the first frames are ready and the rest streams in behind it. An
hour-long mix takes about 700 MB and starts within a millisecond; the
buffers are deliberately not zeroed on allocation, because zeroing 700 MB is
a quarter of a second of delay between the press and the sound. It stays in
memory only while it is playing or selected, and gives it back right after.
Only the short sounds are kept for later, and in the tray the program takes
about 40 MB of its own.

The graph of the audio system is mirrored through libpipewire's registry:
the system reports a node, a port or a link appearing or disappearing, and
nothing runs when nothing happens. There are no background timers, no
polling and no spawned processes. At idle the program takes about 0.2 % of
one core, and two to six with a sound playing and the window open, depending on
the window and the monitor. The
links for the broadcast are created through the library directly rather than
by running `pw-link`.

The tile grid is written by hand rather than on `QListView`: in icon mode
that one can neither drag a tile along with the cursor nor part to make room
for it. The rest of the interface is drawn by the program as well, so it looks
the same on any desktop. The animations follow Plasma's setting: switched off there,
they are off here. They run at the pace of the monitor: a hundred frames a second on
one of a hundred hertz.

The waves on the tiles and the loudness of the recordings are worked out once
per file, in the background, and kept in `~/.cache/pipecast`. Loudness is
measured the way broadcasters do it, ITU-R BS.1770: a new sound gets the one
its neighbours have been set to.

The interface is written in English; Russian lives as a translation in
`translations/pipecast_ru.ts` and is built into the binary. The language is
chosen in **Settings → Program**, and by default follows the desktop.

## What is missing and what has not been checked

The application was written for one particular system, and it shows:

- The catalog reads the ordinary pages of the Myinstants site: in December 2026
  the site closed its entrance for programs. Should the pages be redone, the
  search will break; the program notices that, says so and opens the site in a
  browser.
- `pactl` is still called for one thing: listing the input sources when the
  settings are opened or the microphone is reinstalled
  (`src/audio/VirtualMic.cpp`). Until it is gone the program cannot be
  packaged as a Flatpak: the tool does not exist in the sandbox.
- Only Russian is translated. Other languages need someone who speaks them.
- Tested on one machine, on Arch with KDE Plasma on Wayland. If it behaves
  otherwise on yours, [say so](https://github.com/Lukider228/pipecast/issues).

## Tests

```bash
cmake -B build-tests -DPIPECAST_TESTS=ON && cmake --build build-tests && ctest --test-dir build-tests -j4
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

The engine on its own, without the interface. It prints whether the streams
connected and how fast the decoder outruns playback:

```bash
g++ -std=c++20 -O2 -Isrc $(pkg-config --cflags --libs libpipewire-0.3 libavformat libavcodec libavutil libswresample) tests/engine_smoke.cpp src/audio/AudioEngine.cpp src/audio/Decoder.cpp -lpthread -o /tmp/engine_smoke
/tmp/engine_smoke /path/to/sound.mp3 3
```

## Saying thank you

Pipecast is free, and stays the same whether you pay or not. If it has made your
evenings louder, its author is glad of any support:
[DonationAlerts](https://www.donationalerts.com/r/lukider228). The same button is in
**Settings → Program**.

## Licence

[GPL-3.0 or later](LICENSE). The project is unofficial and has nothing to do
with PipeWire, despite the name.
