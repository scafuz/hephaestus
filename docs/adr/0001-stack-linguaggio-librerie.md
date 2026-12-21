# ADR-0001 — Linguaggio, framework plugin e librerie del core

- **Stato:** Proposta (da ratificare)
- **Data:** 2026-12-21
- **Requisiti:** SYS-05, SYS-07, SYS-10; spec §2.2, §3.1, §5.1
- **Analisi completa:** [engine-analysis.md](../architecture/engine-analysis.md)

## Contesto

Un solo engine DSP deve girare come plugin CLAP/VST3/AU, come app macOS standalone e come daemon headless su Linux ARM64 (Pi 5 → Radxa CM5), senza fork degli algoritmi. Tutto open source, e il core deve restare portabile sull'hardware.

## Decisione

1. **Linguaggio:** C++20, CMake + Ninja, Apple Clang / GCC-Clang ARM64.
2. **Core indipendente da qualsiasi framework:** librerie `hep_dsp` → `hep_engine` → `hep_control`; nessuna dipendenza da CLAP, VST3, CoreAudio, ALSA o UI.
3. **Plugin:** CLAP nativo (clap + clap-helpers, MIT) e VST3/AUv2 tramite clap-wrapper (MIT). VST3 SDK ≥ 3.8 (MIT), AudioUnitSDK (Apache-2.0).
4. **UI:** applicazione web unica. Nel plugin e nell'app gira in `choc::ui::WebView` (ISC); sull'hardware è servita da `dspd` via HTTP/WebSocket. Il protocollo JSON v1 è lo stesso ovunque.
5. **Librerie del core:** NeuralAmpModelerCore (MIT, ≥ 0.5.4 per A1+A2), Eigen (MPL-2.0), PFFFT (BSD-like), HIIR (WTFPL), r8brain-free-src (MIT), readerwriterqueue (BSD-2), nlohmann/json (MIT), dr_wav (PD/MIT-0).
6. **Test:** GoogleTest (BSD-3), nanobench (MIT), Python NumPy/SciPy per l'analisi; FFTConvolver (MIT) solo come reference nei test.
7. **Licenze ammesse nel core:** MIT, BSD, ISC, zlib, Apache-2.0, BSL-1.0, MPL-2.0 (file-level), public domain. **Escluse:** GPL, AGPL, LGPL.

## Alternative scartate

- **JUCE 8:** AGPLv3/commerciale. Il copyleft si estenderebbe al prodotto e il framework tenderebbe a entrare nel core.
- **Rust + nih-plug:** NAM di riferimento è C++, e la scelta contraddice la specifica.
- **iPlug2:** valido (zlib), tenuto come piano B; CLAP + clap-wrapper richiede meno codice di framework.
- **Accelerate/vDSP nel core:** causerebbe divergenze numeriche Mac/Linux. Ammesso solo dietro un adapter, e solo se il profiling lo giustifica.

## Conseguenze

- Il plugin è un adapter sottile: lo stato è il preset JSON, la latenza viene dal grafo, i parametri host sono slot macro mappati con lo stesso meccanismo del MIDI.
- Ogni nodo deve funzionare a qualsiasi sample rate e block size (vincolo del plugin che aiuta anche i test sull'hardware).
- La CI deve compilare e testare su macOS arm64 **e** Linux arm64 fin da E0.
- Le versioni delle dipendenze vanno fissate (commit + hash), con registro licenze e SBOM.
