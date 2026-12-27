# hep_netaudio v1: audio blocks over UDP

The remote insert (ADR-0006 §5) sends a DAW track's audio from the plugin to a
unit and back. The control side (opening a session, its graph, parameters)
stays on the v1 WebSocket protocol; this document covers only the audio
datagrams. Code: `core/netaudio` (`wire.hpp` is the reference).

## Session

A session has a fixed shape, agreed when it is opened over the WebSocket:
channels (1–16), block frames *B* (1–4096), latency blocks *k* (1–64), a
32-bit session id, a UDP port on the unit, and a **fresh random 16-byte key**.
A key is never reused across sessions: datagrams of an earlier session would
otherwise be accepted again.

## Datagram

Little-endian, at most 1400 bytes (fits a 1500-byte Ethernet MTU with IPv6;
no jumbo frames).

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `HEPA` |
| 4 | 1 | version, 1 |
| 5 | 1 | kind: 1 to the unit, 2 from the unit |
| 6 | 1 | channels |
| 7 | 1 | flags: bit 0 offline (a bounce) |
| 8 | 4 | session id |
| 12 | 4 | block sequence (wraps at 2³²) |
| 16 | 2 | block frames *B* |
| 18 | 2 | first frame of this fragment |
| 20 | 2 | frames in this fragment |
| 22 | 2 | reserved, 0 |
| 24 | 4·channels·frames | float32 samples, planar: channel 0's frames, then channel 1's… |
| end − 8 | 8 | SipHash-2-4 of everything before, keyed with the session key |

A block larger than one datagram is cut into fragments of
`floor((1400 − 32) / (4 · channels))` frames, the last one shorter. A receiver
accepts only fragments cut exactly that way, and a block only once every
fragment is there.

## Timing

Block *b* is sent as soon as its last frame reaches the plugin; the unit
processes it and sends it back with the same sequence, to the address it came
from. The plugin plays it from frame *b·B + L*, with *L = (k + 1)·B*, the latency
it reports to the DAW. A block not back in time is lost: the plugin crossfades
to the dry input (delayed by *L* as well), counts it, and fades back when
blocks return. In offline mode the plugin waits for each block (up to 2 s; after
a timeout the rest of the bounce is dry until a block comes back).

The unit processes each block once and in order: a sequence not newer than the
last one processed (late, duplicated or replayed) is dropped, because stateful
effects must not run it again. The plugin's network thread polls every 1 ms,
which belongs in the latency budget when *k* is chosen.

## Security

The tag stops anyone without the key from injecting or altering audio. It does
not hide it (no encryption) and does not stop a host on the LAN from spoofing
the unit's address with garbage, which costs CPU and nothing else: the receive
loop takes a bounded number of datagrams before it sends again. The key travels
over the WebSocket, so it is as safe as that connection (see the TLS caveat in
`ui-engine-v1.md`).
