'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const T = require('../js/tone3000.js');

function memoryStorage() {
  const m = new Map();
  return { getItem: (k) => (m.has(k) ? m.get(k) : null), setItem: (k, v) => m.set(k, String(v)), removeItem: (k) => m.delete(k) };
}

/** fetch double: routes by "METHOD path", records calls. */
function fakeFetch(routes) {
  const calls = [];
  const fn = async (url, init = {}) => {
    const u = new URL(url);
    const key = (init.method || 'GET') + ' ' + u.pathname;
    calls.push({ key, url: u, init });
    const r = routes[key];
    if (!r) return { ok: false, status: 404, json: async () => ({ error: 'nope' }) };
    const out = typeof r === 'function' ? r(u, init, calls) : r;
    const status = out.status || 200;
    return { ok: status < 400, status, json: async () => out.body, arrayBuffer: async () => out.bytes };
  };
  fn.calls = calls;
  return fn;
}

const tokenBody = (n) => ({ access_token: 'acc' + n, refresh_token: 'ref' + n, token_type: 'bearer', expires_in: 3600 });

test('device login: code, pending, then linked and remembered', async () => {
  let polls = 0;
  const fetch = fakeFetch({
    'POST /api/v1/oauth/device_authorization': { body: { device_code: 'dev', user_code: 'ABCD-1234', verification_uri: 'https://www.tone3000.com/activate', expires_in: 600, interval: 5 } },
    'POST /api/v1/oauth/token': () => (++polls === 1 ? { status: 400, body: { error: 'authorization_pending' } } : { body: tokenBody(1) }),
  });
  const storage = memoryStorage();
  const api = T.create({ fetch, storage, now: () => 1000, clientId: 'pub_1' });
  assert.equal(api.isLinked(), false);
  const device = await api.startLogin();
  assert.equal(device.userCode, 'ABCD-1234');
  assert.equal(fetch.calls[0].init.body.get('client_id'), 'pub_1');
  assert.equal(await api.pollLogin(device), 'pending');
  assert.equal(await api.pollLogin(device), 'linked');
  assert.equal(fetch.calls[2].init.body.get('grant_type'), 'urn:ietf:params:oauth:grant-type:device_code');
  assert.equal(T.create({ fetch, storage, now: () => 1000, clientId: 'pub_1' }).isLinked(), true, 'kept across reloads');
});

test('device login: denied or expired codes fail with a code', async () => {
  const fetch = fakeFetch({ 'POST /api/v1/oauth/token': { status: 400, body: { error: 'expired_token' } } });
  const api = T.create({ fetch, storage: memoryStorage(), now: () => 0, clientId: 'pub_1' });
  await assert.rejects(api.pollLogin({ deviceCode: 'd' }), (e) => e.code === 'expired_token');
  await assert.rejects(T.create({ fetch, storage: memoryStorage(), now: () => 0, clientId: '' }).startLogin(), (e) => e.code === 'no_client_id');
});

test('search sends the bearer token and refreshes it when it expires', async () => {
  let t = 0;
  const fetch = fakeFetch({
    'POST /api/v1/oauth/token': { body: tokenBody(2) },
    'GET /api/v1/tones/search': { body: { data: [{ id: 7, title: 'Stack' }], page: 1, page_size: 25, total: 1, total_pages: 1 } },
  });
  const storage = memoryStorage();
  storage.setItem(T.SESSION_KEY, JSON.stringify({ access: 'acc1', refresh: 'ref1', expiresAt: 3600 * 1000 }));
  const api = T.create({ fetch, storage, now: () => t, clientId: 'pub_1' });
  const page = await api.search({ query: 'stack 800', format: 'nam', gears: ['amp', 'pedal'] });
  assert.equal(page.data[0].title, 'Stack');
  const s = fetch.calls[0];
  assert.equal(s.init.headers.Authorization, 'Bearer acc1');
  assert.equal(s.url.searchParams.get('query'), 'stack 800');
  assert.equal(s.url.searchParams.get('format'), 'nam');
  assert.equal(s.url.searchParams.get('gears'), 'amp_pedal');
  assert.equal(s.url.searchParams.get('page_size'), '25');
  t = 3600 * 1000; // expired
  await api.search({ query: 'x', format: 'nam' });
  assert.equal(fetch.calls[1].key, 'POST /api/v1/oauth/token');
  assert.equal(fetch.calls[1].init.body.get('grant_type'), 'refresh_token');
  assert.equal(fetch.calls[2].init.headers.Authorization, 'Bearer acc2');
});

test('a refused refresh unlinks the account', async () => {
  const fetch = fakeFetch({ 'POST /api/v1/oauth/token': { status: 400, body: { error: 'invalid_grant' } } });
  const storage = memoryStorage();
  storage.setItem(T.SESSION_KEY, JSON.stringify({ access: 'a', refresh: 'r', expiresAt: 0 }));
  const api = T.create({ fetch, storage, now: () => 10, clientId: 'pub_1' });
  await assert.rejects(api.search({ query: 'x' }), (e) => e.code === 'not_linked');
  assert.equal(api.isLinked(), false);
});

test('downloads over https; the token goes to TONE3000 only', async () => {
  const fetch = fakeFetch({ 'GET /files/m.nam': { bytes: new Uint8Array([1, 2]).buffer } });
  const storage = memoryStorage();
  storage.setItem(T.SESSION_KEY, JSON.stringify({ access: 'acc', refresh: 'r', expiresAt: 1e12 }));
  const api = T.create({ fetch, storage, now: () => 0, clientId: 'pub_1' });
  const bytes = await api.download({ model_url: 'https://www.tone3000.com/files/m.nam' });
  assert.equal(new Uint8Array(bytes)[1], 2);
  assert.equal(fetch.calls[0].init.headers.Authorization, 'Bearer acc');
  await assert.rejects(api.download({ model_url: 'http://www.tone3000.com/m.nam' }), (e) => e.code === 'untrusted_url');
  await api.download({ model_url: 'https://storage.example/files/m.nam?sig=1' }).catch(() => {});
  assert.equal(fetch.calls.length, 2);
  assert.equal(fetch.calls[1].init.headers, undefined, 'a signed link on another host gets no token');
});

test('mapping a tone to the library: kind, category, collection, origin, file name', () => {
  const tone = { id: 9, title: 'British Stack 2203', gear: 'amp', format: 'nam', license: 'cc-by',
    user: { username: 'tonesmith', display_name: 'Tone Smith' }, url: 'https://www.tone3000.com/tones/stack-9', tags: [] };
  assert.equal(T.kindOf(tone), 'nam');
  assert.equal(T.categoryOf(tone), 'amps');
  assert.equal(T.categoryOf(Object.assign({}, tone, { tags: [{ name: 'Bass' }] })), 'amps/bass');
  assert.equal(T.categoryOf(Object.assign({}, tone, { gear: 'amp-cab' })), 'full-rigs');
  assert.equal(T.categoryOf(Object.assign({}, tone, { gear: 'pedal' })), 'pedals');
  assert.equal(T.categoryOf({ format: 'ir', gear: 'cab', title: 'Boutique 4x12 V30' }), 'cabinets/guitar/4x12');
  assert.equal(T.categoryOf({ format: 'ir', gear: 'cab', title: 'Bass Rig 8x10' }), 'cabinets/bass/8x10');
  assert.equal(T.categoryOf({ format: 'ir', gear: 'cab', title: 'Some cab' }), 'cabinets');
  assert.equal(T.categoryOf({ format: 'ir', gear: 'space', title: 'Hall' }), 'reverbs');
  assert.equal(T.collectionOf(tone), 'British Stack 2203 · Tone Smith');
  assert.deepEqual(T.originOf(tone), { source: 'TONE3000', url: 'https://www.tone3000.com/tones/stack-9', creator: 'Tone Smith', license: 'cc-by', title: 'British Stack 2203' });
  assert.equal(T.fileNameOf({ name: 'Gain 5' }, tone), 'Gain 5.nam');
  assert.equal(T.fileNameOf({ name: 'Cab.wav' }, { format: 'ir', title: 'x' }), 'Cab.wav');
  assert.equal(T.fileNameOf({ name: '' }, tone), 'British Stack 2203.nam');
  assert.equal(T.licenseText('cc-by-nc'), 'CC BY-NC');
  assert.equal(T.licenseText('t3k'), 'TONE3000');
});

test('origin links point to TONE3000 only', () => {
  assert.equal(T.originOf({ title: 'x', url: 'javascript:alert(1)' }).url, T.SITE);
  assert.equal(T.originOf({ title: 'x', url: 'https://evil.example/t' }).url, T.SITE);
});

test('a blocked download names the host', async () => {
  const fetch = async () => { throw new TypeError('Failed to fetch'); };
  const storage = memoryStorage();
  storage.setItem(T.SESSION_KEY, JSON.stringify({ access: 'acc', refresh: 'r', expiresAt: 1e12 }));
  const api = T.create({ fetch, storage, now: () => 0, clientId: 'pub_1' });
  await assert.rejects(api.download({ model_url: 'https://cdn.example/m.nam' }), (e) => e.code === 'blocked' && /cdn\.example/.test(e.message));
});

test('queue: tick and untick models, across tones, never past the batch limit', () => {
  const a = { id: 1, title: 'A' };
  const b = { id: 2, title: 'B' };
  let q = T.toggleQueued([], { id: 10, name: 'lo' }, a);
  q = T.toggleQueued(q, { id: 10, name: 'lo' }, b); // same model id, another tone: another file
  assert.equal(q.length, 2);
  assert.equal(T.isQueued(q, { id: 10 }, a), true);
  const before = q;
  q = T.toggleQueued(q, { id: 10, name: 'lo' }, a);
  assert.equal(q.length, 1);
  assert.equal(before.length, 2); // never changed in place
  const many = Array.from({ length: 30 }, (_, i) => ({ id: 100 + i }));
  q = T.toggleAll(q, many, a);
  assert.equal(q.length, T.MAX_BATCH);
});

test('queue: all models of a tone in, then all out', () => {
  const tone = { id: 7 };
  const models = [{ id: 1 }, { id: 2 }, { id: 3 }];
  let q = T.toggleQueued([], models[1], tone);
  q = T.toggleAll(q, models, tone);
  assert.deepEqual(q.map((x) => x.model.id).sort(), [1, 2, 3]);
  q = T.toggleAll(q, models, tone);
  assert.deepEqual(q, []);
});
