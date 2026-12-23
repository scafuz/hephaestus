# Hephaestus

Multieffetto DSP per chitarra e basso: un unico engine C++20 per plugin (CLAP/VST3/AU), app macOS e hardware Linux ARM64 (Raspberry Pi 5 → Radxa CM5).

- Specifica: [`specificheProgetto.md`](specificheProgetto.md)
- Analisi dell'engine: [`docs/architecture/engine-analysis.md`](docs/architecture/engine-analysis.md)
- Decisioni: [`docs/adr/`](docs/adr/) · Licenze: [`docs/THIRD_PARTY.md`](docs/THIRD_PARTY.md)

## Stato: E0 (skeleton)

| Componente | Stato |
|---|---|
| `hep_dsp` — kernel header-only (smoother, gain, FTZ) | ✅ |
| `hep_engine` — `Node`, grafo compilato, `Engine` RT (snapshot atomici, code SPSC, meter, guardia NaN) | ✅ |
| Nodi: 19 effetti e utilità (tabella sotto), ognuno con test propri | ✅ |
| `hep_control` — grafo JSON v1, catalogo nodi, diagnostica strutturata | ✅ |
| Descrittori dei moduli (gruppi, curve, unità, meter propri) e telemetria RT per porta e per nodo (peak, RMS, hold, clip, CPU) | ✅ |
| Protocollo UI ↔ engine v1 su WebSocket locale (`dsp-cli serve`, live o `--sim yes`), client JS e console con pannelli generati | ✅ |
| Editor (`ui/editor/`, dal design Main): grafo con cavi, libreria, inserimento/rimozione/spostamento blocchi (drag'n'drop), rami paralleli, inspector a manopole, meter | ✅ |
| Editor dei blocchi (design Editors): modelli, visualizzazioni live, A/B, tempo globale con tap | ✅ |
| Backend offline — WAV f32/s24/s16, render deterministico | ✅ |
| `dsp-cli` — `nodes`, `validate`, `render`, `bench`, `tones`, `devices`, `profile`, `run`, `serve` | ✅ |
| `hep_audio` — scoperta e negoziazione device, profili I/O (porte logiche ↔ canali reali), routing RT, safety ramp | ✅ |
| Backend CoreAudio HAL (macOS) — enumerazione verificata; streaming non ancora provato con l'interfaccia 4×4 | 🟡 |
| CI macOS arm64 + Linux arm64 | ✅ configurata, non ancora eseguita (repository non pubblicato) |
| Plugin CLAP/VST3/AU, backend ALSA, effetti P0+ | ⏳ E1+ |

## Build

Requisiti: CMake ≥ 3.25, Ninja, Clang/GCC con C++20. Le dipendenze vengono scaricate da CMake con hash verificato.

```sh
# macOS Apple Silicon
cmake --preset macos-arm64-release
cmake --build --preset macos-arm64-release
ctest --preset macos-arm64-release

# Linux ARM64 (Pi 5 / Radxa), build nativa
cmake --preset linux-arm64-release
cmake --build --preset linux-arm64-release
ctest --preset linux-arm64-release
```

Altri preset: `macos-arm64-debug`, `macos-arm64-asan` (AddressSanitizer + UBSan), `linux-arm64-debug`. `-DHEP_WERROR=ON` tratta i warning come errori (attivo in CI). Nessun `-ffast-math`.

## Uso di `dsp-cli`

```sh
CLI=build/macos-arm64-release/apps/dsp-cli/dsp-cli

$CLI nodes                                          # catalogo nodi (JSON, per la UI)
$CLI validate configs/graphs/b0-gain-8x8.json       # diagnostica JSON, exit 1 se non valido
$CLI tones /tmp/tones8.wav                          # fixture 8 canali: tono + impulso per canale
$CLI render configs/graphs/passthrough-8x8.json /tmp/tones8.wav /tmp/out.wav --block 7,64,13 --format s24
$CLI bench configs/graphs/b0-gain-8x8.json --block 32 --seconds 10
$CLI asset import cab-4x12.wav lead.nam             # aggiunge IR e modelli NAM alla libreria
$CLI asset import cab.wav --category cabinets/guitar/4x12 --collection "Mio pacchetto"
$CLI asset list                                     # contenuto della libreria (JSON, una riga per file)
tools/import_ir_packs.py ~/Downloads/pacchetti-ir --dry-run   # archivia pacchetti IR: frequenza del motore, categoria dalla cassa
```

### IR e modelli NAM: la libreria dei file

I blocchi che usano file (`hep.ir`, i modelli NAM) non li citano per percorso ma per contenuto: il grafo dice `"assets": { "ir": "sha256:…" }` e il file sta nella libreria dell'utente (`~/Library/Application Support/Hephaestus/assets` su macOS, `$XDG_DATA_HOME/hephaestus/assets` altrove; `--assets DIR` per sceglierne un'altra). Così un preset non si rompe se sposti i file, e due file uguali sono lo stesso file ([ADR-0003](docs/adr/0003-ampli-ir-nam-asset.md)). Dall'editor: seleziona il blocco, poi *Importa…* nell'inspector (o trascina il file sul riquadro); il file viene controllato prima di essere salvato (WAV leggibile, mono o stereo, non muto, al massimo 10 s; JSON NAM con architettura e pesi; al massimo 32 MB). Un grafo che cita un file mancante non si carica e l'errore indica il blocco. La libreria è organizzata come un file manager (pulsante *File* nell'intestazione, o *Sfoglia…* nello slot del blocco): un albero fisso di categorie (`cabinets/guitar/{1x12,2x12,4x12}`, `cabinets/bass/{1x15,2x10,4x10,8x10}`, `instruments/…`, `reverbs/{rooms,halls,churches,plates,springs,chambers}`, `microphones`, `studio/{preamps,equalizers,consoles}`, `speakers/{pa,monitors}`, `correction/{room,speakers,headphones}`, `experimental`; definito in `core/control/src/asset_categories.cpp`), file raggruppati per raccolta, ricerca, rinomina, sposta, elimina (non se il preset corrente lo usa) e importazione direttamente nella categoria aperta. `tools/import_ir_packs.py` archivia interi pacchetti commerciali: dove lo stesso IR esiste a più frequenze e lunghezze tiene quello alla frequenza del motore (48 kHz, `--rate`) e la lunghezza preferita (`--length 500`), ricava la categoria dalla cassa (1x12, V412, LA212 → `cabinets/guitar/…`) e la raccolta dalla cartella. La scheda *TONE3000* del file manager cerca e scarica modelli NAM e IR da [TONE3000](https://www.tone3000.com) con il tuo account: incolli una volta la chiave pubblica (publishable key, dalle impostazioni API di TONE3000), confermi un codice su tone3000.com/activate, poi cerchi, apri un tone e scarichi i modelli che scegli; finiscono nella libreria archiviati per tipo (ampli, rig completi, pedali, casse per misura, riverberi) con autore, licenza e link alla pagina d'origine. Tutto avviene nel browser (`ui/editor/js/tone3000.js`): il motore resta offline e il token va solo a tone3000.com in https. Come chiedono i termini dell'API si scarica solo su richiesta: un modello col suo pulsante, oppure quelli che spunti (anche da più tone, al massimo 20 per volta), scaricati uno dopo l'altro; niente download in blocco del catalogo. Non distribuiamo IR o catture di terzi: usa le tue o quelle che hai diritto a usare. Per cominciare, `dsp-cli asset factory` aggiunge cinque casse nostre (1x12 aperta, 2x12 e 4x12 chiuse, basso 4x10 e 1x15, generate dal Cab Sim), e `./start.sh fx-ir --play` apre ampli + IR loader; `./start.sh fx-nam --play` apre NAM + IR loader (importa un tuo `.nam` dall'inspector).

`bench` misura solo il costo DSP sulla macchina di build, senza device: è un benchmark di sviluppo, non una qualifica real-time (spec §6.2).

## Setup dell'interfaccia audio

L'I/O non viene mai presunto: [ADR-0002](docs/adr/0002-device-discovery-porte-logiche.md).

```sh
$CLI devices                                        # device reali: canali IN/OUT, frequenze, buffer, mappatura
$CLI run configs/graphs/b0-gain-8x8.json            # sceglie da solo il device full-duplex
$CLI run configs/graphs/b0-gain-8x8.json --device "UMC404" --block 64 --seconds 30
$CLI run configs/graphs/b0-gain-8x8.json --map in1=3,in3=none   # chitarra sull'ingresso 3, return 1 L staccato
$CLI run configs/graphs/guitar-rig.json --device Altoparlanti --input-device "Microfono MacBook"  # ingresso e uscita su due device
$CLI profile save --map in1=3                       # rende permanente la mappatura per questa interfaccia
```

- Grafi e preset usano le **porte logiche** del layout di riferimento 8×8 (spec §4).
- **Qualsiasi interfaccia funziona senza configurazione**: le porte occupano i canali reali in ordine di priorità (in1 Guitar Hi-Z 1, in2 Hi-Z 2, in3-4 FX Return 1, in5-6 FX Return 2, in7-8 AUX; out1-2 Main, out3-4 FX Send 1, …). Una 2×2 ha chitarra e Main, una 4×4 aggiunge il loop FX 1, una 8×8 ha tutto, interfacce più grandi lasciano liberi i canali in più.
- Per cablaggi diversi: `--map` per la singola sessione, `profile save` per un profilo personale legato a quella interfaccia (riconosciuta per UID), salvato in `~/Library/Application Support/Hephaestus/devices`. Priorità: override > profilo per UID > per nome > per numero di canali > automatico. `configs/devices/` resta per i profili condivisi del progetto.
- Le porte non presenti sul device diventano silenzio, con un warning per ogni connessione coinvolta.
- Il motore gira alla frequenza del device, qualunque sia (testato da 8 a 192 kHz), senza ricampionare. `--sr` è una preferenza: senza, 48 kHz se il device li offre, altrimenti la sua frequenza attuale o la più vicina; con `--strict-sr yes` una frequenza mancante è un errore. Il buffer viene adattato al range del device. Ogni adattamento lascia una nota.
- Ingresso e uscita possono stare su due device diversi (`--input-device`, oppure dal pannello *Audio*): il motore li unisce in un aggregate privato, con l'uscita come clock e la compensazione del drift sull'ingresso, alla frequenza che hanno in comune. L'aggregate esiste solo finché lo stream è aperto. Non vale per le misure di riferimento.
- Le uscite partono in mute e salgono in dissolvenza. `run` si ferma se il device viene scollegato o ne cambia la frequenza; `serve` segue la nuova frequenza o passa alla simulazione.
- Sul Mac il primo `run` chiede il permesso microfono per il terminale.

## Primi suoni

Effetti disponibili (i parametri di ognuno sono nel suo descrittore, e la console li mostra da sola):

| Famiglia | Tipi |
|---|---|
| Dinamica | `hep.gate` (hold, isteresi), `hep.comp` (modelli Studio VCA, Opto, FET, Bus, Sustainer; mix parallelo, HPF sul sidechain, rilascio auto), `hep.limiter` (stereo, brickwall) |
| Filtri | `hep.eq` (5 bande + HPF/LPF), `hep.geq` e `hep.geq_bass` (EQ grafico a 5, 7 o 11 bande, chitarra e basso), `hep.wah` (pedale, auto, LFO) |
| Drive e cassa | `hep.drive` (2× oversampled; modelli Boost, Overdrive, Distortion, Fuzz, Bass OD con guadagni da pedale: Overdrive 12–44 dB, Distortion 22–66 dB, Fuzz 30–65 dB; level 0 dB = volume del bypass, fino a +12 per spingere il blocco dopo; bass/treble, clean blend, bias, gate), `hep.cabsim` (a filtri), `hep.ir` (IR loader: risposta all'impulso di cassa o ambiente da un file WAV mono/stereo fino a 10 s, convoluzione a latenza zero; ricampionata e normalizzata in volume al caricamento; mix, level, taglio bassi/alti; IR stereo su linea stereo tiene i lati, su linea mono si somma) |
| Ampli | `hep.preamp` (2× oversampled; da 1 a 3 stadi di guadagno in cascata di un dispositivo: valvole 12AX7, 12AT7, EF86, JFET, transistor al silicio e al germanio, op-amp; diodi di clipping silicio, germanio, LED, asimmetrici; drive, bias, bright, bass/mid/treble, clean blend; level 0 dB ≈ volume del bypass qualunque siano dispositivo, stadi e drive), `hep.amp` (2× oversampled; modelli generici Clean, Chime, Crunch, Lead, High Gain, Bass: preamp a 2–4 stadi a triodo, tone stack passivo bass/mid/treble a tre poli, finale push-pull con presence, depth, master e sag; bright; level 0 dB = volume del bypass), `hep.nam` (catture Neural Amp Modeler A1/A2 da file `.nam`, tramite NeuralAmpModelerCore: ingresso e uscita in dB, normalizzazione al volume misurato nel file (−18 dB); a frequenze diverse da quella del modello gira con un ricampionatore a latenza fissa, 0 campioni a 48 kHz, ~1,8 ms a 44,1/96 kHz; il modello viene verificato all'import e rifiutato se non sicuro da caricare) |
| Modulazioni | `hep.chorus` (Classic, Tri, Dimension, Vibrato), `hep.flanger` (Classic, Through-zero; HPF sul wet), `hep.phaser` (Classic 4–12 stadi, Vibe), `hep.tremolo` (Bias, Optical, Harmonic; S&H; anche auto-pan), `hep.rotary` (cabinet aperto/chiuso, distanza microfoni) |
| Delay, riverbero | `hep.delay` (Digital, Tape, Analog, Multitap, Reverse, Dual; ping-pong, wow/flutter e modulazione sinusoidale + casuale indipendente su L/R, crossfade sui cambi di tempo nei modelli digitali e glide su nastro/analogico, interpolazione Hermite, feedback fino al 110 % con limiter nel loop, banda BBD che scende con il tempo, ducking con soglia e rilascio, width), `hep.reverb` (FDN a 16 linee: Room, Hall, Plate, Spring, Ambient, Shimmer; decay in secondi, Bass Decay con crossover, modulazione della coda casuale, ducking). Su entrambi il Mix tiene il dry a unità fino al 50 % (50 % = dry e wet pieni), Kill Dry lo toglie per i loop in parallelo |
| Pitch e utilità | `hep.pitch` (octaver / pitch shift), `hep.autotune` (correzione su tonalità e scala, da naturale a robotica), `hep.tuner`, `hep.gain`, `hep.pan` |
| Synth | `hep.synth`, due sorgenti, da sole o insieme. *Oscillatori* (lead, linee di basso; monofonico): un pitch tracker veloce (YIN su fs/4, stima ogni 2,7 ms: nota pronta in ~24 ms su un Mi basso, ~15 ms su un Mi cantino) suona due oscillatori anti-aliasing (dente di sega, quadra, triangolo, sinusoide) con intervallo e detune, sub e rumore; legati, slide e bending muovono l'intonazione senza ripartire (glide). *Chitarra* (pad, accordi; polifonico): il tuo segnale livellato, con ottava sotto, ottava sopra e squadratura; parte sulla pennata, senza aspettare il pitch. Poi per entrambe: filtro risonante PB 24/PB 12/passa-banda/passa-alto con inviluppo e key track, ADSR (o, con *Dinamica corda*, il decadimento naturale della corda), dinamica dalla forza della pennata, LFO (vibrato che cresce dopo la pennata, wobble sul filtro), ensemble da string machine che rende stereo l'uscita. `level` (synth) e `dry` (chitarra), −60 dB = spento. Va messo su un segnale pulito, prima del drive. `./start.sh fx-synth --play` |
| Routing | `hep.split` (manda il segnale a 2–8 rami paralleli, mono o stereo), `hep.mix` (somma i rami, ognuno col suo livello da −60 dB = muto a +12 dB, più il livello d'uscita); config `branches` e `channels`, la porta del ramo b, canale c è `b × channels + c` |

Gli effetti "stereo" (limiter, flanger, phaser, tremolo) hanno due ingressi: per una sorgente mono collega la stessa uscita a entrambi.

Stereo: sono i cavi a decidere. Un blocco con un solo ingresso diventa stereo da solo quando gli arriva anche il lato destro (porta 1), senza configurazione; `"config": { "channels": N }` resta per i casi espliciti. Nell'editor ogni blocco mostra come gira, M (mono), S (stereo) o M→S (è lui a creare lo stereo), e i cavi stereo sono disegnati con due linee, sinistra e destra; in libreria M/S indica i blocchi che seguono l'ingresso. Gate, compressore, drive, cassa, EQ, wah, pitch e tuner girano in dual mono (stessi parametri sui due lati; il meter GR mostra il più profondo). Chorus, delay, riverbero e rotary tengono stereo il segnale dry e calcolano l'effetto dall'ingresso (il chorus su ciascun lato, delay e riverbero/rotary dalla somma L+R). Pan su una coppia diventa un bilanciamento. L'editor lo fa da solo: un blocco che rende stereo un tratto mono porta il lato destro fino alle uscite, allargando i blocchi a valle; toglierlo li riporta mono. Tempo globale: il grafo ha un `"tempo"` in BPM (default 120) che si cambia dal vivo con `tempo.set`; chorus, flanger, phaser e tremolo (LFO), delay (tempo) e riverbero (pre-delay) hanno `sync` + `division` (1/1 … 1/16, puntati e terzine). Il parametro `model` è sempre il primo del blocco; cambiare modello fa una dissolvenza di pochi ms, senza click. Catene parallele: *Parallelo* (libreria, categoria Instradamento) trascinato su un cavo mette uno split (`hep.split`, copia il segnale su 2–8 rami) e un mix (`hep.mix`, li somma con un livello per ramo, −60 dB = muto, più il livello d'uscita); ogni ramo è un cavo a sé, i rami vuoti hanno un segnaposto su cui trascinare i blocchi, l'inspector aggiunge e toglie rami. Eliminare split o mix toglie il parallelo tenendo tutti i blocchi, in serie. I rami si sommano senza compensazione di latenza (il motore avvisa quando differiscono). Qualsiasi blocco del grafo si sposta trascinandolo su un altro cavo, con i suoi parametri e file. Preset dei blocchi: in cima all'inspector e all'editor di ogni blocco un selettore offre una ventina di preset di fabbrica per tipo (ampli, cassa, drive, EQ, wah, compressore, gate, limiter, pitch, tremolo, chorus, flanger, phaser, rotary, delay, riverbero, synth; dati in `ui/presets/`, nomi tradotti in `ui/locales/<lingua>/presets-*.js`, controllati da `node ui/tools/preset-check.js --catalog <catalogo>`) e i tuoi: *Salva* memorizza le impostazioni correnti del blocco (anche i file IR/NAM) con un nome, nel motore (`presets/blocks` accanto alla libreria, `--presets DIR` per un'altra cartella); un asterisco indica che hai cambiato qualcosa dopo averlo scelto. Libreria rig: il pulsante *Rig* in alto apre 100 catene complete pronte (88 per chitarra, 12 per basso, 16 stili dal pulito al metal, ambient, acustica e synth; un quarto con percorsi paralleli: wet/dry, due ampli, due casse, stereo). L'ordine dei blocchi e i valori seguono i banchi di fabbrica dei multieffetto più diffusi; ogni rig parte dai preset dei blocchi e finisce con un Gain che porta tutti i rig allo stesso volume. Caricarne uno sostituisce il grafo (chiede conferma) e il suo nome compare in alto: il grafo ha un `"name"` facoltativo (al massimo 64 byte). Dati in `ui/rigs/`, nomi in `ui/locales/<lingua>/rigs.js`, controllati da `node ui/tools/rig-check.js --catalog <catalogo> [--out cartella]`. Per provarli uno alla volta c'è un preset per effetto, `configs/graphs/fx-<nome>.json`: `./start.sh fx-chorus --play`.

```sh
# Senza strumento: riff DI sintetico, passato nella catena
python3 tools/make_di_riff.py demo/di-riff.wav
dsp-cli render configs/graphs/guitar-rig.json demo/di-riff.wav demo/guitar-rig.wav
afplay demo/guitar-rig.wav

# Senza interfaccia, dal vivo: riff in loop su cuffie/altoparlanti, si apre l'editor
./start.sh guitar-rig --play                # oppure: ./start.sh guitar-rig --play mio-di.wav

# Con l'interfaccia: chitarra nell'ingresso 1 (Hi-Z/Inst), cuffie o monitor su Main 1/2
dsp-cli serve configs/graphs/guitar-rig.json        # poi apri l'indirizzo "editor" stampato da serve
dsp-cli run configs/graphs/guitar-rig.json          # solo audio, senza UI
```

Preset: `guitar-rig.json` (gate + compressore + crunch + cassa + delay ping-pong + riverbero, stereo dal delay in poi), `guitar-clean-ambient.json` (pulito, delay ping-pong, riverbero ampio).

## UI e protocollo

```sh
$CLI serve configs/graphs/b0-gain-8x8.json --sim yes   # engine + WebSocket su 127.0.0.1:8787, audio simulato
# poi apri nel browser uno degli indirizzi che serve stampa (contengono il token di sessione):
# ui/editor/index.html?ws=127.0.0.1:8787&token=…   editor: grafo, libreria, inspector, meter
# ui/dev/index.html?ws=127.0.0.1:8787&token=…      console di sviluppo: tutti i pannelli generati
```

`./start.sh` apre l'editor; con `HEP_UI=dev ./start.sh …` apre la console.

Nell'editor: trascina un blocco dalla libreria su un cavo per inserirlo, oppure cliccalo per aggiungerlo dopo il blocco selezionato; Canc rimuove il blocco selezionato. Doppio clic su un blocco (o "Editor" nell'inspector) apre il suo editor completo: modelli, visualizzazione dal vivo (curva del compressore con storia GR, risposta di EQ/phaser/flanger, LFO, curva e armoniche del drive, inviluppo del riverbero, timeline delle ripetizioni del delay sulla griglia del tempo, rotori), meter, tutte le manopole e opzioni, confronto A/B e reset. In testa al grafo c'è il tempo globale: +/− (Maiusc = 5 BPM), TAP o il tasto T. Le manopole si muovono trascinando in verticale (Maiusc = fine), con la rotella o con le frecce; doppio clic = valore di default. Ogni modifica al grafo passa da `graph.load`: se il motore la rifiuta non cambia nulla e l'editor mostra il motivo. "Esporta" salva il grafo corrente (con i valori dei parametri) come JSON, "Apri…" lo ricarica.

Lingue: l'interfaccia è in inglese e italiano (pulsanti EN/IT nell'header, oppure `?lang=en`); i testi stanno in `ui/locales/<lingua>/`, vedi [docs/i18n.md](docs/i18n.md) per aggiungerne una.

Test dell'interfaccia (modifica del grafo, visualizzazioni, completezza delle traduzioni): `node --test ui/editor/test/*.test.js`.

Senza `--sim` usa il device reale, con le stesse opzioni di `run`; se nessun device va bene parte in simulazione. Il pulsante *Audio* dell'editor cambia uscita, ingresso, frequenza e buffer mentre suona: il motore ricompila il grafo per il nuovo stream e i parametri restano quelli che hai. La simulazione è uno dei device della lista. Specifica: [docs/protocol/ui-engine-v1.md](docs/protocol/ui-engine-v1.md). Design di riferimento: [docs/design/](docs/design/README.md).

## Formato del grafo (v1)

Le porte sono canali mono indicizzati da 0 (la UI li mostra da 1). Più connessioni sullo stesso ingresso vengono sommate, ciascuna con il proprio `gainDb` esplicito: nessuna somma implicita a +6 dB. I cicli sono vietati.

```json
{
  "version": 1,
  "io": { "inputs": 1, "outputs": 2 },
  "nodes": [
    { "id": "input-trim", "type": "hep.gain", "params": { "gain_db": -3 } },
    { "id": "pan", "type": "hep.pan", "params": { "pan": 0 } }
  ],
  "connections": [
    { "from": "in:0", "to": "input-trim:0" },
    { "from": "input-trim:0", "to": "pan:0" },
    { "from": "pan:0", "to": "out:0" },
    { "from": "pan:1", "to": "out:1" }
  ]
}
```

## Struttura

```text
core/dsp/        hep_dsp      kernel DSP header-only, solo STL
core/engine/     hep_engine   nodi, compilatore del grafo, engine real-time
core/audio/      hep_audio    modello device, negoziazione, profili I/O, routing RT
core/control/    hep_control  documenti JSON, catalogo, profili (mai sul thread audio)
backends/offline/             WAV I/O e render senza device
backends/coreaudio/           macOS CoreAudio HAL (enumerazione + IOProc full duplex)
configs/devices/              profili I/O condivisi (facoltativi)
apps/dsp-cli/                 CLI (serve: WebSocket, simulatore audio)
ui/lib/hep-client.js          client JS del protocollo (nessun build)
ui/editor/                    editor (design Main): grafo, libreria, inspector
ui/locales/<lingua>/          testi dell'interfaccia (ui.js) e dei blocchi (nodes.js)
ui/dev/                       console di sviluppo
docs/design/                  export Claude Design e requisiti derivati
configs/graphs/               grafi di esempio
tests/unit/                   GoogleTest
```

## Licenza

Codice disponibile con la [PolyForm Noncommercial License 1.0.0](LICENSE.md): libero per uso personale, studio, ricerca e progetti non commerciali. Per un uso commerciale serve una licenza separata dall'autore; vedi [NOTICE.md](NOTICE.md). Le librerie di terze parti mantengono le loro licenze ([docs/THIRD_PARTY.md](docs/THIRD_PARTY.md)).
