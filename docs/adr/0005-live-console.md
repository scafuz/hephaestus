# ADR-0005 — Hephaestus LIVE: a mixing console built on the graph

- **Status:** Accepted
- **Date:** 2026-12-26
- **Requirements:** spec §7 (control and interface), README "Hephaestus LIVE"
- **Design:** Claude Design canvas, boards "Live · console outboard" and "Header Rig e Live"

## Context

RIG is a multi-effect: one chain of blocks, edited block by block. LIVE is the
other edition: an outboard console for shows. Its design has input channels
(trim, HPF, gate, compressor, 4-band EQ, insert, four FX sends, pan, fader,
mute, solo, subgroup assigns), four stereo subgroups, four FX engines with
their returns, a main bus with a limiter, a mix matrix feeding every output
with its own level and alignment delay, sidechain keys, sends-on-fader layers
and snapshots recalled with GO.

The engine replaces a graph as a whole: every node of a new graph starts from
scratch, so reverb tails stop and envelopes restart. A console touched during
a show cannot work that way. A graph also holds at most 64 nodes, and a
console made of generic blocks (gain, EQ, comp, pan, a mix per bus) would need
hundreds.

## Decision

### Fixed topology, everything a show touches is a parameter

A show is an ordinary graph built from three console nodes plus the existing
effects:

| Node | Role | I/O |
|---|---|---|
| `hep.strip` | input channel: trim, polarity, HPF, gate, compressor (internal or external key), 4-band EQ, pan, fader, mute | in: audio, key · out: main L/R, sub 1–4 L/R, FX send 1–4 L/R, direct |
| `hep.bus` | stereo bus: subgroup, FX return, main: compressor, 4-band EQ, balance, fader, mute | in: L/R (summed), key · out: to main L/R, direct L/R |
| `hep.matrix` | rows (buses) × outputs: crosspoint levels, output level, delay, mute | in: rows · out: outputs |

Every strip is wired to every subgroup, to main and to every FX engine once
and for all; assigns, sends, faders, mutes and matrix crosspoints are
parameters, smoothed in the nodes. A show never recompiles while it plays,
so nothing clicks and no tail is cut. An 8-channel show is 23 nodes, a
16-channel one 31.

Structure changes (number of channels, key sources, FX engine type) do
recompile: they belong to the soundcheck, and the editor says so.

### The show is a graph with a `ui` object

The graph document gains an optional `ui` object that the engine keeps and
returns untouched (at most 1 MiB). LIVE stores there the console: channel
names, colours and sources, bus names, output names, the snapshots. A show is
therefore saved, loaded and recalled by program change like any rig (rig
library, MIDI), and the RIG editor still opens it as a plain graph.

### Snapshots are batches of parameters

A snapshot keeps the values of the mix parameters (faders, mutes, pans,
sends, assigns, EQ and dynamics, matrix). GO asks the engine to recall it
(`snapshot.recall`): the engine applies the values that differ in one go, the
nodes glide to them, every client gets one `params` message. (`param.batch`
remains for the page's own batches, such as solo.)

### Solo

Solo in place: soloing a channel cuts the others through each node's `cut`
parameter, which is never part of a snapshot and leaves the channel's own
mute alone.

### Two apps

Hephaestus (the rig editor) and Hephaestus LIVE are two separate desktop apps
built from the same sources (`apps/desktop`, target `hephaestus-live-app`
with `HEP_EDITION_LIVE`): their own name, bundle id, icon, window and start
page, each shipping only its own page plus the few editor files LIVE borrows
(style, icons, widgets, MIDI panel). Each keeps its own library (`rigs` or
`shows`) and MIDI settings, so a rig never shows up in LIVE nor a show in the
RIG; neither page links to the other. Releases ship one installer per app.

### The LIVE page

`ui/live/` is a second page on the same engine and protocol, with the LIVE
accent (plasma blue): header with the show, snapshot and GO; the strip bank;
the selected channel (chain, compressor curve, EQ curve, sends, key); the
matrix, sidechain and FX tabs. The RIG and LIVE headers link to each other.
Console nodes are hidden from the RIG block library.

## Phases

1. **Now:** the three nodes; `ui` in the graph; `param.batch`; the LIVE page
   with strips, selected channel, sends on fader, snapshots, matrix, FX
   engines; a default show built for the interface's inputs and outputs.
2. Sidechain keys and ducking from the sidechain tab; editing the FX engines
   and inserts; MIDI for LIVE (snapshot by program change, faders by CC);
   channel naming and colours from the page.
   Keys, inserts and FX engines change the wiring: the page rebuilds the
   graph (`HepLiveModel.reshape`) keeping every node that stays with its
   type, so they are soundcheck operations. Inserts are nodes `chN_iK`
   between the input and the strip; a key is a connection from a channel's
   direct out to the strip's or bus's key input; names, colours, keys,
   inserts and engine choices live in the show (`ui`).
   Snapshots are recalled by the engine (`snapshot.recall`, MIDI actions
   `snapshot`, `snapshot.next`, `snapshot.prev`), which reads them from the
   `ui` object, so a foot controller works with no page open.
3. USB inputs and outputs once the hardware is a USB audio device; the 800×600
   device screen; mobile.

## Consequences

- A show is a few large nodes: the RIG inspector can open them, but the LIVE
  page is the way to use them.
- The matrix declares all its crosspoints whatever its size (like `hep.mix`),
  so the parameter list does not depend on the config.
- Sub-to-channel keys would close a loop in the graph; phase 2 decides how
  (a one-block delayed key).
