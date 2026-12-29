/*
 * What the rig editor tells the player about a graph (ADR-0007): a loop is an
 * error (the engine refuses it); a branch that ends nowhere, a block nothing
 * feeds, an IN feeding nothing and an OUT nothing feeds are warnings (the engine
 * runs them, to no use); a stereo chain folded into a mono OUT is a note.
 * Each finding: {level: 'error'|'warning'|'info', i18n, vars, at} where `at` is a
 * block id or an end id ("in:0", "out:2"). Pure.
 * Plain script: window.HepGraphDiagnose; node: module.exports.
 */
(function (global) {
  'use strict';

  const G = global.HepGraph;
  const FOLD_DB = -6.02;
  const finding = (level, key, at, vars) => ({ level, i18n: 'graph.warn.' + key, vars: Object.assign({ at }, vars), at });

  /** A block on a cycle of block-to-block connections, or null. */
  function loopAt(graph) {
    const next = new Map(graph.nodes.map((n) => [n.id, []]));
    for (const c of graph.connections) {
      const f = G.parseEnd(c.from).node;
      const t = G.parseEnd(c.to).node;
      if (next.has(f) && next.has(t)) next.get(f).push(t);
    }
    const state = new Map(); // 1 visiting, 2 done
    const visit = (id) => {
      state.set(id, 1);
      for (const t of next.get(id)) {
        if (state.get(t) === 1) return t;
        if (!state.has(t)) {
          const hit = visit(t);
          if (hit) return hit;
        }
      }
      state.set(id, 2);
      return null;
    };
    for (const n of graph.nodes) {
      if (state.has(n.id)) continue;
      const hit = visit(n.id);
      if (hit) return hit;
    }
    return null;
  }

  function endFindings(graph, list) {
    const out = [];
    for (const e of list) {
      const node = e.kind === 'in' ? G.IN : G.OUT;
      const ends = e.ports.map((p) => G.endOf(node, p));
      const cables = graph.connections.filter((c) => ends.includes(e.kind === 'in' ? c.from : c.to));
      if (!cables.length) out.push(finding('warning', e.kind === 'in' ? 'unusedIn' : 'silentOut', e.id, { n: e.ports[0] + 1 }));
      const folded = e.kind === 'out' && e.ports.length === 1 && cables.some((c) => typeof c.gainDb === 'number' && Math.abs(c.gainDb - FOLD_DB) < 0.01);
      if (folded) out.push(finding('info', 'foldToMono', e.id, { n: e.ports[0] + 1 }));
    }
    return out;
  }

  function blockFindings(graph, catalog) {
    const out = [];
    for (const n of graph.nodes) {
      const d = catalog.get(n.type);
      const routing = G.isRouting(n);
      if (!routing && (!d || d.inputs === 0 || d.outputs === 0)) continue; // generators, meters: nothing to check
      const fedPorts = graph.connections.filter((c) => G.parseEnd(c.to).node === n.id).map((c) => G.parseEnd(c.to).port);
      const unfed = n.type === G.MIX ? !fedPorts.length : !fedPorts.includes(0);
      if (unfed) out.push(finding('warning', 'unfedBlock', n.id, { block: n.id }));
      if (!graph.connections.some((c) => G.parseEnd(c.from).node === n.id)) out.push(finding('warning', 'danglingBranch', n.id, { block: n.id }));
    }
    return out;
  }

  /** Findings for `graph`, given its ends (graph-ends.js ends()). */
  function diagnose(graph, catalog, list) {
    const loop = loopAt(graph);
    const found = loop ? [finding('error', 'loop', loop, { block: loop })] : [];
    return found.concat(blockFindings(graph, catalog), endFindings(graph, list));
  }

  const api = { diagnose, loopAt };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepGraphDiagnose = api;
})(typeof window !== 'undefined' ? window : globalThis);
