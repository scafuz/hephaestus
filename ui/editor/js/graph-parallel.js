/*
 * Parallel chains and moves on a graph document: a split (hep.split) sends the
 * signal to 2–8 branches, a mix (hep.mix) sums them; each branch is a cable
 * blocks can be dropped on. Pure, never mutates its input (like graph-model).
 * Plain script: window.HepGraphParallel; Node: module.exports.
 */
(function (global) {
  'use strict';

  const G = typeof module !== 'undefined' && module.exports ? require('./graph-model.js') : global.HepGraph;
  const { SPLIT, MIX, MAX_BRANCHES, parseEnd, endOf } = G;
  const nodeOf = (graph, id) => graph.nodes.find((n) => n.id === id);
  const withConfig = (node, patch) => Object.assign({}, node, { config: Object.assign({}, node.config, patch) });
  const fail = (message, i18n, vars) => Object.assign(new Error(message), { i18n, vars });

  function cableOf(graph, key, catalog) {
    const cable = G.cables(graph, catalog).find((c) => c.key === key);
    if (!cable) throw new Error('unknown cable ' + key);
    return cable;
  }

  /** Split + mix on a cable, `branches` empty branches (pass-through), mono or stereo like the cable. */
  function insertParallel(graph, catalog, key, branches) {
    const n = Math.max(2, Math.min(MAX_BRANCHES, branches || 2));
    const edges = cableOf(graph, key, catalog).edges;
    const ch = edges.length >= 2 ? 2 : 1;
    const splitId = G.uniqueId(graph, 'split');
    const mixId = G.uniqueId(Object.assign({}, graph, { nodes: graph.nodes.concat([{ id: splitId }]) }), 'mix');
    const config = { branches: n, channels: ch };
    const inside = new Set(edges);
    const added = [];
    for (let c = 0; c < ch; c++) added.push({ from: edges[c].from, to: endOf(splitId, c) });
    for (let p = 0; p < n * ch; p++) added.push({ from: endOf(splitId, p), to: endOf(mixId, p) });
    edges.forEach((e, k) => added.push({ from: endOf(mixId, Math.min(k, ch - 1)), to: e.to }));
    return Object.assign({}, graph, {
      nodes: graph.nodes.concat([{ id: splitId, type: SPLIT, params: {}, config }, { id: mixId, type: MIX, params: {}, config }]),
      connections: G.dedupe(graph.connections.filter((c) => !inside.has(c)).concat(added)),
    });
  }

  /** [splitId, mixId] of the parallel `id` (either end) belongs to. */
  function endsOf(graph, id) {
    const node = nodeOf(graph, id);
    if (!G.isRouting(node)) throw new Error(id + ' is not a split or mix');
    const other = G.pairOf(graph, id);
    if (!other && node.type === SPLIT) return [id, null]; // its branches end on OUTs (ADR-0007)
    if (!other) return [null, id]; // a mix bringing other inputs in (graph-mix.js)
    return node.type === SPLIT ? [id, other] : [other, id];
  }

  function addBranch(graph, catalog, id) {
    const [splitId, mixId] = endsOf(graph, id);
    if (!splitId) return addMixBranch(graph, mixId);
    const split = nodeOf(graph, splitId);
    const n = G.branchCount(split);
    if (n >= MAX_BRANCHES) throw fail(`at most ${MAX_BRANCHES} branches`, 'graph.maxBranches', { max: MAX_BRANCHES });
    if (!mixId) { // a new open branch: the player drops blocks on it and ends it on an OUT
      return Object.assign({}, graph, { nodes: graph.nodes.map((x) => (x.id === splitId ? withConfig(x, { branches: n + 1 }) : x)) });
    }
    const sCh = G.routeChannels(split);
    const mCh = G.routeChannels(nodeOf(graph, mixId)); // a mono split can feed a stereo mix (a branch turned stereo)
    const added = [];
    for (let c = 0; c < mCh; c++) added.push({ from: endOf(splitId, n * sCh + Math.min(c, sCh - 1)), to: endOf(mixId, n * mCh + c) });
    return Object.assign({}, graph, {
      nodes: graph.nodes.map((x) => (x.id === splitId || x.id === mixId ? withConfig(x, { branches: n + 1 }) : x)),
      connections: graph.connections.concat(added),
    });
  }

  /** Every node in branch `b`, nested parallels included (walks forward to the mix). */
  function branchNodes(graph, splitId, mixId, b) {
    const ch = G.routeChannels(nodeOf(graph, splitId));
    const starts = graph.connections.filter((c) => {
      const f = parseEnd(c.from);
      return f.node === splitId && Math.floor(f.port / ch) === b;
    }).map((c) => parseEnd(c.to).node);
    const seen = new Set();
    const queue = starts.filter((id) => id !== mixId);
    while (queue.length) {
      const id = queue.shift();
      if (seen.has(id) || id === mixId || id === G.OUT) continue;
      seen.add(id);
      for (const c of graph.connections) if (parseEnd(c.from).node === id) queue.push(parseEnd(c.to).node);
    }
    return seen;
  }

  /** Shifts the ports of branches after `b` down by one branch on the routing node `id`. */
  const shiftEnd = (end, id, b, ch) => {
    const e = parseEnd(end);
    return e.node === id && Math.floor(e.port / ch) > b ? endOf(id, e.port - ch) : end;
  };

  /** The mix's branch levels follow their branches: level_{b+1} goes, the later ones move down. */
  function shiftLevels(params, b, n) {
    const out = Object.assign({}, params);
    for (let k = b + 1; k <= n; k++) {
      const next = 'level_' + (k + 1);
      if (Object.hasOwn(out, next)) out['level_' + k] = out[next];
      else delete out['level_' + k];
    }
    delete out['level_' + (n + 1)];
    return out;
  }

  /** Deletes branch `b` with its blocks; with two branches the parallel dissolves into the remaining one. */
  function removeBranch(graph, catalog, id, b) {
    const [splitId, mixId] = endsOf(graph, id);
    if (!mixId) return removeOpenBranch(graph, catalog, splitId, b);
    if (!splitId) return removeMixBranch(graph, catalog, mixId, b);
    const split = nodeOf(graph, splitId);
    const n = G.branchCount(split);
    const sCh = G.routeChannels(split);
    const mCh = G.routeChannels(nodeOf(graph, mixId));
    if (b < 0 || b >= n) throw new Error('no branch ' + b);
    const gone = branchNodes(graph, splitId, mixId, b);
    const inBranch = (end, nodeId, ch) => {
      const e = parseEnd(end);
      return e.node === nodeId && Math.floor(e.port / ch) === b;
    };
    const kept = graph.connections.filter((c) => !gone.has(parseEnd(c.from).node) && !gone.has(parseEnd(c.to).node) &&
      !inBranch(c.from, splitId, sCh) && !inBranch(c.to, mixId, mCh));
    const next = Object.assign({}, graph, {
      nodes: graph.nodes.filter((x) => !gone.has(x.id)).map((x) => {
        if (x.id === splitId) return withConfig(x, { branches: n - 1 });
        if (x.id === mixId) return Object.assign(withConfig(x, { branches: n - 1 }), { params: shiftLevels(x.params || {}, b, n - 1) });
        return x;
      }),
      connections: kept.map((c) => ({ from: shiftEnd(c.from, splitId, b, sCh), to: shiftEnd(c.to, mixId, b, mCh) })),
    });
    const narrowed = G.narrowStereo(next, catalog, [mixId]); // the branch that made the mix stereo may be gone
    return n - 1 < 2 ? dissolve(narrowed, catalog, splitId) : narrowed;
  }

  /** Branch `b` of a split with no mix goes, with its blocks and its cables to OUTs. */
  function removeOpenBranch(graph, catalog, splitId, b) {
    const split = nodeOf(graph, splitId);
    const n = G.branchCount(split);
    const ch = G.routeChannels(split);
    if (b < 0 || b >= n) throw new Error('no branch ' + b);
    const gone = branchNodes(graph, splitId, null, b);
    const own = (end) => {
      const e = parseEnd(end);
      return e.node === splitId && Math.floor(e.port / ch) === b;
    };
    const kept = graph.connections.filter((c) => !gone.has(parseEnd(c.from).node) && !gone.has(parseEnd(c.to).node) && !own(c.from));
    const next = Object.assign({}, graph, {
      nodes: graph.nodes.filter((x) => !gone.has(x.id)).map((x) => (x.id === splitId ? withConfig(x, { branches: n - 1 }) : x)),
      connections: kept.map((c) => ({ from: shiftEnd(c.from, splitId, b, ch), to: c.to })),
    });
    return n - 1 < 2 ? dissolveOpen(next, catalog, splitId) : next;
  }

  /** A split with no mix goes: branch 1 stays in series, the other branches lose their feed. */
  function dissolveOpen(graph, catalog, splitId) {
    const ch = G.routeChannels(nodeOf(graph, splitId));
    const sources = [...Array(ch).keys()].map((c) => graph.connections.filter((x) => x.to === endOf(splitId, c)).map((x) => x.from));
    const heads = [...Array(ch).keys()].map((c) => graph.connections.filter((x) => x.from === endOf(splitId, c)).map((x) => x.to));
    const added = [];
    heads.forEach((list, c) => list.forEach((head) => sources[Math.min(c, sources.length - 1)].forEach((src) => added.push({ from: src, to: head }))));
    const touches = (c) => parseEnd(c.from).node === splitId || parseEnd(c.to).node === splitId;
    const series = Object.assign({}, graph, {
      nodes: graph.nodes.filter((x) => x.id !== splitId),
      connections: G.dedupe(graph.connections.filter((c) => !touches(c)).concat(added)),
    });
    return carryStereo(series, catalog);
  }

  /** A mix with no split gets one more input branch, free for an IN or an open end. */
  function addMixBranch(graph, mixId) {
    const n = G.branchCount(nodeOf(graph, mixId));
    if (n >= MAX_BRANCHES) throw fail(`at most ${MAX_BRANCHES} branches`, 'graph.maxBranches', { max: MAX_BRANCHES });
    return Object.assign({}, graph, { nodes: graph.nodes.map((x) => (x.id === mixId ? withConfig(x, { branches: n + 1 }) : x)) });
  }

  /** Branch `b` of a mix with no split loses its feed; with one branch left the mix goes. */
  function removeMixBranch(graph, catalog, mixId, b) {
    const mix = nodeOf(graph, mixId);
    const n = G.branchCount(mix);
    const ch = G.routeChannels(mix);
    if (b < 0 || b >= n) throw new Error('no branch ' + b);
    const own = (end) => {
      const e = parseEnd(end);
      return e.node === mixId && Math.floor(e.port / ch) === b;
    };
    const next = Object.assign({}, graph, {
      nodes: graph.nodes.map((x) => (x.id === mixId ? Object.assign(withConfig(x, { branches: n - 1 }), { params: shiftLevels(x.params || {}, b, n - 1) }) : x)),
      connections: graph.connections.filter((c) => !own(c.to)).map((c) => ({ from: c.from, to: shiftEnd(c.to, mixId, b, ch) })),
    });
    return n - 1 < 2 ? dissolveMix(next, catalog, mixId) : next;
  }

  /** A mix with no split goes: its first branch carries on in series, the other inputs are dropped. */
  function dissolveMix(graph, catalog, mixId) {
    const ch = G.routeChannels(nodeOf(graph, mixId));
    const sources = [...Array(ch).keys()].map((c) => graph.connections.filter((x) => x.to === endOf(mixId, c)).map((x) => x.from));
    const dests = graph.connections.filter((x) => parseEnd(x.from).node === mixId);
    const added = dests.flatMap((x) => sources[Math.min(parseEnd(x.from).port, ch - 1)].map((src) => ({ from: src, to: x.to })));
    const touches = (c) => parseEnd(c.from).node === mixId || parseEnd(c.to).node === mixId;
    return Object.assign({}, graph, {
      nodes: graph.nodes.filter((x) => x.id !== mixId),
      connections: G.dedupe(graph.connections.filter((c) => !touches(c)).concat(added)),
    });
  }

  /**
   * Removes split and mix and keeps every block: the branches play one after
   * the other (branch 1, then 2, …); empty branches vanish.
   */
  function dissolve(graph, catalog, id) {
    const [splitId, mixId] = endsOf(graph, id);
    if (!mixId) return dissolveOpen(graph, catalog, splitId);
    if (!splitId) return dissolveMix(graph, catalog, mixId);
    const split = nodeOf(graph, splitId);
    const n = G.branchCount(split);
    const sCh = G.routeChannels(split);
    const mCh = G.routeChannels(nodeOf(graph, mixId));
    const sides = (k) => [...Array(k).keys()];
    const from = (nodeId, port) => graph.connections.filter((c) => c.to === endOf(nodeId, port)).map((c) => c.from);
    const to = (nodeId, port) => graph.connections.filter((c) => c.from === endOf(nodeId, port)).map((c) => c.to);
    const side = (list, c) => list[Math.min(c, list.length - 1)]; // a mono source feeds both sides
    const added = [];
    let current = sides(sCh).map((c) => from(splitId, c)); // sources per side
    for (let b = 0; b < n; b++) {
      const heads = sides(sCh).map((c) => to(splitId, b * sCh + c).filter((e) => parseEnd(e).node !== mixId));
      if (heads.every((h) => h.length === 0)) continue; // empty branch
      heads.forEach((list, c) => list.forEach((head) => side(current, c).forEach((src) => added.push({ from: src, to: head }))));
      current = sides(mCh).map((c) => from(mixId, b * mCh + c));
    }
    for (let c = 0; c < mCh; c++) to(mixId, c).forEach((dest) => side(current, c).forEach((src) => added.push({ from: src, to: dest })));
    const touches = (c) => [c.from, c.to].some((e) => [splitId, mixId].includes(parseEnd(e).node));
    const series = Object.assign({}, graph, {
      nodes: graph.nodes.filter((x) => x.id !== splitId && x.id !== mixId),
      connections: G.dedupe(graph.connections.filter((c) => !touches(c)).concat(added)),
    });
    return carryStereo(series, catalog);
  }

  /**
   * After the branches go in series, a stereo-out block whose right output
   * now leads nowhere carries it on, like a block just inserted there.
   */
  function carryStereo(graph, catalog) {
    let next = graph;
    for (const node of graph.nodes) {
      const d = catalog.get(node.type);
      const feeds = (port) => next.connections.some((c) => c.from === endOf(node.id, port));
      if (!G.isRouting(node) && d && d.outputs >= 2 && feeds(0) && !feeds(1)) next = G.propagateStereo(next, catalog, node.id);
    }
    return next;
  }

  /** Deleting a block: a split or mix dissolves its parallel, anything else is bridged. */
  const remove = (graph, catalog, id) => (G.isRouting(nodeOf(graph, id)) ? dissolve(graph, catalog, id) : G.removeNode(graph, catalog, id));

  /** Moves a block, with its settings, onto another cable. */
  function moveNode(graph, catalog, id, key) {
    const node = nodeOf(graph, id);
    if (!node) throw new Error('unknown node ' + id);
    if (G.isRouting(node)) throw fail('a split or mix (routing) cannot be moved: remove the parallel instead', 'graph.cannotMoveRouting');
    const cable = cableOf(graph, key, catalog);
    if (cable.from === id || cable.to === id) return graph; // dropped next to itself
    const without = G.removeNode(graph, catalog, id);
    cableOf(without, key, catalog);
    return G.insertNode(without, catalog, key, node.type, id, node);
  }

  const api = { SPLIT, MIX, insertParallel, addBranch, removeBranch, dissolve, remove, moveNode, pairOf: G.pairOf, branchNodes };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepGraphParallel = api;
})(typeof window !== 'undefined' ? window : globalThis);
