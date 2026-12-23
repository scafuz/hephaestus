# Hephaestus

DSP multi-effects for guitar and bass: a single C++20 engine for plugins (CLAP/VST3/AU), a macOS app and Linux ARM64 hardware (Raspberry Pi 5 → Radxa CM5).

- Specification: [`docs/specification.md`](docs/specification.md)
- Engine analysis: [`docs/architecture/engine-analysis.md`](docs/architecture/engine-analysis.md)
- Decisions: [`docs/adr/`](docs/adr/) · Licenses: [`docs/THIRD_PARTY.md`](docs/THIRD_PARTY.md)

## Screenshots

![The editor: a rig with two cabinets in parallel, the block library and the inspector](docs/images/editor.png)

| | |
|---|---|
| ![Amp block in the extended editor, with its tone-stack response](docs/images/amp-editor.png) | ![Sidechain: the delay mix follows the output level of another block](docs/images/sidechain.png) |
| **Amp** · six voicings, tone-stack response, power-amp sag | **Sidechain** · any knob follows a block's level, with its own attack and release |
| ![Graphic EQ with 11 bands](docs/images/graphic-eq.png) | ![Rig library: 100 ready-made rigs in 16 styles](docs/images/rig-browser.png) |
| **Graphic EQ** · 5, 7 or 11 bands, guitar and bass voicings | **Rig library** · 100 ready-made rigs, searchable by style |

## Status: E0 (skeleton)

| Component | Status |
|---|---|
| `hep_dsp` — header-only kernels (smoother, gain, FTZ) | ✅ |
| `hep_engine` — `Node`, compiled graph, RT `Engine` (atomic snapshots, SPSC queues, meters, NaN guard) | ✅ |
| Nodes: 19 effects and utilities (table below), each with its own tests | ✅ |
| `hep_control` — JSON graph v1, node catalog, structured diagnostics | ✅ |
| Module descriptors (groups, curves, units, own meters) and RT telemetry per port and per node (peak, RMS, hold, clip, CPU) | ✅ |
| UI ↔ engine protocol v1 over local WebSocket (`dsp-cli serve`, live or `--sim yes`), JS client and console with generated panels | ✅ |
| Editor (`ui/editor/`, from the Main design): graph with cables, library, block insertion/removal/moving (drag'n'drop), parallel branches, knob inspector, meters | ✅ |
| Block editors (Editors design): models, live visualizations, A/B, global tempo with tap | ✅ |
| Offline backend — WAV f32/s24/s16, deterministic render | ✅ |
| `dsp-cli` — `nodes`, `validate`, `render`, `bench`, `tones`, `devices`, `profile`, `run`, `serve` | ✅ |
| `hep_audio` — device discovery and negotiation, I/O profiles (logical ports ↔ real channels), RT routing, safety ramp | ✅ |
| CoreAudio HAL backend (macOS) — enumeration verified; streaming not yet tested with the 4×4 interface | 🟡 |
| CI macOS arm64 + Linux arm64 | ✅ configured, not yet run (repository not published) |
| CLAP/VST3/AU plugins, ALSA backend, P0+ effects | ⏳ E1+ |

## Build

Requirements: CMake ≥ 3.25, Ninja, Clang/GCC with C++20. Dependencies are downloaded by CMake with a verified hash.

```sh
# macOS Apple Silicon
cmake --preset macos-arm64-release
cmake --build --preset macos-arm64-release
ctest --preset macos-arm64-release

# Linux ARM64 (Pi 5 / Radxa), native build
cmake --preset linux-arm64-release
cmake --build --preset linux-arm64-release
ctest --preset linux-arm64-release
```

Other presets: `macos-arm64-debug`, `macos-arm64-asan` (AddressSanitizer + UBSan), `linux-arm64-debug`. `-DHEP_WERROR=ON` treats warnings as errors (enabled in CI). No `-ffast-math`.

## Using `dsp-cli`

```sh
CLI=build/macos-arm64-release/apps/dsp-cli/dsp-cli

$CLI nodes                                          # node catalog (JSON, for the UI)
$CLI validate configs/graphs/b0-gain-8x8.json       # JSON diagnostics, exit 1 if invalid
$CLI tones /tmp/tones8.wav                          # 8-channel fixture: tone + impulse per channel
$CLI render configs/graphs/passthrough-8x8.json /tmp/tones8.wav /tmp/out.wav --block 7,64,13 --format s24
$CLI bench configs/graphs/b0-gain-8x8.json --block 32 --seconds 10
$CLI asset import cab-4x12.wav lead.nam             # adds IRs and NAM models to the library
$CLI asset import cab.wav --category cabinets/guitar/4x12 --collection "My pack"
$CLI asset list                                     # library contents (JSON, one line per file)
tools/import_ir_packs.py ~/Downloads/ir-packs --dry-run   # archives IR packs: engine sample rate, category from the cabinet
```

### IRs and NAM models: the file library

Blocks that use files (`hep.ir`, NAM models) do not reference them by path but by content: the graph says `"assets": { "ir": "sha256:…" }` and the file lives in the user's library (`~/Library/Application Support/Hephaestus/assets` on macOS, `$XDG_DATA_HOME/hephaestus/assets` elsewhere; `--assets DIR` to choose another one). This way a preset does not break if you move the files, and two identical files are the same file ([ADR-0003](docs/adr/0003-amps-irs-nam-assets.md)). From the editor: select the block, then *Import…* in the inspector (or drag the file onto the panel); the file is checked before it is saved (readable WAV, mono or stereo, not silent, at most 10 s; NAM JSON with architecture and weights; at most 32 MB). A graph that references a missing file does not load, and the error names the block. The library is organized like a file manager (*Files* button in the header, or *Browse…* in the block's slot): a fixed tree of categories (`cabinets/guitar/{1x12,2x12,4x12}`, `cabinets/bass/{1x15,2x10,4x10,8x10}`, `instruments/…`, `reverbs/{rooms,halls,churches,plates,springs,chambers}`, `microphones`, `studio/{preamps,equalizers,consoles}`, `speakers/{pa,monitors}`, `correction/{room,speakers,headphones}`, `experimental`; defined in `core/control/src/asset_categories.cpp`), files grouped by collection, search, rename, move, delete (not if the current preset uses it) and import straight into the open category. `tools/import_ir_packs.py` archives entire commercial packs: where the same IR exists at several sample rates and lengths it keeps the one at the engine's rate (48 kHz, `--rate`) and the preferred length (`--length 500`), derives the category from the cabinet (1x12, V412, LA212 → `cabinets/guitar/…`) and the collection from the folder. The file manager's *TONE3000* tab searches and downloads NAM models and IRs from [TONE3000](https://www.tone3000.com) with your account: you paste the public key once (publishable key, from the TONE3000 API settings), confirm a code at tone3000.com/activate, then search, open a tone and download the models you choose; they end up in the library filed by type (amps, full rigs, pedals, cabinets by size, reverbs) with author, license and a link to the source page. Everything happens in the browser (`ui/editor/js/tone3000.js`): the engine stays offline and the token only goes to tone3000.com over https. As the API terms require, downloads happen only on request: one model with its own button, or the ones you tick (even from several tones, at most 20 at a time), downloaded one after another; no bulk download of the catalog. We do not distribute third-party IRs or captures: use your own or those you have the right to use. To get started, `dsp-cli asset factory` adds five cabinets of our own (open 1x12, closed 2x12 and 4x12, bass 4x10 and 1x15, generated by the Cab Sim), and `./start.sh fx-ir --play` opens amp + IR loader; `./start.sh fx-nam --play` opens NAM + IR loader (import your own `.nam` from the inspector).

`bench` only measures the DSP cost on the build machine, without a device: it is a development benchmark, not a real-time qualification (spec §6.2).

## Audio interface setup

I/O is never assumed: [ADR-0002](docs/adr/0002-device-discovery-logical-ports.md).

```sh
$CLI devices                                        # real devices: IN/OUT channels, sample rates, buffers, mapping
$CLI run configs/graphs/b0-gain-8x8.json            # picks the full-duplex device by itself
$CLI run configs/graphs/b0-gain-8x8.json --device "UMC404" --block 64 --seconds 30
$CLI run configs/graphs/b0-gain-8x8.json --map in1=3,in3=none   # guitar on input 3, return 1 L disconnected
$CLI run configs/graphs/guitar-rig.json --device Speakers --input-device "MacBook Pro Microphone"  # input and output on two devices
$CLI profile save --map in1=3                       # makes the mapping permanent for this interface
```

- Graphs and presets use the **logical ports** of the 8×8 reference layout (spec §4).
- **Any interface works without configuration**: ports take the real channels in order of priority (in1 Guitar Hi-Z 1, in2 Hi-Z 2, in3-4 FX Return 1, in5-6 FX Return 2, in7-8 AUX; out1-2 Main, out3-4 FX Send 1, …). A 2×2 gets guitar and Main, a 4×4 adds FX loop 1, an 8×8 has everything, larger interfaces leave the extra channels free.
- For different wiring: `--map` for a single session, `profile save` for a personal profile tied to that interface (recognized by UID), saved in `~/Library/Application Support/Hephaestus/devices`. Priority: override > profile by UID > by name > by channel count > automatic. `configs/devices/` remains for the project's shared profiles.
- Ports not present on the device become silence, with a warning for each connection involved.
- The engine runs at the device's sample rate, whatever it is (tested from 8 to 192 kHz), without resampling. `--sr` is a preference: without it, 48 kHz if the device offers it, otherwise its current rate or the closest one; with `--strict-sr yes` a missing rate is an error. The buffer is adapted to the device's range. Every adaptation leaves a note.
- Input and output can be on two different devices (`--input-device`, or from the *Audio* panel): the engine joins them in a private aggregate, with the output as clock and drift compensation on the input, at the rate they have in common. The aggregate exists only while the stream is open. This does not apply to reference measurements.
- Outputs start muted and fade in. `run` stops if the device is disconnected or its sample rate changes; `serve` follows the new rate or switches to simulation.
- On the Mac the first `run` asks for microphone permission for the terminal.

## First sounds

Available effects (each one's parameters are in its descriptor, and the console shows them automatically):

| Family | Types |
|---|---|
| Dynamics | `hep.gate` (hold, hysteresis), `hep.comp` (Studio VCA, Opto, FET, Bus, Sustainer models; parallel mix, sidechain HPF, auto release), `hep.limiter` (stereo, brickwall) |
| Filters | `hep.eq` (5 bands + HPF/LPF), `hep.geq` and `hep.geq_bass` (graphic EQ with 5, 7 or 11 bands, guitar and bass), `hep.wah` (pedal, auto, LFO) |
| Drive and cabinet | `hep.drive` (2× oversampled; Boost, Overdrive, Distortion, Fuzz, Bass OD models with pedal-like gains: Overdrive 12–44 dB, Distortion 22–66 dB, Fuzz 30–65 dB; level 0 dB = bypass volume, up to +12 to push the next block; bass/treble, clean blend, bias, gate), `hep.cabsim` (filter-based), `hep.ir` (IR loader: cabinet or room impulse response from a mono/stereo WAV file up to 10 s, zero-latency convolution; resampled and loudness-normalized on load; mix, level, low/high cut; a stereo IR on a stereo line keeps both sides, on a mono line it is summed) |
| Amps | `hep.preamp` (2× oversampled; 1 to 3 cascaded gain stages of one device: 12AX7, 12AT7, EF86 tubes, JFET, silicon and germanium transistors, op-amp; silicon, germanium, LED, asymmetric clipping diodes; drive, bias, bright, bass/mid/treble, clean blend; level 0 dB ≈ bypass volume whatever the device, stages and drive), `hep.amp` (2× oversampled; generic Clean, Chime, Crunch, Lead, High Gain, Bass models: 2–4 triode preamp stages, three-pole passive bass/mid/treble tone stack, push-pull power amp with presence, depth, master and sag; bright; level 0 dB = bypass volume), `hep.nam` (Neural Amp Modeler A1/A2 captures from `.nam` files, via NeuralAmpModelerCore: input and output in dB, normalization to the loudness measured in the file (−18 dB); at sample rates other than the model's it runs with a fixed-latency resampler, 0 samples at 48 kHz, ~1.8 ms at 44.1/96 kHz; the model is checked on import and rejected if not safe to load) |
| Modulation | `hep.chorus` (Classic, Tri, Dimension, Vibrato), `hep.flanger` (Classic, Through-zero; HPF on the wet), `hep.phaser` (Classic 4–12 stages, Vibe), `hep.tremolo` (Bias, Optical, Harmonic; S&H; also auto-pan), `hep.rotary` (open/closed cabinet, microphone distance) |
| Delay, reverb | `hep.delay` (Digital, Tape, Analog, Multitap, Reverse, Dual; ping-pong, wow/flutter and independent sine + random modulation on L/R, crossfade on time changes in the digital models and glide on tape/analog, Hermite interpolation, feedback up to 110 % with a limiter in the loop, BBD bandwidth that drops with time, ducking with threshold and release, width), `hep.reverb` (16-line FDN: Room, Hall, Plate, Spring, Ambient, Shimmer; decay in seconds, Bass Decay with crossover, random tail modulation, ducking). On both, Mix keeps the dry at unity up to 50 % (50 % = full dry and wet), Kill Dry removes it for parallel loops |
| Pitch and utilities | `hep.pitch` (octaver / pitch shift), `hep.autotune` (correction to a key and scale, from natural to robotic), `hep.tuner`, `hep.gain`, `hep.pan` |
| Synth | `hep.synth`, two sources, alone or together. *Oscillators* (leads, bass lines; monophonic): a fast pitch tracker (YIN at fs/4, an estimate every 2.7 ms: note ready in ~24 ms on a low E, ~15 ms on a high E) plays two anti-aliased oscillators (sawtooth, square, triangle, sine) with interval and detune, sub and noise; legato, slides and bends move the pitch without retriggering (glide). *Guitar* (pads, chords; polyphonic): your own leveled signal, with octave down, octave up and squaring; it starts on the pick attack, without waiting for the pitch. Then for both: resonant LP 24/LP 12/band-pass/high-pass filter with envelope and key tracking, ADSR (or, with *Dynamics*, the string's natural decay), dynamics from picking strength, LFO (vibrato that grows after the attack, wobble on the filter), string-machine ensemble that makes the output stereo. `level` (synth) and `dry` (guitar), −60 dB = off. Place it on a clean signal, before the drive. `./start.sh fx-synth --play` |
| Routing | `hep.split` (sends the signal to 2–8 parallel branches, mono or stereo), `hep.mix` (sums the branches, each with its own level from −60 dB = muted to +12 dB, plus the output level); config `branches` and `channels`, the port for branch b, channel c is `b × channels + c` |

The "stereo" effects (limiter, flanger, phaser, tremolo) have two inputs: for a mono source connect the same output to both.

Stereo: the cables decide. A block with a single input becomes stereo by itself when it also receives the right side (port 1), with no configuration; `"config": { "channels": N }` remains for explicit cases. In the editor each block shows how it runs, M (mono), S (stereo) or M→S (it is the one that creates the stereo), and stereo cables are drawn with two lines, left and right; in the library M/S marks the blocks that follow their input. Gate, compressor, drive, cabinet, EQ, wah, pitch and tuner run in dual mono (same parameters on both sides; the GR meter shows the deeper one). Chorus, delay, reverb and rotary keep the dry signal stereo and compute the effect from the input (the chorus on each side, delay and reverb/rotary from the L+R sum). Pan on a pair becomes a balance. The editor does this by itself: a block that makes a mono section stereo carries the right side through to the outputs, widening the downstream blocks; removing it turns them back to mono. Global tempo: the graph has a `"tempo"` in BPM (default 120) that can be changed live with `tempo.set`; chorus, flanger, phaser and tremolo (LFO), delay (time) and reverb (pre-delay) have `sync` + `division` (1/1 … 1/16, dotted and triplets). The `model` parameter is always the block's first; changing model makes a fade of a few ms, without clicks. Parallel chains: *Parallel* (library, Routing category) dragged onto a cable inserts a split (`hep.split`, copies the signal to 2–8 branches) and a mix (`hep.mix`, sums them with a level per branch, −60 dB = muted, plus the output level); each branch is a cable of its own, empty branches have a placeholder to drag blocks onto, the inspector adds and removes branches. Deleting the split or the mix removes the parallel section while keeping all the blocks, in series. Branches are summed without latency compensation (the engine warns when they differ). Any block in the graph can be moved by dragging it onto another cable, with its parameters and files. Block presets: at the top of the inspector and of each block's editor a selector offers about twenty factory presets per type (amp, cabinet, drive, EQ, wah, compressor, gate, limiter, pitch, tremolo, chorus, flanger, phaser, rotary, delay, reverb, synth; data in `ui/presets/`, names translated in `ui/locales/<lang>/presets-*.js`, checked by `node ui/tools/preset-check.js --catalog <catalog>`) and your own: *Save* stores the block's current settings (including IR/NAM files) under a name, in the engine (`presets/blocks` next to the library, `--presets DIR` for another folder); an asterisk shows that you have changed something since choosing it. Rig library: the *Rigs* button at the top opens 100 ready-made complete chains (88 for guitar, 12 for bass, 16 styles from clean to metal, ambient, acoustic and synth; a quarter with parallel paths: wet/dry, two amps, two cabinets, stereo). The order of the blocks and the values follow the factory banks of the most popular multi-effects; each rig starts from the block presets and ends with a Gain that brings all rigs to the same volume. Loading one replaces the graph (it asks for confirmation) and its name appears at the top: the graph has an optional `"name"` (at most 64 bytes). Data in `ui/rigs/`, names in `ui/locales/<lang>/rigs.js`, checked by `node ui/tools/rig-check.js --catalog <catalog> [--out folder]`. To try them one at a time there is a preset per effect, `configs/graphs/fx-<name>.json`: `./start.sh fx-chorus --play`.

```sh
# Without an instrument: synthetic DI riff, run through the chain
python3 tools/make_di_riff.py demo/di-riff.wav
dsp-cli render configs/graphs/guitar-rig.json demo/di-riff.wav demo/guitar-rig.wav
afplay demo/guitar-rig.wav

# Without an interface, live: looped riff on headphones/speakers, the editor opens
./start.sh guitar-rig --play                # or: ./start.sh guitar-rig --play my-di.wav

# With the interface: guitar into input 1 (Hi-Z/Inst), headphones or monitors on Main 1/2
dsp-cli serve configs/graphs/guitar-rig.json        # then open the "editor" address printed by serve
dsp-cli run configs/graphs/guitar-rig.json          # audio only, no UI
```

Presets: `guitar-rig.json` (gate + compressor + crunch + cabinet + ping-pong delay + reverb, stereo from the delay onwards), `guitar-clean-ambient.json` (clean, ping-pong delay, large reverb).

## UI and protocol

```sh
$CLI serve configs/graphs/b0-gain-8x8.json --sim yes   # engine + WebSocket on 127.0.0.1:8787, simulated audio
# then open in the browser one of the addresses that serve prints (they contain the session token):
# ui/editor/index.html?ws=127.0.0.1:8787&token=…   editor: graph, library, inspector, meters
# ui/dev/index.html?ws=127.0.0.1:8787&token=…      development console: all generated panels
```

`./start.sh` opens the editor; with `HEP_UI=dev ./start.sh …` it opens the console.

In the editor: drag a block from the library onto a cable to insert it, or click it to add it after the selected block; Delete removes the selected block. Double-clicking a block (or "Editor" in the inspector) opens its full editor: models, live visualization (compressor curve with GR history, EQ/phaser/flanger response, LFO, drive curve and harmonics, reverb envelope, timeline of the delay repeats on the tempo grid, rotors), meters, all knobs and options, A/B comparison and reset. At the head of the graph is the global tempo: +/− (Shift = 5 BPM), TAP or the T key. Knobs move by dragging vertically (Shift = fine), with the scroll wheel or with the arrow keys; double-click = default value. Every change to the graph goes through `graph.load`: if the engine rejects it nothing changes and the editor shows the reason. "Export" saves the current graph (with the parameter values) as JSON, "Open…" loads it back.

Languages: the interface is in English and Italian (EN/IT buttons in the header, or `?lang=en`); the texts live in `ui/locales/<lang>/`, see [docs/i18n.md](docs/i18n.md) to add one.

Interface tests (graph editing, visualizations, translation completeness): `node --test ui/editor/test/*.test.js`.

Without `--sim` it uses the real device, with the same options as `run`; if no device is suitable it starts in simulation. The editor's *Audio* button changes output, input, sample rate and buffer while it plays: the engine recompiles the graph for the new stream and the parameters stay as you set them. The simulation is one of the devices in the list. Specification: [docs/protocol/ui-engine-v1.md](docs/protocol/ui-engine-v1.md). Reference design: [docs/design/](docs/design/README.md).

## Graph format (v1)

Ports are mono channels indexed from 0 (the UI shows them from 1). Multiple connections to the same input are summed, each with its own explicit `gainDb`: no implicit summing at +6 dB. Cycles are not allowed.

```json
{
  "version": 1,
  "io": { "inputs": 1, "outputs": 2 },
  "nodes": [
    { "id": "input-trim", "type": "hep.gain", "params": { "gain_db": -3 } },
    { "id": "pan", "type": "hep.pan", "params": { "pan": 0 } }
  ],
  "connections": [
    { "from": "in:0", "to": "input-trim:0" },
    { "from": "input-trim:0", "to": "pan:0" },
    { "from": "pan:0", "to": "out:0" },
    { "from": "pan:1", "to": "out:1" }
  ]
}
```

## Structure

```text
core/dsp/        hep_dsp      header-only DSP kernels, STL only
core/engine/     hep_engine   nodes, graph compiler, real-time engine
core/audio/      hep_audio    device model, negotiation, I/O profiles, RT routing
core/control/    hep_control  JSON documents, catalog, profiles (never on the audio thread)
backends/offline/             WAV I/O and rendering without a device
backends/coreaudio/           macOS CoreAudio HAL (enumeration + full-duplex IOProc)
configs/devices/              shared I/O profiles (optional)
apps/dsp-cli/                 CLI (serve: WebSocket, audio simulator)
ui/lib/hep-client.js          JS protocol client (no build step)
ui/editor/                    editor (Main design): graph, library, inspector
ui/locales/<lang>/            interface texts (ui.js) and block texts (nodes.js)
ui/dev/                       development console
docs/design/                  Claude Design export and derived requirements
configs/graphs/               example graphs
tests/unit/                   GoogleTest
```

## License

Code available under the [PolyForm Noncommercial License 1.0.0](LICENSE.md): free for personal use, study, research and non-commercial projects. Commercial use requires a separate license from the author; see [NOTICE.md](NOTICE.md). Third-party libraries keep their own licenses ([docs/THIRD_PARTY.md](docs/THIRD_PARTY.md)).
