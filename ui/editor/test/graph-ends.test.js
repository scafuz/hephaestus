'use strict';
// Inputs and outputs as blocks over the in:N / out:N ends (ADR-0007).
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
global.HepGraph = require('../js/graph-model.js');
const E = require('../js/graph-ends.js');

const catalog = new Map([
  ['hep.drive', { type: 'hep.drive', inputs: 1, outputs: 1, maxChannels: 2 }],
  ['hep.delay', { type: 'hep.delay', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.reverb', { type: 'hep.reverb', inputs: 1, outputs: 2, maxChannels: 2 }],
  ['hep.flanger', { type: 'hep.flanger', inputs: 2, outputs: 2, maxChannels: 1 }],
  ['hep.vocoder', { type: 'hep.vocoder', inputs: 2, outputs: 2, maxChannels: 1, inputRoles: ['main', 'aux'] }],
  ['hep.split', { type: 'hep.split', inputs: 1, outputs: 2, maxChannels: 1 }],
  ['hep.mix', { type: 'hep.mix', inputs: 2, outputs: 1, maxChannels: 1 }],
]);

const deepFreeze = (o) => {
  if (o && typeof o === 'object') {
    Object.values(o).forEach(deepFreeze);
    Object.freeze(o);
  }
  return o;
};
const graph = (nodes, connections, extra) => deepFreeze(Object.assign({ version: 1, io: { inputs: 4, outputs: 4 }, nodes, connections }, extra));
const brief = (list) => list.map((e) => [e.id, e.kind, e.ports, e.declared]);

// Four-cable method: guitar → drive → amp input; amp send → delay → amp return.
const fourCable = () => graph([{ id: 'drive', type: 'hep.drive' }, { id: 'delay', type: 'hep.delay' }], [
  { from: 'in:0', to: 'drive:0' }, { from: 'drive:0', to: 'out:2' },
  { from: 'in:1', to: 'delay:0' }, { from: 'delay:0', to: 'out:3' },
]);
// in:0 → reverb (mono → stereo) → out L/R
const stereoOut = () => graph([{ id: 'verb', type: 'hep.reverb' }],
  [{ from: 'in:0', to: 'verb:0' }, { from: 'verb:0', to: 'out:0' }, { from: 'verb:1', to: 'out:1' }]);
// guitar in:0 → vocoder carrier; mic in:1 → voice
const vocoded = () => graph([{ id: 'voc', type: 'hep.vocoder' }], [
  { from: 'in:0', to: 'voc:0' }, { from: 'in:1', to: 'voc:1' }, { from: 'voc:0', to: 'out:0' }, { from: 'voc:1', to: 'out:1' },
]);

test('ends of an old graph are inferred from its connections', () => {
  assert.deepEqual(brief(E.ends(fourCable(), catalog)),
    [['in:0', 'in', [0], false], ['in:1', 'in', [1], false], ['out:2', 'out', [2], false], ['out:3', 'out', [3], false]]);
  assert.deepEqual(brief(E.ends(stereoOut(), catalog)), [['in:0', 'in', [0], false], ['out:0', 'out', [0, 1], false]]);
});

test('a stereo pair into a block is one stereo IN', () => {
  const g = graph([{ id: 'fl', type: 'hep.flanger' }], [
    { from: 'in:0', to: 'fl:0' }, { from: 'in:1', to: 'fl:1' }, { from: 'fl:0', to: 'out:0' }, { from: 'fl:1', to: 'out:1' },
  ]);
  assert.deepEqual(brief(E.ends(g, catalog)), [['in:0', 'in', [0, 1], false], ['out:0', 'out', [0, 1], false]]);
});

test('a guitar and a mic on adjacent inputs into a vocoder are two mono INs', () => {
  assert.deepEqual(E.ends(vocoded(), catalog).filter((e) => e.kind === 'in').map((e) => e.ports), [[0], [1]]);
});

test('declared ends win, and an IN not wired yet survives', () => {
  const g = E.addEnd(stereoOut(), catalog, 'in', [2, 3]);
  assert.deepEqual(brief(E.ends(g, catalog)),
    [['in:0', 'in', [0], true], ['in:2', 'in', [2, 3], true], ['out:0', 'out', [0, 1], true]]);
  assert.deepEqual(g.ui.rig.ends.map((e) => [e.kind, e.ports]), [['in', [0]], ['out', [0, 1]], ['in', [2, 3]]]);
});

test('writing the ends keeps what else the graph keeps in ui', () => {
  const g = E.addEnd(graph([], [], { ui: { kind: 'live', show: { name: 'x' } } }), catalog, 'out', [0]);
  assert.equal(g.ui.kind, 'live');
  assert.deepEqual(g.ui.show, { name: 'x' });
  assert.equal(g.ui.rig.version, 1);
});

test('an end grows the interface counts it needs', () => {
  const g = E.addEnd(graph([], [], { io: { inputs: 1, outputs: 2 } }), catalog, 'in', [4, 5]);
  assert.equal(g.io.inputs, 6);
});

test('a port belongs to one end only', () => {
  assert.throws(() => E.addEnd(stereoOut(), catalog, 'out', [1]), (e) => e.i18n === 'io.errors.outputInUse' && e.vars.n === 2);
  assert.throws(() => E.addEnd(stereoOut(), catalog, 'in', [0]), (e) => e.i18n === 'io.errors.inputInUse');
  assert.throws(() => E.addEnd(stereoOut(), catalog, 'in', [3, 5]), (e) => e.i18n === 'io.errors.badPorts');
});

test('malformed or clashing declared ends are ignored', () => {
  const g = graph([], [], { ui: { rig: { version: 1, ends: [{ kind: 'in', ports: [0] }, { kind: 'in', ports: [0, 1] }, { kind: 'x', ports: [2] }, { kind: 'out', ports: ['a'] }] } } });
  assert.deepEqual(brief(E.ends(g, catalog)), [['in:0', 'in', [0], true]]);
});

test('removing an IN drops its cables, the blocks stay', () => {
  const g = E.removeEnd(fourCable(), catalog, 'in:1');
  assert.ok(!g.connections.some((c) => c.from === 'in:1'));
  assert.ok(g.nodes.some((n) => n.id === 'delay'));
  assert.deepEqual(E.ends(g, catalog).map((e) => e.id), ['in:0', 'out:2', 'out:3']);
});

test('removing an OUT leaves what fed it open', () => {
  const g = E.removeEnd(stereoOut(), catalog, 'out:0');
  assert.ok(!g.connections.some((c) => c.to.startsWith('out:')));
  assert.deepEqual(E.ends(g, catalog).map((e) => e.id), ['in:0']);
});

test('rebinding moves an end and its pair, and refuses a taken port', () => {
  const g = E.rebind(stereoOut(), catalog, 'out:0', 2);
  assert.deepEqual(g.connections.filter((c) => c.to.startsWith('out:')).map((c) => c.to).sort(), ['out:2', 'out:3']);
  assert.deepEqual(E.ends(g, catalog).find((e) => e.kind === 'out').ports, [2, 3]);
  assert.throws(() => E.rebind(fourCable(), catalog, 'in:0', 1), (e) => e.i18n === 'io.errors.inputInUse');
});

test('a free port skips every end', () => {
  assert.equal(E.freePort(fourCable(), catalog, 'in', 4), 2);
  assert.equal(E.freePort(fourCable(), catalog, 'out', 4), 0);
  assert.equal(E.freePort(fourCable(), catalog, 'in', 2), null);
});

test('an OUT turns stereo and back; a stereo source into a mono OUT folds L+R at -6 dB', () => {
  const mono = E.setEndWidth(stereoOut(), catalog, 'out:0', false, 4);
  const into = mono.connections.filter((c) => c.to === 'out:0');
  assert.deepEqual(into.map((c) => c.from).sort(), ['verb:0', 'verb:1']);
  assert.ok(into.every((c) => Math.abs(c.gainDb + 6.02) < 0.01));
  assert.deepEqual(E.ends(mono, catalog).find((e) => e.kind === 'out').ports, [0]);
  const back = E.setEndWidth(mono, catalog, 'out:0', true, 4);
  assert.deepEqual(back.connections.filter((c) => c.to.startsWith('out:')).map((c) => [c.from, c.to, c.gainDb]).sort(),
    [['verb:0', 'out:0', undefined], ['verb:1', 'out:1', undefined]]);
});

test('an IN turns stereo: the blocks it feeds take the right side', () => {
  const g = E.setEndWidth(stereoOut(), catalog, 'in:0', true, 4);
  assert.ok(g.connections.some((c) => c.from === 'in:1' && c.to === 'verb:1'));
  assert.deepEqual(E.ends(g, catalog).find((e) => e.kind === 'in').ports, [0, 1]);
  const back = E.setEndWidth(g, catalog, 'in:0', false, 4);
  assert.ok(!back.connections.some((c) => c.from === 'in:1'));
});

test('diagnose: a clean rig has nothing to say', () => {
  assert.deepEqual(E.diagnose(stereoOut(), catalog), []);
  assert.deepEqual(E.diagnose(fourCable(), catalog), []);
});

test('diagnose: dangling branch, unfed block, unused IN, silent OUT', () => {
  const base = graph([{ id: 'drive', type: 'hep.drive' }, { id: 'delay', type: 'hep.delay' }], [
    { from: 'in:0', to: 'drive:0' }, { from: 'delay:0', to: 'out:0' },
  ]);
  const g = E.addEnd(E.addEnd(base, catalog, 'in', [1]), catalog, 'out', [1]);
  const found = E.diagnose(g, catalog).map((d) => [d.level, d.i18n, d.at]).sort();
  assert.deepEqual(found, [
    ['warning', 'graph.warn.danglingBranch', 'drive'],
    ['warning', 'graph.warn.silentOut', 'out:1'],
    ['warning', 'graph.warn.unfedBlock', 'delay'],
    ['warning', 'graph.warn.unusedIn', 'in:1'],
  ]);
});

test('diagnose: a loop is an error', () => {
  const g = graph([{ id: 'a', type: 'hep.drive' }, { id: 'b', type: 'hep.drive' }], [
    { from: 'in:0', to: 'a:0' }, { from: 'a:0', to: 'b:0' }, { from: 'b:0', to: 'a:0' }, { from: 'b:0', to: 'out:0' },
  ]);
  assert.ok(E.diagnose(g, catalog).some((d) => d.level === 'error' && d.i18n === 'graph.warn.loop'));
});

test('diagnose: a folded mono OUT is worth a note', () => {
  const mono = E.setEndWidth(stereoOut(), catalog, 'out:0', false, 4);
  assert.deepEqual(E.diagnose(mono, catalog).map((d) => [d.level, d.i18n, d.at]), [['info', 'graph.warn.foldToMono', 'out:0']]);
});

test('diagnose: an unwired voice input is fine', () => {
  const g = graph([{ id: 'voc', type: 'hep.vocoder' }], [{ from: 'in:0', to: 'voc:0' }, { from: 'voc:0', to: 'out:0' }, { from: 'voc:1', to: 'out:1' }]);
  assert.deepEqual(E.diagnose(g, catalog), []);
});

test('components: one per connected chain, with its INs, OUTs and blocks; an unwired end stands alone', () => {
  const g = E.addEnd(fourCable(), catalog, 'out', [0]);
  assert.deepEqual(E.components(g, catalog).map((c) => [c.key, c.ins.map((e) => e.id), c.outs.map((e) => e.id), c.nodes]), [
    ['in:0', ['in:0'], ['out:2'], ['drive']],
    ['in:1', ['in:1'], ['out:3'], ['delay']],
    ['out:0', [], ['out:0'], []],
  ]);
});

test('components: a split to two OUTs is one chain with both OUTs', () => {
  const g = graph([{ id: 'split', type: 'hep.split', config: { branches: 2, channels: 1 } }, { id: 'drive', type: 'hep.drive' }], [
    { from: 'in:0', to: 'split:0' }, { from: 'split:0', to: 'drive:0' }, { from: 'drive:0', to: 'out:0' }, { from: 'split:1', to: 'out:2' },
  ]);
  const [c] = E.components(g, catalog);
  assert.deepEqual([c.ins.map((e) => e.id), c.outs.map((e) => e.id), c.nodes], [['in:0'], ['out:0', 'out:2'], ['split', 'drive']]);
  assert.equal(E.components(g, catalog).length, 1);
});

test('components: the sub-graph of a chain keeps only its blocks and cables', () => {
  const [, second] = E.components(fourCable(), catalog);
  const sub = E.subgraph(fourCable(), second);
  assert.deepEqual(sub.nodes.map((n) => n.id), ['delay']);
  assert.deepEqual(sub.connections.map((c) => c.from + '>' + c.to), ['in:1>delay:0', 'delay:0>out:3']);
});
