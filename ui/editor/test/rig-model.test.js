'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const G = require('../js/graph-model.js');
const R = require('../js/rig-model.js');

const num = (id, min, max, def) => ({ id, type: 'continuous', min, max, default: def });
const catalog = new Map([
  ['hep.drive', { type: 'hep.drive', inputs: 1, outputs: 1, maxChannels: 2,
    params: [{ id: 'model', type: 'enum', enumLabels: ['Boost', 'Overdrive'], default: 1 }, num('drive', 0, 10, 5), num('level', -30, 12, 0)] }],
  ['hep.amp', { type: 'hep.amp', inputs: 1, outputs: 1, maxChannels: 2,
    params: [num('gain', 0, 10, 5), { id: 'bright', type: 'bool', min: 0, max: 1, default: 0 }] }],
  ['hep.delay', { type: 'hep.delay', inputs: 1, outputs: 2, maxChannels: 2, params: [num('time_ms', 1, 2000, 380), num('mix', 0, 100, 25)] }],
  ['hep.reverb', { type: 'hep.reverb', inputs: 1, outputs: 2, maxChannels: 2, params: [num('mix', 0, 100, 20)] }],
  ['hep.gain', { type: 'hep.gain', inputs: 1, outputs: 1, maxChannels: 2, params: [num('gain_db', -120, 24, 0)] }],
  ['hep.split', { type: 'hep.split', inputs: 1, outputs: 2, maxChannels: 2, params: [] }],
  ['hep.mix', { type: 'hep.mix', inputs: 2, outputs: 1, maxChannels: 2, params: [num('level_1', -60, 12, 0), num('level_2', -60, 12, 0)] }],
]);
const presets = { 'hep.drive': [{ id: 'clean-boost', params: { model: 'Boost', drive: 3 } }] };

const ends = (g) => g.connections.map((c) => c.from + '>' + c.to).sort();

test('a chain becomes a named graph: mono until the first stereo block, then stereo to both outputs', () => {
  const g = R.build({ id: 'x', chain: [['drive', { drive: 7 }], 'amp', 'delay', 'reverb'] }, catalog, presets, 'My Rig');
  assert.equal(g.name, 'My Rig');
  assert.deepEqual(g.io, { inputs: 1, outputs: 2 });
  assert.deepEqual(g.nodes.map((n) => n.id), ['drive', 'amp', 'delay', 'reverb']);
  assert.deepEqual(ends(g), ['amp:0>delay:0', 'delay:0>reverb:0', 'delay:1>reverb:1', 'drive:0>amp:0', 'in:0>drive:0',
    'reverb:0>out:0', 'reverb:1>out:1'].sort());
  assert.deepEqual(g.nodes[0].params, { drive: 7 });
});

test('a mono chain feeds both outputs', () => {
  const g = R.build({ id: 'x', chain: ['drive', 'amp'] }, catalog, presets, 'Mono');
  assert.ok(ends(g).includes('amp:0>out:0'));
  assert.ok(ends(g).includes('amp:0>out:1'));
});

test('params come from a factory preset, overridden; enums by label, bools as 0/1', () => {
  const g = R.build({ id: 'x', chain: [{ t: 'drive', preset: 'clean-boost', p: { level: 3 } }, ['amp', { bright: true }]] }, catalog, presets, 'P');
  assert.deepEqual(g.nodes[0].params, { model: 0, drive: 3, level: 3 });
  assert.deepEqual(g.nodes[1].params, { bright: 1 });
});

test('a tempo goes with the graph', () => {
  assert.equal(R.build({ id: 'x', tempo: 96, chain: ['amp'] }, catalog, presets, 'T').tempo, 96);
});

test('parallel branches: blocks go in each branch, the mix gets its levels, the chain goes on after it', () => {
  const g = R.build({ id: 'x', chain: ['amp', { par: [['delay'], ['reverb']], levels: [0, -3] }, 'drive'] }, catalog, presets, 'Par');
  const split = g.nodes.find((n) => n.type === 'hep.split');
  const mix = g.nodes.find((n) => n.type === 'hep.mix');
  assert.equal(G.branchCount(split), 2);
  assert.deepEqual(mix.params, { level_2: -3 });
  const cables = G.cables(g);
  assert.ok(cables.some((c) => c.from === split.id && c.fromBranch === 0 && c.to === 'delay'));
  assert.ok(cables.some((c) => c.from === split.id && c.fromBranch === 1 && c.to === 'reverb'));
  assert.ok(cables.some((c) => c.from === mix.id && c.to === 'drive'));
  assert.ok(cables.some((c) => c.from === 'drive' && c.to === 'out'));
});

test('an empty branch stays a clean path', () => {
  const g = R.build({ id: 'x', chain: [{ par: [[], ['reverb']] }] }, catalog, presets, 'Dry');
  const split = g.nodes.find((n) => n.type === 'hep.split');
  assert.ok(G.cables(g).some((c) => c.from === split.id && c.fromBranch === 0 && c.to === G.pairOf(g, split.id)));
});

test('repeated types get distinct ids', () => {
  const g = R.build({ id: 'x', chain: ['drive', 'drive', 'amp'] }, catalog, presets, 'Two');
  assert.deepEqual(g.nodes.map((n) => n.id), ['drive', 'drive2', 'amp']);
});

test('mistakes are reported with the rig and block', () => {
  assert.throws(() => R.build({ id: 'r1', chain: ['nope'] }, catalog, presets, 'N'), /r1.*hep\.nope/);
  assert.throws(() => R.build({ id: 'r2', chain: [['drive', { colour: 1 }]] }, catalog, presets, 'N'), /r2.*colour/);
  assert.throws(() => R.build({ id: 'r3', chain: [['drive', { model: 'Fuzz' }]] }, catalog, presets, 'N'), /r3.*model.*Fuzz/);
  assert.throws(() => R.build({ id: 'r4', chain: [['drive', { drive: 11 }]] }, catalog, presets, 'N'), /r4.*drive/);
  assert.throws(() => R.build({ id: 'r5', chain: [{ t: 'drive', preset: 'missing' }] }, catalog, presets, 'N'), /r5.*missing/);
  assert.throws(() => R.build({ id: 'r6', chain: [] }, catalog, presets, 'N'), /r6/);
});

test('summary lists the block types in order, parallels as groups', () => {
  assert.deepEqual(R.summary({ chain: ['drive', { par: [['delay'], ['reverb']] }, ['amp', {}]] }),
    ['hep.drive', ['hep.delay', 'hep.reverb'], 'hep.amp']);
});

test('a trim adds an output gain block at the end of the chain', () => {
  const g = R.build({ id: 'x', trim: -4.5, chain: ['drive', 'delay'] }, catalog, presets, 'Trim');
  const last = g.nodes[g.nodes.length - 1];
  assert.equal(last.type, 'hep.gain');
  assert.deepEqual(last.params, { gain_db: -4.5 });
  assert.ok(ends(g).includes(last.id + ':1>out:1'));
  assert.equal(R.build({ id: 'x', trim: 0, chain: ['drive'] }, catalog, presets, 'No').nodes.length, 1);
  assert.deepEqual(R.summary({ trim: 3, chain: ['drive'] }), ['hep.drive']);
});

test('paths: each runs from its own input to its own output (four-cable method)', () => {
  const rig = { id: '4cm', paths: [{ in: 0, out: 0, chain: ['drive'] }, { in: 1, out: 1, chain: ['drive', 'delay'] }] };
  const g = R.build(rig, catalog, presets, '4CM');
  assert.deepEqual(g.io, { inputs: 2, outputs: 2 });
  assert.deepEqual(g.nodes.map((n) => n.id), ['drive', 'drive2', 'delay']);
  const e = ends(g);
  assert.ok(e.includes('in:0>drive:0') && e.includes('drive:0>out:0'));
  assert.ok(e.includes('in:1>drive2:0') && e.includes('drive2:0>delay:0') && e.includes('delay:0>out:1'));
  assert.ok(!e.some((x) => x.startsWith('drive:') && x.endsWith('out:1')), 'a mono path keeps to its own output');
  assert.ok(!e.includes('delay:1>out:0'), 'a stereo block on an odd output does not take the other path');
});

test('a built rig records its IN and OUT (ADR-0007)', () => {
  const chain = R.build({ id: 'c', chain: ['drive', 'delay'] }, catalog, presets, 'C');
  assert.deepEqual(chain.ui.rig, { version: 1, ends: [{ kind: 'in', ports: [0] }, { kind: 'out', ports: [0, 1] }] });
  const four = R.build({ id: '4cm', paths: [{ in: 0, out: 2, chain: ['drive'] }, { in: 1, out: [0, 1], chain: ['reverb'] }] }, catalog, presets, '4CM');
  assert.deepEqual(four.ui.rig.ends, [
    { kind: 'in', ports: [0] }, { kind: 'out', ports: [2] }, { kind: 'in', ports: [1] }, { kind: 'out', ports: [0, 1] },
  ]);
});

test('paths: a stereo output pair takes both sides; summary joins the paths', () => {
  const rig = { id: 'st', paths: [{ in: 0, out: 0, chain: ['drive'] }, { in: 1, out: [2, 3], chain: ['reverb'] }] };
  const g = R.build(rig, catalog, presets, 'Stereo return');
  assert.deepEqual(g.io, { inputs: 2, outputs: 4 });
  assert.ok(ends(g).includes('reverb:0>out:2') && ends(g).includes('reverb:1>out:3'));
  assert.deepEqual(R.summary(rig), ['hep.drive', 'hep.reverb']);
  assert.throws(() => R.build({ id: 'bad', paths: [{ in: 0, out: 0, chain: ['drive'] }, { in: 0, out: 1, chain: ['amp'] }] }, catalog, presets, 'B'), /bad.*input 1/);
});
