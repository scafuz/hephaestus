'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const G = require('../js/graph-model.js');
const P = require('../js/graph-parallel.js');

const catalog = new Map([
  ['hep.drive', { type: 'hep.drive', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.comp', { type: 'hep.comp', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.chorus', { type: 'hep.chorus', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.split', { type: 'hep.split', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.mix', { type: 'hep.mix', inputs: 2, outputs: 1, maxChannels: 2 }],
]);

const conns = (g) => g.connections.map((c) => c.from + '>' + c.to).sort();

// in → drive → out (mono)
const mono = () => ({
  version: 1, io: { inputs: 1, outputs: 1 },
  nodes: [{ id: 'drive', type: 'hep.drive', params: { drive: 5 } }],
  connections: [{ from: 'in:0', to: 'drive:0' }, { from: 'drive:0', to: 'out:0' }],
});

// in → drive (stereo) → out L/R
const stereo = () => ({
  version: 1, io: { inputs: 2, outputs: 2 },
  nodes: [{ id: 'drive', type: 'hep.drive', params: {} }],
  connections: [{ from: 'in:0', to: 'drive:0' }, { from: 'in:1', to: 'drive:1' },
    { from: 'drive:0', to: 'out:0' }, { from: 'drive:1', to: 'out:1' }],
});

/** mono rig with a 2-branch parallel after drive: drive → split → {∅, ∅} → mix → out */
const withParallel = () => P.insertParallel(mono(), catalog, 'drive>out');

test('insertParallel puts split and mix on a mono cable, branches empty', () => {
  const g = withParallel();
  const split = g.nodes.find((n) => n.type === P.SPLIT);
  const mix = g.nodes.find((n) => n.type === P.MIX);
  assert.deepEqual(split.config, { branches: 2, channels: 1 });
  assert.deepEqual(mix.config, { branches: 2, channels: 1 });
  assert.deepEqual(conns(g), ['drive:0>split:0', 'in:0>drive:0', 'mix:0>out:0', 'split:0>mix:0', 'split:1>mix:1'].sort());
  assert.equal(P.pairOf(g, 'split'), 'mix');
  assert.equal(P.pairOf(g, 'mix'), 'split');
});

test('a stereo cable gets a stereo parallel (ports branch*2 + side)', () => {
  const g = P.insertParallel(stereo(), catalog, 'drive>out', 3);
  assert.deepEqual(g.nodes.find((n) => n.id === 'split').config, { branches: 3, channels: 2 });
  assert.deepEqual(conns(g).filter((c) => c.startsWith('split')),
    ['split:0>mix:0', 'split:1>mix:1', 'split:2>mix:2', 'split:3>mix:3', 'split:4>mix:4', 'split:5>mix:5']);
  assert.deepEqual(conns(g).filter((c) => !c.startsWith('split') && !c.startsWith('in')),
    ['drive:0>split:0', 'drive:1>split:1', 'mix:0>out:0', 'mix:1>out:1']);
});

test('each branch is its own cable, so blocks can be dropped on one branch', () => {
  const g = withParallel();
  const keys = G.cables(g).map((c) => c.key);
  assert.ok(keys.includes('split#0>mix#0'));
  assert.ok(keys.includes('split#1>mix#1'));
  const cable = G.cables(g).find((c) => c.key === 'split#1>mix#1');
  assert.equal(cable.fromBranch, 1);
  assert.equal(cable.toBranch, 1);
  const g2 = G.insertNode(g, catalog, 'split#1>mix#1', 'hep.comp', 'comp');
  assert.deepEqual(conns(g2).filter((c) => c.includes('comp')), ['comp:0>mix:1', 'split:1>comp:0']);
  assert.ok(conns(g2).includes('split:0>mix:0'), 'the other branch is untouched');
});

test('moveNode takes a block with its settings onto another cable', () => {
  const g = P.moveNode(withParallel(), catalog, 'drive', 'split#1>mix#1');
  assert.deepEqual(g.nodes.find((n) => n.id === 'drive').params, { drive: 5 });
  assert.deepEqual(conns(g), ['drive:0>mix:1', 'in:0>split:0', 'mix:0>out:0', 'split:0>mix:0', 'split:1>drive:0'].sort());
});

test('moveNode onto its own cables changes nothing; routing nodes do not move', () => {
  const g = withParallel();
  assert.equal(P.moveNode(g, catalog, 'drive', 'drive>split#0'), g);
  assert.equal(P.moveNode(g, catalog, 'drive', 'in>drive'), g);
  assert.throws(() => P.moveNode(g, catalog, 'split', 'in>drive'), /routing/);
});

test('addBranch adds an empty branch to split and mix; at most 8', () => {
  const g = P.addBranch(withParallel(), catalog, 'split');
  assert.equal(g.nodes.find((n) => n.id === 'split').config.branches, 3);
  assert.equal(g.nodes.find((n) => n.id === 'mix').config.branches, 3);
  assert.ok(conns(g).includes('split:2>mix:2'));
  let h = g;
  for (let i = 0; i < 5; i++) h = P.addBranch(h, catalog, 'mix');
  assert.equal(h.nodes.find((n) => n.id === 'split').config.branches, 8);
  assert.throws(() => P.addBranch(h, catalog, 'split'), (e) => e.i18n === 'graph.maxBranches');
});

test('removeBranch deletes its blocks and renumbers the later branches', () => {
  let g = P.addBranch(withParallel(), catalog, 'split');
  g = G.insertNode(g, catalog, 'split#1>mix#1', 'hep.comp', 'comp');
  g = G.insertNode(g, catalog, 'split#2>mix#2', 'hep.chorus', 'chorus');
  const h = P.removeBranch(g, catalog, 'split', 1);
  assert.equal(h.nodes.some((n) => n.id === 'comp'), false);
  assert.equal(h.nodes.find((n) => n.id === 'mix').config.branches, 2);
  // the chorus keeps the mix stereo: its branch (now 1) sits on mix ports 2/3
  assert.deepEqual(conns(h).filter((c) => c.includes('chorus')), ['chorus:0>mix:2', 'chorus:1>mix:3', 'split:1>chorus:0']);
});

test('the mix level of later branches follows them when one is removed', () => {
  let g = P.addBranch(withParallel(), catalog, 'split');
  g = Object.assign({}, g, { nodes: g.nodes.map((n) => (n.id === 'mix' ? Object.assign({}, n, { params: { level_1: -3, level_2: -6, level_3: -9 } }) : n)) });
  const h = P.removeBranch(g, catalog, 'split', 1);
  assert.deepEqual(h.nodes.find((n) => n.id === 'mix').params, { level_1: -3, level_2: -9 });
});

test('removing a branch of two, or the split or mix, dissolves the parallel keeping every block in series', () => {
  let g = withParallel();
  g = G.insertNode(g, catalog, 'split#0>mix#0', 'hep.comp', 'comp');
  g = G.insertNode(g, catalog, 'split#1>mix#1', 'hep.chorus', 'chorus');
  const viaBranch = P.removeBranch(g, catalog, 'split', 1);
  assert.deepEqual(conns(viaBranch), ['comp:0>out:0', 'drive:0>comp:0', 'in:0>drive:0']);
  const viaSplit = P.dissolve(g, catalog, 'split');
  assert.equal(viaSplit.nodes.some((n) => n.type === P.SPLIT || n.type === P.MIX), false);
  assert.deepEqual(conns(viaSplit), ['chorus:0>out:0', 'comp:0>chorus:0', 'drive:0>comp:0', 'in:0>drive:0']);
  assert.deepEqual(conns(P.dissolve(g, catalog, 'mix')), conns(viaSplit));
});

test('dissolving an empty parallel restores the cable', () => {
  assert.deepEqual(conns(P.dissolve(withParallel(), catalog, 'split')), conns(mono()));
});

test('remove() routes routing nodes to dissolve and others to removeNode', () => {
  const g = withParallel();
  assert.deepEqual(conns(P.remove(g, catalog, 'mix')), conns(mono()));
  assert.deepEqual(conns(P.remove(g, catalog, 'drive')), ['in:0>split:0', 'mix:0>out:0', 'split:0>mix:0', 'split:1>mix:1']);
});

test('nested parallels pair split and mix correctly', () => {
  let g = withParallel();
  g = P.insertParallel(g, catalog, 'split#1>mix#1');
  const inner = g.nodes.filter((n) => n.type === P.SPLIT).map((n) => n.id);
  assert.deepEqual(inner.sort(), ['split', 'split2']);
  assert.equal(P.pairOf(g, 'split'), 'mix');
  assert.equal(P.pairOf(g, 'split2'), 'mix2');
  assert.equal(P.pairOf(g, 'mix2'), 'split2');
  const h = P.removeBranch(g, catalog, 'split', 1);
  assert.deepEqual(h.nodes.map((n) => n.id), ['drive'], 'the nested parallel goes with its branch');
});

test('stereo reaching a mono parallel makes split and mix stereo, branches included', () => {
  let g = withParallel();
  g = G.insertNode(g, catalog, 'split#0>mix#0', 'hep.comp', 'comp');
  // a chorus before the parallel turns the line stereo
  const h = G.insertNode(g, catalog, 'drive>split#0', 'hep.chorus', 'chorus');
  assert.equal(h.nodes.find((n) => n.id === 'split').config.channels, 2);
  assert.equal(h.nodes.find((n) => n.id === 'mix').config.channels, 2);
  assert.deepEqual(conns(h).filter((c) => c.startsWith('split') || c.endsWith('split:0') || c.endsWith('split:1')).sort(),
    ['chorus:0>split:0', 'chorus:1>split:1', 'split:0>comp:0', 'split:1>comp:1', 'split:2>mix:2', 'split:3>mix:3'].sort());
  assert.deepEqual(conns(h).filter((c) => c.startsWith('comp') || c.startsWith('mix')).sort(),
    ['comp:0>mix:0', 'comp:1>mix:1', 'mix:0>out:0'].sort());
});

// --- a branch turning stereo after the parallel was placed ------------------------

const configOf = (g, id) => g.nodes.find((n) => n.id === id).config;

test('a mono→stereo block put on a branch makes the mix stereo (the split stays mono)', () => {
  const g = G.insertNode(withParallel(), catalog, 'split#1>mix#1', 'hep.chorus', 'chorus');
  assert.equal(configOf(g, 'split').channels, 1);
  assert.equal(configOf(g, 'mix').channels, 2);
  assert.deepEqual(conns(g), ['chorus:0>mix:2', 'chorus:1>mix:3', 'drive:0>split:0', 'in:0>drive:0', 'mix:0>out:0',
    'split:0>mix:0', 'split:0>mix:1', 'split:1>chorus:0'].sort(), 'the mono branch feeds both sides of its pair');
});

test('the stereo mix carries its right side on downstream', () => {
  const g0 = P.insertParallel(mono(), catalog, 'in>drive'); // split → {∅, ∅} → mix → drive → out
  const g = G.insertNode(g0, catalog, 'split#0>mix#0', 'hep.chorus', 'chorus');
  assert.ok(conns(g).includes('mix:1>drive:1'), 'drive now runs on two channels');
});

test('removing the block that made the mix stereo makes it mono again, downstream too', () => {
  const g0 = P.insertParallel(mono(), catalog, 'in>drive');
  const g = P.remove(G.insertNode(g0, catalog, 'split#1>mix#1', 'hep.chorus', 'chorus'), catalog, 'chorus');
  assert.equal(configOf(g, 'mix').channels, 1);
  assert.deepEqual(conns(g), conns(g0));
});

test('the mix stays stereo while another branch is still stereo', () => {
  let g = G.insertNode(withParallel(), catalog, 'split#0>mix#0', 'hep.chorus', 'c0');
  g = G.insertNode(g, catalog, 'split#1>mix#1', 'hep.chorus', 'c1');
  g = P.remove(g, catalog, 'c1');
  assert.equal(configOf(g, 'mix').channels, 2);
  assert.ok(conns(g).includes('c0:1>mix:1'));
});

test('moving a stereo block out of a branch narrows the mix back', () => {
  const g0 = G.insertNode(withParallel(), catalog, 'split#1>mix#1', 'hep.chorus', 'chorus');
  const g = P.moveNode(g0, catalog, 'chorus', 'mix#0>out'); // after the parallel: the branches are mono again
  assert.equal(configOf(g, 'mix').channels, 1);
  assert.ok(!conns(g).some((c) => c.startsWith('split') && c.endsWith('mix:2')));
});

test('a new branch on a stereo mix fed by a mono split feeds both sides of its pair', () => {
  const g = P.addBranch(G.insertNode(withParallel(), catalog, 'split#1>mix#1', 'hep.chorus', 'chorus'), catalog, 'split');
  assert.ok(conns(g).includes('split:2>mix:4') && conns(g).includes('split:2>mix:5'));
});

test('removing the stereo branch narrows the mix; later branches move down by the mix width', () => {
  let g = P.addBranch(withParallel(), catalog, 'split');
  g = G.insertNode(g, catalog, 'split#1>mix#1', 'hep.chorus', 'chorus');
  const h = P.removeBranch(g, catalog, 'split', 1);
  assert.equal(configOf(h, 'mix').channels, 1);
  assert.deepEqual(conns(h).filter((c) => c.includes('mix:')).sort(), ['mix:0>out:0', 'split:0>mix:0', 'split:1>mix:1']);
});
