'use strict';
// Free wiring (ADR-0007): open ends, sockets, connecting, splits that end on OUTs.
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
global.HepGraph = require('../js/graph-model.js');
global.HepGraphParallel = require('../js/graph-parallel.js');
const E = require('../js/graph-ends.js');
const Wi = require('../js/graph-wire.js');
const P = global.HepGraphParallel;

const catalog = new Map([
  ['hep.gate', { type: 'hep.gate', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.drive', { type: 'hep.drive', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.cabsim', { type: 'hep.cabsim', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.delay', { type: 'hep.delay', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.chorus', { type: 'hep.chorus', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.vocoder', { type: 'hep.vocoder', inputs: 2, outputs: 2, maxChannels: 1, inputRoles: ['main', 'aux'], inputNames: ['Carrier', 'Voice'] }],
  ['hep.split', { type: 'hep.split', inputs: 1, outputs: 2, maxChannels: 1 }],
  ['hep.mix', { type: 'hep.mix', inputs: 2, outputs: 1, maxChannels: 1 }],
]);

const deepFreeze = (o) => {
  if (o && typeof o === 'object') {
    Object.values(o).forEach(deepFreeze);
    Object.freeze(o);
  }
  return o;
};
const graph = (nodes, connections) => deepFreeze({ version: 1, io: { inputs: 4, outputs: 4 }, nodes, connections });
const conns = (g) => g.connections.map((c) => c.from + '>' + c.to).sort();
const issues = (g) => E.diagnose(g, catalog).filter((d) => d.level !== 'info').map((d) => d.i18n + '@' + d.at).sort();

// in:0 → gate → out:0
const gated = () => graph([{ id: 'gate', type: 'hep.gate', params: {} }], [{ from: 'in:0', to: 'gate:0' }, { from: 'gate:0', to: 'out:0' }]);

test('dropping an OUT on a cable splits it: one branch carries on, one goes to the OUT (reamping)', () => {
  const g = Wi.tapToOut(gated(), catalog, G().cableAfter(gated(), 'gate'), [2]);
  const split = g.nodes.find((n) => n.type === 'hep.split');
  assert.ok(split);
  assert.ok(!g.nodes.some((n) => n.type === 'hep.mix'), 'no mix: each branch ends on its own OUT');
  assert.deepEqual(conns(g), ['gate:0>' + split.id + ':0', 'in:0>gate:0', split.id + ':0>out:0', split.id + ':1>out:2'].sort());
  assert.deepEqual(issues(g), []);
});

test('a split on a cable leaves its other branches open; a block dropped on one then an OUT closes it', () => {
  let g = Wi.insertSplit(gated(), catalog, G().cableAfter(gated(), 'gate'), 2);
  const split = g.nodes.find((n) => n.type === 'hep.split').id;
  const open = Wi.openEnds(g, catalog).map((o) => o.key);
  assert.deepEqual(open, ['open:' + split + ':1']);
  g = Wi.insertAt(g, catalog, 'open:' + split + ':1', 'hep.drive', 'drive');
  assert.ok(g.connections.some((c) => c.from === split + ':1' && c.to === 'drive:0'));
  assert.deepEqual(issues(g), ['graph.warn.danglingBranch@drive']);
  assert.deepEqual(Wi.openEnds(g, catalog).map((o) => o.key), ['open:drive:0']);
  g = Wi.connect(g, catalog, 'drive:0', 'out:3');
  assert.deepEqual(issues(g), []);
});

test('an IN not wired yet is an open end; a block dropped there starts a chain', () => {
  let g = E.addEnd(gated(), catalog, 'in', [1]);
  assert.ok(Wi.openEnds(g, catalog).some((o) => o.key === 'open:in:1'));
  g = Wi.insertAt(g, catalog, 'open:in:1', 'hep.delay', 'delay');
  assert.ok(g.connections.some((c) => c.from === 'in:1' && c.to === 'delay:0'));
});

test('connecting refuses a loop and an OUT something already feeds', () => {
  const g = graph([{ id: 'a', type: 'hep.drive', params: {} }, { id: 'b', type: 'hep.drive', params: {} }],
    [{ from: 'in:0', to: 'a:0' }, { from: 'a:0', to: 'b:0' }, { from: 'b:0', to: 'out:0' }]);
  assert.throws(() => Wi.connect(g, catalog, 'b:0', 'a:0'), (e) => e.i18n === 'graph.errors.loop');
  assert.throws(() => Wi.connect(g, catalog, 'a:0', 'out:0'), (e) => e.i18n === 'graph.errors.outputFed');
});

test('a mic IN goes to the vocoder voice socket', () => {
  let g = graph([{ id: 'voc', type: 'hep.vocoder', params: {} }],
    [{ from: 'in:0', to: 'voc:0' }, { from: 'voc:0', to: 'out:0' }, { from: 'voc:1', to: 'out:1' }]);
  assert.deepEqual(Wi.sockets(g, catalog).map((s) => [s.key, s.to, s.label]), [['sock:voc:1', 'voc:1', 'Voice']]);
  g = E.addEnd(g, catalog, 'in', [1]);
  g = Wi.connect(g, catalog, 'in:1', 'voc:1');
  assert.ok(g.connections.some((c) => c.from === 'in:1' && c.to === 'voc:1'));
  assert.deepEqual(Wi.sockets(g, catalog), []);
  assert.equal(G().channelMode(g, catalog, 'voc').mode, 'monoToStereo');
});

test('a stereo source into a mono socket is folded', () => {
  const g0 = graph([{ id: 'ch', type: 'hep.chorus', params: {} }, { id: 'voc', type: 'hep.vocoder', params: {} }], [
    { from: 'in:0', to: 'voc:0' }, { from: 'voc:0', to: 'out:0' }, { from: 'voc:1', to: 'out:1' }, { from: 'in:1', to: 'ch:0' },
  ]);
  const g = Wi.connect(g0, catalog, 'ch:0', 'voc:1');
  const into = g.connections.filter((c) => c.to === 'voc:1');
  assert.deepEqual(into.map((c) => c.from).sort(), ['ch:0', 'ch:1']);
  assert.ok(into.every((c) => Math.abs(c.gainDb + 6.02) < 0.01));
});

test('a stereo source into a stereo OUT takes both ports', () => {
  const g0 = E.addEnd(graph([{ id: 'ch', type: 'hep.chorus', params: {} }], [{ from: 'in:0', to: 'ch:0' }]), catalog, 'out', [2, 3]);
  const g = Wi.connect(g0, catalog, 'ch:0', 'out:2');
  assert.deepEqual(conns(g), ['ch:0>out:2', 'ch:1>out:3', 'in:0>ch:0']);
});

test('disconnecting removes the cable and its right side', () => {
  const g0 = graph([{ id: 'ch', type: 'hep.chorus', params: {} }], [{ from: 'in:0', to: 'ch:0' }, { from: 'ch:0', to: 'out:0' }, { from: 'ch:1', to: 'out:1' }]);
  assert.deepEqual(conns(Wi.disconnect(g0, catalog, 'ch:0', 'out:0')), ['in:0>ch:0']);
});

test('a split without a mix takes and loses branches', () => {
  const g = Wi.tapToOut(gated(), catalog, G().cableAfter(gated(), 'gate'), [2]);
  const split = g.nodes.find((n) => n.type === 'hep.split').id;
  const three = P.addBranch(g, catalog, split);
  assert.equal(three.nodes.find((n) => n.id === split).config.branches, 3);
  assert.ok(Wi.openEnds(three, catalog).some((o) => o.key === 'open:' + split + ':2'));
  const back = P.removeBranch(three, catalog, split, 2);
  assert.equal(back.nodes.find((n) => n.id === split).config.branches, 2);
});

test('removing the last but one branch of a split without a mix leaves branch 1 in series', () => {
  let g = Wi.tapToOut(gated(), catalog, G().cableAfter(gated(), 'gate'), [2]);
  const split = g.nodes.find((n) => n.type === 'hep.split').id;
  g = P.removeBranch(g, catalog, split, 1);
  assert.deepEqual(conns(g), ['gate:0>out:0', 'in:0>gate:0']);
});

test('deleting a split without a mix keeps branch 1 and drops the others\' cables', () => {
  let g = Wi.tapToOut(gated(), catalog, G().cableAfter(gated(), 'gate'), [2]);
  const split = g.nodes.find((n) => n.type === 'hep.split').id;
  g = P.remove(g, catalog, split);
  assert.deepEqual(conns(g), ['gate:0>out:0', 'in:0>gate:0']);
});

test('stereo reaching a split without a mix carries on into each branch', () => {
  // in:0 → split → [drive → out:0] [cab → out:1]; a chorus before the split makes it stereo.
  let g = graph([
    { id: 'split', type: 'hep.split', params: {}, config: { branches: 2, channels: 1 } },
    { id: 'drive', type: 'hep.drive', params: {} }, { id: 'cab', type: 'hep.cabsim', params: {} },
  ], [
    { from: 'in:0', to: 'split:0' }, { from: 'split:0', to: 'drive:0' }, { from: 'split:1', to: 'cab:0' },
    { from: 'drive:0', to: 'out:0' }, { from: 'cab:0', to: 'out:1' },
  ]);
  g = G().insertNode(g, catalog, G().cableAfter(g, null) && G().cables(g).find((c) => c.from === 'in').key, 'hep.chorus', 'ch');
  const split = g.nodes.find((n) => n.id === 'split');
  assert.equal(split.config.channels, 2);
  assert.ok(g.connections.some((c) => c.from === 'ch:1' && c.to === 'split:1'));
  assert.ok(g.connections.some((c) => c.from === 'split:1' && c.to === 'drive:1'));
  assert.ok(g.connections.some((c) => c.from === 'split:3' && c.to === 'cab:1'));
});

function G() { return global.HepGraph; }
