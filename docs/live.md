# Hephaestus LIVE: the mixing console

Hephaestus LIVE is the console edition: a separate app on the same engine as the RIG
multi-effect, laid out as an outboard mixer for shows. The design and the reasons behind it are in
[ADR-0005](adr/0005-live-console.md).

![Hephaestus LIVE: the strip bank, the selected channel and the mix matrix](images/live.png)

## Opening it

Hephaestus LIVE is its own app: **Hephaestus LIVE.app** on macOS, **Hephaestus LIVE.exe** on
Windows, with its own icon, window and files. It never opens rigs: its library holds shows
(`presets/shows` in the Hephaestus user folder, next to the RIG's `presets/rigs`) and its MIDI
settings are its own (`midi-live.json`). From source, the target is `hephaestus-live-app`. From the
command line, `./start.sh live` (or `./start.sh live --sim` without an interface) runs the engine
with the same show library and MIDI settings and opens the console in the browser.

It starts with an empty console and offers **New show** and **Open show**. *New show* builds a
console for the interface: one channel for each input (at least 8, at most 32), four subgroups,
four FX engines with their returns, main with a limiter, and a mix matrix feeding every output.
The **Shows** button in the header opens a saved show, deletes one (two clicks) or starts a new
one, which replaces the show on the console: save it first.

## The console

| Section | What it does |
|---|---|
| **Input channels** | Trim, polarity, high-pass, gate, compressor, 4-band EQ, pan, fader, mute, solo, four FX sends (pre or post fader), routing to subgroups 1–4 and main |
| **Subgroups** | Stereo buses (vocals, drums, instruments, playback by default) with compressor, EQ, balance, fader, mute |
| **FX returns** | Hall and plate reverbs, a tempo-synced delay, a doubler, fed by the channel sends |
| **Main** | The stereo mix, through a limiter (−1 dBTP by default) to the matrix |
| **Mix matrix** | Every output mixes main L/R, the subgroups and the FX returns, with its own level, alignment delay (up to 250 ms, for fill and delay speakers) and mute |

Everything you touch during a show is a parameter: faders, mutes, sends, routing and crosspoints
glide smoothly, nothing recompiles, and reverb tails never cut off.

- **Faders**: drag, use the arrow keys (½ dB) or Page Up/Down (6 dB); double-click for 0 dB.
- **Solo** is solo in place: soloing channels silences the other channels, soloing a bus silences
  the other buses. The FX returns stay open, so you hear the soloed channel's reverb. Solo is never
  stored in a snapshot.
- **Fader layer**: *FX 1–4* put that FX send on the channel faders (sends on fader), handy for
  setting a reverb mix or a monitor send. *Main* puts the faders back.
- **Selected channel**: click a channel's name to see its chain, the compressor curve with the live
  level, the EQ response and every setting as a knob.
- **Matrix**: tap a crosspoint to switch it on (0 dB) or off; drag up or down for its level. Pick
  an output on the right to set its level, delay and mute.
- **Names and colours**: double-click a channel, subgroup or FX return name (or click the name in
  the selected channel, the title of an FX card, an output in the matrix) to rename it; channels and
  subgroups also take a colour. An empty name brings the default one back.

## Soundcheck: keys, inserts, FX engines

These change the console's wiring, so the page rebuilds it: every value is kept, but the audio
restarts for a moment and reverb tails are cut. Do them at soundcheck, not during the show.

- **Sidechain** tab: pick the compressor of a channel or subgroup and the channel that drives it
  (its post-EQ, pre-fader signal), then **Route**. The compressor switches on and listens to that
  channel: duck the playback subgroup under the MC microphone, or a bass under the kick. *Own
  signal* removes the route.
- **Inserts**: the selected channel has two insert slots before its strip, for a mono effect from the
  RIG (anti-feedback, graphic or parametric EQ, compressor, gate, drive, preamp, pitch, autotune).
  **On** bypasses or engages it; every setting is shown below it. Some effects add latency (shown
  as a warning by `dsp-cli validate`): that only matters if the same source also reaches another
  channel.
- **FX buses** tab: each FX bus can run a reverb, a delay or a chorus (wet only); **Edit** shows
  every setting of its engine.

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
