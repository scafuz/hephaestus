'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const L = require('../../live/js/live-model.js');
const S = require('../../live/js/live-show.js');

const conn = (g, from, to) => g.connections.some((c) => c.from === from && c.to === to);

test('a key source wires the source direct out into the compressor key', () => {
  const show = S.setKey(L.defaultShow({ inputs: 8, outputs: 2 }), 'ch3', 'ch1');
  assert.equal(show.channels[2].key, 'ch1');
  const g = L.buildGraph(show);
  assert.ok(conn(g, 'ch1:18', 'ch3:1'));
  const sub = L.buildGraph(S.setKey(show, 'sub4', 'ch2'));
  assert.ok(conn(sub, 'ch2:18', 'sub4:2'), 'a bus key is its third input');
});

test('a channel never keys itself and unknown sources are ignored', () => {
  const show = L.defaultShow({ inputs: 8, outputs: 2 });
  assert.throws(() => S.setKey(show, 'ch2', 'ch2'));
  assert.throws(() => S.setKey(show, 'ch2', 'ch99'));
  const cleared = S.setKey(S.setKey(show, 'ch2', 'ch1'), 'ch2', null);
  assert.equal(cleared.channels[1].key, null);
  assert.ok(!L.buildGraph(cleared).connections.some((c) => c.to === 'ch2:1'));
});

test('inserts sit between the input and the channel, in order', () => {
  const show = S.setInserts(L.defaultShow({ inputs: 8, outputs: 2 }), 0, ['hep.feedback', 'hep.drive']);
  const g = L.buildGraph(show);
  assert.ok(conn(g, 'in:0', 'ch1_i1:0'));
  assert.ok(conn(g, 'ch1_i1:0', 'ch1_i2:0'));
  assert.ok(conn(g, 'ch1_i2:0', 'ch1:0'));
  assert.ok(!conn(g, 'in:0', 'ch1:0'));
  assert.equal(g.nodes.find((n) => n.id === 'ch1_i2').type, 'hep.drive');
  assert.throws(() => S.setInserts(show, 0, ['hep.reverb']), /insert/);
  assert.throws(() => S.setInserts(show, 0, ['hep.eq', 'hep.eq', 'hep.eq']));
});

test('an FX engine can change type; it stays stereo and wet only', () => {
  const show = S.setFxType(L.defaultShow({ inputs: 8, outputs: 2 }), 1, 'hep.chorus');
  const fx = L.buildGraph(show).nodes.find((n) => n.id === 'fx2');
  assert.equal(fx.type, 'hep.chorus');
  assert.deepEqual(fx.config, { channels: 2 });
  assert.equal(fx.params.mix, 100);
  assert.equal(show.fx[1].role, 'chorus', 'the default name follows the engine');
  assert.equal(S.setFxType(show, 1, 'hep.reverb').fx[1].role, 'plate', 'back to its own engine, back to its own name');
  assert.throws(() => S.setFxType(show, 1, 'hep.amp'));
});

test('reshape keeps the values of nodes that stay, drops those that change type', () => {
  const show = L.defaultShow({ inputs: 8, outputs: 2 });
  const g = L.buildGraph(show, { ch1: { fader: -6 }, fx2: { decay: 3 } });
  const next = L.reshape(g, S.setFxType(show, 1, 'hep.delay'), { ch3: { comp_key: 1 } });
  assert.equal(next.nodes.find((n) => n.id === 'ch1').params.fader, -6);
  assert.equal(next.nodes.find((n) => n.id === 'fx2').params.decay, undefined);
  assert.equal(next.nodes.find((n) => n.id === 'ch3').params.comp_key, 1);
});

test('names and colours change without touching the rest', () => {
  const show = L.defaultShow({ inputs: 8, outputs: 2 });
  const named = S.rename(show, 'ch2', { name: '  Vox lead ', color: '#42d4ff' });
  assert.equal(named.channels[1].name, 'Vox lead');
  assert.equal(named.channels[1].color, '#42d4ff');
  assert.equal(show.channels[1].name, null, 'never mutates');
  assert.equal(S.rename(named, 'ch2', { name: '' }).channels[1].name, null, 'empty = default name');
  assert.equal(S.rename(show, 'sub1', { name: 'Choir' }).subs[0].name, 'Choir');
  assert.equal(S.rename(show, 'fx3', { name: 'Slap' }).fx[2].name, 'Slap');
  assert.equal(S.rename(show, 'out2', { name: 'Wedge' }).outputs[1].name, 'Wedge');
  assert.throws(() => S.rename(show, 'ch2', { color: 'red; x' }));
  assert.equal(S.rename(show, 'ch2', { name: 'x'.repeat(80) }).channels[1].name.length, S.MAX_NAME);
});
