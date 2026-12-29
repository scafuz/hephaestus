'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const L = require('../js/library-model.js');

// Every category the engine gives its blocks (d.category = "…" in the node sources).
function engineCategories() {
  const dir = path.join(__dirname, '../../../core/engine/src/nodes');
  const cats = new Set();
  for (const f of fs.readdirSync(dir)) {
    for (const m of fs.readFileSync(path.join(dir, f), 'utf8').matchAll(/\.category\s*=\s*"([^"]+)"/g)) cats.add(m[1]);
  }
  return [...cats];
}

test('every engine category has a library section', () => {
  const cats = engineCategories();
  assert.ok(cats.length >= 8, 'categories found');
  for (const c of cats.filter((x) => !L.HIDDEN.has(x))) assert.notEqual(L.sectionOf(c), L.OTHER, `${c} has no section`);
});

test('sections follow the signal chain', () => {
  assert.deepEqual(L.SECTIONS.map((s) => s.id), ['io', 'drive', 'sim', 'mod', 'time', 'util']); // IN and OUT first: a chain starts there
});

test('simulators gather amps, NAM, preamps, cabs and IRs', () => {
  assert.equal(L.sectionOf('amp'), 'sim');
  assert.equal(L.sectionOf('cab'), 'sim');
  assert.equal(L.sectionOf('delay'), 'time');
  assert.equal(L.sectionOf('reverb'), 'time');
  assert.equal(L.sectionOf('routing'), 'util');
});

test('unknown categories go last, under "other"', () => {
  assert.equal(L.sectionOf('vendor-thing'), L.OTHER);
});

test('group: sections in order, empty ones dropped, items sorted by name, input untouched', () => {
  const items = [
    { name: 'Reverb', category: 'reverb' }, { name: 'Amp', category: 'amp' },
    { name: 'Delay', category: 'delay' }, { name: 'Odd', category: 'vendor' },
  ];
  const copy = JSON.parse(JSON.stringify(items));
  const out = L.group(items, (a, b) => a.name.localeCompare(b.name));
  assert.deepEqual(out.map((g) => g.id), ['sim', 'time', L.OTHER]);
  assert.deepEqual(out[1].items.map((d) => d.name), ['Delay', 'Reverb']);
  assert.deepEqual(items, copy);
});

test('the LIVE console nodes are not offered as blocks', () => {
  const groups = L.group([{ type: 'hep.strip', category: 'console' }, { type: 'hep.gain', category: 'utility' }], () => 0);
  assert.deepEqual(groups.flatMap((g) => g.items.map((d) => d.type)), ['hep.gain']);
});
