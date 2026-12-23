'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const S = require('../js/sidechain-model.js');

const hz = { id: 'freq', type: 'continuous', min: 20, max: 20000, taper: 'log', step: 0 };
const db = { id: 'gain_db', type: 'continuous', min: -12, max: 12, taper: 'linear', step: 0.5 };
const choice = { id: 'mode', type: 'enum', min: 0, max: 2, taper: 'linear', step: 1, enumLabels: ['a', 'b', 'c'] };
const fire = { id: 'tap', type: 'trigger', min: 0, max: 1 };

function graph() {
  return {
    version: 1,
    io: { inputs: 1, outputs: 1 },
    nodes: [
      { id: 'comp', type: 'hep.comp', params: {} },
      { id: 'wah', type: 'hep.filter', params: { freq: 800 }, sidechain: { freq: { source: 'comp', in: [0, 127], out: [0, 127] } } },
      { id: 'drive', type: 'hep.drive', params: {} },
    ],
    connections: [
      { from: 'in:0', to: 'comp:0' },
      { from: 'comp:0', to: 'wah:0' },
      { from: 'wah:0', to: 'drive:0' },
      { from: 'drive:0', to: 'out:0' },
    ],
  };
}

test('the level scale spans −60..0 dBFS on 0..127', () => {
  assert.equal(S.levelOfDb(0), 127);
  assert.equal(S.levelOfDb(6), 127);
  assert.equal(S.levelOfDb(-30), 63.5);
  assert.equal(S.levelOfDb(-60), 0);
  assert.equal(S.levelOfDb(-120), 0);
});

test('the input window stretches onto the output range, inverted when out falls', () => {
  assert.equal(S.output({ in: [40, 100], out: [10, 70] }, 0), 10);
  assert.equal(S.output({ in: [40, 100], out: [10, 70] }, 70), 40);
  assert.equal(S.output({ in: [40, 100], out: [10, 70] }, 127), 70);
  assert.equal(S.output({ in: [0, 127], out: [127, 0] }, 127), 0);
});

test('0..127 maps to the parameter as the knob does, and back', () => {
  assert.ok(Math.abs(S.toParam(hz, 63.5) - Math.sqrt(20 * 20000)) < 1e-6);
  assert.equal(S.toParam(db, 127 * 0.51), 0);
  assert.equal(S.toParam(choice, 127 * 0.4), 1);
  assert.equal(S.toScale(hz, 20000), 127);
  assert.equal(S.toScale(db, 0), 63.5);
});

test('ranges are checked like the engine does', () => {
  assert.equal(S.check({ source: 'a', in: [0, 127], out: [127, 0] }), null);
  assert.equal(S.check({ source: 'a', in: [60, 60], out: [0, 127] }), 'sidechain.error.order');
  assert.equal(S.check({ source: 'a', in: [0, 128], out: [0, 127] }), 'sidechain.error.range');
  assert.equal(S.check({ source: 'a', in: [0, 127], out: [0, NaN] }), 'sidechain.error.range');
  assert.equal(S.check({ source: '', in: [0, 127], out: [0, 127] }), 'sidechain.error.source');
  assert.equal(S.canDrive(fire), false);
  assert.equal(S.canDrive(choice), true);
});

test('set and remove return new graphs and leave the old one alone', () => {
  const g = graph();
  const route = { source: 'wah', in: [10, 90], out: [0, 64] };
  const added = S.set(g, 'drive', 'drive', route);
  assert.deepEqual(added.nodes[2].sidechain, { drive: route });
  assert.equal(g.nodes[2].sidechain, undefined);
  assert.ok(S.has(added.nodes[2]));

  const removed = S.remove(g, 'wah', 'freq');
  assert.equal('sidechain' in removed.nodes[1], false, 'no empty object left behind');
  assert.ok(S.has(g.nodes[1]));
  assert.equal(S.routeOf(g.nodes[1], 'freq').source, 'comp');
  assert.equal(S.routeOf(g.nodes[0], 'freq'), null);
});

test('a new route listens to the block before by default, else to the block itself', () => {
  assert.equal(S.defaultSource(graph(), 'wah'), 'comp');
  assert.equal(S.defaultSource(graph(), 'comp'), 'comp');
});

test('a new route starts from the knob position to the top of the range', () => {
  assert.deepEqual(S.initialRoute(graph(), 'drive', db, 0), { source: 'wah', in: [0, 127], out: [63.5, 127], attack: 30, release: 400 });
});

test('responses: fast, smooth and slow, anything else is custom', () => {
  assert.deepEqual(Object.keys(S.RESPONSES), ['fast', 'smooth', 'slow']);
  assert.equal(S.responseOf({ attack: 30, release: 400 }), 'smooth');
  assert.equal(S.responseOf({}), 'fast', 'no times: the engine defaults, 5 / 120 ms');
  assert.equal(S.responseOf({ attack: 31, release: 400 }), 'custom');
  assert.deepEqual(S.withResponse({ source: 'a', in: [0, 127], out: [0, 127] }, 'slow'), { source: 'a', in: [0, 127], out: [0, 127], attack: 150, release: 1500 });
});

test('response times are checked like the engine does', () => {
  const r = { source: 'a', in: [0, 127], out: [0, 127] };
  assert.equal(S.check(Object.assign({}, r, { attack: 1, release: 5000 })), null);
  assert.equal(S.check(Object.assign({}, r, { attack: 0.5 })), 'sidechain.error.time');
  assert.equal(S.check(Object.assign({}, r, { release: 6000 })), 'sidechain.error.time');
});
