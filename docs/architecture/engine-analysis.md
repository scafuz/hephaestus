# Hephaestus — DSP engine analysis

**Version:** 0.1 — 21 December 2026
**Source:** `docs/specification.md` v1.1 (§3–§8)
**Purpose:** define a single DSP engine that runs, without forks, in three hosts:

1. **Plugin** CLAP / VST3 / AUv2 for DAWs on macOS (and later Windows/Linux)
2. **Standalone macOS app** (Apple Silicon, CoreAudio, up to 8×8)
3. **Hardware**: headless daemon `dspd` on Linux ARM64 (Raspberry Pi 5 → Radxa CM5, ALSA `hw:`)

The plugin and the app are the vehicle for development and listening; the hardware remains the product. The interface (Claude Design) relies on the same control protocol in all three cases.

---

## 1. What the specification asks of the engine

| Area | Key requirement | Source |
|---|---|---|
| Internal format | Planar `float32`, 0 dBFS = 1.0, `double` for coefficients/accumulators | §3.1, §3.2 |
| Real-time | No malloc/locks/I/O/logging in the callback; immutable snapshots via atomic pointer, deferred reclamation | §3.3 |
| Graph | Compiled DAG, 1/2/N-channel nodes, split/merge/mix, latency compensation, feedback only in dedicated nodes, external loops as a temporal boundary | §4 |
| Parameters | Generic registry: stable instance IDs and parameter IDs, type, range, unit, smoothing; everything automatable via MIDI | §7.2 |
| Effects | P0→P3 catalogue (utility, filters, dynamics, drive with OS, amp, IR, modulations, delay, reverb, pitch, synth, looper) | §5 |
| Neural | NeuralAmpModelerCore, independent mono instances, native rate 48 kHz | §5.1 |
| Convolution | Low-latency direct head + partitioned FFT tail, 1k–8k (up to 2 s room) | §5.2 |
| Budget | 32 frames @ 48 kHz = 666.7 µs; P99.9 ≤ 70 % | §6.2 |
| Portability | Single DSP code base for macOS and Linux ARM64, separate backends, no global `-ffast-math` | SYS-05, §3.1 |
| Tests | DSP unit, offline golden, integration, RT, listening | §8 |

### 1.1 What changes with the plugin/app goal

The specification treats AU/VST3 as "possible wrappers in the future" (§2.2). Promoting them to a primary goal places these additional constraints on the core; none contradicts the specification:

| Constraint | Hardware | DAW plugin | Consequence for the core |
|---|---|---|---|
| Sample rate | Fixed 48 kHz | 44.1–192 kHz chosen by the host | Every node must work at any SR; `prepare()` recomputes everything |
| Block size | Fixed 32 (16/64) | Variable, even 1 sample or > 4096 | Already required by §3.2 ("variable quantum up to max"): split internally into sub-blocks ≤ `maxBlock` |
| Audio thread | Ours (SCHED_FIFO) | The host's | The engine never creates its own audio thread: it is a `process()` function called from outside |
| Instances | One | N in the same process | Any mutable global/static state is forbidden (const tables allowed) |
| I/O | 8×8 + 8×8 USB | Stereo, sidechain, optional multi-out | The graph sees abstract "ports"; the host decides how many and how to map them |
| Automation | MIDI CC | Host parameters, *fixed* set | Dynamic graph ↔ static parameter list: a layer of *slots* is needed (§4.4) |
| State | JSON preset on disk | Opaque blob saved in the DAW project | The plugin state *is* the JSON preset + asset manifest |
| Latency | Measured, documented | Reported to the host for PDC | `latencySamples()` per node, aggregated over the critical path, notified to the host when it changes |
| Offline render | Does not exist | Bounce faster than real time | No real-time dependency in the DSP; assets loaded synchronously if the host is offline |

**NAM and sample rate**: the models are trained at 48 kHz. On the hardware this is not a problem. In the plugin at 44.1/96 kHz the NAM node wraps an internal polyphase resampler (48 kHz ↔ host SR) with declared latency, as §5.1 provides ("quality SRC adapter with known latency"). IRs are resampled once, at load time, outside the audio thread.

---

## 2. Language: C++20

**Decision:** C++20 for the whole core and the adapters. Details in [ADR-0001](../adr/0001-language-and-libraries.md).

| Option | Pros | Cons | Outcome |
|---|---|---|---|
| **C++20** | De facto standard for audio; NeuralAmpModelerCore, Eigen, CLAP, VST3, AU, ALSA, CoreAudio are all C/C++; excellent NEON support with Clang/GCC; already chosen by the specification | Memory safety relies on discipline and sanitizers | **Chosen** |
| Rust (nih-plug) | Safety, great tooling, nih-plug ISC | NAM is C++ (the Rust ports are not the reference); FFI over Eigen; fewer DSP examples; contradicts the specification | Rejected |
| Faust | Very fast DSP prototyping, generates C++ | Extra language, fine control of state/latency/allocations is harder | Allowed **only** as a prototyping tool or offline reference, not in the core |
| Pure C99 | Maximum portability (even MCUs) | No MCU on the roadmap; much higher development cost | Rejected |

Language rules in the DSP core:

- C++20 without exceptions or RTTI in the audio path (`noexcept` on `process`/`reset`); exceptions remain allowed in the control plane.
- No allocation after `prepare()`; `std::pmr` or our own pool for buffers.
- No per-sample `virtual`: virtual dispatch once per block and per node.
- `float` for the signal, `double` for coefficients, LFO phases and long accumulators.
- FTZ/DAZ set on entry to every `process()` (ARM: `FPCR.FZ`; x86: MXCSR) and restored on exit: in the plugin the thread belongs to the host.
- No `-ffast-math`. `-O3`, `-mcpu=apple-m1` / `-mcpu=cortex-a76` for the targets, with a generic reference build for the golden tests.

---

## 3. Libraries (all open source, permissive licences)

Criterion: only permissive licences in the **core** (MIT/BSD/ISC/zlib/Apache/MPL-2.0 file-level), so the product licence remains a free choice. No GPL/AGPL/LGPL in the core.

### 3.1 DSP core (ported to the hardware)

| Role | Library | Licence | Notes |
|---|---|---|---|
| Neural amp | [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore) ≥ 0.5.4 | MIT | Supports A1 and **A2** (see §3.4) |
| Linear algebra (for NAM) | Eigen 3.4 | MPL-2.0 | NAM dependency; native NEON |
| FFT | [PFFFT](https://github.com/marton78/pffft) (marton78 fork) | BSD-like | NEON + SSE, float and double; **same FFT on Mac and Linux** → identical golden files (§3.1 requires equivalence) |
| Oversampling | [HIIR](http://ldesoras.free.fr/prod.html#src_hiir) (Laurent de Soras) | WTFPL | Polyphase half-band IIR with NEON, ideal for low-latency 2×/4×/8× drive; our own linear FIRs where linear phase is needed |
| SRC (IRs at load time, NAM in the plugin) | [r8brain-free-src](https://github.com/avaneev/r8brain-free-src) | MIT | High offline quality; for real-time resampling inside NAM, our own fixed-latency polyphase |
| Lock-free queues | [readerwriterqueue](https://github.com/cameron314/readerwriterqueue) (SPSC) + our own SPSC | BSD-2 | Parameter commands UI → audio, telemetry audio → UI |
| Convolution | Own implementation (direct head + uniform/non-uniform partitions) | — | [FFTConvolver](https://github.com/HiFi-LoFi/FFTConvolver) (MIT) used **only as a reference in tests** |
| Explicit SIMD | None at first; [Highway](https://github.com/google/highway) if profiling justifies it | Apache-2.0 | Scalar kernels + auto-vectorisation first, as §3.1 requires |

All the actual DSP (filters, dynamics, drive, modulations, delay, reverb, pitch) is an **original implementation** (§0, §5).

### 3.2 Control plane, assets, tests (ported to the hardware, outside the audio thread)

| Role | Library | Licence |
|---|---|---|
| JSON (presets, mapping, protocol) | [nlohmann/json](https://github.com/nlohmann/json) | MIT |
| WAV I/O | [dr_wav](https://github.com/mackron/dr_libs) | Public domain / MIT-0 |
| Unit tests | [GoogleTest](https://github.com/google/googletest) | BSD-3 |
| Micro-benchmarks | [nanobench](https://github.com/martinus/nanobench) | MIT |
| Offline analysis | Python NumPy/SciPy (tools, not distributed) | BSD |
| HTTP + WebSocket (`dspd`) | [cpp-httplib](https://github.com/yhirose/cpp-httplib) + [IXWebSocket](https://github.com/machinezone/IXWebSocket), or [uWebSockets](https://github.com/uNetworking/uWebSockets) | MIT / BSD-3 / Apache-2.0 — to be chosen in F2 |

### 3.3 Hosts (not ported to the hardware)

| Role | Library | Licence | Notes |
|---|---|---|---|
| Native plugin format | [CLAP](https://github.com/free-audio/clap) + [clap-helpers](https://github.com/free-audio/clap-helpers) | MIT | Supports per-note automation, thread pool, latency changes and parameter rescan: all useful for a dynamic graph |
| VST3 / AUv2 from CLAP | [clap-wrapper](https://github.com/free-audio/clap-wrapper) | MIT | One plugin code base → CLAP + VST3 + AUv2 |
| VST3 SDK | [vst3sdk](https://github.com/steinbergmedia/vst3sdk) ≥ 3.8 | **MIT** (since 3.8, October 2025) | No GPL constraint |
| AU SDK | [AudioUnitSDK](https://github.com/apple/AudioUnitSDK) | Apache-2.0 | Used by clap-wrapper |
| Web UI in the plugin/app | [choc](https://github.com/Tracktion/choc) `choc::ui::WebView` | ISC | WKWebView on macOS, WebView2/WebKitGTK elsewhere; JS ↔ C++ bridge |
| Standalone app audio/MIDI | CoreAudio HAL + CoreMIDI (own backend, as per §2.2) | Apple SDK | For fast development: [RtAudio](https://github.com/thestk/rtaudio)/[RtMidi](https://github.com/thestk/rtmidi) (MIT-like) |

**Rejected frameworks:**

- **JUCE 8**: AGPLv3 or commercial licence. The strong copyleft would extend to the product; moreover JUCE would tend to creep into the core (audio types, threads, files), which the specification forbids. Rejected.
- **iPlug2** (zlib): sound, it also has a WebView UI, but it brings its own graphics/parameter model; with CLAP + clap-wrapper we get the same formats with less framework code. Kept as plan B.
- **DPF** (ISC): excellent on Linux/LV2, AU less mature. Not needed: we do not host plugins on the hardware.

### 3.4 NAM / "NAM2" → A2 architecture

The specification's "NAM2" (§5.1) most likely corresponds to the **A2 architecture**, which became the NAM standard on 2 June 2026. NeuralAmpModelerCore supports it since v0.5.3 (v0.5.4 as of 24 June 2026). A1 (Standard/Lite/Feather/Nano) remains compatible. **A2-Lite** is the variant designed for hardware, and according to the sources A2-Full costs 30–40 % less CPU than A1 Standard: this must be **measured** on the Pi 5 (profile B2/B4).
Action: pin the NAMCore release, collect suitably licensed A1/A2 fixtures and build the compatibility matrix required by §5.1 before declaring support.

---

## 4. Engine architecture

### 4.1 Layers

```text
┌──────────────────────────────────────────────────────────────────────────┐
│ HOST ADAPTER (one per host, thin)                                        │
│  plugin/clap  ·  apps/mac-standalone (CoreAudio)  ·  apps/dspd (ALSA)    │
│  apps/dsp-cli (offline render/bench)                                     │
├──────────────────────────────────────────────────────────────────────────┤
│ CONTROL PLANE  (non-RT thread)                                           │
│  Protocol (JSON-RPC v1) · PresetStore · AssetManager (NAM/IR/WAV)        │
│  MidiMapper · GraphCompiler · Admission/preflight · Telemetry aggregator │
├──────────────── handoff: atomic snapshot + SPSC queue ───────────────────┤
│ RT ENGINE  (host's audio thread, no allocation)                          │
│  Engine::process(ProcessContext, ports)                                  │
│   → CompiledGraph (linear schedule) → Node::process (per block)          │
│   → ParamSmoother · Crossfader (preset/scene) · Meters (lock-free)       │
├──────────────────────────────────────────────────────────────────────────┤
│ DSP KERNELS  (header-only, no dependency on the engine)                  │
│  biquad/TPT SVF · envelope · waveshaper · oversampler · delay line       │
│  interpolators · LFO · FDN · partitioned convolver · YIN · NAM wrapper   │
└──────────────────────────────────────────────────────────────────────────┘
```

Dependency rules, enforced in CMake with separate targets:

- `hep_dsp` (kernels): depends only on the STL, PFFFT, HIIR. No I/O.
- `hep_engine` (nodes, graph, parameters, RT): depends on `hep_dsp`, NAMCore, Eigen.
- `hep_control` (presets, assets, protocol, MIDI): depends on `hep_engine`, nlohmann/json, dr_wav, r8brain.
- Host adapters: depend on `hep_control`. **The core never knows about CLAP, VST3, CoreAudio or ALSA.**

### 4.2 Node API (evolution of §3.2)

```cpp
namespace hep {

struct PrepareSpec {
    double   sampleRate;      // any: 44.1k … 192k
    uint32_t maxBlockFrames;  // limit for preallocation
    uint32_t numInputs, numOutputs;
};

struct ProcessContext {
    uint32_t          frames;       // ≤ maxBlockFrames
    const EventList*  events;       // timestamped param/MIDI, sorted by offset
    const Transport*  transport;    // tempo, position, play (host or internal)
    bool              offline;      // non-real-time render
};

struct AudioBus { float* const* ch; uint32_t numCh; };

class Node {
public:
    virtual ~Node() = default;
    virtual const NodeDescriptor& descriptor() const noexcept = 0; // type, ports, parameters
    virtual void prepare(const PrepareSpec&) = 0;                 // NOT RT: allocates
    virtual void reset() noexcept = 0;                            // RT-safe: clears the state
    virtual void setParam(ParamId, float plainValue) noexcept = 0;// RT: target only, smoothing is internal
    virtual void process(const ProcessContext&, AudioBus in, AudioBus out) noexcept = 0;
    virtual uint32_t latencySamples() const noexcept = 0;
    virtual uint32_t tailSamples() const noexcept { return 0; }
};

} // namespace hep
```

`NodeDescriptor` is static and declarative (stable type ID, ports, list of `ParamDescriptor` with id/name/unit/range/default/type/curve/smoothing/automatable). The MIDI registry, the host slots, the JSON schema and the UI inspector are all derived from it automatically. No parameter is ever "wired" by hand into a host.

### 4.3 Graph and RT handoff

1. The UI (or MIDI, or the host state) modifies a **GraphDocument** (JSON) in the control plane.
2. `GraphCompiler` validates (port types, cycles, channels), sorts topologically, assigns buffers (reuse via *liveness analysis*), computes the per-branch latency compensation and calls `prepare()` on new nodes. All outside the RT thread.
3. The result is an immutable `CompiledGraph`, published with `std::atomic<CompiledGraph*>`.
4. The audio thread swaps the pointer at the start of the block; if the topology changes, the old and the new graph run in **crossfade** for N ms (B7), within the budget.
5. The old graph returns to the control plane through a return queue and is destroyed there, never in the callback.

Parameter-only changes do not recompile the graph: they go through an SPSC queue `(nodeIndex, paramId, value, sampleOffset)`.

### 4.4 Host parameters with a dynamic graph

A DAW plugin must declare a stable set of parameters, while our graph changes. Two-level solution:

- **Fixed slots** (e.g. 64 "Macros" + global bypass + input/output gain): host parameters that are always present, assignable to one or more node parameters (with min/max/curve, like the MIDI mapping of §7.2). Saved DAW automation stays valid even when the preset changes.
- **CLAP**: `clap_host_params::rescan` additionally allows exposing the nodes' real parameters; VST3/AU through clap-wrapper receive only the slots, so as not to break automation in sequencers that do not handle the rescan.

The hardware MIDI mapping and the plugin slots are the **same** mechanism (`ControlMapping`), with different sources (CC, host parameter, expression).

### 4.5 I/O ports per host

| Host | Ports exposed to the graph |
|---|---|
| "Amp/FX" plugin | 1 stereo IN bus (mono accepted), 1 stereo OUT, optional sidechain |
| "Multi-out" plugin (phase 2) | Up to 8 IN / 8 OUT for reamping and 4CM with external loops via the DAW |
| macOS app | Channels of the chosen CoreAudio device, up to 8×8 (§2.2) |
| `dspd` hardware | 8 analogue IN/OUT + 8 USB IN/OUT (§6.3) = 16×16 ports |

The graph only sees `PortId`. The "physical channel → port" routing is device configuration (`configs/devices/*.json`), not DSP logic.

### 4.6 Assets (NAM, IR)

- Loading, validation (shape/architecture/sizes before allocating), IR resampling and NAM warm-up on a **worker thread** (in the plugin: `clap_host_thread_pool` if available, otherwise our own thread).
- Content-addressed: SHA-256 key → the preset references the hash, so the plugin state stays portable across machines and to the hardware (preset export + manifest, §4).
- Offline render: if the host is in offline mode, loading may block until completion (no glitch to avoid).

### 4.7 Telemetry

Peak/RMS meters, clip counter, `process()` time per node (optional, sampled), xruns: written into single-writer lock-free structures, read by the control plane at 10–30 Hz (§7) and forwarded to the UI.

---

## 5. Interface: one protocol, one web UI

For Claude Design this is the key point: **the UI is a web application (HTML/CSS/JS) that speaks a versioned JSON protocol**. Only the transport changes:

| Host | Where the UI runs | Transport |
|---|---|---|
| VST3/AU/CLAP plugin | `choc::ui::WebView` in the editor window | JS ↔ C++ bridge (`window.hep.send()` / callback) |
| macOS app | WebView in the app window | Same bridge |
| Hardware | Browser on a Mac/phone on the LAN | WebSocket on `dspd` (opt-in, authenticated, §7) |

Messages (draft, to be formalised in `docs/architecture/protocol-v1.md`):

- `graph.get` / `graph.apply` (full graph document, validated → structured errors)
- `node.catalog` (all `NodeDescriptor`s: the UI generates inspectors and the effects library from it)
- `param.set` / `param.changed` (with coalescing and rate limiting)
- `preset.list|load|save`, `scene.select`
- `asset.list|import` (NAM/IR, with metadata and cab-included/preamp/full-rig tags)
- `midi.mapping.get|set|learn`
- `meters` (10–30 Hz stream), `engine.status` (CPU, latency, xruns, SR, block)

Consequence: the UI that will be designed with Claude Design is **a single one** for plugin, app and hardware. The engine does not depend on the UI: the plugin and `dspd` work even with the editor closed or disconnected.

---

## 6. Portability to the hardware: what to guarantee from day zero

| Risk | Countermeasure in the core |
|---|---|
| Code that runs well on M-series but does not fit in the Cortex-A76's 666 µs | Per-node benchmarks in CI on Linux ARM64 (GitHub runner `ubuntu-24.04-arm`) as well as on Mac; per-node budget declared in the descriptor |
| Mac/Linux numerical divergence | Same FFT (PFFFT) and same code everywhere; no Accelerate in the core; golden files with documented tolerances |
| Dependencies on the host's audio thread | The engine never creates its own audio thread; `dspd` creates the SCHED_FIFO thread and calls the same `Engine::process()` |
| SR/block-dependent behaviour | Every node tested at 44.1/48/96 kHz and with blocks of 1/16/32/64/128/4096/variable size; continuity across blocks |
| Denormals | FTZ/DAZ per call, plus tests with noise at −300 dB |
| Hidden allocations | Allocator guard in RT tests (hook on `malloc` active during `process()` in debug) |
| Global state | Tests with 2 instances in parallel in the same process (plugin side too) |
| Cross-compilation | CMake toolchain `linux-arm64` + native build on the Pi (F0) |

---

## 7. Repository structure (updated with respect to §3.2)

```text
CMakeLists.txt  CMakePresets.json  README.md  LICENSE
docs/{architecture,requirements,adr,test-plans,hardware,measurements}/
core/
  dsp/{filters,dynamics,drive,modulation,delay,reverb,spatial,pitch,ir,nam,synth,util}/   # hep_dsp
  engine/{graph,nodes,params,rt,telemetry}/                                              # hep_engine
  control/{protocol,presets,assets,midi,mapping}/                                        # hep_control
backends/{offline,coreaudio,alsa,usb-gadget}/
plugin/clap/                  # entry CLAP + clap-wrapper → VST3/AUv2
apps/{dsp-cli,mac-standalone,dspd}/
ui/                           # web app (Claude Design output) — served by the WebView and by dspd
configs/{devices,presets,benchmarks}/
tests/{unit,golden,integration,rt,performance,hardware}/
tools/{analysis,benchmark,measure,build-image}/
third_party/                  # CPM/FetchContent with pinned versions and hashes
```

---

## 8. Engine-first roadmap (aligned with F0–F2)

| Milestone | Content | Verifiable output |
|---|---|---|
| **E0 — Skeleton** | CMake presets mac/linux arm64, `hep_dsp`/`hep_engine`, `Node`/`Graph`/`CompiledGraph`, offline backend, WAV I/O, gain/router/meter, GoogleTest, CI Mac + Linux ARM64 | `dsp-cli render` bit-exact on passthrough; determinism tests |
| **E1 — Plugin shell** | CLAP + clap-wrapper (CLAP/VST3/AUv2), macro slots, state = JSON preset, latency to the host, WebView with placeholder UI and minimal protocol v1 | Plugin loadable in Logic/Reaper/Ableton, validated with `clap-validator`, `pluginval`, `auval` |
| **E2 — P0** | Utility, biquad/SVF, parametric EQ, gate, compressor, tuner | Response unit tests (< 0.1 dB), static curve, ±1 cent |
| **E3 — Sound** | Drive with OS 2×/4×/8×, NAM (A1+A2) with internal SRC, IR head+partitioned tail | NAM equivalence with reference, IR vs direct FIR, measured alias energy |
| **E4 — Space** | Chorus/flanger/phaser/tremolo, delay (digital/tape/ping-pong), FDN reverb | Impulse/RT60/stability tests; full B1 preset in the plugin |
| **E5 — App + HW** | macOS CoreAudio 8×8 app; ALSA `dspd` on Pi 5 with the same engine; B0/B1 benchmarks | Per-node CPU report Mac vs Pi, first RTL data |

The UI with Claude Design can start right after E1: from that point the protocol, the node catalogue and a WebView to load it into all exist.

---

## 9. Open decisions

1. **Project licence**: with all-permissive dependencies, both MIT/Apache (maximum freedom) and GPLv3 (copyleft on the product) are possible. To be decided before the first public commit.
2. **Plugin formats**: CLAP + VST3 + AUv2 on macOS as the baseline. Are AUv3 (iPad, Logic sandbox) or LV2 (Linux/MOD) also needed?
3. **Plugin variants**: a single "full rig" plugin, or also individual plugins (e.g. NAM+IR only, reverb only) built from the same engine?
4. **NAM fixtures**: licensed A1/A2 models for the tests and for the factory presets.
5. **macOS distribution**: signing and notarisation require an Apple Developer ID (paid): needed to distribute the plugin and the app beyond one's own machine.
