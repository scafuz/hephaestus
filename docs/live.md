# Hephaestus LIVE: the mixing console

Hephaestus LIVE is the console edition: a separate app on the same engine as the RIG
multi-effect, laid out as an outboard mixer for shows. The design and the reasons behind it are in
[ADR-0005](adr/0005-live-console.md).

![Hephaestus LIVE: the strip bank and the drawer](images/live.png)

## Opening it

Hephaestus LIVE is its own app: **Hephaestus LIVE.app** on macOS, **Hephaestus LIVE.exe** on
Windows, with its own icon, window and files. It never opens rigs: its library holds shows
(`presets/shows` in the Hephaestus user folder, next to the RIG's `presets/rigs`) and its MIDI
settings are its own (`midi-live.json`). From source, the target is `hephaestus-live-app`. From the
command line, `./start.sh live` (or `./start.sh live --sim` without an interface) runs the engine
with the same show library and MIDI settings and opens the console in the browser.

**Audio** in the header picks the interface, the sample rate and the buffer, as in the RIG. The
engine remembers the last choice (per device, in `audio-live.json`; the RIG keeps its own in
`audio.json`) and opens it again at the next start; if that interface is not there, it picks one
by itself. The simulation is never remembered.

With no show on the console, the page offers **New show** and **Open show**. *New show* is an
empty console for the interface: main with a limiter and the mix matrix, nothing else. You build
the rest in **Setup** (below). The **Shows** button in the header opens a saved show, deletes one
(two taps) or starts a new one, which replaces the show on the console: save it first.

## Building the console: Setup

The drawer at the bottom has four tabs: **Setup**, **Mix matrix**, **Sidechain** and **FX / Aux**.
A tab opens the drawer, tapping it again folds it away and gives the strips the whole height. The
panels fold by section instead of scrolling, so they work on a touch screen with the window
maximised; only the strip bank scrolls, sideways, when there are more strips than fit.

**Setup** has four sections, one open at a time:

- **Channels** (up to 48): add *n* channels from an input (one per input in a row, or unpatched),
  or *one per free input*. Each channel can move to another input, or to none; **×** removes it
  (tap twice). The channels after it move down with their settings, inserts, keys and snapshots.
- **Subgroups** (up to 8) and **FX and aux buses** (up to 8): an FX bus runs a reverb, a delay or a
  chorus (wet only); an *aux* bus runs no effect: it is a monitor or aux mix, and its sends start
  before the fader.
- **Interface**: the console's inputs and outputs, and the interface's. **Fit the console to the
  interface** follows a new interface: inputs it does not have are unpatched, the outputs follow.

The **+** at the end of each group of strips does the same: it adds a subgroup, or opens Setup on
the channels or the buses.

Every Setup change rewires the console: every value is kept, but the audio restarts for a moment
and reverb tails are cut. Do it at soundcheck, not during the show.

## The console

| Section | What it does |
|---|---|
| **Input channels** | Trim, polarity, high-pass, gate, compressor, 4-band EQ, pan, fader, mute, solo, a send to each FX or aux bus (pre or post fader), routing to the subgroups and main, up to four inserts |
| **Subgroups** | Stereo buses with compressor, EQ, balance, fader, mute |
| **FX / Aux returns** | The return of each bus: an FX engine's effect, or the aux mix |
| **Main** | The stereo mix, through a limiter (−1 dBTP by default) to the matrix |
| **Mix matrix** | Every output mixes main L/R, the subgroups and the buses, with its own level, alignment delay (up to 250 ms, for fill and delay speakers) and mute |

Everything you touch during a show is a parameter: faders, mutes, sends, routing and crosspoints
glide smoothly, nothing recompiles, and reverb tails never cut off.

- **Faders**: drag, use the arrow keys (½ dB) or Page Up/Down (6 dB); double-click for 0 dB.
- **Solo** is solo in place: soloing channels silences the other channels, soloing a bus silences
  the other buses. The FX returns stay open, so you hear the soloed channel's reverb. Solo is never
  stored in a snapshot.
- **Fader layer**: each bus puts its send on the channel faders (sends on fader), handy for a
  reverb mix or a monitor mix. *Main* puts the faders back.
- **Editing a strip**: the pencil, or the H G C E badges, open the full editor of the strip in an
  overlay, as in the RIG: the response curve, the meters and every setting, folded by section
  (input, gate, compressor, EQ, output, sends). Fader, mute and routing stay on the strip. On top,
  the chain bar: the channel's input, its inserts, the strip and the compressor key; a bus shows
  its engine and its return.
- **Matrix**: tap a crosspoint to switch it on (0 dB) or off; drag up or down for its level. Pick
  an output on the right to set its level, delay and mute.
- **Names and colours**: double-click (or hold) a strip's name, or tap a name in Setup, to rename
  it; channels and subgroups also take a colour. An empty name brings the default one back.

## Soundcheck: keys, inserts, engines

These change the console's wiring too, so they are soundcheck operations.

- **Inserts**: in the chain bar of a channel's editor, **+ insert** adds an effect from the RIG
  before the strip (anti-feedback, graphic or parametric EQ, compressor, gate, limiter, drive,
  preamp, NAM model, amp, IR, cabinet, pitch, autotune, wah, modulation, delay, reverb, tuner), up
  to four. Tap an insert to edit it, **On** engages or bypasses it, **×** removes it. A NAM or IR
  insert shows its file under the chain bar: **Choose…** opens the library, where you pick a file,
  import one or find one on TONE3000. Files and bypass stay with the insert when the console is
  rewired, and follow it when a channel or an insert before it is removed. Some effects add latency
  (shown as a warning by `dsp-cli validate`): that only matters if the same source also reaches
  another channel.
- **Key**: *Key from* in the chain bar, or the **Sidechain** tab, makes the compressor of a channel
  or subgroup listen to another channel (its post-EQ, pre-fader signal): duck the playback under the
  MC microphone, or a bass under the kick. *Own signal* removes the route.
- **Engine**: what a bus runs (a reverb, a delay, a chorus, or aux), in Setup or in the chain bar
  of its editor.

## Snapshots and saving

- **Store** saves the whole mix (solo excluded) as a new snapshot after the current one.
- **GO** recalls the next snapshot, **‹** the previous one. The values glide to the snapshot in one
  go, sent to the engine as a single message.
- **MIDI**: the MIDI panel (also in the RIG) learns faders, mutes and any setting of a channel,
  and offers *Learn GO* and *Learn ‹* for foot switches; *Program change* can recall a snapshot
  of the show as well as a rig. Snapshots are recalled by the engine, so a controller works with
  no page open.
- **Save** stores the show, snapshots included, in the show library: a MIDI program change can
  open it ([docs/midi.md](midi.md)).

## Coming next

The hardware's USB channels, the 800×600 device screen and a phone layout.
