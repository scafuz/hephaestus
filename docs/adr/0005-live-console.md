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
a show cannot work that way. A graph also holds a bounded number of nodes
(64 then, 320 now), and a console made of generic blocks (gain, EQ, comp, pan, a mix per bus) would need
hundreds.

## Decision

### Fixed topology, everything a show touches is a parameter

A show is an ordinary graph built from three console nodes plus the existing
effects:

| Node | Role | I/O |
|---|---|---|
| `hep.strip` | input channel: trim, polarity, HPF, gate, compressor (internal or external key), 4-band EQ, pan, fader, mute | in: audio, key, and with config `stereo` the right side · out: main L/R, sub 1–S L/R, send 1–F L/R, direct (config `subs`, `sends`: 0–8, default 4; `stereo`: 0 or 1) |
| `hep.bus` | stereo bus: subgroup, FX return, main: compressor, 4-band EQ, balance, fader, mute | in: L/R (summed), key · out: to main L/R, direct L/R |
| `hep.matrix` | rows (buses, up to 18) × outputs: crosspoint levels, output level, delay, mute | in: rows · out: outputs |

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
the strip editor in an overlay (phase 3); a drawer with the setup, matrix,
sidechain and FX / aux tabs. The RIG and LIVE headers link to each other.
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
3. A flexible console (show `version` 2). A new show is empty (main,
   limiter, matrix); the operator adds channels (up to 48), subgroups (up to
   8) and buses (up to 8) in the Setup drawer. Each bus has a `type`: an FX
   engine (reverb, delay, chorus) or `aux`, a monitor mix with no engine whose
   sends start pre-fader and feed the return directly. Strips are built with
   the console's subgroup and bus counts, the matrix has 2 + S + F rows. A
   layout change is a rebuild (`HepLiveLayout.change`): node ids, strip
   parameters, crosspoints (by row key), snapshot values and key routes move
   with the item they belong to, so removing channel 1 moves channel 2 down
   with its settings. Snapshots store only the parameters the console uses.
   Graph limits grew to 320 nodes and 4096 connections for 48-channel shows.
   Editing moves from a side panel to the RIG's block editor in an overlay,
   with a chain bar (input, inserts, strip, key; bus engine and return) and
   the controls folded by group; inserts are any mono RIG effect, up to four,
   NAM and IR included (their file is picked from the library in the chain
   bar). A rebuild carries each node's files and bypass along with its values.
   Channels are mono or stereo (a keyboard, a stereo outboard return): a
   stereo channel plays an input pair (IN 3-4) through a stereo strip, whose
   gate and compressor follow the louder side, whose pan is a balance and
   whose direct out (keys, the matrix) is the mono sum; its inserts run in
   stereo. The Setup chooses it when adding channels and on each channel.
   The engine remembers the last audio setup per device (`--audio-settings`,
   `audio-live.json` for LIVE, `audio.json` for the RIG).
4. USB inputs and outputs once the hardware is a USB audio device; the 800×600
   device screen; mobile.

## Consequences

- A show is a few large nodes: the RIG inspector can open them, but the LIVE
  page is the way to use them.
- The matrix declares all its crosspoints whatever its size (like `hep.mix`),
  so the parameter list does not depend on the config.
- Sub-to-channel keys would close a loop in the graph; phase 2 decides how
  (a one-block delayed key).
