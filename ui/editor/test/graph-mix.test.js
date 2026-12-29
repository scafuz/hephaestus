'use strict';
// A MIX on its own (ADR-0007): it brings another input into a chain (a 4CM return, a second IN).
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
global.HepGraph = require('../js/graph-model.js');
global.HepGraphParallel = require('../js/graph-parallel.js');
const E = require('../js/graph-ends.js');
const Wi = require('../js/graph-wire.js');
const M = require('../js/graph-mix.js');
const G = global.HepGraph;
const P = global.HepGraphParallel;

const catalog = new Map([
  ['hep.gate', { type: 'hep.gate', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.drive', { type: 'hep.drive', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.delay', { type: 'hep.delay', inputs: 1, outputs: 2, maxChannels: 2 }],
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

// in:0 → gate → drive → out:0
const chain = () => graph([{ id: 'gate', type: 'hep.gate', params: {} }, { id: 'drive', type: 'hep.drive', params: {} }],
  [{ from: 'in:0', to: 'gate:0' }, { from: 'gate:0', to: 'drive:0' }, { from: 'drive:0', to: 'out:0' }]);

test('a MIX dropped on a cable takes the cable on its first branch and leaves the second free', () => {
  const g = M.insertMix(chain(), catalog, G.cableAfter(chain(), 'gate'), 'mix');
  assert.deepEqual(conns(g), ['drive:0>out:0', 'gate:0>mix:0', 'in:0>gate:0', 'mix:0>drive:0']);
  assert.deepEqual(g.nodes.find((n) => n.id === 'mix').config, { branches: 2, channels: 1 });
  assert.equal(M.isOpenMix(g, 'mix'), true);
  assert.deepEqual(M.freeInputs(g, 'mix'), [{ branch: 1, to: 'mix:1' }]);
});

test('an IN wired to the free branch joins the chain', () => {
  const mixed = M.insertMix(chain(), catalog, G.cableAfter(chain(), 'gate'), 'mix');
  const g = Wi.connect(E.addEnd(mixed, catalog, 'in', [1]), catalog, 'in:1', 'mix:1');
  assert.ok(conns(g).includes('in:1>mix:1'));
  assert.deepEqual(M.freeInputs(g, 'mix'), []);
  assert.equal(E.components(g, catalog).length, 1);
});

test('a stereo MIX takes a mono source on both sides of its branch', () => {
  const st = graph([{ id: 'delay', type: 'hep.delay', params: {} }], [{ from: 'in:0', to: 'delay:0' }, { from: 'delay:0', to: 'out:0' }, { from: 'delay:1', to: 'out:1' }]);
  const mixed = M.insertMix(st, catalog, G.cableAfter(st, 'delay'), 'mix');
  assert.deepEqual(mixed.nodes.find((n) => n.id === 'mix').config, { branches: 2, channels: 2 });
  assert.deepEqual(M.freeInputs(mixed, 'mix'), [{ branch: 1, to: 'mix:2' }]);
  const g = Wi.connect(E.addEnd(mixed, catalog, 'in', [2]), catalog, 'in:2', 'mix:2');
  assert.ok(conns(g).includes('in:2>mix:2') && conns(g).includes('in:2>mix:3'));
});

test('a MIX on an open end becomes the new end of the chain', () => {
  const g0 = graph([{ id: 'gate', type: 'hep.gate', params: {} }], [{ from: 'in:0', to: 'gate:0' }]);
  const g = M.insertMix(g0, catalog, 'open:gate:0', 'mix');
  assert.deepEqual(conns(g), ['gate:0>mix:0', 'in:0>gate:0']);
  assert.ok(Wi.openEnds(g, catalog).some((o) => o.from === 'mix:0'));
});

test('a reamp split before an open MIX is not taken for its pair', () => {
  const tapped = Wi.tapToOut(chain(), catalog, G.cableAfter(chain(), 'gate'), [2]);
  const g = M.insertMix(tapped, catalog, G.cableAfter(tapped, 'drive'), 'mix');
  assert.equal(M.isOpenMix(g, 'mix'), true);
  assert.equal(G.pairOf(g, 'mix'), null);
});

test('removing an open MIX keeps its first branch in series and drops the rest', () => {
  const mixed = M.insertMix(chain(), catalog, G.cableAfter(chain(), 'gate'), 'mix');
  const fed = Wi.connect(E.addEnd(mixed, catalog, 'in', [1]), catalog, 'in:1', 'mix:1');
  assert.deepEqual(conns(P.remove(fed, catalog, 'mix')), ['drive:0>out:0', 'gate:0>drive:0', 'in:0>gate:0']);
});

test('an open MIX grows and loses branches', () => {
  const mixed = M.insertMix(chain(), catalog, G.cableAfter(chain(), 'gate'), 'mix');
  const fed = Wi.connect(E.addEnd(mixed, catalog, 'in', [1]), catalog, 'in:1', 'mix:1');
  const three = P.addBranch(fed, catalog, 'mix');
  assert.equal(G.branchCount(three.nodes.find((n) => n.id === 'mix')), 3);
  assert.deepEqual(M.freeInputs(three, 'mix'), [{ branch: 2, to: 'mix:2' }]);
  const back = P.removeBranch(three, catalog, 'mix', 1);
  assert.equal(G.branchCount(back.nodes.find((n) => n.id === 'mix')), 2);
  assert.ok(!conns(back).includes('in:1>mix:1'));
  assert.deepEqual(M.freeInputs(back, 'mix'), [{ branch: 1, to: 'mix:1' }]);
});

test('feedable inputs: a vocoder voice and a mix branch, with what feeds them', () => {
  const cat = new Map([...catalog, ['hep.vocoder', { type: 'hep.vocoder', inputs: 2, outputs: 2, maxChannels: 1, inputRoles: ['main', 'aux'], inputNames: ['Carrier', 'Voice'] }]]);
  const voc = graph([{ id: 'voc', type: 'hep.vocoder', params: {} }], [{ from: 'in:0', to: 'voc:0' }, { from: 'in:1', to: 'voc:1' }, { from: 'voc:0', to: 'out:0' }]);
  assert.deepEqual(M.feedable(voc, cat, 'voc'), [{ to: 'voc:1', kind: 'aux', name: 'Voice', source: { kind: 'in', port: 1 } }]);
  const mixed = M.insertMix(chain(), catalog, G.cableAfter(chain(), 'gate'), 'mix');
  assert.deepEqual(M.feedable(mixed, catalog, 'mix'), [{ to: 'mix:1', kind: 'branch', branch: 1, source: null }]);
  assert.deepEqual(M.feedable(chain(), catalog, 'gate'), []);
  assert.throws(() => Wi.connect(mixed, catalog, 'drive:0', 'mix:1'), /loop/, 'drive comes after the mix: a loop is refused');
});

test('a free branch of a split can feed a mix branch: the two close into a parallel', () => {
  const split = Wi.insertSplit(chain(), catalog, G.cableAfter(chain(), 'gate'), 2); // gate → split; branch 1 open
  const sid = split.nodes.find((n) => n.type === 'hep.split').id;
  const g = M.insertMix(split, catalog, G.cableAfter(split, 'drive'), 'mix');
  const offered = M.openSources(g, catalog, 'mix:1').map((o) => o.from);
  assert.ok(offered.includes(sid + ':1'), 'the split’s free branch is offered');
  assert.ok(!offered.includes('mix:0'), 'never the mix itself or what comes after it');
  const closed = Wi.connect(g, catalog, sid + ':1', 'mix:1');
  assert.equal(G.pairOf(closed, 'mix'), sid);
  assert.equal(M.isOpenMix(closed, 'mix'), false);
});

test('a block feeding a mix branch is named by its end', () => {
  const split = Wi.insertSplit(chain(), catalog, G.cableAfter(chain(), 'gate'), 2);
  const sid = split.nodes.find((n) => n.type === 'hep.split').id;
  const withGate = Object.assign({}, split, { nodes: split.nodes.concat([{ id: 'g2', type: 'hep.gate', params: {} }]),
    connections: split.connections.concat([{ from: sid + ':1', to: 'g2:0' }]) });
  const g = Wi.connect(M.insertMix(withGate, catalog, G.cableAfter(withGate, 'drive'), 'mix'), catalog, 'g2:0', 'mix:1');
  assert.deepEqual(M.feedable(g, catalog, 'mix'), []); // closed into a parallel: nothing left to pick
});
