# ADR-0006 — Hardware editions, network plugin and touch display

- **Status:** Proposed (to be ratified)
- **Date:** 2026-12-27
- **Requirements:** SYS-04, SYS-05, SYS-10, SYS-11, SYS-14, SYS-15; spec §2, §6.3, §7, §10
- **Related:** [ADR-0001](0001-language-and-libraries.md) (plugin stack), [ADR-0002](0002-device-discovery-logical-ports.md) (devices and ports), [ADR-0004](0004-desktop-app-macos-windows.md) (desktop apps), [ADR-0005](0005-live-console.md) (LIVE)

## Context

Four hardware builds and two software products are planned. All of them run the same DSP engine:

| Build | Hardware | Audio I/O | Main use |
|---|---|---|---|
| **Free** | Raspberry Pi 5 | none, or the 8×8 add-on HAT | Without the HAT: DSP only, for a DAW over Ethernet. With the HAT: a standalone RIG or LIVE |
| **Pro** | Dedicated board, Cortex-A (more powerful than the Pi, better clocks and power) | none | External DSP for a DAW, more sessions and heavier graphs |
| **Guitar Pro** | Dedicated board | 8×8 ADC/DAC | Standalone rig (RIG), plus external DSP |
| **Live Pro** | Dedicated board | 16×16 ADC/DAC | Standalone console (LIVE), plus external DSP |
| **Free desktop apps** | The user's Mac or PC | the computer's audio interface (USB or other) | RIG and LIVE on a computer: today's apps (ADR-0004) |
| **Plugin** | The user's Mac or PC, inside a DAW | the DAW's | The engine inside a DAW: running locally, or on a hardware unit over Ethernet |

Every hardware build can also drive an external touch screen when one is connected.

The Free builds (Pi and desktop) offer both RIG and LIVE. The Pro builds have their own focus. A local version, on a computer and inside a DAW, stays available: it lets the product be validated with a public release before the hardware exists.

What exists today and what is missing:

- **The engine runs on Linux ARM64**, and CI builds and tests it there, but **there is no ALSA backend**: on Linux `dsp-cli serve` only runs the simulation. MIDI on Linux is a stub (`inputs_none.cpp`).
- **The server is local-only by design**: it binds `127.0.0.1`, accepts only local `Origin`s and a token printed at start ([protocol](../protocol/ui-engine-v1.md)). It hosts **one engine and one graph** (`ServeHost`). It does not serve the UI files: the desktop apps load them in a WebView, development opens them from disk.
- **There is no plugin yet.** ADR-0001 chose CLAP + clap-wrapper (VST3, AUv2) and a WebView UI; phase E1 of the [engine analysis](../architecture/engine-analysis.md) was never started.
- The spec planned **USB Audio Class 2** (gadget mode) as the way to use the device from a computer (§6.3, SYS-14). On the Pi 5 the USB-C port is also the power input, which makes gadget mode awkward (§6.3). Ethernet works the same on every build and every OS.
- The design canvas already has an 800×600 device screen, a plugin window and a mobile layout (`docs/design/ui-titanio`).

## Decision

### 1. One software, editions are hardware profiles

There is a single engine, a single daemon and a single UI. An edition is a **unit profile** (`configs/units/<board>.json`, next to the I/O profiles of `configs/devices`), detected at start from the board (device-tree `model`) and the sound card (ALSA card id). The profile says which edition it is, which audio I/O exists, which logical-port map to use (ADR-0002) and which defaults apply (CPU budget, number of network sessions, RIG or LIVE as the home app). The edition is **not a license check**: nothing is locked in software. A Pi with the HAT is a Free unit with local audio.

`hello` gains `unit` (edition, platform, model, hostname; `device` already names the audio device) and `capabilities` (local audio, network insert, display, maximum sessions), and the UI adapts to them. For example, a Free unit without an ADC/DAC offers no local rig, and a Live Pro starts on LIVE with 16 inputs.

### 2. A Linux device daemon

`dsp-cli serve` becomes the device service (a `hephaestusd` systemd unit with a dedicated user). It needs:

- an **ALSA backend** (`backends/alsa`): direct `hw:` access, full duplex, the format and periods actually negotiated, xrun recovery and coordinated start (spec F1). It fills `audio::DeviceInfo` like CoreAudio does, so selection, profiles and routing stay shared (ADR-0002);
- **real-time setup** (`platform/linux`): SCHED_FIFO for the audio thread, `mlockall`, CPU affinity, RT limits checked at start and reported in `hello`;
- **persistence**: last rig or show, audio choice (`AudioMemory`, already in place), safe mute at boot, last known good graph;
- a **Linux MIDI backend** (ALSA sequencer: USB MIDI now, the DIN UART later).

### 3. The device serves its UI on the LAN, with pairing

- The daemon serves `ui/` over HTTP itself. IXWebSocket, which we already use, has an HTTP server: to be verified, with cpp-httplib (MIT) as the fallback. The WebSocket answers on the same port. A browser on a phone or a Mac opens `http://<name>.local:8787/`, and the page connects back to its own origin.
- **LAN access is opt-in per device** (on by default only on hardware editions; a computer stays on `127.0.0.1`).
- **Pairing**: a new client asks for access, and the device shows a short code on its screen (or in the log if it has no screen). The client sends the code back and gets a long-lived client token, which can be revoked from the settings. The current per-start token stays for localhost.
- **Origin policy**: same-origin pages served by the device are accepted. Other origins are refused, as today.
- **Discovery**: mDNS/DNS-SD `_hephaestus._tcp`. On the device this is an Avahi service file, with no code. The plugin and the desktop app browse with the OS API (dns_sd on macOS, DnsServiceBrowse on Windows). A manual IP address is always possible.

### 4. Sessions: one local, many remote

The device hosts several independent engines:

- the **local session**: the graph on the device's own ADC/DAC, driven by the ALSA clock. It exists only when the profile has audio I/O;
- **insert sessions**: one per plugin instance in a DAW. Each has its own graph, sample rate and block size, and is driven by the audio the DAW sends.

A session is an `Engine` plus its protocol handler (today's `ServeHost` minus the device-wide parts). **One WebSocket connection = one session** (`?session=local|<id>`). The v1 messages therefore stay as they are; only who receives them changes. Device-wide resources stay global and shared by all sessions: assets, block presets, rigs and shows, MIDI settings, the audio device, network and display settings.

**CPU admission control**: each session declares its budget (from the telemetry cost of its graph and its block period). The device refuses a new session or a graph that would exceed the profile's budget, with an explicit error, instead of dropping out. On a Pi 5 the starting assignment is core 0 for the system, UI and browser, cores 1–2 for insert sessions and core 3 for the local session. These are measured and adjustable, not assumed.

### 5. The plugin: local engine or remote insert

The plugin is built with CLAP + clap-wrapper (CLAP, VST3, AUv2; ADR-0001) and has two modes, chosen in its window:

- **Local**: the engine runs inside the plugin, on the computer, as ADR-0001 planned. The UI talks to it through the WebView bridge with the same v1 messages. This is the first mode to build: it proves the plugin shell (state, latency, parameters, UI) with no network involved.
- **Remote** ("network plugin"): the plugin is a thin proxy and the audio is processed by a hardware unit. The rest of this section describes this mode.

In remote mode:

- **Audio** goes over a new UDP protocol (`hep_netaudio`, a library shared by the plugin and the device, testable over loopback). The plugin opens the session over WebSocket (`session.open`: rate, block size, channels), and receives a UDP port, a session key and the latency in blocks. Each audio block travels as datagrams with a session id, sequence number, frame offset and samples (float32), and comes back processed with the same sequence number. Blocks larger than one datagram are split, and jumbo frames are not required. Bandwidth is small: stereo at 48 kHz is about 3 Mbit/s each way, and eight channels about 12 Mbit/s.
- **Fixed, reported latency**: the plugin outputs the block it sent *k* blocks earlier and declares *k* × block (plus the graph's own latency) to the host, so the DAW compensates it. *k* is chosen at open time from the measured round trip. A block that is late is lost: the plugin crossfades to the dry signal, counts the loss and shows it. It never waits on the audio thread. Socket I/O runs on its own threads with lock-free queues.
- **Offline render** (bounce): the plugin switches to a synchronous mode and waits for each block, so the render is exact whatever the network does.
- **The clock is the DAW's**: an insert session processes what arrives, so there is no drift to correct. The local session keeps the ALSA clock, and the two never share a buffer.
- **State** lives in the DAW project: the session's graph document plus the hashes of its assets. When a project is loaded, the plugin pushes the graph. If the device lacks an asset, the plugin uploads it from its own cache. With no device reachable the plugin passes audio dry, keeps its state and says so.
- **Parameters**: the host sees macro slots, mapped like MIDI (ADR-0001, `ControlMapping`). Changes travel over the WebSocket in v1. Sample-accurate automation in the UDP packets is a later step.
- **UI**: the plugin window is a WebView on the device's own page, scoped to the session (`/editor/?session=<id>`). There is a single UI everywhere, and a plugin update is not needed when the UI changes.
- **Switching** between local and remote keeps the graph: the plugin pushes its state to the other side, and the assets follow by hash.

The Free Pi does **not** act as a USB audio interface: it reaches a computer over Ethernet only. USB Audio Class 2 (§6.3) stays a candidate for the Pro builds, to be decided with each board.

### 6. External touch screen

- The reference screen is an external portable monitor, the **InnoView INVPM001**: video over HDMI (micro-HDMI on the Pi 5) or USB-C, touch over USB. Its resolution, touch controller and power needs are to be checked on the unit; the UI must not depend on one resolution anyway.
- When a display is connected (DRM hotplug, a udev rule), systemd starts a **kiosk**: a minimal Wayland compositor (`cage`) running a browser in full screen (WPE `cog` or Chromium; to be measured on the Pi) on the local page with `?kiosk=1`. Unplugging the display stops it.
- The kiosk never runs on the audio cores. Its rendering frame rate is capped, and telemetry already arrives at about 15 Hz.
- `?kiosk=1` turns on the **touch profile** of the UI: no hover, targets of at least 44 px, an on-screen keyboard for names, no browser chrome, screen sleep and brightness, and folding panels instead of scrolling (the direction already taken by the LIVE redesign).

### 7. Changes to the specification

- **Ethernet is the way to use a hardware unit from a computer**. SYS-14 (UAC2) no longer applies to the Free build, and stays a candidate for the Pro builds. On a computer, the free apps use the computer's own audio interface, as they already do (CoreAudio, WASAPI, ASIO).
- **16×16 for Live Pro** extends SYS-01 for that edition. The engine already allows 64 graph ports (`kMaxGraphPorts`), 16 LIVE outputs and an 18-row matrix (ADR-0005). The logical-port reference of §4 needs a 16×16 map.
- The Radxa CM5 (§2.3) is confirmed as the board for the dedicated hardware. The **Radxa Orion O6N** (CIX P1, Armv9) is being evaluated as an alternative: its I²S/TDM audio lines, mainline kernel and RT support, and power and heat must be checked before it is chosen.

## Changes by area

### Engine and services

| Change | Where | Notes |
|---|---|---|
| ALSA backend | `backends/alsa` | Discovery, full duplex, mmap or read/write, xruns; unit tests against an injected fake PCM; real tests on the Pi |
| RT setup on Linux | `platform/linux` | Priority, memlock, affinity, checks and reporting |
| Linux MIDI | `backends/midi` | ALSA sequencer input and output |
| Unit profiles | `configs/units`, `core/control` | Board and card detection, edition, capabilities, 16×16 port map |
| Session manager | `core/control` | N × (`Engine` + handler), global resources, per-session limits, admission |
| Network audio | new `hep_netaudio` | UDP protocol, jitter buffer, loss counting, loopback tests |
| HTTP + LAN security | `apps/dsp-cli` | Static UI, bind setting, pairing, client tokens, Origin policy |
| Discovery | packaging + plugin | Avahi service file; dns_sd / DnsServiceBrowse in clients |
| Plugin | new `plugin/` | CLAP entry, clap-wrapper → VST3/AUv2, choc WebView, state, latency, macro slots; local engine in process, or remote proxy |
| Packaging | `tools/`, CI | `.deb` arm64 (CPack), systemd units, udev rules, kiosk; later a bootable image with A/B update (spec §10) |

### Protocol (additive: v1 stays valid)

| Message | Purpose |
|---|---|
| `hello.unit`, `hello.capabilities`, `hello.session` | Edition, platform, what this unit can do, which session this connection is on |
| `session.list` / `sessions`, `session.open`, `session.close` | Insert sessions: open with rate, block and channels; the `ack` carries the UDP port, key and latency blocks |
| `pair.request`, `pair.confirm`, `clients.list`, `clients.revoke` | LAN pairing and client tokens |
| `system.info`, `system.settings` | Hostname, network, display (brightness, sleep, rotation); later `system.update`, `system.reboot` |
| UDP `hep_netaudio` v1 | Binary: header (magic, version, session, sequence, frames, offset, channels, flags) and float32 samples |

### UI

- **Served by the device**: every page works from `http://<device>/`, and the client connects back to its own origin.
- **Device home**: the sessions (the local RIG or LIVE, and each plugin instance with the DAW track name), the edition, network state and pairing code, and settings.
- **Plugin window**: the same editor scoped to one session, sized for a plugin window (the design canvas has a board for it), plus a connection strip (device, latency, losses).
- **Touch profile** (`?kiosk=1`): first for LIVE, then a touch mode for the RIG graph (drag, long press, pinch) or the simpler device page of the canvas (800×600 with encoders).
- **Settings**: network (name, address, pairing, revoke), display, updates. All strings go through `ui/locales`.

## Phases (first: the Free proof of concept on the Pi 5)

| Phase | Content | Gate |
|---|---|---|
| **P0 — bring-up** | Raspberry Pi OS Lite 64-bit; HAT driver and card inventory (spec F0 commands); build on the Pi; `dsp-cli bench` and offline renders for the CPU cost of NAM, IR and the reference graphs. No new code | Device inventory, CPU table per block on the Pi 5 |
| **P1 — local audio** | ALSA backend, RT setup, `serve` on the HAT | Spec G1: stable simultaneous 8×8 at 48 kHz, buffers and round trip measured, 2 h without xruns |
| **P2 — LAN** | HTTP UI from the device, bind setting, pairing, Avahi; the desktop app can open a device | The Pi edited from the Mac's browser and from a phone |
| **P3a — plugin, local** | CLAP plugin with the engine in process (stereo insert), WebView bridge, state, latency, macro slots; then VST3/AUv2 | Loads and saves in Logic, Reaper and Ableton; `clap-validator`, `pluginval`, `auval` pass |
| **P3b — plugin, remote** | `hep_netaudio`, sessions on the device, remote mode of the plugin | On the Mac against `dsp-cli serve` first, then against the Pi: latency, losses over 1 h, exact offline render |
| **P4 — touch** | Kiosk service on hotplug, touch profile of LIVE | Touch screen plugged into the Pi, audio unaffected (no xruns, CPU measured) |
| **P5 — packaging** | `.deb`, systemd, udev, Linux MIDI; then the first image | Install from scratch with one command; restart and power-cycle tests |

**P3 can start before the Pi arrives.** The local plugin needs no hardware at all, and the remote mode talks to any engine host, so it can be tested on the Mac against `dsp-cli serve`. The ALSA backend can also be written and unit-tested in the Linux CI with a fake PCM; only its real test needs the HAT.

## Progress

- **P3a, first step (2026-12-27)**: CLAP, VST3 and AUv2 on macOS with the engine in process, stereo insert, the state in the DAW project, latency reported, the RIG editor in the plugin window, the rig library shared with the RIG app. clap-validator, pluginval (strictness 5) and auval pass. The window talks to its engine over a loopback WebSocket with its own token, as the desktop apps do, instead of a WebView bridge: the editor runs unchanged, and the remote mode will point the same window at a unit. Then: 16 macro slots as host parameters, applied at their sample offset on the audio thread (`Engine::setParamNow`), saved in the state, assigned through `macro.set` (the assignment UI belongs to the control-surface work), and the DAW's tempo. Still to do in P3a: Windows. See [docs/plugin.md](../plugin.md).
- **P1, first step (2026-12-27)**: `backends/alsa`. A libasound-independent duplex loop (`duplex.cpp`, unit-tested on every platform with a fake PCM): interleaved blocking read/write of one period, playback two periods ahead, capture and playback linked when the card allows it, xruns counted and recovered, a lost device ending the stream. On Linux, the snd_pcm adapter (direct `hw:`, no resampling, the card's best format S32 → S24 → float → S16, exact channels and rate), the device list (`hw:CARD=<id>,DEV=<n>`, channels, common rates, period range per direction), and a stream thread at SCHED_FIFO 80 with locked memory when the system grants them. ALSA devices are never paired (two cards are two clocks). Built and unit-tested for Linux arm64 in a local Ubuntu 24.04 container; the hardware run waits for the Pi.
- **P2, first step (2026-12-27)**: `dsp-cli serve --lan yes` serves `ui/` over HTTP on the WebSocket's port (IXWebSocket's HTTP server: no new dependency), accepts the device's own pages as Origin, pairs new browsers with a 6-digit code printed in the console with the requester's address (pairing open 10 minutes after start or 2 minutes on request, 2-minute codes never replaced while valid, 5 tries each, a 15-minute lock after 20 wrong codes), refuses host names other than IP addresses, `localhost`, `.local` and configured names (DNS rebinding), accepts pairing only from the device's own pages, keeps the client tokens as SHA-256 hashes in `clients.json`, and lists/revokes clients over the protocol (`clients.list`, `clients.revoke`). The editor and LIVE pages served by the device connect back to their origin; `/pair/` is the pairing page. A security review drove these rules; open from it: the token in the WebSocket address and no TLS (a trusted network is assumed for now). `installer/linux/hephaestus.avahi.service` announces `_hephaestus._tcp`. Tested end to end from headless Chrome over the Mac's LAN address. Then `hello.unit` and `hello.capabilities` from unit profiles (`configs/units/pi5.json`, `desktop.json`; matched by platform and device-tree model, local audio from the full-duplex cards, HDMI ignored on the Pi; the HAT's card id is pinned once the board is here). Still to do in P2: the client list in the settings UI, the code on the device screen (P4).
- **P3b, first step (2026-12-27)**: `core/netaudio`, the audio transport of the remote insert ([docs/protocol/netaudio-v1.md](../protocol/netaudio-v1.md)): datagrams authenticated with SipHash-2-4 and the session key, blocks cut to fit a standard MTU and reassembled, the plugin side (fixed latency *(k + 1)·B*, a lost block crossfaded to dry and counted, the audio thread never waiting except in a bounce), the unit side (each block processed once, in order, sent back to its sender) and a portable UDP socket. Tested in memory and over loopback sockets, in real time and offline, under ThreadSanitizer and AddressSanitizer; a C++ review drove the ring's seqlock, replay refusal and flood bounds. Still to do in P3b: sessions in the daemon (`session.open`), the plugin's remote mode, *k* from the measured round trip.

## Risks

- **HAT driver on the Pi 5**: the 8×8 board depends on the Pi 5 multichannel audio lines and the vendor's overlay (spec §2.1). P0 checks this before any code.
- **Network jitter**: Wi-Fi is not suitable for audio. Inserts require wired Ethernet, and the plugin says so when the round trip is unstable. Switches with energy saving can add latency spikes, so this must be measured.
- **CPU sharing on the Pi 5**: four cores for the local graph, insert sessions, UI and the kiosk browser. Admission control and core assignment are mandatory, not optimisations.
- **DAW behaviour**: hosts differ in how they handle latency changes, offline render flags and plugin threads. The plugin must be validated on Logic, Reaper and Ableton (`clap-validator`, `pluginval`, `auval`).
- **LAN security**: a device on a shared network accepts graphs and files. Pairing, tokens and Origin checks are required before LAN access is on by default.
- **Distribution**: a macOS plugin needs signing and notarisation (Apple Developer ID), as already noted for the apps.

## Decided (2026-12-27)

- The plugin keeps a **local mode**, useful to validate the product with a public release.
- **Radxa CM5** for the dedicated hardware; the **Radxa Orion O6N** under evaluation.
- The **Free Pi** connects to computers over Ethernet only; USB audio is the computer's own interface, used by the free desktop apps.
- Reference touch screen: **InnoView INVPM001** (external portable monitor).
- The **Free builds offer RIG and LIVE**; the Pro builds have their own focus.

## Open questions

1. Orion O6N or CM5 for each Pro build, after the evaluation above.
2. USB audio (UAC2) for the Pro builds, next to Ethernet.
