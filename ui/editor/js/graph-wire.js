/*
 * Free wiring of a rig (ADR-0007): chains start at an IN, end at an OUT or a mix,
 * and a split's branches may each end on their own OUT.
 *  - open ends: an IN or a block output feeding nothing, a split branch not used yet;
 *    a block dropped there starts or extends a chain ("open:<end>").
 *  - sockets: auxiliary inputs nothing feeds (a vocoder's voice): "sock:<node>:<port>".
 *  - connect / disconnect an end to an OUT, a socket or a block input; stereo goes as a
 *    pair, a stereo source into one port is folded (L and R at −6 dB).
 *  - tapToOut: an OUT dropped on a cable splits it, one branch carries on (reamping).
 * Pure: never mutates its input.
 * Plain script: window.HepGraphWire; node: module.exports.
 */
(function (global) {
  'use strict';

  const isNode = typeof module !== 'undefined' && module.exports;
  /* eslint-disable global-require */
  const G = global.HepGraph;
  const E = global.HepGraphEnds || (isNode ? require('./graph-ends.js') : null);
  const EW = global.HepGraphEndsWidth || (isNode ? require('./graph-ends-width.js') : null);
  const FOLD_DB = -6.02;

  const fail = (text, i18n, vars) => { throw Object.assign(new Error(text), { i18n: 'graph.errors.' + i18n, vars: vars || {} }); };
  const nodeOf = (graph, id) => graph.nodes.find((n) => n.id === id);
  const feeds = (graph, end) => graph.connections.some((c) => c.from === end);
  const withConnections = (graph, connections) => Object.assign({}, graph, { connections: G.dedupe(connections) });

  /** The right side of source `end` when it carries stereo, else null. */
  function rightOf(graph, catalog, end) {
    const e = G.parseEnd(end);
    if (e.node === G.IN) {
      const own = E.ends(graph, catalog).find((x) => x.kind === 'in' && x.ports[0] === e.port);
      return own && own.ports.length === 2 ? G.endOf(G.IN, e.port + 1) : null;
    }
    const r = EW.rightOf(graph, catalog, end);
    return r === end ? null : r;
  }

  /** Ends a block can be dropped on: {key, from, stereo}. */
  function openEnds(graph, catalog) {
    const list = [];
    for (const e of E.ends(graph, catalog)) {
      const from = G.endOf(G.IN, e.ports[0]);
      if (e.kind === 'in' && !feeds(graph, from)) list.push({ key: 'open:' + from, from, stereo: e.ports.length === 2 });
    }
    for (const n of graph.nodes) {
      const d = catalog.get(n.type);
      if (n.type === G.SPLIT) {
        const ch = G.routeChannels(n);
        for (let b = 0; b < G.branchCount(n); b++) {
          const from = G.endOf(n.id, b * ch);
          if (!feeds(graph, from)) list.push({ key: 'open:' + from, from, stereo: ch === 2 });
        }
        continue;
      }
      const outputs = n.type === G.MIX ? 1 : d ? d.outputs : 0;
      const from = G.endOf(n.id, 0);
      const anyOut = graph.connections.some((c) => G.parseEnd(c.from).node === n.id);
      if (outputs > 0 && !anyOut) list.push({ key: 'open:' + from, from, stereo: !!rightOf(graph, catalog, from) });
    }
    return list;
  }

  /** Auxiliary inputs nothing feeds: {key, to, label}. */
  function sockets(graph, catalog) {
    const list = [];
    for (const n of graph.nodes) {
      const d = catalog.get(n.type);
      if (!d || !Array.isArray(d.inputRoles)) continue;
      d.inputRoles.forEach((role, i) => {
        const to = G.endOf(n.id, i);
        if (role !== 'aux' || graph.connections.some((c) => c.to === to)) return;
        list.push({ key: 'sock:' + to, to, label: (d.inputNames && d.inputNames[i]) || 'In ' + (i + 1) });
      });
    }
    return list;
  }

  /** True when `to` (a block) already reaches `from` (a block): wiring from → to would loop. */
  function reaches(graph, to, from) {
    const seen = new Set();
    const queue = [to];
    while (queue.length) {
      const id = queue.shift();
      if (id === from) return true;
      if (seen.has(id)) continue;
      seen.add(id);
      for (const c of graph.connections) if (G.parseEnd(c.from).node === id) queue.push(G.parseEnd(c.to).node);
    }
    return false;
  }

  function checkInsertable(d, type) {
    if (!d) throw new Error('unknown node type ' + type);
    if (d.inputs === 0 || d.outputs === 0) {
      const key = d.inputs === 0 ? 'noInputs' : 'noOutputs';
      throw Object.assign(new Error(`${d.name || type} cannot go in a chain`), { i18n: 'graph.' + key, vars: { name: d.name || type } });
    }
  }

  /** Drops a new block on a cable ("<cable key>") or on an open end ("open:<end>"). */
  function insertAt(graph, catalog, target, type, id) {
    if (!target.startsWith('open:')) return G.insertNode(graph, catalog, target, type, id);
    const from = target.slice(5);
    const d = catalog.get(type);
    checkInsertable(d, type);
    const right = rightOf(graph, catalog, from);
    const stereo = right && G.mainInputs(d) === 1 && (d.maxChannels || 1) >= 2;
    const added = [{ from, to: G.endOf(id, 0) }];
    if (right && (stereo || G.mainInputs(d) >= 2)) added.push({ from: right, to: G.endOf(id, 1) });
    const next = Object.assign({}, graph, { nodes: graph.nodes.concat([{ id, type, params: {} }]), connections: graph.connections.concat(added) });
    return next;
  }

  /** Both sides of a stereo source into one port, each at −6 dB. */
  const fold = (from, right, to) => [{ from, to, gainDb: FOLD_DB }, { from: right, to, gainDb: FOLD_DB }];

  function connectOut(graph, catalog, from, right, port) {
    if (graph.connections.some((c) => c.to === G.endOf(G.OUT, port))) fail(`output ${port + 1} is already fed: use a mix`, 'outputFed', { n: port + 1 });
    const end = E.ends(graph, catalog).find((x) => x.kind === 'out' && x.ports.includes(port));
    const to = G.endOf(G.OUT, port);
    if (end && end.ports.length === 2 && end.ports[0] === port) {
      return [{ from, to }, { from: right || from, to: G.endOf(G.OUT, port + 1) }];
    }
    return right ? fold(from, right, to) : [{ from, to }];
  }

  /** Wires source `from` ("in:0", "drive:0") to `to` (an OUT port, a socket or a block input). */
  function connect(graph, catalog, from, to) {
    const f = G.parseEnd(from);
    const t = G.parseEnd(to);
    const right = rightOf(graph, catalog, from);
    if (t.node === G.OUT) return withConnections(graph, graph.connections.concat(connectOut(graph, catalog, from, right, t.port)));
    const target = nodeOf(graph, t.node);
    if (!target) throw new Error('unknown block ' + t.node);
    if (f.node === t.node || (f.node !== G.IN && reaches(graph, t.node, f.node))) fail(`${t.node} already feeds ${f.node}: that would be a loop`, 'loop', { block: t.node });
    if (graph.connections.some((c) => c.to === to)) fail(`${to} is already fed`, 'inputFed', { block: t.node });
    const d = catalog.get(target.type);
    if (target.type === G.MIX && G.routeChannels(target) === 2) { // a stereo branch: a mono source feeds both sides
      const branch = t.port - (t.port % 2);
      return withConnections(graph, graph.connections.concat([{ from, to: G.endOf(t.node, branch) }, { from: right || from, to: G.endOf(t.node, branch + 1) }]));
    }
    const single = G.isAux(d, t.port) || target.type === G.MIX;
    const added = right && single ? fold(from, right, to) : [{ from, to }];
    return withConnections(graph, graph.connections.concat(added));
  }

  /** Removes the cable from → to, with its right side or its fold. */
  function disconnect(graph, catalog, from, to) {
    const right = rightOf(graph, catalog, from);
    const t = G.parseEnd(to);
    const pairTo = G.endOf(t.node, t.port + 1);
    const gone = (c) => (c.from === from && c.to === to) || (right && c.from === right && (c.to === to || c.to === pairTo));
    return withConnections(graph, graph.connections.filter((c) => !gone(c)));
  }

  /** A split on a cable: branch 1 carries the cable on, the other branches are open. */
  function insertSplit(graph, catalog, key, branches) {
    const cable = G.cables(graph, catalog).find((c) => c.key === key);
    if (!cable) throw new Error('unknown cable ' + key);
    const n = Math.max(2, Math.min(G.MAX_BRANCHES, branches || 2));
    const edges = cable.edges;
    const ch = edges.length >= 2 ? 2 : 1;
    const id = G.uniqueId(graph, 'split');
    const inside = new Set(edges);
    const added = [];
    for (let c = 0; c < ch; c++) added.push({ from: edges[c].from, to: G.endOf(id, c) });
    edges.forEach((e, k) => added.push({ from: G.endOf(id, Math.min(k, ch - 1)), to: e.to }));
    return Object.assign({}, graph, {
      nodes: graph.nodes.concat([{ id, type: G.SPLIT, params: {}, config: { branches: n, channels: ch } }]),
      connections: G.dedupe(graph.connections.filter((c) => !inside.has(c)).concat(added)),
    });
  }

  /** An OUT dropped on a cable: a split whose second branch goes to the OUT on `ports`. */
  function tapToOut(graph, catalog, key, ports) {
    let g = insertSplit(graph, catalog, key, 2);
    const split = g.nodes[g.nodes.length - 1];
    if (!E.ends(g, catalog).some((e) => e.kind === 'out' && e.ports[0] === ports[0])) g = E.addEnd(g, catalog, 'out', ports);
    return connect(g, catalog, G.endOf(split.id, G.routeChannels(split)), G.endOf(G.OUT, ports[0]));
  }

  const api = { openEnds, sockets, insertAt, connect, disconnect, insertSplit, tapToOut, rightOf };
  if (isNode) module.exports = api;
  else global.HepGraphWire = api;
})(typeof window !== 'undefined' ? window : globalThis);
