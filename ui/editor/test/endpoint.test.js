'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const E = require('../../lib/endpoint.js');

const store = (v) => ({ getItem: (k) => (k === E.CLIENT_KEY ? v : null) });

test('from disk: the loopback engine with the session token', () => {
  const ep = E.resolve({ protocol: 'file:', host: '', search: '?ws=127.0.0.1:9000&token=abc' }, store(null));
  assert.equal(ep.url, 'ws://127.0.0.1:9000/?token=abc');
  assert.ok(!ep.ignored && !ep.missingToken);
});

test('from disk: a non-local address is ignored', () => {
  const ep = E.resolve({ protocol: 'file:', host: '', search: '?ws=10.0.0.5:8787' }, store(null));
  assert.equal(ep.address, E.DEFAULT_ADDRESS);
  assert.ok(ep.ignored && ep.missingToken);
});

test('served by a device: back to its own origin with the client token', () => {
  const ep = E.resolve({ protocol: 'http:', host: 'heph.local:8787', search: '' }, store('c0ffee'));
  assert.equal(ep.url, 'ws://heph.local:8787/?client=c0ffee');
  assert.ok(ep.paired);
});

test('served by a device: a session token wins over pairing', () => {
  const ep = E.resolve({ protocol: 'http:', host: '192.168.1.9:8787', search: '?token=t1' }, store(null));
  assert.equal(ep.url, 'ws://192.168.1.9:8787/?token=t1');
});

test('served by a device without a client token: pair first', () => {
  const ep = E.resolve({ protocol: 'http:', host: 'heph.local:8787', search: '' }, store(null));
  assert.ok(ep.mustPair);
  assert.equal(E.pairUrl({ pathname: '/live/', search: '?lang=it' }), '/pair/?next=%2Flive%2F%3Flang%3Dit');
});

test('the pairing page only returns to paths of the device', () => {
  assert.equal(E.nextUrl('?next=%2Flive%2F'), '/live/');
  assert.equal(E.nextUrl('?next=https%3A%2F%2Fevil.example'), '/');
  assert.equal(E.nextUrl('?next=%2F%2Fevil.example'), '/');
  assert.equal(E.nextUrl(''), '/');
  assert.equal(E.nextUrl('?next=%2F%09%2Fevil.example'), '/');
  assert.equal(E.nextUrl('?next=%2F%5Cevil.example'), '/');
});

test('a refused paired client forgets its token and pairs again', () => {
  const handlers = {};
  const client = { on: (n, f) => { handlers[n] = f; }, close: () => { client.closed = true; } };
  const removed = [];
  const loc = { pathname: '/editor/', search: '', assign: (u) => { loc.to = u; } };
  E.watch(client, { paired: true }, loc, { removeItem: (k) => removed.push(k) });
  handlers.close({ code: 1008 });
  assert.deepEqual(removed, [E.CLIENT_KEY]);
  assert.equal(loc.to, '/pair/?next=%2Feditor%2F');
  assert.ok(client.closed);
});

test('a dropped connection after it opened is not a refusal', () => {
  const handlers = {};
  const client = { on: (n, f) => { handlers[n] = f; }, close() {} };
  const loc = { assign: () => assert.fail('must not leave') };
  E.watch(client, { paired: true }, loc, { removeItem: () => assert.fail('must keep the token') });
  handlers.open();
  handlers.close({ code: 1006 });
});
