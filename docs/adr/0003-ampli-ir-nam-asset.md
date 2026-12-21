# ADR-0003 — Ampli simulati, IR e NAM: asset nel grafo

- **Stato:** Accettata
- **Data:** 2026-12-21
- **Requisiti:** spec §5.1, §5.2; [engine-analysis.md](../architecture/engine-analysis.md) §3.4, §4.6, §5
- **Dipende da:** [ADR-0001](0001-stack-linguaggio-librerie.md) (librerie del core)

## Contesto

Il drive va dritto nel simulatore di cassa a filtri: manca l'ampli, e mancano i due modi standard di suonare con catture reali, le risposte all'impulso (IR) delle casse e i modelli neurali NAM. IR e NAM sono **file** scelti dall'utente: il grafo, finora fatto solo di numeri, deve poterli citare, il motore deve caricarli fuori dal thread audio e il preset deve restare portabile tra Mac, plugin e hardware.

## Decisione

### Tre blocchi nuovi

| Blocco | Cosa fa | Note |
|---|---|---|
| `hep.amp` | Ampli simulato: preamp a valvole a stadi, tone stack passivo (bass/mid/treble), finale push-pull con presence, depth e sag | Modelli generici (Clean, Chime, Crunch, Lead, High Gain, Bass), nessun marchio. 2× oversampling come il drive. Livello 0 dB ≈ volume del bypass |
| `hep.ir` | Cassa da IR: convoluzione a latenza zero (testa diretta + coda FFT partizionata, PFFFT) | IR fino a 2 s, ricampionata al caricamento (r8brain). Mix, livello, low/high cut. Senza IR passa il segnale com'è |
| `hep.nam` | Modello neurale NAM (A1 e A2) via NeuralAmpModelerCore | Input/output calibrati dai metadati del modello; a una frequenza ≠ quella del modello, ricampionatore interno con latenza dichiarata. Senza modello passa il segnale com'è |

### Asset nel grafo

- Un nodo cita i suoi file in `"assets": { "<slot>": "sha256:<hex>" }`. Il descrittore del tipo elenca gli slot (`assets: [{ id, kind: "ir" | "nam", name, description }]`), così la UI genera il selettore da sola, come per i parametri.
- Gli asset sono **content-addressed**: l'id è l'hash SHA-256 del file. Lo stesso preset trova lo stesso file su ogni macchina che lo ha importato; un file cambiato è un altro asset.
- `hep_engine` non legge file: `compileGraph` riceve un `AssetResolver` e passa alle factory gli asset già decodificati (`NodeAssets`). La lettura, la validazione e l'indice stanno in `hep_control` (`AssetStore`), come prevede l'analisi (§4.6).
- Cambiare file = ricompilare il grafo (stesso percorso dello scambio di grafo di oggi). Caricamento, ricampionamento e warm-up avvengono sul control thread durante la compilazione; il thread audio non alloca e non apre file.
- Archivio: una cartella per installazione (`--assets DIR`; default `~/Library/Application Support/Hephaestus/assets` su macOS, `$XDG_DATA_HOME/hephaestus/assets` altrove), con `<hash>.wav|.nam` e un `index.json` di metadati (nome originale, tipo, durata, canali, frequenza, metadati NAM).
- Protocollo: `asset.list` e `asset.import` (file in base64, limiti di dimensione e validazione prima di scrivere su disco), più il messaggio `assets` quando l'archivio cambia. CLI: `dsp-cli asset import|list`.

### Contenuti

Nessuna cattura di terzi inclusa nel prodotto (licenze). Gli IR "di fabbrica" si generano dalle casse a filtri del motore; i modelli NAM li importa l'utente (es. TONE3000). Nei test si usano i modelli di esempio di NeuralAmpModelerCore (MIT).

## Alternative scartate

- **Percorso del file nel preset:** non portabile tra macchine e verso l'hardware; si rompe spostando un file.
- **Caricamento nel thread audio o lazy al primo `process()`:** alloca e blocca nel callback.
- **FFTConvolver come convolutore di produzione:** l'ADR-0001 lo tiene solo come riferimento nei test; la stessa FFT (PFFFT) su Mac e Linux dà golden identici.

## Conseguenze

- `NodeSpec` e `NodeDescriptor` guadagnano gli asset; il catalogo e il formato del grafo crescono in modo compatibile (un grafo senza asset resta valido).
- Le factory dei nodi possono ricevere gli asset; quelle esistenti restano invariate.
- Il costo CPU di NAM va misurato sull'hardware (A2-Lite è la variante prevista per il Pi 5).
