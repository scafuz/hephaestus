/*
 * Rewiring for an IN or OUT turning mono or stereo (graph-ends.js setEndWidth).
 * An OUT turning stereo gives its second port each source's right side; a stereo
 * source into an OUT turning mono is folded (L and R both at −6 dB). An IN turning
 * stereo feeds the right side to the blocks after it and stereo carries on down the
 * chain; back to mono, the blocks narrow to one channel again. Pure: never mutates.
 * Plain script: window.HepGraphEndsWidth; node: module.exports.
 */
(function (global) {
  'use strict';

  const G = global.HepGraph;
  const FOLD_DB = -6.02;
  const fail = (text, i18n, vars) => { throw Object.assign(new Error(text), { i18n: 'io.errors.' + i18n, vars: vars || {} }); };
  const withConnections = (graph, connections) => Object.assign({}, graph, { connections: G.dedupe(connections) });
  const withoutGain = (c) => ({ from: c.from, to: c.to });
  const isFold = (c) => typeof c.gainDb === 'number' && Math.abs(c.gainDb - FOLD_DB) < 0.01;

  /** The right side next to a source end, or the same end when it is mono. */
  function rightOf(graph, catalog, from) {
    const f = G.parseEnd(from);
    if (f.node === G.IN) return from;
    const node = graph.nodes.find((n) => n.id === f.node);
    if (G.isRouting(node)) return G.routeChannels(node) === 2 && f.port % 2 === 0 ? G.endOf(f.node, f.port + 1) : from;
    return f.port === 0 && G.portCount(graph, catalog, f.node).outputs >= 2 ? G.endOf(f.node, 1) : from;
  }

  function stereoOut(graph, catalog, q) {
    const left = G.endOf(G.OUT, q);
    const right = G.endOf(G.OUT, q + 1);
    const into = graph.connections.filter((c) => c.to === left);
    if (into.some(isFold)) { // unfold: each right side goes back to the right port
      const froms = new Set(into.map((c) => c.from));
      const isRightSide = (from) => {
        const e = G.parseEnd(from);
        return e.port > 0 && froms.has(G.endOf(e.node, e.port - 1));
      };
      return withConnections(graph, graph.connections.map((c) => {
        if (c.to !== left) return c;
        return isRightSide(c.from) ? { from: c.from, to: right } : withoutGain(c);
      }));
    }
    const added = into.map((c) => ({ from: rightOf(graph, catalog, c.from), to: right }));
    return withConnections(graph, graph.connections.concat(added));
  }

  function monoOut(graph, q) {
    const left = G.endOf(G.OUT, q);
    const right = G.endOf(G.OUT, q + 1);
    const leftFrom = new Set(graph.connections.filter((c) => c.to === left).map((c) => c.from));
    const rightFrom = graph.connections.filter((c) => c.to === right).map((c) => c.from);
    if (rightFrom.every((f) => leftFrom.has(f))) return withConnections(graph, graph.connections.filter((c) => c.to !== right));
    return withConnections(graph, graph.connections.map((c) => {
      if (c.to === right) return { from: c.from, to: left, gainDb: FOLD_DB };
      if (c.to === left) return { from: c.from, to: left, gainDb: FOLD_DB };
      return c;
    }));
  }

  /** The OUT end of `list` holding port q. */
  const outEnd = (list, q) => list.find((e) => e.kind === 'out' && e.ports.includes(q));

  function stereoIn(graph, catalog, p, list) {
    const left = G.endOf(G.IN, p);
    const right = G.endOf(G.IN, p + 1);
    let g = graph;
    for (const c of graph.connections.filter((x) => x.from === left)) {
      const t = G.parseEnd(c.to);
      if (t.node === G.OUT) {
        const out = outEnd(list, t.port);
        if (out && out.ports[1] === t.port) continue; // the right output: handled with the left one
        if (!out || out.ports.length < 2) fail('make the output stereo first', 'outputFirst');
        const pair = G.endOf(G.OUT, out.ports[1]);
        g = withConnections(g, g.connections.map((x) => (x.from === left && x.to === pair ? { from: right, to: pair } : x)));
        continue;
      }
      const node = g.nodes.find((n) => n.id === t.node);
      const d = node && catalog.get(node.type);
      if (!d || G.mainInputs(d) !== 1 || (d.maxChannels || 1) < 2) fail(`${t.node} is mono only: it cannot take a stereo input`, 'monoOnly', { block: t.node });
      g = withConnections(g, g.connections.concat([{ from: right, to: G.endOf(t.node, 1) }]));
      g = G.propagateStereo(g, catalog, t.node);
    }
    return g;
  }

  function monoIn(graph, catalog, p) {
    const left = G.endOf(G.IN, p);
    const right = G.endOf(G.IN, p + 1);
    const fed = graph.connections.filter((c) => c.from === right).map((c) => G.parseEnd(c.to).node).filter((n) => n !== G.OUT);
    const g = withConnections(graph, graph.connections.map((c) => (c.from === right ? { from: left, to: c.to } : c)));
    return G.narrowStereo(g, catalog, fed);
  }

  /** The connections of `graph` for `end` (an ends() entry) turning stereo or mono; `list` is every end. */
  function rewire(graph, catalog, end, stereo, list) {
    const first = end.ports[0];
    if (end.kind === 'out') return stereo ? stereoOut(graph, catalog, first) : monoOut(graph, first);
    return stereo ? stereoIn(graph, catalog, first, list) : monoIn(graph, catalog, first);
  }

  const api = { rewire, rightOf, FOLD_DB };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepGraphEndsWidth = api;
})(typeof window !== 'undefined' ? window : globalThis);
