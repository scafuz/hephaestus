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

// ---- library (file manager) ----------------------------------------------------

const lib = [
  { id: 'a', kind: 'ir', name: 'Vox SM57 Thin.wav', collection: 'Celestion VOX', category: 'cabinets/guitar/4x12', sampleRate: 48000, channels: 1, seconds: 0.5 },
  { id: 'b', kind: 'ir', name: 'Orange 121.wav', collection: 'Celestion Orange', category: 'cabinets/guitar/2x12', sampleRate: 48000, channels: 1, seconds: 0.5 },
  { id: 'c', kind: 'ir', name: 'Hall.wav', collection: '', category: '', sampleRate: 48000, channels: 2, seconds: 2 },
  { id: 'd', kind: 'nam', name: 'Lead.nam', collection: '', category: '', sampleRate: 48000, metadata: {} },
  { id: 'e', kind: 'ir', name: 'Vox SM57 Dark.wav', collection: 'Celestion VOX', category: 'cabinets/guitar/4x12', sampleRate: 48000, channels: 1, seconds: 0.5 },
];
const tree = ['cabinets', 'cabinets/guitar', 'cabinets/guitar/2x12', 'cabinets/guitar/4x12', 'reverbs', 'reverbs/halls'];

test('treeOf gives depth and last segment, in order', () => {
  assert.deepEqual(A.treeOf(tree).slice(0, 3), [
    { path: 'cabinets', depth: 0, segment: 'cabinets' },
    { path: 'cabinets/guitar', depth: 1, segment: 'guitar' },
    { path: 'cabinets/guitar/2x12', depth: 2, segment: '2x12' },
  ]);
});

test('counts include every ancestor, all files and the unfiled ones', () => {
  const c = A.counts(lib, 'ir');
  assert.equal(c.get('cabinets'), 3);
  assert.equal(c.get('cabinets/guitar/4x12'), 2);
  assert.equal(c.get(A.ALL), 4);
  assert.equal(c.get(A.UNFILED), 1);
  assert.equal(c.get('reverbs'), undefined);
});

test('filter by branch, unfiled and words of name or collection', () => {
  const ids = (f) => A.filter(lib, f).map((a) => a.id);
  assert.deepEqual(ids({ kind: 'ir', category: 'cabinets/guitar' }), ['b', 'e', 'a']);
  assert.deepEqual(ids({ kind: 'ir', category: A.UNFILED }), ['c']);
  assert.deepEqual(ids({ kind: 'ir', category: A.ALL, query: 'vox dark' }), ['e']);
  assert.deepEqual(ids({ kind: 'ir', category: A.ALL, query: 'orange' }), ['b']);
  assert.deepEqual(ids({ kind: 'nam', category: A.ALL }), ['d']);
  assert.deepEqual(ids({ kind: 'ir', category: 'cabinets/guitar/4' }), [], 'whole segments only');
});

test('byCollection groups and sorts; files without one come last', () => {
  const groups = A.byCollection(A.filter(lib, { kind: 'ir', category: A.ALL }));
  assert.deepEqual(groups.map((g) => g.collection), ['Celestion Orange', 'Celestion VOX', '']);
  assert.deepEqual(groups[1].items.map((a) => a.id), ['e', 'a']);
});

test('shortName drops the extension; sparkline draws the stored curve', () => {
  assert.equal(A.shortName('Vox SM57 Thin.wav'), 'Vox SM57 Thin');
  assert.equal(A.shortName('model.nam'), 'model');
  const d = A.sparkline({ db: [0, -10, -20, -30] }, 90, 30);
  assert.match(d, /^M0\.0 0\.0 L30\.0 /);
  assert.equal(A.sparkline(null, 90, 30), '');
});
