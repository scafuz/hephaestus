'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const L = require('../js/graph-layout.js');

const split = { id: 'split', type: 'hep.split', params: {}, config: { branches: 2, channels: 1 } };
const mix = { id: 'mix', type: 'hep.mix', params: {}, config: { branches: 2, channels: 1 } };
const block = (id) => ({ id, type: 'hep.drive', params: {} });
const edge = (from, to) => ({ from, to });

// in → split ⇒ branch 1: a → b → c, branch 2: d → mix → out
const uneven = () => ({
  version: 1, io: { inputs: 1, outputs: 1 },
  nodes: [split, mix, block('a'), block('b'), block('c'), block('d')],
  connections: [edge('in:0', 'split:0'), edge('split:0', 'a:0'), edge('a:0', 'b:0'), edge('b:0', 'c:0'), edge('c:0', 'mix:0'),
    edge('split:1', 'd:0'), edge('d:0', 'mix:1'), edge('mix:0', 'out:0')],
});

// in → split ⇒ branch 1: a → b, branch 2 empty → mix → out
const empty = () => ({
  version: 1, io: { inputs: 1, outputs: 1 },
  nodes: [split, mix, block('a'), block('b')],
  connections: [edge('in:0', 'split:0'), edge('split:0', 'a:0'), edge('a:0', 'b:0'), edge('b:0', 'mix:0'),
    edge('split:1', 'mix:1'), edge('mix:0', 'out:0')],
});

test('a shorter branch runs through passes in every column up to the mix', () => {
  const { columns, passes } = L.placeholders(uneven());
  const pass = passes.get('d>mix');
  assert.equal(pass.ids.length, 2);
  assert.equal(pass.small, false);
  assert.deepEqual(columns, [['split'], ['a', 'd'], ['b', pass.ids[0]], ['c', pass.ids[1]], ['mix']]);
});

test('an empty branch keeps its slot and passes after it', () => {
  const { columns, slots, passes } = L.placeholders(empty());
  const slot = [...slots.values()][0];
  assert.equal(slot.branch, 1);
  const pass = passes.get(slot.id + '>mix');
  assert.equal(pass.ids.length, 1);
  assert.equal(pass.small, true);
  assert.deepEqual(columns, [['split'], ['a', slot.id], ['b', pass.ids[0]], ['mix']]);
});

test('branches of equal length get no passes', () => {
  const g = uneven();
  const even = Object.assign({}, g, {
    nodes: g.nodes.filter((n) => n.id !== 'b' && n.id !== 'c'),
    connections: g.connections.filter((c) => !['a:0>b:0', 'b:0>c:0', 'c:0>mix:0'].includes(c.from + '>' + c.to)).concat([edge('a:0', 'mix:0')]),
  });
  assert.equal(L.placeholders(even).passes.size, 0);
});

test('route lists the waypoints of a cable: slot, then passes', () => {
  const g = empty();
  const lay = L.placeholders(g);
  const slot = [...lay.slots.values()][0];
  const cable = { key: slot.key, from: 'split', to: 'mix' };
  assert.deepEqual(L.route(cable, lay), [{ id: 'split' }, { id: slot.id, kind: 'slot' }, { id: lay.passes.get(slot.id + '>mix').ids[0], kind: 'pass' }, { id: 'mix' }]);
  const u = L.placeholders(uneven());
  const ids = u.passes.get('d>mix').ids;
  assert.deepEqual(L.route({ key: 'k', from: 'd', to: 'mix' }, u), [{ id: 'd' }, { id: ids[0], kind: 'pass' }, { id: ids[1], kind: 'pass' }, { id: 'mix' }]);
  assert.deepEqual(L.route({ key: 'k', from: 'a', to: 'b' }, u), [{ id: 'a' }, { id: 'b' }]);
});

test('placeholders never change the graph', () => {
  const g = uneven();
  const before = JSON.stringify(g);
  L.placeholders(g);
  assert.equal(JSON.stringify(g), before);
});

test('an open end gets a drop box in the column after its source', () => {
  const g = { version: 1, io: { inputs: 2, outputs: 2 },
    nodes: [{ id: 'gate', type: 'hep.gate' }, { id: 'split', type: 'hep.split', config: { branches: 2, channels: 1 } }],
    connections: [{ from: 'in:0', to: 'gate:0' }, { from: 'gate:0', to: 'split:0' }, { from: 'split:0', to: 'out:0' }] };
  const lay = L.placeholders(g, [{ key: 'open:split:1', from: 'split:1' }, { key: 'open:in:1', from: 'in:1' }]);
  assert.deepEqual(lay.columns, [['gate', 'open~in:1'], ['split'], ['open~split:1']]);
  assert.deepEqual([...lay.opens.values()].map((o) => [o.id, o.key, o.from]),
    [['open~split:1', 'open:split:1', 'split:1'], ['open~in:1', 'open:in:1', 'in:1']]);
});

test('without open ends the layout is unchanged', () => {
  const g = { version: 1, io: { inputs: 1, outputs: 1 }, nodes: [{ id: 'a', type: 'x' }], connections: [{ from: 'in:0', to: 'a:0' }, { from: 'a:0', to: 'out:0' }] };
  assert.deepEqual(L.placeholders(g).columns, [['a']]);
  assert.equal(L.placeholders(g).opens.size, 0);
});

test('an IN that feeds deep in the chain sits in the column before its block', () => {
  const g = { version: 1, io: { inputs: 2, outputs: 1 },
    nodes: [{ id: 'gate', type: 'x' }, { id: 'drive', type: 'x' }, { id: 'mix', type: 'hep.mix', config: { branches: 2, channels: 1 } }],
    connections: [{ from: 'in:0', to: 'gate:0' }, { from: 'gate:0', to: 'drive:0' }, { from: 'drive:0', to: 'mix:0' }, { from: 'in:1', to: 'mix:1' }, { from: 'mix:0', to: 'out:0' }] };
  const lay = L.placeholders(g);
  const ins = [{ id: 'in:0', kind: 'in', ports: [0] }, { id: 'in:1', kind: 'in', ports: [1] }];
  const placed = L.placeIns(lay, ins, g);
  assert.deepEqual(placed.lead.map((e) => e.id), ['in:0']);
  assert.deepEqual(placed.columns, [['gate'], ['drive', 'end@in:1'], ['mix']]);
});

test('every IN feeding the first column, or nothing, leads the chain', () => {
  const g = { version: 1, io: { inputs: 2, outputs: 1 }, nodes: [{ id: 'a', type: 'x' }],
    connections: [{ from: 'in:0', to: 'a:0' }, { from: 'a:0', to: 'out:0' }] };
  const ins = [{ id: 'in:0', kind: 'in', ports: [0] }, { id: 'in:1', kind: 'in', ports: [1] }];
  const placed = L.placeIns(L.placeholders(g), ins, g);
  assert.deepEqual(placed.lead.map((e) => e.id), ['in:0', 'in:1']);
  assert.deepEqual(placed.columns, [['a']]);
});
