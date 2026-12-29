/*
 * Factory rigs (ui/rigs/): a whole signal chain written compactly, built into
 * a graph document with the same rules as the editor (graph-model: mono
 * until a stereo block, parallel via split + mix). Pure, never mutates.
 *
 * A rig: { id, cat, tempo?, trim?, chain: [step, …] } (trim: output level in dB, a gain
 * block at the end, so rigs sound about as loud as each other) where a step is
 *   'amp'                                  a block with its defaults ("hep." is implied)
 *   ['amp', { gain: 6 }]                   with params (enums by English label, bools true/false)
 *   { t: 'amp', preset: 'british-crunch', p: { … } }   from a block factory preset, overridden
 *   { par: [[step, …], [step, …]], levels: [dB, …] }    parallel branches (an empty branch is dry)
 * Or, for separate paths (the four-cable method: guitar → drives → amp input;
 * amp send → delays → amp return): { id, cat, paths: [{ in, out, trim?, chain }, …] }
 * where in is an input port and out an output port, or a stereo pair [l, r];
 * every port serves one path.
 * Plain script: window.HepRigModel; Node: module.exports.
 */
(function (global) {
  'use strict';

  const G = typeof module !== 'undefined' && module.exports ? require('./graph-model.js') : global.HepGraph;
  const P = typeof module !== 'undefined' && module.exports ? require('./graph-parallel.js') : global.HepGraphParallel;
  const OUTPUTS = 2;

  const fullType = (t) => (t.includes('.') ? t : 'hep.' + t);
  const baseId = (type) => type.replace(/^.*\./, '');

  /** { type, preset, params } of a block step. */
  function stepOf(step) {
    if (typeof step === 'string') return { type: fullType(step), params: {} };
    if (Array.isArray(step)) return { type: fullType(step[0]), params: step[1] || {} };
    return { type: fullType(step.t), preset: step.preset, params: step.p || {} };
  }

  /** One value as the engine's number; throws on anything that does not fit. */
  function toNumber(p, v, where) {
    if (p.type === 'enum') {
      const i = (p.enumKeys || p.enumLabels || []).indexOf(v);
      if (i < 0) throw new Error(`${where}: ${p.id} has no option ${JSON.stringify(v)}`);
      return i;
    }
    if (p.type === 'bool') {
      if (typeof v !== 'boolean') throw new Error(`${where}: ${p.id} must be true or false`);
      return v ? 1 : 0;
    }
    if (typeof v !== 'number' || !Number.isFinite(v) || v < p.min || v > p.max) {
      throw new Error(`${where}: ${p.id} = ${v} is outside ${p.min}…${p.max}`);
    }
    return v;
  }

  function paramsOf(step, catalog, presets, where) {
    const d = catalog.get(step.type);
    if (!d) throw new Error(`${where}: unknown block type ${step.type}`);
    let given = step.params;
    if (step.preset) {
      const preset = (presets[step.type] || []).find((x) => x.id === step.preset);
      if (!preset) throw new Error(`${where}: ${step.type} has no factory preset ${step.preset}`);
      given = Object.assign({}, preset.params, step.params);
    }
    const out = {};
    for (const [id, v] of Object.entries(given)) {
      const p = d.params.find((x) => x.id === id);
      if (!p) throw new Error(`${where}: ${step.type} has no param ${id}`);
      out[id] = toNumber(p, v, `${where} ${step.type}`);
    }
    return out;
  }

  const cableFrom = (g, from, branch) =>
    G.cables(g).find((c) => c.from === from && (branch === undefined || c.fromBranch === branch));

  /**
   * Adds `steps` after `tail` ({ from, branch }) and returns the new tail.
   * The cable leaving the tail is the one the next block goes on.
   */
  function addSteps(g, steps, tail, ctx) {
    let graph = g;
    let at = tail;
    for (const step of steps) {
      const cable = cableFrom(graph, at.from, at.branch);
      if (!cable) throw new Error(`${ctx.where}: nothing after ${at.from}`);
      if (step && step.par) {
        [graph, at] = addParallel(graph, cable.key, step, ctx);
        continue;
      }
      const s = stepOf(step);
      const params = paramsOf(s, ctx.catalog, ctx.presets, ctx.where);
      const id = G.uniqueId(graph, baseId(s.type));
      graph = G.insertNode(graph, ctx.catalog, cable.key, s.type, id);
      graph = Object.assign({}, graph, { nodes: graph.nodes.map((n) => (n.id === id ? Object.assign({}, n, { params }) : n)) });
      at = { from: id, branch: undefined };
    }
    return [graph, at];
  }

  function addParallel(g, key, step, ctx) {
    const before = new Set(g.nodes.map((n) => n.id));
    let graph = P.insertParallel(g, ctx.catalog, key, step.par.length);
    const split = graph.nodes.find((n) => n.type === G.SPLIT && !before.has(n.id)).id;
    const mix = G.pairOf(graph, split);
    step.par.forEach((branch, b) => {
      [graph] = addSteps(graph, branch, { from: split, branch: b }, ctx);
    });
    const levels = {};
    (step.levels || []).forEach((db, b) => {
      if (db !== 0) levels['level_' + (b + 1)] = toNumber({ id: 'level_' + (b + 1), type: 'continuous', min: -60, max: 12 }, db, ctx.where);
    });
    graph = Object.assign({}, graph, { nodes: graph.nodes.map((n) => (n.id === mix ? Object.assign({}, n, { params: levels }) : n)) });
    return [graph, { from: mix, branch: undefined }];
  }

  /** A mono chain reaches only out:0: the right output gets the same signal. */
  function feedBothOutputs(g) {
    const right = G.endOf(G.OUT, 1);
    if (g.connections.some((c) => c.to === right)) return g;
    const left = g.connections.filter((c) => c.to === G.endOf(G.OUT, 0)).map((c) => ({ from: c.from, to: right }));
    return Object.assign({}, g, { connections: g.connections.concat(left) });
  }

  /** One path on its own: from input `in` to output `out` (or a stereo pair), mono until a stereo block. */
  function buildPath(path, ctx) {
    const outs = Array.isArray(path.out) ? path.out : [path.out];
    if (!Array.isArray(path.chain) || path.chain.length === 0) throw new Error(`${ctx.where}: empty path`);
    // A stereo pair starts fed with the left signal on both ports: the first stereo block takes the right one over.
    const start = { version: 1, io: { inputs: path.in + 1, outputs: Math.max(...outs) + 1 }, nodes: [],
      connections: outs.map((o) => ({ from: G.endOf(G.IN, path.in), to: G.endOf(G.OUT, o) })) };
    const chain = path.trim ? path.chain.concat([['gain', { gain_db: path.trim }]]) : path.chain;
    return addSteps(start, chain, { from: G.IN, branch: undefined }, ctx)[0];
  }

  /** `g` added to `into`, its block ids renamed where they clash. */
  function merge(into, g) {
    let acc = into;
    const rename = new Map();
    for (const n of g.nodes) {
      const id = G.uniqueId(acc, n.id);
      rename.set(n.id, id);
      acc = Object.assign({}, acc, { nodes: acc.nodes.concat([{ id }]) }); // reserve the id
    }
    const end = (e) => {
      const p = G.parseEnd(e);
      return rename.has(p.node) ? G.endOf(rename.get(p.node), p.port) : e;
    };
    const nodes = g.nodes.map((n) => Object.assign({}, n, { id: rename.get(n.id) }));
    return Object.assign({}, into, {
      io: { inputs: Math.max(into.io.inputs, g.io.inputs), outputs: Math.max(into.io.outputs, g.io.outputs) },
      nodes: into.nodes.concat(nodes),
      connections: into.connections.concat(g.connections.map((c) => ({ from: end(c.from), to: end(c.to) }))),
    });
  }

  /** The graph with its INs and OUTs recorded for the editor (ADR-0007, graph-ends.js). */
  const withEnds = (graph, ends) => Object.assign({}, graph, { ui: { rig: { version: 1, ends } } });
  const outPorts = (out) => (Array.isArray(out) ? out : [out]);

  function buildPaths(rig, ctx) {
    const used = { in: new Set(), out: new Set() };
    const claim = (kind, port) => {
      if (used[kind].has(port)) throw new Error(`${ctx.where}: ${kind === 'in' ? 'input' : 'output'} ${port + 1} serves two paths`);
      used[kind].add(port);
    };
    let graph = { version: 1, io: { inputs: 1, outputs: 1 }, nodes: [], connections: [] };
    for (const path of rig.paths) {
      claim('in', path.in);
      (Array.isArray(path.out) ? path.out : [path.out]).forEach((p) => claim('out', p));
      graph = merge(graph, buildPath(path, ctx));
    }
    return withEnds(graph, rig.paths.flatMap((p) => [{ kind: 'in', ports: [p.in] }, { kind: 'out', ports: outPorts(p.out) }]));
  }

  /** The graph document of a rig, named `name`. */
  function build(rig, catalog, presets, name) {
    const where = 'rig ' + rig.id;
    if (Array.isArray(rig.paths) && rig.paths.length) {
      const named = Object.assign({ name }, buildPaths(rig, { catalog, presets: presets || {}, where }));
      return rig.tempo ? Object.assign(named, { tempo: rig.tempo }) : named;
    }
    if (!Array.isArray(rig.chain) || rig.chain.length === 0) throw new Error(`${where}: empty chain`);
    // Main L/R from the start (left signal on both): the first stereo block takes the right side over.
    const start = { version: 1, io: { inputs: 1, outputs: OUTPUTS }, nodes: [], connections: [{ from: 'in:0', to: 'out:0' }, { from: 'in:0', to: 'out:1' }] };
    const chain = rig.trim ? rig.chain.concat([['gain', { gain_db: rig.trim }]]) : rig.chain;
    const [graph] = addSteps(start, chain, { from: G.IN, branch: undefined }, { catalog, presets: presets || {}, where });
    const ends = [{ kind: 'in', ports: [0] }, { kind: 'out', ports: [0, 1] }];
    const named = Object.assign({ name }, withEnds(feedBothOutputs(graph), ends));
    return rig.tempo ? Object.assign(named, { tempo: rig.tempo }) : named;
  }

  /** Block types in order; a parallel is an array of its branches' types. */
  function summary(rig) {
    const walk = (steps) => steps.map((s) => (s && s.par ? s.par.flatMap(walk) : stepOf(s).type));
    return Array.isArray(rig.paths) ? rig.paths.flatMap((p) => walk(p.chain)) : walk(rig.chain);
  }

  const api = { build, summary };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepRigModel = api;
})(typeof window !== 'undefined' ? window : globalThis);
