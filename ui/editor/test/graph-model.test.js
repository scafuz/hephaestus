'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const G = require('../js/graph-model.js');

const catalog = new Map([
  ['hep.drive', { type: 'hep.drive', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.comp', { type: 'hep.comp', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.chorus', { type: 'hep.chorus', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.flanger', { type: 'hep.flanger', inputs: 2, outputs: 2, maxChannels: 1 }],
  ['hep.delay', { type: 'hep.delay', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.pan', { type: 'hep.pan', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.gain', { type: 'hep.gain', inputs: 1, outputs: 1, maxChannels: 16 }],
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

test('insertNode with a mono node on a stereo cable keeps both sides', () => {
  const g = G.insertNode(rig(), catalog, 'delay>out', 'hep.comp', 'c');
  assert.deepEqual(
    conns(g).filter((c) => c.includes('c:') || c.includes('>c')),
    ['c:0>out:0', 'c:1>out:1', 'delay:0>c:0', 'delay:1>c:1'].sort(),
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
  assert.throws(() => G.insertNode(rig(), cat, 'in>drive', 'hep.sink', 'sink'), (e) => /outputs/.test(e.message) && e.i18n === 'graph.noOutputs');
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

// --- stereo -----------------------------------------------------------------

const configOf = (g, id) => g.nodes.find((n) => n.id === id).config;

test('a stereo block in a mono section carries its right side downstream', () => {
  // in → drive → delay(1→2): pan between drive and delay makes the delay stereo-in.
  const g = G.insertNode(rig(), catalog, 'drive>delay', 'hep.pan', 'pan');
  assert.deepEqual(conns(g), ['delay:0>out:0', 'delay:1>out:1', 'drive:0>pan:0', 'in:0>drive:0', 'pan:0>delay:0', 'pan:1>delay:1']);
  assert.equal(configOf(g, 'delay'), undefined, 'the wiring says stereo: no config written');
});

test('stereo propagates through mono blocks until the outputs', () => {
  const g = G.insertNode(rig(), catalog, 'in>drive', 'hep.chorus', 'chorus');
  assert.deepEqual(conns(g), [
    'chorus:0>drive:0', 'chorus:1>drive:1', 'delay:0>out:0', 'delay:1>out:1',
    'drive:0>delay:0', 'drive:1>delay:1', 'in:0>chorus:0',
  ]);
  assert.equal(configOf(g, 'drive'), undefined);
  assert.deepEqual(G.channelMode(g, catalog, 'drive'), { mode: 'stereo', inputs: 2, outputs: 2, dualMono: true });
  assert.equal(G.channelMode(g, catalog, 'delay').mode, 'stereo');
  assert.equal(G.channelMode(g, catalog, 'chorus').mode, 'monoToStereo');
});

test('a mono block on a stereo cable runs as dual mono', () => {
  const g = G.insertNode(rig(), catalog, 'delay>out', 'hep.comp', 'comp');
  assert.equal(G.channelMode(g, catalog, 'comp').dualMono, true);
  assert.deepEqual(conns(g).filter((c) => c.includes('comp')), ['comp:0>out:0', 'comp:1>out:1', 'delay:0>comp:0', 'delay:1>comp:1']);
});

test('a mono end feeding both outputs is split into left and right', () => {
  const g0 = {
    version: 1, io: { inputs: 1, outputs: 2 },
    nodes: [{ id: 'drive', type: 'hep.drive', params: {} }],
    connections: [{ from: 'in:0', to: 'drive:0' }, { from: 'drive:0', to: 'out:0' }, { from: 'drive:0', to: 'out:1' }],
  };
  const g = G.insertNode(g0, catalog, 'in>drive', 'hep.pan', 'pan');
  assert.deepEqual(conns(g), ['drive:0>out:0', 'drive:1>out:1', 'in:0>pan:0', 'pan:0>drive:0', 'pan:1>drive:1']);
});

test('a block that cannot take two channels stays mono', () => {
  const cat = new Map([...catalog, ['hep.fixed', { type: 'hep.fixed', inputs: 1, outputs: 1, maxChannels: 1 }]]);
  const g0 = {
    version: 1, io: { inputs: 1, outputs: 2 },
    nodes: [{ id: 'fx', type: 'hep.fixed', params: {} }],
    connections: [{ from: 'in:0', to: 'fx:0' }, { from: 'fx:0', to: 'out:0' }, { from: 'fx:0', to: 'out:1' }],
  };
  const g = G.insertNode(g0, cat, 'in>fx', 'hep.pan', 'pan');
  assert.equal(configOf(g, 'fx'), undefined);
  assert.ok(!conns(g).some((c) => c.startsWith('pan:1')));
});

test('removing the block that made a section stereo makes it mono again', () => {
  const g = G.removeNode(G.insertNode(rig(), catalog, 'in>drive', 'hep.chorus', 'chorus'), catalog, 'chorus');
  assert.deepEqual(conns(g), conns(rig()));
  assert.equal(configOf(g, 'drive'), undefined);
  assert.equal(configOf(g, 'delay'), undefined);
});

test('a section stays stereo while something still feeds it two sides', () => {
  let g = G.insertNode(rig(), catalog, 'in>drive', 'hep.chorus', 'chorus'); // drive, delay stereo
  g = G.insertNode(g, catalog, 'drive>delay', 'hep.comp', 'comp'); // stereo cable: comp is dual mono
  g = G.removeNode(g, catalog, 'comp');
  assert.equal(G.channelMode(g, catalog, 'delay').mode, 'stereo');
  assert.ok(conns(g).includes('drive:1>delay:1'));
});

test('legacy channels config is still read and dropped when the section goes mono', () => {
  const g0 = G.insertNode(rig(), catalog, 'in>drive', 'hep.chorus', 'chorus');
  const legacy = Object.assign({}, g0, { nodes: g0.nodes.map((n) => (n.id === 'drive' ? Object.assign({}, n, { config: { channels: 2 } }) : n)) });
  const g = G.removeNode(legacy, catalog, 'chorus');
  assert.equal(configOf(g, 'drive'), undefined);
  assert.deepEqual(conns(g), conns(rig()));
});

test('channelMode and capability describe mono and stereo', () => {
  const g = rig();
  assert.equal(G.channelMode(g, catalog, 'drive').mode, 'mono');
  assert.equal(G.channelMode(g, catalog, 'delay').mode, 'monoToStereo');
  assert.equal(G.capability(catalog.get('hep.drive')), 'adaptive');
  assert.equal(G.capability(catalog.get('hep.delay')), 'monoToStereo');
  assert.equal(G.capability(catalog.get('hep.pan')), 'monoToStereo');
  assert.equal(G.capability({ inputs: 2, outputs: 2 }), 'stereo');
  assert.equal(G.capability({ inputs: 1, outputs: 1, maxChannels: 1 }), 'mono');
  assert.equal(G.capability({ inputs: 1, outputs: 0 }), 'none');
});

test('a stereo block fed the same signal on both inputs is mono in, stereo out', () => {
  const cat = new Map([...catalog, ['hep.st', { type: 'hep.st', inputs: 2, outputs: 2 }]]);
  const g = {
    version: 1, io: { inputs: 1, outputs: 2 },
    nodes: [{ id: 'st', type: 'hep.st', params: {} }],
    connections: [{ from: 'in:0', to: 'st:0' }, { from: 'in:0', to: 'st:1' }, { from: 'st:0', to: 'out:0' }, { from: 'st:1', to: 'out:1' }],
  };
  assert.equal(G.channelMode(g, cat, 'st').mode, 'monoToStereo');
});

test('a block on a mono source fanned out to both sides stays mono and feeds both', () => {
  const g = { version: 1, io: { inputs: 1, outputs: 2 }, nodes: [],
    connections: [{ from: 'in:0', to: 'out:0' }, { from: 'in:0', to: 'out:1' }] };
  const key = G.cables(g)[0].key;
  const next = G.insertNode(g, catalog, key, 'hep.drive', 'drive');
  assert.deepEqual(next.connections.map((c) => c.from + '>' + c.to).sort(), ['drive:0>out:0', 'drive:0>out:1', 'in:0>drive:0']);
});

test('removeNode drops the sidechains its block drove and keeps the others', () => {
  const g = rig();
  const withRoutes = Object.assign({}, g, { nodes: [
    g.nodes[0],
    Object.assign({}, g.nodes[1], { sidechain: { mix: { source: 'drive', in: [0, 127], out: [0, 127] }, time_ms: { source: 'delay', in: [0, 127], out: [0, 127] } } }),
  ] });
  const after = G.removeNode(withRoutes, catalog, 'drive');
  assert.deepEqual(Object.keys(after.nodes[0].sidechain), ['time_ms']);
  const lone = Object.assign({}, g, { nodes: [g.nodes[0], Object.assign({}, g.nodes[1], { sidechain: { mix: { source: 'drive', in: [0, 127], out: [0, 127] } } })] });
  assert.equal('sidechain' in G.removeNode(lone, catalog, 'drive').nodes[0], false);
});
