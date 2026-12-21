'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const A = require('../js/asset-model.js');

const ID1 = 'sha256:' + 'a'.repeat(64);
const ID2 = 'sha256:' + 'b'.repeat(64);
const graph = {
  version: 1, io: { inputs: 1, outputs: 1 },
  nodes: [{ id: 'ir1', type: 'hep.ir', params: { mix: 80 } }, { id: 'g', type: 'hep.gain' }],
  connections: [],
};
const list = [
  { id: ID1, kind: 'ir', name: 'B cab.wav', channels: 2, seconds: 0.5, sampleRate: 48000, metadata: {} },
  { id: ID2, kind: 'nam', name: 'amp.nam', sampleRate: 48000, metadata: { gear_make: 'Shop', gear_model: 'Lead 100', modeled_by: 'Me' } },
  { id: 'sha256:' + 'c'.repeat(64), kind: 'ir', name: 'a cab.wav', channels: 1, seconds: 0.2, sampleRate: 44100, metadata: {} },
];

test('withAsset sets and clears a slot without touching the original', () => {
  const set = A.withAsset(graph, 'ir1', 'ir', ID1);
  assert.deepEqual(set.nodes[0].assets, { ir: ID1 });
  assert.equal(set.nodes[0].params.mix, 80);
  assert.equal(graph.nodes[0].assets, undefined, 'original untouched');
  assert.equal(set.nodes[1], graph.nodes[1], 'other nodes shared');
  const cleared = A.withAsset(set, 'ir1', 'ir', null);
  assert.equal(cleared.nodes[0].assets, undefined, 'empty map removed');
  assert.throws(() => A.withAsset(graph, 'nope', 'ir', ID1));
});

test('assetOf reads the cited id', () => {
  assert.equal(A.assetOf(A.withAsset(graph, 'ir1', 'ir', ID1).nodes[0], 'ir'), ID1);
  assert.equal(A.assetOf(graph.nodes[0], 'ir'), null);
});

test('ofKind filters and sorts by name', () => {
  assert.deepEqual(A.ofKind(list, 'ir').map((a) => a.name), ['a cab.wav', 'B cab.wav']);
  assert.deepEqual(A.ofKind(list, 'nam').map((a) => a.id), [ID2]);
  assert.deepEqual(A.ofKind(undefined, 'ir'), []);
});

test('kindOfFile follows the extension, like the engine', () => {
  assert.equal(A.kindOfFile('Cab 4x12.WAV'), 'ir');
  assert.equal(A.kindOfFile('lead.nam'), 'nam');
  assert.equal(A.kindOfFile('notes.txt'), null);
});

test('summary describes an IR or a NAM model', () => {
  assert.deepEqual(A.summary(list[0]), { kind: 'ir', channels: 2, ms: 500, rateKHz: 48 });
  assert.deepEqual(A.summary(list[1]), { kind: 'nam', gear: 'Shop Lead 100', by: 'Me', rateKHz: 48 });
  assert.equal(A.summary(null), null);
});

test('base64 of bytes matches the standard encoding', () => {
  const bytes = new Uint8Array([0, 1, 2, 250, 251, 252, 253, 254, 255, 120]);
  assert.equal(A.toBase64(bytes), Buffer.from(bytes).toString('base64'));
  assert.equal(A.toBase64(new Uint8Array(0)), '');
  const big = new Uint8Array(100000).map((_, i) => i * 7);
  assert.equal(A.toBase64(big), Buffer.from(big).toString('base64'));
});
