# ADR-0002 — Audio device discovery and logical ports

- **Status:** Proposed (to be ratified)
- **Date:** 2026-12-21
- **Requirements:** SYS-01, SYS-03, SYS-05; spec §2.2, §4

## Context

The same engine and the same presets must run on different I/O configurations: a **4×4** USB interface on the development Mac, **8×8** on the dedicated hardware (Pi 5 + HAT, then Radxa), and other interfaces in the future. The available channels must be discovered from the driver, not assumed. A typical Mac also exposes input-only devices, output-only devices, Bluetooth at 16 kHz and so on.

## Decision

1. **Real discovery.** Each backend (CoreAudio now, ALSA in F1) fills `audio::DeviceInfo` with what the driver reports: IN/OUT channels, sample rates, buffer ranges and declared latencies.
2. **Shared negotiation** (`audio::selectDevice`, pure and tested):
   - a single full-duplex device;
   - aggregate and virtual devices only as a last resort, and flagged;
   - the requested sample rate must be natively supported, otherwise an error and **never** silent resampling;
   - the buffer is adapted to the device's range, with a note.
3. **Stable logical ports.** Graphs and presets always use the reference numbering of §4 (0 = Guitar Hi-Z 1, 2 = FX Return 1 L, 6 = AUX In L…).
4. **Automatic mapping, no assumed interface.** The Mac's interface is arbitrary (UMC404HD, 2×2, external 8×8…). The order of the logical ports is also the order of priority, so without configuration port *i* goes to channel *i* if it exists: every interface gets the most important ports first.
4b. **Layered customization** (from lowest to highest priority):
   - profile by channel count, then by name (`nameContains`), then by individual device (`uid`);
   - per-session override: `--map in1=3,out3=none` (numbered from 1, as on the interface);
   - a profile lists only the ports that change, the others stay automatic; `"channel": null` disconnects a port;
   - `dsp-cli profile save` saves the current mapping as a personal profile tied to the UID, in the user folder (`~/Library/Application Support/Hephaestus/devices`, Linux `~/.config/hephaestus/devices`), which takes precedence over `configs/devices/`.
   The UI will use the same model: the setup page shows ports and channels, and "Save" calls the same `profileForDevice` + `saveProfile`.
5. **Explicit degradation.** On a device with fewer channels the missing ports read silence or are discarded. Every missing port and every graph connection that uses it is reported as a warning, without blocking startup.
6. **Real-time routing** (`audio::PortRouter`): pointers only, no copies or allocations. Device outputs that no port drives are zeroed.
7. **Startup safety** (`audio::SafetyRamp`): outputs muted for 200 ms, then a 300 ms fade-in. The stream stops if the device is disconnected or if someone changes its sample rate.

## Consequences

- A preset written for the 8×8 hardware runs on any interface: on a 4×4, Hi-Z 1/2 and FX loop 1 work, FX loop 2 and AUX are muted, with explicit warnings; connecting an 8×8 makes everything available again without touching anything.
- The UI receives from the setup (`streamSetupToJson`) the list of ports with name and channel (`null` = not available) and can visually disable the missing ports.
- The ALSA backend will only have to implement discovery and the stream: selection, profiles and routing are already shared.
- On the Mac, opening the stream requires microphone permission for the terminal or the app.
