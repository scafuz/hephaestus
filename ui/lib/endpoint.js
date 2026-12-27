/*
 * Where a page finds its engine. Plain script (no modules, no build) like
 * hep-client.js; UMD: window.HepEndpoint in pages, module.exports under node:test.
 *
 *  - Opened from disk or a desktop app: the loopback engine named by ?ws=
 *    (127.0.0.1 / localhost only) with the session token ?token=.
 *  - Served by a device (http://<device>:8787/…, ADR-0006): the page connects
 *    back to its own origin, with ?token= if given, else the client token this
 *    browser received when it was paired; without one it goes to /pair/.
 */
(function (root) {
  'use strict';

  const DEFAULT_ADDRESS = '127.0.0.1:8787';
  const LOCAL_ADDRESS = /^(127\.0\.0\.1|localhost|\[::1\]):\d{1,5}$/;
  const CLIENT_KEY = 'hep.client';
  const POLICY_VIOLATION = 1008; // the server refused the connection

  function servedByDevice(loc) {
    return (loc.protocol === 'http:' || loc.protocol === 'https:') && !!loc.host;
  }

  /**
   * { url, address, ignored, missingToken, mustPair, paired }. `storage` is a
   * Storage-like object (getItem); `loc` has protocol, host, pathname, search.
   */
  function resolve(loc, storage) {
    const query = new URLSearchParams(loc.search || '');
    const token = query.get('token') || '';
    const requested = query.get('ws');
    if (!requested && servedByDevice(loc)) {
      const scheme = loc.protocol === 'https:' ? 'wss://' : 'ws://';
      const base = scheme + loc.host + '/';
      if (token) return { url: base + '?token=' + encodeURIComponent(token), address: loc.host };
      const client = storage && storage.getItem(CLIENT_KEY);
      if (client) return { url: base + '?client=' + encodeURIComponent(client), address: loc.host, paired: true };
      return { url: '', address: loc.host, mustPair: true };
    }
    const wanted = requested || DEFAULT_ADDRESS;
    const address = LOCAL_ADDRESS.test(wanted) ? wanted : DEFAULT_ADDRESS;
    return {
      url: 'ws://' + address + '/?token=' + encodeURIComponent(token),
      address,
      ignored: address !== wanted,
      missingToken: !token,
    };
  }

  /** The pairing page, coming back to this one once paired. */
  function pairUrl(loc) {
    return '/pair/?next=' + encodeURIComponent((loc.pathname || '/') + (loc.search || ''));
  }

  /** Where the pairing page sends the browser back: a path of this device only. */
  function nextUrl(search) {
    const next = new URLSearchParams(search || '').get('next') || '/';
    // One leading slash, no backslash or control characters (browsers drop tabs
    // and newlines, so "/\t/evil" would become "//evil").
    return /^\/(?![\/\\])[^\\\x00-\x1f\x7f]*$/.test(next) ? next : '/';
  }

  /**
   * A page served by the device that the engine refuses (client revoked, file
   * lost) forgets its client token and pairs again. Call after connect().
   */
  function watch(client, ep, loc, storage) {
    if (!ep.paired) return;
    let opened = false;
    client.on('open', () => { opened = true; });
    client.on('close', (e) => {
      if (opened || !e || e.code !== POLICY_VIOLATION) return;
      storage.removeItem(CLIENT_KEY);
      client.close();
      loc.assign(pairUrl(loc));
    });
  }

  const api = { resolve, pairUrl, nextUrl, watch, CLIENT_KEY, DEFAULT_ADDRESS };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.HepEndpoint = api;
})(typeof window !== 'undefined' ? window : globalThis);
