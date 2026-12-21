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
  const cableKey = (from, to) => from + '>' + to;

  /**
   * Connections grouped by (source node, destination node), in first-seen order.
   * @returns {{key: string, from: string, to: string, edges: {from: string, to: string}[]}[]}
   */
  function cables(graph) {
    const byKey = new Map();
    for (const c of graph.connections) {
      const from = parseEnd(c.from).node;
      const to = parseEnd(c.to).node;
      const key = cableKey(from, to);
      if (!byKey.has(key)) byKey.set(key, { key, from, to, edges: [] });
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

  /**
   * Inserts a new node of `type` on a cable. Edge k of the cable (by source
   * port) feeds input min(k, inputs−1), extra inputs take the last source;
   * output min(k, outputs−1) goes where edge k went.
   */
  function insertNode(graph, catalog, key, type, id) {
    const cable = cables(graph).find((c) => c.key === key);
    if (!cable) throw new Error('unknown cable ' + key);
    const d = catalog.get(type);
    if (!d) throw new Error('unknown node type ' + type);
    if (d.inputs === 0 || d.outputs === 0) throw new Error(`${d.name || type} non ha ${d.inputs === 0 ? 'ingressi' : 'uscite'}: non si inserisce su un cavo`);
    const edges = cable.edges;
    const inside = new Set(edges);
    const added = [];
    for (let i = 0; i < d.inputs; i++) added.push({ from: edges[Math.min(i, edges.length - 1)].from, to: endOf(id, i) });
    if (d.outputs > 0) {
      edges.forEach((e, k) => added.push({ from: endOf(id, Math.min(k, d.outputs - 1)), to: e.to }));
    }
    return Object.assign({}, graph, {
      nodes: graph.nodes.concat([{ id, type, params: {} }]),
      connections: dedupe(graph.connections.filter((c) => !inside.has(c)).concat(added)),
    });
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
      // An output whose own input is unfed takes the first fed input (1-in/2-out block fed on port 0).
      const fed = sources[Math.min(f.port, ports.inputs - 1)] || sources.find((s) => s && s.length) || [];
      for (const src of fed) {
        if (parseEnd(src).node !== t.node) bridged.push({ from: src, to: c.to }); // no self-loops from A→B→A
      }
    }
    return Object.assign({}, graph, {
      nodes: graph.nodes.filter((n) => n.id !== nodeId),
      connections: dedupe(kept.concat(bridged)),
    });
  }

  /** Key of the first cable leaving `nodeId`; with null, of the first cable into the outputs. */
  function cableAfter(graph, nodeId) {
    const all = cables(graph);
    const hit = nodeId ? all.find((c) => c.from === nodeId) : all.find((c) => c.to === OUT);
    return hit ? hit.key : null;
  }

  const api = { IN, OUT, parseEnd, cables, portCount, layout, uniqueId, insertNode, removeNode, cableAfter };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepGraph = api;
})(typeof window !== 'undefined' ? window : globalThis);
