# Shared I/O profiles

Any interface works without a profile: the logical ports (8×8 reference
layout, specification §4) take the real channels in order. Only profiles shared
by the project go here, for example the one for the dedicated hardware when
its wiring differs from the reference order.

Personal profiles (a specific interface, recognized by UID) are created with
`dsp-cli profile save` and live in `~/Library/Application Support/Hephaestus/devices`
(Linux: `~/.config/hephaestus/devices`); they take precedence over these.

Format: see `core/control/include/hep/control/device_json.hpp`. Example:

```json
{
  "version": 1, "id": "guitar-on-in3", "name": "Guitar on input 3",
  "match": { "nameContains": "UMC404HD" },
  "inputs":  [ { "port": 0, "channel": 2 }, { "port": 2, "channel": null } ]
}
```
