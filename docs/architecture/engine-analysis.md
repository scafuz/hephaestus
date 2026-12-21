# Hephaestus — Analisi dell'engine DSP

**Versione:** 0.1 — 21 dicembre 2026
**Fonte:** `specificheProgetto.md` v1.1 (§3–§8)
**Scopo:** definire un unico engine DSP che giri, senza fork, in tre host:

1. **Plugin** CLAP / VST3 / AUv2 per DAW su macOS (e in seguito Windows/Linux)
2. **App macOS** standalone (Apple Silicon, CoreAudio, fino a 8×8)
3. **Hardware**: daemon headless `dspd` su Linux ARM64 (Raspberry Pi 5 → Radxa CM5, ALSA `hw:`)

Il plugin e l'app sono il veicolo di sviluppo e ascolto; l'hardware resta il prodotto. L'interfaccia (Claude Design) si appoggia allo stesso protocollo di controllo in tutti e tre i casi.

---

## 1. Cosa chiede la specifica all'engine

| Area | Requisito chiave | Fonte |
|---|---|---|
| Formato interno | `float32` planare, 0 dBFS = 1.0, `double` per coefficienti/accumuli | §3.1, §3.2 |
| Real-time | Niente malloc/lock/I/O/log nel callback; snapshot immutabili via atomic pointer, reclamation differita | §3.3 |
| Grafo | DAG compilato, nodi 1/2/N canali, split/merge/mix, compensazione latenza, feedback solo in nodi dedicati, loop esterni come boundary temporale | §4 |
| Parametri | Registry generico: ID istanza e ID parametro stabili, tipo, range, unità, smoothing; tutto automatizzabile via MIDI | §7.2 |
| Effetti | Catalogo P0→P3 (utility, filtri, dinamica, drive con OS, amp, IR, modulazioni, delay, reverb, pitch, synth, looper) | §5 |
| Neurale | NeuralAmpModelerCore, istanze mono indipendenti, rate nativo 48 kHz | §5.1 |
| Convoluzione | Head diretta a bassa latenza + tail FFT partizionata, 1k–8k (fino a 2 s room) | §5.2 |
| Budget | 32 frame @ 48 kHz = 666,7 µs; P99.9 ≤ 70 % | §6.2 |
| Portabilità | Codice DSP unico per macOS e Linux ARM64, backend separati, niente `-ffast-math` globale | SYS-05, §3.1 |
| Test | Unit DSP, golden offline, integrazione, RT, ascolto | §8 |

### 1.1 Cosa cambia con l'obiettivo plugin/app

La specifica considera AU/VST3 "eventuali wrapper in futuro" (§2.2). Promuoverli a obiettivo primario richiede questi vincoli aggiuntivi sul core; nessuno contraddice la specifica:

| Vincolo | Hardware | Plugin DAW | Conseguenza sul core |
|---|---|---|---|
| Sample rate | 48 kHz fisso | 44,1–192 kHz scelti dall'host | Ogni nodo deve funzionare a qualunque SR; `prepare()` ricalcola tutto |
| Block size | 32 fisso (16/64) | Variabile, anche 1 campione o > 4096 | Già richiesto da §3.2 ("quantum variabile fino a max"): suddividere internamente in sotto-blocchi ≤ `maxBlock` |
| Thread audio | Nostro (SCHED_FIFO) | Dell'host | L'engine non crea mai il proprio thread audio: è una funzione `process()` chiamata da fuori |
| Istanze | Una | N nello stesso processo | Vietato qualunque stato globale/statico mutabile (tabelle const ammesse) |
| I/O | 8×8 + 8×8 USB | Stereo, sidechain, multi-out opzionale | Il grafo vede "porte" astratte; l'host decide quante e come mapparle |
| Automazione | MIDI CC | Parametri host, set *fisso* | Grafo dinamico ↔ lista parametri statica: serve uno strato di *slot* (§4.4) |
| Stato | Preset JSON su disco | Blob opaco salvato nel progetto DAW | Lo stato plugin *è* il preset JSON + manifest degli asset |
| Latenza | Misurata, documentata | Riportata all'host per la PDC | `latencySamples()` per nodo, aggregato sul cammino critico, notificato all'host al cambio |
| Render offline | Non esiste | Bounce più veloce del tempo reale | Nessuna dipendenza dal tempo reale nel DSP; asset caricati in modo sincrono se l'host è offline |

**NAM e sample rate**: i modelli sono addestrati a 48 kHz. Sull'hardware non è un problema. Nel plugin a 44,1/96 kHz il nodo NAM incapsula un ricampionatore polifase interno (48 kHz ↔ SR host) con latenza dichiarata, come prevede §5.1 ("adapter SRC di qualità con latenza nota"). Le IR si ricampionano una volta, al caricamento, fuori dal thread audio.

---

## 2. Linguaggio: C++20

**Decisione:** C++20 per tutto il core e gli adapter. Dettagli in [ADR-0001](../adr/0001-stack-linguaggio-librerie.md).

| Opzione | Pro | Contro | Esito |
|---|---|---|---|
| **C++20** | Standard de facto per audio; NeuralAmpModelerCore, Eigen, CLAP, VST3, AU, ALSA, CoreAudio sono tutti C/C++; ottimo supporto NEON con Clang/GCC; già scelto dalla specifica | Sicurezza della memoria affidata a disciplina e sanitizer | **Scelto** |
| Rust (nih-plug) | Sicurezza, ottimo tooling, nih-plug ISC | NAM è C++ (i port Rust non sono di riferimento); FFI su Eigen; meno esempi DSP; contraddice la specifica | Scartato |
| Faust | DSP molto rapido da prototipare, genera C++ | Linguaggio aggiuntivo, controllo fine di stato/latenza/allocazioni più difficile | Ammesso **solo** come strumento di prototipazione o reference offline, non nel core |
| C99 puro | Massima portabilità (anche MCU) | Nessun MCU nel percorso; costo di sviluppo molto più alto | Scartato |

Regole di linguaggio nel core DSP:

- C++20 senza eccezioni né RTTI nel cammino audio (`noexcept` su `process`/`reset`); le eccezioni restano ammesse nel control plane.
- Nessuna allocazione dopo `prepare()`; `std::pmr` o pool proprio per i buffer.
- Nessun `virtual` per campione: dispatch virtuale una volta per blocco e per nodo.
- `float` per il segnale, `double` per coefficienti, fasi degli LFO e accumulatori lunghi.
- FTZ/DAZ impostati all'ingresso di ogni `process()` (ARM: `FPCR.FZ`; x86: MXCSR) e ripristinati all'uscita: nel plugin il thread appartiene all'host.
- Niente `-ffast-math`. `-O3`, `-mcpu=apple-m1` / `-mcpu=cortex-a76` per i target, con build di riferimento generica per i test golden.

---

## 3. Librerie (tutte open source, licenze permissive)

Criterio: nel **core** solo licenze permissive (MIT/BSD/ISC/zlib/Apache/MPL-2.0 file-level), così la licenza del prodotto resta una scelta libera. Niente GPL/AGPL/LGPL nel core.

### 3.1 Core DSP (portato sull'hardware)

| Ruolo | Libreria | Licenza | Note |
|---|---|---|---|
| Amp neurale | [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore) ≥ 0.5.4 | MIT | Supporta A1 e **A2** (vedi §3.4) |
| Algebra lineare (per NAM) | Eigen 3.4 | MPL-2.0 | Dipendenza di NAM; NEON nativo |
| FFT | [PFFFT](https://github.com/marton78/pffft) (fork marton78) | BSD-like | NEON + SSE, float e double; **stessa FFT su Mac e Linux** → golden identici (§3.1 chiede equivalenza) |
| Oversampling | [HIIR](http://ldesoras.free.fr/prod.html#src_hiir) (Laurent de Soras) | WTFPL | Half-band IIR polifase con NEON, ideale per drive 2×/4×/8× a bassa latenza; FIR lineari propri dove serve fase lineare |
| SRC (IR al caricamento, NAM nel plugin) | [r8brain-free-src](https://github.com/avaneev/r8brain-free-src) | MIT | Alta qualità offline; per il ricampionamento real-time dentro NAM, polifase proprio a latenza fissa |
| Code lock-free | [readerwriterqueue](https://github.com/cameron314/readerwriterqueue) (SPSC) + SPSC propria | BSD-2 | Comandi parametri UI → audio, telemetria audio → UI |
| Convoluzione | Implementazione propria (head diretta + partizioni uniformi/non uniformi) | — | [FFTConvolver](https://github.com/HiFi-LoFi/FFTConvolver) (MIT) usato **solo come reference nei test** |
| SIMD esplicito | Nessuna all'inizio; [Highway](https://github.com/google/highway) se il profiling lo giustifica | Apache-2.0 | Prima kernel scalari + autovettorizzazione, come chiede §3.1 |

Tutto il DSP vero (filtri, dinamica, drive, modulazioni, delay, reverb, pitch) è **implementazione originale** (§0, §5).

### 3.2 Control plane, asset, test (portati sull'hardware, fuori dal thread audio)

| Ruolo | Libreria | Licenza |
|---|---|---|
| JSON (preset, mapping, protocollo) | [nlohmann/json](https://github.com/nlohmann/json) | MIT |
| WAV I/O | [dr_wav](https://github.com/mackron/dr_libs) | Public domain / MIT-0 |
| Unit test | [GoogleTest](https://github.com/google/googletest) | BSD-3 |
| Micro-benchmark | [nanobench](https://github.com/martinus/nanobench) | MIT |
| Analisi offline | Python NumPy/SciPy (tool, non distribuiti) | BSD |
| HTTP + WebSocket (`dspd`) | [cpp-httplib](https://github.com/yhirose/cpp-httplib) + [IXWebSocket](https://github.com/machinezone/IXWebSocket), oppure [uWebSockets](https://github.com/uNetworking/uWebSockets) | MIT / BSD-3 / Apache-2.0 — da scegliere in F2 |

### 3.3 Host (non portati sull'hardware)

| Ruolo | Libreria | Licenza | Note |
|---|---|---|---|
| Formato plugin nativo | [CLAP](https://github.com/free-audio/clap) + [clap-helpers](https://github.com/free-audio/clap-helpers) | MIT | Supporta automazione per singola nota, thread pool, cambi di latenza e riscansione parametri: tutto utile per un grafo dinamico |
| VST3 / AUv2 da CLAP | [clap-wrapper](https://github.com/free-audio/clap-wrapper) | MIT | Un solo codice plugin → CLAP + VST3 + AUv2 |
| VST3 SDK | [vst3sdk](https://github.com/steinbergmedia/vst3sdk) ≥ 3.8 | **MIT** (dalla 3.8, ottobre 2025) | Nessun vincolo GPL |
| AU SDK | [AudioUnitSDK](https://github.com/apple/AudioUnitSDK) | Apache-2.0 | Usato da clap-wrapper |
| UI web nel plugin/app | [choc](https://github.com/Tracktion/choc) `choc::ui::WebView` | ISC | WKWebView su macOS, WebView2/WebKitGTK altrove; bridge JS ↔ C++ |
| Audio/MIDI app standalone | CoreAudio HAL + CoreMIDI (backend proprio, come da §2.2) | Apple SDK | Per il dev rapido: [RtAudio](https://github.com/thestk/rtaudio)/[RtMidi](https://github.com/thestk/rtmidi) (MIT-like) |

**Framework scartati:**

- **JUCE 8**: AGPLv3 o licenza commerciale. Il copyleft forte si estenderebbe al prodotto; inoltre JUCE tenderebbe a entrare nel core (tipi audio, thread, file), cosa che la specifica vieta. Scartato.
- **iPlug2** (zlib): valido, ha anche UI WebView, ma porta con sé un proprio modello di grafica/parametri; con CLAP + clap-wrapper otteniamo gli stessi formati con meno codice di framework. Resta come piano B.
- **DPF** (ISC): ottimo su Linux/LV2, AU meno maturo. Non serve: sull'hardware non ospitiamo plugin.

### 3.4 NAM / "NAM2" → architettura A2

Il "NAM2" della specifica (§5.1) corrisponde con ogni probabilità all'**architettura A2**, diventata lo standard NAM il 2 giugno 2026. NeuralAmpModelerCore la supporta dalla v0.5.3 (v0.5.4 al 24 giugno 2026). A1 (Standard/Lite/Feather/Nano) resta compatibile. **A2-Lite** è la variante pensata per l'hardware, e secondo le fonti A2-Full costa il 30–40 % di CPU in meno di A1 Standard: va **misurato** sul Pi 5 (profilo B2/B4).
Azione: fissare la release di NAMCore, raccogliere fixture A1/A2 con licenza adatta e costruire la matrice di compatibilità prevista da §5.1 prima di dichiarare il supporto.

---

## 4. Architettura dell'engine

### 4.1 Strati

```text
┌──────────────────────────────────────────────────────────────────────────┐
│ HOST ADAPTER (uno per host, sottile)                                     │
│  plugin/clap  ·  apps/mac-standalone (CoreAudio)  ·  apps/dspd (ALSA)    │
│  apps/dsp-cli (offline render/bench)                                     │
├──────────────────────────────────────────────────────────────────────────┤
│ CONTROL PLANE  (thread non-RT)                                           │
│  Protocol (JSON-RPC v1) · PresetStore · AssetManager (NAM/IR/WAV)        │
│  MidiMapper · GraphCompiler · Admission/preflight · Telemetry aggregator │
├──────────────── handoff: atomic snapshot + SPSC queue ───────────────────┤
│ RT ENGINE  (thread audio dell'host, nessuna allocazione)                 │
│  Engine::process(ProcessContext, ports)                                  │
│   → CompiledGraph (schedule lineare) → Node::process (per blocco)        │
│   → ParamSmoother · Crossfader (preset/scene) · Meters (lock-free)       │
├──────────────────────────────────────────────────────────────────────────┤
│ DSP KERNELS  (header-only, nessuna dipendenza dall'engine)               │
│  biquad/TPT SVF · envelope · waveshaper · oversampler · delay line       │
│  interpolatori · LFO · FDN · partitioned convolver · YIN · NAM wrapper   │
└──────────────────────────────────────────────────────────────────────────┘
```

Regole di dipendenza, verificate in CMake con target separati:

- `hep_dsp` (kernel): dipende solo da STL, PFFFT, HIIR. Nessun I/O.
- `hep_engine` (nodi, grafo, parametri, RT): dipende da `hep_dsp`, NAMCore, Eigen.
- `hep_control` (preset, asset, protocollo, MIDI): dipende da `hep_engine`, nlohmann/json, dr_wav, r8brain.
- Host adapter: dipendono da `hep_control`. **Il core non conosce mai CLAP, VST3, CoreAudio o ALSA.**

### 4.2 API dei nodi (evoluzione di §3.2)

```cpp
namespace hep {

struct PrepareSpec {
    double   sampleRate;      // qualsiasi: 44.1k … 192k
    uint32_t maxBlockFrames;  // limite per la preallocazione
    uint32_t numInputs, numOutputs;
};

struct ProcessContext {
    uint32_t          frames;       // ≤ maxBlockFrames
    const EventList*  events;       // param/MIDI timestamped, ordinati per offset
    const Transport*  transport;    // tempo, posizione, play (host o interno)
    bool              offline;      // render non real-time
};

struct AudioBus { float* const* ch; uint32_t numCh; };

class Node {
public:
    virtual ~Node() = default;
    virtual const NodeDescriptor& descriptor() const noexcept = 0; // tipo, porte, parametri
    virtual void prepare(const PrepareSpec&) = 0;                 // NON RT: alloca
    virtual void reset() noexcept = 0;                            // RT-safe: azzera lo stato
    virtual void setParam(ParamId, float plainValue) noexcept = 0;// RT: solo target, lo smoothing è interno
    virtual void process(const ProcessContext&, AudioBus in, AudioBus out) noexcept = 0;
    virtual uint32_t latencySamples() const noexcept = 0;
    virtual uint32_t tailSamples() const noexcept { return 0; }
};

} // namespace hep
```

`NodeDescriptor` è statico e dichiarativo (ID tipo stabile, porte, lista `ParamDescriptor` con id/nome/unità/range/default/tipo/curva/smoothing/automatizzabile). Da qui derivano automaticamente il registry MIDI, gli slot host, lo schema JSON e l'inspector UI. Nessun parametro va "cablato" a mano in un host.

### 4.3 Grafo e handoff RT

1. La UI (o il MIDI, o lo stato host) modifica un **GraphDocument** (JSON) nel control plane.
2. `GraphCompiler` valida (tipi delle porte, cicli, canali), ordina topologicamente, assegna i buffer (riuso con *liveness analysis*), calcola la compensazione di latenza per ramo e chiama `prepare()` sui nodi nuovi. Tutto fuori dal thread RT.
3. Il risultato è un `CompiledGraph` immutabile, pubblicato con `std::atomic<CompiledGraph*>`.
4. Il thread audio scambia il puntatore all'inizio del blocco; se la topologia cambia, il vecchio e il nuovo grafo girano in **crossfade** per N ms (B7), entro il budget.
5. Il vecchio grafo torna al control plane tramite una coda di restituzione e viene distrutto lì, mai nel callback.

Le modifiche ai soli parametri non ricompilano il grafo: passano su una coda SPSC `(nodeIndex, paramId, value, sampleOffset)`.

### 4.4 Parametri host con grafo dinamico

Un plugin DAW deve dichiarare un insieme di parametri stabile, mentre il nostro grafo cambia. Soluzione a due livelli:

- **Slot fissi** (es. 64 "Macro" + bypass globale + input/output gain): parametri host sempre presenti, assegnabili a uno o più parametri di nodo (con min/max/curva, come il mapping MIDI di §7.2). L'automazione DAW salvata resta valida anche quando cambia il preset.
- **CLAP**: `clap_host_params::rescan` permette inoltre di esporre i parametri reali dei nodi; VST3/AU tramite clap-wrapper ricevono solo gli slot, per non rompere l'automazione nei sequencer che non gestiscono il rescan.

Il mapping MIDI dell'hardware e gli slot del plugin sono lo **stesso** meccanismo (`ControlMapping`), con sorgenti diverse (CC, parametro host, expression).

### 4.5 Porte I/O per host

| Host | Porte esposte al grafo |
|---|---|
| Plugin "Amp/FX" | 1 bus stereo IN (mono accettato), 1 stereo OUT, sidechain opzionale |
| Plugin "Multi-out" (fase 2) | Fino a 8 IN / 8 OUT per reamp e 4CM con loop esterni via DAW |
| App macOS | Canali del device CoreAudio scelto, fino a 8×8 (§2.2) |
| `dspd` hardware | 8 analogici IN/OUT + 8 USB IN/OUT (§6.3) = 16×16 porte |

Il grafo vede solo `PortId`. Il routing "canale fisico → porta" è configurazione del device (`configs/devices/*.json`), non logica DSP.

### 4.6 Asset (NAM, IR)

- Caricamento, validazione (shape/architettura/dimensioni prima di allocare), ricampionamento IR e warm-up NAM in **worker thread** (nel plugin: `clap_host_thread_pool` se disponibile, altrimenti thread proprio).
- Content-addressed: chiave SHA-256 → il preset referenzia l'hash, così lo stato plugin resta portabile tra macchine e verso l'hardware (export preset + manifest, §4).
- Render offline: se l'host è in modalità offline, il caricamento può bloccare fino al completamento (nessun glitch da evitare).

### 4.7 Telemetria

Meter peak/RMS, clip counter, tempo di `process()` per nodo (opzionale, campionato), xrun: scritti in strutture lock-free a singolo scrittore, letti dal control plane a 10–30 Hz (§7) e inoltrati alla UI.

---

## 5. Interfaccia: un solo protocollo, un'unica UI web

Per Claude Design questo è il punto chiave: **la UI è un'applicazione web (HTML/CSS/JS) che parla un protocollo JSON versionato**. Cambia solo il trasporto:

| Host | Dove gira la UI | Trasporto |
|---|---|---|
| Plugin VST3/AU/CLAP | `choc::ui::WebView` nella finestra dell'editor | Bridge JS ↔ C++ (`window.hep.send()` / callback) |
| App macOS | WebView nella finestra dell'app | Stesso bridge |
| Hardware | Browser su Mac/telefono in LAN | WebSocket su `dspd` (opt-in, autenticato, §7) |

Messaggi (bozza, da formalizzare in `docs/architecture/protocol-v1.md`):

- `graph.get` / `graph.apply` (documento grafo completo, validato → errori strutturati)
- `node.catalog` (tutti i `NodeDescriptor`: la UI genera inspector e libreria effetti da qui)
- `param.set` / `param.changed` (con coalescing e rate limit)
- `preset.list|load|save`, `scene.select`
- `asset.list|import` (NAM/IR, con metadati e tag cab-included/preamp/full-rig)
- `midi.mapping.get|set|learn`
- `meters` (stream 10–30 Hz), `engine.status` (CPU, latenza, xrun, SR, block)

Conseguenza: la UI che verrà disegnata con Claude Design è **una sola** per plugin, app e hardware. L'engine non dipende dalla UI: plugin e `dspd` funzionano anche con l'editor chiuso o scollegato.

---

## 6. Portabilità verso l'hardware: cosa garantire fin dal giorno zero

| Rischio | Contromisura nel core |
|---|---|
| Codice che gira bene su M-series ma non sta nei 666 µs del Cortex-A76 | Benchmark per nodo in CI su Linux ARM64 (runner GitHub `ubuntu-24.04-arm`) oltre che su Mac; budget per nodo dichiarato nel descriptor |
| Divergenze numeriche Mac/Linux | Stessa FFT (PFFFT) e stesso codice ovunque; niente Accelerate nel core; golden con tolleranze documentate |
| Dipendenze dal thread audio dell'host | L'engine non crea mai il proprio thread audio; `dspd` crea il thread SCHED_FIFO e chiama lo stesso `Engine::process()` |
| Comportamento dipendente da SR/blocco | Test di ogni nodo a 44,1/48/96 kHz e blocchi 1/16/32/64/128/4096/variabili; continuità tra blocchi |
| Denormali | FTZ/DAZ per chiamata, più test con rumore a −300 dB |
| Allocazioni nascoste | Allocator guard nei test RT (hook su `malloc` attivo durante `process()` in debug) |
| Stato globale | Test con 2 istanze in parallelo nello stesso processo (anche lato plugin) |
| Cross-compilazione | CMake toolchain `linux-arm64` + build nativa su Pi (F0) |

---

## 7. Struttura del repository (aggiornata rispetto a §3.2)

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
ui/                           # app web (output di Claude Design) — servita da WebView e da dspd
configs/{devices,presets,benchmarks}/
tests/{unit,golden,integration,rt,performance,hardware}/
tools/{analysis,benchmark,measure,build-image}/
third_party/                  # CPM/FetchContent con versioni e hash fissati
```

---

## 8. Roadmap engine-first (allineata a F0–F2)

| Milestone | Contenuto | Uscita verificabile |
|---|---|---|
| **E0 — Skeleton** | CMake presets mac/linux arm64, `hep_dsp`/`hep_engine`, `Node`/`Graph`/`CompiledGraph`, offline backend, WAV I/O, gain/router/meter, GoogleTest, CI Mac + Linux ARM64 | `dsp-cli render` bit-exact su passthrough; test di determinismo |
| **E1 — Plugin shell** | CLAP + clap-wrapper (CLAP/VST3/AUv2), slot macro, stato = preset JSON, latenza all'host, WebView con UI placeholder e protocollo v1 minimo | Plugin caricabile in Logic/Reaper/Ableton, validato con `clap-validator`, `pluginval`, `auval` |
| **E2 — P0** | Utility, biquad/SVF, EQ parametrico, gate, compressore, tuner | Unit test di risposta (< 0,1 dB), curva statica, ±1 cent |
| **E3 — Suono** | Drive con OS 2×/4×/8×, NAM (A1+A2) con SRC interno, IR head+tail partizionata | Equivalenza NAM con reference, IR vs FIR diretta, alias energy misurata |
| **E4 — Spazio** | Chorus/flanger/phaser/tremolo, delay (digital/tape/ping-pong), reverb FDN | Test impulse/RT60/stabilità; preset B1 completo nel plugin |
| **E5 — App + HW** | App macOS CoreAudio 8×8; `dspd` ALSA su Pi 5 con lo stesso engine; benchmark B0/B1 | Report CPU per nodo Mac vs Pi, primi dati RTL |

La UI con Claude Design può partire subito dopo E1: da lì esistono il protocollo, il catalogo nodi e una WebView in cui caricarla.

---

## 9. Decisioni da chiudere

1. **Licenza del progetto**: con dipendenze tutte permissive, sia MIT/Apache (massima libertà) sia GPLv3 (copyleft sul prodotto) sono possibili. Da decidere prima del primo commit pubblico.
2. **Formati plugin**: CLAP + VST3 + AUv2 su macOS come baseline. Servono anche AUv3 (iPad, Logic sandbox) o LV2 (Linux/MOD)?
3. **Varianti plugin**: un solo plugin "rig completo" o anche plugin singoli (es. solo NAM+IR, solo reverb) costruiti dallo stesso engine?
4. **Fixture NAM**: modelli A1/A2 con licenza per i test e per i preset factory.
5. **Distribuzione macOS**: firma e notarizzazione richiedono un Apple Developer ID (a pagamento): servono per distribuire plugin e app fuori dalla propria macchina.
