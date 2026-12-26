'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const L = require('../../live/js/live-model.js');

const strip = { type: 'hep.strip', params: [
  { id: 'fader', type: 'continuous', default: 0 },
  { id: 'mute', type: 'bool', default: 0 },
  { id: 'cut', type: 'bool', default: 0 },
  { id: 'send1', type: 'continuous', default: -90 },
] };
const bus = { type: 'hep.bus', params: [{ id: 'fader', type: 'continuous', default: 0 }, { id: 'cut', type: 'bool', default: 0 }] };
const types = new Map([['hep.strip', strip], ['hep.bus', bus]]);

test('a default show fits the interface: a channel per input, the matrix on every output', () => {
  const show = L.defaultShow({ inputs: 8, outputs: 4 });
  assert.equal(show.kind, 'live');
  assert.equal(show.channels.length, 8);
  assert.deepEqual(show.channels.map((c) => c.input), [0, 1, 2, 3, 4, 5, 6, 7]);
  assert.equal(show.subs.length, 4);
  assert.equal(show.fx.length, 4);
  assert.equal(show.outputs.length, 4);
  assert.equal(L.defaultShow({ inputs: 2, outputs: 2 }).channels.length, L.MIN_CHANNELS);
  assert.equal(L.defaultShow({ inputs: 64, outputs: 2 }).channels.length, L.MAX_CHANNELS);
});

test('the graph is a fixed console: every channel wired to main, subs and FX', () => {
  const show = L.defaultShow({ inputs: 4, outputs: 2 });
  const g = L.buildGraph(show);
  assert.deepEqual(g.io, { inputs: 4, outputs: 2 });
  assert.equal(g.ui, show);
  const ids = g.nodes.map((n) => n.id);
  for (const id of ['ch1', 'ch4', 'sub1', 'sub4', 'fx1', 'fxr4', 'main', 'lim', 'mtx']) assert.ok(ids.includes(id), id);
  assert.ok(g.nodes.length <= 64);
  const has = (from, to) => g.connections.some((c) => c.from === from && c.to === to);
  assert.ok(has('in:0', 'ch1:0'));
  assert.ok(has('ch1:0', 'main:0') && has('ch1:1', 'main:1'));
  assert.ok(has('ch2:4', 'sub2:0'), 'sub 2 left of channel 2');
  assert.ok(has('ch3:10', 'fx1:0'), 'send 1 left feeds FX engine 1');
  assert.ok(has('fx1:0', 'fxr1:0'));
  assert.ok(has('main:2', 'lim:0') && has('lim:0', 'mtx:0') && has('lim:1', 'mtx:1'));
  assert.ok(has('mtx:1', 'out:1'));
  const mtx = g.nodes.find((n) => n.id === 'mtx');
  assert.deepEqual(mtx.config, { rows: L.MATRIX_ROWS.length, outputs: 2 });
  assert.equal(mtx.params.x_1_1, 0);
  assert.equal(mtx.params.x_2_2, 0);
  const fx1 = g.nodes.find((n) => n.id === 'fx1');
  assert.equal(fx1.params.kill_dry, 1, 'FX engines return only their effect');
});

test('rebuilding keeps every value already set', () => {
  const show = L.defaultShow({ inputs: 4, outputs: 2 });
  const g = L.buildGraph(show, { ch2: { fader: -12, mute: 1 } });
  assert.deepEqual(g.nodes.find((n) => n.id === 'ch2').params, { fader: -12, mute: 1 });
  assert.equal(L.showOf(g), show);
  assert.equal(L.showOf({ nodes: [] }), null);
});

test('a snapshot keeps the mix but never the solo', () => {
  const graph = { nodes: [{ id: 'ch1', type: 'hep.strip', params: { fader: -6, cut: 1 } }, { id: 'sub1', type: 'hep.bus', params: {} }] };
  const snap = L.capture(graph, types, 'Intro');
  assert.equal(snap.name, 'Intro');
  assert.deepEqual(snap.values.ch1, { fader: -6, mute: 0, send1: -90 });
  assert.deepEqual(snap.values.sub1, { fader: 0 });
  const now = { nodes: [{ id: 'ch1', type: 'hep.strip', params: { fader: 0, mute: 0, send1: -90 } }, { id: 'sub1', type: 'hep.bus', params: {} }] };
  assert.deepEqual(L.recallList(snap, now, types), [{ node: 'ch1', param: 'fader', value: -6 }]);
});

test('solo in place cuts the others of the same kind', () => {
  const graph = { nodes: ['ch1', 'ch2', 'ch3', 'sub1', 'fxr1', 'main'].map((id) => ({ id, type: id.startsWith('ch') ? 'hep.strip' : 'hep.bus', params: {} })) };
  const cuts = L.soloChanges(graph, new Set(['ch2']));
  assert.deepEqual(cuts.filter((c) => c.value === 1).map((c) => c.node), ['ch1', 'ch3']);
  assert.ok(!cuts.some((c) => c.node === 'main'), 'main is never cut');
  assert.ok(L.soloChanges(graph, new Set()).every((c) => c.value === 0));
  assert.deepEqual(L.soloChanges(graph, new Set(['sub1'])).filter((c) => c.value === 1).map((c) => c.node), ['fxr1']);
});

test('layers put a send on the faders', () => {
  assert.equal(L.layerParam('main'), 'fader');
  assert.equal(L.layerParam('fx3'), 'send3');
});

test('fader travel follows a console scale', () => {
  assert.equal(L.faderPos(-90), 0);
  assert.equal(L.faderPos(10), 1);
  assert.ok(Math.abs(L.faderPos(0) - 0.8) < 1e-9);
  for (const db of [-60, -30, -10, -3, 0, 6]) assert.ok(Math.abs(L.faderDb(L.faderPos(db)) - db) < 1e-9, String(db));
  assert.equal(L.formatDb(-90), '−∞');
  assert.equal(L.formatDb(-6.04), '−6.0');
  assert.equal(L.formatDb(3), '+3.0');
});

test('the EQ curve follows the bands and the high-pass', () => {
  const flat = L.eqCurve({}, 48000, 32);
  assert.equal(flat.length, 32);
  assert.ok(flat.every((p) => Math.abs(p.db) < 1e-6));
  const shelf = L.eqCurve({ eq_low_gain: 9, eq_low_freq: 200 }, 48000, 64);
  assert.ok(Math.abs(shelf[0].db - 9) < 0.3, 'low shelf at 20 Hz');
  assert.ok(Math.abs(shelf[63].db) < 0.1, 'flat at 20 kHz');
  const hpf = L.eqCurve({ hpf: 120 }, 48000, 64);
  assert.ok(hpf[0].db < -20, 'high-pass at 20 Hz');
  const off = L.eqCurve({ eq: 0, eq_low_gain: 9 }, 48000, 8);
  assert.ok(off.every((p) => Math.abs(p.db) < 1e-6), 'EQ switched off');
});

test('the compressor curve bends at the threshold', () => {
  assert.equal(L.compOut(-40, -20, 4), -40);
  assert.equal(L.compOut(0, -20, 4), -15);
  assert.equal(L.compOut(-10, -20, 1), -10);
});
