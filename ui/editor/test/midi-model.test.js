'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const M = require('../js/midi-model.js');

const t = (key, vars) => key + (vars ? ' ' + JSON.stringify(vars) : '');

const state = {
  type: 'midi',
  ports: [
    { port: 'FCB1010', connected: true, enabled: true, channel: 1 },
    { port: 'Keys', connected: false, enabled: false, channel: 0 },
  ],
  mappings: [
    { message: 'cc', number: 20, channel: 1, action: 'bypass', node: 'drive1', mode: 'toggle' },
    { message: 'pc', number: 11, action: 'rig', rig: 'Clean' },
    { message: 'cc', number: 27, action: 'param', node: 'wah1', param: 'position', range: [127, 0] },
  ],
  learning: null,
};

const gain = { type: 'hep.gain', name: 'Gain', params: [
  { id: 'gain_db', name: 'Gain', type: 'continuous', automatable: true },
  { id: 'reset', name: 'Reset', type: 'trigger', automatable: true },
  { id: 'quality', name: 'Quality', type: 'enum', automatable: false },
] };

test('settings keep ports and mappings, without the live fields', () => {
  assert.deepEqual(M.settingsOf(state).ports, [
    { port: 'FCB1010', enabled: true, channel: 1 }, { port: 'Keys', enabled: false, channel: 0 }]);
  assert.equal(M.settingsOf(state).mappings.length, 3);
  assert.equal('learning' in M.settingsOf(state), false);
});

test('changing a port or a mapping returns new settings and never mutates', () => {
  const before = JSON.stringify(state);
  const s = M.withPort(state, 'FCB1010', { channel: 0 });
  assert.equal(s.ports[0].channel, 0);
  assert.deepEqual(M.withPort(state, 'New', { enabled: false }).ports[2], { port: 'New', enabled: false, channel: 0 });
  assert.equal(M.withMapping(state, 2, { pickup: true }).mappings[2].pickup, true);
  assert.equal(M.withoutMapping(state, 0).mappings.length, 2);
  assert.equal(M.withAdded(state, { message: 'pc', number: 3, action: 'rig', rig: 'X' }).mappings.length, 4);
  assert.equal(JSON.stringify(state), before);
});

test('sources read like the pedal: program changes count from 1, notes by name', () => {
  assert.equal(M.sourceText(state.mappings[0], t), 'midi.src.cc {"number":20} · midi.src.channel {"n":1}');
  assert.equal(M.sourceText(state.mappings[1], t), 'midi.src.pc {"number":12} · midi.src.anyChannel');
  assert.equal(M.sourceText({ message: 'note', number: 60, port: 'Keys' }, t), 'midi.src.note {"name":"C4"} · midi.src.anyChannel · Keys');
  assert.equal(M.sourceText({ message: 'pc', number: 0, bank: 2, channel: 3 }, t), 'midi.src.pc {"number":1} · midi.src.bank {"n":2} · midi.src.channel {"n":3}');
  assert.equal(M.pcByte(M.pcDisplay(127)), 127);
});

test('learnable targets: bypass and automatable parameters, not triggers', () => {
  assert.deepEqual(M.targetsFor(gain).map((x) => x.id), ['@bypass', 'gain_db']);
  assert.deepEqual(M.mappingFor('n1', '@bypass', 'toggle'), { action: 'bypass', node: 'n1', mode: 'toggle' });
  assert.deepEqual(M.mappingFor('n1', 'gain_db', 'absolute'), { action: 'param', node: 'n1', param: 'gain_db' });
});

test('mappings of a block and whether a mapping has a range', () => {
  assert.equal(M.mappingsOf(state, 'wah1').length, 1);
  assert.equal(M.hasRange(state.mappings[2]), true);
  assert.equal(M.hasRange(state.mappings[0]), false);
  assert.deepEqual(M.rangeOf(state.mappings[2]), [127, 0]);
  assert.deepEqual(M.rangeOf(state.mappings[0]), [0, 127]);
});

test('activity text', () => {
  assert.equal(M.activityText({ port: 'FCB1010', message: 'cc', channel: 1, number: 7, value: 99 }, t),
    'midi.src.cc {"number":7} = 99 · midi.src.channel {"n":1} · FCB1010');
  assert.equal(M.activityText({ port: 'P', message: 'pc', channel: 2, number: 4, value: 0 }, t),
    'midi.src.pc {"number":5} · midi.src.channel {"n":2} · P');
});
