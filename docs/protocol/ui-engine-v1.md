# Protocollo UI ↔ engine, versione 1

Un solo protocollo per tutte le superfici: app Mac, plugin (WebView), device (display e telefono via `dspd`), console di sviluppo. Messaggi JSON di testo. Il trasporto oggi è WebSocket locale (`dsp-cli serve`); nel plugin sarà il bridge della WebView, con gli stessi messaggi.

Codice: `core/control/include/hep/control/protocol.hpp` (handler, senza rete), `ui/lib/hep-client.js` (client JS), `ui/dev/index.html` (console di riferimento, pannelli generati), `ui/editor/` (editor dal design: modifica il grafo con `graph.load`).

## Principio: i moduli si descrivono da soli

Ogni blocco (nodo) pubblica un **descrittore** con parametri, gruppi, curve, unità, porte e meter. La UI non conosce in anticipo nessun effetto:

- **pannello generato**: la UI costruisce i controlli dal descrittore. Un nuovo effetto o un parametro aggiunto compare senza toccare UI né protocollo;
- **pannello disegnato** (Claude Design): un pannello dedicato per un tipo (`"hep.comp"`, `"hep.delay"`…) usa gli stessi dati. Range, curva, formattazione e default vengono dal descrittore, non sono copiati nel pannello. Se il descrittore ha un parametro che il pannello non disegna, la UI lo mostra comunque in una sezione "Altro".

Gli `id` di parametri, meter e tipi sono stabili: preset e mapping MIDI li referenziano. Un cambio incompatibile dei parametri di un modulo incrementa `version` nel descrittore, e i preset vengono migrati.

## Connessione

Dopo la connessione il server invia, in ordine: `hello`, `catalog`, `setup`, `graph`. Poi `telemetry` a circa 15 Hz.

Sicurezza:
- il server ascolta solo su `127.0.0.1`;
- l'header `Origin` deve essere locale: assente, `null`/`file://` oppure `http(s)://localhost|127.0.0.1|[::1]`;
- serve un **token di sessione** nell'URL di connessione (`ws://127.0.0.1:8787/?token=…`). Il server lo genera a ogni avvio e stampa l'indirizzo completo della console; con `--token` lo si fissa, per esempio per un prototipo Claude Design. Il solo controllo dell'Origin non basta: un iframe sandbox si presenta come `null`, e qualsiasi pagina servita su un'altra porta locale è "localhost";
- messaggi da 256 KiB al massimo, 8 connessioni, coda in ingresso limitata in byte (il client che la satura viene chiuso), grafi fino a 64 nodi e 1024 connessioni. La telemetria salta i client che non leggono, mentre le risposte essenziali a un client bloccato chiudono la connessione;
- i client nativi (senza `Origin`) non hanno altra autenticazione oltre al token: non esporre il server in rete.

## Richieste e risposte

Ogni richiesta può avere un `id` (intero o stringa). La risposta lo riporta in un messaggio `ack` o `error`.

```json
{ "type": "error", "id": 7, "code": "unknown_param", "message": "…", "diagnostics": [ … ] }
```

Codici d'errore: `bad_request`, `unknown_type`, `unknown_node`, `unknown_param`, `invalid_value`, `invalid_graph`, `busy`, e per gli asset `invalid_asset`, `too_large`, `io_error`, `unsupported` (server senza archivio).

### Client → server

| type | Campi | Effetto |
|---|---|---|
| `param.set` | `node`, `param`, `value` (numero, unità reali) | Il valore viene limitato al range e quantizzato (`step`, bool, enum); `ack.value` riporta quello applicato. Tutti i client ricevono `param`. |
| `graph.load` | `graph` (documento grafo v1) | Validazione e compilazione fuori dal thread audio, poi sostituzione atomica. Se fallisce non cambia nulla e si riceve `error` con `diagnostics`. Se riesce, tutti i client ricevono `graph`. |
| `get` | `what`: `hello`, `catalog`, `setup`, `graph`, `assets` o `presets` | Rinvia il documento. |
| `asset.import` | `name` (nome del file, decide il tipo: `.wav` = IR, `.nam` = modello NAM), `data` (il file in base64), opzionali `category` (un percorso dell'albero, es. `cabinets/guitar/4x12`) e `collection` (la raccolta, es. il pacchetto d'origine), `origin` (oggetto di stringhe per l'attribuzione: `source`, `url` solo https, `creator`, `license`, `title`; altre chiavi scartate) | Il file viene validato prima di essere scritto: IR mono o stereo fino a 10 s, NAM con architettura e pesi; al massimo 32 MB. L'`ack` porta `asset` ed `existed` (lo stesso file c'era già: stesso id). Se il file c'era già, `category`/`collection` riempiono solo i campi vuoti. Categoria sconosciuta: `invalid_category`. Tutti i client ricevono `assets`. |
| `asset.update` | `asset` (id), opzionali `name`, `category` (`""` = da archiviare), `collection` | Rinomina o sposta: il file non cambia, quindi i preset che lo citano restano validi. Errori: `not_found`, `invalid_category`, `invalid_name`. L'`ack` porta `asset`; tutti ricevono `assets`. |
| `asset.remove` | `asset` (id) | Cancella file e voce. Rifiutato con `in_use` se il grafo corrente lo usa (i preset salvati che lo citano non si caricheranno più). Tutti ricevono `assets`. |
| `asset.list` | | Rinvia `assets`. |
| `preset.save` | `nodeType`, `name` (1–64 caratteri, spazi ai bordi tolti), `params` (oggetto id → numero, unità reali; enum = indice), opzionale `assets` (slot → `sha256:…`) | Salva un preset utente di un blocco, cioè un punto di partenza al posto dei default. Lo stesso nome lo sostituisce. Controllato col descrittore del tipo: `unknown_type`, `unknown_param`, `invalid_value` (slot inesistente o id non sha256), `invalid_name`, `too_many` (oltre 256 per tipo), `io_error`; `unsupported` se il server non tiene preset. Tutti ricevono `presets`. |
| `preset.remove` | `nodeType`, `name` | Cancella un preset utente (`not_found` se non c'è). Tutti ricevono `presets`. |
| `preset.list` | | Rinvia `presets`. |
| `telemetry.reset` | | Azzera i contatori di clip e il peak-hold. |
| `tempo.set` | `bpm` | Tempo globale (30–300 BPM, limitato). L'ack porta il valore applicato; a tutti arriva `tempo`. Si salva nel grafo (`"tempo"`, facoltativo, default 120). Il grafo ha anche un `"name"` facoltativo (stringa, al massimo 64 byte senza caratteri di controllo, spazi ai lati tolti) che torna nel messaggio `graph`. |
| `device.list` | | L'`ack` porta `devices` (i documenti dei device come `setup.device`, con in più `commonSampleRates`, le frequenze comuni che offre, in ordine), `current` (uid del device delle uscite), `currentInput` (uid di quello degli ingressi; `""` se gli ingressi vengono da un file) e `inputsFromFile` (percorso o `null`). Il primo è sempre la simulazione, uid `hep.sim`, con le porte del grafo e qualunque frequenza tra 8 e 192 kHz. |
| `device.select` | `device` (uid delle uscite, o `hep.sim`), opzionali `inputDevice` (uid degli ingressi se diverso: i due vengono uniti), `sampleRate` (Hz; `null` o assente = automatica), `bufferFrames` (`null` o assente = quello attuale) | Ferma lo stream, apre quello chiesto, ricompila il grafo corrente (valori live compresi) per la nuova frequenza e il nuovo buffer, riparte. La frequenza è una preferenza: se il device non la offre si usa la più vicina, con una nota. L'`ack` porta `notes` (gli adattamenti fatti); tutti i client ricevono `hello`, `setup` e `graph`. Se non si può aprire: `error` `device_unavailable` con `diagnostics`, e riparte lo stream di prima (o la simulazione). `unsupported` se il server non può cambiare device. |
| `ping` | | `pong` |

Per le manopole il client JS accorpa i `param.set` dello stesso parametro (al massimo uno ogni 16 ms): basta chiamare `setParam` a ogni movimento.

### Server → client

**`hello`**: `protocol`, `server`, `mode` (`live`, `play` con gli ingressi da file, o `sim`), `device`, `sampleRate`, `bufferFrames`. Viene rimandato, con `setup` e `graph`, ogni volta che lo stream cambia: per `device.select`, o perché il device è stato scollegato (si passa alla simulazione) o ha cambiato frequenza (la si segue).

**`assets`**: `assets[]`, i file dell'archivio: `id` (`sha256:…`), `kind` (`ir` o `nam`), `name`, `bytes`, `sampleRate`, per le IR `channels` e `seconds`, per i NAM `metadata` (`architecture`, `version`, `name`, `modeled_by`, `gear_make`, `gear_model`, `gear_type`, `tone_type`, `loudness`, `gain`, `input_level_dbu`, `output_level_dbu`, quando presenti). Arriva nel benvenuto e dopo ogni import.

**`presets`**: `presets`, i preset utente dei blocchi per tipo: `{ "hep.delay": [ { "name", "params", "assets"? } ] }`, ordinati per nome. Arriva nel benvenuto (dopo `assets`) e dopo ogni modifica. Sul disco: un file `<tipo>.json` per tipo nella cartella dei preset (`--presets DIR`, di default `presets/blocks` accanto all'archivio dei file). I preset di fabbrica non passano dal motore: sono nella UI (`ui/presets/`, nomi in `ui/locales/<lingua>/presets-*.js`), e contengono solo i valori diversi dai default, con gli enum per etichetta inglese.

**`catalog`**: `nodeTypes[]`, i descrittori di tutti i tipi disponibili.

```json
{
  "type": "hep.gain", "name": "Gain", "category": "utility", "version": 1,
  "description": "Level, mute and polarity, smoothed",
  "inputs": 1, "outputs": 1, "maxChannels": 16, "inputNames": ["In 1"], "outputNames": ["Out 1"],
  "params": [
    { "id": "gain_db", "name": "Gain", "unit": "dB", "type": "continuous",
      "min": -120, "max": 24, "default": 0, "taper": "linear", "step": 0.1, "decimals": 1,
      "group": "", "smoothingMs": 20, "automatable": true, "description": "Output level; -120 dB is silence" },
    { "id": "mode", "type": "enum", "enumLabels": ["Tape", "Digital"], "min": 0, "max": 1, "…": "…" }
  ],
  "meters": [ { "id": "gr", "name": "GR", "unit": "dB", "kind": "gainReduction", "min": -30, "max": 0 } ]
}
```

- `type`: `continuous`, `bool`, `enum` (valore = indice dell'etichetta) o `trigger` (impulso, es. tap tempo).
- `taper`: `linear` o `log`. Con `log` (frequenze, tempi) la corsa del controllo è logaritmica: usa `Hep.param.toNormalized` / `fromNormalized`.
- `maxChannels`: quanti canali può prendere il nodo (1 = disposizione fissa). Un nodo a un ingresso con `maxChannels` ≥ 2 diventa stereo da solo quando una connessione arriva alla sua porta 1 (il lato destro): sono i cavi a dire mono o stereo. `config.channels` resta accettato e, se c'è, vince sui cavi (es. `channels: 8` per un gain multicanale, `channels: 1` per vietare la porta 1). `inputs`/`outputs` del catalogo restano quelli della configurazione di base.
- `group`: sezione del pannello (`""` = principale, poi per esempio "Tone" o "Advanced"), nell'ordine di dichiarazione.
- `meters`: valori propri del modulo (riduzione di guadagno, cent del tuner…), letti in `telemetry.nodes[id].meters`. `kind` è `level`, `gainReduction` o `value`.
- `assets`: i file che il modulo può usare, `[{ id, name, kind, description }]` con `kind` `ir` o `nam`. Nel grafo un nodo li cita con `"assets": { "<id dello slot>": "sha256:…" }`; un id sconosciuto, di un altro tipo o senza archivio dà un errore su `/nodes/<i>/assets/<slot>` ([ADR-0003](../adr/0003-ampli-ir-nam-asset.md)). Senza il suo file il modulo funziona lo stesso (di solito lascia passare il segnale).

**Sidechain.** Un parametro può seguire il livello d'uscita di un blocco del grafo: sul nodo, `"sidechain": { "<parametro>": { "source": "<id blocco>", "in": [min, max], "out": [min, max] } }`. Il livello della sorgente (il picco, seguito con `attack` e `release` in ms, da 1 a 5000; se mancano valgono 5 e 120) si legge su una scala 0..127, dove 0 = −60 dBFS o meno e 127 = 0 dBFS. La finestra `in` di quella scala si stende su `out`, anch'esso 0..127, che copre la corsa del parametro come la mostra la manopola: curva logaritmica per Hz e ms, scatti, scelte degli enum. Con `out` decrescente l'effetto si inverte. `in` mancante o `out` mancante valgono `[0, 127]`; serve `in[0] < in[1]`. Ogni aggancio ha i suoi tempi: brevi per un parametro che segue ogni nota, lunghi per una transizione morbida. La sorgente può essere a valle del parametro o il blocco stesso: legge allora il livello del blocco audio precedente. Al massimo 64 sidechain per grafo; i trigger non si agganciano. Finché il sidechain c'è, `param.set` su quel parametro aggiorna solo il valore salvato, che torna in vigore quando lo si toglie. Errori su `/nodes/<i>/sidechain/<parametro>`.
- Testi (`name`, `description`, etichette `enumLabels`, `group`, `category`): sempre in inglese, la lingua sorgente. Non vanno mostrati così come sono in un'interfaccia localizzata: la UI li traduce per chiave (tipo, id del parametro, etichetta inglese) con `ui/locales/<lingua>/nodes.js`, vedi [docs/i18n.md](../i18n.md). Gli `id` e le etichette inglesi sono quindi parte dell'API: rinominarli richiede di aggiornare le traduzioni (il test del catalogo lo segnala).

**`setup`**: device negoziato e porte, con `channel: null` se la porta non è collegata su quel device (ADR-0002). In simulazione è un device virtuale con le porte del grafo.

**`graph`**: `generation` e `graph`, il documento corrente con i valori live dei parametri: è quello che si salva in un preset.

**`tempo`**: `bpm`. Il tempo globale è cambiato (tap tempo, ±). I parametri a tempo dei nodi (`sync` + `division`) lo seguono.

**`param`**: `node`, `param`, `value`. Un parametro è cambiato, da qualsiasi client o (in futuro) da MIDI.

**`telemetry`** (~15 Hz):

```json
{
  "type": "telemetry", "t": 1234.5, "generation": 3,
  "inputs":  [ { "peak": -12.1, "rms": -19.8, "hold": -9.0, "clips": 0 } ],
  "outputs": [ … ],
  "nodes": { "comp1": { "in": { … }, "out": { … }, "cpu": { "meanUs": 8.2, "maxUs": 14.0 }, "meters": { "gr": -4.5 } } },
  "engine": { "latencySamples": 24, "blocks": 120000, "nonFiniteSamples": 0 },
  "host": { "running": true, "sampleRate": 48000, "bufferFrames": 32, "budgetUs": 666.7,
            "callbacks": 120000, "overloads": 0, "maxCallbackUs": 41.0 }
}
```

- Livelli in dBFS, con il silenzio a −120. `peak` è il massimo dall'invio precedente; `rms` è calcolato su 300 ms; `hold` tiene il picco per 2 s; `clips` conta i blocchi in clip dall'ultimo reset.
- `cpu` è per nodo: media per blocco e massimo nell'ultimo secondo, in µs.
- `mods` c'è solo sui nodi con parametri agganciati a un sidechain: `{ "<parametro>": valore }`, il valore che il parametro ha ora, in unità del parametro.
- `host.maxCallbackUs` va confrontato con `budgetUs`. I target della spec sono P99.9 ≤ 70 % e massimo ≤ 90 %.

## Provarlo

```sh
CLI=build/macos-arm64-release/apps/dsp-cli/dsp-cli
$CLI serve configs/graphs/b0-gain-8x8.json --sim yes      # senza interfaccia: audio simulato
$CLI serve configs/graphs/b0-gain-8x8.json                # con il device (vedi README, setup audio)
# apri l'indirizzo della console stampato da serve: ui/dev/index.html?ws=127.0.0.1:8787&token=…
```

## Previsto nelle prossime versioni

Messaggi aggiuntivi, che non rompono la v1: preset dell'intero grafo, scene, bypass per nodo con crossfade, mapping e learn MIDI, `profile.save` e la mappatura delle porte dalla pagina Audio, alias delle porte, telemetria di analisi (LUFS, spettro).
