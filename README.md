# Hephaestus
![Hephaestus RIG](docs/images/hephaestus_cover_1920x1080.png)

**Real-time multi-effect engine for guitar, bass and live production.**  
A single C++20 DSP core powering two editions:

- **Hephaestus RIG** — pedalboard-style multi-effect for guitar and bass
- **Hephaestus LIVE** — live / production oriented version for boards, snapshots and show control

Both share the same engine, the same web editor and the same low-latency design.  
Currently available as desktop/browser application (macOS + Linux ARM64). Plugin versions (CLAP / VST3 / AU) and custom hardware targets are on the roadmap.

> **Status: Public Beta (E0)**  
> The core engine, editor, effects and offline rendering are working.  
> We are looking for guitarists, bassists and live engineers to test it in real conditions and give feedback.  
> This is still early: expect rough edges, missing features and rapid iteration.
>
> **Try it:** download the macOS app (Apple Silicon and Intel) from [Releases](https://github.com/scafuz/hephaestus/releases) and follow the [install guide](docs/install.md).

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
- 100 factory rigs
- Offline deterministic rendering
- Web editor connected to local DSP engine

---

## Current limitations (Beta)

- Plugin formats (CLAP/VST3/AU) not yet released
- Full real-time audio streaming still being hardened
- Windows build not available yet
- Advanced LIVE features (deep mixer integration, custom hardware) planned

---

## License

**PolyForm Noncommercial License 1.0.0**  
Free for personal, educational and non-commercial use.  
Commercial use requires a separate license from the author.

---

## Build & Quick Start

```sh
# macOS Apple Silicon
cmake --preset macos-arm64-release
cmake --build --preset macos-arm64-release

# Linux ARM64 (Pi 5 / Radxa)
cmake --preset linux-arm64-release
cmake --build --preset linux-arm64-release

./start.sh guitar-rig --play

# macOS desktop app (Apple Silicon + Intel) and its .dmg
cmake --preset macos-universal-release
cmake --build --preset macos-universal-release
tools/make_dmg.sh build/macos-universal-release/apps/desktop/Hephaestus.app
