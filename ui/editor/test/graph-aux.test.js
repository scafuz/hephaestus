'use strict';
// Auxiliary inputs (a vocoder's voice, a key input) are not the right side of a stereo pair.
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const G = require('../js/graph-model.js');
globalThis.HepGraph = G;
const W = require('../js/graph-width.js');

const catalog = new Map([
  ['hep.drive', { type: 'hep.drive', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.chorus', { type: 'hep.chorus', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.delay', { type: 'hep.delay', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.flanger', { type: 'hep.flanger', inputs: 2, outputs: 2, maxChannels: 1, inputRoles: ['main', 'main'] }],
  ['hep.vocoder', { type: 'hep.vocoder', inputs: 2, outputs: 2, maxChannels: 1, inputRoles: ['main', 'aux'] }],
]);

const conns = (g) => g.connections.map((c) => c.from + '>' + c.to).sort();
const graph = (nodes, connections) => Object.freeze({ version: 1, io: { inputs: 2, outputs: 2 }, nodes, connections });

// in:0 → drive → out:0
const mono = () => graph([{ id: 'drive', type: 'hep.drive', params: {} }],
  [{ from: 'in:0', to: 'drive:0' }, { from: 'drive:0', to: 'out:0' }]);

// in:0 (guitar) → vocoder carrier, in:1 (mic) → vocoder voice, vocoder → out L/R
const vocoded = () => graph([{ id: 'voc', type: 'hep.vocoder', params: {} }], [
  { from: 'in:0', to: 'voc:0' }, { from: 'in:1', to: 'voc:1' },
  { from: 'voc:0', to: 'out:0' }, { from: 'voc:1', to: 'out:1' },
]);

test('main inputs leave out the auxiliary ones', () => {
  assert.equal(G.mainInputs(catalog.get('hep.vocoder')), 1);
  assert.equal(G.mainInputs(catalog.get('hep.flanger')), 2);
  assert.equal(G.mainInputs(catalog.get('hep.drive')), 1); // no roles: every input is main
  assert.equal(G.isAux(catalog.get('hep.vocoder'), 1), true);
  assert.equal(G.isAux(catalog.get('hep.vocoder'), 0), false);
  assert.equal(G.isAux(catalog.get('hep.drive'), 0), false);
});

test('a vocoder turns a mono carrier into stereo', () => {
  assert.equal(G.capability(catalog.get('hep.vocoder')), 'monoToStereo');
});

test('a vocoder dropped on a cable takes it on its carrier only', () => {
  const key = G.cableAfter(mono(), 'drive');
  const next = G.insertNode(mono(), catalog, key, 'hep.vocoder', 'voc');
  assert.ok(next.connections.some((c) => c.from === 'drive:0' && c.to === 'voc:0'));
  assert.ok(!next.connections.some((c) => c.to === 'voc:1'), 'the voice input stays free');
});

test('on a stereo cable a vocoder still leaves its voice free', () => {
  const g = graph([{ id: 'chorus', type: 'hep.chorus', params: {} }], [
    { from: 'in:0', to: 'chorus:0' }, { from: 'chorus:0', to: 'out:0' }, { from: 'chorus:1', to: 'out:1' },
  ]);
  const next = G.insertNode(g, catalog, G.cableAfter(g, 'chorus'), 'hep.vocoder', 'voc');
  assert.ok(!next.connections.some((c) => c.to === 'voc:1'));
  assert.ok(next.connections.some((c) => c.from === 'chorus:0' && c.to === 'voc:0'));
});

test('a guitar and a mic into a vocoder are not a stereo input', () => {
  assert.equal(G.channelMode(vocoded(), catalog, 'voc').mode, 'monoToStereo');
});

test('a block turning stereo before a vocoder never feeds its voice', () => {
  // in:0 → drive → voc carrier; in:1 → voc voice. A chorus after the drive makes the chain stereo.
  const g = graph([{ id: 'drive', type: 'hep.drive', params: {} }, { id: 'voc', type: 'hep.vocoder', params: {} }], [
    { from: 'in:0', to: 'drive:0' }, { from: 'drive:0', to: 'voc:0' }, { from: 'in:1', to: 'voc:1' },
    { from: 'voc:0', to: 'out:0' }, { from: 'voc:1', to: 'out:1' },
  ]);
  const next = G.insertNode(g, catalog, G.cableAfter(g, 'drive'), 'hep.chorus', 'chorus');
  assert.deepEqual(next.connections.filter((c) => c.to === 'voc:1').map((c) => c.from), ['in:1']);
});

test('removing a vocoder bridges its carrier, never its voice', () => {
  const next = G.removeNode(vocoded(), catalog, 'voc');
  assert.deepEqual(conns(next), ['in:0>out:0', 'in:0>out:1']);
});

test('a vocoder cannot be switched to a stereo input', () => {
  const w = W.widthOf(vocoded(), catalog, 'voc');
  assert.equal(w.input, 'mono');
  assert.equal(w.canStereoIn, false);
});

test('a real stereo pair of main inputs is still stereo', () => {
  const g = graph([{ id: 'fl', type: 'hep.flanger', params: {} }], [
    { from: 'in:0', to: 'fl:0' }, { from: 'in:1', to: 'fl:1' }, { from: 'fl:0', to: 'out:0' }, { from: 'fl:1', to: 'out:1' },
  ]);
  assert.equal(G.channelMode(g, catalog, 'fl').mode, 'stereo');
});

test('a cable into an auxiliary input is a cable of its own', () => {
  const list = G.cables(vocoded(), catalog);
  const into = list.filter((c) => c.to === 'voc');
  assert.equal(into.length, 2);
  const aux = into.find((c) => c.edges.some((e) => e.to === 'voc:1'));
  assert.equal(aux.edges.length, 1);
  assert.equal(aux.aux, true);
  // dropping a block on the guitar's cable leaves the mic alone
  const main = into.find((c) => !c.aux);
  const next = G.insertNode(vocoded(), catalog, main.key, 'hep.drive', 'drive');
  assert.deepEqual(next.connections.filter((c) => c.to === 'voc:1').map((c) => c.from), ['in:1']);
  assert.ok(next.connections.some((c) => c.from === 'in:0' && c.to === 'drive:0'));
});
