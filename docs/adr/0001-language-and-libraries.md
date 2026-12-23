# ADR-0001 — Language, plugin framework and core libraries

- **Status:** Proposed (to be ratified)
- **Date:** 2026-12-21
- **Requirements:** SYS-05, SYS-07, SYS-10; spec §2.2, §3.1, §5.1
- **Full analysis:** [engine-analysis.md](../architecture/engine-analysis.md)

## Context

A single DSP engine must run as a CLAP/VST3/AU plugin, as a standalone macOS app and as a headless daemon on Linux ARM64 (Pi 5 → Radxa CM5), without forking the algorithms. Everything open source, and the core must stay portable to the hardware.

## Decision

1. **Language:** C++20, CMake + Ninja, Apple Clang / GCC-Clang ARM64.
2. **Core independent of any framework:** libraries `hep_dsp` → `hep_engine` → `hep_control`; no dependency on CLAP, VST3, CoreAudio, ALSA or the UI.
3. **Plugin:** native CLAP (clap + clap-helpers, MIT) and VST3/AUv2 via clap-wrapper (MIT). VST3 SDK ≥ 3.8 (MIT), AudioUnitSDK (Apache-2.0).
4. **UI:** a single web application. In the plugin and the app it runs in `choc::ui::WebView` (ISC); on the hardware it is served by `dspd` over HTTP/WebSocket. The JSON protocol v1 is the same everywhere.
5. **Core libraries:** NeuralAmpModelerCore (MIT, ≥ 0.5.4 for A1+A2), Eigen (MPL-2.0), PFFFT (BSD-like), HIIR (WTFPL), r8brain-free-src (MIT), readerwriterqueue (BSD-2), nlohmann/json (MIT), dr_wav (PD/MIT-0).
6. **Tests:** GoogleTest (BSD-3), nanobench (MIT), Python NumPy/SciPy for analysis; FFTConvolver (MIT) only as a reference in tests.
7. **Licenses allowed in the core:** MIT, BSD, ISC, zlib, Apache-2.0, BSL-1.0, MPL-2.0 (file-level), public domain. **Excluded:** GPL, AGPL, LGPL.

## Rejected alternatives

- **JUCE 8:** AGPLv3/commercial. The copyleft would extend to the product and the framework would tend to creep into the core.
- **Rust + nih-plug:** the reference NAM is C++, and the choice contradicts the specification.
- **iPlug2:** viable (zlib), kept as plan B; CLAP + clap-wrapper requires less framework code.
- **Accelerate/vDSP in the core:** would cause numerical divergence between Mac and Linux. Allowed only behind an adapter, and only if profiling justifies it.

## Consequences

- The plugin is a thin adapter: the state is the JSON preset, the latency comes from the graph, host parameters are macro slots mapped with the same mechanism as MIDI.
- Every node must work at any sample rate and block size (a plugin constraint that also helps testing on the hardware).
- CI must build and test on macOS arm64 **and** Linux arm64 from E0.
- Dependency versions must be pinned (commit + hash), with a license register and SBOM.
