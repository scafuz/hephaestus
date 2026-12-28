# The plugins (CLAP, VST3, AU)

Hephaestus inside a DAW: the same engine and the same pages as the desktop apps, on the DAW's track. Two plugins, as two apps (ADR-0005): **Hephaestus**, the rig editor, and **Hephaestus LIVE**, the mixing console. This is the **local** mode of [ADR-0006](adr/0006-hardware-editions-network-plugin.md) §5: the engine runs inside the plugin, on the computer. The **remote** mode, where the audio goes to a Hephaestus unit over Ethernet, comes later.

## Formats and installation

One code base, three bundles per plugin (macOS for now; the Windows CLAP and VST3 build from the same CMake but are built and tested only on GitHub runners):

| Format | Bundles | Install in |
|---|---|---|
| CLAP | `Hephaestus.clap`, `Hephaestus LIVE.clap` | `~/Library/Audio/Plug-Ins/CLAP` |
| VST3 | `Hephaestus.vst3`, `Hephaestus LIVE.vst3` | `~/Library/Audio/Plug-Ins/VST3` |
| AUv2 | `Hephaestus.component` (`aufx HpFx Hphs`), `Hephaestus LIVE.component` (`aufx HpLv Hphs`) | `~/Library/Audio/Plug-Ins/Components` |

The VST3 SDK is MIT-licensed since 3.8 (clap-wrapper pins 3.8.0): no agreement with Steinberg is needed to build or distribute the VST3 plugins. ASIO is another matter: it concerns only the desktop apps on Windows, never the plugins (the DAW owns the audio device).

The releases ship only the RIG plugin. The LIVE plugin builds and works (in GarageBand too), but a console inside a DAW's mixer has little use: it stays experimental, built from source. The LIVE plugin opens the LIVE page and the `live-start.json` graph, and uses the LIVE app's show library (`shows`) and its own MIDI file (`plugin-live-midi.json`).

Built by `cmake --build --preset macos-arm64-release` into `build/macos-arm64-release/plugin/`. The bundles are not signed yet: a DAW on another Mac needs them signed and notarised (an Apple Developer ID).

## What it does

- **Virtual inputs and outputs: four stereo buses each way** (`plugin/core/include/hep/plugin/buses.hpp`). Bus *b* carries the graph's ports 2*b*+1 and 2*b*+2, with the names of the editor's port pickers:

  | Bus | Inputs | Outputs |
  |---|---|---|
  | main | `In 1-2` | `Out 1-2` |
  | aux 1 | `In 3-4` | `Out 3-4` |
  | aux 2 | `In 5-6` | `Out 5-6` |
  | aux 3 | `In 7-8` | `Out 7-8` |

  As a plain insert only the main bus is used: the track's left channel is IN 1, the right one IN 2, and the rig plays on OUT 1-2. Route the plugin's other outputs to their own tracks (or its other inputs from other tracks) and the rig's paths become separate channels: for example a four-cable path on OUT 3, a dry DI path on OUT 5-6, each recorded on its own track. A bus the host leaves inactive reads as silence; an output the graph does not use is silent. The start graph of the rig plugin is the guitar rig (`configs/graphs/guitar-rig.json`): mono guitar on the left input, stereo out.
- **The page is the app's** (the rig editor, or the LIVE console), in the plugin window, resizable. It shows `PLUGIN` and the DAW's name in the status bar. The Audio and MIDI buttons are hidden: the DAW owns the audio device and the MIDI ports.
- **The state saved in the DAW project is the graph** (`{"format": "hephaestus.plugin", "version": 1, "graph": {…}}`), live parameter values included. IRs and NAM models are saved by hash: they must be in the library of the computer that opens the project.
- **The same library as the apps**: IRs and NAM models, block presets, and the rig library of the RIG app. A rig saved in the app opens in the DAW, and one saved from the plugin appears in the app. The 101 factory rigs come with the plugin.
- Every instance shares these folders: the last instance to save a rig or a block preset wins, as between two app windows. Files are written atomically, so a save never leaves a half-written file.
- **Latency** is the graph's (oversampling, NAM resampling), reported to the DAW, which compensates it. When an edit changes it, the plugin asks the DAW to restart it so the new value is used.
- **Offline render** (bounce): the engine knows when the DAW renders faster than real time.
- **16 macros for automation**: the DAW sees 16 parameters, `Macro 1` … `Macro 16` (or the slot's name), 0–100 %. Each macro drives any number of block parameters, each over a range of its knob's travel (0..127, as in MIDI mappings; lo > hi inverts), and block bypasses (on from 50 %). Automation is applied at the exact sample offset inside the block where it arrives; the graph document, the editor's knobs and the saved state follow within a telemetry tick. Macros and their values are saved in the project. For now they are assigned with the `macro.set` protocol message (below): the assignment UI will come with the control-surface work.
- **The DAW's tempo**: when the transport has one, tempo-synced parameters (delay times, modulation rates) follow it, and the editor shows it.
- Any sample rate and block size the DAW chooses.

Not there yet:
- An editor panel to assign macros (planned with control-surface standards rather than a one-off panel).
- Windows builds tested on a real DAW, and Linux builds.

## Macro messages (plugin only)

| type | Fields | Effect |
|---|---|---|
| `macro.list` | | Replies `macros`. |
| `macro.set` | `index` (0–15), optional `name` (at most 64 bytes, empty = `Macro <n>`), `targets`: at most 32 of `{ "node", "param", "range": [lo, hi] }` (range in 0..127, default [0, 127]) or `{ "node", "bypass": true }` | Replaces the slot. Targets need not be in the current graph: missing ones are ignored, so a macro survives a rig change and works again with the next rig that has the block. Errors: `bad_request`, `invalid_value`. Everyone receives `macros`; the DAW rescans the parameter names. |

**`macros`** (also in the welcome sequence): `macros`, 16 entries `{ index, name, value (0..1), targets }`.

In the state: `"macros": [ { "index", "name", "value", "targets" } ]`, only the slots in use. A state without `macros` (an older project) clears them.

## How it works

```
DAW ── process() ──▶ HepPlugin (CLAP; VST3/AU via clap-wrapper)
                        │
                        ▼
                     LocalEngine ── Engine (the same as the apps)
                        ▲
   plugin window ── WebView (choc) ── window bindings ── EditorBridge
```

- `plugin/core` (`hep_plugin_core`): `LocalEngine`, the engine without a device. It runs the DAW's blocks (copying the inputs first, since hosts process in place), saves and restores the state, and reports latency. It is independent of any plugin format and covered by `tests/unit/test_plugin_engine.cpp`. `EditorBridge` carries the protocol between the window and the engine ([protocol](protocol/ui-engine-v1.md)): requests, replies, broadcasts and telemetry at ~15 Hz, on its own thread (`tests/unit/test_plugin_editor_bridge.cpp`).
- **No socket**: GarageBand and Logic run AUs out of process, in a sandbox that refuses inbound connections, so the window cannot reach a loopback WebSocket. The plugin's page gets a `WebSocket` stand-in (installed by the view before the page loads, for the address `ws://127.0.0.1:0/`) that posts messages through bound window functions and receives them by script; the page code is the same as the apps'. Page errors go to the unified log (`log show --predicate 'eventMessage CONTAINS "hephaestus:"'`).
- **Finding the bundle**: some hosts create the plugin before `clap_entry.init`, or give it no path (the out-of-process AU): the plugin then finds its Resources folder from its own binary (`dladdr`, `GetModuleFileNameW`).
- `plugin/editor` (`hep_plugin_editor`): `EditorServer`, a loopback WebSocket for `plugin-editor-dev` (a browser on the plugin's engine), with the same token rules as `dsp-cli serve`. Tests: `tests/unit/test_plugin_editor_server.cpp`.
- `plugin/clap`: the CLAP plugin and its window. `make_clapfirst_plugins` (clap-wrapper) builds the CLAP, VST3 and AUv2 bundles around it, and the build copies the editor's files into each bundle's `Contents/Resources`.

## Development

`plugin-window-dev <ui dir> <graph.json>` (macOS) opens the plugin's window and in-process link without a DAW, prints the page's errors and what it shows after a few seconds, then quits.

`plugin-editor-dev <graph.json> [--live]` runs the plugin's engine (every bus) and editor server without a DAW, and prints the page's address (`--live`: the LIVE page and library). Open it in a browser from a static server on `ui/`, for example `cd ui && python3 -m http.server 8811`, then `http://127.0.0.1:8811/editor/index.html?ws=…&token=…`.

Validating the bundles (the tools are downloaded by hand and are not part of the build):

```sh
clap-validator validate build/macos-arm64-release/plugin/Hephaestus.clap
pluginval --strictness-level 5 --validate build/macos-arm64-release/plugin/Hephaestus.vst3
auval -v aufx HpFx Hphs   # after copying the .component into ~/Library/Audio/Plug-Ins/Components
```

When the plugin was first built, all three passed: clap-validator with no failures (33 passed, including the parameter and state-reproducibility tests), pluginval at strictness 5, and auval.
