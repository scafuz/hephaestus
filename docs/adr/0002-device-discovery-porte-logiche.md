# ADR-0002 — Scoperta del device audio e porte logiche

- **Stato:** Proposta (da ratificare)
- **Data:** 2026-12-21
- **Requisiti:** SYS-01, SYS-03, SYS-05; spec §2.2, §4

## Contesto

Lo stesso engine e gli stessi preset devono girare su configurazioni I/O diverse: interfaccia USB **4×4** sul Mac di sviluppo, **8×8** sull'hardware dedicato (Pi 5 + HAT, poi Radxa), e in futuro altre interfacce. I canali disponibili vanno scoperti dal driver, non presunti. Un Mac tipico espone anche device solo ingresso, solo uscita, Bluetooth a 16 kHz e così via.

## Decisione

1. **Scoperta reale.** Ogni backend (CoreAudio ora, ALSA in F1) riempie `audio::DeviceInfo` con quello che il driver riporta: canali IN/OUT, frequenze, range di buffer e latenze dichiarate.
2. **Negoziazione condivisa** (`audio::selectDevice`, pura e testata):
   - un solo device full-duplex;
   - aggregate e virtual device solo come ultima scelta, e segnalati;
   - la frequenza richiesta deve essere supportata nativamente, altrimenti errore e **mai** ricampionamento silenzioso;
   - il buffer viene adattato al range del device, con una nota.
3. **Porte logiche stabili.** Grafi e preset usano sempre la numerazione di riferimento di §4 (0 = Guitar Hi-Z 1, 2 = FX Return 1 L, 6 = AUX In L…).
4. **Mappatura automatica, nessuna interfaccia presunta.** L'interfaccia del Mac è arbitraria (UMC404HD, 2×2, 8×8 esterna…). L'ordine delle porte logiche è anche l'ordine di priorità, quindi senza configurazione la porta *i* va sul canale *i* se esiste: ogni interfaccia ottiene per prime le porte più importanti.
4b. **Personalizzazione a strati** (dal meno al più prioritario):
   - profilo per numero di canali, poi per nome (`nameContains`), poi per singolo device (`uid`);
   - override per la sessione: `--map in1=3,out3=none` (numerazione da 1, come sull'interfaccia);
   - un profilo elenca solo le porte che cambiano, le altre restano automatiche; `"channel": null` stacca una porta;
   - `dsp-cli profile save` salva la mappatura corrente come profilo personale legato all'UID, nella cartella utente (`~/Library/Application Support/Hephaestus/devices`, Linux `~/.config/hephaestus/devices`), che ha la precedenza su `configs/devices/`.
   Lo stesso modello servirà alla UI: la pagina di setup mostra porte e canali, e "Salva" chiama lo stesso `profileForDevice` + `saveProfile`.
5. **Degrado esplicito.** Su un device con meno canali le porte mancanti leggono silenzio o vengono scartate. Ogni porta mancante e ogni connessione del grafo che la usa vengono riportate come warning, senza bloccare l'avvio.
6. **Routing real-time** (`audio::PortRouter`): solo puntatori, nessuna copia né allocazione. Le uscite del device che nessuna porta pilota vengono azzerate.
7. **Sicurezza all'avvio** (`audio::SafetyRamp`): uscite in mute per 200 ms, poi fade-in di 300 ms. Lo stream si ferma se il device viene scollegato o se qualcuno ne cambia la frequenza.

## Conseguenze

- Un preset scritto per l'hardware 8×8 gira su qualsiasi interfaccia: su una 4×4 Hi-Z 1/2 e loop FX 1 funzionano, loop FX 2 e AUX sono muti, con warning espliciti; collegando una 8×8 tutto torna disponibile senza toccare nulla.
- La UI riceve dal setup (`streamSetupToJson`) l'elenco delle porte con nome e canale (`null` = non disponibile) e può disattivare visivamente le porte mancanti.
- Il backend ALSA dovrà solo implementare la scoperta e lo stream: selezione, profili e routing sono già condivisi.
- Sul Mac l'apertura dello stream richiede il permesso microfono per il terminale o l'app.
