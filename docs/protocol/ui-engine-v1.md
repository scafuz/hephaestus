# UI ↔ engine protocol, version 1

A single protocol for every surface: Mac app, plugin (WebView), device (display and phone via `dspd`), development console. Text JSON messages. The transport is a local WebSocket: `dsp-cli serve`, the desktop apps, and the plugin window, where each plugin instance has its own loopback server with its own token.

Code: `core/control/include/hep/control/protocol.hpp` (handler, no networking), `ui/lib/hep-client.js` (JS client), `ui/dev/index.html` (reference console, generated panels), `ui/editor/` (editor from the design: edits the graph with `graph.load`).

## Principle: modules describe themselves

Every block (node) publishes a **descriptor** with parameters, groups, curves, units, ports and meters. The UI knows no effect in advance:

- **generated panel**: the UI builds the controls from the descriptor. A new effect or an added parameter appears without touching either the UI or the protocol;
- **designed panel** (Claude Design): a dedicated panel for a type (`"hep.comp"`, `"hep.delay"`…) uses the same data. Range, curve, formatting and default come from the descriptor; they are not copied into the panel. If the descriptor has a parameter the panel does not draw, the UI shows it anyway in an "Other" section.

The `id`s of parameters, meters and types are stable: presets and MIDI mappings reference them. An incompatible change to a module's parameters increments `version` in the descriptor, and presets are migrated.

## Connection

After connecting, the server sends, in order: `hello`, `catalog`, `setup`, `graph` (then `assets`, `presets`, and `midi` and `rigs` when the server handles MIDI). Then `telemetry` at about 15 Hz.

Security:
- the server listens only on `127.0.0.1`;
- the `Origin` header must be local: absent, `null`/`file://`, or `http(s)://localhost|127.0.0.1|[::1]`;
- a **session token** is required in the connection URL (`ws://127.0.0.1:8787/?token=…`). The server generates it at every start and prints the full console address; `--token` pins it, for example for a Claude Design prototype. The Origin check alone is not enough: a sandboxed iframe presents itself as `null`, and any page served on another local port is "localhost";
- messages of at most 48 MiB, 8 connections, an incoming queue limited in bytes (a client that saturates it is closed), graphs of up to 320 nodes and 4096 connections. Telemetry skips clients that are not reading, while essential responses to a stalled client close the connection;
- native clients (without `Origin`) have no authentication other than the token: do not expose the server on the network.

### On the network (`--lan yes`)

A device (ADR-0006) is edited from other computers and phones. `dsp-cli serve --lan yes` listens on `0.0.0.0` (or `--host`) and adds:

- **the UI over HTTP** on the WebSocket's port, from `--ui <dir>` (default `ui`): `http://<device>:8787/` redirects to `/editor/`, `/live/` is the console, `/pair/` pairs. Only `GET`/`HEAD` of the UI's file types in `editor`, `live`, `pair`, `lib`, `locales`, `presets`, `rigs` and `brand` (not the developer console, the tools or the tests); dotfiles, `..`, encoded dots, backslashes, `:` and links that leave the folder are `404`. Responses carry `Cache-Control: no-cache`, `X-Content-Type-Options: nosniff`, `X-Frame-Options: DENY`, `Referrer-Policy: no-referrer` and a `Content-Security-Policy` (scripts and styles from the device, fonts from Google Fonts, connections to the device and to https model libraries, no frames);
- **host names a web page cannot borrow**: the `Host` of every request and connection must be an IP address, `localhost`, a `.local` (mDNS) name, or one of `--host-names a,b`. Anything else is `421` over HTTP and a refused connection: this stops DNS rebinding, where a site makes its own name point at the device;
- **the device's own pages as an Origin**: an `Origin` naming the same host and port as `Host` is accepted, next to the local ones above. Other origins are refused;
- **pairing**, open for 10 minutes after the device starts and for 2 minutes after `pair.open` from a connected page (later also from the device's screen); at other times `pair.request` answers `closed`, so a web page elsewhere cannot start it. A page served by the device with no credentials opens `/pair/`, which connects with `?pair=1`: only from the device's own page (an `Origin` that is the device itself; no `null`, `file://` or missing Origin), at most 2 such connections at a time, each answering one request and closing, and closed after 30 s anyway. Messages:

| type | Fields | Effect |
|---|---|---|
| `pair.request` | `name` (what the client calls itself, at most 64 bytes, controls and bidi overrides removed) | The device shows a 6-digit code (its console today, its screen later) valid for 2 minutes, with the requester's IP address and Origin: the owner checks who is asking. `ack`, or `error` `closed` (pairing is not open), `busy` (another code is waiting: it is never replaced while valid), `locked` |
| `pair.confirm` | `code` | The `ack` carries `client`, a 256-bit client token. Errors: `wrong_code` (5 tries per code), `expired`, `no_pairing`, `locked` (20 wrong codes in 15 minutes lock pairing for 15 minutes), `too_many_clients` (32), `io_error` |

  The browser keeps the token (`localStorage["hep.client"]`) and connects with `?client=<token>`; a refused token (revoked) sends it back to `/pair/`. The device keeps only the SHA-256 of each token, in `--clients <file>` (default `clients.json` next to the user's presets, readable by its owner only). The session token printed at start keeps working; in LAN mode it is printed only when the console is a terminal, not into a service's log;
- **paired clients and pairing**, from any connected page:

| type | Fields | Effect |
|---|---|---|
| `clients.list` | | `ack`, then `clients`: `[{ id, name, pairedAt }]` (no tokens) |
| `clients.revoke` | `client` (an `id`) | The client's open connections close at once and its token stops working. `not_found` for an unknown id. Everyone receives `clients` |
| `pair.open` | | Opens pairing for 2 minutes. The `ack` carries `seconds` |

There is no TLS yet: a paired token crosses the LAN in clear, in the WebSocket address, like the session token on loopback, and stays valid until revoked. LAN mode assumes a network you trust (your own wired network or Wi-Fi, not a shared or guest one); wired Ethernet for the plugin's audio in any case. Removing the token from the address (a challenge answered with it) and TLS are planned.

## Requests and responses

Every request may have an `id` (integer or string). The response echoes it in an `ack` or `error` message.

```json
{ "type": "error", "id": 7, "code": "unknown_param", "message": "…", "diagnostics": [ … ] }
```

Error codes: `bad_request`, `unknown_type`, `unknown_node`, `unknown_param`, `invalid_value`, `invalid_graph`, `busy`, and for assets `invalid_asset`, `too_large`, `io_error`, `unsupported` (server without an asset store).

### Client → server

| type | Fields | Effect |
|---|---|---|
| `param.set` | `node`, `param`, `value` (number, real units) | The value is clamped to the range and quantised (`step`, bool, enum); `ack.value` reports the applied value. All clients receive `param`. |
| `param.batch` | `params`: at most 2048 `{ node, param, value }` | Many values at once (a LIVE snapshot, a solo). Each is applied as by `param.set`; one that fails does not stop the others. The `ack` carries `applied` (count) and `errors` (`[{ index, code, message }]`, codes as for `param.set`). All clients receive one `params`. A malformed list is `bad_request` and applies nothing. |
| `graph.ui` | `ui` (object, at most 2 MiB) | Replaces the graph's `"ui"` object without recompiling anything (the sound does not change). All clients receive `ui`. `too_large` above the limit. |
| `snapshot.recall` | `index` (integer, 0 = the first) | Recalls a snapshot of the LIVE show in the graph's `"ui"` (ADR-0005): applies the values that differ from now (nodes gone since are skipped), stores `current`. The `ack` carries `applied`. All clients receive `params` (when something changed) and `ui`. `no_show` when the graph is not a LIVE show, `not_found` for a missing snapshot. MIDI mappings `snapshot`, `snapshot.next`, `snapshot.prev` do the same. |
| `graph.load` | `graph` (graph document v1) | Validation and compilation outside the audio thread, then atomic replacement. If it fails nothing changes and `error` with `diagnostics` is returned. If it succeeds, all clients receive `graph`. |
| `get` | `what`: `hello`, `catalog`, `setup`, `graph`, `assets` or `presets` | Resends the document. |
| `asset.import` | `name` (file name, decides the type: `.wav` = IR, `.nam` = NAM model), `data` (the file in base64), optional `category` (a path in the tree, e.g. `cabinets/guitar/4x12`) and `collection` (the collection, e.g. the source pack), `origin` (object of strings for attribution: `source`, `url` https only, `creator`, `license`, `title`; other keys discarded) | The file is validated before being written: mono or stereo IR up to 10 s, NAM with architecture and weights; 32 MB at most. The `ack` carries `asset` and `existed` (the same file was already there: same id). If the file was already there, `category`/`collection` only fill empty fields. Unknown category: `invalid_category`. All clients receive `assets`. |
| `asset.update` | `asset` (id), optional `name`, `category` (`""` = to be filed), `collection` | Renames or moves: the file does not change, so presets that reference it stay valid. Errors: `not_found`, `invalid_category`, `invalid_name`. The `ack` carries `asset`; everyone receives `assets`. |
| `asset.remove` | `asset` (id) | Deletes the file and the entry. Rejected with `in_use` if the current graph uses it (saved presets that reference it will no longer load). Everyone receives `assets`. |
| `asset.list` | | Resends `assets`. |
| `preset.save` | `nodeType`, `name` (1–64 characters, leading/trailing spaces stripped), `params` (object id → number, real units; enum = index), optional `assets` (slot → `sha256:…`) | Saves a user preset for a block, i.e. a starting point in place of the defaults. The same name replaces it. Checked against the type's descriptor: `unknown_type`, `unknown_param`, `invalid_value` (non-existent slot or id not sha256), `invalid_name`, `too_many` (more than 256 per type), `io_error`; `unsupported` if the server does not keep presets. Everyone receives `presets`. |
| `preset.remove` | `nodeType`, `name` | Deletes a user preset (`not_found` if it does not exist). Everyone receives `presets`. |
| `preset.list` | | Resends `presets`. |
| `telemetry.reset` | | Resets the clip counters and the peak hold. |
| `node.bypass` | `node`, `bypass` (boolean) | Bypass on or off: the block's inputs go straight to its outputs (output k gets input k, cycling when the block has more outputs than inputs; silence with no input), with a 10 ms crossfade; a fully bypassed block does not run. Saved in the graph as `"bypass": true` on the node (omitted when off). Everyone receives `bypass`. Errors: `unknown_node`, `bad_request`. |
| `tempo.set` | `bpm` | Global tempo (30–300 BPM, clamped). The ack carries the applied value; everyone receives `tempo`. It is saved in the graph (`"tempo"`, optional, default 120). The graph also has an optional `"name"` (string, at most 64 bytes without control characters, surrounding spaces stripped) that comes back in the `graph` message, and an optional `"ui"` object (at most 2 MiB) the engine keeps untouched for the editors: Hephaestus LIVE stores its show there ([ADR-0005](../adr/0005-live-console.md)). `graph.load`, `graph.ui` and `rig.save` may be up to 4 MiB, other messages 1 MiB. |
| `device.list` | | The `ack` carries `devices` (the device documents as in `setup.device`, plus `commonSampleRates`, the common rates it offers, in order, `driver`, the audio system that reports the device: `coreaudio`, `asio`, `wasapi`, later `alsa`; empty for the simulation, `driverName`, the same for people (`CoreAudio`, `ASIO`, `WASAPI`), and `pairable`, whether the device can run with another one of the same driver: false for ASIO and the simulation). Devices of every audio system are listed (Windows: ASIO drivers, then WASAPI endpoints) unless the engine was started with `--driver`; a device opens with the system that listed it, and an input device of another driver is refused, `current` (uid of the output device), `currentInput` (uid of the input device; `""` if the inputs come from a file) and `inputsFromFile` (path or `null`). The first is always the simulation, uid `hep.sim`, with the graph's ports and any rate between 8 and 192 kHz. |
| `device.select` | `device` (output uid, or `hep.sim`), optional `inputDevice` (input uid if different: the two are aggregated, when the audio system can join two devices), `sampleRate` (Hz; `null` or absent = automatic), `bufferFrames` (`null` or absent = the current one) | Stops the stream, opens the requested one, recompiles the current graph (live values included) for the new rate and buffer, restarts. The rate is a preference: if the device does not offer it the nearest is used, with a note. The `ack` carries `notes` (the adaptations made); all clients receive `hello`, `setup` and `graph`. If it cannot be opened: `error` `device_unavailable` with `diagnostics`, and the previous stream (or the simulation) restarts. `unsupported` if the server cannot change device. |
| `midi.settings` | `settings` (the MIDI settings document, see [docs/midi.md](../midi.md)) | Replaces ports and mappings, saved before it takes effect. Errors: `invalid_settings` (with `diagnostics`, JSON paths), `io_error`. Everyone receives `midi`. |
| `midi.learn` | `mapping` (a mapping without its source: `action` and its target, optional `mode`, `range`, `threshold`, `pickup`) | The next CC, program change or note-on received becomes its source (channel and number, any port); a mapping with the same target is replaced, and the message that teaches does not act. Everyone receives `midi` with `learning` set, then again when it is learned. Errors: `bad_request`, `invalid_settings`, `unknown_node`, `unknown_param`. |
| `midi.learn.cancel` | | Stops learning; everyone receives `midi`. |
| `midi.state` | | Resends `midi`. |
| `rig.save` | `name` (1–64 characters, surrounding spaces stripped), optional `graph` (graph document; omitted = the current graph with its live values) | Saves a rig in the engine's library, the one program changes recall; the same name replaces it. Errors: `invalid_name`, `invalid_graph`, `io_error`. Everyone receives `rigs`. |
| `rig.load` | `name` | Loads the rig like `graph.load`. Errors: `not_found` and those of `graph.load`. |
| `rig.remove` | `name` | Deletes it (`not_found`). Everyone receives `rigs`. |
| `rig.list` | | Resends `rigs`. |
| `ping` | | `pong` |

Without MIDI support on the server, `midi.*` and `rig.*` answer `unavailable`.

For knobs the JS client coalesces `param.set` messages for the same parameter (at most one every 16 ms): just call `setParam` on every movement.

### Server → client

**`hello`**: `protocol`, `server`, `mode` (`live`, `play` with inputs from a file, `sim`, or `plugin` inside a DAW, where `device` is the DAW's name and `device.select` answers `unsupported`, see [docs/plugin.md](../plugin.md)), `device`, `sampleRate`, `bufferFrames`. It is resent, together with `setup` and `graph`, every time the stream changes: because of `device.select`, or because the device was unplugged (falls back to the simulation) or changed rate (which is followed). `dsp-cli serve` also adds `unit` and `capabilities` (ADR-0006 §1), from the unit profile that matches the machine (`configs/units/*.json`, `--units <dir>`): `unit` = `{ profile, edition, platform, model, hostname, home }` (`edition`: `free`, `desktop`, … or `generic` when no profile matches; `home`: `rig` or `live`, the app the unit starts on), `capabilities` = `{ localAudio, networkInsert, display, maxSessions }` (`localAudio`: an instrument interface is there, so RIG and LIVE run on the unit itself; on a Pi 5 without an ADC/DAC HAT it is false and the unit is a network DSP). Editors adapt what they offer to them; nothing is locked. The plugin and the desktop apps' own servers do not send them.

**`assets`**: `assets[]`, the files in the store: `id` (`sha256:…`), `kind` (`ir` or `nam`), `name`, `bytes`, `sampleRate`, for IRs `channels` and `seconds`, for NAMs `metadata` (`architecture`, `version`, `name`, `modeled_by`, `gear_make`, `gear_model`, `gear_type`, `tone_type`, `loudness`, `gain`, `input_level_dbu`, `output_level_dbu`, when present). Arrives in the welcome sequence and after every import.

**`presets`**: `presets`, the blocks' user presets by type: `{ "hep.delay": [ { "name", "params", "assets"? } ] }`, sorted by name. Arrives in the welcome sequence (after `assets`) and after every change. On disk: one `<type>.json` file per type in the presets folder (`--presets DIR`, by default `presets/blocks` next to the asset store). Factory presets do not go through the engine: they live in the UI (`ui/presets/`, names in `ui/locales/<language>/presets-*.js`), and contain only the values that differ from the defaults, with enums by English label. Those marked `desk` are made for a mixing desk (the LIVE console lists them first); a preset of a console strip or bus never carries trim, fader, pan, mute, routing or sends, so picking one does not move the mix.

**`catalog`**: `nodeTypes[]`, the descriptors of all available types.

```json
{
  "type": "hep.gain", "name": "Gain", "category": "utility", "version": 1,
  "description": "Level, mute and polarity, smoothed",
  "inputs": 1, "outputs": 1, "maxChannels": 16, "inputNames": ["In 1"], "inputRoles": ["main"], "outputNames": ["Out 1"],
  "params": [
    { "id": "gain_db", "name": "Gain", "unit": "dB", "type": "continuous",
      "min": -120, "max": 24, "default": 0, "taper": "linear", "step": 0.1, "decimals": 1,
      "group": "", "smoothingMs": 20, "automatable": true, "description": "Output level; -120 dB is silence" },
    { "id": "mode", "type": "enum", "enumLabels": ["Tape", "Digital"], "min": 0, "max": 1, "…": "…" }
  ],
  "meters": [ { "id": "gr", "name": "GR", "unit": "dB", "kind": "gainReduction", "min": -30, "max": 0 } ]
}
```

- `type`: `continuous`, `bool`, `enum` (value = label index) or `trigger` (pulse, e.g. tap tempo).
- `taper`: `linear` or `log`. With `log` (frequencies, times) the control travel is logarithmic: use `Hep.param.toNormalized` / `fromNormalized`.
- `inputRoles`: one per input. `main` carries the signal the block works on (two main inputs are a stereo pair); `aux` is a separate signal the block listens to, such as the vocoder's voice (input 2) or a key input. The first input is always `main`. An editor must not treat an `aux` input as the right side of a pair.
- `maxChannels`: how many channels the node can take (1 = fixed layout). A single-input node with `maxChannels` ≥ 2 becomes stereo by itself when a connection reaches its port 1 (the right side): the cables decide mono or stereo. `config.channels` is still accepted and, if present, wins over the cables (e.g. `channels: 8` for a multichannel gain, `channels: 1` to forbid port 1). The catalogue's `inputs`/`outputs` remain those of the base configuration.
- `group`: panel section (`""` = main, then for example "Tone" or "Advanced"), in declaration order.
- `meters`: the module's own values (gain reduction, tuner cents…), read in `telemetry.nodes[id].meters`. `kind` is `level`, `gainReduction` or `value`.
- `assets`: the files the module can use, `[{ id, name, kind, description }]` with `kind` `ir` or `nam`. In the graph a node references them with `"assets": { "<slot id>": "sha256:…" }`; an unknown id, one of another kind, or no asset store gives an error on `/nodes/<i>/assets/<slot>` ([ADR-0003](../adr/0003-amps-irs-nam-assets.md)). Without its file the module still works (usually it passes the signal through).

**Sidechain.** A parameter can follow the output level of a block in the graph: on the node, `"sidechain": { "<parameter>": { "source": "<block id>", "in": [min, max], "out": [min, max] } }`. The source level (the peak, followed with `attack` and `release` in ms, from 1 to 5000; if missing they default to 5 and 120) is read on a 0..127 scale, where 0 = −60 dBFS or below and 127 = 0 dBFS. The `in` window of that scale is stretched onto `out`, also 0..127, which covers the parameter's travel as the knob shows it: logarithmic curve for Hz and ms, steps, enum choices. With a decreasing `out` the effect is inverted. A missing `in` or `out` defaults to `[0, 127]`; `in[0] < in[1]` is required. Each hook has its own times: short for a parameter that follows every note, long for a smooth transition. The source can be downstream of the parameter, or the block itself: it then reads the level of the previous audio block. At most 64 sidechains per graph; triggers cannot be hooked. While the sidechain is present, `param.set` on that parameter only updates the saved value, which takes effect again when the sidechain is removed. Errors on `/nodes/<i>/sidechain/<parameter>`.
- Texts (`name`, `description`, `enumLabels` labels, `group`, `category`): always in English, the source language. They must not be shown as-is in a localised interface: the UI translates them by key (type, parameter id, English label) with `ui/locales/<language>/nodes.js`, see [docs/i18n.md](../i18n.md). The `id`s and the English labels are therefore part of the API: renaming them requires updating the translations (the catalogue test flags it).

**`setup`**: negotiated device and ports, with `channel: null` if the port is not connected on that device (ADR-0002). In simulation it is a virtual device with the graph's ports.

**`graph`**: `generation` and `graph`, the current document with the live parameter values: this is what gets saved in a preset.

**`tempo`**: `bpm`. The global tempo has changed (tap tempo, ±). The nodes' tempo-synced parameters (`sync` + `division`) follow it.

**`param`**: `node`, `param`, `value`. A parameter has changed, from any client or from MIDI.

**`params`**: `params`, `[{ node, param, value }]`: the values a `param.batch` or a snapshot recall applied, in order.

**`ui`**: `ui`, the graph's new `"ui"` object (after `graph.ui` or a snapshot recall).

**`bypass`**: `node`, `bypass`. A block was bypassed or turned back on, from any client or from MIDI.

**`midi`**: `ports` (`[{ port, connected, enabled, channel }]`: every port seen or configured; `channel` 0 = all), `mappings` (as in the settings file), `learning` (the mapping being learned, or `null`). Sent after every change and when ports are plugged or unplugged.

**`midi.activity`**: `port`, `message` (`cc`, `pc`, `note`), `channel` (1–16), `number`, `value`: a message was received, for the activity light. At most one every 50 ms per port; not every message is reported.

**`rigs`**: `rigs`, the names in the engine's rig library, sorted.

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

- Levels in dBFS, with silence at −120. `peak` is the maximum since the previous send; `rms` is computed over 300 ms; `hold` holds the peak for 2 s; `clips` counts the clipped blocks since the last reset.
- `cpu` is per node: mean per block and maximum over the last second, in µs.
- `mods` is present only on nodes with parameters hooked to a sidechain: `{ "<parameter>": value }`, the value the parameter has now, in the parameter's units.
- `analysis` is present only on nodes that publish a spectrum for a display (today `hep.feedback`): `{ "lo": 40, "hi": 16000, "bands": [64 levels, whole dB, 0 = a full-scale sine], "notches": [[Hz, cut dB], …] }`. Band k is centred at `lo · (hi/lo)^(k/63)`; `notches` lists the notches in use.
- `host.maxCallbackUs` should be compared with `budgetUs`. The spec's targets are P99.9 ≤ 70 % and maximum ≤ 90 %.

## Trying it out

```sh
CLI=build/macos-arm64-release/apps/dsp-cli/dsp-cli
$CLI serve configs/graphs/b0-gain-8x8.json --sim yes      # no interface: simulated audio
$CLI serve configs/graphs/b0-gain-8x8.json                # with the device (see README, audio setup)
# open the console address printed by serve: ui/dev/index.html?ws=127.0.0.1:8787&token=…
```

## Planned for upcoming versions

Additional messages that do not break v1: whole-graph presets, scenes, MIDI OUT, per-rig MIDI mappings, `profile.save` and port mapping from the Audio page, port aliases, more analysis telemetry (LUFS).
