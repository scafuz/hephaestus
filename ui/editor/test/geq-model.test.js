'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const Q = require('../js/geq-model.js');

// The engine's tables: constexpr double kGuitar7[] = {100, 200, ...};
function engineTables() {
  const src = fs.readFileSync(path.join(__dirname, '../../../core/engine/src/nodes/geq_node.cpp'), 'utf8');
  const out = {};
  for (const m of src.matchAll(/constexpr double k(Guitar|Bass)(\d+)\[\] = \{([^}]+)\}/g)) {
    out[m[1].toLowerCase() + m[2]] = m[3].split(',').map(Number);
  }
  return out;
}

const band = (k) => ({ id: 'band_' + k, name: 'Band ' + k, type: 'continuous', min: -12, max: 12, default: 0, step: 0.1 });
const descriptor = (type) => ({
  type,
  params: [{ id: 'bands', type: 'enum', enumLabels: ['5', '7', '11'], default: 1 }, ...[...Array(11).keys()].map((i) => band(i + 1)), { id: 'level', type: 'continuous' }],
});

test('band centres match the engine', () => {
  const e = engineTables();
  for (const n of [5, 7, 11]) {
    assert.deepEqual(Q.centres('hep.geq', n), e['guitar' + n], 'guitar ' + n);
    assert.deepEqual(Q.centres('hep.geq_bass', n), e['bass' + n], 'bass ' + n);
  }
});

test('the band count comes from the enum index', () => {
  assert.equal(Q.bandCount(0), 5);
  assert.equal(Q.bandCount(1), 7);
  assert.equal(Q.bandCount(2), 11);
  assert.equal(Q.bandCount(9), 11);
  assert.ok(Q.isGeq('hep.geq') && Q.isGeq('hep.geq_bass') && !Q.isGeq('hep.eq'));
});

test('Q follows the spacing: an octave apart is √2', () => {
  const c = Q.centres('hep.geq', 7);
  assert.ok(Math.abs(Q.qAt(c, 3) - Math.SQRT2) < 1e-9);
  assert.ok(Q.qAt(Q.centres('hep.geq', 11), 5) > 2, '2/3 octave is narrower');
});

test('band names localise the kHz decimals', () => {
  assert.deepEqual([63, 1000, 1250, 1600].map((hz) => Q.name(hz)), ['63 Hz', '1 kHz', '1.25 kHz', '1.6 kHz']);
  assert.equal(Q.name(2500, (v, d) => v.toFixed(d).replace('.', ',')), '2,5 kHz');
  assert.deepEqual([63, 1000, 1250, 6300].map((hz) => Q.short(hz)), ['63', '1k', '1.25k', '6.3k']);
});

test('present shows the bands of the layout as faders named by frequency', () => {
  const d = descriptor('hep.geq_bass');
  const shown = Q.present(d, 0);
  assert.deepEqual(shown.params.map((p) => p.id), ['bands', 'band_1', 'band_2', 'band_3', 'band_4', 'band_5', 'level']);
  assert.equal(shown.params[1].widget, 'fader');
  assert.equal(shown.params[1].name, '40 Hz');
  assert.equal(shown.params[5].name, '2.5 kHz');
  assert.equal(shown.params[5].short, '2.5k');
  assert.equal(d.params[1].name, 'Band 1', 'the catalog descriptor is not changed');
  assert.equal(Q.present({ type: 'hep.eq', params: [] }, 0).type, 'hep.eq');
});

test('response peaks at a boosted band and sums the level', () => {
  const pts = Q.response('hep.geq', (id, f) => ({ bands: 1, band_4: 9, level: -2 }[id] ?? f), 200);
  const at = (hz) => pts.reduce((a, b) => (Math.abs(Math.log(b.f / hz)) < Math.abs(Math.log(a.f / hz)) ? b : a)).db;
  assert.ok(Math.abs(at(800) - 7) < 0.3, 'band 4 = 800 Hz: +9 − 2 = ' + at(800));
  assert.ok(Math.abs(at(20000) + 2) < 0.5, 'far away only the level');
});
