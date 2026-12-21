# Profili I/O condivisi

Qualsiasi interfaccia funziona senza profilo: le porte logiche (schema di
riferimento 8×8, specifica §4) occupano i canali reali in ordine. Qui vanno solo
profili condivisi dal progetto, per esempio quello dell'hardware dedicato quando
il suo cablaggio differirà dall'ordine di riferimento.

I profili personali (una specifica interfaccia, riconosciuta per UID) si creano con
`dsp-cli profile save` e stanno in `~/Library/Application Support/Hephaestus/devices`
(Linux: `~/.config/hephaestus/devices`); hanno la precedenza su questi.

Formato: vedi `core/control/include/hep/control/device_json.hpp`. Esempio:

```json
{
  "version": 1, "id": "chitarra-su-in3", "name": "Chitarra sull'ingresso 3",
  "match": { "nameContains": "UMC404HD" },
  "inputs":  [ { "port": 0, "channel": 2 }, { "port": 2, "channel": null } ]
}
```
