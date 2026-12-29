/*
 * Paths of a graph from the interface's inputs to its outputs ("lanes"):
 * blocks joined by cables form a lane, with the input and output ports it
 * uses. Several lanes run side by side, e.g. the four-cable method (guitar →
 * drives → amp input; amp send → delays → amp return). Each port belongs to
 * one lane at most. Pure: never mutates its input.
 * Plain script: window.HepGraphIo; node: module.exports.
 */
(function (global) {
  'use strict';

  const G = global.HepGraph;
  const KIND_END = { in: 'from', out: 'to' };

  const portKey = (kind, port) => kind + ':' + port;
  /** An error the editor shows translated (e.i18n, e.vars); the message stays English for tests and logs. */
  const fail = (text, i18n, vars) => { throw Object.assign(new Error(text), { i18n: 'io.errors.' + i18n, vars: vars || {} }); };
  const inUse = (kind, port) => fail(`${kind === 'in' ? 'input' : 'output'} ${port + 1} in use`, kind === 'in' ? 'inputInUse' : 'outputInUse', { n: port + 1 });
  const isPort = (node) => node === G.IN || node === G.OUT;

  /** Union-find over block ids and port keys ("in:0", "out:1"). */
  function components(graph) {
    const parent = new Map();
    const find = (x) => {
      if (!parent.has(x)) parent.set(x, x);
      let r = x;
      while (parent.get(r) !== r) r = parent.get(r);
      parent.set(x, r);
      return r;
    };
    const keyOf = (end) => {
      const e = G.parseEnd(end);
      return isPort(e.node) ? portKey(e.node, e.port) : e.node;
    };
    for (const n of graph.nodes) find(n.id);
    for (const c of graph.connections) parent.set(find(keyOf(c.from)), find(keyOf(c.to)));
    return { find, keyOf };
  }

  /**
   * @returns {{key: string, ins: number[], outs: number[], nodes: string[]}[]} by first input port,
   *          lanes without an input last.
   */
  function lanes(graph) {
    const { find, keyOf } = components(graph);
    const byRoot = new Map();
    const laneOf = (x) => {
      const r = find(x);
      if (!byRoot.has(r)) byRoot.set(r, { ins: new Set(), outs: new Set(), nodes: [] });
      return byRoot.get(r);
    };
    for (const n of graph.nodes) laneOf(n.id).nodes.push(n.id);
    for (const c of graph.connections) {
      for (const end of [c.from, c.to]) {
        const e = G.parseEnd(end);
        if (e.node === G.IN) laneOf(keyOf(end)).ins.add(e.port);
        if (e.node === G.OUT) laneOf(keyOf(end)).outs.add(e.port);
      }
    }
    const sorted = (s) => [...s].sort((a, b) => a - b);
    const list = [...byRoot.values()].map((l) => {
      const ins = sorted(l.ins);
      const outs = sorted(l.outs);
      const key = ins.length ? 'in' + ins[0] : outs.length ? 'out' + outs[0] : 'n:' + l.nodes[0];
      return { key, ins, outs, nodes: l.nodes };
    });
    const rank = (l) => (l.ins.length ? l.ins[0] : 1e9);
    return list.sort((a, b) => rank(a) - rank(b));
  }

  const laneByKey = (graph, key) => {
    const lane = lanes(graph).find((l) => l.key === key);
    if (!lane) fail('no such path ' + key, 'noPath');
    return lane;
  };

  /** The graph restricted to one lane (its blocks and the cables touching them or its ports). */
  function subgraph(graph, lane) {
    const ids = new Set(lane.nodes);
    const inLane = (end) => {
      const e = G.parseEnd(end);
      if (e.node === G.IN) return lane.ins.includes(e.port);
      if (e.node === G.OUT) return lane.outs.includes(e.port);
      return ids.has(e.node);
    };
    return Object.assign({}, graph, {
      nodes: graph.nodes.filter((n) => ids.has(n.id)),
      connections: graph.connections.filter((c) => inLane(c.from) && inLane(c.to)),
    });
  }

  /** Ports of a side used by lanes other than `exceptKey`. */
  function taken(graph, kind, exceptKey) {
    const used = new Set();
    for (const l of lanes(graph)) if (l.key !== exceptKey) for (const p of kind === 'in' ? l.ins : l.outs) used.add(p);
    return used;
  }

  /** Ports 0..count-1 of a side that no other lane uses. */
  function freePorts(graph, kind, count, exceptKey) {
    const used = taken(graph, kind, exceptKey);
    return Array.from({ length: count }, (_, i) => i).filter((p) => !used.has(p));
  }

  const grown = (graph, kind, port) => {
    const field = kind === 'in' ? 'inputs' : 'outputs';
    return Object.assign({}, graph.io, { [field]: Math.max(graph.io[field], port + 1) });
  };

  /**
   * Moves a lane's input or output to start at `port`; a stereo end (two ports) moves as a pair.
   * Throws when a port it needs belongs to another lane.
   */
  function movePort(graph, laneKey, kind, port) {
    const lane = laneByKey(graph, laneKey);
    const mine = kind === 'in' ? lane.ins : lane.outs;
    if (!mine.length) fail('the path has no ' + kind + 'put', 'noEnd');
    const target = mine.map((p) => port + (p - mine[0]));
    const used = taken(graph, kind, laneKey);
    const clash = target.find((p) => used.has(p));
    if (clash !== undefined) inUse(kind, clash);
    const node = kind === 'in' ? G.IN : G.OUT;
    const field = KIND_END[kind];
    const map = new Map(mine.map((p, i) => [G.endOf(node, p), G.endOf(node, target[i])]));
    const connections = graph.connections.map((c) => (map.has(c[field]) ? Object.assign({}, c, { [field]: map.get(c[field]) }) : c));
    return Object.assign({}, graph, { connections, io: grown(graph, kind, Math.max(...target)) });
  }

  /** A new lane: a cable straight from an input to an output, both free. */
  function addLane(graph, input, output) {
    if (taken(graph, 'in').has(input)) inUse('in', input);
    if (taken(graph, 'out').has(output)) inUse('out', output);
    const io = grown(Object.assign({}, graph, { io: grown(graph, 'in', input) }), 'out', output);
    return Object.assign({}, graph, { io, connections: graph.connections.concat([{ from: G.endOf(G.IN, input), to: G.endOf(G.OUT, output) }]) });
  }

  /** Removes a lane: its blocks, its cables, and sidechains other lanes took from its blocks. */
  function removeLane(graph, laneKey) {
    const lane = laneByKey(graph, laneKey);
    const sub = subgraph(graph, lane);
    const gone = new Set(lane.nodes);
    const cables = new Set(sub.connections);
    const keepSidechain = (n) => {
      if (!n.sidechain) return n;
      const kept = Object.fromEntries(Object.entries(n.sidechain).filter(([, r]) => !gone.has(r.source)));
      const copy = Object.assign({}, n, { sidechain: kept });
      if (!Object.keys(kept).length) delete copy.sidechain;
      return copy;
    };
    return Object.assign({}, graph, {
      nodes: graph.nodes.filter((n) => !gone.has(n.id)).map(keepSidechain),
      connections: graph.connections.filter((c) => !cables.has(c)),
    });
  }

  /** The first input and output no lane uses, within the device's counts; null when either side is full. */
  function firstFree(graph, inputs, outputs) {
    const input = freePorts(graph, 'in', inputs)[0];
    const output = freePorts(graph, 'out', outputs)[0];
    return input === undefined || output === undefined ? null : { input, output };
  }

  /** The second port a lane end would take to turn stereo: free and on the interface. */
  function secondPort(graph, lane, kind, count) {
    const first = (kind === 'in' ? lane.ins : lane.outs)[0];
    const name = kind === 'in' ? 'input' : 'output';
    if (first + 1 >= count) fail(`no ${name} ${first + 2} on the interface`, kind === 'in' ? 'noInput' : 'noOutput', { n: first + 2 });
    if (taken(graph, kind, lane.key).has(first + 1)) inUse(kind, first + 1);
    return first + 1;
  }

  /** Output to stereo: the right port gets each source's right side (a stereo block) or the same signal. */
  function stereoOutput(graph, catalog, lane, count) {
    const q = lane.outs[0];
    const right = G.endOf(G.OUT, secondPort(graph, lane, 'out', count));
    const added = graph.connections.filter((c) => c.to === G.endOf(G.OUT, q)).map((c) => {
      const f = G.parseEnd(c.from);
      const hasRight = f.node !== G.IN && f.port === 0 && G.portCount(graph, catalog, f.node).outputs >= 2;
      return { from: hasRight ? G.endOf(f.node, 1) : c.from, to: right };
    });
    return Object.assign({}, graph, { connections: G.dedupe(graph.connections.concat(added)), io: grown(graph, 'out', q + 1) });
  }

  /** Input to stereo: the blocks it feeds take the right side on their second input, and stereo carries on. */
  function stereoInput(graph, catalog, lane, count) {
    const p = lane.ins[0];
    const left = G.endOf(G.IN, p);
    const right = G.endOf(G.IN, secondPort(graph, lane, 'in', count));
    let g = Object.assign({}, graph, { io: grown(graph, 'in', p + 1) });
    for (const c of graph.connections.filter((x) => x.from === left)) {
      const t = G.parseEnd(c.to);
      if (t.node === G.OUT) {
        if (t.port !== lane.outs[0]) continue; // the right output: handled with the left one
        if (!lane.outs.includes(t.port + 1)) fail('make the output stereo first', 'outputFirst');
        g = Object.assign({}, g, { connections: g.connections.map((x) => (x.from === left && x.to === G.endOf(G.OUT, t.port + 1) ? { from: right, to: x.to } : x)) });
        continue;
      }
      const node = g.nodes.find((n) => n.id === t.node);
      const d = node && catalog.get(node.type);
      if (!d || G.mainInputs(d) !== 1 || (d.maxChannels || 1) < 2) fail(`${t.node} is mono only: it cannot take a stereo input`, 'monoOnly', { block: t.node });
      g = Object.assign({}, g, { connections: g.connections.concat([{ from: right, to: G.endOf(t.node, 1) }]) });
      g = G.propagateStereo(g, catalog, t.node);
    }
    return g;
  }

  /** Input to mono: the right side takes the left signal again, so the blocks narrow back to one channel. */
  function monoInput(graph, catalog, lane) {
    const [p, r] = lane.ins;
    const left = G.endOf(G.IN, p);
    const right = G.endOf(G.IN, r);
    const fed = graph.connections.filter((c) => c.from === right).map((c) => G.parseEnd(c.to).node).filter((n) => n !== G.OUT);
    const g = Object.assign({}, graph, { connections: G.dedupe(graph.connections.map((c) => (c.from === right ? { from: left, to: c.to } : c))) });
    return G.narrowStereo(g, catalog, fed);
  }

  /**
   * Sets a lane's input or output to mono (one port) or stereo (two ports side by side, the
   * second one free and within `count`). Throws with the reason when it cannot.
   */
  function setWidth(graph, catalog, laneKey, kind, stereo, count) {
    const lane = laneByKey(graph, laneKey);
    const ports = kind === 'in' ? lane.ins : lane.outs;
    if (!ports.length) fail('the path has no ' + kind + 'put', 'noEnd');
    if (stereo === ports.length > 1) return graph;
    if (kind === 'out') {
      if (stereo) return stereoOutput(graph, catalog, lane, count);
      const second = G.endOf(G.OUT, ports[1]);
      return Object.assign({}, graph, { connections: graph.connections.filter((c) => c.to !== second) });
    }
    return stereo ? stereoInput(graph, catalog, lane, count) : monoInput(graph, catalog, lane);
  }

  const api = { lanes, subgraph, freePorts, movePort, addLane, removeLane, firstFree, setWidth };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepGraphIo = api;
})(typeof window !== 'undefined' ? window : globalThis);
