'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const M = require('../../lib/marquee.js');

test('no motion when the text fits (with a pixel of slack)', () => {
  assert.equal(M.plan(100, 100).on, false);
  assert.equal(M.plan(100.8, 100).on, false);
  assert.equal(M.plan(50, 0).on, false, 'hidden element: leave it');
});

test('overflowing text scrolls by the overflow, slower for longer text, never too fast', () => {
  const short = M.plan(110, 100);
  assert.deepEqual([short.on, short.shift], [true, -10]);
  const long = M.plan(400, 100);
  assert.equal(long.shift, -300);
  assert.ok(long.seconds > short.seconds);
  assert.ok(short.seconds >= M.MIN_SECONDS);
  assert.ok(300 / long.seconds <= M.SPEED_PX_S * 1.01, 'speed bounded');
});

test('a running scroll is left alone when the overflow barely changes', () => {
  assert.equal(M.sameShift(-100, -100.6), true);
  assert.equal(M.sameShift(-100, -104), false);
});

test('widthCh: the longest of every value a readout can show, in characters', () => {
  assert.equal(M.widthCh(['−∞', '−120.0', '+12.0']), 6);
  assert.equal(M.widthCh([]), 0);
  assert.equal(M.widthCh(['380 ms', '1 000 ms', '5 ms']), 8);
});
