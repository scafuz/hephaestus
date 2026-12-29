# ADR-0007: RIG graph with IN, OUT and SPLIT blocks

- **Status:** Accepted
- **Date:** 2026-12-29
- **Design:** Claude Design canvas "Hephaestus RIG: interface optimisation", board "Proposal: IN, OUT and SPLIT in the graph"

## Context

The RIG editor models a rig as cables. To reach another output, the player creates a separate path ("+ path", `graph-io.js` lanes, one per input/output group): this is how the four-cable method works. A split always closes into its mix (`pairOf`). Some things players ask for cannot be built this way:

- **Reamping:** guitar → gate → split, then drive → cab → delay → OUT 1-2 (a flat cab) and a dry branch → OUT 3 (the DAW).
- **External returns:** a second input that rejoins a mix.
- **Vocoder:** `hep.vocoder` takes a carrier on input 1 and a voice on input 2. The editor treated any block with two inputs as a stereo pair.

## Decision

### Inputs and outputs are blocks, as views over the `in:N` / `out:N` ends

- The player drags IN and OUT from the library like effects. An IN is bound to one physical input, or to a stereo pair, and starts a chain anywhere in the graph. An OUT is bound to one physical output, or to a pair, and ends a chain.
- A graph may hold several INs and OUTs. Each port belongs to at most one IN or OUT.
- They are **not engine nodes**. The audio still flows through the `in:N` / `out:N` connection ends: the engine already lets a port feed many blocks, and it sums several sources into one output.
- What connections alone cannot express (a stereo pair as opposed to two mono INs on adjacent ports, an IN not wired yet) lives in the graph's opaque `ui` object: `ui.rig = { version: 1, ends: [{ kind, ports }] }`. The engine never reads `ui`. The editor merges `ui.rig` into an existing `ui` and leaves LIVE's data in place.
- Graphs saved before this change have no `ui.rig`. The editor infers their ends from the connections, and the first edit records them. **No engine change, no file format change, nothing to migrate.**
- A stereo chain into a mono OUT is folded: L and R both go to the port at −6 dB (connection `gainDb`), and the card shows "L+R".

### Splits end anywhere

- A SPLIT copies the signal to N branches. Each branch ends on its own OUT or rejoins a MIX.
- A MIX may take a branch that comes from another IN.
- "Paths" disappear: a chain from an IN to an OUT is all a path ever was.
- Factory rigs written with `paths` keep loading; `rig-model.js` turns them into ends.

### Auxiliary inputs

- Descriptors carry `inputRoles` (`main` or `aux`, one per input; the first is always `main`). See `docs/protocol/ui-engine-v1.md`.
- Two `main` inputs are a stereo pair. An `aux` input is a separate signal the block listens to, such as the vocoder's voice or a future key input.
- The editor never feeds an `aux` input from the chain: not when a block is dropped on a cable, not when a chain turns stereo, not when a block is removed and the chain is bridged. The player wires it from an IN or from a branch.

### Rules the editor enforces

- One port per IN or OUT.
- No feedback loops.
- A chain must end on an OUT or a MIX. A dangling branch is legal for the engine (it is computed and goes nowhere), so the editor shows a warning.

## Consequences

- Latency: when sources with different latency are summed (a mix input, an output), the engine takes the largest latency and does not compensate yet. It reports a warning in the `graph.load` ack. Branches that rejoin a mix with an oversampled or NAM block on one side therefore comb-filter slightly. The editor shows the warning. Real compensation (a delay per mix source) is a separate engine task.
- `graph-io.js` (lanes) gives way to `graph-ends.js` (ends, inference, width, diagnostics) and `graph-wire.js` (open ends, sockets, connect, tap a cable to an OUT).
- Phases:
  1. auxiliary inputs;
  2. ends;
  3. wiring;
  4. splits without a mix;
  5. factory rigs;
  6. view.
