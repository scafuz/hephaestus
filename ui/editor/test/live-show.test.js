'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const L = require('../../live/js/live-model.js');
const S = require('../../live/js/live-show.js');
const Y = require('../../live/js/live-layout.js');

// 8 channels on 8 inputs, 4 subgroups, 4 buses: the strip ports of a full first-version console.
function console8() {
  let show = Y.addChannels(L.defaultShow({ inputs: 8, outputs: 2 }), [0, 1, 2, 3, 4, 5, 6, 7]);
  for (let k = 0; k < 4; ++k) show = Y.addSub(show);
  for (const type of ['hep.reverb', 'hep.reverb', 'hep.delay', 'hep.delay']) show = Y.addBus(show, type);
  return show;
}

const conn = (g, from, to) => g.connections.some((c) => c.from === from && c.to === to);

test('a key source wires the source direct out into the compressor key', () => {
  const show = S.setKey(console8(), 'ch3', 'ch1');
  assert.equal(show.channels[2].key, 'ch1');
  const g = L.buildGraph(show);
  assert.ok(conn(g, 'ch1:18', 'ch3:1'));
  const sub = L.buildGraph(S.setKey(show, 'sub4', 'ch2'));
  assert.ok(conn(sub, 'ch2:18', 'sub4:2'), 'a bus key is its third input');
});

test('a channel never keys itself and unknown sources are ignored', () => {
  const show = console8();
  assert.throws(() => S.setKey(show, 'ch2', 'ch2'));
  assert.throws(() => S.setKey(show, 'ch2', 'ch99'));
  const cleared = S.setKey(S.setKey(show, 'ch2', 'ch1'), 'ch2', null);
  assert.equal(cleared.channels[1].key, null);
  assert.ok(!L.buildGraph(cleared).connections.some((c) => c.to === 'ch2:1'));
});

test('inserts sit between the input and the channel, in order', () => {
  const show = S.setInserts(console8(), 0, ['hep.feedback', 'hep.drive']);
  const g = L.buildGraph(show);
  assert.ok(conn(g, 'in:0', 'ch1_i1:0'));
  assert.ok(conn(g, 'ch1_i1:0', 'ch1_i2:0'));
  assert.ok(conn(g, 'ch1_i2:0', 'ch1:0'));
  assert.ok(!conn(g, 'in:0', 'ch1:0'));
  assert.equal(g.nodes.find((n) => n.id === 'ch1_i2').type, 'hep.drive');
  assert.throws(() => S.setInserts(show, 0, ['hep.synth']), /insert/);
  assert.throws(() => S.setInserts(show, 0, ['hep.eq', 'hep.eq', 'hep.eq', 'hep.eq', 'hep.eq']));
});

test('an FX engine can change type; it stays stereo and wet only', () => {
  const show = S.setFxType(console8(), 1, 'hep.chorus');
  const fx = L.buildGraph(show).nodes.find((n) => n.id === 'fx2');
  assert.equal(fx.type, 'hep.chorus');
  assert.deepEqual(fx.config, { channels: 2 });
  assert.equal(fx.params.mix, 100);
  assert.equal(show.fx[1].type, 'hep.chorus');
  const aux = L.buildGraph(S.setFxType(show, 1, 'aux'));
  assert.ok(!aux.nodes.some((n) => n.id === 'fx2'), 'an aux bus runs no engine');
  assert.ok(conn(aux, 'ch1:12', 'fxr2:0'));
  assert.throws(() => S.setFxType(show, 1, 'hep.amp'));
});

test('a channel is patched to another input, or to none', () => {
  const show = console8();
  assert.equal(S.setInput(show, 2, 7).channels[2].input, 7);
  assert.equal(S.setInput(show, 2, null).channels[2].input, null);
  assert.ok(!L.buildGraph(S.setInput(show, 2, null)).connections.some((c) => c.to === 'ch3:0'));
  assert.throws(() => S.setInput(show, 2, 8), /input/);
  assert.throws(() => S.setInput(show, 9, 0), /channel/);
});

test('reshape keeps the values of nodes that stay, drops those that change type', () => {
  const show = console8();
  const g = L.buildGraph(show, { ch1: { fader: -6 }, fx2: { decay: 3 } });
  const next = L.reshape(g, S.setFxType(show, 1, 'hep.delay'), { ch3: { comp_key: 1 } });
  assert.equal(next.nodes.find((n) => n.id === 'ch1').params.fader, -6);
  assert.equal(next.nodes.find((n) => n.id === 'fx2').params.decay, undefined);
  assert.equal(next.nodes.find((n) => n.id === 'ch3').params.comp_key, 1);
});

test('names and colours change without touching the rest', () => {
  const show = console8();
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

test('a scene summary tells what GO would change', () => {
  const show = console8();
  const snap = {
    name: 'Verse',
    values: {
      ch1: { fader: -6, mute: 0 },
      ch2: { fader: L.OFF_DB, mute: 1 },
      ch3: { fader: 0, mute: 1 },
      sub1: { fader: 0, mute: 0 },
      fx1: { decay: 3 },
    },
  };
  const now = { ch1: { fader: -6, mute: 0 }, ch2: { fader: 0, mute: 0 }, ch3: { fader: 0, mute: 1 }, sub1: { fader: 0, mute: 0 }, fx1: { decay: 2 } };
  const valueOf = (node, param) => now[node][param];
  const s = S.sceneSummary(show, snap, valueOf);
  assert.equal(s.open, 2, 'channels with the fader up');
  assert.equal(s.closed, 1);
  assert.deepEqual(s.muted, ['ch2', 'ch3']);
  assert.equal(s.changes, 3, 'ch2 fader, ch2 mute, fx1 decay');
  assert.equal(S.sceneSummary(show, { name: 'x', values: {} }, valueOf).changes, 0);
  assert.equal(snap.values.ch1.fader, -6, 'never mutates');
});

test('a channel switches between mono and stereo', () => {
  const Y = require('../../live/js/live-layout.js');
  const show = Y.addChannels(L.defaultShow({ inputs: 8, outputs: 2 }), [2, 7]);
  const stereo = S.setStereo(show, 0, true);
  assert.equal(stereo.channels[0].stereo, true);
  assert.equal(stereo.channels[0].input, 2);
  assert.equal(S.setStereo(show, 1, true).channels[1].input, null, 'the last input has no pair: unpatched');
  assert.equal(S.setStereo(stereo, 0, false).channels[0].stereo, undefined);
  assert.throws(() => S.setInput(stereo, 0, 7), /no input pair 8/);
  assert.equal(show.channels[0].stereo, undefined, 'the old show is untouched');
});
