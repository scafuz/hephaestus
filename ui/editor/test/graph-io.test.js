'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
global.HepGraph = require('../js/graph-model.js');
const IO = require('../js/graph-io.js');

// Four-cable method: guitar → drive → amp input; amp send → delay → reverb → amp return.
const fourCable = {
  version: 1, io: { inputs: 2, outputs: 2 },
  nodes: [{ id: 'drive', type: 'hep.drive' }, { id: 'delay', type: 'hep.delay' }, { id: 'verb', type: 'hep.reverb', sidechain: { mix: { source: 'drive' } } }],
  connections: [
    { from: 'in:0', to: 'drive:0' }, { from: 'drive:0', to: 'out:0' },
    { from: 'in:1', to: 'delay:0' }, { from: 'delay:0', to: 'verb:0' }, { from: 'verb:0', to: 'out:1' },
  ],
};
const stereoRig = {
  version: 1, io: { inputs: 1, outputs: 2 },
  nodes: [{ id: 'verb', type: 'hep.reverb' }],
  connections: [{ from: 'in:0', to: 'verb:0' }, { from: 'verb:0', to: 'out:0' }, { from: 'verb:1', to: 'out:1' }],
};

test('lanes: one per independent path, ordered by input, with their ports and blocks', () => {
  const lanes = IO.lanes(fourCable);
  assert.deepEqual(lanes.map((l) => [l.key, l.ins, l.outs, l.nodes]),
    [['in0', [0], [0], ['drive']], ['in1', [1], [1], ['delay', 'verb']]]);
  assert.deepEqual(IO.lanes(stereoRig).map((l) => [l.ins, l.outs]), [[[0], [0, 1]]]);
});

test('lanes: a straight input-to-output cable is a lane; an empty graph has none', () => {
  const g = { version: 1, io: { inputs: 2, outputs: 2 }, nodes: [], connections: [{ from: 'in:1', to: 'out:0' }] };
  assert.deepEqual(IO.lanes(g).map((l) => [l.key, l.ins, l.outs, l.nodes]), [['in1', [1], [0], []]]);
  assert.deepEqual(IO.lanes({ version: 1, io: { inputs: 1, outputs: 2 }, nodes: [], connections: [] }), []);
});

test('subgraph: only the lane blocks and cables', () => {
  const sub = IO.subgraph(fourCable, IO.lanes(fourCable)[1]);
  assert.deepEqual(sub.nodes.map((n) => n.id), ['delay', 'verb']);
  assert.equal(sub.connections.length, 3);
});

test('freePorts: every port once; the lane itself may keep its own', () => {
  assert.deepEqual(IO.freePorts(fourCable, 'in', 4), [2, 3]);
  assert.deepEqual(IO.freePorts(fourCable, 'out', 4, 'in0'), [0, 2, 3]);
});

test('movePort: rewires the lane end and grows the graph ports', () => {
  const g = IO.movePort(fourCable, 'in1', 'in', 3);
  assert.ok(g.connections.some((c) => c.from === 'in:3' && c.to === 'delay:0'));
  assert.ok(!g.connections.some((c) => c.from === 'in:1'));
  assert.equal(g.io.inputs, 4);
  assert.equal(fourCable.io.inputs, 2, 'input untouched');
});

test('movePort: a stereo end moves as a pair and needs both ports free', () => {
  const g = IO.movePort(stereoRig, 'in0', 'out', 2);
  assert.deepEqual(g.connections.filter((c) => c.to.startsWith('out:')).map((c) => c.to), ['out:2', 'out:3']);
  assert.throws(() => IO.movePort(fourCable, 'in1', 'out', 0), /in use/);
});

test('addLane: a new input-to-output path on free ports', () => {
  const g = IO.addLane(fourCable, 2, 3);
  assert.deepEqual(IO.lanes(g).map((l) => l.key), ['in0', 'in1', 'in2']);
  assert.equal(g.io.inputs, 3);
  assert.equal(g.io.outputs, 4);
  assert.throws(() => IO.addLane(fourCable, 0, 3), /in use/);
});

test('removeLane: its blocks and cables go, other lanes keep theirs (sidechains to it dropped)', () => {
  const g = IO.removeLane(fourCable, 'in0');
  assert.deepEqual(g.nodes.map((n) => n.id), ['delay', 'verb']);
  assert.equal(g.nodes[1].sidechain, undefined);
  assert.ok(!g.connections.some((c) => c.from === 'in:0' || c.to === 'out:0'));
});

test('firstFreePair: the next input and output nobody uses', () => {
  assert.deepEqual(IO.firstFree(fourCable, 4, 4), { input: 2, output: 2 });
  assert.equal(IO.firstFree(fourCable, 2, 2), null);
});

const cat = new Map([
  ['hep.drive', { type: 'hep.drive', inputs: 1, outputs: 1, maxChannels: 2, params: [] }],
  ['hep.delay', { type: 'hep.delay', inputs: 1, outputs: 2, maxChannels: 2, params: [] }],
  ['hep.reverb', { type: 'hep.reverb', inputs: 1, outputs: 2, maxChannels: 2, params: [] }],
  ['hep.synth', { type: 'hep.synth', inputs: 1, outputs: 1, maxChannels: 1, params: [] }],
]);
const ends = (g) => g.connections.map((c) => c.from + '>' + c.to).sort();

test('setWidth: a mono output turns stereo, the right side from a stereo block, else the same signal', () => {
  const g = IO.setWidth(fourCable, cat, 'in1', 'out', true, 4);
  assert.ok(ends(g).includes('verb:1>out:2'));
  assert.deepEqual(IO.lanes(g)[1].outs, [1, 2]);
  assert.throws(() => IO.setWidth(fourCable, cat, 'in0', 'out', true, 4), /output 2 in use/);
});

test('setWidth: a stereo output turns mono (left only)', () => {
  const g = IO.setWidth(stereoRig, cat, 'in0', 'out', false, 2);
  assert.deepEqual(IO.lanes(g)[0].outs, [0]);
  assert.ok(!ends(g).includes('verb:1>out:1'));
});

test('setWidth: a stereo input feeds the first block on two channels and the stereo carries on', () => {
  const g = { version: 1, io: { inputs: 4, outputs: 4 }, nodes: [{ id: 'drive', type: 'hep.drive' }],
    connections: [{ from: 'in:2', to: 'drive:0' }, { from: 'drive:0', to: 'out:2' }, { from: 'drive:0', to: 'out:3' }] };
  const st = IO.setWidth(g, cat, 'in2', 'in', true, 4);
  assert.deepEqual(ends(st), ['drive:0>out:2', 'drive:1>out:3', 'in:2>drive:0', 'in:3>drive:1']);
  assert.deepEqual(IO.lanes(st)[0].ins, [2, 3]);
  const back = IO.setWidth(st, cat, 'in2', 'in', false, 4);
  assert.deepEqual(ends(back), ends(g));
});

test('setWidth: a straight path pairs input and output; a mono-only first block refuses stereo', () => {
  const pass = { version: 1, io: { inputs: 4, outputs: 4 }, nodes: [], connections: [{ from: 'in:2', to: 'out:2' }, { from: 'in:2', to: 'out:3' }] };
  assert.deepEqual(ends(IO.setWidth(pass, cat, 'in2', 'in', true, 4)), ['in:2>out:2', 'in:3>out:3']);
  const synth = { version: 1, io: { inputs: 2, outputs: 1 }, nodes: [{ id: 'synth', type: 'hep.synth' }],
    connections: [{ from: 'in:0', to: 'synth:0' }, { from: 'synth:0', to: 'out:0' }] };
  assert.throws(() => IO.setWidth(synth, cat, 'in0', 'in', true, 2), /mono/);
  assert.throws(() => IO.setWidth(fourCable, cat, 'in1', 'out', true, 2), /no output 3/);
});
