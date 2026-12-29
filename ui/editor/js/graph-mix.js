/*
 * A MIX on its own (ADR-0007): dropped on a cable or an open end, it carries that signal on
 * its first branch and offers the other branches as inputs for an IN or an open end, e.g.
 * the amp's return in the four-cable method, or a second instrument. A mix whose branches
 * all come from one split is a parallel instead (graph-parallel.js). Pure, never mutates.
 * Plain script: window.HepGraphMix; also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  const isNode = typeof module !== 'undefined' && module.exports;
  const G = isNode ? require('./graph-model.js') : global.HepGraph;
  const BRANCHES = 2;

  /** Whether `id` is a mix with no split of its own. */
  const isOpenMix = (graph, id) => {
    const n = graph.nodes.find((x) => x.id === id);
    return !!n && n.type === G.MIX && !G.pairOf(graph, id);
  };

  /** Branches of an open mix nothing feeds yet: [{branch, to}] (to: the branch's first port). */
  function freeInputs(graph, id) {
    if (!isOpenMix(graph, id)) return [];
    const node = graph.nodes.find((x) => x.id === id);
    const ch = G.routeChannels(node);
    return [...Array(G.branchCount(node)).keys()].filter((b) => b > 0)
      .map((b) => ({ branch: b, to: G.endOf(id, b * ch) }))
      .filter((f) => !graph.connections.some((c) => c.to === f.to));
  }

  /** The signal of a cable ("<key>") or an open end ("open:<end>") enters a new mix `id` on branch 1. */
  function insertMix(graph, catalog, target, id) {
    const open = target.startsWith('open:');
    const sources = open ? endSides(graph, catalog, target.slice(5)) : cableEdges(graph, catalog, target);
    const ch = sources.length >= 2 ? 2 : 1;
    const node = { id, type: G.MIX, params: {}, config: { branches: BRANCHES, channels: ch } };
    const inside = new Set(open ? [] : sources);
    const added = sources.map((e, c) => ({ from: e.from, to: G.endOf(id, c) }));
    if (!open) sources.forEach((e, k) => added.push({ from: G.endOf(id, Math.min(k, ch - 1)), to: e.to }));
    return Object.assign({}, graph, {
      nodes: graph.nodes.concat([node]),
      connections: G.dedupe(graph.connections.filter((c) => !inside.has(c)).concat(added)),
    });
  }

  function cableEdges(graph, catalog, key) {
    const cable = G.cables(graph, catalog).find((c) => c.key === key);
    if (!cable) throw new Error('unknown cable ' + key);
    return cable.edges;
  }

  /** An open end and, when it is stereo, its right side ({from} pairs like a cable's edges). */
  function endSides(graph, catalog, from) {
    const Wire = isNode ? require('./graph-wire.js') : global.HepGraphWire;
    const right = Wire.rightOf(graph, catalog, from);
    return right ? [{ from }, { from: right }] : [{ from }];
  }

  /** What feeds `to`: an interface input {kind:'in', port}, a block {kind:'block', id}, or null. */
  function sourceOf(graph, to) {
    const c = graph.connections.find((x) => x.to === to);
    if (!c) return null;
    const f = G.parseEnd(c.from);
    return f.node === G.IN ? { kind: 'in', port: f.port } : { kind: 'block', id: f.node, from: c.from };
  }

  /**
   * Inputs of block `id` the player wires by choice, beside the chain it sits in: its auxiliary
   * inputs (a vocoder's voice) and, on an open mix, its branches after the first.
   */
  function feedable(graph, catalog, id) {
    const node = graph.nodes.find((x) => x.id === id);
    if (!node) return [];
    if (isOpenMix(graph, id)) {
      const ch = G.routeChannels(node);
      return [...Array(G.branchCount(node)).keys()].filter((b) => b > 0).map((b) => {
        const to = G.endOf(id, b * ch);
        return { to, kind: 'branch', branch: b, source: sourceOf(graph, to) };
      });
    }
    const d = catalog.get(node.type);
    const roles = (d && d.inputRoles) || [];
    return roles.map((r, i) => (r === 'aux' ? i : -1)).filter((i) => i >= 0).map((i) => {
      const to = G.endOf(id, i);
      return { to, kind: 'aux', name: (d.inputNames && d.inputNames[i]) || 'In ' + (i + 1), source: sourceOf(graph, to) };
    });
  }

  /**
   * Open ends of blocks that may feed `to` (a free branch of a split, a chain that leads
   * nowhere yet): never the block itself or one after it, which would make a loop.
   * [{from, node, branch}] (branch: the split branch, else null).
   */
  function openSources(graph, catalog, to) {
    const Wire = isNode ? require('./graph-wire.js') : global.HepGraphWire;
    const target = G.parseEnd(to).node;
    return Wire.openEnds(graph, catalog)
      .map((o) => ({ from: o.from, e: G.parseEnd(o.from) }))
      .filter(({ e }) => e.node !== G.IN && e.node !== target && !G.flowsTo(graph, target, e.node))
      .map(({ from, e }) => {
        const node = graph.nodes.find((n) => n.id === e.node);
        return { from, node: e.node, branch: node && node.type === G.SPLIT ? G.branchOf(node, e.port) : null };
      });
  }

  const api = { isOpenMix, freeInputs, insertMix, feedable, openSources };
  if (isNode) module.exports = api;
  else global.HepGraphMix = api;
})(typeof window !== 'undefined' ? window : globalThis);
