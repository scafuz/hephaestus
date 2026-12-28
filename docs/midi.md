# MIDI

Hephaestus listens to every MIDI input port of the computer: USB foot
controllers, USB-MIDI interfaces with DIN sockets (for a Behringer FCB1010 or
any 5-pin controller), keyboards. A controller can bypass blocks, move any
automatable parameter, recall rigs with program changes and tap the tempo.
Everything is set up from the editor's **MIDI** panel; this page is the
reference.

## Ports and channels

- Every input port is opened as soon as it appears; plugged and unplugged
  devices are picked up within a second. The panel lists each port with a
  light (connected or not), **Listen** (off = the port is ignored) and a
  **Channel** filter (*All*, or 1–16).
- A mapping has its own channel (or *all*) and, optionally, a port. Mappings
  made with **Learn** take the channel and number of the controller moved,
  from any port: port names change with the USB socket or with a second
  identical device, and a footswitch must keep working on stage. Turn a port
  off to ignore it.
- macOS: CoreMIDI. Windows: WinMM. A WinMM port can be opened by one program
  at a time: close other MIDI software if a port stays disconnected. Linux:
  not yet.

## Mappings

| Message | Actions |
|---|---|
| CC (control change) | parameter, bypass, rig, tap tempo, snapshot GO / back |
| PC (program change) | rig (usually), snapshot, bypass, tap |
| Note on | bypass, rig, tap, parameter toggle |

**Parameter, absolute** (*follow the controller*): the controller's 0–127 is
spread over the knob's travel as the editor shows it (logarithmic for Hz and
ms, steps, enum choices), like the sidechain. The range (in % of the travel)
limits it, and an inverted range (100 → 0) turns the pedal around: a wah's
heel and toe, a volume pedal that goes the other way. **Pickup** waits until
the controller reaches the current value before following it, so a pedal
left at the heel does not make the volume jump after a rig change.

**Parameter, toggle**: each press switches between the two ends of the range.

**Bypass, toggle**: each press turns the block on or off (FCB1010 footswitches
send CC 127 on press and 0 on release, or one value per press: both work).
**Bypass, absolute**: on while the switch is down (CC ≥ threshold), off when
it is released; an inverted range swaps them.

A CC counts as "pressed" at or above the **threshold** (default 64); only the
press acts, never the release.

**Rig**: recalls a rig from the engine's library (below), like opening it.
**Tap tempo**: the average of the last taps (up to four intervals), 30–300 BPM.
**Snapshot** (Hephaestus LIVE, [docs/live.md](live.md)): recalls snapshot N of
the show that is loaded; **GO** the next one, **back** the previous one. The
engine applies them itself, so they work with no page open. Without a show, or
past the last snapshot, nothing happens.

## Program changes and the rig library

Program changes recall rigs saved in the engine's library, not the factory
rigs of the editor: press **Save as** in the header and type a name to store
the current rig (with its bypasses and values; **Save** then updates it), or
press **To library** on a factory rig in the rig library. The library keeps up
to 10,000 rigs. Then add *Program change → rig* in the MIDI panel.

**Numbering.** The editor shows program numbers 1–128, as foot controllers and
most manuals do. On the wire and in the settings file they are bytes 0–127:
the panel's *PC 1* is byte 0. Bank select (CC 0 / CC 32) before a program
change is tracked per port and channel; a mapping can require a bank in the
file (`"bank"`), the panel does not set it.

## The settings file

Saved by the engine on every change as `midi.json` in the user folder
(macOS `~/Library/Application Support/Hephaestus`, Windows
`%APPDATA%\Hephaestus`, Linux `~/.config/hephaestus`; `dsp-cli serve
--midi-settings FILE` picks another). Rigs are saved next to the block presets, in `presets/rigs`
(`--rigs DIR`). Defaults are omitted.

```json
{
  "version": 1,
  "ports": [ { "port": "UM-ONE", "enabled": true, "channel": 1 } ],
  "mappings": [
    { "message": "cc", "number": 20, "channel": 1, "action": "bypass", "node": "drive1", "mode": "toggle" },
    { "message": "cc", "number": 27, "action": "param", "node": "wah1", "param": "position", "range": [127, 0], "pickup": true },
    { "message": "pc", "number": 11, "action": "rig", "rig": "Clean" },
    { "message": "cc", "number": 64, "action": "tap" }
  ]
}
```

| Field | Values |
|---|---|
| `port` | port name; omitted = any port |
| `channel` | 1–16; omitted = any channel (a port's `channel` 0 = all) |
| `message` | `cc`, `pc`, `note` |
| `number` | 0–127 (bytes: PC 0 is the panel's PC 1) |
| `bank` | optional, 0–16383 (CC 0 × 128 + CC 32) |
| `action` | `param` (`node`, `param`), `bypass` (`node`), `rig` (`rig`), `tap`, `snapshot` (`snapshot`: 1–999), `snapshot.next`, `snapshot.prev` |
| `mode` | `absolute` (default) or `toggle` |
| `range` | `[lo, hi]` on the 0–127 travel scale; default `[0, 127]` |
| `threshold` | 0–127, default 64 |
| `pickup` | boolean, default false |

At most 512 mappings. A mapping whose block or parameter is not in the
current rig does nothing until a rig that has it is loaded. The engine's
protocol for the panel (`midi.*`, `rig.*`) is in
[protocol/ui-engine-v1.md](protocol/ui-engine-v1.md).

## FCB1010 notes

With the factory firmware each footswitch sends a program change and can
send up to two CCs; the two expression pedals send a CC each. A practical
setup: program changes recall rigs, footswitch CCs bypass blocks (toggle),
pedal A on a wah's position or a volume (with pickup), pedal B on a delay
mix. Use one MIDI channel for the FCB and set it on the port.

## Not yet

MIDI OUT (program changes to an amp or other pedals on a rig change),
mappings stored per rig, MIDI clock, the Linux backend and a ready-made
FCB1010 map.
