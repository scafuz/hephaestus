/*
 * Hephaestus LIVE (docs/adr/0005-live-console.md): a show → the console graph,
 * snapshots, solo in place, sends-on-fader layers and the fader scale.
 * The graph is fixed: every channel is wired to main, the subgroups and the FX
 * engines once and for all; a show plays only with parameters. The show itself
 * (names, colours, inputs, snapshots) travels in the graph's "ui" object.
 * Pure, never mutates.
 *
 * Plain script: window.HepLiveModel; also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  const MIN_CHANNELS = 8;
  const MAX_CHANNELS = 32;
  const SUBS = 4;
  const FX = 4;
  const OFF_DB = -90;
  const SUB_ROLES = ['vocals', 'drums', 'instruments', 'playback'];
  const COLORS = ['#ff5a4d', '#ff9f2e', '#ffd23f', '#7bd85a', '#3ddc97', '#42d4ff', '#5c8dff', '#a97cff', '#ff6fb5', '#c8ced6'];
  const SUB_COLORS = ['#ff6fb5', '#ff9f2e', '#7bd85a', '#a97cff'];
  // Matrix rows: main after the limiter, each subgroup and FX return summed to mono.
  const MATRIX_ROWS = ['main_l', 'main_r', 'sub1', 'sub2', 'sub3', 'sub4', 'fx1', 'fx2', 'fx3', 'fx4'];
  const MONO_SUM_DB = -6;

  // Strip ports (core/engine/include/hep/engine/nodes/strip_node.hpp).
  const STRIP = { mainL: 0, sub: (k) => 2 + 2 * k, send: (k) => 10 + 2 * k, direct: 18 };
  const BUS = { mainL: 0, directL: 2 };

  // Key inputs (the compressor's external detector) and the port a key source sends from.
  const KEY_PORT = { 'hep.strip': 1, 'hep.bus': 2 };
  // Mono effects a channel can insert before its strip, at most MAX_INSERTS.
  const INSERT_TYPES = ['hep.feedback', 'hep.geq', 'hep.eq', 'hep.comp', 'hep.gate', 'hep.drive', 'hep.preamp', 'hep.pitch', 'hep.autotune'];
  const MAX_INSERTS = 2;
  // Engines an FX bus can run, with what makes each one wet only.
  const FX_TYPES = { 'hep.reverb': { mix: 100, kill_dry: 1 }, 'hep.delay': { mix: 100, kill_dry: 1 }, 'hep.chorus': { mix: 100 } };
  // The role (default name) of an FX bus running an engine other than its own.
  const FX_TYPE_ROLES = { 'hep.reverb': 'reverb', 'hep.delay': 'delay', 'hep.chorus': 'chorus' };

  // The FX engines: an existing effect, stereo, wet only.
  const FX_ENGINES = [
    { role: 'hall', type: 'hep.reverb', params: { model: 1, decay: 2.4, predelay_ms: 20 } },
    { role: 'plate', type: 'hep.reverb', params: { model: 2, decay: 1.4, predelay_ms: 30 } },
    { role: 'delay', type: 'hep.delay', params: { time_ms: 380, feedback: 30, sync: 1 } },
    { role: 'doubler', type: 'hep.delay', params: { time_ms: 24, feedback: 0, ping_pong: 1 } },
  ];

  // Fader travel: dB at evenly meaningful positions, like a console's scale.
  const SCALE = [[-90, 0], [-60, 0.05], [-40, 0.15], [-30, 0.25], [-20, 0.4], [-10, 0.6], [-5, 0.7], [0, 0.8], [5, 0.9], [10, 1]];

  function defaultShow(io) {
    const inputs = Math.max(0, io.inputs | 0);
    const count = Math.min(MAX_CHANNELS, Math.max(MIN_CHANNELS, inputs));
    return {
      kind: 'live',
      version: 1,
      io: { inputs, outputs: Math.max(1, io.outputs | 0) },
      channels: Array.from({ length: count }, (_, i) => ({ name: null, color: COLORS[i % COLORS.length], input: i < inputs ? i : null })),
      subs: SUB_ROLES.map((role, i) => ({ name: null, role, color: SUB_COLORS[i] })),
      fx: FX_ENGINES.map((e) => ({ name: null, role: e.role })),
      outputs: Array.from({ length: Math.max(1, io.outputs | 0) }, () => ({ name: null })),
      snapshots: [],
      current: -1,
    };
  }

  /** The default role of FX bus `index` running `type`: its own role for its own engine. */
  function fxRole(index, type) {
    return FX_ENGINES[index].type === type ? FX_ENGINES[index].role : FX_TYPE_ROLES[type];
  }

  /** The show of a graph document, or null when it is not a LIVE console. */
  function showOf(graph) {
    return graph && graph.ui && graph.ui.kind === 'live' ? graph.ui : null;
  }

  const node = (id, type, params, config) => Object.assign({ id, type, params: params || {} }, config ? { config } : {});
  const wire = (from, to, gainDb) => Object.assign({ from, to }, gainDb ? { gainDb } : {});
  const channelId = (i) => 'ch' + (i + 1);
  const insertId = (i, j) => channelId(i) + '_i' + (j + 1);
  const insertsOf = (ch) => (ch.inserts || []).filter((type) => INSERT_TYPES.includes(type)).slice(0, MAX_INSERTS);

  /** The channel a key source names, when it is one of this show's channels (and not `self`). */
  function keySource(show, key, self) {
    const m = /^ch(\d+)$/.exec(key || '');
    return m && Number(m[1]) <= show.channels.length && key !== self ? key : null;
  }

  function channelNodes(show, keep) {
    const nodes = [];
    const connections = [];
    show.channels.forEach((ch, i) => {
      const id = channelId(i);
      const chain = insertsOf(ch).map((type, j) => node(insertId(i, j), type, keep[insertId(i, j)]));
      const targets = [...chain.map((n) => n.id + ':0'), id + ':0'];
      nodes.push(...chain, node(id, 'hep.strip', keep[id]));
      if (ch.input !== null && ch.input < show.io.inputs) connections.push(wire('in:' + ch.input, targets[0]));
      chain.forEach((n, j) => connections.push(wire(n.id + ':0', targets[j + 1])));
      const key = keySource(show, ch.key, id);
      if (key) connections.push(wire(key + ':' + STRIP.direct, id + ':' + KEY_PORT['hep.strip']));
      connections.push(wire(id + ':0', 'main:0'), wire(id + ':1', 'main:1'));
      for (let k = 0; k < SUBS; ++k) {
        connections.push(wire(id + ':' + STRIP.sub(k), 'sub' + (k + 1) + ':0'), wire(id + ':' + (STRIP.sub(k) + 1), 'sub' + (k + 1) + ':1'));
      }
      for (let k = 0; k < FX; ++k) {
        connections.push(wire(id + ':' + STRIP.send(k), 'fx' + (k + 1) + ':0'), wire(id + ':' + (STRIP.send(k) + 1), 'fx' + (k + 1) + ':1'));
      }
    });
    return { nodes, connections };
  }

  function fxEngine(show, i) {
    const chosen = show.fx[i] && show.fx[i].type;
    const e = FX_ENGINES[i];
    if (!chosen || chosen === e.type || !FX_TYPES[chosen]) return e;
    return { type: chosen, params: {} };
  }

  function busNodes(show, keep) {
    const nodes = [];
    const connections = [];
    const toMatrix = (id, row) => [wire(id + ':' + BUS.directL, 'mtx:' + row, MONO_SUM_DB), wire(id + ':' + (BUS.directL + 1), 'mtx:' + row, MONO_SUM_DB)];
    for (let k = 1; k <= SUBS; ++k) {
      const id = 'sub' + k;
      nodes.push(node(id, 'hep.bus', keep[id]));
      const key = keySource(show, show.subs[k - 1] && show.subs[k - 1].key, null);
      if (key) connections.push(wire(key + ':' + STRIP.direct, id + ':' + KEY_PORT['hep.bus']));
      connections.push(wire(id + ':0', 'main:0'), wire(id + ':1', 'main:1'), ...toMatrix(id, MATRIX_ROWS.indexOf(id)));
    }
    FX_ENGINES.forEach((unused, i) => {
      const e = fxEngine(show, i);
      const fx = 'fx' + (i + 1);
      const ret = 'fxr' + (i + 1);
      nodes.push(node(fx, e.type, Object.assign({}, e.params, FX_TYPES[e.type], keep[fx]), { channels: 2 }));
      nodes.push(node(ret, 'hep.bus', keep[ret]));
      connections.push(wire(fx + ':0', ret + ':0'), wire(fx + ':1', ret + ':1'));
      connections.push(wire(ret + ':0', 'main:0'), wire(ret + ':1', 'main:1'), ...toMatrix(ret, MATRIX_ROWS.indexOf(fx)));
    });
    return { nodes, connections };
  }

  function outputNodes(show, keep) {
    const outputs = show.io.outputs;
    const matrixDefaults = { x_1_1: 0, x_2_2: outputs > 1 ? 0 : OFF_DB };
    if (outputs === 1) matrixDefaults.x_2_1 = 0;
    const nodes = [
      node('main', 'hep.bus', Object.assign({ main: 0 }, keep.main)),
      node('lim', 'hep.limiter', keep.lim),
      node('mtx', 'hep.matrix', Object.assign(matrixDefaults, keep.mtx), { rows: MATRIX_ROWS.length, outputs }),
    ];
    const connections = [wire('main:' + BUS.directL, 'lim:0'), wire('main:' + (BUS.directL + 1), 'lim:1'), wire('lim:0', 'mtx:0'), wire('lim:1', 'mtx:1')];
    for (let c = 0; c < outputs; ++c) connections.push(wire('mtx:' + c, 'out:' + c));
    return { nodes, connections };
  }

  /** The console graph of a show; keep: { nodeId: params } already set (a rebuild keeps them). */
  function buildGraph(show, keep) {
    const k = keep || {};
    const parts = [channelNodes(show, k), busNodes(show, k), outputNodes(show, k)];
    return {
      version: 1,
      name: show.name || undefined,
      io: { inputs: show.io.inputs, outputs: show.io.outputs },
      nodes: parts.flatMap((p) => p.nodes),
      connections: parts.flatMap((p) => p.connections),
      ui: show,
    };
  }

  /**
   * The graph of a changed show (inserts, keys, FX engines): every node that
   * stays with the same type keeps its values; overrides { node: params } win.
   */
  function reshape(graph, show, overrides) {
    const old = new Map(((graph && graph.nodes) || []).map((n) => [n.id, n]));
    const keep = {};
    for (const n of buildGraph(show).nodes) {
      const was = old.get(n.id);
      const kept = was && was.type === n.type ? was.params : {};
      const extra = (overrides && overrides[n.id]) || {};
      if (Object.keys(kept || {}).length || Object.keys(extra).length) keep[n.id] = Object.assign({}, kept, extra);
    }
    return buildGraph(show, keep);
  }

  /** Every node's explicit params: what a rebuild keeps. */
  function valuesOf(graph) {
    return Object.fromEntries(((graph && graph.nodes) || []).map((n) => [n.id, Object.assign({}, n.params)]));
  }

  const snapshotParam = (p) => p.type !== 'trigger' && p.id !== 'cut';

  /** The mix as it is now (solo excluded): { name, values: { node: { param: value } } }. */
  function capture(graph, types, name) {
    const values = {};
    for (const n of graph.nodes) {
      const d = types.get(n.type);
      if (!d) continue;
      values[n.id] = Object.fromEntries(d.params.filter(snapshotParam).map((p) => [p.id, n.params && p.id in n.params ? n.params[p.id] : p.default]));
    }
    return { name, values };
  }

  /** What to send to recall a snapshot: only the values that differ from now. */
  function recallList(snapshot, graph, types) {
    const list = [];
    for (const n of graph.nodes) {
      const saved = snapshot.values[n.id];
      const d = types.get(n.type);
      if (!saved || !d) continue;
      for (const p of d.params.filter(snapshotParam)) {
        if (!(p.id in saved)) continue;
        const now = n.params && p.id in n.params ? n.params[p.id] : p.default;
        if (now !== saved[p.id]) list.push({ node: n.id, param: p.id, value: saved[p.id] });
      }
    }
    return list;
  }

  const isChannel = (id) => /^ch\d+$/.test(id);
  const isBus = (id) => /^(sub|fxr)\d+$/.test(id);

  /** Solo in place: the 'cut' of every channel and bus for the soloed set (main never). */
  function soloChanges(graph, soloed) {
    const anyChannel = [...soloed].some(isChannel);
    const anyBus = [...soloed].some(isBus);
    return graph.nodes.filter((n) => isChannel(n.id) || isBus(n.id)).map((n) => {
      const active = isChannel(n.id) ? anyChannel : anyBus;
      return { node: n.id, param: 'cut', value: active && !soloed.has(n.id) ? 1 : 0 };
    });
  }

  /** The parameter the faders move on a layer: main → fader, fxK → sendK. */
  function layerParam(layer) {
    return layer === 'main' ? 'fader' : 'send' + layer.slice(2);
  }

  function interpolate(x, from, to) {
    for (let i = 1; i < SCALE.length; ++i) {
      const [a, b] = [SCALE[i - 1], SCALE[i]];
      if (x <= b[from]) return a[to] + ((x - a[from]) / (b[from] - a[from])) * (b[to] - a[to]);
    }
    return SCALE[SCALE.length - 1][to];
  }

  function faderPos(db) { return db <= OFF_DB ? 0 : interpolate(Math.min(db, 10), 0, 1); }
  function faderDb(pos) { return pos <= 0 ? OFF_DB : interpolate(Math.min(pos, 1), 1, 0); }

  // --- curves of the selected channel (same RBJ filters as the engine) ---------
  const EQ_DEFAULTS = { eq: 1, hpf: 20, eq_low_gain: 0, eq_low_freq: 100, eq_lmid_gain: 0, eq_lmid_freq: 400, eq_lmid_q: 1,
    eq_hmid_gain: 0, eq_hmid_freq: 2500, eq_hmid_q: 1, eq_high_gain: 0, eq_high_freq: 8000 };
  const HPF_OFF = 20;

  function rbj(kind, sr, f, q, gainDb) {
    const A = Math.pow(10, gainDb / 40);
    const w = (2 * Math.PI * f) / sr;
    const cw = Math.cos(w);
    const sw = Math.sin(w);
    if (kind === 'hp') {
      const a = sw / (2 * q);
      return [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + a, -2 * cw, 1 - a];
    }
    if (kind === 'peak') {
      const a = sw / (2 * q);
      return [1 + a * A, -2 * cw, 1 - a * A, 1 + a / A, -2 * cw, 1 - a / A];
    }
    const a = (sw / 2) * Math.SQRT2; // shelves, slope 1
    const s = 2 * Math.sqrt(A) * a;
    if (kind === 'low') {
      return [A * (A + 1 - (A - 1) * cw + s), 2 * A * (A - 1 - (A + 1) * cw), A * (A + 1 - (A - 1) * cw - s),
        A + 1 + (A - 1) * cw + s, -2 * (A - 1 + (A + 1) * cw), A + 1 + (A - 1) * cw - s];
    }
    return [A * (A + 1 + (A - 1) * cw + s), -2 * A * (A - 1 + (A + 1) * cw), A * (A + 1 + (A - 1) * cw - s),
      A + 1 - (A - 1) * cw + s, 2 * (A - 1 - (A + 1) * cw), A + 1 - (A - 1) * cw - s];
  }

  function magnitudeDb(c, sr, f) {
    const w = (2 * Math.PI * f) / sr;
    const [re1, im1, re2, im2] = [Math.cos(w), -Math.sin(w), Math.cos(2 * w), -Math.sin(2 * w)];
    const num = [c[0] + c[1] * re1 + c[2] * re2, c[1] * im1 + c[2] * im2];
    const den = [c[3] + c[4] * re1 + c[5] * re2, c[4] * im1 + c[5] * im2];
    return 10 * Math.log10((num[0] ** 2 + num[1] ** 2) / (den[0] ** 2 + den[1] ** 2));
  }

  /** EQ + high-pass response of a channel: [{ hz, db }] on `points` log-spaced frequencies, 20 Hz – 20 kHz. */
  function eqCurve(params, sampleRate, points) {
    const p = Object.assign({}, EQ_DEFAULTS, params);
    const filters = [];
    if (p.hpf > HPF_OFF) filters.push(rbj('hp', sampleRate, p.hpf, Math.SQRT1_2, 0));
    if (p.eq >= 0.5) {
      if (p.eq_low_gain) filters.push(rbj('low', sampleRate, p.eq_low_freq, 0, p.eq_low_gain));
      if (p.eq_lmid_gain) filters.push(rbj('peak', sampleRate, p.eq_lmid_freq, p.eq_lmid_q, p.eq_lmid_gain));
      if (p.eq_hmid_gain) filters.push(rbj('peak', sampleRate, p.eq_hmid_freq, p.eq_hmid_q, p.eq_hmid_gain));
      if (p.eq_high_gain) filters.push(rbj('high', sampleRate, p.eq_high_freq, 0, p.eq_high_gain));
    }
    return Array.from({ length: points }, (_, i) => {
      const hz = 20 * Math.pow(1000, i / (points - 1));
      return { hz, db: filters.reduce((sum, c) => sum + magnitudeDb(c, sampleRate, hz), 0) };
    });
  }

  /** Static compressor curve (hard knee): output level of an input level, dB. */
  function compOut(inDb, thresholdDb, ratio) {
    return inDb <= thresholdDb ? inDb : thresholdDb + (inDb - thresholdDb) / Math.max(1, ratio);
  }

  function formatDb(db) {
    if (db <= OFF_DB) return '−∞';
    const r = Math.round(db * 10) / 10;
    return (r > 0 ? '+' : r < 0 ? '−' : '') + Math.abs(r).toFixed(1);
  }

  const api = {
    MIN_CHANNELS, MAX_CHANNELS, SUBS, FX, OFF_DB, MATRIX_ROWS, COLORS, INSERT_TYPES, MAX_INSERTS, FX_TYPES, KEY_PORT,
    defaultShow, showOf, buildGraph, fxRole, reshape, valuesOf, insertId, keySource, capture, recallList, soloChanges, layerParam,
    faderPos, faderDb, formatDb, channelId, isChannel, isBus, eqCurve, compOut,
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepLiveModel = api;
})(typeof window !== 'undefined' ? window : globalThis);
