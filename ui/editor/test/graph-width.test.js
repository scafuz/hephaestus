'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
global.HepGraph = require('../js/graph-model.js');
const W = require('../js/graph-width.js');

const cat = new Map([
  ['hep.drive', { type: 'hep.drive', inputs: 1, outputs: 1, maxChannels: 2, params: [] }],
  ['hep.chorus', { type: 'hep.chorus', inputs: 1, outputs: 2, maxChannels: 2, params: [] }],
  ['hep.flanger', { type: 'hep.flanger', inputs: 2, outputs: 2, maxChannels: 1, params: [] }],
  ['hep.eq', { type: 'hep.eq', inputs: 1, outputs: 1, maxChannels: 2, params: [] }],
  ['hep.synth', { type: 'hep.synth', inputs: 1, outputs: 1, maxChannels: 1, params: [] }],
]);
const ends = (g) => g.connections.map((c) => c.from + '>' + c.to).sort();
const graph = (nodes, connections, io) => ({ version: 1, io: io || { inputs: 1, outputs: 2 }, nodes, connections });

// in → drive → chorus → eq → Main L/R: the chorus makes the stereo image.
const chorusRig = graph([{ id: 'drive', type: 'hep.drive' }, { id: 'cho', type: 'hep.chorus' }, { id: 'eq', type: 'hep.eq' }], [
  { from: 'in:0', to: 'drive:0' }, { from: 'drive:0', to: 'cho:0' }, { from: 'cho:0', to: 'eq:0' }, { from: 'cho:1', to: 'eq:1' },
  { from: 'eq:0', to: 'out:0' }, { from: 'eq:1', to: 'out:1' }]);

test('widthOf: what each side runs and what it may become', () => {
  assert.deepEqual(W.widthOf(chorusRig, cat, 'cho'), { input: 'mono', output: 'stereo', canStereoIn: false, canMonoOut: true });
  assert.deepEqual(W.widthOf(chorusRig, cat, 'eq'), { input: 'stereo', output: 'stereo', canStereoIn: true, canMonoOut: true });
  assert.deepEqual(W.widthOf(chorusRig, cat, 'drive'), { input: 'mono', output: 'mono', canStereoIn: false, canMonoOut: false });
});

test('mono output: what took the right side takes the left, and the blocks after narrow back', () => {
  const g = W.setOutput(chorusRig, cat, 'cho', false);
  assert.deepEqual(ends(g), ['cho:0>eq:0', 'drive:0>cho:0', 'eq:0>out:0', 'eq:0>out:1', 'in:0>drive:0']);
  assert.equal(W.widthOf(g, cat, 'cho').output, 'mono');
  assert.deepEqual(ends(W.setOutput(g, cat, 'cho', true)), ends(chorusRig));
});

test('mono input on a stereo cable: the block takes the left side only, and keeps its own stereo output', () => {
  const g = W.setInput(chorusRig, cat, 'eq', false);
  assert.deepEqual(ends(g), ['cho:0>eq:0', 'drive:0>cho:0', 'eq:0>out:0', 'eq:0>out:1', 'in:0>drive:0']);
  assert.equal(W.widthOf(g, cat, 'eq').canStereoIn, true);
  assert.deepEqual(ends(W.setInput(g, cat, 'eq', true)), ends(chorusRig));
});

test('a two-input block (flanger): mono input feeds both inputs the left side; mono output leaves its right unused', () => {
  const g = graph([{ id: 'cho', type: 'hep.chorus' }, { id: 'fl', type: 'hep.flanger' }], [
    { from: 'in:0', to: 'cho:0' }, { from: 'cho:0', to: 'fl:0' }, { from: 'cho:1', to: 'fl:1' }, { from: 'fl:0', to: 'out:0' }, { from: 'fl:1', to: 'out:1' }]);
  const monoIn = W.setInput(g, cat, 'fl', false);
  assert.ok(ends(monoIn).includes('cho:0>fl:1'));
  assert.equal(W.widthOf(monoIn, cat, 'fl').input, 'mono');
  const monoOut = W.setOutput(g, cat, 'fl', false);
  assert.deepEqual(ends(monoOut).filter((e) => e.includes('out:')), ['fl:0>out:0', 'fl:0>out:1']);
});

test('a stereo input or output it cannot have is refused with the reason', () => {
  assert.throws(() => W.setInput(chorusRig, cat, 'cho', true), /no stereo signal/);
  const synth = graph([{ id: 'cho', type: 'hep.chorus' }, { id: 's', type: 'hep.synth' }],
    [{ from: 'in:0', to: 'cho:0' }, { from: 'cho:0', to: 's:0' }, { from: 's:0', to: 'out:0' }]);
  assert.throws(() => W.setInput(synth, cat, 's', true), /mono only/);
  assert.throws(() => W.setOutput(chorusRig, cat, 'drive', true), /mono output/);
});

test('reapply: a moved block gets back the width it had', () => {
  const g = W.setOutput(chorusRig, cat, 'cho', false);
  const before = W.widthOf(g, cat, 'cho');
  assert.deepEqual(ends(W.reapply(chorusRig, cat, 'cho', before)), ends(g));
});

test('channelMode: a block whose right output is unused runs mono out', () => {
  const g = W.setOutput(chorusRig, cat, 'cho', false);
  assert.equal(HepGraph.channelMode(g, cat, 'cho').mode, 'mono');
  assert.equal(HepGraph.channelMode(chorusRig, cat, 'cho').mode, 'monoToStereo');
});
