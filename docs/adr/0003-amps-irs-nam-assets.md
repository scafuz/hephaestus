# ADR-0003 — Simulated amps, IRs and NAM: assets in the graph

- **Status:** Accepted
- **Date:** 2026-12-21
- **Requirements:** spec §5.1, §5.2; [engine-analysis.md](../architecture/engine-analysis.md) §3.4, §4.6, §5
- **Depends on:** [ADR-0001](0001-language-and-libraries.md) (core libraries)

## Context

The drive goes straight into the filter-based cabinet simulator: the amp is missing, and so are the two standard ways of playing with real captures, cabinet impulse responses (IRs) and NAM neural models. IRs and NAM models are **files** chosen by the user: the graph, so far made only of numbers, must be able to reference them, the engine must load them off the audio thread, and the preset must stay portable across Mac, plugin and hardware.

## Decision

### Three new blocks

| Block | What it does | Notes |
|---|---|---|
| `hep.amp` | Simulated amp: staged tube preamp, passive tone stack (bass/mid/treble), push-pull power amp with presence, depth and sag | Generic models (Clean, Chime, Crunch, Lead, High Gain, Bass), no trademarks. 2× oversampling like the drive. Level 0 dB ≈ bypass volume |
| `hep.ir` | Cabinet from an IR: zero-latency convolution (direct head + partitioned FFT tail, PFFFT) | IRs up to 2 s, resampled on load (r8brain). Mix, level, low/high cut. Without an IR it passes the signal through unchanged |
| `hep.nam` | NAM neural model (A1 and A2) via NeuralAmpModelerCore | Input/output calibrated from the model's metadata; at a sample rate ≠ the model's, an internal resampler with declared latency. Without a model it passes the signal through unchanged |

### Assets in the graph

- A node references its files in `"assets": { "<slot>": "sha256:<hex>" }`. The type's descriptor lists the slots (`assets: [{ id, kind: "ir" | "nam", name, description }]`), so the UI generates the selector by itself, as it does for parameters.
- Assets are **content-addressed**: the id is the file's SHA-256 hash. The same preset finds the same file on every machine that imported it; a changed file is a different asset.
- `hep_engine` does not read files: `compileGraph` receives an `AssetResolver` and passes already decoded assets (`NodeAssets`) to the factories. Reading, validation and the index live in `hep_control` (`AssetStore`), as the analysis prescribes (§4.6).
- Changing a file = recompiling the graph (the same path as today's graph swap). Loading, resampling and warm-up happen on the control thread during compilation; the audio thread neither allocates nor opens files.
- Store: one folder per installation (`--assets DIR`; default `~/Library/Application Support/Hephaestus/assets` on macOS, `$XDG_DATA_HOME/hephaestus/assets` elsewhere), with `<hash>.wav|.nam` and an `index.json` of metadata (original name, type, duration, channels, sample rate, NAM metadata).
- Protocol: `asset.list` and `asset.import` (file in base64, size limits and validation before writing to disk), plus the `assets` message when the store changes. CLI: `dsp-cli asset import|list`.

### Content

No third-party captures included in the product (licensing). The "factory" IRs are generated from the engine's filter-based cabinets; NAM models are imported by the user (e.g. TONE3000). Tests use NeuralAmpModelerCore's example models (MIT).

## Rejected alternatives

- **File path in the preset:** not portable across machines or to the hardware; it breaks when a file is moved.
- **Loading on the audio thread or lazily on the first `process()`:** allocates and blocks in the callback.
- **FFTConvolver as the production convolver:** ADR-0001 keeps it only as a reference in tests; the same FFT (PFFFT) on Mac and Linux gives identical goldens.

## Consequences

- `NodeSpec` and `NodeDescriptor` gain assets; the catalog and the graph format grow in a compatible way (a graph without assets stays valid).
- Node factories can receive assets; the existing ones stay unchanged.
- The CPU cost of NAM must be measured on the hardware (A2-Lite is the variant planned for the Pi 5).
