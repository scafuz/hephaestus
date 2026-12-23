'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const Icons = require('../js/icons.js');

// Every node type the engine declares (kTypeId in its node headers).
function engineTypes() {
  const dir = path.join(__dirname, '../../../core/engine/include/hep/engine/nodes');
  const types = [];
  for (const f of fs.readdirSync(dir)) {
    const m = /kTypeId\s*=\s*"([^"]+)"/.exec(fs.readFileSync(path.join(dir, f), 'utf8'));
    if (m) types.push(m[1]);
  }
  return types;
}

test('every engine block has its own icon', () => {
  const types = engineTypes();
  assert.ok(types.length >= 20, 'node headers found');
  for (const type of types) {
    assert.ok(Icons.hasIcon(type), `${type} has no icon`);
    assert.ok(Icons.path(Icons.kindOf(type)).length > 0, `${type} draws nothing`);
  }
});

test('unknown types fall back to a generic icon', () => {
  assert.equal(Icons.hasIcon('vendor.thing'), false);
  assert.equal(Icons.kindOf('vendor.thing'), Icons.FALLBACK);
  assert.ok(Icons.path(Icons.FALLBACK).length > 0);
  assert.equal(Icons.path('no-such-kind'), Icons.path(Icons.FALLBACK));
});

test('the parallel pair has an icon', () => {
  assert.ok(Icons.path(Icons.kindOf(Icons.PARALLEL)).length > 0);
});

test('paths are plain SVG path data on the 24 grid', () => {
  for (const kind of Icons.kinds()) {
    const d = Icons.path(kind);
    assert.match(d, /^[MmLlHhVvCcSsQqTtAaZz0-9 .,-]+$/, kind);
    for (const n of d.match(/-?\d*\.?\d+/g)) assert.ok(Math.abs(Number(n)) <= 24, `${kind}: ${n} off the grid`);
  }
});

test('stroke is thicker at small sizes', () => {
  assert.equal(Icons.strokeWidth(16), 1.9);
  assert.equal(Icons.strokeWidth(26), 1.6);
});
