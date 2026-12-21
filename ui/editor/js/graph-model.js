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

  /** The sources feeding `end`, as a comparable string. */
  const sourcesOf = (connections, end) => connections.filter((c) => c.to === end).map((c) => c.from).sort().join('|');

  /**
   * How a block runs in the graph, from its wiring:
   * 'mono' (1→1), 'stereo' (2→2; `dualMono` when a mono effect runs once per side),
   * 'monoToStereo' (1→2: the block makes the image), 'stereoToMono' (2→1), 'none' (no audio ports).
   */
  function channelMode(graph, catalog, nodeId) {
    const node = graph.nodes.find((n) => n.id === nodeId);
    const d = node && catalog.get(node.type);
    const { inputs, outputs } = portCount(graph, catalog, nodeId);
    if (inputs === 0 || outputs === 0) return { mode: 'none', inputs, outputs, dualMono: false };
    // Two inputs fed by the same source(s) carry one signal: that is mono in, not stereo.
    const left = sourcesOf(graph.connections, endOf(nodeId, 0));
    const stereoIn = inputs >= 2 && left !== sourcesOf(graph.connections, endOf(nodeId, 1));
    const dualMono = stereoIn && !!d && d.inputs === 1 && d.outputs === 1;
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
    if (d.inputs === 1 && d.outputs === 1) return max >= 2 ? 'adaptive' : 'mono';
    if (d.inputs === 1) return 'monoToStereo';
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

  const canTakeStereo = (d) => !!d && d.inputs === 1 && (d.maxChannels || 1) >= 2;

  /**
   * Inserts a new node of `type` on a cable. Edge k of the cable (by source
   * port) feeds input min(k, inputs−1), extra inputs take the last source;
   * output min(k, outputs−1) goes where edge k went.
   * Stereo comes from the wiring (the engine infers the channels): a mono-input
   * block on a stereo cable gets both sides; a block that turns a mono cable
   * stereo carries its right side on (propagateStereo).
   */
  function insertNode(graph, catalog, key, type, id) {
    const cable = cables(graph).find((c) => c.key === key);
    if (!cable) throw new Error('unknown cable ' + key);
    const d = catalog.get(type);
    if (!d) throw new Error('unknown node type ' + type);
    if (d.inputs === 0 || d.outputs === 0) {
      // English message for logs and tests; `i18n` + `vars` let the page show it in the user's language.
      const key = d.inputs === 0 ? 'graph.noInputs' : 'graph.noOutputs';
      throw Object.assign(new Error(`${d.name || type} has no ${d.inputs === 0 ? 'inputs' : 'outputs'}: it cannot go on a cable`), { i18n: key, vars: { name: d.name || type } });
    }
    const edges = cable.edges;
    const stereoIn = edges.length >= 2 && canTakeStereo(d);
    const inputs = stereoIn ? 2 : d.inputs;
    const outputs = stereoIn ? Math.max(2, d.outputs) : d.outputs;
    const inside = new Set(edges);
    const added = [];
    for (let i = 0; i < inputs; i++) added.push({ from: edges[Math.min(i, edges.length - 1)].from, to: endOf(id, i) });
    edges.forEach((e, k) => added.push({ from: endOf(id, Math.min(k, outputs - 1)), to: e.to }));
    const node = { id, type, params: {} };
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
   * on; outputs fed in pairs (0/1, 2/3…) get the right side on the odd port.
   */
  function propagateStereo(graph, catalog, startId) {
    let nodes = graph.nodes;
    let connections = graph.connections;
    const queue = [startId];
    const done = new Set();
    while (queue.length) {
      const src = queue.shift();
      if (done.has(src)) continue;
      done.add(src);
      const left = endOf(src, 0);
      const right = endOf(src, 1);
      for (const to of connections.filter((c) => c.from === left).map((c) => c.to)) {
        const t = parseEnd(to);
        if (connections.some((c) => c.from === right && parseEnd(c.to).node === t.node)) continue; // already stereo
        if (t.node === 'out') {
          if (t.port % 2 === 0 && t.port + 1 < graph.io.outputs) connections = feedRight(connections, left, right, endOf('out', t.port + 1));
          continue;
        }
        if (t.node === 'in' || t.port !== 0) continue;
        const current = Object.assign({}, graph, { nodes, connections });
        if (portCount(current, catalog, t.node).inputs >= 2) {
          connections = feedRight(connections, left, right, endOf(t.node, 1));
          continue;
        }
        const target = nodes.find((n) => n.id === t.node);
        if (!target || !canTakeStereo(catalog.get(target.type))) continue; // stays mono
        connections = connections.concat([{ from: right, to: endOf(t.node, 1) }]);
        queue.push(t.node);
      }
    }
    return Object.assign({}, graph, { nodes, connections: dedupe(connections) });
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
    const next = Object.assign({}, graph, {
      nodes: graph.nodes.filter((n) => n.id !== nodeId),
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
      if (!node || !canTakeStereo(d) || !connections.some((c) => c.to === endOf(id, 1))) continue;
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

  const api = { IN, OUT, parseEnd, cables, portCount, channelMode, capability, layout, uniqueId, insertNode, removeNode, propagateStereo, cableAfter };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepGraph = api;
})(typeof window !== 'undefined' ? window : globalThis);
