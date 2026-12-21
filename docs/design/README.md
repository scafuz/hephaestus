# Design UI → requisiti engine

`ui-titanio/` è l'export del progetto Claude Design "Multieffetto DSP — UI titanio" (21/12/2026): 10 artboard con telemetria simulata. Per vederlo: `cd docs/design/ui-titanio && python3 -I -m http.server`, poi apri `Main.dc.html`.

Questo file elenca cosa il design chiede all'engine e cosa manca oggi. È la base per il protocollo UI ↔ engine (E1).

## Coerenze da sistemare nel design

| Punto | Nel design | Decisione engine |
|---|---|---|
| Selettore 4×4 / 8×8 | Interruttore manuale in ogni schermata | L'I/O è **rilevato** (ADR-0002): diventa un indicatore in sola lettura (`N IN · M OUT`), più una pagina "Setup audio" su Mac/plugin (scelta device, mappatura porte, salva profilo). Sul device è fisso 8×8. |
| Nomi uscite 5–8 | Editor: BASS / FOH; Matrice: SEND 2 / AUX | Le porte logiche hanno i nomi di riferimento della spec §4; il preset può dare un **alias** (es. "OUT 5·6 BASS"). |
| Corsie "Catena 1 / FOH / Basso" | Catene lineari con split | L'engine resta un grafo generico; le corsie sono metadati UI salvati nel preset (`ui` nel JSON, ignorato dal compilatore). |

## Cosa serve all'engine, per area

**Già presente:** grafo con somma esplicita in dB, validazione, latenza per nodo, peak per uscita, statistiche callback, setup device con porte/canali (`streamSetupToJson`).

**Telemetria (Editor, Metering, Device, Mobile), ~15 Hz:**
- meter per **ingresso e uscita** di porta: peak, RMS 300 ms, peak-hold 2 s, contatore clip (oggi solo peak delle uscite);
- meter per **nodo**: livello IN/OUT e meter propri del nodo (GR di compressori, nota/cent del tuner) dichiarati nel descrittore;
- **costo CPU per nodo** (µs, P99) e P99.9 del callback, XRUN, latenza di catena;
- sistema: temperatura SoC, carico per core, lock del clock (solo hardware);
- analisi Main (true peak, LUFS short-term, correlazione, spettro 1/3 ottava): calcolate fuori dal thread audio, da un tap.

**Controllo:**
- parametri con unità e testo di visualizzazione ("1/4 · 469 ms"), enum, toggle, bypass per nodo;
- gain e **inversione di fase per connessione** (crosspoint della matrice);
- preset (bank/numero, salvataggio atomico con versione, A/B), **scene A–D**, tap tempo, tuner con mute;
- MIDI: tabella di mapping (sorgente, modo toggle/abs/log, scope preset/globale), MIDI learn, PC/CC in uscita, espressione;
- template di routing (scenari A–E della matrice).

**Più avanti:** sorgenti/destinazioni USB UAC2 (solo hardware), libreria NAM/IR con import nel worker e crossfade, macro DAW e PDC nel plugin.

## Stato dell'editor (`ui/editor/`, artboard Main)

| Parte del design | Stato |
|---|---|
| Barra superiore: sample rate, buffer, latenza, XRUN, NaN, modo, device, carico callback | ✅ dati reali |
| Libreria blocchi (ricerca, categorie, trascina su un cavo) | ✅ dal catalogo |
| Grafo con cavi, meter IN/OUT/GR per blocco, CPU | ✅ (righe che vanno a capo al posto delle corsie) |
| Inspector: manopole, scelte, gruppi, meter propri, CPU e % budget | ✅ dai descrittori |
| Meter delle porte con clip e peak-hold, nomi dal setup | ✅ |
| Preset (nome, banco, salva/A-B), scene A–D, tap tempo | ⏳ serve `preset.*`, scene e tempo globale nel motore; per ora Esporta/Apri JSON |
| Bypass per blocco | ⏳ serve bypass con crossfade nel motore |
| Mapping e learn MIDI | ⏳ serve l'I/O MIDI |
| Latenza per blocco, temperatura SoC, carico per core, lock clock, USB | ⏳ non ancora in telemetria (o solo hardware) |
| Dialog "Editor completo" (artboard Editors): modelli, visualizzazione, meter, manopole/opzioni, A/B, reset, tempo con TAP | ✅ |
| Bypass, preset di blocco e MIDI Learn del dialog; Matrice I/O, Metering, Assets | ⏳ prossime schermate |

Gli effetti del design hanno tutti un nodo (`hep.gate`, `hep.comp`, `hep.limiter`, `hep.eq`, `hep.wah`, `hep.drive`, `hep.amp`, `hep.chorus`, `hep.flanger`, `hep.phaser`, `hep.tremolo`, `hep.rotary`, `hep.delay`, `hep.reverb`, `hep.pitch`, più `hep.tuner`), con i modelli delle finestre Editors per dinamica, drive, modulazioni, delay e riverbero (es. Opto/FET, Tape/BBD, Shimmer). Mancano ancora i modelli di gate, EQ, wah e pitch, e NAM/IR.
