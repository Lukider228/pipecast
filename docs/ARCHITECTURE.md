# Architecture

A map of Pipecast as of 2026-12-25. It answers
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
| `ui/` | `MainWindow` | Layout, **and** playback state, speech bar, transport, cue point and category actions |
| | `SoundGrid`, `SoundTile` | Tile layout, dragging, both tile styles |
| | `CategoryBar`, `WaveformWidget`, `VolumePanel` | One control each; they emit signals and store nothing |
| | `BroadcastPage`, `SourceCard` | The relay page |
| | `CatalogWindow` | The catalog window and its own preview |
| | `SettingsDialog`, `ShortcutsPage` | Settings; key capture |
| | `TrayIcon` | The icon and its menu; the green dot while on air |
| | `Theme`, `HelpButton`, `TimeFormat`, `ClickableSlider` | Shared pieces |
| `audio/` | `AudioEngine` | Two output streams, 32 voices each, mixing |
| | `DecodeManager`, `Decoder`, `AudioData` | Decoding, cache, memory budget, waveform peaks |
| | `BroadcastRouter` | Who is allowed on the air |
| | `BroadcastMixer`, `PipeWireGraph` | The filter node; the live mirror of the PipeWire graph |
| | `VirtualMic` | Status, source choice and installation of the microphone |
| | `Speech` | Finds a synthesiser and produces a WAV |
| `core/` | `SoundLibrary`, `Sound` | Files on disk plus per-sound settings |
| | `Settings` | Typed access to `pipecastrc` |
| | `SingleInstance` | A second start asks the first copy for its window |
| `input/` | `HotkeyClient`, `KeyNames` | The socket to `hotkeyd`; key names |
| `net/` | `SoundCatalog` | The Myinstants client |
| | `UpdateChecker` | Asks GitHub for the latest release, only when told to |
| `hotkeyd/` | — | A separate program: libc only, no Qt |

`main.cpp` creates `Settings`, `SoundLibrary`, `DecodeManager`, `VirtualMic`,
`AudioEngine` and the one `PipeWireGraph`, which the relay and the microphone
status share. `MainWindow` creates the rest: `BroadcastRouter`, `Speech`,
`HotkeyClient` and, on first use, `CatalogWindow`.

## Threads

| Thread | Does | Must not |
|---|---|---|
| Interface | Widgets, files, settings, socket, network replies | Block |
| Realtime, engine | `AudioEngine::processStream` | Allocate, lock, free, touch the disk |
| Realtime, mixer | `BroadcastMixer` process callback | The same |
| `pipecast-graph` | Registry events, queued to the interface thread | Touch widgets |
| One per decoding file | `Decoder::run` | Reallocate a published buffer |

Three contracts hold this together:

- **Commands go down, positions come up.** The interface pushes into an
  `SpscQueue` per output; the realtime side publishes positions in atomics.
- **Finished voices are freed by the interface.** They travel back through a
  second queue, and `collectGarbage()` releases them.
- **A decoded buffer never moves.** The decoder writes samples first and
  advances the counter after, so playback starts before decoding ends.

## Main paths

**A tile is pressed.** `SoundGrid::activated` → `MainWindow::playSound` →
`DecodeManager::acquire` (cache, or a new decoding thread) →
`AudioEngine::play` → both outputs.

**A global key is pressed.** `hotkeyd` reads `/dev/input` → sends `DOWN` for a
watched code only → `HotkeyClient::activated` →
`MainWindow::onShortcutActivated` → the same `playSound`.

**A phrase is typed.** `Speech::say` starts the synthesiser → WAV in the
runtime directory → `DecodeManager` → `AudioEngine`. No separate audio path.

**An application starts playing.** `PipeWireGraph::changed` →
`BroadcastRouter::rebuild` → link it if allowed → `appsChanged` →
`BroadcastPage` updates its card.

**A catalog sound is added.** `SoundCatalog::download` writes into the sounds
folder → `SoundLibrary::rescan` → `libraryChanged` → new tile.

## Where state lives

| What | Where | Keyed by |
|---|---|---|
| Volumes, scheme, language, window, relay permissions | `~/.config/pipecastrc` | — |
| Global keys | `~/.config/pipecastrc` | `sound:<path>` |
| Cue points, own volume, order, picture | `~/.config/pipecast/sounds.json` | `<path>` |
| Microphone source | `~/.config/pipecast/micsource` | — |
| The sounds and categories themselves | The sounds folder; subfolder = category | `<path>` |
| Decoded audio | Memory, `DecodeManager` | `<path>` |

**The path is the identity of a sound, and it is stored in three places.**
Whoever remembers a path listens to `SoundLibrary::pathsMoved`; whoever moves
a file goes through the library, which sends it. `Sound *` and indexes are
valid only until the next `libraryChanged`.

## Everything that wakes the program

| Where | Interval | Runs while |
|---|---|---|
| `MainWindow::m_tick` | 60 ms | Something plays or the waveform is growing |
| `BroadcastRouter::m_meterTick` | 60 ms | The relay is on the air and its page is visible |
| `OnAirLamp` | 40 ms | The same |
| `CatalogWindow::m_previewTick` | 60 ms | A catalog preview plays |
| `HotkeyClient::m_retry` | 300 ms, at most 10 times | The socket has just appeared |
| `SoundLibrary::m_rescanTimer` | 400 ms, once | After the folder changed |
| `hotkeyd` rescan | 2 s | Always, by design |

## Where to go to change something

| Task | Start here |
|---|---|
| How a tile looks | `ui/SoundTile.cpp` |
| Tile layout or dragging | `ui/SoundGrid.cpp` |
| Colours | `ui/Theme.cpp` |
| A new setting | `core/Settings` + a page in `ui/SettingsDialog.cpp` |
| A new global action | `kActions` in `ui/ShortcutsPage.cpp` + `MainWindow::onShortcutActivated` |
| A new voice engine | `audio/Speech.cpp`: `buildVoiceList`, `binaryForVoice`, `say` |
| Another sound catalog | `net/SoundCatalog` |
| Any interface string | English in the code, then the `update_translations` target |

## Tests

`tests/regressions.cpp`: every test is a defect that really was in the
program. `tests/with-private-pipewire.sh` gives them a PipeWire of their own,
so nothing reaches the real microphone. The build has AddressSanitizer on.

## What stands before a release

- There is no `LICENSE` file, although GPL-3.0 is declared.
- The default sounds folder is `/data/soundpad`, one person's path, and there
  is no first-run screen: a new user gets an empty window.
- `scripts/build-without-cmake.sh` names files that no longer exist and cannot
  build the program, although `install.sh` falls back to it.
- The update check has nothing to ask until the repository exists.
- `pactl` in `VirtualMic::inputSources` and `defaultSource` rules out Flatpak.

## Before the interface is redone

`audio/`, `core/`, `input/`, `net/` and `hotkeyd` do not know about the
interface and can stay. The obstacle is `MainWindow`, where the layout is
mixed with playback state. Worth moving out first is a playback controller:
`m_playing`, the preview and speech voices, pause, repeat, live volume and the
tick. After that a new interface is only an interface.
