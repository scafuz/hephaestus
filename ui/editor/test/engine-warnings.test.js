'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const W = require('../js/engine-warnings.js');

test('the latency warning becomes a translated finding with its numbers', () => {
  const ack = { type: 'ack', warnings: [{ severity: 'warning', path: 'nodes[3]',
    message: 'paths with different latency (0 vs 64 samples) are summed here; latency compensation is not implemented yet' }] };
  assert.deepEqual(W.fromAck(ack), [{ level: 'warning', i18n: 'graph.warn.latency', vars: { min: 0, max: 64 }, at: 'nodes[3]' }]);
});

test('another engine warning keeps its own text', () => {
  assert.deepEqual(W.fromAck({ warnings: [{ severity: 'warning', path: '', message: 'something else' }] }),
    [{ level: 'warning', i18n: 'graph.warn.engine', vars: { message: 'something else' }, at: '' }]);
});

test('no warnings, or no ack, give none', () => {
  assert.deepEqual(W.fromAck({ type: 'ack' }), []);
  assert.deepEqual(W.fromAck(null), []);
});
