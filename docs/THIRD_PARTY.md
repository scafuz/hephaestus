# Third-party dependencies

License register (spec §3.1). Versions and SHA-256 hashes are pinned in `cmake/Dependencies.cmake`: update the two files together.

| Library | Version | License | Use | Distributed in the product |
|---|---|---|---|---|
| [nlohmann/json](https://github.com/nlohmann/json) | 3.12.0 | MIT | Control plane: graphs, catalog, protocol | Yes |
| [dr_wav](https://github.com/mackron/dr_libs) | commit `dfbebc3` | Public domain / MIT-0 | Offline WAV I/O and IR assets | Yes |
| [PFFFT](https://github.com/marton78/pffft) (marton78 fork) | 1.3.2, commit `74d3570` | BSD-like (FFTPACK) | FFT for the partitioned convolver (`hep_dsp`), float only; compiled as `hep_pffft` with its own flags | Yes |
| [IXWebSocket](https://github.com/machinezone/IXWebSocket) | 13.0.0 | BSD-3-Clause | WebSocket transport for the UI protocol (loopback only, without TLS or zlib) | Yes (app, dspd) |
| [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore) | 0.6.2 | MIT | NAM A1/A2 inference (`hep_nam_core`, wrapped by `hep::dsp::NamProcessor`), float samples (`NAM_SAMPLE_FLOAT`) | Yes |
| [Eigen](https://gitlab.com/libeigen/eigen) | 5.0.1 | MPL-2.0 (`EIGEN_MPL2_ONLY`) | Linear algebra for NeuralAmpModelerCore (the version NAM 0.6.2 pins as a submodule) | Yes |
| [choc](https://github.com/Tracktion/choc) | commit `80dac82` | ISC | Native window and WebView of the desktop apps and of the plugin window, header-only. On Windows its WebView2 loader embeds Microsoft code under its own permissive license | Yes (desktop apps, plugin) |
| [Steinberg ASIO SDK](https://www.steinberg.net/developers/) | 2.3.5 | Steinberg ASIO license (proprietary; the GPL-3 option is not used) | ASIO backend on Windows (`HEP_ASIO`); downloaded at configure time, never committed. A distributed build needs Steinberg's countersigned license agreement. "ASIO is a registered trademark of Steinberg Media Technologies GmbH" | Yes (Windows, compiled in) |
| [clap-wrapper](https://github.com/free-audio/clap-wrapper) | 0.18.0 | MIT | The plugin as VST3 and AUv2 from the CLAP code (`plugin/`); includes [fmt](https://github.com/fmtlib/fmt) (MIT) | Yes (plugin) |
| [CLAP](https://github.com/free-audio/clap) | 1.2.10 (pinned by clap-wrapper) | MIT | Plugin API, headers only | Yes (plugin) |
| [VST3 SDK](https://github.com/steinbergmedia/vst3sdk) | 3.8.0 build 66 (pinned by clap-wrapper) | MIT | The VST3 wrapper | Yes (plugin, VST3) |
| [AudioUnitSDK](https://github.com/apple/AudioUnitSDK) | 1.1.0 (pinned by clap-wrapper) | Apache-2.0 | The AUv2 wrapper (macOS) | Yes (plugin, AU) |
| [clap-validator](https://github.com/free-audio/clap-validator), [pluginval](https://github.com/Tracktion/pluginval) | 0.4.1, 1.0.4 | MIT, GPL-3.0 | Validating the plugin by hand; downloaded by the developer, never built in or distributed | No |
| [GoogleTest](https://github.com/google/googletest) | 1.18.0 | BSD-3-Clause | Unit tests | No |

Planned by [ADR-0001](adr/0001-language-and-libraries.md) and not yet integrated: HIIR (WTFPL), r8brain-free-src (MIT), clap-helpers (MIT).

clap-wrapper downloads CLAP, the VST3 SDK and the AudioUnitSDK with git at configure time (`CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES`), at the tags its own pinned release names; clap-wrapper itself is pinned by hash.

GPL, AGPL and LGPL licenses are forbidden in the core.

The NeuralAmpModelerCore example models (MIT) in `tests/fixtures/nam/` are used only by the tests and are not distributed in the product. Real-time resampling inside NAM uses our own fixed-latency polyphase resampler (`hep/dsp/fixed_latency_resampler.hpp`), not r8brain.
