'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const G = require('../js/graph-model.js');

const catalog = new Map([
  ['hep.drive', { type: 'hep.drive', inputs: 1, outputs: 1 }],
  ['hep.comp', { type: 'hep.comp', inputs: 1, outputs: 1 }],
  ['hep.chorus', { type: 'hep.chorus', inputs: 1, outputs: 2 }],
  ['hep.flanger', { type: 'hep.flanger', inputs: 2, outputs: 2 }],
  ['hep.delay', { type: 'hep.delay', inputs: 1, outputs: 2 }],
  ['hep.gain', { type: 'hep.gain', inputs: 1, outputs: 1 }],
]);

// in → drive → delay (mono→stereo) → out L/R
function rig() {
  return {
    version: 1,
    io: { inputs: 1, outputs: 2 },
    nodes: [
      { id: 'drive', type: 'hep.drive', params: { drive: 5 } },
      { id: 'delay', type: 'hep.delay', params: {} },
    ],
    connections: [
      { from: 'in:0', to: 'drive:0' },
      { from: 'drive:0', to: 'delay:0' },
      { from: 'delay:0', to: 'out:0' },
      { from: 'delay:1', to: 'out:1' },
    ],
  };
}

const conns = (g) => g.connections.map((c) => c.from + '>' + c.to).sort();

test('parseEnd splits node and port', () => {
  assert.deepEqual(G.parseEnd('drive:3'), { node: 'drive', port: 3 });
  assert.deepEqual(G.parseEnd('in:0'), { node: 'in', port: 0 });
});

test('cables group parallel connections between the same two ends', () => {
  const cs = G.cables(rig());
  assert.deepEqual(cs.map((c) => c.key), ['in>drive', 'drive>delay', 'delay>out']);
  assert.equal(cs[2].edges.length, 2);
});

test('portCount uses the descriptor, widened by config or used ports', () => {
  const g = rig();
  g.nodes.push({ id: 'g', type: 'hep.gain', config: { channels: 2 } });
  g.connections.push({ from: 'g:1', to: 'out:1' });
  assert.deepEqual(G.portCount(g, catalog, 'g'), { inputs: 2, outputs: 2 });
  assert.deepEqual(G.portCount(g, catalog, 'delay'), { inputs: 1, outputs: 2 });
});

test('layout puts nodes in columns by longest path from the inputs', () => {
  const g = rig();
  g.nodes.push({ id: 'comp', type: 'hep.comp' });
  g.connections.push({ from: 'in:0', to: 'comp:0' }, { from: 'comp:0', to: 'delay:0' });
  const { columns } = G.layout(g);
  assert.deepEqual(columns, [['drive', 'comp'], ['delay']]);
});

test('uniqueId adds a number when the base is taken', () => {
  assert.equal(G.uniqueId(rig(), 'comp'), 'comp');
  assert.equal(G.uniqueId(rig(), 'drive'), 'drive2');
});

test('insertNode on a mono cable', () => {
  const before = rig();
  const g = G.insertNode(before, catalog, 'in>drive', 'hep.comp', 'comp');
  assert.deepEqual(conns(g), ['comp:0>drive:0', 'delay:0>out:0', 'delay:1>out:1', 'drive:0>delay:0', 'in:0>comp:0'].sort());
  assert.deepEqual(g.nodes.map((n) => n.id), ['drive', 'delay', 'comp']);
  assert.equal(before.nodes.length, 2, 'input graph is not mutated');
});

test('insertNode with a stereo-input node on a mono cable feeds both inputs', () => {
  const g = G.insertNode(rig(), catalog, 'in>drive', 'hep.flanger', 'fl');
  assert.ok(conns(g).includes('in:0>fl:0'));
  assert.ok(conns(g).includes('in:0>fl:1'));
  assert.ok(conns(g).includes('fl:0>drive:0'));
});

test('insertNode on a stereo cable keeps both channels', () => {
  const g = G.insertNode(rig(), catalog, 'delay>out', 'hep.flanger', 'fl');
  assert.deepEqual(
    conns(g).filter((c) => c.includes('fl')),
    ['delay:0>fl:0', 'delay:1>fl:1', 'fl:0>out:0', 'fl:1>out:1'].sort(),
  );
});

test('insertNode with a mono node on a stereo cable sums nothing: both sides take its output', () => {
  const g = G.insertNode(rig(), catalog, 'delay>out', 'hep.comp', 'c');
  assert.deepEqual(
    conns(g).filter((c) => c.includes('c:') || c.includes('>c')),
    ['c:0>out:0', 'c:0>out:1', 'delay:0>c:0'].sort(),
  );
});

test('insertNode rejects an unknown cable or type', () => {
  assert.throws(() => G.insertNode(rig(), catalog, 'nope>x', 'hep.comp', 'c'), /cable/);
  assert.throws(() => G.insertNode(rig(), catalog, 'in>drive', 'hep.nope', 'c'), /type/);
});

test('removeNode reconnects its sources to its destinations', () => {
  const g = G.removeNode(rig(), catalog, 'drive');
  assert.deepEqual(conns(g), ['delay:0>out:0', 'delay:1>out:1', 'in:0>delay:0'].sort());
  assert.deepEqual(g.nodes.map((n) => n.id), ['delay']);
});

test('removeNode of a mono→stereo node sends its source to both destinations', () => {
  const g = G.removeNode(rig(), catalog, 'delay');
  assert.deepEqual(conns(g), ['drive:0>out:0', 'drive:0>out:1', 'in:0>drive:0'].sort());
});

test('insert then remove gives back the same connections', () => {
  const g = G.removeNode(G.insertNode(rig(), catalog, 'drive>delay', 'hep.chorus', 'ch'), catalog, 'ch');
  assert.deepEqual(conns(g), conns(rig()));
});

test('cableAfter finds the first cable leaving a node, or into the outputs', () => {
  assert.equal(G.cableAfter(rig(), 'drive'), 'drive>delay');
  assert.equal(G.cableAfter(rig(), null), 'delay>out');
});

test('parseEnd marks malformed ends instead of returning NaN', () => {
  assert.equal(G.parseEnd('drive').malformed, true);
  assert.equal(G.parseEnd('drive:x').port, 0);
});

test('insertNode refuses a node without inputs or outputs', () => {
  const cat = new Map([...catalog, ['hep.sink', { type: 'hep.sink', name: 'Sink', inputs: 1, outputs: 0 }]]);
  assert.throws(() => G.insertNode(rig(), cat, 'in>drive', 'hep.sink', 'sink'), /uscite/);
});

test('removeNode does not create a self-loop from a feedback pair', () => {
  const g = {
    version: 1, io: { inputs: 1, outputs: 1 },
    nodes: [{ id: 'a', type: 'hep.gain', params: {} }, { id: 'b', type: 'hep.gain', params: {} }],
    connections: [{ from: 'in:0', to: 'a:0' }, { from: 'a:0', to: 'b:0' }, { from: 'b:0', to: 'a:0' }, { from: 'a:0', to: 'out:0' }],
  };
  const out = G.removeNode(g, catalog, 'b');
  assert.ok(!conns(out).includes('a:0>a:0'));
});

test('removeNode of a 1-in/2-out node bridges both outputs from its only input', () => {
  const out = G.removeNode(rig(), catalog, 'delay');
  assert.deepEqual(conns(out), ['drive:0>out:0', 'drive:0>out:1', 'in:0>drive:0']);
});

test('edits never mutate their input', () => {
  const g = rig();
  const before = JSON.stringify(g);
  G.insertNode(g, catalog, 'in>drive', 'hep.comp', 'comp');
  G.removeNode(g, catalog, 'drive');
  assert.equal(JSON.stringify(g), before);
});
