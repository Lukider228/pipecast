# Architecture

A map of Pipecast as of 2026-12-26. It answers
three questions: what runs, who owns what, and where to go to change a given
thing. The *why* behind individual lines lives in the comments next to them.

## What runs

Four processes, three of which do not depend on the window being open.

```mermaid
flowchart LR
  subgraph session["User session"]
    app["pipecast<br/>window, engine, relay"]
    vmic["pipecast-virtualmic<br/>creates the microphone"]
    bridge["pipecast-micbridge<br/>brings the live voice in"]
  end
  hot["pipecast-hotkeyd<br/>root, reads the keyboard"]
  pw["PipeWire"]
  app -->|"unix socket"| hot
  app -->|"libpipewire"| pw
  vmic --> pw
  bridge --> pw
```

| Process | Runs as | Source | If it dies |
|---|---|---|---|
| `pipecast` | user | `src/` | Sounds and relay stop. The microphone and voice stay. |
| `pipecast-virtualmic` | user, systemd | `systemd/` (a `pw-loopback`) | The device vanishes from Discord. systemd restarts it. |
| `pipecast-micbridge` | user, systemd | `systemd/` (a `pw-loopback`) | The other end hears sounds but not the voice. |
| `pipecast-hotkeyd` | root, systemd | `src/hotkeyd/main.cpp` | Global keys stop. Everything inside the window works. |

A package installs `pipecast-hotkeyd@.service`, switched on per user;
`scripts/install-hotkeyd.sh` installs the same unit with the user written in, and
`scripts/install.sh` leaves that script and the service itself in
`~/.local/share/pipecast`. Either way it is the program that puts the service in
its place, through `pkexec`, when its button is pressed.

This split is the main design decision of the project: closing, crashing or
rebuilding the window must never take the microphone away.

Closing the window leaves `pipecast` in the tray by default, with keys and
relay working; `MainWindow::quit` is what ends it.

## How the audio flows

```mermaid
flowchart LR
  voice["Real microphone<br/>or EasyEffects"] --> bridge["micbridge"]
  bridge --> sink["pipecast_mic_sink"]
  tile["Sound or phrase"] --> eng["AudioEngine"]
  eng -->|"pipecast-to-mic"| sink
  eng -->|"pipecast-monitor"| phones["Headphones"]
  apps["Allowed applications"] --> mixer["BroadcastMixer<br/>pipecast_broadcast"]
  mixer --> sink
  sink --> mic["pipecast_mic<br/>Pipecast Microphone"]
```

The three paths into the microphone are independent. A preview goes to the
headphones only: `AudioEngine::ToMonitorOnly`.

## Modules

Dependencies point downwards only. Nothing below `ui/` knows about widgets,
and the one link between sibling modules is `BroadcastRouter` → `Settings`.

| Folder | Class | Owns |
|---|---|---|
| `ui/` | `MainWindow` | Layout, and introducing the parts to one another; what is shown in the timeline |
| | `Sidebar`, `MasterVolume` | The categories, their order, names and colours; the four places; the overall volume at the foot |
| | `SoundGrid`, `SoundTile` | Tile layout, dragging, both styles |
| | `SoundPanel` | Everything about the selected sound, beside the grid in a wide window; the bar gives its volume up to it |
| | `Timeline`, `PlayerBar` | The wave with its marks; the buttons, the name, the own volume, the equaliser |
| | `HazardTape`, `Glow` | What the window does under the overdrive; the colours come from `Theme::setNuclear` |
| | `CatalogPage`, `SpeechPage`, `AirPage` | One place each |
| | `Equalizer` | A sound by pitch: the wall on the page of the relay is what the others hear from the programs, the strip in the bar is what Pipecast plays |
| | `Welcome` | The first steps, over the whole window: the look, the microphone, the keys, the first sounds. Everything on them is as it is at that moment. Made when it is shown, and gone afterwards |
| | `KeyPrompt` | "Press a key", for every key there is; holds the keyboard until the press that ended it has passed |
| | `Blast`, `Flight` | One look giving way to another, one wave at a time, with what moves by itself drawn anew under it; a sound on its way into a category |
| | `SettingsPage`, `SettingRow`, `ThemeRow`, `ColourPicker` | The settings, over the whole window but the bar; one line of them; the themes to choose from; choosing a colour |
| | `VoiceWay` | The way of the voice, drawn, and where it is broken |
| | `Controls` | Everything one presses: button, switch, slider, list, key, toast |
| | `Theme`, `Icons`, `Motion`, `PageStack` | Colours and fonts; icons and the program's mark; animation; the change of pages |
| | `Frames` | The pace of everything that moves: one step for every frame of the monitor |
| | `PicturePicker`, `Pictures` | Where a sound gets its picture; pictures read, cut and kept aside from the window |
| | `TrayIcon` | The icon and its menu; the green dot while on air |
| `playback/` | `Player` | What is sounding, how many times over, who hears it, repeat, pause, the end of a sound |
| `audio/` | `AudioEngine` | Two output streams, 32 voices each, mixing |
| | `DecodeManager`, `Decoder`, `AudioData` | Decoding, cache, memory budget, waveform peaks |
| | `BroadcastRouter` | Who is allowed on the air |
| | `BroadcastMixer`, `PipeWireGraph` | The filter node, which also remembers its last 8192 samples while somebody looks; the live mirror of the PipeWire graph |
| | `Spectrum` | From samples to the height of the columns of the equaliser |
| | `VirtualMic` | Status, source choice and installation of the microphone; who is listening to it, out of the links of the graph |
| | `MicListener` | Hears what the others get, for the lamps of the first steps, and only while they are looked at |
| | `Speech` | Finds a synthesiser and produces a WAV |
| | `WaveCache`, `LoudnessMeter` | The small wave and the loudness of every file, kept on disk |
| | `CoverCache` | The picture that lies inside a sound file |
| `core/` | `SoundLibrary`, `Sound` | Files on disk plus per-sound settings |
| | `Settings` | Typed access to `pipecastrc` |
| | `Search` | Whether a name answers a query, in either keyboard layout |
| | `SingleInstance` | A second start asks the first copy for its window |
| | `Autostart` | The entry in `~/.config/autostart`, which is also where its state is kept |
| `input/` | `HotkeyClient`, `KeyNames` | The socket to `hotkeyd`; key names |
| | `KeyService` | Puts `hotkeyd` in its place, with the system's own question for the password |
| `net/` | `SoundCatalog` | The Myinstants client |
| | `UpdateChecker` | Asks GitHub for the latest release, only when told to |
| | `Updater` | Fetches the source of a release, and has the script that comes with it build and install it |
| `hotkeyd/` | — | A separate program: libc only, no Qt |

`main.cpp` creates `Settings`, `SoundLibrary`, `DecodeManager`, `VirtualMic`,
`AudioEngine` and the one `PipeWireGraph`, which the relay and the microphone
status share. `MainWindow` creates the rest: `Player`, `WaveCache`,
`BroadcastRouter`, `Speech`, `HotkeyClient` and `KeyService`.

## Threads

| Thread | Does | Must not |
|---|---|---|
| Interface | Widgets, files, settings, socket, network replies | Block |
| Realtime, engine | `AudioEngine::processStream` | Allocate, lock, free, touch the disk |
| Realtime, mixer | `BroadcastMixer` process callback | The same |
| Realtime, lamps | `MicListener::onProcess`, while the first steps show the microphone | The same |
| `pipecast-graph` | Registry events, queued to the interface thread | Touch widgets |
| One per decoding file | `Decoder::run` | Reallocate a published buffer |
| One, lowest priority | `WaveCache`, while files are being measured | Outlive its queue |

Three contracts hold this together:

- **Commands go down, positions come up.** The interface pushes into an
  `SpscQueue` per output; the realtime side publishes positions in atomics.
- **Finished voices are freed by the interface.** They travel back through a
  second queue, and `collectGarbage()` releases them.
- **A decoded buffer never moves.** The decoder writes samples first and
  advances the counter after, so playback starts before decoding ends.
- **A sound is in memory for somebody.** A voice holds it, and so does the
  timeline of a window that is to be seen. When the cache is the only one left
  holding it, nobody needs it, and of such sounds only a small budget is kept.
  Whoever lets go of a sound calls `DecodeManager::trim`.

## Main paths

**A tile is pressed twice.** `SoundGrid::activated` → `Player::play` →
`DecodeManager::acquire` (cache, or a new decoding thread) →
`AudioEngine::play` → both outputs.

**A global key is pressed.** `hotkeyd` reads `/dev/input` → sends `DOWN` for a
watched code only → `HotkeyClient::activated` →
`MainWindow::onShortcutActivated` → the same `Player::play`.

**A phrase is typed.** `Speech::say` starts the synthesiser → WAV in the
runtime directory, a file of its own for every phrase → `Player::playPhrase`. No
separate audio path. With overlapping allowed, a phrase asked for while another
one is being made waits its turn instead of taking its place.

**"Update" is pressed.** `Updater` fetches the archive of the tag, unpacks it and
starts `scripts/update.sh` *of the new version*, which builds it and puts it in the
place of this one: with `scripts/install.sh`, or as a package handed to `pacman`.
What the two say to each other is written at the top of that script and must not
change, for the one who asks is a version somebody installed long ago. →
`MainWindow::restart` leaves the event loop with `kRestart`, everything is taken
down as usual, and `main` turns the same process into the new program.

**The accent or the colour of the icon changes.** `Theme::setAccent` →
`Theme::applyInside`: a new palette, and everything is painted again. The sheet for
the ready-made controls names places of the palette and no colours, so it is handed
out once; worked into four hundred widgets at every change, it held the window for a
tenth of a second. → `MainWindow::tellDesktop` →
`QApplication::setWindowIcon` for the title bar and the tray, eight times a second at
the most →
`Icons::publishSoon` writes `~/.local/share/icons/hicolor/*/apps/pipecast.*` for
the task bar, which shows the icon of the installed program, and tells Plasma to
read its icons again. In a thread of its own and a second and a half later: nine
files, each waiting for the disk, used to hold the window still for longer than the
wave of a new theme lasts.

**Another theme is chosen.** `Blast` takes a picture → `Theme::applyInside` (the
window itself) → everything that is still moving is brought to its end
(`Motion::settleAll`) → a second picture → the wave → once it has reached the upper
edge, `Theme::applyOutside`: the title bar and the icon belong to the desktop, and
all that can be chosen about them is the moment.

**Themes are pressed one after another.** `MainWindow::showLook` shows the first at
once and then rests for 160 ms; of all that has been pressed in the meantime it shows
the last. Drawn one by one they queued up, and the window went on changing for as long
again after the last press.

**A sound gets a picture.** By itself: `CoverCache` takes it out of the file. By hand:
`PicturePicker` → `PictureSearch` reads one of Tenor's ordinary pages, whose interface
for programs was closed in June 2026, and fetches the still pictures that are in sight
→ `Pictures::keep` → `Sound::setImagePath`. The tile asks `Pictures` for a cut of its
own size and shows it when it has come.

**An application starts playing.** `PipeWireGraph::changed` →
`BroadcastRouter::rebuild` → link it if it is on the air (`setOnAir`, one switch
per program) → `appsChanged` →
`AirPage` updates its row.

**A catalog sound is added.** `SoundCatalog::download` writes into the sounds
folder → `SoundLibrary::rescan` → `libraryChanged` → new tile. The hits come
from the site's ordinary pages, `SoundCatalog::parse`: its interface for programs
was closed in December 2026. A page nothing can be recognised in is reported by
`SoundCatalog::changed`.

**A new sound arrives.** `SoundLibrary::takeNewcomers` → `WaveCache` measures
it → `MainWindow::levelNewcomers` gives it the loudness its neighbours have
been set to by hand.

## Where state lives

| What | Where | Keyed by |
|---|---|---|
| Volumes, theme, accent, colour of the icon, language, window, order and colours of categories, relay permissions | `~/.config/pipecastrc` | — |
| Global keys | `~/.config/pipecastrc` | `sound:<path>` |
| Cue points, own volume, order, picture | `~/.config/pipecast/sounds.json` | `<path>` |
| Pictures chosen by hand | `~/.local/share/pipecast/pictures` | Their contents |
| Pictures out of the files | `~/.cache/pipecast/covers` | `<path>`, size and time of the file |
| Microphone source | `~/.config/pipecast/micsource` | — |
| The sounds and categories themselves | The sounds folder; subfolder = category | `<path>` |
| Decoded audio | Memory, `DecodeManager` | `<path>` |
| Waves and loudness | `~/.cache/pipecast/waves` | `<path>`, size and time of the file |
| A new version while it is being built | `~/.cache/pipecast/update` | `pipecast-<version>`, and `log.txt` that stays |
| Whether it starts with the session | `~/.config/autostart/io.github.pipecast.desktop` | — |

**The path is the identity of a sound, and it is stored in several places.**
Whoever remembers a path listens to `SoundLibrary::pathsMoved`; whoever moves
a file goes through the library, which sends it. `Sound *` and indexes are
valid only until the next `libraryChanged`.

## Everything that wakes the program

| Where | Interval | Runs while |
|---|---|---|
| `Player::m_tick` | 60 ms, to notice the end of a sound | Something plays |
| `Timeline`, growing wave | 60 ms | The shown file is still being decoded |
| `Frames` | Every frame of the monitor; every 60 ms if the window is not to be seen | Something on the screen is moving: an animation, the playhead, an equaliser |
| `MainWindow::m_lookRest`, `m_desktopRest` | 160 and 120 ms, once | After a change of the look, so that the next one waits for its turn |
| `MainWindow::startInTray` | 25 s, once | After a start without a window, to say if the microphone is missing |
| `HotkeyClient::m_retry` | 300 ms, at most 10 times | The socket has just appeared |
| `SoundLibrary::m_rescanTimer` | 400 ms, once | After the folder changed |
| `SoundLibrary::m_saveTimer`, `Settings::m_storeTimer` | 400 and 300 ms, once | After the last change |
| `Toast` | A few seconds, once | A message is shown |
| `hotkeyd` rescan | 2 s | Always, by design |

## Where to go to change something

| Task | Start here |
|---|---|
| How a tile looks | `ui/SoundTile.cpp` |
| What a button, a switch or a slider looks like everywhere | `ui/Controls.cpp` |
| Tile layout or dragging | `ui/SoundGrid.cpp` |
| Colours, a new theme | `allLooks()` in `ui/Theme.cpp`; the tests `everyThemeCanBeRead` and `themesDifferFromOneAnother` check it |
| A new setting | `core/Settings` + a `SettingRow` on one of the pages in `ui/SettingsPage.cpp` |
| A new global action | `kActions` in `ui/SettingsPage.cpp` + `MainWindow::onShortcutActivated` |
| A new voice engine | `audio/Speech.cpp`: `buildVoiceList`, `binaryForVoice`, `say` |
| Another sound catalog | `net/SoundCatalog` |
| The first steps | `ui/Welcome.cpp`; who gets to see them, `Settings::isWelcomed` |
| Where the author can be thanked | `core/Support.h`, both READMEs and `.github/FUNDING.yml` |
| Any interface string | English in the code, then the `update_translations` target |

## Tests

Four suites that run side by side, `ctest -j4`. Most tests are defects that
really were in the program.

| Suite | Covers |
|---|---|
| `tests/library.cpp` | Files, settings, search, loudness; no window |
| `tests/window.cpp` | What one does with the mouse and the keys, and what comes of it |
| `tests/playback.cpp` | What is heard at either end, and that the program goes back to sleep |
| `tests/monkey.cpp` | Presses everything in no order at all; `MONKEY_SEED`, `MONKEY_SECONDS` |

`tests/with-private-pipewire.sh` gives them a PipeWire, a trash and settings of
their own, so nothing reaches the real microphone. The key service, the
virtual microphone and the catalog are played by stand-ins from `tests/support.h`.
`systemctl` and `pkexec` are out of bounds: a test that needs them brings its own,
and `pactl` lists the microphones a test has named. The build has
AddressSanitizer on. `tests/pictures.cpp` is not a test but a camera: it
photographs every page.

## Packaging

`packaging/aur/` holds the recipes for Arch. They configure with
`PIPECAST_KEY_SERVICE=ON`, which adds the key service and its unit to what
`cmake --install` puts in place. The virtual microphone is not part of a package:
its two services belong to a user, and the program sets them up when asked.

## What is still open

- The catalog depends on the layout of somebody else's pages.
- `pactl` in `VirtualMic::inputSources` and `defaultSource` rules out Flatpak.
