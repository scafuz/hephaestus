/*
 * Inputs and outputs of a rig as blocks (ADR-0007): an IN or an OUT is bound to one
 * interface port or to a stereo pair, and is a view over the graph's in:N / out:N
 * connection ends. The audio is in the connections; the grouping of ports, and ends
 * not wired yet, are in graph.ui.rig.ends (the engine never reads `ui`). Graphs saved
 * before have no ui.rig: their ends are inferred from the connections, and the first
 * edit records them. Pure: never mutates its input.
 * Plain script: window.HepGraphEnds; node: module.exports.
 */
(function (global) {
  'use strict';

  const G = global.HepGraph;
  const FOLD_DB = -6.02; // L+R into a mono output: each side at half amplitude

  const fail = (text, i18n, vars) => { throw Object.assign(new Error(text), { i18n: 'io.errors.' + i18n, vars: vars || {} }); };
  const inUse = (kind, port) => fail(`${kind === 'in' ? 'input' : 'output'} ${port + 1} in use`, kind === 'in' ? 'inputInUse' : 'outputInUse', { n: port + 1 });
  const portNode = (kind) => (kind === 'in' ? G.IN : G.OUT);
  const field = (kind) => (kind === 'in' ? 'from' : 'to');
  const touches = (c, kind, port) => c[field(kind)] === G.endOf(portNode(kind), port);
  const goodPorts = (ports) => Array.isArray(ports) && (ports.length === 1 || ports.length === 2)
    && ports.every((p) => Number.isInteger(p) && p >= 0) && (ports.length === 1 || ports[1] === ports[0] + 1);
  const makeEnd = (kind, ports, declared) => ({ id: kind + ':' + ports[0], kind, ports: ports.slice(), declared });

  /** Declared ends: well formed, and none taking a port an earlier one took. */
  function declaredEnds(graph) {
    const rig = graph.ui && graph.ui.rig;
    if (!rig || !Array.isArray(rig.ends)) return [];
    const taken = { in: new Set(), out: new Set() };
    const list = [];
    for (const e of rig.ends) {
      if (!e || (e.kind !== 'in' && e.kind !== 'out') || !goodPorts(e.ports)) continue;
      if (e.ports.some((p) => taken[e.kind].has(p))) continue;
      e.ports.forEach((p) => taken[e.kind].add(p));
      list.push(makeEnd(e.kind, e.ports, true));
    }
    return list;
  }

  const sourcesOf = (graph, end) => graph.connections.filter((c) => c.to === end).map((c) => c.from);

  /** in:p and in:p+1 feed the two main inputs of the same block: one stereo IN. */
  function pairsIn(graph, catalog, p) {
    const left = graph.connections.filter((c) => c.from === G.endOf(G.IN, p)).map((c) => G.parseEnd(c.to));
    return left.some((t) => {
      if (t.node === G.OUT || t.port % 2 !== 0) return false;
      const node = graph.nodes.find((n) => n.id === t.node);
      if (node && G.isAux(catalog.get(node.type), t.port + 1)) return false;
      return graph.connections.some((c) => c.from === G.endOf(G.IN, p + 1) && c.to === G.endOf(t.node, t.port + 1));
    });
  }

  /** out:p+1 takes the right side (or the same signal) of what feeds out:p: one stereo OUT. */
  function pairsOut(graph, p) {
    const left = sourcesOf(graph, G.endOf(G.OUT, p));
    const right = sourcesOf(graph, G.endOf(G.OUT, p + 1));
    if (!left.length || !right.length) return false;
    return right.every((r) => {
      const e = G.parseEnd(r);
      return left.includes(r) || (e.port > 0 && e.node !== G.IN && left.includes(G.endOf(e.node, e.port - 1)));
    });
  }

  /** Ends for the ports the connections use and no declared end covers. */
  function inferredEnds(graph, catalog, declared) {
    const list = [];
    for (const kind of ['in', 'out']) {
      const taken = new Set(declared.filter((e) => e.kind === kind).flatMap((e) => e.ports));
      const used = new Set();
      for (const c of graph.connections) {
        const e = G.parseEnd(c[field(kind)]);
        if (e.node === portNode(kind) && !taken.has(e.port)) used.add(e.port);
      }
      const ports = [...used].sort((a, b) => a - b);
      for (let i = 0; i < ports.length; i++) {
        const p = ports[i];
        const pair = ports[i + 1] === p + 1 && (kind === 'in' ? pairsIn(graph, catalog, p) : pairsOut(graph, p));
        list.push(makeEnd(kind, pair ? [p, p + 1] : [p], false));
        if (pair) i++;
      }
    }
    return list;
  }

  /** Every IN and OUT: {id, kind, ports, declared}, inputs first, by port. */
  function ends(graph, catalog) {
    const declared = declaredEnds(graph);
    const all = declared.concat(inferredEnds(graph, catalog, declared));
    return all.sort((a, b) => (a.kind === b.kind ? a.ports[0] - b.ports[0] : a.kind === 'in' ? -1 : 1));
  }

  const endById = (graph, catalog, id) => {
    const e = ends(graph, catalog).find((x) => x.id === id);
    if (!e) fail('no such end ' + id, 'noEnd');
    return e;
  };

  /** The graph with these ends recorded (merged into ui) and the interface counts they need. */
  function withEnds(graph, list) {
    const top = (kind) => Math.max(0, ...list.filter((e) => e.kind === kind).flatMap((e) => e.ports.map((p) => p + 1)));
    const io = Object.assign({}, graph.io, {
      inputs: Math.max((graph.io && graph.io.inputs) || 0, top('in')),
      outputs: Math.max((graph.io && graph.io.outputs) || 0, top('out')),
    });
    const rig = { version: 1, ends: list.map((e) => ({ kind: e.kind, ports: e.ports.slice() })) };
    return Object.assign({}, graph, { io, ui: Object.assign({}, graph.ui, { rig }) });
  }

  function checkFree(list, kind, ports, exceptId) {
    const taken = new Set(list.filter((e) => e.kind === kind && e.id !== exceptId).flatMap((e) => e.ports));
    const clash = ports.find((p) => taken.has(p));
    if (clash !== undefined) inUse(kind, clash);
  }

  /** A new IN or OUT on free ports, not wired yet. */
  function addEnd(graph, catalog, kind, ports) {
    if ((kind !== 'in' && kind !== 'out') || !goodPorts(ports)) fail('ports must be one port or two side by side', 'badPorts');
    const list = ends(graph, catalog);
    checkFree(list, kind, ports);
    return withEnds(graph, list.concat([makeEnd(kind, ports, true)]));
  }

  /** Removes an end and its cables: blocks after an IN stay unfed, blocks before an OUT stay open. */
  function removeEnd(graph, catalog, id) {
    const end = endById(graph, catalog, id);
    const rest = ends(graph, catalog).filter((e) => e.id !== id);
    const connections = graph.connections.filter((c) => !end.ports.some((p) => touches(c, end.kind, p)));
    return withEnds(Object.assign({}, graph, { connections }), rest);
  }

  /** Moves an end (and its pair) to start at `port`. */
  function rebind(graph, catalog, id, port) {
    const end = endById(graph, catalog, id);
    const target = end.ports.map((p) => port + (p - end.ports[0]));
    const list = ends(graph, catalog);
    checkFree(list, end.kind, target, id);
    const node = portNode(end.kind);
    const map = new Map(end.ports.map((p, i) => [G.endOf(node, p), G.endOf(node, target[i])]));
    const f = field(end.kind);
    const connections = graph.connections.map((c) => (map.has(c[f]) ? Object.assign({}, c, { [f]: map.get(c[f]) }) : c));
    const moved = list.map((e) => (e.id === id ? makeEnd(e.kind, target, true) : e));
    return withEnds(Object.assign({}, graph, { connections }), moved);
  }

  /** The first port below `count` no end of that kind uses, or null. */
  function freePort(graph, catalog, kind, count) {
    const taken = new Set(ends(graph, catalog).filter((e) => e.kind === kind).flatMap((e) => e.ports));
    for (let p = 0; p < count; p++) if (!taken.has(p)) return p;
    return null;
  }

  const isNode = typeof module !== 'undefined' && module.exports;
  /* eslint-disable global-require */
  const W = () => global.HepGraphEndsWidth || (isNode ? require('./graph-ends-width.js') : null);
  const D = () => global.HepGraphDiagnose || (isNode ? require('./graph-diagnose.js') : null);

  /** What the editor should tell the player about the graph: see graph-diagnose.js. */
  const diagnose = (graph, catalog) => D().diagnose(graph, catalog, ends(graph, catalog));

  /** Mono (one port) or stereo (two side by side, the second free and below `count`). */
  function setEndWidth(graph, catalog, id, stereo, count) {
    const end = endById(graph, catalog, id);
    if (stereo === (end.ports.length === 2)) return graph;
    const list = ends(graph, catalog);
    const first = end.ports[0];
    if (stereo) {
      if (first + 1 >= count) {
        const name = end.kind === 'in' ? 'input' : 'output';
        fail(`no ${name} ${first + 2} on the interface`, end.kind === 'in' ? 'noInput' : 'noOutput', { n: first + 2 });
      }
      checkFree(list, end.kind, [first + 1], id);
    }
    const ports = stereo ? [first, first + 1] : [first];
    const wired = W().rewire(graph, catalog, end, stereo, list);
    return withEnds(wired, list.map((e) => (e.id === id ? makeEnd(e.kind, ports, true) : e)));
  }

  /**
   * Connected chains of the graph, for the view: {key, ins, outs, nodes} with the ends and
   * block ids each holds, ordered by first IN; chains without an IN (an OUT not wired yet) last.
   */
  function components(graph, catalog) {
    const list = ends(graph, catalog);
    const parent = new Map();
    const find = (x) => {
      if (!parent.has(x)) parent.set(x, x);
      let r = x;
      while (parent.get(r) !== r) r = parent.get(r);
      parent.set(x, r);
      return r;
    };
    const union = (a, b) => parent.set(find(a), find(b));
    const endOfPort = (kind, port) => list.find((e) => e.kind === kind && e.ports.includes(port));
    const keyOf = (end) => {
      const e = G.parseEnd(end);
      if (e.node === G.IN || e.node === G.OUT) {
        const owner = endOfPort(e.node === G.IN ? 'in' : 'out', e.port);
        return owner ? owner.id : e.node + ':' + e.port;
      }
      return e.node;
    };
    list.forEach((e) => find(e.id));
    graph.nodes.forEach((n) => find(n.id));
    graph.connections.forEach((c) => union(keyOf(c.from), keyOf(c.to)));
    const byRoot = new Map();
    const group = (x) => {
      const r = find(x);
      if (!byRoot.has(r)) byRoot.set(r, { ins: [], outs: [], nodes: [] });
      return byRoot.get(r);
    };
    list.forEach((e) => group(e.id)[e.kind === 'in' ? 'ins' : 'outs'].push(e));
    graph.nodes.forEach((n) => group(n.id).nodes.push(n.id));
    const out = [...byRoot.values()].map((c) => Object.assign({ key: (c.ins[0] || c.outs[0] || { id: 'n:' + c.nodes[0] }).id }, c));
    const rank = (c) => (c.ins.length ? c.ins[0].ports[0] : 1e9);
    return out.sort((a, b) => rank(a) - rank(b) || (a.outs[0] ? a.outs[0].ports[0] : 1e9) - (b.outs[0] ? b.outs[0].ports[0] : 1e9));
  }

  /** The graph restricted to one chain of components(): its blocks and the cables touching them or its ports. */
  function subgraph(graph, chain) {
    const ids = new Set(chain.nodes);
    const ports = { in: new Set(chain.ins.flatMap((e) => e.ports)), out: new Set(chain.outs.flatMap((e) => e.ports)) };
    const inChain = (end) => {
      const e = G.parseEnd(end);
      if (e.node === G.IN) return ports.in.has(e.port);
      if (e.node === G.OUT) return ports.out.has(e.port);
      return ids.has(e.node);
    };
    return Object.assign({}, graph, {
      nodes: graph.nodes.filter((n) => ids.has(n.id)),
      connections: graph.connections.filter((c) => inChain(c.from) && inChain(c.to)),
    });
  }

  const api = { FOLD_DB, ends, components, subgraph, diagnose, withEnds, addEnd, removeEnd, rebind, freePort, setEndWidth, fail, inUse };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepGraphEnds = api;
})(typeof window !== 'undefined' ? window : globalThis);
