# Hephaestus
![Hephaestus RIG](docs/images/hephaestus_cover_1920x1080.png)

**Real-time multi-effect engine for guitar, bass and live production.**  
A single C++20 DSP core powering two editions:

- **Hephaestus RIG** — pedalboard-style multi-effect for guitar and bass
- **Hephaestus LIVE** — live / production oriented version for boards, snapshots and show control

They are two separate apps, built from the same engine and the same low-latency design.  
Available today as a ready-to-install desktop app for **macOS and Windows** (and from source on Linux ARM64). The RIG is also a plugin (CLAP / VST3 / AU); custom hardware targets are on the roadmap.

> **Status: Public Beta (E0)**  
> The core engine, editor, effects and offline rendering are working.  
> We are looking for guitarists, bassists and live engineers to test it in real conditions and give feedback.  
> This is still early: expect rough edges, missing features and rapid iteration.

## Download

The latest alpha is **[v0.1.0-alpha.1](https://github.com/scafuz/hephaestus/releases/tag/v0.1.0-alpha.1)**: you don't need to compile anything.

| System | Download |
|---|---|
| **macOS** 13 or later, Apple Silicon and Intel | [Hephaestus-0.1.0-alpha.1-macos-universal.dmg](https://github.com/scafuz/hephaestus/releases/download/v0.1.0-alpha.1/Hephaestus-0.1.0-alpha.1-macos-universal.dmg) |
| **Windows** 10 / 11, 64-bit | [Hephaestus-0.1.0-alpha.1-windows-x64-setup.exe](https://github.com/scafuz/hephaestus/releases/download/v0.1.0-alpha.1/Hephaestus-0.1.0-alpha.1-windows-x64-setup.exe) |

The installers are not signed with paid certificates yet, so macOS and Windows warn once before the first launch: the **[install guide](docs/install.md)** shows how to get past it in a minute. Every release is listed on the **[Releases page](https://github.com/scafuz/hephaestus/releases)**. Found a problem? Open an [issue](https://github.com/scafuz/hephaestus/issues) with your audio interface model.

![Hephaestus RIG](docs/images/hephaestus_editions_rig_live.png)

---

## Hephaestus RIG

Pedalboard-oriented edition for guitar and bass.  
Focus on tone crafting, preset/banks, A/B comparison and classic multi-effect workflow.


**Typical use:** practice, recording, replacing a physical pedalboard.

---

## Hephaestus LIVE

Live and production oriented edition.  
Designed for shows, snapshot navigation, scene changes and mixer-style control.


**Typical use:** stage, live shows, production boards, snapshot recall.

Hephaestus LIVE is its own app (`Hephaestus LIVE.app`, `Hephaestus LIVE.exe`), installed next to
Hephaestus RIG, with its own show library and MIDI settings. Ready-made builds come with the next
release; until then it builds from source (below).

---

## Editor & Core Features

![The editor: a rig with two cabinets in parallel, the block library and the inspector](docs/images/editor.png)

| | |
|---|---|
| ![Amp block](docs/images/amp-editor.png) | ![Sidechain](docs/images/sidechain.png) |
| **Amp** · six voicings, tone-stack, power-amp sag | **Sidechain** · any knob follows a block's level |
| ![Graphic EQ](docs/images/graphic-eq.png) | ![Rig library](docs/images/rig-browser.png) |
| **Graphic EQ** · 5 / 7 / 11 bands (guitar & bass) | **Rig library** · 100 ready-made rigs |

### What works today
- Complex signal chains with parallel paths and sidechain
- Modeled amps, drives, NAM captures, Impulse Responses
- Full modulation, delay, reverb and synth sections
- Anti-feedback for amplified acoustic guitars: finds howling frequencies and notches them, plus low cut, body notch and phase
- 101 factory rigs
- MIDI foot controllers: learn, bypass, any parameter, program change → rig, tap tempo ([docs/midi.md](docs/midi.md))
- **Hephaestus LIVE**: a mixing console for shows on the same engine: a console you build for your interface (up to 48 channels with gate, compressor, EQ and chosen inserts, subgroups, FX and aux buses), sends on fader, snapshots with GO, a mix matrix with alignment delays ([docs/live.md](docs/live.md))
- **Plugin**: the RIG as CLAP, VST3 and AU (macOS) or CLAP and VST3 (Windows), with the editor in the plugin window, the DAW's tempo, four stereo inputs and outputs, the state saved in the DAW project and the same rig library as the app ([docs/plugin.md](docs/plugin.md))
- Offline deterministic rendering
- Web editor connected to local DSP engine

---

## Current limitations (Beta)

- Plugins: not signed yet (macOS needs one Terminal command, see the install guide); the Windows plugin is not yet tested in a DAW; macOS plugin for Apple Silicon only
- Full real-time audio streaming still being hardened
- Windows: WASAPI only for now (ASIO in a later alpha); not yet tested on many audio interfaces
- Advanced LIVE features (deep mixer integration, custom hardware) planned

---

## License

**PolyForm Noncommercial License 1.0.0**  
Free for personal, educational and non-commercial use.  
Commercial use requires a separate license from the author.

---

## Build from source

Only needed for development: players can use the [ready-made builds](#download).

```sh
# macOS Apple Silicon
cmake --preset macos-arm64-release
cmake --build --preset macos-arm64-release

# Linux ARM64 (Pi 5 / Radxa)
cmake --preset linux-arm64-release
cmake --build --preset linux-arm64-release
tools/linux_build.sh   # the same in a container, from a Mac (Docker)

./start.sh guitar-rig --play

# macOS desktop app (Apple Silicon + Intel) and its .dmg
cmake --preset macos-universal-release
cmake --build --preset macos-universal-release
tools/make_dmg.sh build/macos-universal-release/apps/desktop/Hephaestus.app
tools/make_dmg.sh "build/macos-universal-release/apps/desktop/Hephaestus LIVE.app"
