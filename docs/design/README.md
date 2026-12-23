# UI design → engine requirements

`ui-titanio/` is the export of the Claude Design project "Multieffetto DSP — UI titanio" (21 Dec 2026): 10 artboards with simulated telemetry. To view it: `cd docs/design/ui-titanio && python3 -I -m http.server`, then open `Main.dc.html`.

This file lists what the design asks of the engine and what is still missing today. It is the basis for the UI ↔ engine protocol (E1).

## Inconsistencies to fix in the design

| Item | In the design | Engine decision |
|---|---|---|
| 4×4 / 8×8 selector | Manual switch on every screen | I/O is **detected** (ADR-0002): it becomes a read-only indicator (`N IN · M OUT`), plus an "Audio setup" page on Mac/plugin (device choice, port mapping, save profile). On the device it is fixed at 8×8. |
| Names of outputs 5–8 | Editor: BASS / FOH; Matrix: SEND 2 / AUX | Logical ports have the reference names of spec §4; the preset can give an **alias** (e.g. "OUT 5·6 BASS"). |
| "Chain 1 / FOH / Bass" lanes | Linear chains with splits | The engine stays a generic graph; lanes are UI metadata saved in the preset (`ui` in the JSON, ignored by the compiler). |

## What the engine needs, by area

**Already present:** graph with explicit summing in dB, validation, per-node latency, per-output peak, callback statistics, device setup with ports/channels (`streamSetupToJson`).

**Telemetry (Editor, Metering, Device, Mobile), ~15 Hz:**
- per-port meters for **input and output**: peak, RMS 300 ms, peak-hold 2 s, clip counter (today only output peaks);
- per-**node** meters: IN/OUT level and the node's own meters (compressor GR, tuner note/cents) declared in the descriptor;
- **CPU cost per node** (µs, P99) and callback P99.9, XRUNs, chain latency;
- system: SoC temperature, per-core load, clock lock (hardware only);
- Main analysis (true peak, short-term LUFS, correlation, 1/3-octave spectrum): computed off the audio thread, from a tap.

**Control:**
- parameters with units and display text ("1/4 · 469 ms"), enums, toggles, per-node bypass;
- **per-connection** gain and **phase inversion** (matrix crosspoints);
- presets (bank/number, atomic save with version, A/B), **scenes A–D**, tap tempo, tuner with mute;
- MIDI: mapping table (source, toggle/abs/log mode, preset/global scope), MIDI learn, outgoing PC/CC, expression;
- routing templates (matrix scenarios A–E).

**Later:** USB UAC2 sources/destinations (hardware only), NAM/IR library with import in the worker and crossfade, DAW macros and PDC in the plugin.

## Editor status (`ui/editor/`, Main artboard)

| Part of the design | Status |
|---|---|
| Top bar: sample rate, buffer, latency, XRUN, NaN, mode, device, callback load | ✅ real data |
| Block library (search, categories, drag onto a cable) | ✅ from the catalog |
| Graph with cables, IN/OUT/GR meters per block, CPU | ✅ (wrapping rows instead of lanes) |
| Inspector: knobs, choices, groups, own meters, CPU and % of budget | ✅ from the descriptors |
| Port meters with clip and peak-hold, names from the setup | ✅ |
| Presets (name, bank, save/A-B), scenes A–D, tap tempo | ⏳ needs `preset.*`, scenes and global tempo in the engine; for now Export/Open JSON |
| Per-block bypass | ⏳ needs bypass with crossfade in the engine |
| MIDI mapping and learn | ⏳ needs MIDI I/O |
| Per-block latency, SoC temperature, per-core load, clock lock, USB | ⏳ not yet in telemetry (or hardware only) |
| "Full editor" dialog (Editors artboard): models, visualization, meters, knobs/options, A/B, reset, tempo with TAP | ✅ |
| Bypass, block presets and MIDI Learn in the dialog; I/O Matrix, Metering, Assets | ⏳ next screens |

Every effect in the design has a node (`hep.gate`, `hep.comp`, `hep.limiter`, `hep.eq`, `hep.wah`, `hep.drive`, `hep.amp`, `hep.chorus`, `hep.flanger`, `hep.phaser`, `hep.tremolo`, `hep.rotary`, `hep.delay`, `hep.reverb`, `hep.pitch`, plus `hep.tuner`), with the models from the Editors windows for dynamics, drive, modulation, delay and reverb (e.g. Opto/FET, Tape/BBD, Shimmer). Still missing: the gate, EQ, wah and pitch models, and NAM/IR.
