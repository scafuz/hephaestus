'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const L = require('../../live/js/live-model.js');
const Y = require('../../live/js/live-layout.js');

const empty = () => L.defaultShow({ inputs: 8, outputs: 2 });
const nodeOf = (g, id) => g.nodes.find((n) => n.id === id);

test('channels are added on the inputs chosen, with their own colours', () => {
  const show = Y.addChannels(empty(), [0, 1, 5]);
  assert.deepEqual(show.channels.map((c) => c.input), [0, 1, 5]);
  assert.notEqual(show.channels[0].color, show.channels[1].color);
  assert.deepEqual(Y.addChannels(show, [null]).channels[3].input, null, 'a channel may have no input yet');
  assert.throws(() => Y.addChannels(empty(), [9]), /input/);
  const full = Y.addChannels(empty(), Array.from({ length: L.MAX_CHANNELS }, () => null));
  assert.throws(() => Y.addChannels(full, [0]), /channels/);
});

test('subgroups and FX or aux buses are added up to the console size', () => {
  let show = empty();
  for (let k = 0; k < L.MAX_SUBS; ++k) show = Y.addSub(show);
  assert.throws(() => Y.addSub(show), /subgroups/);
  show = Y.addBus(show, 'hep.reverb');
  show = Y.addBus(show, 'aux');
  assert.deepEqual(show.fx.map((f) => f.type), ['hep.reverb', 'aux']);
  assert.throws(() => Y.addBus(show, 'hep.amp'), /engine/);
});

test('a change of layout keeps every value, and an aux bus starts pre-fader', () => {
  const show = Y.addChannels(empty(), [0, 1]);
  const g = L.buildGraph(show, { ch2: { fader: -12 } });
  const next = Y.change(g, Y.addBus(show, 'aux'));
  assert.equal(nodeOf(next, 'ch2').params.fader, -12);
  assert.equal(nodeOf(next, 'ch1').params.send1_pre, 1, 'monitor mixes follow the musician, not the fader');
  assert.deepEqual(nodeOf(next, 'ch1').config, { subs: 0, sends: 1 });
});

test('adding a subgroup moves the FX rows of the matrix without losing a crosspoint', () => {
  const show = Y.addBus(Y.addChannels(empty(), [0]), 'hep.reverb');
  const g = L.buildGraph(show, { mtx: { x_3_2: -3 } }); // row 3 = fx1 → out 2
  const next = Y.change(g, Y.addSub(show));
  assert.equal(nodeOf(next, 'mtx').params.x_4_2, -3, 'fx1 is row 4 now');
  assert.equal(nodeOf(next, 'mtx').params.x_3_2, undefined);
});

test('removing a channel moves the next ones down with their values, inserts, keys and snapshots', () => {
  let show = Y.addChannels(empty(), [0, 1, 2]);
  show = Object.assign({}, show, {
    channels: show.channels.map((c, i) => (i === 2 ? Object.assign({}, c, { inserts: ['hep.eq'], key: 'ch2' }) : i === 1 ? Object.assign({}, c, { key: 'ch1' }) : c)),
    snapshots: [{ name: 'A', values: { ch1: { fader: -1 }, ch3: { fader: -3 }, ch3_i1: { low_gain: 2 } } }],
  });
  const g = L.buildGraph(show, { ch1: { fader: -1 }, ch3: { fader: -3 }, ch3_i1: { low_gain: 2 } });
  const result = Y.removeChannel(g, show, 0);
  const s = L.showOf(result);
  assert.equal(s.channels.length, 2);
  assert.equal(nodeOf(result, 'ch2').params.fader, -3);
  assert.equal(nodeOf(result, 'ch2_i1').params.low_gain, 2);
  assert.equal(nodeOf(result, 'ch3'), undefined);
  assert.equal(s.channels[0].key, null, 'its key source is gone');
  assert.equal(s.channels[1].key, 'ch1', 'keys follow the channels they name');
  assert.deepEqual(s.snapshots[0].values, { ch2: { fader: -3 }, ch2_i1: { low_gain: 2 } });
});

test('removing a bus drops its sends and moves the next ones, in the graph and the snapshots', () => {
  let show = Y.addChannels(empty(), [0]);
  show = Y.addBus(Y.addBus(Y.addBus(show, 'hep.reverb'), 'hep.delay'), 'aux');
  show = Object.assign({}, show, { snapshots: [{ name: 'A', values: { ch1: { send2: -5, send3: -7, send3_pre: 1 }, mtx: { x_5_1: -2 } } }] });
  const g = L.buildGraph(show, { ch1: { send2: -5, send3: -7, send3_pre: 1 }, fxr3: { fader: -4 }, mtx: { x_5_1: -2, x_4_1: -9 } });
  const result = Y.removeBus(g, show, 1); // the delay
  const s = L.showOf(result);
  assert.deepEqual(s.fx.map((f) => f.type), ['hep.reverb', 'aux']);
  const ch1 = nodeOf(result, 'ch1').params;
  assert.equal(ch1.send2, -7, 'the aux send moved down');
  assert.equal(ch1.send2_pre, 1);
  assert.equal(ch1.send3, undefined);
  assert.equal(nodeOf(result, 'fxr2').params.fader, -4);
  assert.equal(nodeOf(result, 'fx2'), undefined, 'the aux bus has no engine');
  assert.equal(nodeOf(result, 'mtx').params.x_4_1, -2, 'aux row moved up');
  assert.deepEqual(s.snapshots[0].values.ch1, { send2: -7, send2_pre: 1 });
  assert.deepEqual(s.snapshots[0].values.mtx, { x_4_1: -2 });
});

test('removing a subgroup clears the keys and assigns that pointed at it', () => {
  let show = Y.addSub(Y.addSub(Y.addChannels(empty(), [0])));
  const g = L.buildGraph(show, { ch1: { sub1: 1, sub2: 1 }, sub2: { fader: -2 } });
  const result = Y.removeSub(g, show, 0);
  assert.equal(nodeOf(result, 'ch1').params.sub1, 1, 'sub 2 is sub 1 now');
  assert.equal(nodeOf(result, 'ch1').params.sub2, undefined);
  assert.equal(nodeOf(result, 'sub1').params.fader, -2);
});

test('removing an insert moves the next ones up with their settings', () => {
  let show = Y.addChannels(empty(), [0]);
  show = Object.assign({}, show, { channels: [Object.assign({}, show.channels[0], { inserts: ['hep.drive', 'hep.eq', 'hep.comp'] })] });
  const g = L.buildGraph(show, { ch1_i1: { drive: 7 }, ch1_i2: { low_gain: 3 }, ch1_i3: { threshold: -20 } });
  const result = Y.removeInsert(g, show, 0, 0);
  assert.deepEqual(L.showOf(result).channels[0].inserts, ['hep.eq', 'hep.comp']);
  assert.equal(nodeOf(result, 'ch1_i1').params.low_gain, 3);
  assert.equal(nodeOf(result, 'ch1_i2').params.threshold, -20);
  assert.equal(nodeOf(result, 'ch1_i3'), undefined);
  assert.ok(result.connections.some((c) => c.from === 'in:0' && c.to === 'ch1_i1:0'));
});

test('an insert keeps its file and its bypass through every rewire, and follows its channel', () => {
  const show0 = Y.addChannels(empty(), [0, 1]);
  const show = Object.assign({}, show0, { channels: show0.channels.map((c, i) => Object.assign({}, c, { inserts: i === 1 ? ['hep.eq', 'hep.ir', 'hep.nam'] : ['hep.nam'] })) });
  const built = L.buildGraph(show);
  const g = Object.assign({}, built, { nodes: built.nodes.map((n) => {
    if (n.id === 'ch1_i1') return Object.assign({}, n, { assets: { model: 'm-one' } });
    if (n.id === 'ch2_i2') return Object.assign({}, n, { assets: { ir: 'ir-two' }, bypass: true });
    if (n.id === 'ch2_i3') return Object.assign({}, n, { assets: { model: 'm-two' } });
    return n;
  }) });

  const added = Y.change(g, Y.addBus(show, 'hep.reverb'));
  assert.deepEqual(nodeOf(added, 'ch2_i2').assets, { ir: 'ir-two' }, 'a layout change keeps the file');
  assert.equal(nodeOf(added, 'ch2_i2').bypass, true, 'and the bypass');

  const removed = Y.removeChannel(g, show, 0);
  assert.deepEqual(nodeOf(removed, 'ch1_i2').assets, { ir: 'ir-two' }, 'CH 2 moves down with its IR');
  assert.deepEqual(nodeOf(removed, 'ch1_i3').assets, { model: 'm-two' });

  const fewer = Y.removeInsert(g, show, 1, 0);
  assert.deepEqual(nodeOf(fewer, 'ch2_i1').assets, { ir: 'ir-two' }, 'the inserts after a removed one move up with their files');
  assert.equal(nodeOf(fewer, 'ch2_i1').bypass, true);
  assert.deepEqual(nodeOf(fewer, 'ch2_i2').assets, { model: 'm-two' });

  const swapped = Y.change(g, Object.assign({}, show, { channels: show.channels.map((c, i) => (i === 0 ? Object.assign({}, c, { inserts: ['hep.ir'] }) : c)) }));
  assert.equal(nodeOf(swapped, 'ch1_i1').assets, undefined, 'a node of another type starts without the old file');
});

test('IR and NAM can be inserts', () => {
  assert.ok(L.INSERT_TYPES.includes('hep.ir'));
  assert.ok(L.INSERT_TYPES.includes('hep.nam'));
});

const conn = (g, from, to) => g.connections.some((c) => c.from === from && c.to === to);
const S = require('../../live/js/live-show.js');

function busConsole() {
  let show = Y.addChannels(empty(), [0, 1]);
  show = Y.addSub(show);
  show = Y.addBus(Y.addBus(show, 'hep.reverb'), 'aux');
  return show;
}

test('a subgroup runs its inserts in stereo before the bus', () => {
  const show = S.setItemInserts(busConsole(), 'sub1', ['hep.eq', 'hep.flanger']);
  const g = L.buildGraph(show);
  assert.deepEqual(nodeOf(g, 'sub1_i1').config, { channels: 2 }, 'a mono effect runs two channels');
  assert.equal(nodeOf(g, 'sub1_i2').config, undefined, 'a stereo effect needs no config');
  assert.ok(conn(g, 'ch1:2', 'sub1_i1:0') && conn(g, 'ch1:3', 'sub1_i1:1'), 'the channels feed the first insert');
  assert.ok(conn(g, 'sub1_i1:1', 'sub1_i2:1'));
  assert.ok(conn(g, 'sub1_i2:0', 'sub1:0') && conn(g, 'sub1_i2:1', 'sub1:1'));
  assert.ok(!conn(g, 'ch1:2', 'sub1:0'));
});

test('an FX bus runs its inserts after the engine; an aux bus before its return', () => {
  let show = S.setItemInserts(busConsole(), 'fx1', ['hep.comp']);
  show = S.setItemInserts(show, 'fx2', ['hep.eq']);
  const g = L.buildGraph(show);
  assert.ok(conn(g, 'fx1:0', 'fxr1_i1:0') && conn(g, 'fx1:1', 'fxr1_i1:1'));
  assert.ok(conn(g, 'fxr1_i1:0', 'fxr1:0'));
  const send = (k) => 2 + 2 * show.subs.length + 2 * k;
  assert.ok(conn(g, 'ch1:' + send(1), 'fxr2_i1:0'), 'the aux sends feed its first insert');
  assert.ok(conn(g, 'fxr2_i1:1', 'fxr2:1'));
  assert.throws(() => S.setItemInserts(show, 'fx1', ['hep.synth']), /insert/);
  assert.throws(() => S.setItemInserts(show, 'fx9', ['hep.eq']));
});

test('removing a bus or a bus insert moves the inserts with their settings', () => {
  let show = Y.addSub(busConsole());
  show = S.setItemInserts(S.setItemInserts(show, 'sub2', ['hep.eq', 'hep.comp']), 'fx2', ['hep.drive']);
  const g = L.buildGraph(show, { sub2_i2: { threshold: -20 }, fxr2_i1: { drive: 6 } });
  const noSub1 = Y.removeSub(g, show, 0);
  assert.equal(nodeOf(noSub1, 'sub1_i2').params.threshold, -20, 'SUB 2 becomes SUB 1 with its inserts');
  const noFx1 = Y.removeBus(g, show, 0);
  assert.equal(nodeOf(noFx1, 'fxr1_i1').params.drive, 6);
  const fewer = Y.removeItemInsert(g, show, 'sub2', 0);
  assert.deepEqual(L.showOf(fewer).subs[1].inserts, ['hep.comp']);
  assert.equal(nodeOf(fewer, 'sub2_i1').params.threshold, -20);
});

test('more effects can run as an FX engine, stereo and wet', () => {
  for (const type of ['hep.rotary', 'hep.flanger', 'hep.phaser', 'hep.pitch']) assert.ok(L.BUS_TYPES.includes(type), type);
  const g = L.buildGraph(S.setFxType(busConsole(), 0, 'hep.flanger'));
  assert.equal(nodeOf(g, 'fx1').config, undefined, 'the flanger is stereo already');
  assert.equal(nodeOf(g, 'fx1').params.mix, 100);
});

// --- stereo channels -----------------------------------------------------------------
const wired = (g, to) => g.connections.filter((c) => c.to === to).map((c) => c.from);

test('a stereo channel takes an input pair into one stereo strip', () => {
  const show = Y.addChannels(empty(), [2], true);
  assert.equal(show.channels[0].stereo, true);
  assert.deepEqual(L.channelInputs(show.channels[0], show.io), [2, 3]);
  const g = L.buildGraph(show, {});
  assert.deepEqual(nodeOf(g, 'ch1').config, { subs: 0, sends: 0, stereo: 1 });
  assert.deepEqual(wired(g, 'ch1:0'), ['in:2']);
  assert.deepEqual(wired(g, 'ch1:2'), ['in:3'], 'the right side has its own port; the key keeps port 1');
  assert.deepEqual([...L.usedInputs(show)].sort(), [2, 3]);
});

test('a mono channel keeps the mono strip', () => {
  const g = L.buildGraph(Y.addChannels(empty(), [0]), {});
  assert.deepEqual(nodeOf(g, 'ch1').config, { subs: 0, sends: 0 });
});

test('a stereo channel needs both inputs of its pair', () => {
  assert.throws(() => Y.addChannels(empty(), [7], true), /no input pair 8/);
  assert.equal(Y.addChannels(empty(), [null], true).channels[0].input, null);
});

test('a stereo channel runs its inserts in stereo', () => {
  const S = require('../../live/js/live-show.js');
  const show = S.setInserts(Y.addChannels(empty(), [0], true), 0, ['hep.drive', 'hep.flanger']);
  const g = L.buildGraph(show, {});
  assert.deepEqual(nodeOf(g, 'ch1_i1').config, { channels: 2 });
  assert.equal(nodeOf(g, 'ch1_i2').config, undefined, 'a stereo effect needs no copies');
  assert.deepEqual(wired(g, 'ch1_i1:1'), ['in:1']);
  assert.deepEqual(wired(g, 'ch1:0'), ['ch1_i2:0']);
  assert.deepEqual(wired(g, 'ch1:2'), ['ch1_i2:1']);
});

test('a smaller interface unpatches a stereo channel whose pair it lost', () => {
  const show = Y.fitTo(Y.addChannels(empty(), [4, 6], true), { inputs: 6, outputs: 2 });
  assert.deepEqual(show.channels.map((c) => c.input), [4, null]);
});

test('free input pairs skip inputs already taken', () => {
  const show = Y.addChannels(empty(), [1]);
  assert.deepEqual(L.freePairs(show), [2, 4, 6]);
  assert.deepEqual(L.freeInputs(Y.addChannels(show, [2], true)), [0, 4, 5, 6, 7]);
});
