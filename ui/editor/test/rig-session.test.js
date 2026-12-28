'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const S = require('../js/rig-session.js');

const graph = {
  version: 1, name: 'A', io: { inputs: 1, outputs: 2 },
  nodes: [{ id: 'drive', type: 'hep.drive', params: { drive: 5 } }, { id: 'verb', type: 'hep.reverb', params: { mix: 20 } }],
  connections: [{ from: 'in:0', to: 'drive:0' }, { from: 'drive:0', to: 'verb:0' }],
};
const live = (over) => (node, param) => ((over && over[node + '.' + param]) ?? graph.nodes.find((n) => n.id === node).params[param]);

test('fingerprint: same rig and values, same print; name and generation do not count', () => {
  const a = S.fingerprint(graph, live());
  assert.equal(S.fingerprint(Object.assign({}, graph, { name: 'B', generation: 9 }), live()), a);
  assert.notEqual(S.fingerprint(graph, live({ 'drive.drive': 6 })), a);
  const rewired = Object.assign({}, graph, { connections: graph.connections.slice(0, 1) });
  assert.notEqual(S.fingerprint(rewired, live()), a);
});

test('fingerprint: float noise from the engine is not a change', () => {
  assert.equal(S.fingerprint(graph, live({ 'drive.drive': 5.0000001 })), S.fingerprint(graph, live()));
});

test('fingerprint: assets and bypass count', () => {
  const withIr = Object.assign({}, graph, { nodes: [Object.assign({}, graph.nodes[0], { assets: { ir: 'sha256:a' } }), graph.nodes[1]] });
  assert.notEqual(S.fingerprint(withIr, live()), S.fingerprint(graph, live()));
  assert.notEqual(S.fingerprint(graph, live(), (id) => id === 'verb'), S.fingerprint(graph, live()));
});

const factory = [{ id: 'clean' }, { id: 'crunch' }, { id: 'lead' }];
const saved = ['Mine 1', 'Mine 2'];

test('step: within the list the current rig comes from, wrapping around', () => {
  assert.deepEqual(S.step({ kind: 'factory', id: 'crunch' }, factory, saved, 1), { kind: 'factory', id: 'lead' });
  assert.deepEqual(S.step({ kind: 'factory', id: 'lead' }, factory, saved, 1), { kind: 'factory', id: 'clean' });
  assert.deepEqual(S.step({ kind: 'factory', id: 'clean' }, factory, saved, -1), { kind: 'factory', id: 'lead' });
  assert.deepEqual(S.step({ kind: 'saved', name: 'Mine 2' }, factory, saved, 1), { kind: 'saved', name: 'Mine 1' });
});

test('step: an untitled rig or one no longer listed starts the factory list', () => {
  assert.deepEqual(S.step(null, factory, saved, 1), { kind: 'factory', id: 'clean' });
  assert.deepEqual(S.step(null, factory, saved, -1), { kind: 'factory', id: 'lead' });
  assert.deepEqual(S.step({ kind: 'saved', name: 'Gone' }, factory, saved, 1), { kind: 'saved', name: 'Mine 1' });
  assert.equal(S.step(null, [], [], 1), null);
});

test('identify: a loaded graph is recognised by its name, saved rigs first', () => {
  const nameOf = (rig) => rig.id.toUpperCase();
  assert.deepEqual(S.identify('Mine 1', factory, saved, nameOf), { kind: 'saved', name: 'Mine 1' });
  assert.deepEqual(S.identify('CRUNCH', factory, saved, nameOf), { kind: 'factory', id: 'crunch' });
  assert.equal(S.identify('', factory, saved, nameOf), null);
  assert.equal(S.identify('Other', factory, saved, nameOf), null);
});
