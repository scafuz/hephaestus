'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const M = require('../js/preset-model.js');

const delay = {
  type: 'hep.delay',
  params: [
    { id: 'model', type: 'enum', min: 0, max: 2, default: 0, enumLabels: ['Digital', 'Tape', 'Analog'] },
    { id: 'time_ms', type: 'continuous', min: 1, max: 2000, default: 350 },
    { id: 'mix', type: 'continuous', min: 0, max: 100, default: 25 },
    { id: 'sync', type: 'bool', min: 0, max: 1, default: 0 },
    { id: 'clear', type: 'trigger', min: 0, max: 1, default: 0 },
  ],
};
// The editor's translated copy keeps the engine labels as enumKeys.
const localized = Object.assign({}, delay, { params: delay.params.map((p) => (p.id === 'model' ? Object.assign({}, p, { enumKeys: p.enumLabels, enumLabels: ['Digitale', 'Nastro', 'Analogico'] }) : p)) });

test('resolve: defaults plus overrides, labels and bools as numbers, triggers left out', () => {
  const v = M.resolve(localized, { params: { model: 'Tape', time_ms: 110, sync: true } });
  assert.deepEqual(v, { model: 1, time_ms: 110, mix: 25, sync: 1 });
});

test('resolve: values are clamped and unknown params or labels ignored', () => {
  const v = M.resolve(delay, { params: { time_ms: 99999, bogus: 3, model: 'Nope' } });
  assert.deepEqual(v, { model: 0, time_ms: 2000, mix: 25, sync: 0 });
});

test('resolve: params a preset keeps are left as they are (neither sent nor compared)', () => {
  const preset = { params: { mix: 40 }, keep: ['model', 'sync'] };
  assert.deepEqual(M.resolve(delay, preset), { time_ms: 350, mix: 40 });
  const values = { model: 2, time_ms: 350, mix: 40, sync: 1 };
  assert.equal(M.matches(delay, (id) => values[id], preset), true);
});

test('capture: every value of the block, as numbers', () => {
  const now = { model: 2, time_ms: 420, mix: 30, sync: 0, clear: 1 };
  assert.deepEqual(M.capture(delay, (id) => now[id]), { model: 2, time_ms: 420, mix: 30, sync: 0 });
});

test('matches: tolerant to float noise, false on any difference', () => {
  const p = { params: { time_ms: 110 } };
  const vals = { model: 0, time_ms: 110.0000001, mix: 25, sync: 0 };
  assert.equal(M.matches(delay, (id) => vals[id], p), true);
  assert.equal(M.matches(delay, (id) => (id === 'mix' ? 26 : vals[id]), p), false);
});

test('matches: a user preset with files matches only with the same files', () => {
  const ir = { type: 'hep.ir', params: [{ id: 'mix', type: 'continuous', min: 0, max: 100, default: 100 }] };
  const p = { params: { mix: 100 }, assets: { ir: 'sha256:a' } };
  assert.equal(M.matches(ir, () => 100, p, { ir: 'sha256:a' }), true);
  assert.equal(M.matches(ir, () => 100, p, { ir: 'sha256:b' }), false);
  assert.equal(M.matches(ir, () => 100, p, {}), false);
});

test('entries: factory first in their order, then the user presets; keys never collide', () => {
  const factory = { 'hep.delay': [{ id: 'slap', params: { time_ms: 110 } }] };
  const user = { 'hep.delay': [{ name: 'slap', params: { time_ms: 120 } }] };
  const list = M.entries('hep.delay', factory, user, (type, id) => id.toUpperCase());
  assert.deepEqual(list.map((e) => [e.key, e.name, e.user]), [['f:slap', 'SLAP', false], ['u:slap', 'slap', true]]);
  assert.deepEqual(M.entries('hep.gain', factory, user, (t, id) => id), []);
});

test('changes: only the params that differ from the current values', () => {
  const now = { model: 0, time_ms: 350, mix: 25, sync: 0 };
  assert.deepEqual(M.changes({ model: 1, time_ms: 350, mix: 30, sync: 0 }, (id) => now[id]), [['model', 1], ['mix', 30]]);
});

test('assetsDiffer: same set of files in any order', () => {
  assert.equal(M.assetsDiffer(undefined, {}), false);
  assert.equal(M.assetsDiffer({ ir: 'a' }, { ir: 'a' }), false);
  assert.equal(M.assetsDiffer({ ir: 'a' }, { ir: 'b' }), true);
  assert.equal(M.assetsDiffer({ ir: 'a' }, {}), true);
});

test('validName: 1 to 64 characters after trimming, no control characters', () => {
  assert.equal(M.validName('  My Lead '), 'My Lead');
  assert.equal(M.validName('   '), null);
  assert.equal(M.validName('x'.repeat(65)), null);
  assert.equal(M.validName('a\tb'), null);
});

const strip = {
  type: 'hep.strip',
  params: [
    { id: 'trim', type: 'continuous', min: -24, max: 24, default: 0 },
    { id: 'hpf', type: 'continuous', min: 20, max: 400, default: 20 },
    { id: 'comp', type: 'bool', min: 0, max: 1, default: 0 },
    { id: 'fader', type: 'continuous', min: -90, max: 10, default: 0 },
    { id: 'pan', type: 'continuous', min: -100, max: 100, default: 0 },
    { id: 'mute', type: 'bool', min: 0, max: 1, default: 0 },
    { id: 'main', type: 'bool', min: 0, max: 1, default: 1 },
    { id: 'sub3', type: 'bool', min: 0, max: 1, default: 0 },
    { id: 'send2', type: 'continuous', min: -90, max: 10, default: -90 },
    { id: 'send2_pre', type: 'bool', min: 0, max: 1, default: 0 },
  ],
};

test('resolve: a console preset is the sound only, never where the channel sits in the mix', () => {
  assert.deepEqual(M.resolve(strip, { params: { hpf: 100, comp: true } }), { hpf: 100, comp: 1 });
  const desk = { trim: 12, hpf: 100, comp: 1, fader: -6, pan: 40, mute: 1, main: 0, sub3: 1, send2: -10, send2_pre: 1 };
  assert.equal(M.matches(strip, (id) => desk[id], { params: { hpf: 100, comp: true } }), true);
  assert.deepEqual(M.capture(strip, (id) => desk[id]), { hpf: 100, comp: 1 });
});

test('resolve: the caller can keep more params (a LIVE FX return keeps its mix)', () => {
  const preset = { params: { time_ms: 110, mix: 20 } };
  assert.deepEqual(M.resolve(delay, preset, ['mix']), { model: 0, time_ms: 110, sync: 0 });
  const now = { model: 0, time_ms: 110, mix: 100, sync: 0 };
  assert.equal(M.matches(delay, (id) => now[id], preset, undefined, ['mix']), true);
  assert.deepEqual(M.capture(delay, (id) => now[id], ['mix']), { model: 0, time_ms: 110, sync: 0 });
});

test('entries: mixer-desk presets form their own group, first when asked', () => {
  const factory = { 'hep.comp': [{ id: 'lead', params: {} }, { id: 'vocal', desk: true, params: {} }] };
  const user = { 'hep.comp': [{ name: 'mine', params: {} }] };
  const name = (t, id) => id;
  assert.deepEqual(M.entries('hep.comp', factory, user, name).map((e) => [e.key, e.group]),
    [['f:lead', 'factory'], ['f:vocal', 'desk'], ['u:mine', 'user']]);
  assert.deepEqual(M.entries('hep.comp', factory, user, name, { deskFirst: true }).map((e) => e.key), ['f:vocal', 'f:lead', 'u:mine']);
});

test('resolve: outside the console, a param named like a mix control is still sound (rotary balance)', () => {
  const rotary = { type: 'hep.rotary', params: [{ id: 'balance', type: 'continuous', min: -100, max: 100, default: 0 }] };
  assert.deepEqual(M.resolve(rotary, { params: { balance: 30 } }), { balance: 30 });
});
