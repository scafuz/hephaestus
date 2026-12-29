/*
 * Pure editing operations on a graph document (docs/protocol/ui-engine-v1.md):
 * no DOM, no network, never mutates its input. The editor sends the result
 * with graph.load; the engine validates it again before swapping.
 * Plain script: window.HepGraph in the browser, module.exports under Node.
 */
(function (global) {
  'use strict';

  const IN = 'in';
  const OUT = 'out';

  /** @param {string} end e.g. "drive:0", "in:1" @returns {{node: string, port: number}} */
  function parseEnd(end) {
    const i = end.lastIndexOf(':');
    const port = i < 0 ? NaN : Number(end.slice(i + 1));
    if (!Number.isInteger(port) || port < 0) return { node: i < 0 ? end : end.slice(0, i), port: 0, malformed: true };
    return { node: end.slice(0, i), port };
  }

  const endOf = (node, port) => node + ':' + port;

  /**
   * Inputs that carry the block's own signal (two are a stereo pair), leaving out the
   * auxiliary ones a block only listens to (a vocoder's voice, a key input): `inputRoles`.
   */
  const mainInputs = (d) => (!d ? 0 : Array.isArray(d.inputRoles) ? d.inputRoles.filter((r) => r !== 'aux').length : d.inputs);
  /** True when input `port` of a block type is auxiliary. */
  const isAux = (d, port) => !!d && Array.isArray(d.inputRoles) && d.inputRoles[port] === 'aux';

  // --- parallel routing: hep.split sends to N branches, hep.mix sums them ---------------
  // Their ports are grouped by branch: port = branch * channels + side (config).
  const SPLIT = 'hep.split';
  const MIX = 'hep.mix';
  const MAX_BRANCHES = 8;
  const nodeOf = (graph, id) => graph.nodes.find((n) => n.id === id);
  const isRouting = (node) => !!node && (node.type === SPLIT || node.type === MIX);
  const routeChannels = (node) => (node && node.config && node.config.channels) || 1;
  const branchCount = (node) => (node && node.config && node.config.branches) || 2;
  /** Branch of a port of a routing node (0 for anything else). */
  const branchOf = (node, port) => (isRouting(node) ? Math.floor(port / routeChannels(node)) : 0);
  const sideKey = (graph, id, port) => (isRouting(nodeOf(graph, id)) ? id + '#' + branchOf(nodeOf(graph, id), port) : id);

  /**
   * Connections grouped by (source, destination), in first-seen order. A split
   * or mix counts each branch as its own end ("split#1"), so every branch is a
   * cable of its own.
   * @returns {{key: string, from: string, to: string, fromBranch: number, toBranch: number, edges: {from: string, to: string}[]}[]}
   */
  function cables(graph, catalog) {
    const byKey = new Map();
    // With a catalog, a cable into an auxiliary input (a vocoder's voice) is a cable of its own.
    const auxAt = (id, port) => {
      const n = catalog && nodeOf(graph, id);
      return !!n && isAux(catalog.get(n.type), port);
    };
    for (const c of graph.connections) {
      const f = parseEnd(c.from);
      const t = parseEnd(c.to);
      const aux = auxAt(t.node, t.port);
      const key = sideKey(graph, f.node, f.port) + '>' + sideKey(graph, t.node, t.port) + (aux ? '@' + t.port : '');
      if (!byKey.has(key)) {
        byKey.set(key, { key, from: f.node, to: t.node, fromBranch: branchOf(nodeOf(graph, f.node), f.port),
          toBranch: branchOf(nodeOf(graph, t.node), t.port), edges: [], aux });
      }
      byKey.get(key).edges.push(c);
    }
    for (const cable of byKey.values()) {
      cable.edges.sort((a, b) => parseEnd(a.from).port - parseEnd(b.from).port || parseEnd(a.to).port - parseEnd(b.to).port);
    }
    return [...byKey.values()];
  }

  /**
   * Port counts of a node: the descriptor's, widened by a `channels` config
   * and by any port index a connection already uses.
   */
  function portCount(graph, catalog, nodeId) {
    const node = graph.nodes.find((n) => n.id === nodeId);
    const d = node && catalog.get(node.type);
    let inputs = d ? d.inputs : 0;
    let outputs = d ? d.outputs : 0;
    const ch = node && node.config && node.config.channels;
    if (ch) {
      inputs = Math.max(inputs, ch);
      outputs = Math.max(outputs, ch);
    }
    for (const c of graph.connections) {
      const f = parseEnd(c.from);
      const t = parseEnd(c.to);
      if (f.node === nodeId) outputs = Math.max(outputs, f.port + 1);
      if (t.node === nodeId) inputs = Math.max(inputs, t.port + 1);
    }
    return { inputs, outputs };
  }

  /** The sources feeding `end`, as a comparable string. */
  const sourcesOf = (connections, end) => connections.filter((c) => c.to === end).map((c) => c.from).sort().join('|');

  /**
   * How a block runs in the graph, from its wiring:
   * 'mono' (1→1), 'stereo' (2→2; `dualMono` when a mono effect runs once per side),
   * 'monoToStereo' (1→2: the block makes the image), 'stereoToMono' (2→1), 'none' (no audio ports).
   */
  function channelMode(graph, catalog, nodeId) {
    const node = graph.nodes.find((n) => n.id === nodeId);
    if (isRouting(node)) {
      const ch = routeChannels(node);
      return { mode: ch === 2 ? 'stereo' : 'mono', inputs: ch, outputs: ch, dualMono: false };
    }
    const d = node && catalog.get(node.type);
    const { inputs } = portCount(graph, catalog, nodeId);
    let { outputs } = portCount(graph, catalog, nodeId);
    if (inputs === 0 || outputs === 0) return { mode: 'none', inputs, outputs, dualMono: false };
    // Two inputs fed by the same source(s) carry one signal: that is mono in, not stereo.
    const left = sourcesOf(graph.connections, endOf(nodeId, 0));
    const stereoIn = inputs >= 2 && !isAux(d, 1) && left !== sourcesOf(graph.connections, endOf(nodeId, 1));
    const dualMono = stereoIn && !!d && d.inputs === 1 && d.outputs === 1;
    // A right output left unused (the player set the output to mono) is not stereo.
    const wired = graph.connections.some((c) => parseEnd(c.from).node === nodeId);
    if (wired && !graph.connections.some((c) => c.from === endOf(nodeId, 1))) outputs = 1;
    if (stereoIn && outputs >= 2) return { mode: 'stereo', inputs, outputs, dualMono };
    if (stereoIn) return { mode: 'stereoToMono', inputs, outputs, dualMono: false };
    return { mode: outputs >= 2 ? 'monoToStereo' : 'mono', inputs, outputs, dualMono: false };
  }

  /**
   * What a block type can do, for the library: 'adaptive' (mono or stereo,
   * following its input), 'monoToStereo' (turns mono into stereo, takes stereo too),
   * 'stereo' (always a pair), 'mono' (one channel only), 'none'.
   */
  function capability(d) {
    if (!d || d.inputs === 0 || d.outputs === 0) return 'none';
    const max = d.maxChannels || 1;
    if (mainInputs(d) === 1 && d.outputs === 1) return max >= 2 ? 'adaptive' : 'mono';
    if (mainInputs(d) === 1) return 'monoToStereo';
    return d.outputs >= 2 ? 'stereo' : 'stereoToMono';
  }

  /** Columns of node ids by longest path from the inputs (sources first). */
  function layout(graph) {
    const depth = new Map(graph.nodes.map((n) => [n.id, 0]));
    // Relax edges at most once per node: enough for a DAG, and bounded if not.
    for (let pass = 0; pass < graph.nodes.length; pass++) {
      let changed = false;
      for (const c of graph.connections) {
        const f = parseEnd(c.from).node;
        const t = parseEnd(c.to).node;
        if (f === IN || t === OUT || !depth.has(f) || !depth.has(t)) continue;
        if (depth.get(t) < depth.get(f) + 1) {
          depth.set(t, depth.get(f) + 1);
          changed = true;
        }
      }
      if (!changed) break;
    }
    const columns = [];
    for (const n of graph.nodes) {
      const d = depth.get(n.id);
      (columns[d] = columns[d] || []).push(n.id);
    }
    return { columns: columns.filter(Boolean), depth };
  }

  function uniqueId(graph, base) {
    const taken = new Set(graph.nodes.map((n) => n.id).concat([IN, OUT]));
    if (!taken.has(base)) return base;
    for (let i = 2; ; i++) if (!taken.has(base + i)) return base + i;
  }

  function dedupe(connections) {
    const seen = new Set();
    return connections.filter((c) => {
      const k = c.from + '>' + c.to;
      if (seen.has(k)) return false;
      seen.add(k);
      return true;
    });
  }

  const canTakeStereo = (d) => !!d && mainInputs(d) === 1 && (d.maxChannels || 1) >= 2;

  /**
   * The mix closing a split, or the split opening a mix: walk branch 0 counting
   * nested parallels. null when the structure is broken.
   */
  function pairOf(graph, id) {
    const start = nodeOf(graph, id);
    if (!isRouting(start)) return null;
    const forward = start.type === SPLIT;
    const step = (nodeId) => {
      const c = forward ? graph.connections.find((x) => x.from === endOf(nodeId, 0))
        : graph.connections.find((x) => x.to === endOf(nodeId, 0));
      return c ? parseEnd(forward ? c.to : c.from).node : null;
    };
    let depth = 0;
    for (let cur = step(id), guard = 0; cur && guard <= graph.nodes.length; cur = step(cur), guard++) {
      const n = nodeOf(graph, cur);
      if (!n) return null;
      if (n.type === (forward ? MIX : SPLIT)) {
        if (depth === 0) return closes(graph, forward ? id : cur, forward ? cur : id) ? cur : null;
        depth--;
      } else if (n.type === (forward ? SPLIT : MIX)) {
        depth++;
      }
    }
    return null;
  }

  /** Whether the signal flows from block `from` to block `to` along the cables. */
  function flowsTo(graph, from, to) {
    const seen = new Set();
    const queue = [from];
    while (queue.length) {
      const id = queue.shift();
      if (id === to) return true;
      if (seen.has(id)) continue;
      seen.add(id);
      for (const c of graph.connections) if (parseEnd(c.from).node === id) queue.push(parseEnd(c.to).node);
    }
    return false;
  }

  /**
   * A split and a mix make one parallel only if every branch of the split reaches the mix
   * and every branch of the mix comes from the split: a reamp split (a branch to an OUT)
   * and a mix bringing in another input are not a pair (ADR-0007).
   */
  function closes(graph, splitId, mixId) {
    const split = nodeOf(graph, splitId);
    const mix = nodeOf(graph, mixId);
    if (branchCount(split) !== branchCount(mix)) return false;
    const sCh = routeChannels(split);
    const mCh = routeChannels(mix);
    for (let b = 0; b < branchCount(split); b++) {
      const outs = graph.connections.filter((c) => c.from === endOf(splitId, b * sCh));
      if (!outs.length || !outs.every((c) => flowsTo(graph, parseEnd(c.to).node, mixId))) return false;
      const ins = graph.connections.filter((c) => c.to === endOf(mixId, b * mCh));
      if (!ins.length || !ins.every((c) => flowsTo(graph, splitId, parseEnd(c.from).node))) return false;
    }
    return true;
  }

  const withConfig = (node, patch) => Object.assign({}, node, { config: Object.assign({}, node.config, patch) });

  /**
   * A mono parallel becomes stereo: split outputs and mix inputs move from
   * port b to 2b, and each branch feeds both sides of the mix until its own
   * right side arrives (propagateStereo replaces the copy).
   */
  function stereoParallel(nodes, connections, splitId, mixId) {
    const remap = (end, id) => {
      const e = parseEnd(end);
      return e.node === id ? endOf(id, e.port * 2) : end;
    };
    let next = connections.map((c) => ({ from: remap(c.from, splitId), to: remap(c.to, mixId) }));
    const copies = next.filter((c) => parseEnd(c.to).node === mixId).map((c) => ({ from: c.from, to: endOf(mixId, parseEnd(c.to).port + 1) }));
    next = next.concat(copies);
    return {
      nodes: nodes.map((n) => (n.id === splitId || n.id === mixId ? withConfig(n, { channels: 2 }) : n)),
      connections: next,
    };
  }

  /**
   * A mono mix becomes stereo on its own (a branch turned stereo, the split
   * stays mono): input b moves to 2b and also feeds 2b+1 until that branch's
   * right side arrives.
   */
  function stereoMix(nodes, connections, mixId) {
    const remapped = connections.map((c) => {
      const t = parseEnd(c.to);
      return t.node === mixId ? { from: c.from, to: endOf(mixId, t.port * 2) } : c;
    });
    const copies = remapped.filter((c) => parseEnd(c.to).node === mixId).map((c) => ({ from: c.from, to: endOf(mixId, parseEnd(c.to).port + 1) }));
    return {
      nodes: nodes.map((n) => (n.id === mixId ? withConfig(n, { channels: 2 }) : n)),
      connections: remapped.concat(copies),
    };
  }

  /** A mono split with no mix becomes stereo: branch output b moves to 2b (its right side, 2b+1, carries on later). */
  function stereoSplit(nodes, connections, splitId) {
    const moved = connections.map((c) => {
      const f = parseEnd(c.from);
      return f.node === splitId ? { from: endOf(splitId, f.port * 2), to: c.to } : c;
    });
    return { nodes: nodes.map((n) => (n.id === splitId ? withConfig(n, { channels: 2 }) : n)), connections: moved };
  }

  /** Inverse of stereoMix: keeps the left input of each pair, at port b. */
  function monoMix(nodes, connections, mixId) {
    const kept = connections.filter((c) => {
      const t = parseEnd(c.to);
      return t.node !== mixId || t.port % 2 === 0;
    });
    return {
      nodes: nodes.map((n) => (n.id === mixId ? withConfig(n, { channels: 1 }) : n)),
      connections: kept.map((c) => {
        const t = parseEnd(c.to);
        return t.node === mixId ? { from: c.from, to: endOf(mixId, t.port / 2) } : c;
      }),
    };
  }

  /** True when every branch pair of a stereo mix gets the same signal on both sides. */
  function mixPairsAreMono(connections, mix) {
    for (let b = 0; b < branchCount(mix); b++) {
      if (sourcesOf(connections, endOf(mix.id, 2 * b)) !== sourcesOf(connections, endOf(mix.id, 2 * b + 1))) return false;
    }
    return true;
  }

  /**
   * Inserts a new node of `type` on a cable. Edge k of the cable (by source
   * port) feeds input min(k, inputs−1), extra inputs take the last source;
   * output min(k, outputs−1) goes where edge k went. With `base` (an existing
   * node object) the node keeps its settings: that is how a block moves.
   * Stereo comes from the wiring (the engine infers the channels): a mono-input
   * block on a stereo cable gets both sides; a block that turns a mono cable
   * stereo carries its right side on (propagateStereo).
   */
  function insertNode(graph, catalog, key, type, id, base) {
    const cable = cables(graph, catalog).find((c) => c.key === key);
    if (!cable) throw new Error('unknown cable ' + key);
    const d = catalog.get(type);
    if (!d) throw new Error('unknown node type ' + type);
    if (d.inputs === 0 || d.outputs === 0) {
      // English message for logs and tests; `i18n` + `vars` let the page show it in the user's language.
      const key = d.inputs === 0 ? 'graph.noInputs' : 'graph.noOutputs';
      throw Object.assign(new Error(`${d.name || type} has no ${d.inputs === 0 ? 'inputs' : 'outputs'}: it cannot go on a cable`), { i18n: key, vars: { name: d.name || type } });
    }
    const edges = cable.edges;
    // Two sides of one mono source (a mono signal fanned out to L and R) are still mono.
    const stereoIn = edges.length >= 2 && edges[0].from !== edges[1].from && canTakeStereo(d);
    const inputs = stereoIn ? 2 : mainInputs(d); // auxiliary inputs stay free: the player wires them
    const outputs = stereoIn ? Math.max(2, d.outputs) : d.outputs;
    const inside = new Set(edges);
    const added = [];
    for (let i = 0; i < inputs; i++) added.push({ from: edges[Math.min(i, edges.length - 1)].from, to: endOf(id, i) });
    edges.forEach((e, k) => added.push({ from: endOf(id, Math.min(k, outputs - 1)), to: e.to }));
    // `base`: a node being moved keeps params, assets and config (channels come from the wiring again).
    const node = base ? Object.assign({}, withoutChannels(base), { id, type }) : { id, type, params: {} };
    const next = Object.assign({}, graph, {
      nodes: graph.nodes.concat([node]),
      connections: dedupe(graph.connections.filter((c) => !inside.has(c)).concat(added)),
    });
    return edges.length === 1 && outputs >= 2 ? propagateStereo(next, catalog, id) : next;
  }

  /** Feeds `target` from `right`: takes it over from `left`, or fills it when unfed. */
  function feedRight(connections, left, right, target) {
    if (connections.some((c) => c.from === left && c.to === target)) {
      return connections.map((c) => (c.from === left && c.to === target ? { from: right, to: target } : c));
    }
    if (connections.some((c) => c.to === target)) return connections; // fed by something else: leave it
    return connections.concat([{ from: right, to: target }]);
  }

  /**
   * `startId` now has a right output (port 1): send it wherever its left
   * output goes. Mono blocks on the way that can take two channels get it on
   * their right input (the engine then runs them on two channels) and pass it
   * on; an output pair the path feeds (left signal on both) gets the right side on its second port.
   */
  function propagateStereo(graph, catalog, startId) {
    let nodes = graph.nodes;
    let connections = graph.connections;
    // Pairs of (left, right) outputs to carry on: a block's 0/1, a stereo split's branch 2b/2b+1.
    const queue = [{ left: endOf(startId, 0), right: endOf(startId, 1) }];
    const done = new Set();
    while (queue.length) {
      const { left, right } = queue.shift();
      if (done.has(left)) continue;
      done.add(left);
      for (const to of connections.filter((c) => c.from === left).map((c) => c.to)) {
        const t = parseEnd(to);
        const target = nodes.find((n) => n.id === t.node);
        if (t.node === 'out') {
          // A stereo output is a pair the path already feeds (the right port takes the left signal
          // until now): the right side takes it over. A mono output stays mono.
          const pair = endOf('out', t.port + 1);
          if (connections.some((c) => c.from === left && c.to === pair)) connections = feedRight(connections, left, right, pair);
          continue;
        }
        if (target && target.type === MIX) { // a branch reaching its mix: its right side; a mono mix turns stereo
          const live = nodes.find((n) => n.id === t.node);
          if (routeChannels(live) === 2) {
            if (t.port % 2 === 0) connections = feedRight(connections, left, right, endOf(t.node, t.port + 1));
            continue;
          }
          ({ nodes, connections } = stereoMix(nodes, connections, t.node));
          connections = feedRight(connections, left, right, endOf(t.node, t.port * 2 + 1));
          queue.push({ left: endOf(t.node, 0), right: endOf(t.node, 1) });
          continue;
        }
        if (connections.some((c) => c.from === right && parseEnd(c.to).node === t.node)) continue; // already stereo
        if (t.node === 'in' || t.port !== 0) continue;
        if (target && target.type === SPLIT) {
          const mixId = pairOf(Object.assign({}, graph, { nodes, connections }), t.node);
          if (routeChannels(target) === 2) continue;
          if (!mixId) { // a split whose branches end on OUTs: each branch carries stereo on by itself
            ({ nodes, connections } = stereoSplit(nodes, connections, t.node));
            connections = connections.concat([{ from: right, to: endOf(t.node, 1) }]);
            for (let b = 0; b < branchCount(target); b++) queue.push({ left: endOf(t.node, 2 * b), right: endOf(t.node, 2 * b + 1) });
            continue;
          }
          ({ nodes, connections } = stereoParallel(nodes, connections, t.node, mixId));
          connections = connections.concat([{ from: right, to: endOf(t.node, 1) }]);
          for (let b = 0; b < branchCount(target); b++) queue.push({ left: endOf(t.node, 2 * b), right: endOf(t.node, 2 * b + 1) });
          queue.push({ left: endOf(mixId, 0), right: endOf(mixId, 1) });
          continue;
        }
        const current = Object.assign({}, graph, { nodes, connections });
        if (portCount(current, catalog, t.node).inputs >= 2 && !isAux(target && catalog.get(target.type), 1)) {
          connections = feedRight(connections, left, right, endOf(t.node, 1));
          continue;
        }
        if (!target || !canTakeStereo(catalog.get(target.type))) continue; // stays mono
        connections = connections.concat([{ from: right, to: endOf(t.node, 1) }]);
        queue.push({ left: endOf(t.node, 0), right: endOf(t.node, 1) });
      }
    }
    return Object.assign({}, graph, { nodes, connections: dedupe(connections) });
  }

  /** The node without the sidechains a removed block drove (no empty `sidechain` left). */
  function withoutSidechainsFrom(node, sourceId) {
    if (!node.sidechain) return node;
    const kept = Object.fromEntries(Object.entries(node.sidechain).filter(([, r]) => r.source !== sourceId));
    const copy = Object.assign({}, node, { sidechain: kept });
    if (!Object.keys(kept).length) delete copy.sidechain;
    return copy;
  }

  /**
   * Removes a node and bridges it: whatever fed its input min(o, inputs−1)
   * now goes to each destination of its output o.
   */
  function removeNode(graph, catalog, nodeId) {
    const ports = portCount(graph, catalog, nodeId);
    const sources = [];
    const bridged = [];
    const kept = [];
    for (const c of graph.connections) {
      const t = parseEnd(c.to);
      if (t.node === nodeId) (sources[t.port] = sources[t.port] || []).push(c.from);
    }
    for (const c of graph.connections) {
      const f = parseEnd(c.from);
      const t = parseEnd(c.to);
      if (t.node === nodeId) continue;
      if (f.node !== nodeId) {
        kept.push(c);
        continue;
      }
      if (ports.inputs === 0) continue;
      // An output whose own input is unfed takes the first fed input (1-in/2-out block fed on port 0);
      // auxiliary inputs (a vocoder's voice) never stand in for the block's own signal.
      const removed = graph.nodes.find((n) => n.id === nodeId);
      const d = removed && catalog.get(removed.type);
      const mains = sources.map((s, i) => (isAux(d, i) ? undefined : s));
      const own = Math.max(ports.inputs - (d ? d.inputs - mainInputs(d) : 0), 1); // a dual-mono block keeps its two sides
      const fed = mains[Math.min(f.port, own - 1)] || mains.find((s) => s && s.length) || [];
      for (const src of fed) {
        if (parseEnd(src).node !== t.node) bridged.push({ from: src, to: c.to }); // no self-loops from A→B→A
      }
    }
    const next = Object.assign({}, graph, {
      nodes: graph.nodes.filter((n) => n.id !== nodeId).map((n) => withoutSidechainsFrom(n, nodeId)),
      connections: dedupe(kept.concat(bridged)),
    });
    return narrowStereo(next, catalog, bridged.map((c) => parseEnd(c.to).node));
  }

  /** Drops a legacy `channels` config (graphs written before the engine inferred it). */
  function withoutChannels(node) {
    if (!node.config || !('channels' in node.config)) return node;
    const config = Object.assign({}, node.config);
    delete config.channels;
    const rest = Object.assign({}, node);
    if (Object.keys(config).length) rest.config = config;
    else delete rest.config;
    return rest;
  }

  /**
   * Inverse of propagateStereo: a mono-input block running on two channels
   * whose two inputs now get the same signal goes back to one channel, and
   * what its right output fed takes the left output again, down the chain.
   */
  function narrowStereo(graph, catalog, startIds) {
    let nodes = graph.nodes;
    let connections = graph.connections;
    const queue = startIds.slice();
    const done = new Set();
    while (queue.length) {
      const id = queue.shift();
      if (done.has(id)) continue;
      done.add(id);
      const node = nodes.find((n) => n.id === id);
      const d = node && catalog.get(node.type);
      if (node && node.type === MIX) {
        const splitId = pairOf(Object.assign({}, graph, { nodes, connections }), id);
        const split = splitId && nodes.find((n) => n.id === splitId);
        if (routeChannels(node) !== 2 || (split && routeChannels(split) === 2) || !mixPairsAreMono(connections, node)) continue;
        ({ nodes, connections } = monoMix(nodes, connections, id));
        const right = endOf(id, 1); // what the right output fed takes the left output again
        for (const c of connections) if (c.from === right && parseEnd(c.to).node !== 'out') queue.push(parseEnd(c.to).node);
        connections = connections.map((c) => (c.from === right ? { from: endOf(id, 0), to: c.to } : c));
        continue;
      }
      if (!node || isRouting(node) || !canTakeStereo(d) || !connections.some((c) => c.to === endOf(id, 1))) continue;
      const leftIn = sourcesOf(connections, endOf(id, 0));
      if (leftIn !== sourcesOf(connections, endOf(id, 1))) continue; // still two different sides
      nodes = nodes.map((n) => (n.id === id ? withoutChannels(n) : n));
      connections = connections.filter((c) => c.to !== endOf(id, 1));
      if (d.outputs < 2) {
        const right = endOf(id, 1);
        for (const c of connections) if (c.from === right && parseEnd(c.to).node !== 'out') queue.push(parseEnd(c.to).node);
        connections = connections.map((c) => (c.from === right ? { from: endOf(id, 0), to: c.to } : c));
      }
    }
    return Object.assign({}, graph, { nodes, connections: dedupe(connections) });
  }

  /** Key of the first cable leaving `nodeId`; with null, of the first cable into the outputs. */
  function cableAfter(graph, nodeId) {
    const all = cables(graph);
    const hit = nodeId ? all.find((c) => c.from === nodeId) : all.find((c) => c.to === OUT);
    return hit ? hit.key : null;
  }

  const api = { IN, OUT, SPLIT, MIX, MAX_BRANCHES, parseEnd, endOf, mainInputs, isAux, cables, portCount, channelMode, capability, layout, uniqueId,
    insertNode, removeNode, propagateStereo, narrowStereo, cableAfter, isRouting, routeChannels, branchCount, branchOf, pairOf, flowsTo, dedupe, withoutChannels };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepGraph = api;
})(typeof window !== 'undefined' ? window : globalThis);
