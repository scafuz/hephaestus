# Multieffetto DSP professionale per chitarra e basso — specifica di progetto

**Versione:** 1.1 — 21 dicembre 2026 (USB Audio 8×8 e MIDI DIN completo)  
**Destinatari:** sviluppatori e agenti di coding (Codex, Claude Code)  
**Stato:** specifica iniziale per sviluppo e validazione; nessuna prestazione real-time o analogica ancora misurata.

## 0. Mandato e modalità di lavoro

Sviluppare da zero un processore audio multieffetto per chitarra e basso, utilizzabile dal vivo, con routing libero, loop analogici, modellazione neurale NAM, convoluzione IR e algoritmi DSP originali di qualità professionale. Non riprodurre interfacce, asset o algoritmi proprietari non autorizzati di prodotti esistenti. Si vuole un apparecchio autonomo, non una DAW o una collezione di plugin dipendente da un computer.

Procedere per incrementi verificabili, in questo ordine:

1. **Raspberry Pi 5 + RASPIAUDIO 8xIN+8xOUT**: prototipo software e verifica del comportamento real-time su hardware ARM reale.
2. **In parallelo, engine nativo macOS Apple Silicon**: stessa libreria DSP, compilata nativamente e utilizzabile su Mac per sviluppo veloce, ascolto, test offline, debug e profiling.
3. **Hardware definitivo**: porting su Radxa CM5 RK3588S2, verifica del bus digitale e progettazione di una sezione ADC/DAC professionale 8×8.
4. **Validazione strumentale**: prove elettriche, audio e temporali con oscilloscopio e analizzatore audio; correzioni e qualificazione di sistema.

Il progetto deve rimanere incrementale: non attendere l'hardware definitivo per implementare gli algoritmi, non cambiare piattaforma software a ogni revisione elettronica. Ogni gate richiede evidenze riproducibili, esiti PASS/FAIL/BLOCKED, hash del codice e configurazione del banco. Non contrassegnare come superati test non eseguiti. Se un target non viene raggiunto, misurare, identificare il collo di bottiglia, proporre alternative e chiedere una decisione prima di ridurre requisiti.

**Legenda:** R = requisito vincolante; T = target progettuale/benchmark proposto da validare; C = candidato/decisione da confermare; V = dato documentale, non misura del dispositivo. Salvo esplicita indicazione, numeri prestazionali e quantità di effetti rappresentano T, non risultati. I target di capacità sono proposte operative di questa specifica e possono essere ratificati dal committente dopo il primo benchmark.

## 1. Requisiti di sistema

| ID | Requisito | Tipo |
|---|---|---|
| SYS-01 | 8 ingressi e 8 uscite analogici indipendenti, simultanei, full duplex | R |
| SYS-02 | 48.000 Hz nativi, almeno 24 bit significativi al confine dei convertitori | R |
| SYS-03 | Mono/stereo liberamente combinabili; split, merge, mix, loop FX, 4 Cable Method (4CM) | R |
| SYS-04 | Motore audio headless, autonomo, avvio senza login e senza connessione di rete | R |
| SYS-05 | Codice DSP condiviso macOS/Linux ARM64, backend audio separati | R |
| SYS-06 | Qualità credibile musicale per chitarra e basso; basso rumore, bassa distorsione indesiderata, latenza stabile | R |
| SYS-07 | Supporto IR cabinet, caricamento modelli NAM, compatibilità NAM2 da verificare con runtime e modelli di riferimento | R |
| SYS-08 | Modelli sintetizzatore e tracking monofonico/polifonico, con latenza esplicitamente misurata e distinta dalla catena principale | T |
| SYS-09 | MIDI 1.0 DIN 5 poli IN, OUT e THRU fisiche; Program Change, Control Change e controllo di tutti i blocchi e relativi parametri automatizzabili; compatibilità FCB1010 | R |
| SYS-10 | Interfaccia di editing utilizzabile da Mac/browser; separazione rigorosa UI/audio | R |
| SYS-11 | Immagini Linux riproducibili a rilascio, aggiornamento applicazione e rollback; non dipendere da distribuzione desktop generica | T |
| SYS-12 | Nessun XRUN o dropout in profilo certificato e stress test di 24 ore | T |
| SYS-13 | Funzionamento a temperatura stabile, senza throttling che comprometta deadline audio | T |
| SYS-14 | Porta USB-C device/peripheral, interfaccia USB Audio Class 2 full duplex 8 IN/8 OUT a 48 kHz, almeno 24 bit significativi, class-compliant | R |
| SYS-15 | Routing indipendente e simultaneo fra ingressi/uscite analogici e USB, direct monitoring, dry/wet recording, reamp e uso come effetto esterno DAW | R |
| SYS-16 | Mapping MIDI PC/CC bidirezionale configurabile, globale/per preset, per qualsiasi istanza di effetto; USB MIDI opzionale in composite gadget | R per DIN e mapping; T per USB MIDI |

### 1.1 Target di latenza

- Dry bypass digitale analog-in → analog-out sulla board definitiva: **<3 ms** (obiettivo, non garanzia); sul prototipo Pi/HAT puntare allo stesso valore, caratterizzare anche fallback a 64 frame, documentare se il risultato eccede 3 ms.
- 4CM con loop analogico esterno a guadagno unitario: **<6 ms** sul sistema definitivo, escluso eventuale ritardo dell'amplificatore/pedale esterno. Misurare separatamente il contributo di ciascuna tratta.
- Catena di effetti low-latency, incluso un NAM e una IR: obiettivo **<5 ms** end-to-end con profilo e modello dichiarati. Gli algoritmi con look-ahead, pitch shift, IR a partizioni o tracking possono introdurre latenza ulteriore; non nasconderla dentro la cifra di bypass.
- Buffer preferito 32 frame, 16 frame sperimentale, 64 frame fallback; caratterizzare 128 come controllo. A 48 kHz: 16=0,333 ms; 32=0,667 ms; 64=1,333 ms; 128=2,667 ms per periodo. La RTL non coincide con la durata di un buffer: comprende conversione, scheduling, periodi effettivi DMA/driver, DSP e eventuali altri stadi.
- Report di latenza: mediana, P95/P99, massimo osservato, distribuzione su almeno 1.000 impulsi, numero XRUN e condizioni di test. Non confondere latenza media con worst-case osservato né con garanzia hard real-time.
- Per pitch/synth: riportare tempo onset→nota corretta, onset→audio, accuratezza, falsi trigger e latenza per registro; nessun vincolo <3 ms per riconoscimento su note gravi o accordi. A titolo di riferimento una corda di basso E1 ha periodo ~24 ms.

### 1.2 Target analogici finali — non applicabili come criteri assoluti alla HAT

Ripresi dallo studio precedente `Validazione_audio_Radxa_CM5_8x8.docx` (rev. 0.1):

| Metrica | Target sistema finale |
|---|---|
| Line IN, dinamica | ≥115 dBA |
| Line OUT, dinamica | ≥118 dBA |
| ADC e DAC, THD+N misurata separatamente | ≤−105 dB (~0,00056%) |
| Risposta in frequenza | 20 Hz–20 kHz ±0,1 dB, da verificare con filtri low-latency |
| Crosstalk | ≤−100 dB, stretch −110 dB |
| Livello linea massimo | +22 dBu target (9,76 Vrms differenziali) |
| Ritardo complessivo conversioni ADC+DAC | <1 ms |
| Ingresso strumento | 2 ingressi Hi-Z nominali 1 MΩ, gain/pad e protezione adeguati |

Definire condizioni di misura (ampiezza, impedenza sorgente/carico, pesatura, banda, gain, frequenza, filtro, temperatura). Il rumore/THD di un ingresso Hi-Z richiede procedura specifica: impedenza elevata e sorgente pickup reale/simulata; non confrontarlo direttamente con un ingresso linea cortocircuitato. Distinguere le specifiche tipiche dei singoli chip dalle prestazioni del dispositivo e dalla somma ADC+DAC. Non imporre +22 dBu ai pin del convertitore.

## 2. Piattaforme e banco di sviluppo

### 2.1 Prototipo Raspberry Pi 5

- Raspberry Pi 5 **4 GB RAM** consigliato; 8 GB se già disponibile. Headless; il limite atteso è CPU/deadline, non RAM, da verificare. ARM Cortex-A76 quad core.
- Alimentatore ufficiale 27 W, raffreddamento attivo, storage affidabile. Inizialmente Raspberry Pi OS Lite 64 bit con kernel/firmware ufficialmente compatibili con HAT; poi kernel a bassa latenza/PREEMPT_RT compatibile, se dimostrabile. Misurare baseline prima di cambiare kernel.
- HAT **RASPIAUDIO 8xIN+8xOUT**, non 8xOUT: 4 jack stereo IN + 4 jack stereo OUT, 8 canali indipendenti attesi; ingresso/uscita linea sbilanciati, non Hi-Z, non preamplificati per microfono, non amplificati per cuffie. Consultare guida ufficiale; la scheda usa le linee audio multicanale Pi 5, non presupporre la stessa topologia TDM della Radxa. Verificare che il driver esponga capture/playback simultanei, clock coerenti e channel mapping; specifica 24/48 richiesta al sistema, non assumere un formato ALSA prima di interrogare hardware.
- Doppio buffer Hi-Z su millefori con OPA2134PA DIP-8: riferimento `Buffer_HiZ_OPA2134_millefori.pdf`. Impedenza 1 MΩ, gain unitario, ingresso condensatore a film 100 nF, alimentazione stabilizzata 12 V oppure prototipo con pila 9 V e VREF 4,5 V; con pila verificare headroom al variare della tensione (OPA2134 non rail-to-rail). Non collegare VREF alla massa esterna. Prima di collegare la HAT verificare DC, swing e livelli; cablaggio schermato, jack TRS→2 mono TS con split esplicito, non cortocircuitare due uscite o confondere TRS stereo con bilanciato. Uscite HAT verso ingressi linea di mixer/interfaccia PC, non direttamente cuffie; phantom disattivata. Verificare gain/pad se send/return di ampli o pedali non compatibili con livello linea.
- HAT è banco funzionale: non usarne il rumore/THD come prova della qualità elettronica definitiva. Prove comparative con la stessa DI reampata e livelli calibrati.

### 2.2 macOS nativo in parallelo

- Apple Silicon ARM64; build Release nativa, niente virtualizzazione/Rosetta nel benchmark di riferimento.
- Backend CoreAudio HAL (AudioDevice/AudioUnit HAL, scelta da validare), enumerazione device, channel map e buffer size, input/output timestamp, notifiche cambi configurazione, sample rate e device unplug. Usare un unico device multicanale full duplex se possibile; strumenti audio integrati o interfaccia USB per ascolto. Su Mac senza 8×8 reale, backend virtuale/offline 8×8 per test di grafo e mapping; non dichiarare verificati 8 canali fisici.
- Se hardware Mac espone rate o quantum diverso, negoziare 48 kHz e buffer compatibile, oppure adapter FIFO/ricampionamento esplicito solo per sviluppo, con latenza/clock contabilizzati. Evitare Aggregate Device con clock indipendenti nel test di riferimento. Misurazioni Mac utili per sviluppo, non predittive della CPU Pi/Radxa.
- UI nativa opzionale successiva; prima app CLI/headless + editor browser comune. AU/VST3 eventuali wrapper in futuro, non requisito del core né obbligo per OS embedded.

### 2.3 Hardware definitivo (soggetto a gate)

- Radxa CM5 **RK3588S2**, 4 Cortex-A76 + 4 Cortex-A55. Verificare SKU/revisioni, non scambiare con RK3582. Core A76 per audio, A55 per UI/servizi/coda di lavoro quando possibile, misurare affinità e IRQ; non inferire un raddoppio di prestazioni perché ha otto core.
- ADC AKM **AK5578EN** 8ch; DAC **4 × AK4493SEQ** stereo. Targa tipica ADC 121 dB / −112 dB THD+N; DAC 123 dB / −115 dB THD+N secondo studio; non risultati della board. Alternativa semplificata AK4458VN (minori dinamica/margine), ES9080Q (da rivalidare); non sostituire senza approvazione.
- Interfaccia proposta TDM256, 8 slot × 32 bit per verso; LRCK 48 kHz, BCLK 12,288 MHz, MCLK 24,576 MHz (512fs). Un clock sincrono condiviso, codec slave con master SoC come baseline, selezione coppie DAC 0/1, 2/3, 4/5, 6/7; board clock esterno opzionale solo con dominio coerente.
- Rischi aperti: framing LRCK/bit alignment, pinmux e remap lane, dominio GPIO 1,8 V su I2S0 SoM vs 3,3 V header I2S1, indirizzi I2C 0x10–0x13 solo quattro per cinque codec (bus ADC separato o strap), aggregazione 4 DAC ASoC, sequence reset/mute, clock jitter/fanout, carrier B2B. Driver CPU `rockchip_i2s_tdm` candidato; `ak5558` da verificare per AK5578; AK4493S richiede verifica/implementazione driver e binding, non assumere `ak4458` compatibile. Nessuna autorizzazione al PCB definitivo fino alla validazione digitale. La HAT Pi non è direttamente trasferibile a Radxa.
- Front-end professionale: 2 ingressi Hi-Z, 6 linea con livelli/gain adattati; driver differenziale ADC, filtro/driver linea DAC, protezioni, mute, possibile analog bypass fail-safe, clock/rail low noise, layout ragionato EMC/ground/chassis; target linea bilanciata dove utile. Progetto elettrico dettagliato in fase dedicata, non copiare il buffer a pila come schema finale.

## 3. Architettura del software

### 3.1 Stack proposto

| Layer | Scelta iniziale |
|---|---|
| Linguaggio core | C++20, CMake + Ninja, compilatori Apple Clang e GCC/Clang ARM64 Linux |
| DSP | Implementazioni originali, kernel scalari di riferimento + ottimizzazioni ARM NEON/Accelerate opzionale dietro adapter; `float32` interno, `double` per calcolo coefficienti/accumuli dove necessario |
| macOS | CoreAudio HAL, CLI/app nativa arm64 |
| Linux | ALSA PCM `hw:` diretto, full duplex; accesso mmap se supportato, fallback read/write esplicito; no PulseAudio/PipeWire/JACK nella baseline di latenza |
| Offline | WAV PCM/float multicanale, input deterministico, render senza device, CLI |
| Control plane | JSON versionato, API locale HTTP + WebSocket per controllo/telemetria oppure IPC locale Unix; validazione fuori RT |
| UI | Editor web leggero, host separato dal processo audio; niente browser sul thread audio |
| Test | CTest + framework unit test (Catch2 o GoogleTest), Python NumPy/SciPy per analisi offline, test C++ di performance in Release |
| Dipendenze | Pin commit/release, lockfile/checksum, registro licenze e SBOM; niente dipendenze internet al boot |

Non introdurre plugin host generico, microservizi, container audio, database remoto o ML framework pesante nel cammino audio. Dipendenze da valutare per prestazioni/licenza: NeuralAmpModelerCore, libreria FFT leggera (pocketfft/PFFFT o equivalente), libsndfile (oppure parser WAV affidabile). Se scelta libreria FFT diversa su Mac/Linux, testare equivalenza numerica e group delay. Mac framework proprietari solo dietro adapter di piattaforma. Nessun `-ffast-math` globale; eventuale uso circoscritto e verificato (NaN, denormal, stabilità).

### 3.2 Struttura repository suggerita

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
third_party/                     # submodule/fetch con versioni fissate
```

Documentare `configure/build/test/run` su entrambe le piattaforme. Implementare API dei nodi stabile prima dei molti effetti. Esempio concettuale (non imporre ABI immutabile nella fase zero):

```cpp
struct ProcessContext { unsigned frames; double sampleRate; /* timeline, events */ };
class Node {
public:
    virtual void prepare(const PrepareSpec&) = 0; // NON RT
    virtual void reset() noexcept = 0;           // contratto RT definito per nodo
    virtual void process(const ProcessContext&, AudioIn, AudioOut) noexcept = 0;
    virtual unsigned latencySamples() const noexcept = 0;
    virtual ~Node() = default;
};
```

Buffer planari preallocati per DSP; conversione da/verso PCM interleaved al bordo; supporto di quantum variabile fino a max configurato senza realloc. `float` normalizzato con 0 dBFS = 1.0, headroom interno floating, somma con gain esplicito; saturazione controllata solo al bordo o nei nodi volutamente non lineari. Dither opzionale TPDF **solo** al confine quando si riducono bit effettivi; mai ripetuto a ogni nodo. Verificare scaling signed S32_LE/S24_LE (allineamento effettivo, ALSA valid bits), segno, 0x7fffff00/0x80000000 a 24 bit left-aligned nel caso previsto, nessun clipping wrap-around.

### 3.3 Real-time design

- Un audio thread proprietario del grafo attivo. Preallocare buffer pool, delay lines, FFT plan, NAM state, code parametri; toccare memoria prima dello start. Nessuna malloc/free, file I/O, printf/logging, mutex bloccante, attesa di rete, caricamento asset o lavoro UI nel callback/process period.
- Configurazione, parsing/import IR/NAM, compilazione grafo e preparazione preset in control/worker thread. Pubblicazione tramite snapshot immutabile/atomic pointer e handoff con reclamation differita fuori RT; non distruggere l'ultimo shared_ptr costoso nel callback. Code bounded SPSC/MPSC appropriate, politica overload documentata; atomiche lock-free da verificare sulla piattaforma.
- Parametri timestamped/sample-accurate quando necessario, smoothing per coefficiente e valore percepito; gain in dB correttamente convertiti, bypass e mute con ramp anti-click, transizioni preset/scene con crossfade preallocato e budget CPU; selezione di qualità prima del cambio, non downgrade silenzioso durante audio live. Asset missing/invalid: errore esplicito, conservare ultimo stato valido.
- Controllo Linux: `SCHED_FIFO` solo con priorità e IRQ ragionate, limiti memlock/RTPRIO, `mlockall`/prefault dove appropriato, governor/thermal, affinità comprovata, niente spin incontrollato. Verificare clock drift e occupazione capture/playback se device distinti. Non disabilitare protezioni termiche. Su xrun contabilizzare, recuperare in maniera bounded, mute/ramp sicuri, esportare causa e timestamp; un xrun recuperato resta fallimento nel test di qualifica.
- Iniziare **single-thread audio**; misurare worker RT su rami indipendenti/NAM multipli solo dopo profiling. Scheduling DAG precompilato, niente thread per singolo effetto, sincronizzazioni bounded; evitare work stealing non deterministico nel callback. Registrare deadline del cammino critico, non solo CPU aggregata; 75% CPU totale può nascondere un core saturo.
- Gestire FTZ/denormals per piattaforma, NaN/Inf (fail safe/mute nodo, contatore), DC offset, feedback limitato e stabilità numerica. Nessun suono incontrollato all'avvio o allo shutdown; default mute finché streaming e preset stabili.

## 4. Grafo e routing audio

8 ingressi/8 uscite sono canali fisici **mono**; coppie stereo sono gruppi logici. Nessun costo significativo imputabile al solo raggruppamento TRS: duplicazione/elaborazione stereo può invece raddoppiare il lavoro di alcuni DSP.

- DAG compilato con nodi 1/2/multichannel, port type e channel map; fan-out a costo contenuto, somme e panning controllati, split e parallel paths, dry/wet, balance stereo, phase invert, mono collapse con legge di somma documentata (niente somma accidentale +6 dB). Supporto send/return mono o stereo, bypass, gain per ramo, mute/solo di debug, meter peak/RMS e clip counters in telemetria decimata.
- Compensazione latenza sui rami paralleli quando richiesta per evitare comb filtering; ritardi interi/frazionari dichiarati, evitare che compensation dei nodi lenti penalizzi catene live indipendenti. Feedback vietato per default; solo nodi specifici con ritardo minimo documentato, gain stabile e protezione. Loop esterno è risorsa fisica e deve essere trattato come boundary temporale, non ciclo arbitrario del DAG.
- Preset richiamabili, scene con variazioni di parametri/bypass/routing; salvataggio atomico, versioning/migrazioni JSON, export preset + manifest asset e checksum. Spillover delay/reverb opzionale con coda preallocata e budget, niente attese di disco durante richiamo. Confronti A/B a volume normalizzato; preset user/factory separati.

### Mappatura fisica di riferimento (configurabile)

| Canale | Ingresso | Uscita |
|---|---|---|
| 1 | Guitar Hi-Z 1 | Main L |
| 2 | Guitar/Bass Hi-Z 2 | Main R |
| 3 | FX Return 1 L | FX Send 1 L |
| 4 | FX Return 1 R | FX Send 1 R |
| 5 | FX Return 2 L | FX Send 2 L |
| 6 | FX Return 2 R | FX Send 2 R |
| 7 | AUX L | AUX L |
| 8 | AUX R | AUX R |

**4CM mono:** Guitar → HI-Z1 → FX pre (compressore/wah/drive) → Send1L → ingresso ampli; FX Send dell'ampli → Return1L → FX post (chorus/delay/reverb) → Main L → FX Return ampli. Verificare livelli, impedenze, masse e ground loop; mai collegare l'uscita potenza/cassa dell'amplificatore direttamente all'ingresso del multieffetto. Gli altri canali restano disponibili a seconda risorse e preset. Prevedere modalità virtual amp (NAM+cab → mixer) senza hardware esterno, bypass IR verso cabinet reale, wet/dry, dual mono (chitarra + basso), due catene stereo, output split palco/FOH con cabinet per il solo FOH. Compensazione RTT loop esterno se richiesto in parallelo; misura e calibrazione separate.

## 5. Catalogo effetti e qualità musicale

Obiettivo: effetti credibili, non semplici demo matematiche. Partire da pochi nodi ben validati; per ognuno definire range, unità, default, smoothing, canali ammessi, costo, latenza dichiarata, tail, risposta ai reset e ai cambi sample rate, protezioni, test di proprietà e ascolto. Evitare nomi e asset di prodotti proprietari salvo riferimenti/compatibilità autorizzati. Elaborare sempre a 48 kHz tranne oversampling locale esplicito, non ricampionare l'intera pipeline per un effetto.

| Famiglia | Effetti desiderati | Parametri/qualità chiave | Priorità |
|---|---|---|---|
| Utility | Gain, mixer, pan, phase, splitter, mono/stereo, send-return, mute, tuner cromatico | Livelli calibrati, tuner stabile, rilevamento clipping | P0 |
| Filtri | HPF/LPF, notch, EQ grafico, EQ parametrico 5–8 bande, shelving, tone-stack passivo modellato, wah (manuale/MIDI, auto/envelope), bass contour | Biquad/TPT stabili, Q, frequenza, drive, anti-zipper; test sweep | P0–P1 |
| Dinamica | Noise gate/expander, compressor (clean, studio, opto-like), limiter, sustainer, transient shaper | Envelope RMS/peak, threshold, ratio, knee, makeup, attack/release, sidechain/HPF; look-ahead off per default | P0–P2 |
| Drive | Boost, soft/hard clipping, overdrive, distortion, fuzz, bass overdrive con clean blend, waveshaper multistadio | Oversampling 2×/4×/8× selezionabile, anti-alias, DC management, tono e dinamica del pickup, sag solo se modello giustificato | P1 |
| Amp | Preamp/power-amp algoritmici (clean, crunch, high gain, bass), amp/captures NAM | Risposta dinamica, livelli calibrati, controlli non spacciati per parametri appresi, gain staging, gestione IR on/off | P1–P2 |
| Cabinet / convoluzione | IR mono, dual mono, true stereo con 4 kernel, dual-cab blend, virtual mic | Import WAV, trim/align, EQ, phase, level, crossfade, routing IR flessibile | P1–P3 |
| Modulazioni | Chorus, flanger, phaser, tremolo, vibrato, rotary, pan, uni-vibe-like originale | LFO sync/phase, rate/depth, feedback, interpolation di qualità, stereo spread, modulazione senza zipper | P1–P2 |
| Delay | Digital, ping-pong, multitap, tape-like, analog/BBD-like, reverse | Feedback stabile, filtro, tempo musicale/tap, wow/flutter, trail, fino a 5 s/canale target | P1–P2 |
| Reverb | Room, hall, plate, spring-style, ambient/shimmer; IR room | FDN/algoritmi originali, decay, damping, predelay, diffusion, stereo, evitando scatti e ringing indesiderato | P1–P3 |
| Pitch | Octaver per basso, harmonizer diatonico/parallel, detune/doubler, pitch shift mono e polifonico, whammy controllabile | Latenza, formanti, tracking, transitori; distinguere stima della nota da pitch shifting del segnale | P2–P3 |
| Sintesi | Mono synth e poly synth da chitarra/basso, sub synth, oscillatori, filtri, inviluppi, portamento, MIDI out opzionale | Tracking robusto, pitch bend, velocity, note-off, polyphony e overload controllati | P3 |
| Live | Looper stereo, metronomo/tap, scene/macros, expression, tails | Looper ≥60 s stereo target, preallocato/non-critical; MIDI clock opzionale; persistenza non nel thread RT | P2–P3 |

P0 = foundation; P1 = primo multieffetto suonabile; P2 = espansione; P3 = ricerca/stretch, non blocca il primo rilascio. Per comp/drive/reverb: misurare comportamento in condizioni in cui l'effetto vuole distorcere o modificare la dinamica; non giudicarlo usando il THD target del bypass lineare. Soglie e costo dei nodi vanno riportati per modalità mono e stereo.

### 5.1 NAM / NAM2

- Integrare inizialmente `NeuralAmpModelerCore` C++ con commit fissato e test di caricamento `.nam`, compatibilità/versione metadata, validazione shape/architettura/size prima di allocare. Confrontare output con runtime di riferimento per i modelli ufficiali/sintetici di test; usare solo modelli/capture con licenza adatta. Training/capture fuori scope MVP; import di capture disponibili è fondamentale.
- **NAM2**: desiderata di compatibilità con i modelli/formati effettivi della generazione richiesta; specificare esattamente runtime, formato, release, architetture e fixture reali prima di implementare. Il nome da solo non identifica una ABI o dimostra il supporto nel runtime scelto. Non dichiarare supporto NAM2 finché una matrice di modelli rappresentativi non produce equivalenza con un riferimento autorizzato; eventuali adapter dedicati, non una seconda pipeline completamente duplicata.
- Supportare diverse complessità di Neural Amp Modeler (architetture ammesse dalla versione fissata, con profili light/standard/heavy definiti da fixture versionate, dimensioni, layer, canali, costo misurato). Il DSP neurale è CPU-bound e spesso sequenziale per campione; inferenza su CPU con SIMD dove utile, non dipendere da GPU/NPU e non presumere batch o accelerazione senza misurare latenza. Instance state indipendente per canale o ramo; un nodo stereo richiede due inferenze mono quando il modello è mono. Non processare stereo sommando involontariamente L/R.
- Verificare rate nativo del modello: preferire 48 kHz; per altri rate, rifiuto esplicito o adapter SRC di qualità con latenza nota, no riproduzione a pitch/rate errato. Gain ingresso/uscita, input/reference level dove metadata disponibile, normalizzazione controllata e DC/clip meter. Alcuni modelli includono cabinet o stomp/drive: separare tag preamp/full rig/drive/cab included/unknown, evitare doppio cabinet per errore. Compatibilità con altri effetti adatti alla modellazione di sistemi principalmente non lineari e tempo-invarianti; non trattare NAM come sostituto universale di delay/modulation/reverb.
- Caricare/modificare modelli fuori thread audio, warm-up, reset state, crossfade sotto budget; fallback transizione con mute controllato se il profilo non consente due runtime contemporaneamente. Limite memoria/import/tempo di calcolo e rifiuto preventivo di preset non eseguibile. Ogni NAM benchmark deve indicare modello/hash, architettura, sample rate e costo per istanza, non solo il numero dei blocchi.

### 5.2 IR e virtual microphone

- Convoluzione FIR lineare con head diretta a bassa latenza + tail FFT partizionata (uniform/non-uniform), confrontata con convoluzione diretta offline. Partizioni allineate al quantum e latency accounting; zero-latency DSP head come obiettivo, non garantire zero latency dell'intero sistema.
- Supporto WAV mono/stereo 16/24/32 bit PCM/float, conversione offline a 48 kHz anti-alias; metadata e checksum. Cabinet IR supporto iniziale 1.024/2.048/4.096 campioni (~21/43/85 ms di lunghezza, non ritardo inerente); almeno 8.192 opzionale; room IR fino a 2 s come stretch con tail partizionata. Definire comportamento onsets/trim, normalizzazione opzionale, preservare polarità e gestire fase/minimum phase solo su scelta utente documentata.
- Blend 2 cabinet contemporanei per singola catena; controlli posizione virtuale microfono: dataset autorizzato di IR misurate su griglia posizione distanza/angolo (centro/bordo), allineamento temporale/fase e interpolazione coerente o crossfade; regolazione level e distanza, confronto con IR di riferimento in punti non misurati. Con una singola IR non si ricava fisicamente un nuovo punto di microfono in modo univoco: eventuale semplice EQ/ritardo va etichettato come approssimazione timbrica, non simulazione verificata. Non sommare/interpolare magnitudini perdendo fase senza una strategia esplicita.
- IR da usare anche per ambienti, EQ/risposta lineare di apparati; non riproduce saturazione, dinamica variabile nel tempo o modulazione con una sola IR statica. Misurare costo per numero di kernel effettivi, non per numero di box UI (true stereo 4 kernel).

### 5.3 Tracking e sintesi

- Ramo di analisi opzionale e disaccoppiato dal monitoring principale: input dry per pitch detection, finestre sovrapposte, confidence, hysteresis, onset/offset, bend e dinamica; mono YIN/autocorrelazione candidato. Per polifonia sperimentare CQT/FFT + harmonic templates o piccolo modello audio-to-note ottimizzato, calcolo fuori callback con queue bounded e timestamp; per modelli offline non usare look-ahead nascosto. Il mix audio deve continuare senza dropout se l'analizzatore è in ritardo; drop/contatori invece di backpressure.
- Obiettivo mono synth affidabile su range E1–E6, poly guitar 6 note simultanee e synth **16 voci** con voice stealing controllato; estensione basso a 5 corde B0 da validare separatamente. Separare note detection accuracy/sintesi; iniziare mono/ottava, poi triadi, accordi complessi e corde smorzate. Test con DI annotata, note isolate, intervalli, accordi, palm mute, bend, distorsione e bassi. Metriche per registro: precision, recall/F1, note false, errore pitch in cent, note-on/off latency, tempo al suono. Target iniziali mono F1 ≥95% su fixture pulite e poly ≥85% su triadi pulite, non garanzia su qualunque esecuzione; definire tolleranze onset/offset e corpus prima della misura. Non promettere latenza da DSP tradizionale.

## 6. Capacità simultanea e metodologia di dimensionamento

Un "blocco" è un'istanza attiva di effetto nel grafo, non uno slot UI vuoto; distinguere kernel IR, inferenze NAM, voci synth e modalità stereo. Parametri/routing non consumano lo stesso budget di convoluzione. La capacità sotto deadline è il criterio, non un numero pubblicitario. Obiettivo editor: almeno **64 nodi configurabili** (inclusi utility), con limite CPU/RAM runtime e ammissione preventiva del preset; non promette 64 effetti pesanti in parallelo.

### 6.1 Profili di riferimento da realizzare e misurare sulla stessa suite

I quantitativi seguenti sono **desiderata per lo sviluppo**, non benchmark già ottenuti. Tutti a 48 kHz, buffer preferito 32, capture/playback 8×8, UI/MIDI attivi; IR cabinet 2.048 campioni per kernel, algoritmo stereo secondo tabella, NAM standard definito in fixture. Le quantità includono utility solo dove esplicitato.

| Profilo | Catena / conteggio di elaborazioni | Pi5 | Radxa finale |
|---|---|---|---|
| B0 | 8×8 dry routing, 8 canali con gain/peak meter, nessun effetto | Obbligatorio | Obbligatorio |
| B1 | 1 catena mono→stereo: gate, comp, EQ, drive 2×, NAM mono, IR mono, chorus stereo, delay stereo, reverb stereo, output gain (10 nodi) | Target minimo musicale | Obbligatorio |
| B2 | 2 catene indipendenti chitarra/basso: 2 gate, 2 comp, 2 EQ, 2 drive 2×, **2 NAM mono + 2 IR mono**, 2 modulazioni, 2 delay, 2 reverb (18 nodi), pan/mix aggiuntivi | Target avanzato | Target minimo di capacità |
| B3 | 4CM: 2 pre-FX + EQ/drive/comp/wah, send-return, post chorus, stereo delay/reverb; contemporaneo ramo FOH NAM+IR opzionale; 10–14 nodi | Target | Target |
| B4 | Dual amp/dual cab: **4 inferenze NAM mono standard + 4 kernel IR** a 2.048, 4 drive 4×, 4 EQ, 4 dinamica, 2 modulation stereo, 2 delay stereo, 2 reverb stereo (26 nodi) | Stretch solo se benchmark consente | Stretch/premium da validare |
| B5 | 100% DSP convenzionale: **32 nodi** attivi (8 filtri EQ, 4 dinamica, 4 drive 2×, 4 mod stereo, 4 delay stereo, 4 reverb stereo, 4 mix/utility), senza NAM | Target stretch | Target |
| B6 | Profilo B1 + tracking poly e synth 16 voci + monitor; IR 4.096 opzionale | Ricerca/stretch | Target di ricerca |
| B7 | Preset/scene switch in B2 con vecchio e nuovo grafo in crossfade o tails | Misurare picco e policy | Come Pi + certificare |

Priorità: B0→B1→B3→B2→B5→B4→B6, B7 quando esiste cambio preset. Se B1 non regge 32 frame, provare 64, profilare per nodo e non ridurre qualità arbitrariamente. B2 e B4 sono confrontabili solo se le fixture NAM sono identiche; un modello heavy potrebbe costare molte volte un light. Ciascun livello light/standard/heavy va misurato singolarmente e per N istanze fino al limite; la stessa metodica si applica a IR da 1/2/4/8k e 1/2/4/8 kernel e oversampling 1×/2×/4×/8×. Conservo NAM e IR simultanei come requisito base, non mutuamente esclusivi.

### 6.2 Misura carico e margine

- Runner offline e on-device con profili versionati JSON, generatore DI/sinusoide/rumore multicanale, modulazione parametri realistica, memoria e temperature. Misura per-node/graph con clock monotono a overhead quantificato e raccolta non bloccante; report CPU time per frame, callback wall time P50/P95/P99/P99.9/max, RSS, per-core, frequenze, temperature, periodi mancati, contatore xrun. Distingui costi DSP da backend+conversione+control.
- 32 frame = budget ~666,7 µs; **T** P99.9 ≤70% del periodo (~467 µs), massimo osservato ≤90% (~600 µs) nel burn-in, nessuna deadline mancata. 64 frame: ~1.333 µs, P99.9 ≤933 µs, max ≤1.200 µs. Verificare deadline effettiva da backend/timestamp, non solo rapporto temporale teorico. Headroom minima 30% al percentile, oltre a verifica massima e xrun; peak profiling di preset change. Non misurare solo media né sommare percentuali su core differenti.
- Capacità certificata: massimo insieme di nodi che supera profilo/stress/RTL, verificando memoria e margine termico e includendo transienti/crossfade. Presentare tabella effettiva Pi5 vs Mac vs Radxa; il Mac è reference funzionale e di regressione, non target embedded. CPU clock/governor differenti vanno dichiarati. File CSV/JSON risultati aggregati e trace raw dove disponibile.
- Policy qualità nel preset: normale/alta/eco espliciti, oversampling e IR length fissati. Preflight stima costo da curve misurate, limite nodi/asset; se non entra nel budget, avvisare prima del live, proporre modifiche esplicite; tenere ultimo preset valido. Nessun auto-switch di buffer o riduzione qualità udibile non annunciata.

### 6.3 USB Audio Class 2 — interfaccia audio e DSP esterno

- Implementare Linux USB Gadget in modalità peripheral/device tramite controller UDC, `libcomposite`/ConfigFS, funzione `uac2` (oppure `g_audio` come primo smoke test, non insieme sullo stesso UDC). Esporre a host macOS/Windows/Linux 8 ingressi e 8 uscite simultanei, 48 kHz, 24 bit utili; testare 32-bit transport e dichiarare formato/valid bits realmente annunciati nei descriptor, non confondere formato ALSA con subslot USB. Preferire UAC2 class-compliant senza driver custom, verificare ogni OS/DAW. Configurare channel mask, srate, ssize, endpoint e feedback secondo ABI del kernel fissato, VID/PID leciti per prodotto. Dal punto di vista Linux gadget: playback host→capture gadget; recording host←playback gadget. Testare separatamente entrambe le direzioni e in full duplex; i 24,576 Mbit/s di payload aggregato con slot 32 bit sono compatibili in principio con USB 2.0 HS, da verificare scheduling e disponibilità endpoint.
- Pi 5: USB-C è anche power input, non usare una porta A come device. Il prototipo va alimentato separatamente tramite soluzione di power path verificata (corrente sufficiente, VBUS sensing corretto, no backfeed, no collegamento parallelo diretto di due alimentatori); non presumere che un normale connettore host alimenti Pi+HAT con margine. Il produttore HAT documenta 8ch host→Pi→HAT; la direzione registrazione e full duplex non risultano dimostrate da quella prova. Radxa CM5: prevedere porta USB-C device dedicata e alimentazione separata sulla carrier; verificare pinout/role switch, controller OTG, HS reale, CC, VBUS detection, protezioni ESD, power sequencing. Non dipendere da SuperSpeed: la documentazione CM5 e riscontri sul device mode richiedono verifica e USB2 HS è sufficiente. USB-C device non è USB host: mantenere eventuale porta host separata.
- Il motore mantiene 8×8 analogici e aggiunge 8 porte virtuali mono USB IN e 8 USB OUT dal suo punto di vista: grafo fino a 16 sorgenti/16 destinazioni, senza implicare più convertitori. Matrice patchable, volume/clip meter per porta e sicurezza dei loop. Preset di riferimento: (A) scheda audio 8×8 trasparente, tutti gli ADC verso DAW e DAW verso DAC, (B) dry recording + wet stereo contemporanei, (C) reamp DAW→NAM/IR/FX→DAW, (D) direct monitoring locale senza tragitto USB, (E) 4CM con recording e playback USB in contemporanea. Mix monitor separato e mix-minus opzionale; evitare feedback DAW/software monitoring, default routing sicuro. La disconnessione o un underrun USB non deve interrompere il DSP locale; silence/mute del solo ramo interessato.
- Clock: HAT/codec e host USB possono avere domini indipendenti. Preferire hardware audio clock come riferimento, feedback asincrono UAC2 se l'implementazione consente di riferirlo realmente al clock audio; verificare semantica del driver, timestamp e drift. Se indispensabile FIFO elastico bounded e ASRC di qualità nel solo ramo USB, con correzione adattiva documentata, latenza/rumore separati. Mai inserire ASRC o un altro buffer nel cammino analogico dry per default, mai correggere drift scartando o duplicando campioni senza dichiarazione. Monitor occupancy, clock rate, overrun/underrun, SRC ratio, hotplug e recovery.
- Test: USB enumeration, descriptor e rate effettivi; 8 toni/pattern distinti in entrambe le direzioni, simultanei per 24 h; controllo channel order, PCM alignment, polarity, dropouts, clock drift, campioni persi, latenza USB round-trip DAW e la latenza dry locale con e senza traffico. Obiettivo provvisorio RTL USB host <10 ms a 48 kHz con buffer host 64/128 frame quando sostenibile, non garanzia né sostituto target dry <3 ms. Carico B1/B2 + USB 8×8 + MIDI, host sleep/resume, unplug/replug, avvio senza host, mismatch rate rifiutato o negoziato con policy esplicita. Riportare esiti separati per macOS/Windows/Linux, non dichiarare class compliance senza prove. USB MIDI come funzione aggiuntiva composite solo dopo stabile UAC2 e verifica endpoint.

## 7. Controllo, MIDI e interfaccia

- API minima: lista device/porte, stato engine/transport, graph validate/apply, param set/get, preset list/load/save, asset import/list, scene select, MIDI mapping/learn, meters, diagnostics, bench status; schema versionato e errori strutturati. RPC sincrone lato control mai nel thread audio. Accesso locale per default; UI via rete solo opt-in, autenticazione e bind configurabile, nessun endpoint per esecuzione arbitraria comandi. Rate limit su param changes; telemetria 10–30 Hz e no log ad alta frequenza sul callback.
- Interfaccia editor: diagramma interattivo con porte/rami, input/output gain, indicatori livelli/clip, inspector parametri, bypass, library di effetti e asset NAM/IR, preset/scene, MIDI learn, tempo, indicatori carico per preset; nessun clone estetico di unità commerciali. Non includere DAW recording come prerequisito. Eseguibile da Mac/telefono sulla LAN, engine funziona anche quando UI disconnessa.
- MIDI: MIDI 1.0 IN/OUT/THRU DIN fisiche indipendenti, PC (Program Change), CC (Control Change), bank select, scene, expression, tap e mapping di ogni blocco. Vedi §7.1–7.3; USB MIDI opzionale. Compatibilità FCB1010 senza firmware modificato. Salvare mapping localmente senza modificare DSP.
- Esperienza live: accensione e caricamento ultimo preset valido, recupero dopo asset corrupt o rete persa, safe mute all'avvio, no dipendenza da account cloud. In futuro footswitch/GPIO/display locale + true bypass/mute hardware dove opportuno. Boot time target applicazione pronta/mute-free entro 30 s su storage reale (da misurare), con recovery e last known good.

### 7.1 Interfaccia elettrica MIDI DIN — requisito hardware definitivo

| Porta fisica | Funzione |
|---|---|
| MIDI IN, DIN 5 poli 180° | Ricezione comandi da pedaliera, controller e sequencer, indipendente dalla connessione USB |
| MIDI OUT, DIN 5 poli 180° | Invio PC/CC generati dal dispositivo (preset/scene, stato, espressione), comandi ad ampli/pedali esterni; note synth e tempo opzionali |
| MIDI THRU, DIN 5 poli 180° | Replica del flusso ricevuto su IN senza filtri, remapping o fusione con OUT, preferibilmente THRU hardware bufferizzato indipendente dal software; funziona ad apparecchio alimentato anche senza engine avviato |

- Serial transport MIDI 1.0 31.250 baud, 8N1; current loop, ingresso optoisolato o isolamento conforme, circuiti OUT/THRU a 3,3/5 V secondo MIDI Association CA-033; connettori, schermature, resistori e protezioni ESD secondo specifica. Non collegare direttamente GPIO UART TTL a DIN. THRU hardware dal receive circuit verso driver dedicato, non raddoppiare il carico della linea né condividere elettricamente l'OUT. Verificare polarità e tempi con scope/logic analyzer, schema e layout prima del PCB, evitare rumore digitale nella sezione Hi-Z. THRU passivo a dispositivo spento NON richiesto. Se usata soluzione soft-THRU per prototipo, dichiarare differenza, jitter e dipendenza software; non sostituire THRU fisico finale senza approvazione.
- Pi5 prototipo: adattatore USB-MIDI multiporta conforme oppure modulo esterno con IN optoisolato + OUT/THRU bufferizzati su UART compatibile con 31.250 baud; verificare pinmux HAT/console/Bluetooth e divisore baud effettivo prima di cablare. Il pi non espone direttamente MIDI DIN; se adattatore non ha THRU fisico, test THRU hardware al banco successivo. Mac: CoreMIDI con interfaccia USB-DIN per test FCB1010. Radxa: UART a baud verificato o microcontrollore MIDI dedicato candidato, app tramite ALSA rawmidi/sequencer o adapter seriale, senza dipendenza dal loop audio. Porte DIN indipendenti e attive anche quando il computer USB non è connesso.

### 7.2 Contratto software MIDI e mapping universale dei blocchi

- Ricezione/trasmissione MIDI 1.0 su 16 canali con filtri per porta/canale, Omni configurabile, PC/CC 0–127, Bank Select CC0/CC32 + PC (tabella preset, reset/reuse bank dichiarato). PC richiama preset completo o scena secondo mapping; trasmissione PC/Bank su OUT per richiamare apparati esterni quando cambia scena/preset. Definire convenzione display PC 1–128 vs byte 0–127, permettere configurazione senza off-by-one. Mapping bidirezionale: source controller→azione e outbound action/state→PC/CC su porta/canale scelti; feedback OUT esplicito, non eco implicito. Una scena può inviare una lista ordinata di PC e CC a dispositivi esterni, con scheduler non bloccante e ordine Bank prima di PC. Esempio: PC 12 richiama preset chitarra, contestualmente invia PC 5 a un amplificatore esterno su un altro canale.
- **Tutti i blocchi** del catalogo, comprese utility/mixer, wah, drive, compressori, EQ, NAM, IR, modulazioni, delay/reverb, pitch/synth e external loop: supporto bypass/enable e mapping di **tutti i parametri automatizzabili** tramite registry generico, non implementato caso per caso nell'interfaccia. Ogni nodo ha ID istanza stabile e param ID stabile, unità, range, tipo (bool/enum/continuous/trigger), modalità scaling/smoothing e metadati. Parametri statici/operazioni non RT (scelta file NAM/IR, oversampling che cambia struttura, allocazione delay line) richiamabili come asset/preset/azione prevalidata in worker; non modificare in callback né garantire continuità se non possibile. PC configurabile anche per azioni sui singoli blocchi/scene via mappa esplicita, ma CC è il controllo continuo primario. Mapping di più CC a uno stesso blocco, un CC a più parametri/blocchi (macro), per preset e globale con precedenza esplicita. Bypass multipli atomici, scene/snapshot coerenti.
- CC in assoluto (valore 0–127), toggle/momentary/latching, threshold, minimo/massimo (anche inversi), curva lineare/log/custom, step/enum, expression pedal, pickup/soft takeover per evitare salti (dove richiesto), optional 14 bit CC MSB/LSB e NRPN se utile. MIDI Learn indipendente dal generatore, editing UI, conflitti, filtri per canale/porta, scope globale/per preset, persistenza atomica/export JSON, mapping default FCB1010 con due expression. Param update bounded con smoothing nel DSP; latenza minima su controlli bypass e expression, eventi timestamped e applicati al campione/blocco coerente. Asset/preset pre-caricati dove possibile. Target event-to-apply CC già ricevuto ≤2 periodi audio in condizioni normali, escludendo serializzazione e post-smoothed settling; misurare anche tempo dal primo byte MIDI all'effetto audio. PC/cambio scena misurare comando→audio, target ≤50 ms per preset pre-preparato, evitare click e XRUN, eventuale crossfade. I/O MIDI su thread/queue dedicati, non file I/O o parsing allocante nel callback.
- Parser robusto: running status, interleaving real-time, messaggi incompleti, burst, SysEx con limiti e policy non-bloccante (editing/dump SysEx opzionale), channel voice per synth, panic/all-notes-off; MIDI clock/start/stop e tap sync se implementati. OUT serializzato con coda bounded e priorità/rate limit; CC continui coalescing quando lecito senza perdere trigger, PC, note-off o sequencing necessario. Evitare loops DIN/USB and feedback; THRU hardware non deve filtrare alcun messaggio valido; non confondere OUT con THRU.

Esempio schema di mapping (indicativo, byte PC/CC 0-based):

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

### 7.3 Gate di integrazione MIDI (requisiti verificabili)

- Test parser con PC 0/127, 16 canali, Bank Select e running status, CC 0/64/127, interleaving realtime e flood alla capacità DIN. Verificare mapping generico per **ogni tipo di blocco** installato e per istanze multiple dello stesso tipo; CI verifica che ogni parametro marcato automatizzabile sia esposto e controllabile da CC, bypass incluso. Macro, precedenza globale/per preset, toggle, mapping inverso, expression smoothing e persistenza dopo power-cycle.
- Hardware: verificare baud, isolamento IN, polarità/forma del current loop OUT/THRU, trasmissione a 5 V/3,3 V conformi, compatibilità con FCB1010 e un apparato esterno. THRU powered: confrontare flusso byte per byte IN/THRU con engine stoppato e sotto stress, niente messaggi aggiunti o persi; OUT indipendente. Misurare propagazione/jitter THRU (hardware target <10 µs per fronte, da verificare secondo ricevitore), ritardo controllo audio da ultimo byte, PC preset e tempi di OUT. USB MIDI, se implementato, test separato e simultaneo a UAC2.
- Live B1/B2/4CM: 2 expression pedal, cambi PC rapidi, CC per tutti i tipi di effetti, OUT a pedaliera/ampli, input saturato, reconnect, tempo; 24 h zero XRUN sul profilo certificato e nessuna perdita di eventi critici. Eventual overload osservabile in log/contatori, niente click o blocchi. Superamento del gate DIN fisico (tutte 3 porte) obbligatorio per release hardware finale.

## 8. Metodologia di implementazione e test

### 8.1 Piramide di test e strumenti

1. **Unit test DSP**: impulse, step, zero, DC, sinusoidi a diverse frequenze/ampiezze, sweep, rumore, multitone, denormal e NaN. Stabilità, limiti parametri, reset, determinismo, coefficiente smoothing, test a 16/32/64/128 e blocchi variabili, continuità tra blocchi, mono/stereo. Test con input silenzioso e overload controllato.
2. **Golden offline**: fixture WAV/JSON e output di riferimento versione/hash; pure pass through bit-exact al bordo PCM se configurato senza dither, confronto float con tolleranze esplicite per piattaforma (es. errore max 1e-5 FS per nodi lineari, adattare numericamente per ricorsivi/FFT e documentare). Verificare NAM vs reference e IR vs convolution diretta; file non riscritti automaticamente quando test fallisce. Confrontare canali, latenza, RMS, risposta spettrale; test non solo snapshot numerico ma proprietà fisiche indipendenti.
3. **Integration**: grafo seriale/parallelo, split/merge, mapping 8×8, gestione errori di schema, hot reload/preset, crossfade e asset missing, code overflow, MIDI, device-change, loop esterno con hardware; assenza di deadlock. Debug con ASan/UBSan e TSan in job separati (non nei benchmark). Stress memory-lifetime e invalid assets.
4. **Real-time**: benchmark Release sui tre target, stress CPU/memoria/storage/rete/UI/MIDI e thermal soak; monitor XRUN e callback, no allocazioni/lock audio (strumentazione debug, non solo code review). 30 min smoke, 2 h profilo, 24 h qualification con profili e workload versionati; test power cycle/reconnect e recovery. Non eseguire stress che comprometta sicurezza fisica o altoparlanti.
5. **Ascolto**: DI di chitarra single-coil/humbucker e basso attivo/passivo, bassi 4/5 corde dove disponibili; riff, strum, palm mute, sustain, transienti e silenzio. Reamp deterministico, confronto A/B cieco o level-matched (entro 0,1–0,3 dB dove sensato), note di ascolto definendo obiettivi e failure (aliasing, zipper, crackle, pumping, latency, hiss, fase, perdita basse), revisioni per algoritmo. Algoritmi credibili richiedono ascolto e misure; output matematicamente valido non basta. Usare DI proprie/licenziate.
6. **Hardware-in-loop**: test mapping, campionamento, loopback RTL analogico, livelli e spettro; HAT per prototipo, QA su custom board per target finali. Tenere separati rumore analogico, quantizzazione, DSP e errore strumento.

### 8.2 Test specifici DSP e criteri iniziali

| Categoria | Verifica |
|---|---|
| Pass-through | Identità dei frame/ordine 8ch; nessun sample perso o shift; clipping saturante sul PCM export |
| EQ/filter | Confrontare risposta teorica misurata; errore banda/centro, attenuazione DC, stabilità valori estremi; obiettivo <0,1 dB su risposta prevista per EQ lineare |
| Dinamica | Curva statica ratio/knee/threshold, step attack/release, pumping, expander/gate hysteresis/disturbi bypass |
| Drive/amp | Transfer curve, armoniche, sweep/intermodulazione, alias energy con/senza oversample, clean blend senza cancellazione indesiderata; reference oversample elevato offline |
| Delay/modulation | Impulsi, tempi in campioni, interpolazione, LFO e feedback, tempo sync/cambio tempo, stereo decorrelation, tail/click |
| Reverb | Impulse response, decay RT60 per bande, stabilità/assenza runaway, livelli dry/wet, stereo e reset |
| IR | Impulso restituisce kernel (a latenza nota); confronto FIR diretta e FFT, trim/SRC, tail, blend, fase, transizioni |
| NAM | Reference runtime con DI identica, modelli versionati, determinismo, startup/reset, output limit/NaN, CPU e latenza per architettura |
| Pitch/synth | Dataset annotato, tuning, onset/offset, F1/cent e audio latency per registro, test accordi e pitch bend, nessun impatto non previsto sul dry path |
| Tuner | Errore target ≤±1 cent per sinusoide stabile in range con SNR dichiarato; poi pickup reali |
| Preset/scene | Nessun XRUN/click non voluto, misurare transiente con input continuo, ripristino ultimo preset in caso errore |

Soglie non universalmente applicabili: fissare fixture, metriche e pass band in scheda test di ciascun effetto prima della sua certificazione. Documentare latenza strutturale e qualità. Nessun uso di test ascolto come unico criterio per SNR/THD.

## 9. Roadmap, deliverable e gate

Le fasi sono dipendenze logiche, non stime temporali. Mac e Pi procedono in parallelo dalla prima fase; ogni nuovo DSP deve passare offline/Mac prima del gate Pi. La progettazione professionale può iniziare come studio documentale in parallelo, ma l'ordine del PCB è subordinato al gate digitale. I comandi sono esempi da adattare alla scheda/kernel realmente installati, non script già testati.

### F0 — Bootstrap e contratti (Mac + Pi)

- [ ] Creare repository e struttura, CMake presets `macos-arm64-debug/release`, `linux-arm64-debug/release`, CI con lint/unit/offline; build nativa su Pi inizialmente, cross-build solo dopo baseline riproducibile.
- [ ] Congelare requirements, ADR per layout float32, backend, rate/quantum, threading/RT contract, mapping canali, licenze. Preparare schema preset versionato e fixture con impulse/tones distinti per 8 canali.
- [ ] CLI `devices`, `render`, `validate`, `run`, `bench`; implementare offline backend, gain, routing, meter, test allineamento e I/O WAV.
- [ ] Implementare CoreAudio HAL backend minimo su Mac: passthrough mono/stereo fisico; simulazione offline 8×8. Misurare round trip dove interfaccia disponibile. Verificare permessi microfono/device, formato e channel layout negoziati; log fuori RT.
- [ ] Pi: installazione OS Lite arm64, setup SSH e HAT secondo guida produttore, congelare release/firmware/kernel/overlay installato; non eseguire aggiornamenti firmware ciechi su installazione già validata. Escludere audio concorrenti se necessario. Power/thermal check.

**Gate G0**: build Release e test su Mac e Pi, determinismo offline, grafo 8×8 virtuale, inventario device Pi, capacità effettive e mapping documentati. Niente effetti sofisticati prima di questo. Artefatti: README, ADR, fixture, report build, log hardware.

### F1 — Streaming 8×8 e caratterizzazione HAT (Pi + Mac)

- [ ] Implementare ALSA backend: `hw:` diretto, 8 capture/8 playback, 48 kHz, negoziare S32_LE o formato realmente disponibile con ≥24 bit validi; period/buffer da interrogare. Gestire avvio coordinato, timestamps, short transfer, xrun e recovery. Verificare sincronismo/dominio clock effettivo; non mascherare errori con `plughw:`.
- [ ] Identificare tutte le porte con pattern 8 toni e impulse uno alla volta, poi simultanei. Loopback fisico OUT→IN con livelli adatti; usare split TRS e mixer; verificare segno, ampiezza, crosstalk funzionale, assenza swap L/R/bleed macroscopico. Separare test software bit-exact da loopback analogico.
- [ ] Provare buffer reali 16/32/64/128, riportare accettato/rifiutato, numero periodi, latenza di conversione (se misurabile), RTL, dropouts, temperatura/frequenza. Test buffer a pila (DC prima di HAT, 1kHz noto, clipping, rumore con pickup).
- [ ] Baseline B0 30 min+2 h, confronto pre/post tuning kernel RT, niente tuning preventivo indiscriminato. Anche Mac con lo stesso grafo e relativo device, da dichiarare a parte.

Comandi diagnostici iniziali Pi (nomi device segnaposto; prima identificare card e supporto formato):

```sh
uname -a
cat /etc/os-release
cat /proc/asound/cards
aplay -l
arecord -l
aplay -L
arecord -L
# Verifica capture effettiva: sostituire CARD/DEV, rate/format come negoziati
arecord -D hw:CARD,DEV --dump-hw-params -c 8 -r 48000 -f S32_LE -d 2 /tmp/8in.wav
# Test playback su uscita LINE a volume basso, mai con phantom o speaker power
speaker-test -D hw:CARD,DEV -c 8 -r 48000 -l 1 -t wav
# Durante streaming: individuare substream e leggere hw_params/status reali
cat /proc/asound/card*/pcm*/sub*/hw_params
```

Il test full duplex va fatto con il nostro runner C++ unico e log delle capability, non inferito da due comandi eseguiti separatamente. Se driver espone due device e i clock non sono sincronizzati, indagare DT/driver prima di introdurre compensazione drift. Non dichiarare 8×8 verificato se capture e playback reggono solo in turni distinti.

**Gate G1**: 8×8 hardware simultaneo stabile con mapping corretto a 48 kHz/≥24 bit, buffer e RTL misurati, nessun xrun nei test smoke e 2 h B0. Target <3 ms dry, se non raggiunto segnalare misura e limiti della HAT/kernel; proseguire i DSP se livello funzionale stabile e latenza accettata esplicitamente, non spacciare per qualificato. Deliverable: device profile, configurazione, script test, report baseline.

### F2 — Engine graph e primo MVP musicale

- [ ] Graph compiler, nodi mono/stereo, split/mix, bypass/ramp, external loop, meter, offline regression. Implementare gate, comp, EQ/tone/wah, drive con oversampling, chorus, delay, room/hall reverb, tuner.
- [ ] Implementare IR mono 2.048/4.096 e FIR/FFT equivalenza; NAM mono standard/light su fixture ammesse (certificare ABI, output e costo). Preset 1 chitarra clean/crunch/high gain, 1 basso clean/drive blend, 1 dual-path/4CM, con IR on/off; modelli e preset propri o licenziati.
- [ ] Implementare preset, scene base, MIDI PC/CC/expression con registry universale parametri, MIDI OUT e mapping persistente, editor web minimale e logging metriche. Test loss UI/network, asset invalidi, switch e crash recovery. Provare 4CM con loop hardware passivo prima di un ampli reale.
- [ ] B1/B3: misurare e ascoltare in parallelo Mac/Pi. Aggiungere B2: due NAM e due IR, profilare per nodo e confrontare con singolo core. Ottimizzare solo colli misurati; ottimizzazione NEON senza cambiare risultato entro tolleranza.
- [ ] Test 24 h B0/B1 e, se sostenibile, B2, stress con MIDI/editor/storage/rete, sovrapposizione graph switch. Documentare latenza dry e di effetti. Eventuali riduzioni di carico sono decisioni registrate.

**Gate G2 — primo strumento utilizzabile**: B1+B3 stabili con 8×8, target 32 frame (64 fallback dichiarato), no xrun sul profilo certificato 24 h, NAM+IR insieme funzionanti, ascolto approvato su chitarra e basso, routing e MIDI live. B2 è il benchmark avanzato da migliorare; se 2 NAM standard non reggono sul Pi documentare limite e convalidare versione light, senza assumere prestazioni future della Radxa. Deliverable: release MVP, preset, report multicanale, CPU, latenza e A/B.

### F3 — Funzioni avanzate e hardening (Pi/Mac, sfruttabile anche su Radxa poi)

- [ ] Catalogo P2/P3 in ordine di priorità; NAM2 compatibility matrix con fixture reali, IR dual/virtual mic, delay/reverb avanzati, looper e spillover, pitch mono → poly e synth; ogni algoritmo deve dichiarare costo/ritardo e qualità. Non bloccare rilascio MVP per NAM2 o tracking ancora sperimentali: marcare feature flags esplicite/non certificato.
- [ ] Integrare USB Audio UAC2 full duplex e matrice virtuale 8×8 (§6.3); test host/clock/latency e hotplug. Stress B2/B5/B7 e sweep B4/B6; implementare admission control da misure, limiti asset, UI completa, MIDI FCB1010 e test PC/CC IN/OUT, THRU prototipale (§7.3). Verificare salvataggio atomico, downgrades/migrazioni, funzionamento offline e recovery.
- [ ] Misurare boot/thermal, performance regressions, ripristino stato, audio mute prima/dopo device failure, sicurezza importer/IPC. Test preseti ripetuti, riavvio a freddo e power-cycle controllato in numero registrato (target 20 cicli).

**Gate G3**: release software candidata portabile, profili certificati per Pi identificati e target mancati esplicitati; pacchetti riproducibili; roadmap algoritmi sperimentali separata. Il porting digitale Radxa può iniziare dopo G2, senza aspettare tutti i P3.

### F4 — Validazione digitale Radxa, prototipo carrier e analogica professionale

- [ ] Riprendere studio Radxa, verificare revisione realmente acquistata, schemi/pinout/footprint B2B e tensioni. Congelare BSP/mainline e patch RT, validare pinmux e clock. Non ordinare PCB finale prima dei test di framing. Fare loopback SDO→SDI con livelli compatibili e senza due driver sulla stessa linea. Sulla IO Board I2S0 è condiviso con codec integrato: usare I2S1 header per prova (remap da verificare) o carrier isolata.
- [ ] Scope + logic analyzer: contare 256 BCLK/frame, MCLK/BCLK/LRCK, polarità/allineamento MSB, setup/hold e pattern slot 0–7. Verificare segno/formato. Debug CPU DAI/ASoC e DT sul kernel fissato, no proprietà vendor presunte mainline. Test separate I2C bus, readback, mute/reset. Prova con un ADC e un DAC su EVB dopo verifica accesso TDM; poi quattro DAC e 8×8. Validare unico PCM sincrono, tutti gli slot corretti sotto stress.
- [ ] Portare backend ALSA esistente; niente fork algoritmi. Ripetere G1/G2 e sweep benchmark Mac/Pi/Radxa sullo stesso input e preset; affinity A76/A55 e temperature. Misurare prestazioni per core e profili, non ipotizzare che 8 core risolvano un task sequenziale.
- [ ] Progettare front-end linea/Hi-Z, livelli, filtri ADC/DAC short-delay, componenti low-noise, clock/rail, mute e protezioni. Includere USB-C device con power path dedicato e MIDI DIN IN/OUT/THRU conforme; testare ruolo USB, isolamento e THRU fisico prima del rilascio. Dimensionare, simulare, review schema/layout con checklist, DRC/ERC, BOM e sourcing; testpoint su clock, dati, reset, rail e analogica. Separare inizialmente analogica dal SoM quando utile. Verificare isolamento e chassis/ground, non rimuovere terra di sicurezza. PCB prototipale solo dopo GO digitale; procedere per revisioni, non release di massa.

**Gate G4a — digitale:** TDM8/8 e driver verificati con pattern e strumento, 48 kHz, slot corretti, livello/temporizzazione secondo datasheet, 24 h streaming e baseline DSP. **Gate G4b — prototipo analogico:** review circuito e layout, power-on a limitazione di corrente, rail/reference corretti, reset/mute, segnale su otto ingressi/uscite, nessuna anomalia elettrica; autorizza le misure di qualifica, non certifica la qualità. Match al datasheet è da evidenziare, non supporre.

### F5 — Misurazioni professionali e sign-off

**Strumentazione proposta** (acquisto da decidere al momento della fase):

- Oscilloscopio 4 canali 12 bit, 70–100 MHz (es. Rigol DHO804 70 MHz): debug alimentazioni, transitori, clip, clock I²S/TDM, latenza analogica. Non certifica SNR/THD+N di livello −105…−120 dB. Fronti rapidi e jitter picosecondi possono richiedere sonde/strumenti più performanti; non confondere banda clock con rise time. Sonda 10×/ground spring; rispettare limiti, domini e masse, non cortocircuitare segnali flottanti con clip del riferimento dello scope.
- Logic analyzer ≥100 MS/s effettivi per canale o superiore secondo setup/hold, adeguato ai livelli 1,8/3,3 V; verifica frame/slot/bit e clock, non misura analogica di jitter fine.
- Analizzatore audio dedicato di classe QuantAsylum QA403 (o equivalente Audio Precision in laboratorio) con generator/analyzer calibrati, THD e noise residual sufficientemente inferiori al DUT, adattatori bilanciati e attenuatori appropriati. QA403 offre API candidate per automazione della suite, software principalmente Windows: verificare setup/trasporto prima di scegliere. Se residuo non consente target con margine, usare strumento/laboratorio adeguato o dichiarare limite di misura. Per low-level Hi-Z servono jig, terminazioni e sorgenti calibrate con impedenza controllata. DMM, alimentatore da banco a corrente limitata, cablaggio schermato, fixture/reamp.

**Protocollo di misura:**

1. Calibrare/anagrafare strumento, loopback residual generator→analyzer con range/load/rate/banda rapportati al DUT. Registrare seriale, firmware, cavi, terminazioni, impedenze, gain, livelli dBu/dBFS, noise floor; baseline test con zero digitale e sine 1 kHz. Distinguere A-weighted e unweighted, specificare banda 20 Hz–20 kHz e filtri. Non calcolare sottrazioni del rumore/distorzione incoerenti senza modello appropriato.
2. ADC separato: generatore analogico a basso THD+N su ciascun ingresso, capture PCM grezza, sweep frequenza e livello, clipping e linearità. DAC separato: PCM generato noto, misura analogica con analyzer. Poi percorso round trip 8×8 e crosstalk con altri canali attivi/terminati, confronto dinamica, THD+N, IMD, multitone, frequency response, DC offset, gain matching e phase/polarity. AES17 o metodo equivalente dichiarato per dynamic range; indicare frequenza/livello e pesatura. Misura THD+N tipicamente con 1 kHz e livello verso FS (es. −1 dBFS), anche sweep su livello e frequenza.
3. Hi-Z: misurare impedenza effettiva nella banda con sorgente adeguata, gain nominale, equivalente rumore riferito all'ingresso/rumore terminato e con pickup simulator, massimo swing/chitarra attiva, risposta low bass. Loop FX: livelli, ground loop/hum, send/return gain, crosstalk e switching; test con ampli/pedali reali solo con connessioni compatibili.
4. RTL analogica: generatore/impulso in ingresso, cattura simultanea IN/OUT con scope o dispositivo di riferimento, calcolo cross-correlation/edge, 1.000 stimoli e ripetizione a diverso phase offset dei buffer; dry, B1, B2, 4CM due passaggi e profilo worst-case; osservazione jitter, max, xrun. Isolare ritardi introdotti dal device esterno e algoritmi. Misurare filtri conversione e driver dove separabili, non dedurre automaticamente ADC+DAC da RTL.
5. Sensibilità ambientale: tutti i canali operativi, Wi-Fi/rete/display/USB/SD sotto carico, DC/DC, ground, temperatura, power-cycle, pop/click, profili con/senza RT, 24 h soak e diversi livelli. Prove di integrità digitali/EMC preliminari, eventuale laboratorio e conformità normativa in un workstream dedicato se prodotto commercializzato.
6. Automazione Python: runner strumentazione + engine remoto, JSON/YAML test plan, CSV raw, grafici FFT/THD vs freq&level/latency histogram, pass/fail automatizzabile, manifest revisioni e report HTML/MD. Driver strumenti SCPI/API separati, non usare API proprietarie senza verifica. Controlli di sicurezza su ampiezza e mute; test manuale documentato se API non disponibile.

**Gate G5 — GO/NO-GO finale:** tutte le righe §1.2 verificate con misura riproducibile, requisiti §1.1 e profili concordati raggiunti, routing 8×8/4CM, USB Audio full duplex 8×8 e tutte e tre le porte MIDI DIN con mapping di tutti i blocchi stabili (§6.3 e §7.3), 24 h zero xrun, qualità percepita approvata, runbook e rollback verificati. Se un target mancato, aprire issue con evidenza, cause, piano di revisione (analogica, driver o DSP), decisione esplicita di waiver/target alternativo; NO-GO se rischio live, clipping involontario, instability, reset/pops o requisiti obbligatori assenti. Non confrontare HAT e board premium come se avessero gli stessi convertitori.

## 10. Release, distribuzione e operatività

- In sviluppo: installazione applicativa su Raspberry Pi OS Lite (o distro equivalente verificata per Radxa), pacchetti/artifact tar o `.deb`, script idempotenti con config in `/etc`/area dati, service systemd con utente dedicato, limiti RT/memlock verificati, restart/watchdog, log limitati. Core e UI separati ove utile, configurazione device per board. Niente modifica manuale non tracciata di boot/overlay su unità di test. Non trasformare subito in distro custom.
- In release: immagine disco bootabile `.img` (eventualmente compressa `.img.xz`, non ISO PC per forza) specifica per piattaforma, kernel+DTB+firmware+driver versionati, OS base minimal e runtime; manifest SHA-256, SBOM, build riproducibile per quanto consentito, versioni e commit, procedure flash/upgrade/rollback, default audio mute e preset demo non clipping. Se distribuzione image via pi-gen/buildroot/Yocto, scegliere dopo prova di driver e manutenzione; fase 1 script + base OS pinned. Aggiornare solo app/preset quando compatibile, full image quando kernel/DT/driver cambia. Golden image per hardware testing; CI produce binari Mac e ARM Linux separati.
- Aggiornamenti solo quando audio fermo o con transizione sicura; staged deployment, tornare a last known good; A/B partition o equivalente valutato prima del prodotto finale. Backup preset e asset fuori partizione sistema; verifica schema/firmware compatibility, checksum e metadata licenza; firme per distribuzione. Mac: binario arm64 nativo con istruzioni permessi e device; firma/notarizzazione solo se distribuzione esterna. Test aggiornamento da release precedente e ripristino in caso di power loss; nessun processo di rebuild sul device live.

## 11. Definizione delle evidenze e registro rischi

Per ogni task: ID requisito → criterio → fixture → implementazione/commit → risultati raw → esito. Directory `docs/measurements/YYYY-MM-DD-platform-commit/` con breve README. Esempio record (valori null finché non misurati):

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
  "notes": "Fixture e hardware da validare"
}
```

| Rischio | Priorità | Azione |
|---|---|---|
| USB UAC2 clock drift, power path o endpoint | Alta | §6.3, full duplex 24 h, test host/feedback/ASRC e VBUS; DSP locale indipendente |
| MIDI THRU, UART o code di controllo | Alta | §7.3, CA-033, mapping registry, flood test, OUT indipendente e THRU hardware |
| HAT 8×8 non stabile o periodi minimi troppo alti | Alta | G1 con ALSA e clock mapping; pin kernel/overlay, confermare driver, fallback ragionato a 64 frame; altra interfaccia solo con approvazione |
| CPU NAM multipli o preset switch | Alta | Fixture standard/light/heavy, profiling tail, cammino critico, crossfade budget, ammissione preset |
| NAM2 non supportato/variante formato | Alta | Verificare runtime/versioni reali, matrice fixture, feature flag; non inventare implementazione compatibile |
| Aliasing e instabilità algoritmi | Alta | Oversampling locale, reference offline, test proprietà e musicali, controlli bounded |
| ALSA/RT/thermal e XRUN intermittenti | Alta | Misure percentili/max + stress 24 h, temperatura, IRQ e scheduling; fail gate anche con singolo xrun |
| Latenza tracking poly/pitch | Alta | Asincrono separato, fixture annotata, metriche per registro; non spacciarlo per low-latency dry |
| Mapping TDM/slot e I2C Radxa | Alta | G4a, scope/logic analyzer, EVB, DT/binding review; niente PCB definitivo in assenza di prova |
| Target analogici e residual strumento | Alta | Baseline EVB, misure separate calibrate, precision analogica/layout, revisioni e laboratorio |
| Pop/clip/hum 4CM e preset change | Alta | Mute/ramp, gain staging, verifica livelli, ground management e test end-to-end |
| Licenze di librerie/IR/NAM e asset | Media-alta | SBOM, licenze per codice e contenuti separati, non includere capture senza permesso |
| Divergenza Mac/Linux | Media | Test golden, core unico, backend contract, niente fork DSP, CI entrambi |
| Regressioni kernel/firmware o release | Media-alta | Pin versioni, reproducible build, golden image, rollback e retest G1/G2 |

## 12. Primo incarico operativo per Codex / Claude Code

**Non iniziare implementando 30 effetti insieme.** Usare questo file come specifica di progetto (copiarlo in `docs/requirements.md` o mantenerlo come fonte di verità con versione). Primo sprint:

1. Ispezionare repository e hardware realmente disponibile, proporre ADR stack/backend/time contract e struttura; definire task e test per F0/F1. Se non c'è repository, creare skeleton compilabile, non inventare una build esistente.
2. Realizzare `AudioBlock`, `PrepareSpec`, `Node`, `Graph`, format conversion, offline render, gain, routing 8×8 e simple meter; implementare test unitari, fixture WAV, determinismo e CMake preset. CLI con `render`, `validate`, `bench`; garantire build Mac ARM64 locale prima del prossimo passo.
3. Implementare CoreAudio e ALSA come adapter separati (capability negotiation reale e diagnostics) in parallelo; su Mac test passthrough con interfaccia I/O effettiva e sul Pi setup HAT; niente finta misurazione di loopback se hardware manca. Documentare i comandi operativi e richiedere all'utente, per ogni gate fisico, solo cablaggi/acquisizioni necessari.
4. Consegnare un piccolo eseguibile end-to-end per passthrough, i test e il runner latenza/CPU; raccogliere primi risultati e proporre buffer di riferimento. Solo dopo G1 implementare compressore/EQ/drive etc. secondo ordine P0/P1 e integrarne uno alla volta con test.
5. Per ogni PR: build + test (almeno offline), breve spiegazione architetturale, issue per limiti e `NOT_RUN` per test fisici; mantenere main sempre eseguibile. Separare modifiche core, tuning, driver e GUI. Non cambiare API, dipendenze o target hardware senza ADR. Nessuna diffusione di segreti/credenziali o uso di file non autorizzati.

### Decisioni ancora da chiudere con il committente

- Quanti effetti simultanei siano indispensabili oltre B1/B2/B3 e quale compromesso accettare su buffer/qualità; i profili sono proposte da ratificare dopo baseline.
- Modelli NAM e specifica NAM2 esatta con esempi; corpus DI e IR di proprietà/licenziato; eventuale necessità di catturare/addestrare modelli (workflow separato).
- Configurazione definitiva jack/bilanciato/Hi-Z, livelli send-return, footswitch, display, eventuale USB MIDI e implementazione elettrica DIN (IN/OUT/THRU già obbligatorie), bypass fisico; mappa default proposta ma modificabile.
- Scelta OS/BSP RT, UI embedded o remote-only, dimensione memoria/storage, boot/update, strumentazione disponibile e budget per prototipo/qualifica. Test esterno professionale se strumentazione interna non sufficiente.

## 13. Riferimenti e stato di validazione

Documenti del progetto da conservare accanto alla specifica:

- `Validazione_audio_Radxa_CM5_8x8.docx`, rev. 0.1, 17/12/2026: studio documentale hardware, pinout, TDM, driver/binding, alternative ADC/DAC, rischi e gate. Esito originale: GO condizionato per banco digitale, NO-GO per PCB finale. Il presente documento riprende i target, non sostituisce lo studio né uno schema esecutivo.
- `Buffer_HiZ_OPA2134_millefori.pdf`, rev. 1.0: layout e collaudo preliminare buffer 2ch, originariamente 12 V. La variante 9 V è candidata e va testata, non già collaudata.

Punti di ingresso per implementazione e verifica versione (consultare release/commit effettivo):

- [RASPIAUDIO 8xIN+8xOUT](https://raspiaudio.com/product/8xin8xout/) e [guida installazione](https://forum.raspiaudio.com/t/8xout-8xin-out-for-raspberry-pi5-installation-guide/1273). Verificate informazioni prodotto/guida, da confermare runtime 8×8 e periodi.
- [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore), [Neural Amp Modeler training](https://github.com/sdatkinson/neural-amp-modeler). Runtime C++ e codice training con licenza MIT indicata dai repository; verificare ogni commit/dipendenza/asset. Non prova supporto NAM2.
- [Apple Core Audio](https://developer.apple.com/documentation/coreaudio), [ALSA PCM API](https://www.alsa-project.org/alsa-doc/alsa-lib/pcm.html), [Linux real-time documentation](https://docs.kernel.org/core-api/real-time/index.html): riferimenti implementativi, verificare SDK e kernel installati.
- [Radxa CM5](https://radxa.com/products/cm/cm5/), [risorse progettuali](https://docs.radxa.com/en/som/cm/cm5/download), [pinout ufficiale CM5 V2.21](https://dl.radxa.com/cm5/v2210/radxa_cm5_v2210_pinout.xlsx), [schema V2.21](https://dl.radxa.com/cm5/v2210/radxa_cm5_v2210_schematic.pdf).
- [AK5578EN](https://www.akm.com/eu/en/products/audio/audio-adc/ak5578en/), [AK4493SEQ](https://www.akm.com/eu/en/products/audio/audio-dac/ak4493seq/); datasheet e loci di verifica nel report hardware precedente.
- [Linux Rockchip I2S TDM](https://codebrowser.dev/linux/linux/sound/soc/rockchip/rockchip_i2s_tdm.c.html), [AK5558 driver](https://github.com/torvalds/linux/blob/master/sound/soc/codecs/ak5558.c), [AK4458 driver](https://github.com/torvalds/linux/blob/master/sound/soc/codecs/ak4458.c). Sorgenti da fissare a commit, non prova del supporto board.
- [TI OPA2134](https://www.ti.com/product/OPA2134), [TI PCM5102A](https://www.ti.com/product/PCM5102A) per riferimenti prototipo e uscita linea.
- [MIDI Association — 5 Pin DIN Electrical Specs / CA-033](https://midi.org/5-pin-din-electrical-specs), [MIDI 1.0 Detailed Specification](https://midi.org/midi-1-0-detailed-specification).
- [Linux UAC2 ConfigFS ABI](https://github.com/torvalds/linux/blob/master/Documentation/ABI/testing/configfs-usb-gadget-uac2), [Raspberry Pi USB gadget](https://www.raspberrypi.com/news/usb-gadget-mode-in-raspberry-pi-os-ssh-over-usb/), [RASPIAUDIO USB Gadget 8ch playback](https://github.com/RASPIAUDIO/CamillaDSP/blob/main/docs/usb_gadget_8ch_to_8xout.md). Evidenza documentale host→Pi, il full duplex va misurato.
- [Rigol DHO804](https://rigolshop.eu/dho804.html), [QuantAsylum QA403](https://quantasylum.com/products/qa403-audio-analyzer) (strumenti candidati, nessun acquisto né misura qui eseguiti).

**Stato iniziale:** hardware e software non ancora validati fisicamente. Le specifiche di prodotto e lo studio precedente motivano le scelte; i valori target e i profili di carico in questa roadmap sono requisiti/obiettivi, non risultati. La prima milestone consiste nella build nativa e nel passthrough 8×8 misurato, poi nella dimostrazione di B1 su Raspberry Pi 5 e Mac.
