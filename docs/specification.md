# Professional DSP multi-effects processor for guitar and bass — project specification

**Version:** 1.1 — 21 December 2026 (USB Audio 8×8 and full MIDI DIN)  
**Audience:** developers and coding agents (Codex, Claude Code)  
**Status:** initial specification for development and validation; no real-time or analog performance has been measured yet.

## 0. Mandate and way of working

Develop from scratch a multi-effects audio processor for guitar and bass, usable live, with free routing, analog loops, NAM neural modelling, IR convolution and original professional-quality DSP algorithms. Do not reproduce unauthorised proprietary interfaces, assets or algorithms of existing products. The goal is a standalone device, not a DAW or a collection of plugins dependent on a computer.

Proceed in verifiable increments, in this order:

1. **Raspberry Pi 5 + RASPIAUDIO 8xIN+8xOUT**: software prototype and verification of real-time behaviour on real ARM hardware.
2. **In parallel, native macOS Apple Silicon engine**: the same DSP library, compiled natively and usable on a Mac for fast development, listening, offline tests, debugging and profiling.
3. **Final hardware**: port to Radxa CM5 RK3588S2, verification of the digital bus and design of a professional 8×8 ADC/DAC section.
4. **Instrument validation**: electrical, audio and timing tests with oscilloscope and audio analyser; fixes and system qualification.

The project must remain incremental: do not wait for the final hardware to implement the algorithms, do not change software platform at every electronics revision. Every gate requires reproducible evidence, PASS/FAIL/BLOCKED outcomes, code hash and bench configuration. Do not mark tests that were not run as passed. If a target is not met, measure, identify the bottleneck, propose alternatives and ask for a decision before lowering requirements.

**Legend:** R = binding requirement; T = proposed design target/benchmark to be validated; C = candidate/decision to be confirmed; V = documentary figure, not a measurement of the device. Unless explicitly stated, performance figures and effect counts are T, not results. The capacity targets are operational proposals of this specification and may be ratified by the client after the first benchmark.

## 1. System requirements

| ID | Requirement | Type |
|---|---|---|
| SYS-01 | 8 independent, simultaneous, full-duplex analog inputs and 8 outputs | R |
| SYS-02 | Native 48,000 Hz, at least 24 significant bits at the converter boundary | R |
| SYS-03 | Freely combinable mono/stereo; split, merge, mix, FX loop, 4 Cable Method (4CM) | R |
| SYS-04 | Headless, standalone audio engine, starts without login and without a network connection | R |
| SYS-05 | DSP code shared between macOS/Linux ARM64, separate audio backends | R |
| SYS-06 | Musically credible quality for guitar and bass; low noise, low unwanted distortion, stable latency | R |
| SYS-07 | Cabinet IR support, NAM model loading, NAM2 compatibility to be verified with runtime and reference models | R |
| SYS-08 | Synthesizer models and monophonic/polyphonic tracking, with latency explicitly measured and kept distinct from the main chain | T |
| SYS-09 | Physical MIDI 1.0 5-pin DIN IN, OUT and THRU; Program Change, Control Change and control of all blocks and their automatable parameters; FCB1010 compatibility | R |
| SYS-10 | Editing interface usable from Mac/browser; strict UI/audio separation | R |
| SYS-11 | Reproducible Linux images per release, application update and rollback; do not depend on a generic desktop distribution | T |
| SYS-12 | No XRUNs or dropouts in the certified profile and in a 24-hour stress test | T |
| SYS-13 | Operation at stable temperature, without throttling that compromises audio deadlines | T |
| SYS-14 | USB-C device/peripheral port, USB Audio Class 2 full-duplex 8 IN/8 OUT interface at 48 kHz, at least 24 significant bits, class-compliant | R |
| SYS-15 | Independent and simultaneous routing between analog and USB inputs/outputs, direct monitoring, dry/wet recording, reamp and use as an external DAW effect | R |
| SYS-16 | Configurable bidirectional MIDI PC/CC mapping, global/per preset, for any effect instance; optional USB MIDI in a composite gadget | R for DIN and mapping; T for USB MIDI |

### 1.1 Latency targets

- Digital dry bypass analog-in → analog-out on the final board: **<3 ms** (goal, not a guarantee); on the Pi/HAT prototype aim for the same value, also characterise the 64-frame fallback, document if the result exceeds 3 ms.
- 4CM with an external unity-gain analog loop: **<6 ms** on the final system, excluding any delay of the external amplifier/pedal. Measure the contribution of each leg separately.
- Low-latency effects chain, including one NAM and one IR: goal **<5 ms** end-to-end with a declared profile and model. Algorithms with look-ahead, pitch shift, partitioned IRs or tracking may introduce additional latency; do not hide it inside the bypass figure.
- Preferred buffer 32 frames, 16 frames experimental, 64 frames fallback; characterise 128 as a control. At 48 kHz: 16=0.333 ms; 32=0.667 ms; 64=1.333 ms; 128=2.667 ms per period. The RTL is not the same as the duration of one buffer: it includes conversion, scheduling, actual DMA/driver periods, DSP and any other stages.
- Latency report: median, P95/P99, maximum observed, distribution over at least 1,000 impulses, XRUN count and test conditions. Do not confuse average latency with observed worst case, nor with a hard real-time guarantee.
- For pitch/synth: report onset→correct note time, onset→audio, accuracy, false triggers and latency per register; no <3 ms constraint for recognition of low notes or chords. For reference, a bass E1 string has a period of ~24 ms.

### 1.2 Final analog targets — not applicable as absolute criteria to the HAT

Taken from the earlier study `Validazione_audio_Radxa_CM5_8x8.docx` (rev. 0.1):

| Metric | Final system target |
|---|---|
| Line IN, dynamic range | ≥115 dBA |
| Line OUT, dynamic range | ≥118 dBA |
| ADC and DAC, THD+N measured separately | ≤−105 dB (~0.00056%) |
| Frequency response | 20 Hz–20 kHz ±0.1 dB, to be verified with low-latency filters |
| Crosstalk | ≤−100 dB, stretch −110 dB |
| Maximum line level | +22 dBu target (9.76 Vrms differential) |
| Total ADC+DAC conversion delay | <1 ms |
| Instrument input | 2 Hi-Z inputs, nominal 1 MΩ, suitable gain/pad and protection |

Define the measurement conditions (amplitude, source/load impedance, weighting, bandwidth, gain, frequency, filter, temperature). Noise/THD of a Hi-Z input requires a specific procedure: high impedance and a real/simulated pickup source; do not compare it directly with a shorted line input. Distinguish typical specifications of individual chips from device performance and from the ADC+DAC sum. Do not impose +22 dBu at the converter pins.

## 2. Platforms and development bench

### 2.1 Raspberry Pi 5 prototype

- Raspberry Pi 5 **4 GB RAM** recommended; 8 GB if already available. Headless; the expected limit is CPU/deadline, not RAM, to be verified. ARM Cortex-A76 quad core.
- Official 27 W power supply, active cooling, reliable storage. Initially Raspberry Pi OS Lite 64-bit with kernel/firmware officially compatible with the HAT; then a compatible low-latency/PREEMPT_RT kernel, if it can be demonstrated. Measure a baseline before changing kernel.
- HAT **RASPIAUDIO 8xIN+8xOUT**, not 8xOUT: 4 stereo IN jacks + 4 stereo OUT jacks, 8 independent channels expected; unbalanced line input/output, not Hi-Z, not preamplified for microphones, not amplified for headphones. Consult the official guide; the board uses the Pi 5 multichannel audio lines, do not assume the same TDM topology as the Radxa. Verify that the driver exposes simultaneous capture/playback, coherent clocks and channel mapping; 24/48 is the specification required of the system, do not assume an ALSA format before querying the hardware.
- Dual Hi-Z buffer on perfboard with OPA2134PA DIP-8: reference `Buffer_HiZ_OPA2134_millefori.pdf`. 1 MΩ impedance, unity gain, 100 nF film input capacitor, regulated 12 V supply, or a prototype with a 9 V battery and 4.5 V VREF; with a battery verify headroom as the voltage varies (OPA2134 is not rail-to-rail). Do not connect VREF to external ground. Before connecting the HAT verify DC, swing and levels; shielded wiring, TRS→2 mono TS jack with explicit split, do not short two outputs together or confuse stereo TRS with balanced. HAT outputs go to line inputs of a mixer/PC interface, not directly to headphones; phantom power off. Verify gain/pad if amp or pedal send/return is not compatible with line level.
- The HAT is a functional bench: do not use its noise/THD as evidence of the final electronics quality. Comparative tests with the same reamped DI and calibrated levels.

### 2.2 Native macOS in parallel

- Apple Silicon ARM64; native Release build, no virtualisation/Rosetta in the reference benchmark.
- CoreAudio HAL backend (AudioDevice/AudioUnit HAL, choice to be validated), device enumeration, channel map and buffer size, input/output timestamps, notifications of configuration changes, sample rate and device unplug. Use a single full-duplex multichannel device if possible; built-in audio or a USB interface for listening. On a Mac without a real 8×8, a virtual/offline 8×8 backend for graph and mapping tests; do not declare 8 physical channels as verified.
- If the Mac hardware exposes a different rate or quantum, negotiate 48 kHz and a compatible buffer, or an explicit FIFO/resampling adapter for development only, with latency/clock accounted for. Avoid an Aggregate Device with independent clocks in the reference test. Mac measurements are useful for development, not predictive of Pi/Radxa CPU.
- Optional native UI later; first a CLI/headless app + shared browser editor. Possible AU/VST3 wrappers in the future, not a requirement of the core nor an obligation for the embedded OS.

### 2.3 Final hardware (subject to gate)

- Radxa CM5 **RK3588S2**, 4 Cortex-A76 + 4 Cortex-A55. Verify SKU/revisions, do not confuse with RK3582. A76 cores for audio, A55 for UI/services/work queue where possible, measure affinity and IRQs; do not infer a doubling of performance because it has eight cores.
- ADC AKM **AK5578EN** 8ch; DAC **4 × AK4493SEQ** stereo. Typical ratings ADC 121 dB / −112 dB THD+N; DAC 123 dB / −115 dB THD+N according to the study; not board results. Simplified alternative AK4458VN (lower dynamic range/margin), ES9080Q (to be revalidated); do not substitute without approval.
- Proposed interface TDM256, 8 slots × 32 bits per direction; LRCK 48 kHz, BCLK 12.288 MHz, MCLK 24.576 MHz (512fs). A single shared synchronous clock, codecs as slaves with SoC master as the baseline, DAC pair selection 0/1, 2/3, 4/5, 6/7; optional external clock board only with a coherent domain.
- Open risks: LRCK framing/bit alignment, pinmux and lane remap, 1.8 V GPIO domain on SoM I2S0 vs 3.3 V header I2S1, I2C addresses 0x10–0x13 only four for five codecs (separate ADC bus or strap), aggregation of 4 DACs in ASoC, reset/mute sequence, clock jitter/fanout, B2B carrier. CPU driver `rockchip_i2s_tdm` is a candidate; `ak5558` to be verified for AK5578; AK4493S requires driver and binding verification/implementation, do not assume `ak4458` is compatible. No authorisation for the final PCB until digital validation. The Pi HAT is not directly transferable to Radxa.
- Professional front end: 2 Hi-Z inputs, 6 line inputs with adapted levels/gain; differential ADC driver, DAC line filter/driver, protections, mute, possible fail-safe analog bypass, low-noise clock/rails, layout designed for EMC/ground/chassis; balanced line target where useful. Detailed electrical design in a dedicated phase, do not copy the battery buffer as the final schematic.

## 3. Software architecture

### 3.1 Proposed stack

| Layer | Initial choice |
|---|---|
| Core language | C++20, CMake + Ninja, Apple Clang and GCC/Clang ARM64 Linux compilers |
| DSP | Original implementations, scalar reference kernels + ARM NEON/optional Accelerate optimisations behind an adapter; internal `float32`, `double` for coefficient computation/accumulators where necessary |
| macOS | CoreAudio HAL, native arm64 CLI/app |
| Linux | ALSA PCM `hw:` direct, full duplex; mmap access if supported, explicit read/write fallback; no PulseAudio/PipeWire/JACK in the latency baseline |
| Offline | Multichannel PCM/float WAV, deterministic input, render without a device, CLI |
| Control plane | Versioned JSON, local HTTP + WebSocket API for control/telemetry or local Unix IPC; validation outside RT |
| UI | Lightweight web editor, hosted separately from the audio process; no browser on the audio thread |
| Test | CTest + unit test framework (Catch2 or GoogleTest), Python NumPy/SciPy for offline analysis, C++ performance tests in Release |
| Dependencies | Pinned commit/release, lockfile/checksum, licence register and SBOM; no internet dependencies at boot |

Do not introduce a generic plugin host, microservices, audio containers, a remote database or a heavy ML framework in the audio path. Dependencies to be evaluated for performance/licence: NeuralAmpModelerCore, a lightweight FFT library (pocketfft/PFFFT or equivalent), libsndfile (or a reliable WAV parser). If a different FFT library is chosen on Mac/Linux, test numerical equivalence and group delay. Proprietary Mac frameworks only behind a platform adapter. No global `-ffast-math`; any use must be narrowly scoped and verified (NaN, denormals, stability).

### 3.2 Suggested repository structure

```text
CMakeLists.txt
CMakePresets.json
README.md
docs/{architecture,requirements,adr,test-plans,hardware,measurements}/
core/{audio,graph,dsp,assets,parameters,presets,midi,telemetry}/
core/dsp/{dynamics,filters,drive,modulation,spatial,pitch,nam,ir,synth}/
backends/{offline,coreaudio,alsa}/
apps/{dsp-cli,dspd,editor-web}/
platform/{macos,rpi5,radxa}/
configs/{devices,presets,benchmarks}/
assets/{test-fixtures,licenses}/
tests/{unit,integration,golden,stress,performance,hardware}/
tools/{measure,benchmark,build-image,deploy}/
third_party/                     # submodule/fetch with pinned versions
```

Document `configure/build/test/run` on both platforms. Implement a stable node API before the many effects. Conceptual example (do not impose an immutable ABI in phase zero):

```cpp
struct ProcessContext { unsigned frames; double sampleRate; /* timeline, events */ };
class Node {
public:
    virtual void prepare(const PrepareSpec&) = 0; // NOT RT
    virtual void reset() noexcept = 0;           // RT contract defined per node
    virtual void process(const ProcessContext&, AudioIn, AudioOut) noexcept = 0;
    virtual unsigned latencySamples() const noexcept = 0;
    virtual ~Node() = default;
};
```

Preallocated planar buffers for DSP; conversion from/to interleaved PCM at the boundary; support for a variable quantum up to the configured maximum without reallocation. Normalised `float` with 0 dBFS = 1.0, internal floating-point headroom, summing with explicit gain; controlled saturation only at the boundary or in intentionally non-linear nodes. Optional TPDF dither **only** at the boundary when effective bits are reduced; never repeated at every node. Verify signed S32_LE/S24_LE scaling (actual alignment, ALSA valid bits), sign, 0x7fffff00/0x80000000 at 24-bit left-aligned in the expected case, no wrap-around clipping.

### 3.3 Real-time design

- One audio thread owns the active graph. Preallocate buffer pool, delay lines, FFT plans, NAM state, parameter queues; touch memory before start. No malloc/free, file I/O, printf/logging, blocking mutex, network wait, asset loading or UI work in the callback/process period.
- Configuration, IR/NAM parsing/import, graph compilation and preset preparation in control/worker threads. Publication via an immutable snapshot/atomic pointer and handoff with deferred reclamation outside RT; do not destroy the last expensive shared_ptr in the callback. Appropriate bounded SPSC/MPSC queues, documented overload policy; lock-free atomics to be verified on the platform.
- Timestamped/sample-accurate parameters when necessary, smoothing per coefficient and perceived value; gains in dB correctly converted, bypass and mute with anti-click ramps, preset/scene transitions with preallocated crossfade and CPU budget; quality selection before the change, no silent downgrade during live audio. Missing/invalid asset: explicit error, keep the last valid state.
- Linux control: `SCHED_FIFO` only with well-reasoned priorities and IRQs, memlock/RTPRIO limits, `mlockall`/prefault where appropriate, governor/thermal, proven affinity, no uncontrolled spinning. Verify clock drift and capture/playback occupancy if the devices are distinct. Do not disable thermal protections. On xrun, count it, recover in a bounded way, safe mute/ramp, export cause and timestamp; a recovered xrun is still a failure in the qualification test.
- Start **single-threaded audio**; measure RT workers on independent branches/multiple NAMs only after profiling. Precompiled DAG scheduling, no thread per individual effect, bounded synchronisation; avoid non-deterministic work stealing in the callback. Record critical-path deadlines, not only aggregate CPU; 75% total CPU can hide a saturated core.
- Handle FTZ/denormals per platform, NaN/Inf (fail safe/mute the node, counter), DC offset, limited feedback and numerical stability. No uncontrolled sound at startup or shutdown; muted by default until streaming and preset are stable.

## 4. Audio graph and routing

The 8 inputs/8 outputs are physical **mono** channels; stereo pairs are logical groups. No significant cost is attributable to TRS grouping alone: stereo duplication/processing may, however, double the work of some DSP.

- Compiled DAG with 1/2/multichannel nodes, port types and channel map; low-cost fan-out, controlled summing and panning, split and parallel paths, dry/wet, stereo balance, phase invert, mono collapse with a documented summing law (no accidental +6 dB sum). Support for mono or stereo send/return, bypass, per-branch gain, debug mute/solo, peak/RMS meters and clip counters in decimated telemetry.
- Latency compensation on parallel branches when required to avoid comb filtering; declared integer/fractional delays, avoid letting the compensation of slow nodes penalise independent live chains. Feedback forbidden by default; only specific nodes with a documented minimum delay, stable gain and protection. An external loop is a physical resource and must be treated as a time boundary, not an arbitrary cycle of the DAG.
- Recallable presets, scenes with variations of parameters/bypass/routing; atomic saving, JSON versioning/migrations, preset export + asset manifest and checksum. Optional delay/reverb spillover with preallocated tail and budget, no disk waits during recall. A/B comparisons at normalised volume; separate user/factory presets.

### Reference physical mapping (configurable)

| Channel | Input | Output |
|---|---|---|
| 1 | Guitar Hi-Z 1 | Main L |
| 2 | Guitar/Bass Hi-Z 2 | Main R |
| 3 | FX Return 1 L | FX Send 1 L |
| 4 | FX Return 1 R | FX Send 1 R |
| 5 | FX Return 2 L | FX Send 2 L |
| 6 | FX Return 2 R | FX Send 2 R |
| 7 | AUX L | AUX L |
| 8 | AUX R | AUX R |

**Mono 4CM:** Guitar → HI-Z1 → pre FX (compressor/wah/drive) → Send1L → amp input; amp FX Send → Return1L → post FX (chorus/delay/reverb) → Main L → amp FX Return. Verify levels, impedances, grounds and ground loops; never connect the amplifier's power/speaker output directly to the multi-effects input. The other channels remain available depending on resources and preset. Provide a virtual amp mode (NAM+cab → mixer) without external hardware, IR bypass towards a real cabinet, wet/dry, dual mono (guitar + bass), two stereo chains, stage/FOH output split with cabinet for FOH only. Compensation of the external loop RTT if required in parallel; separate measurement and calibration.

## 5. Effects catalogue and musical quality

Goal: credible effects, not mere mathematical demos. Start from a few well-validated nodes; for each one define range, units, default, smoothing, allowed channels, cost, declared latency, tail, response to resets and sample rate changes, protections, property tests and listening. Avoid names and assets of proprietary products except for authorised references/compatibility. Always process at 48 kHz except for explicit local oversampling; do not resample the whole pipeline for one effect.

| Family | Desired effects | Key parameters/qualities | Priority |
|---|---|---|---|
| Utility | Gain, mixer, pan, phase, splitter, mono/stereo, send-return, mute, chromatic tuner | Calibrated levels, stable tuner, clipping detection | P0 |
| Filters | HPF/LPF, notch, graphic EQ, 5–8 band parametric EQ, shelving, modelled passive tone stack, wah (manual/MIDI, auto/envelope), bass contour | Stable biquad/TPT, Q, frequency, drive, anti-zipper; sweep tests | P0–P1 |
| Dynamics | Noise gate/expander, compressor (clean, studio, opto-like), limiter, sustainer, transient shaper | RMS/peak envelope, threshold, ratio, knee, makeup, attack/release, sidechain/HPF; look-ahead off by default | P0–P2 |
| Drive | Boost, soft/hard clipping, overdrive, distortion, fuzz, bass overdrive with clean blend, multistage waveshaper | Selectable 2×/4×/8× oversampling, anti-aliasing, DC management, pickup tone and dynamics, sag only if the model justifies it | P1 |
| Amp | Algorithmic preamp/power amp (clean, crunch, high gain, bass), NAM amps/captures | Dynamic response, calibrated levels, controls not passed off as learned parameters, gain staging, IR on/off handling | P1–P2 |
| Cabinet / convolution | Mono IR, dual mono, true stereo with 4 kernels, dual-cab blend, virtual mic | WAV import, trim/align, EQ, phase, level, crossfade, flexible IR routing | P1–P3 |
| Modulation | Chorus, flanger, phaser, tremolo, vibrato, rotary, pan, original uni-vibe-like | LFO sync/phase, rate/depth, feedback, quality interpolation, stereo spread, zipper-free modulation | P1–P2 |
| Delay | Digital, ping-pong, multitap, tape-like, analog/BBD-like, reverse | Stable feedback, filter, musical time/tap, wow/flutter, trail, up to 5 s/channel target | P1–P2 |
| Reverb | Room, hall, plate, spring-style, ambient/shimmer; room IR | FDN/original algorithms, decay, damping, predelay, diffusion, stereo, avoiding glitches and unwanted ringing | P1–P3 |
| Pitch | Bass octaver, diatonic/parallel harmonizer, detune/doubler, mono and polyphonic pitch shift, controllable whammy | Latency, formants, tracking, transients; distinguish note estimation from pitch shifting of the signal | P2–P3 |
| Synthesis | Mono synth and poly synth from guitar/bass, sub synth, oscillators, filters, envelopes, portamento, optional MIDI out | Robust tracking, pitch bend, velocity, note-off, controlled polyphony and overload | P3 |
| Live | Stereo looper, metronome/tap, scenes/macros, expression, tails | Looper ≥60 s stereo target, preallocated/non-critical; optional MIDI clock; persistence not on the RT thread | P2–P3 |

P0 = foundation; P1 = first playable multi-effects; P2 = expansion; P3 = research/stretch, does not block the first release. For comp/drive/reverb: measure behaviour under conditions in which the effect is meant to distort or alter dynamics; do not judge it by the THD target of the linear bypass. Node thresholds and costs must be reported for mono and stereo modes.

### 5.1 NAM / NAM2

- Initially integrate C++ `NeuralAmpModelerCore` at a pinned commit, with `.nam` loading tests, metadata compatibility/version, shape/architecture/size validation before allocating. Compare output with the reference runtime for the official/synthetic test models; use only models/captures with a suitable licence. Training/capture is out of MVP scope; import of available captures is essential.
- **NAM2**: compatibility wish with the actual models/formats of the required generation; specify exactly the runtime, format, release, architectures and real fixtures before implementing. The name alone does not identify an ABI or prove support in the chosen runtime. Do not declare NAM2 support until a matrix of representative models produces equivalence with an authorised reference; dedicated adapters if needed, not a second fully duplicated pipeline.
- Support different Neural Amp Modeler complexities (architectures allowed by the pinned version, with light/standard/heavy profiles defined by versioned fixtures, sizes, layers, channels, measured cost). Neural DSP is CPU-bound and often sequential per sample; inference on CPU with SIMD where useful, do not depend on GPU/NPU and do not assume batching or acceleration without measuring latency. Independent instance state per channel or branch; a stereo node requires two mono inferences when the model is mono. Do not process stereo by unintentionally summing L/R.
- Verify the model's native rate: prefer 48 kHz; for other rates, explicit rejection or a quality SRC adapter with known latency, no playback at the wrong pitch/rate. Input/output gain, input/reference level where metadata is available, controlled normalisation and DC/clip meters. Some models include a cabinet or stomp/drive: separate preamp/full rig/drive/cab included/unknown tags, avoid a double cabinet by mistake. Compatibility with other effects suited to modelling mainly non-linear, time-invariant systems; do not treat NAM as a universal substitute for delay/modulation/reverb.
- Load/modify models off the audio thread, warm-up, state reset, crossfade within budget; transition fallback with controlled mute if the profile does not allow two runtimes at the same time. Memory/import/compute-time limit and up-front rejection of a non-executable preset. Every NAM benchmark must state model/hash, architecture, sample rate and cost per instance, not just the number of blocks.

### 5.2 IR and virtual microphone

- Linear FIR convolution with a low-latency direct head + partitioned FFT tail (uniform/non-uniform), compared against direct offline convolution. Partitions aligned to the quantum and latency accounting; zero-latency DSP head as the goal, do not guarantee zero latency for the whole system.
- Support for mono/stereo 16/24/32-bit PCM/float WAV, offline anti-aliased conversion to 48 kHz; metadata and checksum. Initial cabinet IR support 1,024/2,048/4,096 samples (~21/43/85 ms in length, not inherent delay); at least 8,192 optional; room IR up to 2 s as a stretch with partitioned tail. Define onset/trim behaviour, optional normalisation, preserve polarity and handle phase/minimum phase only on a documented user choice.
- Blend of 2 simultaneous cabinets per single chain; virtual microphone position controls: authorised dataset of IRs measured on a position grid of distance/angle (centre/edge), time/phase alignment and coherent interpolation or crossfade; level and distance adjustment, comparison with reference IRs at unmeasured points. A new microphone point cannot be derived physically and uniquely from a single IR: any simple EQ/delay must be labelled as a timbral approximation, not a verified simulation. Do not sum/interpolate magnitudes while losing phase without an explicit strategy.
- IRs are also to be used for rooms and for linear EQ/response of equipment; a single static IR does not reproduce saturation, time-varying dynamics or modulation. Measure cost by the number of actual kernels, not by the number of UI boxes (true stereo 4 kernels).

### 5.3 Tracking and synthesis

- Optional analysis branch decoupled from the main monitoring: dry input for pitch detection, overlapping windows, confidence, hysteresis, onset/offset, bend and dynamics; mono YIN/autocorrelation as a candidate. For polyphony experiment with CQT/FFT + harmonic templates or a small optimised audio-to-note model, computed outside the callback with a bounded queue and timestamps; for offline models do not use hidden look-ahead. The audio mix must continue without dropouts if the analyser is late; drops/counters instead of backpressure.
- Goal: reliable mono synth over the E1–E6 range, poly guitar with 6 simultaneous notes and a **16-voice** synth with controlled voice stealing; extension to 5-string bass B0 to be validated separately. Separate note detection accuracy from synthesis; start with mono/octave, then triads, complex chords and muted strings. Tests with annotated DI, isolated notes, intervals, chords, palm mute, bends, distortion and basses. Metrics per register: precision, recall/F1, false notes, pitch error in cents, note-on/off latency, time to sound. Initial targets mono F1 ≥95% on clean fixtures and poly ≥85% on clean triads, not a guarantee for any performance; define onset/offset tolerances and corpus before measuring. Do not promise traditional-DSP latency.

## 6. Simultaneous capacity and sizing methodology

A "block" is an active effect instance in the graph, not an empty UI slot; distinguish IR kernels, NAM inferences, synth voices and stereo modes. Parameters/routing do not consume the same budget as convolution. Capacity under deadline is the criterion, not a marketing number. Editor goal: at least **64 configurable nodes** (including utilities), with a runtime CPU/RAM limit and up-front admission of the preset; this does not promise 64 heavy effects in parallel.

### 6.1 Reference profiles to build and measure with the same suite

The following quantities are **development wishes**, not benchmarks already achieved. All at 48 kHz, preferred buffer 32, 8×8 capture/playback, UI/MIDI active; cabinet IR 2,048 samples per kernel, stereo algorithm as per the table, standard NAM defined in fixtures. Quantities include utilities only where stated.

| Profile | Chain / processing count | Pi5 | Final Radxa |
|---|---|---|---|
| B0 | 8×8 dry routing, 8 channels with gain/peak meter, no effects | Mandatory | Mandatory |
| B1 | 1 mono→stereo chain: gate, comp, EQ, drive 2×, mono NAM, mono IR, stereo chorus, stereo delay, stereo reverb, output gain (10 nodes) | Minimum musical target | Mandatory |
| B2 | 2 independent guitar/bass chains: 2 gates, 2 comps, 2 EQs, 2 drives 2×, **2 mono NAMs + 2 mono IRs**, 2 modulations, 2 delays, 2 reverbs (18 nodes), additional pan/mix | Advanced target | Minimum capacity target |
| B3 | 4CM: 2 pre-FX + EQ/drive/comp/wah, send-return, post chorus, stereo delay/reverb; simultaneous optional FOH NAM+IR branch; 10–14 nodes | Target | Target |
| B4 | Dual amp/dual cab: **4 standard mono NAM inferences + 4 IR kernels** at 2,048, 4 drives 4×, 4 EQs, 4 dynamics, 2 stereo modulations, 2 stereo delays, 2 stereo reverbs (26 nodes) | Stretch only if the benchmark allows | Stretch/premium to be validated |
| B5 | 100% conventional DSP: **32 active nodes** (8 EQ filters, 4 dynamics, 4 drives 2×, 4 stereo mods, 4 stereo delays, 4 stereo reverbs, 4 mix/utility), no NAM | Stretch target | Target |
| B6 | Profile B1 + poly tracking and 16-voice synth + monitor; optional 4,096 IR | Research/stretch | Research target |
| B7 | Preset/scene switch in B2 with old and new graph in crossfade or tails | Measure peak and policy | As Pi + certify |

Priority: B0→B1→B3→B2→B5→B4→B6, B7 once preset switching exists. If B1 does not hold at 32 frames, try 64, profile per node and do not reduce quality arbitrarily. B2 and B4 are comparable only if the NAM fixtures are identical; a heavy model may cost many times a light one. Each light/standard/heavy level must be measured individually and for N instances up to the limit; the same method applies to IRs of 1/2/4/8k and 1/2/4/8 kernels and to 1×/2×/4×/8× oversampling. Simultaneous NAM and IR are kept as a base requirement, not mutually exclusive.

### 6.2 Load and margin measurement

- Offline and on-device runner with versioned JSON profiles, multichannel DI/sine/noise generator, realistic parameter modulation, memory and temperatures. Per-node/graph measurement with a monotonic clock with quantified overhead and non-blocking collection; report CPU time per frame, callback wall time P50/P95/P99/P99.9/max, RSS, per core, frequencies, temperatures, missed periods, xrun counter. Distinguish DSP costs from backend+conversion+control.
- 32 frames = budget ~666.7 µs; **T** P99.9 ≤70% of the period (~467 µs), maximum observed ≤90% (~600 µs) during burn-in, no missed deadlines. 64 frames: ~1,333 µs, P99.9 ≤933 µs, max ≤1,200 µs. Verify the actual deadline from backend/timestamps, not just the theoretical time ratio. Minimum 30% headroom at the percentile, in addition to maximum and xrun verification; peak profiling of preset changes. Do not measure only the average nor sum percentages across different cores.
- Certified capacity: the largest set of nodes that passes profile/stress/RTL, verifying memory and thermal margin and including transients/crossfades. Present an actual Pi5 vs Mac vs Radxa table; the Mac is a functional and regression reference, not an embedded target. Different CPU clocks/governors must be declared. CSV/JSON files with aggregated results and raw traces where available.
- Quality policy in the preset: explicit normal/high/eco, fixed oversampling and IR length. Preflight estimates cost from measured curves, node/asset limit; if it does not fit the budget, warn before going live, propose explicit changes; keep the last valid preset. No automatic buffer switch or unannounced audible quality reduction.

### 6.3 USB Audio Class 2 — audio interface and external DSP

- Implement Linux USB Gadget in peripheral/device mode via the UDC controller, `libcomposite`/ConfigFS, `uac2` function (or `g_audio` as a first smoke test, not both on the same UDC). Expose to macOS/Windows/Linux hosts 8 simultaneous inputs and 8 outputs, 48 kHz, 24 usable bits; test 32-bit transport and declare the format/valid bits actually announced in the descriptors, do not confuse the ALSA format with the USB subslot. Prefer class-compliant UAC2 without custom drivers, verify every OS/DAW. Configure channel mask, srate, ssize, endpoints and feedback according to the ABI of the pinned kernel, legitimate VID/PID for the product. From the Linux gadget point of view: host playback→gadget capture; host recording←gadget playback. Test both directions separately and in full duplex; the 24.576 Mbit/s of aggregate payload with 32-bit slots is compatible in principle with USB 2.0 HS, scheduling and endpoint availability to be verified.
- Pi 5: USB-C is also the power input, do not use a type-A port as a device. The prototype must be powered separately through a verified power-path solution (sufficient current, correct VBUS sensing, no backfeed, no direct parallel connection of two power supplies); do not assume that a normal host connector powers Pi+HAT with margin. The HAT manufacturer documents 8ch host→Pi→HAT; the recording direction and full duplex are not demonstrated by that test. Radxa CM5: provide a dedicated USB-C device port and separate power supply on the carrier; verify pinout/role switch, OTG controller, real HS, CC, VBUS detection, ESD protection, power sequencing. Do not depend on SuperSpeed: the CM5 documentation and reports on device mode require verification, and USB2 HS is sufficient. USB-C device is not USB host: keep any host port separate.
- The engine keeps the 8×8 analog channels and adds, from its point of view, 8 virtual mono USB IN ports and 8 USB OUT ports: a graph of up to 16 sources/16 destinations, without implying more converters. Patchable matrix, volume/clip meter per port and loop safety. Reference presets: (A) transparent 8×8 audio interface, all ADCs to the DAW and DAW to the DACs, (B) simultaneous dry recording + stereo wet, (C) reamp DAW→NAM/IR/FX→DAW, (D) local direct monitoring without the USB path, (E) 4CM with simultaneous USB recording and playback. Separate monitor mix and optional mix-minus; avoid DAW/software monitoring feedback, safe default routing. A USB disconnection or underrun must not interrupt local DSP; silence/mute only the affected branch.
- Clock: HAT/codec and USB host may have independent domains. Prefer the hardware audio clock as reference, UAC2 asynchronous feedback if the implementation allows it to be truly referenced to the audio clock; verify driver semantics, timestamps and drift. If indispensable, a bounded elastic FIFO and quality ASRC in the USB branch only, with documented adaptive correction, latency/noise separate. Never insert an ASRC or another buffer in the dry analog path by default, never correct drift by discarding or duplicating samples without declaring it. Monitor occupancy, clock rate, overrun/underrun, SRC ratio, hotplug and recovery.
- Tests: USB enumeration, actual descriptors and rates; 8 distinct tones/patterns in both directions, simultaneous for 24 h; check channel order, PCM alignment, polarity, dropouts, clock drift, lost samples, DAW USB round-trip latency and local dry latency with and without traffic. Provisional goal USB host RTL <10 ms at 48 kHz with a 64/128-frame host buffer when sustainable, not a guarantee nor a substitute for the dry <3 ms target. B1/B2 load + USB 8×8 + MIDI, host sleep/resume, unplug/replug, startup without host, rate mismatch rejected or negotiated with an explicit policy. Report separate outcomes for macOS/Windows/Linux, do not declare class compliance without tests. USB MIDI as an additional composite function only after stable UAC2 and endpoint verification.

## 7. Control, MIDI and interface

- Minimal API: list of devices/ports, engine/transport state, graph validate/apply, param set/get, preset list/load/save, asset import/list, scene select, MIDI mapping/learn, meters, diagnostics, bench status; versioned schema and structured errors. Synchronous control-side RPCs never on the audio thread. Local access by default; UI over the network opt-in only, authentication and configurable bind, no endpoint for arbitrary command execution. Rate limit on param changes; telemetry at 10–30 Hz and no high-frequency logging on the callback.
- Editor interface: interactive diagram with ports/branches, input/output gain, level/clip indicators, parameter inspector, bypass, library of effects and NAM/IR assets, presets/scenes, MIDI learn, tempo, load indicators per preset; no aesthetic clone of commercial units. Do not include DAW recording as a prerequisite. Usable from Mac/phone on the LAN, the engine also works when the UI is disconnected.
- MIDI: independent physical MIDI 1.0 DIN IN/OUT/THRU, PC (Program Change), CC (Control Change), bank select, scenes, expression, tap and mapping of every block. See §7.1–7.3; optional USB MIDI. FCB1010 compatibility without modified firmware. Save mappings locally without modifying the DSP.
- Live experience: power-on and loading of the last valid preset, recovery after a corrupt asset or lost network, safe mute at startup, no dependency on a cloud account. In future, local footswitch/GPIO/display + hardware true bypass/mute where appropriate. Boot time target: application ready/mute-free within 30 s on real storage (to be measured), with recovery and last known good.

### 7.1 MIDI DIN electrical interface — final hardware requirement

| Physical port | Function |
|---|---|
| MIDI IN, 5-pin 180° DIN | Receives commands from foot controller, controllers and sequencers, independent of the USB connection |
| MIDI OUT, 5-pin 180° DIN | Sends PC/CC generated by the device (preset/scene, state, expression), commands to external amps/pedals; optional synth notes and tempo |
| MIDI THRU, 5-pin 180° DIN | Replica of the stream received on IN without filtering, remapping or merging with OUT, preferably buffered hardware THRU independent of software; works with the device powered even when the engine is not started |

- MIDI 1.0 serial transport 31,250 baud, 8N1; current loop, opto-isolated input or compliant isolation, OUT/THRU circuits at 3.3/5 V according to MIDI Association CA-033; connectors, shielding, resistors and ESD protection according to the specification. Do not connect a TTL UART GPIO directly to DIN. Hardware THRU from the receive circuit to a dedicated driver, do not double the line load nor share the OUT electrically. Verify polarity and timing with a scope/logic analyser, schematic and layout before the PCB, avoid digital noise in the Hi-Z section. Passive THRU with the device off is NOT required. If a soft-THRU solution is used for the prototype, declare the difference, jitter and software dependency; do not replace the final physical THRU without approval.
- Pi5 prototype: compliant multi-port USB-MIDI adapter or an external module with opto-isolated IN + buffered OUT/THRU on a UART compatible with 31,250 baud; verify HAT/console/Bluetooth pinmux and the actual baud divider before wiring. The Pi does not expose MIDI DIN directly; if the adapter has no physical THRU, test hardware THRU on the next bench. Mac: CoreMIDI with a USB-DIN interface for FCB1010 tests. Radxa: UART at a verified baud rate or a dedicated MIDI microcontroller as a candidate, app via ALSA rawmidi/sequencer or serial adapter, without dependency on the audio loop. DIN ports independent and active even when the USB computer is not connected.

### 7.2 MIDI software contract and universal block mapping

- MIDI 1.0 reception/transmission on 16 channels with per-port/channel filters, configurable Omni, PC/CC 0–127, Bank Select CC0/CC32 + PC (preset table, declared bank reset/reuse). PC recalls a full preset or a scene according to the mapping; PC/Bank transmission on OUT to recall external equipment when the scene/preset changes. Define a PC display convention 1–128 vs byte 0–127, allow configuration without off-by-one errors. Bidirectional mapping: source controller→action and outbound action/state→PC/CC on the chosen port/channel; explicit OUT feedback, not implicit echo. A scene can send an ordered list of PCs and CCs to external devices, with a non-blocking scheduler and Bank before PC ordering. Example: PC 12 recalls a guitar preset, and at the same time sends PC 5 to an external amplifier on another channel.
- **All blocks** in the catalogue, including utility/mixer, wah, drive, compressors, EQ, NAM, IR, modulations, delay/reverb, pitch/synth and external loop: support for bypass/enable and mapping of **all automatable parameters** through a generic registry, not implemented case by case in the interface. Every node has a stable instance ID and stable param IDs, units, range, type (bool/enum/continuous/trigger), scaling/smoothing mode and metadata. Static parameters/non-RT operations (choice of NAM/IR file, oversampling that changes structure, delay line allocation) recallable as an asset/preset/prevalidated action in a worker; do not modify them in the callback nor guarantee continuity if not possible. PC can also be configured for actions on individual blocks/scenes via an explicit map, but CC is the primary continuous control. Mapping of several CCs to the same block, one CC to several parameters/blocks (macro), per preset and global with explicit precedence. Atomic multiple bypasses, coherent scenes/snapshots.
- CC as absolute value (0–127), toggle/momentary/latching, threshold, minimum/maximum (also inverted), linear/log/custom curve, step/enum, expression pedal, pickup/soft takeover to avoid jumps (where required), optional 14-bit CC MSB/LSB and NRPN if useful. MIDI Learn independent of the generator, UI editing, conflicts, per-channel/port filters, global/per-preset scope, atomic persistence/JSON export, default FCB1010 mapping with two expression pedals. Bounded param updates with smoothing in the DSP; minimal latency on bypass and expression controls, events timestamped and applied at the coherent sample/block. Assets/presets preloaded where possible. Target event-to-apply for an already-received CC ≤2 audio periods under normal conditions, excluding serialisation and post-smoothing settling; also measure the time from the first MIDI byte to the audio effect. For PC/scene change measure command→audio, target ≤50 ms for a pre-prepared preset, avoid clicks and XRUNs, crossfade if needed. MIDI I/O on dedicated threads/queues, no file I/O or allocating parsing in the callback.
- Robust parser: running status, real-time interleaving, incomplete messages, bursts, SysEx with limits and a non-blocking policy (optional SysEx editing/dump), channel voice for the synth, panic/all-notes-off; MIDI clock/start/stop and tap sync if implemented. OUT serialised with a bounded queue and priority/rate limit; coalescing of continuous CCs when legitimate without losing triggers, PCs, note-offs or necessary sequencing. Avoid DIN/USB loops and feedback; hardware THRU must not filter any valid message; do not confuse OUT with THRU.

Example mapping schema (indicative, 0-based PC/CC bytes):

```json
{
  "version": 1,
  "mappings": [
    {"port":"din-in","channel":1,"message":"PC","number":12,"action":"preset.load","target":"guitar-clean"},
    {"port":"din-in","channel":1,"message":"CC","number":20,"target":"drive-01.bypass","mode":"toggle","threshold":64},
    {"port":"din-in","channel":1,"message":"CC","number":27,"target":"wah-01.position","mode":"absolute","min":0,"max":1},
    {"port":"din-in","channel":1,"message":"CC","number":28,"target":"delay-01.mix","mode":"absolute","min":0,"max":0.6}
  ],
  "onPresetLoad": {"guitar-clean":[{"port":"din-out","channel":2,"message":"PC","number":5}]}
}
```

### 7.3 MIDI integration gate (verifiable requirements)

- Parser tests with PC 0/127, 16 channels, Bank Select and running status, CC 0/64/127, real-time interleaving and flooding at DIN capacity. Verify generic mapping for **every installed block type** and for multiple instances of the same type; CI verifies that every parameter marked as automatable is exposed and controllable by CC, bypass included. Macros, global/per-preset precedence, toggle, inverse mapping, expression smoothing and persistence after a power cycle.
- Hardware: verify baud rate, IN isolation, polarity/shape of the OUT/THRU current loop, compliant 5 V/3.3 V transmission, compatibility with the FCB1010 and an external device. Powered THRU: compare the IN/THRU stream byte by byte with the engine stopped and under stress, no added or lost messages; independent OUT. Measure THRU propagation/jitter (hardware target <10 µs per edge, to be verified depending on the receiver), audio control delay from the last byte, preset PC and OUT timings. USB MIDI, if implemented, tested separately and simultaneously with UAC2.
- Live B1/B2/4CM: 2 expression pedals, rapid PC changes, CCs for all effect types, OUT to foot controller/amp, saturated input, reconnect, tempo; 24 h zero XRUNs on the certified profile and no loss of critical events. Any overload observable in logs/counters, no clicks or hangs. Passing the physical DIN gate (all 3 ports) is mandatory for the final hardware release.

## 8. Implementation and test methodology

### 8.1 Test pyramid and tools

1. **DSP unit tests**: impulse, step, zero, DC, sinusoids at various frequencies/amplitudes, sweep, noise, multitone, denormals and NaN. Stability, parameter limits, reset, determinism, smoothing coefficient, tests at 16/32/64/128 and variable blocks, continuity between blocks, mono/stereo. Tests with silent input and controlled overload.
2. **Offline golden**: WAV/JSON fixtures and reference output with version/hash; pure pass-through bit-exact at the PCM boundary if configured without dither, float comparison with explicit per-platform tolerances (e.g. max error 1e-5 FS for linear nodes, adapt numerically for recursive/FFT nodes and document). Verify NAM vs reference and IR vs direct convolution; files are not rewritten automatically when a test fails. Compare channels, latency, RMS, spectral response; tests are not just numeric snapshots but independent physical properties.
3. **Integration**: serial/parallel graph, split/merge, 8×8 mapping, schema error handling, hot reload/preset, crossfade and missing assets, queue overflow, MIDI, device change, external loop with hardware; absence of deadlocks. Debug with ASan/UBSan and TSan in separate jobs (not in benchmarks). Memory-lifetime stress and invalid assets.
4. **Real-time**: Release benchmarks on the three targets, CPU/memory/storage/network/UI/MIDI stress and thermal soak; monitor XRUNs and callback, no allocations/locks in audio (debug instrumentation, not just code review). 30 min smoke, 2 h profile, 24 h qualification with versioned profiles and workloads; power cycle/reconnect and recovery tests. Do not run stress that compromises physical safety or speakers.
5. **Listening**: guitar DIs single-coil/humbucker and active/passive bass, 4/5-string basses where available; riffs, strums, palm mute, sustain, transients and silence. Deterministic reamp, blind or level-matched A/B comparison (within 0.1–0.3 dB where sensible), listening notes defining goals and failures (aliasing, zipper, crackle, pumping, latency, hiss, phase, loss of lows), revisions per algorithm. Credible algorithms require listening and measurements; mathematically valid output is not enough. Use your own/licensed DIs.
6. **Hardware-in-the-loop**: mapping tests, sampling, analog RTL loopback, levels and spectrum; HAT for the prototype, QA on the custom board for final targets. Keep analog noise, quantisation, DSP and instrument error separate.

### 8.2 DSP-specific tests and initial criteria

| Category | Verification |
|---|---|
| Pass-through | Frame/order identity across 8ch; no lost or shifted samples; saturating clipping on PCM export |
| EQ/filter | Compare theoretical vs measured response; band/centre error, DC attenuation, stability at extreme values; goal <0.1 dB on the expected response for linear EQ |
| Dynamics | Static ratio/knee/threshold curve, attack/release step, pumping, expander/gate hysteresis/bypass disturbances |
| Drive/amp | Transfer curve, harmonics, sweep/intermodulation, alias energy with/without oversampling, clean blend without unwanted cancellation; high-oversampling offline reference |
| Delay/modulation | Impulses, times in samples, interpolation, LFO and feedback, tempo sync/tempo change, stereo decorrelation, tail/click |
| Reverb | Impulse response, RT60 decay per band, stability/absence of runaway, dry/wet levels, stereo and reset |
| IR | An impulse returns the kernel (at known latency); direct FIR vs FFT comparison, trim/SRC, tail, blend, phase, transitions |
| NAM | Reference runtime with identical DI, versioned models, determinism, startup/reset, output limit/NaN, CPU and latency per architecture |
| Pitch/synth | Annotated dataset, tuning, onset/offset, F1/cents and audio latency per register, chord and pitch-bend tests, no unintended impact on the dry path |
| Tuner | Target error ≤±1 cent for a stable in-range sinusoid with declared SNR; then real pickups |
| Preset/scene | No unwanted XRUNs/clicks, measure the transient with continuous input, restore the last preset in case of error |

Thresholds are not universally applicable: fix fixtures, metrics and pass bands in the test sheet of each effect before its certification. Document structural latency and quality. Listening tests are never to be used as the sole criterion for SNR/THD.

## 9. Roadmap, deliverables and gates

The phases are logical dependencies, not time estimates. Mac and Pi proceed in parallel from the first phase; every new DSP must pass offline/Mac before the Pi gate. Professional design may start as a desk study in parallel, but ordering the PCB is subject to the digital gate. Commands are examples to be adapted to the board/kernel actually installed, not already-tested scripts.

### F0 — Bootstrap and contracts (Mac + Pi)

- [ ] Create the repository and structure, CMake presets `macos-arm64-debug/release`, `linux-arm64-debug/release`, CI with lint/unit/offline; native build on the Pi initially, cross-build only after a reproducible baseline.
- [ ] Freeze requirements, ADRs for float32 layout, backend, rate/quantum, threading/RT contract, channel mapping, licences. Prepare a versioned preset schema and fixtures with distinct impulses/tones for 8 channels.
- [ ] CLI `devices`, `render`, `validate`, `run`, `bench`; implement offline backend, gain, routing, meter, alignment tests and WAV I/O.
- [ ] Implement a minimal CoreAudio HAL backend on Mac: physical mono/stereo passthrough; offline 8×8 simulation. Measure round trip where an interface is available. Verify microphone/device permissions, negotiated format and channel layout; logging outside RT.
- [ ] Pi: install OS Lite arm64, set up SSH and the HAT according to the manufacturer's guide, freeze the installed release/firmware/kernel/overlay; do not run blind firmware updates on an already-validated installation. Exclude competing audio services if necessary. Power/thermal check.

**Gate G0**: Release build and tests on Mac and Pi, offline determinism, virtual 8×8 graph, Pi device inventory, actual capabilities and mapping documented. No sophisticated effects before this. Artefacts: README, ADRs, fixtures, build report, hardware logs.

### F1 — 8×8 streaming and HAT characterisation (Pi + Mac)

- [ ] Implement the ALSA backend: direct `hw:`, 8 capture/8 playback, 48 kHz, negotiate S32_LE or the format actually available with ≥24 valid bits; period/buffer to be queried. Handle coordinated start, timestamps, short transfers, xruns and recovery. Verify the actual synchronisation/clock domain; do not mask errors with `plughw:`.
- [ ] Identify all ports with an 8-tone pattern and impulses one at a time, then simultaneously. Physical OUT→IN loopback with suitable levels; use TRS split and a mixer; verify sign, amplitude, functional crosstalk, absence of L/R swaps/gross bleed. Keep bit-exact software tests separate from analog loopback.
- [ ] Try real buffers 16/32/64/128, report accepted/rejected, number of periods, conversion latency (if measurable), RTL, dropouts, temperature/frequency. Test the battery buffer (DC before the HAT, known 1 kHz, clipping, noise with pickup).
- [ ] B0 baseline 30 min + 2 h, comparison before/after RT kernel tuning, no indiscriminate pre-emptive tuning. Also the Mac with the same graph and its device, to be reported separately.

Initial Pi diagnostic commands (placeholder device names; first identify the card and format support):

```sh
uname -a
cat /etc/os-release
cat /proc/asound/cards
aplay -l
arecord -l
aplay -L
arecord -L
# Verify actual capture: replace CARD/DEV, rate/format as negotiated
arecord -D hw:CARD,DEV --dump-hw-params -c 8 -r 48000 -f S32_LE -d 2 /tmp/8in.wav
# Playback test on the LINE output at low volume, never with phantom or speaker power
speaker-test -D hw:CARD,DEV -c 8 -r 48000 -l 1 -t wav
# During streaming: find the substream and read the actual hw_params/status
cat /proc/asound/card*/pcm*/sub*/hw_params
```

The full-duplex test must be done with our single C++ runner and capability logging, not inferred from two commands run separately. If the driver exposes two devices and the clocks are not synchronised, investigate DT/driver before introducing drift compensation. Do not declare 8×8 verified if capture and playback only hold up in separate turns.

**Gate G1**: stable simultaneous 8×8 hardware with correct mapping at 48 kHz/≥24 bits, buffers and RTL measured, no xruns in the smoke tests and 2 h B0. Target <3 ms dry; if not met, report the measurement and the limits of the HAT/kernel; continue with DSP if the functional level is stable and the latency is explicitly accepted, do not pass it off as qualified. Deliverables: device profile, configuration, test scripts, baseline report.

### F2 — Graph engine and first musical MVP

- [ ] Graph compiler, mono/stereo nodes, split/mix, bypass/ramp, external loop, meter, offline regression. Implement gate, comp, EQ/tone/wah, drive with oversampling, chorus, delay, room/hall reverb, tuner.
- [ ] Implement mono IR 2,048/4,096 and FIR/FFT equivalence; standard/light mono NAM on permitted fixtures (certify ABI, output and cost). Presets: 1 guitar clean/crunch/high gain, 1 bass clean/drive blend, 1 dual-path/4CM, with IR on/off; own or licensed models and presets.
- [ ] Implement presets, basic scenes, MIDI PC/CC/expression with a universal parameter registry, MIDI OUT and persistent mapping, minimal web editor and metrics logging. Test UI/network loss, invalid assets, switching and crash recovery. Try 4CM with a passive hardware loop before a real amp.
- [ ] B1/B3: measure and listen in parallel on Mac/Pi. Add B2: two NAMs and two IRs, profile per node and compare with a single core. Optimise only measured bottlenecks; NEON optimisation without changing the result beyond tolerance.
- [ ] 24 h test of B0/B1 and, if sustainable, B2, stress with MIDI/editor/storage/network, overlapping graph switches. Document dry and effect latency. Any load reductions are recorded decisions.

**Gate G2 — first usable instrument**: B1+B3 stable with 8×8, target 32 frames (64 declared fallback), no xruns on the certified profile over 24 h, NAM+IR working together, listening approved on guitar and bass, routing and live MIDI. B2 is the advanced benchmark to improve; if 2 standard NAMs do not hold on the Pi, document the limit and validate a light version, without assuming future Radxa performance. Deliverables: MVP release, presets, multichannel, CPU, latency and A/B reports.

### F3 — Advanced features and hardening (Pi/Mac, later usable on Radxa too)

- [ ] P2/P3 catalogue in priority order; NAM2 compatibility matrix with real fixtures, dual IR/virtual mic, advanced delay/reverb, looper and spillover, pitch mono → poly and synth; every algorithm must declare cost/delay and quality. Do not block the MVP release for NAM2 or tracking that is still experimental: mark them with explicit feature flags/not certified.
- [ ] Integrate full-duplex USB Audio UAC2 and the virtual 8×8 matrix (§6.3); host/clock/latency and hotplug tests. Stress B2/B5/B7 and sweep B4/B6; implement admission control from measurements, asset limits, complete UI, FCB1010 MIDI and PC/CC IN/OUT tests, prototype THRU (§7.3). Verify atomic saving, downgrades/migrations, offline operation and recovery.
- [ ] Measure boot/thermal, performance regressions, state restore, audio mute before/after device failure, importer/IPC security. Repeated preset tests, cold restart and controlled power cycles in a recorded number (target 20 cycles).

**Gate G3**: portable candidate software release, certified profiles for the Pi identified and missed targets made explicit; reproducible packages; separate roadmap for experimental algorithms. The Radxa digital port can start after G2, without waiting for all P3 items.

### F4 — Radxa digital validation, carrier prototype and professional analog section

- [ ] Resume the Radxa study, verify the revision actually purchased, B2B schematics/pinout/footprint and voltages. Freeze BSP/mainline and RT patches, validate pinmux and clocks. Do not order the final PCB before the framing tests. Do an SDO→SDI loopback with compatible levels and without two drivers on the same line. On the IO Board I2S0 is shared with the integrated codec: use the I2S1 header for testing (remap to be verified) or an isolated carrier.
- [ ] Scope + logic analyser: count 256 BCLK/frame, MCLK/BCLK/LRCK, polarity/MSB alignment, setup/hold and the slot 0–7 pattern. Verify sign/format. Debug CPU DAI/ASoC and DT on the pinned kernel, do not assume vendor properties are in mainline. Test separate I2C buses, readback, mute/reset. Test with one ADC and one DAC on an EVB after verifying TDM access; then four DACs and 8×8. Validate a single synchronous PCM, all slots correct under stress.
- [ ] Port the existing ALSA backend; no forking of algorithms. Repeat G1/G2 and the Mac/Pi/Radxa benchmark sweep on the same input and preset; A76/A55 affinity and temperatures. Measure performance per core and per profile, do not assume that 8 cores solve a sequential task.
- [ ] Design the line/Hi-Z front end, levels, short-delay ADC/DAC filters, low-noise components, clock/rails, mute and protections. Include a USB-C device port with a dedicated power path and compliant MIDI DIN IN/OUT/THRU; test USB role, isolation and physical THRU before release. Size, simulate, review schematic/layout with a checklist, DRC/ERC, BOM and sourcing; test points on clocks, data, reset, rails and analog. Initially separate the analog section from the SoM where useful. Verify isolation and chassis/ground, do not remove safety earth. Prototype PCB only after a digital GO; proceed by revisions, not mass release.

**Gate G4a — digital:** TDM8/8 and driver verified with patterns and instruments, 48 kHz, correct slots, level/timing according to the datasheet, 24 h streaming and DSP baseline. **Gate G4b — analog prototype:** circuit and layout review, current-limited power-on, correct rails/references, reset/mute, signal on all eight inputs/outputs, no electrical anomalies; authorises the qualification measurements, does not certify quality. Matching the datasheet must be demonstrated, not assumed.

### F5 — Professional measurements and sign-off

**Proposed instrumentation** (purchase to be decided when the phase starts):

- 4-channel 12-bit oscilloscope, 70–100 MHz (e.g. Rigol DHO804 70 MHz): debugging of power supplies, transients, clipping, I²S/TDM clocks, analog latency. It does not certify SNR/THD+N at the −105…−120 dB level. Fast edges and picosecond jitter may require higher-performance probes/instruments; do not confuse clock bandwidth with rise time. 10× probe/ground spring; respect limits, domains and grounds, do not short floating signals with the scope's reference clip.
- Logic analyser ≥100 MS/s effective per channel or higher depending on setup/hold, suited to 1.8/3.3 V levels; verifies frame/slot/bit and clocks, not a fine analog jitter measurement.
- Dedicated audio analyser of the QuantAsylum QA403 class (or an equivalent Audio Precision in a laboratory) with calibrated generator/analyser, THD and noise residual sufficiently below the DUT, balanced adapters and appropriate attenuators. The QA403 offers candidate APIs for automating the suite, software mainly for Windows: verify setup/transport before choosing. If the residual does not allow the target with margin, use a suitable instrument/laboratory or declare a measurement limit. Low-level Hi-Z measurements need jigs, terminations and calibrated sources with controlled impedance. DMM, current-limited bench power supply, shielded cabling, fixtures/reamp.

**Measurement protocol:**

1. Calibrate/register the instrument, generator→analyser loopback residual with range/load/rate/bandwidth matched to the DUT. Record serial number, firmware, cables, terminations, impedances, gain, dBu/dBFS levels, noise floor; baseline test with digital zero and 1 kHz sine. Distinguish A-weighted and unweighted, specify the 20 Hz–20 kHz bandwidth and filters. Do not compute inconsistent noise/distortion subtractions without an appropriate model.
2. ADC separately: low-THD+N analog generator on each input, raw PCM capture, frequency and level sweep, clipping and linearity. DAC separately: known generated PCM, analog measurement with the analyser. Then the 8×8 round-trip path and crosstalk with other channels active/terminated, comparison of dynamic range, THD+N, IMD, multitone, frequency response, DC offset, gain matching and phase/polarity. AES17 or a declared equivalent method for dynamic range; state frequency/level and weighting. THD+N measured typically at 1 kHz and a level near FS (e.g. −1 dBFS), plus sweeps over level and frequency.
3. Hi-Z: measure the actual impedance across the band with a suitable source, nominal gain, equivalent input-referred noise/terminated noise and with a pickup simulator, maximum swing/active guitar, low-bass response. FX loops: levels, ground loop/hum, send/return gain, crosstalk and switching; tests with real amps/pedals only with compatible connections.
4. Analog RTL: generator/impulse at the input, simultaneous IN/OUT capture with a scope or reference device, cross-correlation/edge computation, 1,000 stimuli and repetition at different buffer phase offsets; dry, B1, B2, 4CM with two passes and the worst-case profile; observe jitter, max, xruns. Isolate delays introduced by the external device and by algorithms. Measure conversion filters and drivers where separable, do not automatically deduce ADC+DAC from RTL.
5. Environmental sensitivity: all channels operating, Wi-Fi/network/display/USB/SD under load, DC/DC, ground, temperature, power cycle, pops/clicks, profiles with/without RT, 24 h soak and different levels. Preliminary digital integrity/EMC tests, laboratory and regulatory compliance if needed in a dedicated workstream if the product is commercialised.
6. Python automation: instrumentation runner + remote engine, JSON/YAML test plan, raw CSV, FFT/THD vs freq&level/latency histogram plots, automatable pass/fail, revision manifest and HTML/MD report. Separate SCPI/API instrument drivers, do not use proprietary APIs without verification. Safety checks on amplitude and mute; documented manual test if an API is not available.

**Gate G5 — final GO/NO-GO:** all rows of §1.2 verified with reproducible measurements, §1.1 requirements and agreed profiles achieved, 8×8/4CM routing, full-duplex 8×8 USB Audio and all three MIDI DIN ports with stable mapping of all blocks (§6.3 and §7.3), 24 h zero xruns, perceived quality approved, runbook and rollback verified. If a target is missed, open an issue with evidence, causes, a revision plan (analog, driver or DSP), an explicit waiver/alternative-target decision; NO-GO in case of live risk, unintended clipping, instability, resets/pops or missing mandatory requirements. Do not compare the HAT and the premium board as if they had the same converters.

## 10. Release, distribution and operations

- In development: application installation on Raspberry Pi OS Lite (or an equivalent distro verified for Radxa), tar or `.deb` packages/artifacts, idempotent scripts with config in `/etc`/data area, systemd service with a dedicated user, verified RT/memlock limits, restart/watchdog, bounded logs. Core and UI separate where useful, device configuration per board. No untracked manual modification of boot/overlay on test units. Do not turn it into a custom distro right away.
- In release: platform-specific bootable `.img` disk image (possibly compressed as `.img.xz`, not necessarily a PC ISO), versioned kernel+DTB+firmware+drivers, minimal base OS and runtime; SHA-256 manifest, SBOM, reproducible build as far as possible, versions and commits, flash/upgrade/rollback procedures, audio muted by default and non-clipping demo presets. If the image is distributed via pi-gen/buildroot/Yocto, choose after driver and maintenance trials; phase 1 scripts + pinned base OS. Update only app/presets when compatible, full image when kernel/DT/driver changes. Golden image for hardware testing; CI produces separate Mac and ARM Linux binaries.
- Updates only when audio is stopped or with a safe transition; staged deployment, return to last known good; A/B partition or an equivalent evaluated before the final product. Backup of presets and assets outside the system partition; schema/firmware compatibility check, checksum and licence metadata; signatures for distribution. Mac: native arm64 binary with permission and device instructions; signing/notarisation only for external distribution. Test updating from the previous release and recovery in case of power loss; no rebuild process on the live device.

## 11. Definition of evidence and risk register

For each task: requirement ID → criterion → fixture → implementation/commit → raw results → outcome. Directory `docs/measurements/YYYY-MM-DD-platform-commit/` with a short README. Example record (values null until measured):

```json
{
  "test_id": "RT-B1-32",
  "requirement_ids": ["SYS-01", "SYS-02", "SYS-12"],
  "status": "NOT_RUN",
  "git_commit": null,
  "platform": "rpi5-4gb",
  "kernel": null,
  "audio_device": null,
  "sample_rate": 48000,
  "period_requested": 32,
  "period_actual": null,
  "buffer_actual": null,
  "in_channels": 8,
  "out_channels": 8,
  "preset_sha256": null,
  "nam_model_hashes": [],
  "ir_hashes": [],
  "duration_s": null,
  "xruns": null,
  "p999_callback_us": null,
  "max_callback_us": null,
  "rtl_p99_ms": null,
  "rtl_max_ms": null,
  "max_temperature_c": null,
  "notes": "Fixtures and hardware to be validated"
}
```

| Risk | Priority | Action |
|---|---|---|
| USB UAC2 clock drift, power path or endpoints | High | §6.3, 24 h full duplex, host/feedback/ASRC and VBUS tests; independent local DSP |
| MIDI THRU, UART or control queues | High | §7.3, CA-033, mapping registry, flood test, independent OUT and hardware THRU |
| 8×8 HAT not stable or minimum periods too high | High | G1 with ALSA and clock mapping; pin kernel/overlay, confirm driver, reasoned fallback to 64 frames; another interface only with approval |
| CPU for multiple NAMs or preset switch | High | Standard/light/heavy fixtures, tail profiling, critical path, crossfade budget, preset admission |
| NAM2 not supported/format variant | High | Verify real runtime/versions, fixture matrix, feature flag; do not invent a compatible implementation |
| Aliasing and algorithm instability | High | Local oversampling, offline reference, property and musical tests, bounded controls |
| ALSA/RT/thermal and intermittent XRUNs | High | Percentile/max measurements + 24 h stress, temperature, IRQs and scheduling; fail the gate even on a single xrun |
| Poly/pitch tracking latency | High | Separate asynchronous path, annotated fixtures, per-register metrics; do not pass it off as low-latency dry |
| Radxa TDM/slot mapping and I2C | High | G4a, scope/logic analyser, EVB, DT/binding review; no final PCB without proof |
| Analog targets and instrument residual | High | EVB baseline, separate calibrated measurements, analog precision/layout, revisions and laboratory |
| Pops/clipping/hum in 4CM and preset change | High | Mute/ramp, gain staging, level verification, ground management and end-to-end tests |
| Licences of libraries/IRs/NAM and assets | Medium-high | SBOM, separate licences for code and content, do not include captures without permission |
| Mac/Linux divergence | Medium | Golden tests, single core, backend contract, no DSP fork, CI on both |
| Kernel/firmware or release regressions | Medium-high | Pinned versions, reproducible build, golden image, rollback and retest of G1/G2 |

## 12. First operational assignment for Codex / Claude Code

**Do not start by implementing 30 effects at once.** Use this file as the project specification (copy it to `docs/requirements.md` or keep it as the versioned source of truth). First sprint:

1. Inspect the repository and the hardware actually available, propose ADRs for stack/backend/time contract and structure; define tasks and tests for F0/F1. If there is no repository, create a compilable skeleton, do not invent an existing build.
2. Build `AudioBlock`, `PrepareSpec`, `Node`, `Graph`, format conversion, offline render, gain, 8×8 routing and a simple meter; implement unit tests, WAV fixtures, determinism and CMake presets. CLI with `render`, `validate`, `bench`; ensure a local Mac ARM64 build before the next step.
3. Implement CoreAudio and ALSA as separate adapters (real capability negotiation and diagnostics) in parallel; on the Mac test passthrough with the actual I/O interface and on the Pi set up the HAT; no fake loopback measurement if the hardware is missing. Document the operational commands and ask the user, for each physical gate, only for the necessary wiring/acquisitions.
4. Deliver a small end-to-end passthrough executable, the tests and the latency/CPU runner; collect first results and propose a reference buffer. Only after G1 implement compressor/EQ/drive etc. according to the P0/P1 order and integrate them one at a time with tests.
5. For every PR: build + tests (at least offline), a short architectural explanation, issues for limitations and `NOT_RUN` for physical tests; keep main always runnable. Separate core, tuning, driver and GUI changes. Do not change APIs, dependencies or hardware targets without an ADR. No disclosure of secrets/credentials or use of unauthorised files.

### Decisions still to be closed with the client

- How many simultaneous effects are indispensable beyond B1/B2/B3 and which buffer/quality compromise to accept; the profiles are proposals to be ratified after the baseline.
- NAM models and the exact NAM2 specification with examples; owned/licensed DI and IR corpus; any need to capture/train models (separate workflow).
- Final jack/balanced/Hi-Z configuration, send-return levels, footswitches, display, possible USB MIDI and DIN electrical implementation (IN/OUT/THRU already mandatory), physical bypass; default map proposed but modifiable.
- Choice of RT OS/BSP, embedded or remote-only UI, memory/storage size, boot/update, available instrumentation and budget for prototype/qualification. Professional external testing if internal instrumentation is not sufficient.

## 13. References and validation status

Project documents to be kept alongside the specification:

- `Validazione_audio_Radxa_CM5_8x8.docx`, rev. 0.1, 17 December 2026: hardware desk study, pinout, TDM, drivers/bindings, ADC/DAC alternatives, risks and gates. Original outcome: conditional GO for the digital bench, NO-GO for the final PCB. This document takes over its targets; it does not replace the study nor an execution schematic.
- `Buffer_HiZ_OPA2134_millefori.pdf`, rev. 1.0: layout and preliminary testing of the 2ch buffer, originally 12 V. The 9 V variant is a candidate and must be tested; it has not been tested yet.

Entry points for implementation and version verification (consult the actual release/commit):

- [RASPIAUDIO 8xIN+8xOUT](https://raspiaudio.com/product/8xin8xout/) and [installation guide](https://forum.raspiaudio.com/t/8xout-8xin-out-for-raspberry-pi5-installation-guide/1273). Product/guide information verified; 8×8 runtime and periods to be confirmed.
- [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore), [Neural Amp Modeler training](https://github.com/sdatkinson/neural-amp-modeler). C++ runtime and training code with the MIT licence stated by the repositories; verify every commit/dependency/asset. Does not prove NAM2 support.
- [Apple Core Audio](https://developer.apple.com/documentation/coreaudio), [ALSA PCM API](https://www.alsa-project.org/alsa-doc/alsa-lib/pcm.html), [Linux real-time documentation](https://docs.kernel.org/core-api/real-time/index.html): implementation references, verify the installed SDK and kernel.
- [Radxa CM5](https://radxa.com/products/cm/cm5/), [design resources](https://docs.radxa.com/en/som/cm/cm5/download), [official CM5 V2.21 pinout](https://dl.radxa.com/cm5/v2210/radxa_cm5_v2210_pinout.xlsx), [V2.21 schematic](https://dl.radxa.com/cm5/v2210/radxa_cm5_v2210_schematic.pdf).
- [AK5578EN](https://www.akm.com/eu/en/products/audio/audio-adc/ak5578en/), [AK4493SEQ](https://www.akm.com/eu/en/products/audio/audio-dac/ak4493seq/); datasheets and points of verification in the earlier hardware report.
- [Linux Rockchip I2S TDM](https://codebrowser.dev/linux/linux/sound/soc/rockchip/rockchip_i2s_tdm.c.html), [AK5558 driver](https://github.com/torvalds/linux/blob/master/sound/soc/codecs/ak5558.c), [AK4458 driver](https://github.com/torvalds/linux/blob/master/sound/soc/codecs/ak4458.c). Sources to be pinned to a commit; not proof of board support.
- [TI OPA2134](https://www.ti.com/product/OPA2134), [TI PCM5102A](https://www.ti.com/product/PCM5102A) for prototype and line output references.
- [MIDI Association — 5 Pin DIN Electrical Specs / CA-033](https://midi.org/5-pin-din-electrical-specs), [MIDI 1.0 Detailed Specification](https://midi.org/midi-1-0-detailed-specification).
- [Linux UAC2 ConfigFS ABI](https://github.com/torvalds/linux/blob/master/Documentation/ABI/testing/configfs-usb-gadget-uac2), [Raspberry Pi USB gadget](https://www.raspberrypi.com/news/usb-gadget-mode-in-raspberry-pi-os-ssh-over-usb/), [RASPIAUDIO USB Gadget 8ch playback](https://github.com/RASPIAUDIO/CamillaDSP/blob/main/docs/usb_gadget_8ch_to_8xout.md). Documentary evidence for host→Pi; full duplex must be measured.
- [Rigol DHO804](https://rigolshop.eu/dho804.html), [QuantAsylum QA403](https://quantasylum.com/products/qa403-audio-analyzer) (candidate instruments; no purchase or measurement carried out here).

**Initial status:** hardware and software not yet physically validated. Product specifications and the earlier study motivate the choices; the target values and load profiles in this roadmap are requirements/goals, not results. The first milestone is the native build and the measured 8×8 passthrough, then the demonstration of B1 on Raspberry Pi 5 and Mac.
