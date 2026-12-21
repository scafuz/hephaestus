# Dipendenze di terze parti

Registro licenze (spec §3.1). Versioni e SHA-256 sono fissati in `cmake/Dependencies.cmake`: aggiornare i due file insieme.

| Libreria | Versione | Licenza | Uso | Distribuita nel prodotto |
|---|---|---|---|---|
| [nlohmann/json](https://github.com/nlohmann/json) | 3.12.0 | MIT | Control plane: grafi, catalogo, protocollo | Sì |
| [dr_wav](https://github.com/mackron/dr_libs) | commit `dfbebc3` | Public domain / MIT-0 | I/O WAV offline e asset IR | Sì |
| [PFFFT](https://github.com/marton78/pffft) (fork marton78) | 1.3.2, commit `74d3570` | BSD-like (FFTPACK) | FFT del convolutore partizionato (`hep_dsp`), solo float; compilata come `hep_pffft` con i suoi flag | Sì |
| [IXWebSocket](https://github.com/machinezone/IXWebSocket) | 13.0.0 | BSD-3-Clause | Trasporto WebSocket del protocollo UI (solo loopback, senza TLS né zlib) | Sì (app, dspd) |
| [GoogleTest](https://github.com/google/googletest) | 1.18.0 | BSD-3-Clause | Unit test | No |

Previste dall'[ADR-0001](adr/0001-stack-linguaggio-librerie.md) e non ancora integrate: NeuralAmpModelerCore (MIT), Eigen (MPL-2.0), HIIR (WTFPL), r8brain-free-src (MIT), CLAP / clap-helpers / clap-wrapper (MIT), VST3 SDK ≥ 3.8 (MIT), AudioUnitSDK (Apache-2.0), choc (ISC).

Nel core sono vietate licenze GPL, AGPL e LGPL.
