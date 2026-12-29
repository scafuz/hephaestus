/*
 * Layout placeholders for the graph view. Pure, never mutates its input.
 * - open: an open end (a block or IN feeding nothing, a free split branch) gets a box to drop on;
 * - slot: an empty branch (split → mix directly) gets a box to drop blocks on;
 * - pass: a cable that skips columns (a branch shorter than its neighbours)
 *   runs through invisible passes, one per skipped column, so it stays on its
 *   branch's row and only curves into the mix at the end.
 * Plain script: window.HepGraphLayout; Node: module.exports.
 */
(function (global) {
  'use strict';

  const G = typeof module !== 'undefined' && module.exports ? require('./graph-model.js') : global.HepGraph;
  const SLOT_SEP = '~'; // "<split>~<branch>"
  const PASS_SEP = '^'; // "<from>^<to>^<k>"
  const OPEN_SEP = '~'; // "open~<end>": a drop box at an open end (graph-wire.js openEnds)
  const pairKey = (from, to) => from + '>' + to;
  const isSplit = (graph, id) => graph.nodes.some((n) => n.id === id && n.type === G.SPLIT);

  /** Empty branches → slots, keyed by cable key. */
  function slotsOf(graph) {
    const slots = new Map();
    for (const c of G.cables(graph)) {
      const from = graph.nodes.find((n) => n.id === c.from);
      if (!from || from.type !== G.SPLIT || G.pairOf(graph, c.from) !== c.to) continue;
      slots.set(c.key, { id: c.from + SLOT_SEP + c.fromBranch, split: c.from, branch: c.fromBranch, key: c.key });
    }
    return slots;
  }

  function withSlots(graph, slots) {
    const extra = [...slots.values()].flatMap((s) => [
      { from: G.endOf(s.split, 0), to: G.endOf(s.id, 0) },
      { from: G.endOf(s.id, 0), to: G.endOf(G.pairOf(graph, s.split), 0) },
    ]);
    return Object.assign({}, graph, {
      nodes: graph.nodes.concat([...slots.values()].map((s) => ({ id: s.id, type: 'slot' }))),
      connections: graph.connections.concat(extra),
    });
  }

  /** Open ends as nodes fed by their source (an IN's open end lands in the first column). */
  function withOpens(graph, opens) {
    if (!opens.size) return graph;
    return Object.assign({}, graph, {
      nodes: graph.nodes.concat([...opens.values()].map((o) => ({ id: o.id, type: 'open' }))),
      connections: graph.connections.concat([...opens.values()].map((o) => ({ from: o.from, to: G.endOf(o.id, 0) }))),
    });
  }

  /** Node pairs whose connection skips at least one column, with the passes that fill the gap. */
  function passesOf(graph, slotIds) {
    const depth = G.layout(graph).depth;
    const passes = new Map();
    for (const c of graph.connections) {
      const from = G.parseEnd(c.from).node;
      const to = G.parseEnd(c.to).node;
      if (from === G.IN || to === G.OUT || !depth.has(from) || !depth.has(to)) continue;
      if (isSplit(graph, from)) continue; // split → mix directly is an empty branch: its slot takes the column
      const gap = depth.get(to) - depth.get(from) - 1;
      const key = pairKey(from, to);
      if (gap < 1 || passes.has(key)) continue;
      const ids = [...Array(gap).keys()].map((k) => [from, to, k].join(PASS_SEP));
      passes.set(key, { ids, small: slotIds.has(from) });
    }
    return passes;
  }

  function withPasses(graph, passes) {
    const replaced = new Set(passes.keys());
    const chains = [...passes.entries()].flatMap(([key, p]) => {
      const [from, to] = key.split('>');
      const stops = [from, ...p.ids, to];
      return stops.slice(1).map((id, k) => ({ from: G.endOf(stops[k], 0), to: G.endOf(id, 0) }));
    });
    const kept = graph.connections.filter((c) => !replaced.has(pairKey(G.parseEnd(c.from).node, G.parseEnd(c.to).node)));
    return Object.assign({}, graph, {
      nodes: graph.nodes.concat([...passes.values()].flatMap((p) => p.ids.map((id) => ({ id, type: 'pass' })))),
      connections: kept.concat(chains),
    });
  }

  /** Branch a node sits in (walking back to the nearest split), to stack branches in order. */
  function branchRank(graph, id) {
    if (id.includes(PASS_SEP)) return branchRank(graph, id.split(PASS_SEP)[0]);
    if (id.includes(SLOT_SEP)) return Number(id.split(SLOT_SEP)[1]);
    let cur = id;
    for (let guard = 0; guard <= graph.nodes.length; guard++) {
      const c = graph.connections.find((x) => G.parseEnd(x.to).node === cur);
      if (!c) return 0;
      const f = G.parseEnd(c.from);
      const node = graph.nodes.find((n) => n.id === f.node);
      if (!node) return 0;
      if (node.type === G.SPLIT) return G.branchOf(node, f.port);
      cur = f.node;
    }
    return 0;
  }

  /**
   * @returns {{layoutGraph: object, columns: string[][], slots: Map<string, object>, passes: Map<string, {ids: string[], small: boolean}>}}
   */
  function placeholders(graph, openEnds) {
    const opens = new Map((openEnds || []).map((o) => ['open' + OPEN_SEP + o.from, { id: 'open' + OPEN_SEP + o.from, key: o.key, from: o.from, stereo: !!o.stereo }]));
    const slots = slotsOf(graph);
    const slotted = withOpens(withSlots(graph, slots), opens);
    const passes = passesOf(slotted, new Set([...slots.values()].map((s) => s.id)));
    const layoutGraph = withPasses(slotted, passes);
    const columns = G.layout(layoutGraph).columns.map((ids) => ids
      .map((id, i) => ({ id, i, rank: branchRank(layoutGraph, id) }))
      .sort((x, y) => x.rank - y.rank || x.i - y.i)
      .map((x) => x.id));
    return { layoutGraph, columns, slots, passes, opens };
  }

  /** Waypoints of a cable, ends included: its slot (drawn around) and passes (drawn through). */
  function route(cable, lay) {
    const slot = lay.slots.get(cable.key);
    const start = slot ? [{ id: cable.from }, { id: slot.id, kind: 'slot' }] : [{ id: cable.from }];
    const last = start[start.length - 1].id;
    const pass = lay.passes.get(pairKey(last, cable.to));
    const mid = pass ? pass.ids.map((id) => ({ id, kind: 'pass' })) : [];
    return start.concat(mid, [{ id: cable.to }]);
  }

  /**
   * IN cards of a chain: those feeding the first column (or nothing) lead it; one feeding only
   * blocks further on (a mix branch, a vocoder's voice) joins the column before its first
   * block, as "end@<id>". → { lead: ends[], columns }.
   */
  function placeIns(lay, ins, graph) {
    const colOf = new Map(lay.columns.flatMap((ids, i) => ids.map((id) => [id, i])));
    const deep = new Map(); // end id → column
    const lead = ins.filter((end) => {
      const targets = graph.connections.filter((c) => {
        const f = G.parseEnd(c.from);
        return f.node === G.IN && end.ports.includes(f.port);
      }).map((c) => G.parseEnd(c.to).node).filter((id) => colOf.has(id));
      const first = targets.length ? Math.min(...targets.map((id) => colOf.get(id))) : 0;
      if (first > 0) deep.set(end.id, first - 1);
      return first === 0;
    });
    const columns = lay.columns.map((ids, i) => ids.concat([...deep].filter(([, c]) => c === i).map(([id]) => 'end@' + id)));
    return lead.length || !ins.length ? { lead, columns } : { lead: [ins[0]], columns: lay.columns };
  }

  const api = { SLOT_SEP, PASS_SEP, OPEN_SEP, placeholders, placeIns, route, branchRank };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepGraphLayout = api;
})(typeof window !== 'undefined' ? window : globalThis);
