'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const P = require('../../live/js/live-palette.js');

const catalog = new Map([
  ['hep.comp', { type: 'hep.comp', name: 'Compressor', category: 'dynamics' }],
  ['hep.nam', { type: 'hep.nam', name: 'NAM model', category: 'amp' }],
  ['hep.ir', { type: 'hep.ir', name: 'IR loader', category: 'cab' }],
  ['hep.chorus', { type: 'hep.chorus', name: 'Chorus', category: 'modulation' }],
  ['hep.delay', { type: 'hep.delay', name: 'Delay', category: 'delay' }],
  ['hep.strip', { type: 'hep.strip', name: 'Strip', category: 'console' }],
]);

test('the palette groups the insert types by library section, in chain order', () => {
  const groups = P.groups(['hep.delay', 'hep.chorus', 'hep.nam', 'hep.comp', 'hep.ir', 'hep.unknown'], catalog, (d) => d.name);
  assert.deepEqual(groups.map((g) => g.id), ['drive', 'sim', 'mod', 'time']);
  assert.deepEqual(groups[1].items.map((i) => i.type), ['hep.ir', 'hep.nam'], 'sorted by translated name');
  assert.equal(groups[0].items[0].name, 'Compressor');
});

test('types the engine does not offer stay out of the palette', () => {
  const groups = P.groups(['hep.strip', 'hep.missing'], catalog, (d) => d.name);
  assert.deepEqual(groups, []);
});
