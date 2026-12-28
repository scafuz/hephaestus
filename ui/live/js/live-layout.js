/*
 * The layout of a LIVE console (docs/adr/0005-live-console.md): the engineer
 * adds and removes channels, subgroups and FX or aux buses, and fits the console
 * to the interface. Each change rebuilds the graph; nodes whose number moves
 * (ch3 → ch2 when channel 1 goes) take their values, inserts, keys, matrix rows
 * and snapshot entries with them.
 * Pure: every function returns new objects and throws on a bad request.
 *
 * Plain script: window.HepLiveLayout; also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  const L = typeof module !== 'undefined' && module.exports ? require('./live-model.js') : global.HepLiveModel;

  const STRIP_ASSIGN = /^sub(\d+)$/;
  const STRIP_SEND = /^send(\d+)(_pre)?$/;
  const CROSSPOINT = /^x_(\d+)_(\d+)$/;

  // --- the show ------------------------------------------------------------------
  /** Channels on the inputs given; a stereo channel plays its input and the next one. */
  function addChannels(show, inputs, stereo) {
    if (show.channels.length + inputs.length > L.MAX_CHANNELS) throw new Error('at most ' + L.MAX_CHANNELS + ' channels');
    const last = stereo ? show.io.inputs - 1 : show.io.inputs;
    for (const input of inputs) {
      if (input !== null && !(Number.isInteger(input) && input >= 0 && input < last)) {
        throw new Error(stereo ? 'no input pair ' + (input + 1) : 'no such input ' + input);
      }
    }
    const start = show.channels.length;
    const added = inputs.map((input, i) => Object.assign({ name: null, color: L.COLORS[(start + i) % L.COLORS.length], input },
      stereo ? { stereo: true } : {}));
    return Object.assign({}, show, { channels: [...show.channels, ...added] });
  }

  function addSub(show) {
    if (show.subs.length >= L.MAX_SUBS) throw new Error('at most ' + L.MAX_SUBS + ' subgroups');
    const color = L.SUB_COLORS[show.subs.length % L.SUB_COLORS.length];
    return Object.assign({}, show, { subs: [...show.subs, { name: null, color }] });
  }

  function addBus(show, type) {
    if (!L.BUS_TYPES.includes(type)) throw new Error('not a bus engine: ' + type);
    if (show.fx.length >= L.MAX_BUSES) throw new Error('at most ' + L.MAX_BUSES + ' FX or aux buses');
    return Object.assign({}, show, { fx: [...show.fx, { name: null, type }] });
  }

  /** The console fitted to another interface: inputs beyond it are unpatched, outputs follow. */
  function fitTo(show, io) {
    const inputs = Math.max(0, io.inputs | 0);
    const outputs = Math.min(L.MAX_OUTPUTS, Math.max(1, io.outputs | 0));
    return Object.assign({}, show, {
      io: { inputs, outputs },
      channels: show.channels.map((c) => (c.input !== null && c.input + (c.stereo ? 1 : 0) >= inputs ? Object.assign({}, c, { input: null }) : c)),
      outputs: Array.from({ length: outputs }, (_, c) => show.outputs[c] || { name: null }),
    });
  }

  // --- moving node ids -------------------------------------------------------------
  /** `idMap`: old node id → new id, or null when it is gone; ids not listed stay. */
  function mover(idMap, oldShow, newShow) {
    const id = (x) => (Object.hasOwn(idMap, x) ? idMap[x] : x);
    const number = (prefix, n) => {
      const to = id(prefix + n);
      return to ? Number(to.slice(prefix.length)) : null;
    };
    const oldRows = L.matrixRows(oldShow);
    const newRows = L.matrixRows(newShow);
    const row = (r) => {
      const key = oldRows[r - 1];
      if (!key) return null;
      const at = newRows.indexOf(key.startsWith('main') ? key : id(key));
      return at < 0 ? null : at + 1;
    };
    function stripParam(key) {
      const a = STRIP_ASSIGN.exec(key);
      if (a) { const n = number('sub', a[1]); return n ? 'sub' + n : null; }
      const s = STRIP_SEND.exec(key);
      if (s) { const n = number('fx', s[1]); return n ? 'send' + n + (s[2] || '') : null; }
      return key;
    }
    function matrixParam(key) {
      const x = CROSSPOINT.exec(key);
      if (!x) return key;
      const r = row(Number(x[1]));
      return r ? 'x_' + r + '_' + x[2] : null;
    }
    function params(type, values) {
      const rename = type === 'hep.strip' ? stripParam : type === 'hep.matrix' ? matrixParam : (k) => k;
      const out = {};
      for (const [k, v] of Object.entries(values || {})) {
        const to = rename(k);
        if (to) out[to] = v;
      }
      return out;
    }
    return { id, params };
  }

  const typeById = (id) => (L.isChannel(id) ? 'hep.strip' : id === 'mtx' ? 'hep.matrix' : null);

  function moveSnapshots(snapshots, move, types) {
    return snapshots.map((snap) => {
      const values = {};
      for (const [id, v] of Object.entries(snap.values || {})) {
        const to = move.id(id);
        if (to) values[to] = move.params(types.get(id) || typeById(id), v);
      }
      return Object.assign({}, snap, { values });
    });
  }

  const moveKey = (move, key) => (key ? move.id(key) || null : key);

  /** Buses that became aux mixes start pre-fader on every channel: they follow the musician. */
  function auxOverrides(oldShow, newShow, move) {
    const overrides = {};
    newShow.fx.forEach((f, k) => {
      if (L.busType(f) !== L.AUX) return;
      const from = oldShow.fx.findIndex((x, j) => move.id('fx' + (j + 1)) === 'fx' + (k + 1));
      if (from >= 0 && L.busType(oldShow.fx[from]) === L.AUX) return;
      newShow.channels.forEach((c, i) => { overrides[L.channelId(i)] = Object.assign(overrides[L.channelId(i)] || {}, { ['send' + (k + 1) + '_pre']: 1 }); });
    });
    return overrides;
  }

  /**
   * The graph of `next` from the graph playing now: values follow `idMap`,
   * nodes keep them while their type stays; overrides { node: params } win.
   */
  function transform(graph, next, idMap, overrides) {
    const old = L.showOf(graph);
    if (!old) throw new Error('not a LIVE console');
    const move = mover(idMap || {}, old, next);
    const types = new Map(graph.nodes.map((n) => [n.id, n.type]));
    const show = Object.assign({}, next, {
      channels: next.channels.map((c) => ('key' in c ? Object.assign({}, c, { key: moveKey(move, c.key) }) : c)),
      subs: next.subs.map((s) => ('key' in s ? Object.assign({}, s, { key: moveKey(move, s.key) }) : s)),
      snapshots: moveSnapshots(next.snapshots || [], move, types),
    });
    const kept = new Map();
    for (const n of graph.nodes) {
      const to = move.id(n.id);
      if (to) kept.set(to, { type: n.type, params: move.params(n.type, n.params), assets: n.assets, bypass: n.bypass });
    }
    const extra = Object.assign(auxOverrides(old, show, move), overrides || {});
    const keep = {};
    for (const n of L.buildGraph(show).nodes) {
      const was = kept.get(n.id);
      const values = Object.assign({}, was && was.type === n.type ? was.params : {}, extra[n.id] || {});
      if (Object.keys(values).length) keep[n.id] = values;
    }
    return L.carry(L.buildGraph(show, keep), kept);
  }

  /** A change that moves no node id (added items, inserts, keys, engines, inputs). */
  function change(graph, next, overrides) { return transform(graph, next, {}, overrides); }

  const without = (list, index) => list.filter((x, i) => i !== index);

  function removeChannel(graph, show, index) {
    if (index < 0 || index >= show.channels.length) throw new Error('unknown channel');
    const idMap = {};
    show.channels.forEach((c, j) => {
      const to = j < index ? j : j === index ? null : j - 1;
      idMap[L.channelId(j)] = to === null ? null : L.channelId(to);
      for (let s = 0; s < L.MAX_INSERTS; ++s) idMap[L.insertId(j, s)] = to === null ? null : L.insertId(to, s);
    });
    return transform(graph, Object.assign({}, show, { channels: without(show.channels, index) }), idMap);
  }

  function removeSub(graph, show, index) {
    if (index < 0 || index >= show.subs.length) throw new Error('unknown subgroup');
    const idMap = {};
    show.subs.forEach((s, j) => {
      const to = j === index ? null : 'sub' + (j < index ? j + 1 : j);
      idMap['sub' + (j + 1)] = to;
      for (let i = 0; i < L.MAX_INSERTS; ++i) idMap[L.itemInsertId('sub' + (j + 1), i)] = to && L.itemInsertId(to, i);
    });
    return transform(graph, Object.assign({}, show, { subs: without(show.subs, index) }), idMap);
  }

  function removeBus(graph, show, index) {
    if (index < 0 || index >= show.fx.length) throw new Error('unknown bus');
    const idMap = {};
    show.fx.forEach((f, j) => {
      const n = j === index ? null : j < index ? j + 1 : j;
      idMap['fx' + (j + 1)] = n ? 'fx' + n : null;
      idMap['fxr' + (j + 1)] = n ? 'fxr' + n : null;
      for (let i = 0; i < L.MAX_INSERTS; ++i) idMap[L.itemInsertId('fx' + (j + 1), i)] = n ? L.itemInsertId('fx' + n, i) : null;
    });
    return transform(graph, Object.assign({}, show, { fx: without(show.fx, index) }), idMap);
  }

  /** Removes insert `index` of an item (ch1, sub1, fx1); the next ones move up with their settings. */
  function removeItemInsert(graph, show, owner, index) {
    const m = /^(ch|sub|fx)(\d+)$/.exec(owner || '');
    const list = m && { ch: 'channels', sub: 'subs', fx: 'fx' }[m[1]];
    const item = list && show[list][Number(m[2]) - 1];
    const inserts = item ? L.insertsOf(item) : [];
    if (index < 0 || index >= inserts.length) throw new Error('unknown insert');
    const idMap = {};
    inserts.forEach((type, j) => { idMap[L.itemInsertId(owner, j)] = j === index ? null : L.itemInsertId(owner, j < index ? j : j - 1); });
    const items = show[list].map((x) => (x === item ? Object.assign({}, x, { inserts: without(inserts, index) }) : x));
    return transform(graph, Object.assign({}, show, { [list]: items }), idMap);
  }

  function removeInsert(graph, show, channel, index) {
    if (!show.channels[channel]) throw new Error('unknown insert');
    return removeItemInsert(graph, show, L.channelId(channel), index);
  }

  const api = { addChannels, addSub, addBus, fitTo, change, removeChannel, removeSub, removeBus, removeInsert, removeItemInsert };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepLiveLayout = api;
})(typeof window !== 'undefined' ? window : globalThis);
