/*
 * Hephaestus LIVE (docs/adr/0005-live-console.md): a show → the console graph,
 * snapshots, solo in place, sends-on-fader layers and the fader scale.
 * The show holds what the engineer built: channels, subgroups, FX or aux buses
 * and outputs; the graph wires each of them once, so a show plays only with
 * parameters. Changing the layout rebuilds the graph (live-layout.js). The show
 * itself (names, colours, inputs, snapshots) travels in the graph's "ui" object.
 * Pure, never mutates.
 *
 * Plain script: window.HepLiveModel; also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  const MAX_CHANNELS = 48;
  const MAX_SUBS = 8;   // hep.strip: up to 8 subgroup assigns
  const MAX_BUSES = 8;  // ... and 8 sends (FX engines or aux mixes)
  const MAX_OUTPUTS = 16;
  const OFF_DB = -90;
  const COLORS = ['#ff5a4d', '#ff9f2e', '#ffd23f', '#7bd85a', '#3ddc97', '#42d4ff', '#5c8dff', '#a97cff', '#ff6fb5', '#c8ced6'];
  const SUB_COLORS = ['#ff6fb5', '#ff9f2e', '#7bd85a', '#a97cff'];
  const MONO_SUM_DB = -6;
  const AUX = 'aux'; // a bus without an engine: a monitor or aux mix

  // Strip ports (core/engine/include/hep/engine/nodes/strip_node.hpp) for S subgroups and F sends.
  const stripPorts = (S, F) => ({ sub: (k) => 2 + 2 * k, send: (k) => 2 + 2 * S + 2 * k, direct: 2 + 2 * (S + F) });
  const BUS = { mainL: 0, directL: 2 };

  // Key inputs (the compressor's external detector).
  const KEY_PORT = { 'hep.strip': 1, 'hep.bus': 2 };
  const STRIP_RIGHT = 2; // a stereo strip's right input
  // Mono effects a channel can insert before its strip (gate, compressor and EQ are in the strip).
  const INSERT_TYPES = ['hep.feedback', 'hep.geq', 'hep.geq_bass', 'hep.eq', 'hep.comp', 'hep.gate', 'hep.limiter', 'hep.drive',
    'hep.preamp', 'hep.nam', 'hep.amp', 'hep.ir', 'hep.cabsim', 'hep.pitch', 'hep.autotune', 'hep.wah', 'hep.chorus', 'hep.flanger', 'hep.phaser',
    'hep.tremolo', 'hep.rotary', 'hep.delay', 'hep.reverb', 'hep.tuner'];
  const MAX_INSERTS = 4;
  // Engines an FX bus can run, with what makes each one wet only; 'aux' runs none.
  const FX_TYPES = {
    'hep.reverb': { mix: 100, kill_dry: 1 }, 'hep.delay': { mix: 100, kill_dry: 1 }, 'hep.chorus': { mix: 100 },
    'hep.rotary': { mix: 100 }, 'hep.flanger': { mix: 100 }, 'hep.phaser': { mix: 100 }, 'hep.pitch': { mix: 100 },
  };
  // Effects that are stereo by themselves (two inputs); every other one runs two channels on a bus.
  const STEREO_NATIVE = new Set(['hep.flanger', 'hep.phaser', 'hep.tremolo', 'hep.limiter']);
  const stereoConfig = (type) => (STEREO_NATIVE.has(type) ? undefined : { channels: 2 });
  const BUS_TYPES = [...Object.keys(FX_TYPES), AUX];
  const FX_DEFAULTS = { 'hep.reverb': { model: 1, decay: 2.4, predelay_ms: 20 }, 'hep.delay': { time_ms: 380, feedback: 30, sync: 1 } };
  // The default name of a bus running a type (the page translates it: live.fx.<role>).
  const FX_TYPE_ROLES = { 'hep.reverb': 'reverb', 'hep.delay': 'delay', 'hep.chorus': 'chorus', 'hep.rotary': 'rotary', 'hep.flanger': 'flanger',
    'hep.phaser': 'phaser', 'hep.pitch': 'pitch', aux: 'aux' };

  // The fixed FX engines of a first-version show (its buses have a role, no type).
  const LEGACY_FX = {
    hall: { type: 'hep.reverb', params: { model: 1, decay: 2.4, predelay_ms: 20 } },
    plate: { type: 'hep.reverb', params: { model: 2, decay: 1.4, predelay_ms: 30 } },
    delay: { type: 'hep.delay', params: { time_ms: 380, feedback: 30, sync: 1 } },
    doubler: { type: 'hep.delay', params: { time_ms: 24, feedback: 0, ping_pong: 1 } },
  };

  // Fader travel: dB at evenly meaningful positions, like a console's scale.
  const SCALE = [[-90, 0], [-60, 0.05], [-40, 0.15], [-30, 0.25], [-20, 0.4], [-10, 0.6], [-5, 0.7], [0, 0.8], [5, 0.9], [10, 1]];

  /** A new show: an empty console for the interface, main on the first two outputs. */
  function defaultShow(io) {
    const inputs = Math.max(0, io.inputs | 0);
    const outputs = Math.min(MAX_OUTPUTS, Math.max(1, io.outputs | 0));
    return {
      kind: 'live',
      version: 2,
      io: { inputs, outputs },
      channels: [],
      subs: [],
      fx: [],
      outputs: Array.from({ length: outputs }, () => ({ name: null })),
      snapshots: [],
      current: -1,
    };
  }

  /** The type a bus runs: its own, or a first-version bus's fixed engine. */
  function busType(f) {
    if (f && BUS_TYPES.includes(f.type)) return f.type;
    return (f && LEGACY_FX[f.role] && LEGACY_FX[f.role].type) || 'hep.reverb';
  }

  /** The default role (name) of a bus running `type`. */
  function fxRole(index, type) { return FX_TYPE_ROLES[type] || 'reverb'; }

  /** The show of a graph document, or null when it is not a LIVE console. */
  function showOf(graph) {
    return graph && graph.ui && graph.ui.kind === 'live' ? graph.ui : null;
  }

  /** Matrix rows: main after the limiter, then each subgroup and bus summed to mono. */
  function matrixRows(show) {
    return ['main_l', 'main_r', ...show.subs.map((s, k) => 'sub' + (k + 1)), ...show.fx.map((f, k) => 'fx' + (k + 1))];
  }

  /** The fader layers: main, then a sends-on-fader layer for each bus. */
  function layers(show) {
    return ['main', ...show.fx.map((f, k) => 'fx' + (k + 1))];
  }

  const node = (id, type, params, config) => Object.assign({ id, type, params: params || {} }, config ? { config } : {});
  const wire = (from, to, gainDb) => Object.assign({ from, to }, gainDb ? { gainDb } : {});
  const channelId = (i) => 'ch' + (i + 1);
  const insertId = (i, j) => channelId(i) + '_i' + (j + 1);
  const insertsOf = (ch) => (ch.inserts || []).filter((type) => INSERT_TYPES.includes(type)).slice(0, MAX_INSERTS);
  // Inserts of any console item, by its show id (ch1, sub1, fx1): their nodes follow the
  // item's node (an FX bus's inserts sit after its engine, before its return fxr1).
  const ownerNode = (owner) => owner.replace(/^fx(\d+)$/, 'fxr$1');
  const itemInsertId = (owner, j) => ownerNode(owner) + '_i' + (j + 1);
  const busChain = (show, list, k, owner) => insertsOf(show[list][k] || {}).map((type, j) => node(itemInsertId(owner, j), type, null, stereoConfig(type)));
  /** Where the sends or assigns into a bus arrive: its first insert, or the bus itself. */
  function busEntry(show, owner) {
    const m = /^(sub|fx)(\d+)$/.exec(owner);
    const k = Number(m[2]) - 1;
    const list = m[1] === 'sub' ? 'subs' : 'fx';
    if (m[1] === 'fx' && busType(show.fx[k]) !== AUX) return owner;
    return insertsOf(show[list][k]).length ? itemInsertId(owner, 0) : ownerNode(owner);
  }
  const sendTarget = (show, k) => busEntry(show, 'fx' + (k + 1));

  /** The channel a key source names, when it is one of this show's channels (and not `self`). */
  function keySource(show, key, self) {
    const m = /^ch(\d+)$/.exec(key || '');
    return m && Number(m[1]) >= 1 && Number(m[1]) <= show.channels.length && key !== self ? key : null;
  }

  /** The inputs a channel plays: its input, and the next one for a stereo channel; [] when unpatched. */
  function channelInputs(ch, io) {
    if (ch.input === null || ch.input === undefined) return [];
    const list = ch.stereo ? [ch.input, ch.input + 1] : [ch.input];
    return list.every((i) => i < io.inputs) ? list : [];
  }

  /** Every interface input a channel of the show plays. */
  function usedInputs(show) {
    return new Set(show.channels.flatMap((c) => channelInputs(c, show.io)));
  }

  /** Inputs no channel plays yet, in order. */
  function freeInputs(show) {
    const used = usedInputs(show);
    return Array.from({ length: show.io.inputs }, (_, i) => i).filter((i) => !used.has(i));
  }

  /** The first input of each free pair (1-2, 3-4…): where a stereo channel can go. */
  function freePairs(show) {
    const free = new Set(freeInputs(show));
    return [...free].filter((i) => i % 2 === 0 && free.has(i + 1));
  }

  function channelNodes(show, keep) {
    const S = show.subs.length;
    const F = show.fx.length;
    const port = stripPorts(S, F);
    const nodes = [];
    const connections = [];
    show.channels.forEach((ch, i) => {
      const id = channelId(i);
      const stereo = Boolean(ch.stereo);
      const chain = insertsOf(ch).map((type, j) => node(insertId(i, j), type, keep[insertId(i, j)], stereo ? stereoConfig(type) : undefined));
      nodes.push(...chain, node(id, 'hep.strip', keep[id], Object.assign({ subs: S, sends: F }, stereo ? { stereo: 1 } : {})));
      // Each side runs the inserts, then the strip: left into port 0, right into port 2 (the key keeps 1).
      const sides = stereo ? [[0, 0], [1, STRIP_RIGHT]] : [[0, 0]];
      const inputs = channelInputs(ch, show.io);
      sides.forEach(([side, stripPort], s) => {
        const targets = [...chain.map((n) => n.id + ':' + side), id + ':' + stripPort];
        if (inputs.length) connections.push(wire('in:' + inputs[s], targets[0]));
        chain.forEach((n, j) => connections.push(wire(n.id + ':' + side, targets[j + 1])));
      });
      const key = keySource(show, ch.key, id);
      if (key) connections.push(wire(key + ':' + port.direct, id + ':' + KEY_PORT['hep.strip']));
      connections.push(wire(id + ':0', 'main:0'), wire(id + ':1', 'main:1'));
      for (let k = 0; k < S; ++k) {
        const to = busEntry(show, 'sub' + (k + 1));
        connections.push(wire(id + ':' + port.sub(k), to + ':0'), wire(id + ':' + (port.sub(k) + 1), to + ':1'));
      }
      for (let k = 0; k < F; ++k) {
        const to = sendTarget(show, k);
        connections.push(wire(id + ':' + port.send(k), to + ':0'), wire(id + ':' + (port.send(k) + 1), to + ':1'));
      }
    });
    return { nodes, connections };
  }

  /** The engine node params of bus k: a first-version bus keeps its fixed setting. */
  function engineParams(f, type) {
    const legacy = LEGACY_FX[f.role];
    const base = legacy && legacy.type === type ? legacy.params : FX_DEFAULTS[type];
    return Object.assign({}, base || {}, FX_TYPES[type]);
  }

  /** A bus's insert nodes (values kept), wired in stereo one after the other into `last`. */
  function insertRun(show, list, k, owner, keep, last) {
    const chain = busChain(show, list, k, owner).map((n) => Object.assign(n, { params: keep[n.id] || {} }));
    const ids = [...chain.map((n) => n.id), last];
    const connections = [];
    chain.forEach((n, j) => connections.push(wire(n.id + ':0', ids[j + 1] + ':0'), wire(n.id + ':1', ids[j + 1] + ':1')));
    return { nodes: chain, connections, first: ids[0] };
  }

  function busNodes(show, keep) {
    const nodes = [];
    const connections = [];
    const rows = matrixRows(show);
    const direct = show.channels.length ? stripPorts(show.subs.length, show.fx.length).direct : 0;
    const toMatrix = (id, row) => [wire(id + ':' + BUS.directL, 'mtx:' + row, MONO_SUM_DB), wire(id + ':' + (BUS.directL + 1), 'mtx:' + row, MONO_SUM_DB)];
    show.subs.forEach((s, k) => {
      const id = 'sub' + (k + 1);
      const run = insertRun(show, 'subs', k, id, keep, id);
      nodes.push(...run.nodes, node(id, 'hep.bus', keep[id]));
      connections.push(...run.connections);
      const key = keySource(show, s.key, null);
      if (key) connections.push(wire(key + ':' + direct, id + ':' + KEY_PORT['hep.bus']));
      connections.push(wire(id + ':0', 'main:0'), wire(id + ':1', 'main:1'), ...toMatrix(id, rows.indexOf(id)));
    });
    show.fx.forEach((f, k) => {
      const type = busType(f);
      const fx = 'fx' + (k + 1);
      const ret = 'fxr' + (k + 1);
      const run = insertRun(show, 'fx', k, fx, keep, ret);
      if (type !== AUX) {
        nodes.push(node(fx, type, Object.assign(engineParams(f, type), keep[fx]), stereoConfig(type)));
        connections.push(wire(fx + ':0', run.first + ':0'), wire(fx + ':1', run.first + ':1'));
      }
      nodes.push(...run.nodes, node(ret, 'hep.bus', keep[ret]));
      connections.push(...run.connections);
      connections.push(wire(ret + ':0', 'main:0'), wire(ret + ':1', 'main:1'), ...toMatrix(ret, rows.indexOf(fx)));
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
      node('mtx', 'hep.matrix', Object.assign(matrixDefaults, keep.mtx), { rows: matrixRows(show).length, outputs }),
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
   * The graph of a changed show whose node ids did not move (inserts, keys,
   * engines, channels added at the end): every node that stays with the same
   * type keeps its values; overrides { node: params } win.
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
    return carry(buildGraph(show, keep), old);
  }

  /**
   * What a rebuild keeps besides values: a node's files (IR, NAM) and its bypass,
   * from `from` (id → old node) onto the node of the same id and type.
   */
  function carry(graph, from) {
    const nodes = graph.nodes.map((n) => {
      const was = from.get(n.id);
      if (!was || was.type !== n.type) return n;
      const extra = {};
      if (was.assets && Object.keys(was.assets).length) extra.assets = Object.assign({}, was.assets);
      if (was.bypass) extra.bypass = true;
      return Object.keys(extra).length ? Object.assign({}, n, extra) : n;
    });
    return Object.assign({}, graph, { nodes });
  }

  /** Every node's explicit params: what a rebuild keeps. */
  function valuesOf(graph) {
    return Object.fromEntries(((graph && graph.nodes) || []).map((n) => [n.id, Object.assign({}, n.params)]));
  }

  const snapshotParam = (p) => p.type !== 'trigger' && p.id !== 'cut';

  /** Whether a parameter exists on this console: strips and the matrix declare more than it uses. */
  function inUse(show, type, id) {
    if (!show) return true;
    let m;
    if (type === 'hep.strip') {
      if ((m = /^sub(\d+)$/.exec(id))) return Number(m[1]) <= show.subs.length;
      if ((m = /^send(\d+)(_pre)?$/.exec(id))) return Number(m[1]) <= show.fx.length;
    } else if (type === 'hep.matrix') {
      if ((m = /^x_(\d+)_(\d+)$/.exec(id))) return Number(m[1]) <= matrixRows(show).length && Number(m[2]) <= show.io.outputs;
      if ((m = /^out_(\d+)_/.exec(id))) return Number(m[1]) <= show.io.outputs;
    }
    return true;
  }

  /** The mix as it is now (solo excluded): { name, values: { node: { param: value } } }. */
  function capture(graph, types, name) {
    const show = showOf(graph);
    const values = {};
    for (const n of graph.nodes) {
      const d = types.get(n.type);
      if (!d) continue;
      const kept = d.params.filter((p) => snapshotParam(p) && inUse(show, n.type, p.id));
      values[n.id] = Object.fromEntries(kept.map((p) => [p.id, n.params && p.id in n.params ? n.params[p.id] : p.default]));
    }
    return { name, values };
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
    channelInputs, usedInputs, freeInputs, freePairs,
    MAX_CHANNELS, MAX_SUBS, MAX_BUSES, MAX_OUTPUTS, OFF_DB, COLORS, SUB_COLORS, INSERT_TYPES, MAX_INSERTS, FX_TYPES, BUS_TYPES, AUX,
    KEY_PORT, defaultShow, showOf, buildGraph, busType, fxRole, matrixRows, layers, reshape, carry, valuesOf, insertId, insertsOf,
    keySource, capture, ownerNode, itemInsertId, stereoConfig, soloChanges, layerParam, faderPos, faderDb, formatDb, channelId, isChannel, isBus, eqCurve, compOut,
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepLiveModel = api;
})(typeof window !== 'undefined' ? window : globalThis);
