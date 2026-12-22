/*
 * TONE3000 client (https://www.tone3000.com/api, v1): sign in with the OAuth
 * device flow, search tones, list a tone's models and download one, on the
 * user's request only (API terms: no bulk download, no mirror). The session
 * (access + refresh token) is kept in the given storage; tokens go to
 * TONE3000 hosts only, over https. Also maps a tone to the library: kind,
 * category, collection and the origin kept for attribution.
 * Plain script: window.HepTone3000; Node: module.exports.
 */
(function (global) {
  'use strict';

  const BASE = 'https://www.tone3000.com/api/v1';
  const SITE = 'https://www.tone3000.com';
  const SESSION_KEY = 'hep.tone3000.session';
  const CLIENT_KEY = 'hep.tone3000.clientId';
  const DEVICE_GRANT = 'urn:ietf:params:oauth:grant-type:device_code';
  const PAGE_SIZE = 25;        // the search maximum
  const MODELS_PAGE = 100;
  const REFRESH_MARGIN_MS = 60 * 1000;

  class ApiError extends Error {
    constructor(code, message, status) {
      super(message || code);
      this.code = code;
      this.status = status;
    }
  }

  const isHttps = (raw) => {
    try {
      return new URL(raw).protocol === 'https:';
    } catch (e) {
      return false;
    }
  };

  const trustedUrl = (raw) => {
    try {
      const u = new URL(raw);
      return u.protocol === 'https:' && (u.hostname === 'tone3000.com' || u.hostname.endsWith('.tone3000.com'));
    } catch (e) {
      return false;
    }
  };

  /**
   * @param {{fetch: Function, storage: {getItem, setItem, removeItem}, now?: () => number, clientId?: string}} deps
   */
  function create(deps) {
    const { fetch, storage } = deps;
    const now = deps.now || (() => Date.now());
    const clientId = () => deps.clientId !== undefined ? deps.clientId : (storage.getItem(CLIENT_KEY) || '');

    const readSession = () => {
      try {
        const s = JSON.parse(storage.getItem(SESSION_KEY) || 'null');
        return s && typeof s.access === 'string' && typeof s.refresh === 'string' ? s : null;
      } catch (e) {
        return null;
      }
    };
    const saveTokens = (body) => {
      if (!body || typeof body.access_token !== 'string') throw new ApiError('bad_response', 'no access token in the reply');
      const s = { access: body.access_token, refresh: body.refresh_token || '', expiresAt: now() + (Number(body.expires_in) || 3600) * 1000 };
      storage.setItem(SESSION_KEY, JSON.stringify(s));
      return s;
    };
    const logout = () => storage.removeItem(SESSION_KEY);

    async function form(path, fields) {
      const body = new URLSearchParams(fields);
      const res = await fetch(BASE + path, { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body });
      const json = await res.json().catch(() => ({}));
      return { res, json };
    }

    function requireClient() {
      const id = clientId();
      if (!id) throw new ApiError('no_client_id', 'no TONE3000 publishable key configured');
      return id;
    }

    async function startLogin() {
      const { res, json } = await form('/oauth/device_authorization', { client_id: requireClient() });
      if (!res.ok) throw new ApiError(json.error || 'http_' + res.status, json.error_description, res.status);
      return { deviceCode: json.device_code, userCode: json.user_code, verificationUri: json.verification_uri,
        verificationUriComplete: json.verification_uri_complete || '', interval: Number(json.interval) || 5,
        expiresIn: Number(json.expires_in) || 600 };
    }

    /** 'pending' | 'slow_down' | 'linked'; throws on denial or expiry. */
    async function pollLogin(device) {
      const { res, json } = await form('/oauth/token', { grant_type: DEVICE_GRANT, device_code: device.deviceCode, client_id: clientId() });
      if (res.ok) { saveTokens(json); return 'linked'; }
      if (json.error === 'authorization_pending') return 'pending';
      if (json.error === 'slow_down') return 'slow_down';
      throw new ApiError(json.error || 'http_' + res.status, json.error_description, res.status);
    }

    async function accessToken() {
      const s = readSession();
      if (!s) throw new ApiError('not_linked', 'not signed in to TONE3000');
      if (now() < s.expiresAt - REFRESH_MARGIN_MS) return s.access;
      const { res, json } = await form('/oauth/token', { grant_type: 'refresh_token', refresh_token: s.refresh, client_id: clientId() });
      if (!res.ok) {
        logout();
        throw new ApiError('not_linked', 'the TONE3000 session expired: sign in again', res.status);
      }
      return saveTokens(Object.assign({ refresh_token: s.refresh }, json)).access;
    }

    async function get(path, params) {
      const url = new URL(BASE + path);
      for (const [k, v] of Object.entries(params || {})) if (v !== undefined && v !== '') url.searchParams.set(k, String(v));
      const res = await fetch(url.toString(), { headers: { Authorization: 'Bearer ' + (await accessToken()) } });
      const json = await res.json().catch(() => ({}));
      if (res.status === 401) logout();
      if (!res.ok) throw new ApiError(res.status === 429 ? 'rate_limited' : res.status === 401 ? 'not_linked' : 'http_' + res.status, json.error || json.message, res.status);
      return json;
    }

    return {
      isLinked: () => !!readSession(),
      hasClientId: () => !!clientId(),
      setClientId: (id) => storage.setItem(CLIENT_KEY, String(id || '').trim()),
      clientId,
      startLogin,
      pollLogin,
      logout,
      /** One page of tones: {data, page, total, total_pages}. */
      search: ({ query, format, gears, sort, page }) => get('/tones/search', {
        query, format, gears: (gears || []).join('_'), sort, page: page || 1, page_size: PAGE_SIZE }),
      /** The models of a tone, in the tone page's order. */
      models: async (toneId) => (await get('/models', { tone_id: toneId, page_size: MODELS_PAGE })).data || [],
      /**
       * The file of one model: ArrayBuffer. The token goes with the request only
       * to TONE3000 itself; another https host (a signed storage link) gets none.
       */
      async download(model) {
        const url = model && model.model_url;
        if (!isHttps(url)) throw new ApiError('untrusted_url', 'no https download link for this model');
        const init = trustedUrl(url) ? { headers: { Authorization: 'Bearer ' + (await accessToken()) } } : {};
        let res;
        try {
          res = await fetch(url, init);
        } catch (e) { // network error or CORS refusal: the browser hides which
          throw new ApiError('blocked', 'the download from ' + new URL(url).hostname + ' was blocked (' + (e && e.message) + ')');
        }
        if (!res.ok) throw new ApiError(res.status === 429 ? 'rate_limited' : 'http_' + res.status, 'download failed: HTTP ' + res.status + ' from ' + new URL(url).hostname, res.status);
        return res.arrayBuffer();
      },
    };
  }

  // --- tone → library ---------------------------------------------------------------

  const CAB_SIZE = /(?<!\d)([1248])\s?x\s?(1[025])(?!\d)/i;
  const GUITAR_CABS = ['1x12', '2x12', '4x12'];
  const BASS_CABS = ['1x15', '2x10', '4x10', '8x10'];
  const NAM_BY_GEAR = { amp: 'amps', 'amp-cab': 'full-rigs', pedal: 'pedals', outboard: 'outboard', experimental: 'experimental' };
  const IR_BY_GEAR = { space: 'reverbs', outboard: 'studio', experimental: 'experimental' };
  const LICENSES = { t3k: 'TONE3000', 'cc-by': 'CC BY', 'cc-by-sa': 'CC BY-SA', 'cc-by-nc': 'CC BY-NC', 'cc-by-nc-sa': 'CC BY-NC-SA',
    'cc-by-nd': 'CC BY-ND', 'cc-by-nc-nd': 'CC BY-NC-ND', cco: 'CC0', cc0: 'CC0' };

  const kindOf = (tone) => (tone && tone.format === 'ir' ? 'ir' : 'nam');
  const hasTag = (tone, name) => (tone.tags || []).some((t) => String(t.name || t).toLowerCase() === name);
  const creatorOf = (tone) => (tone.user && (tone.user.display_name || tone.user.username)) || '';

  function cabCategory(title) {
    const m = CAB_SIZE.exec(title || '');
    if (!m) return 'cabinets';
    const size = m[1] + 'x' + m[2];
    if (BASS_CABS.includes(size) && (!GUITAR_CABS.includes(size) || /bass/i.test(title))) return 'cabinets/bass/' + size;
    return GUITAR_CABS.includes(size) ? 'cabinets/guitar/' + size : 'cabinets';
  }

  /** The library category a tone's files go to ('' = not filed). */
  function categoryOf(tone) {
    if (kindOf(tone) === 'ir') return tone.gear === 'cab' || !tone.gear ? cabCategory(tone.title) : IR_BY_GEAR[tone.gear] || '';
    if (tone.gear === 'amp' && hasTag(tone, 'bass')) return 'amps/bass';
    return NAM_BY_GEAR[tone.gear] || '';
  }

  const collectionOf = (tone) => [tone.title, creatorOf(tone)].filter(Boolean).join(' · ');

  /** Attribution kept with each file (API terms: never strip creator or license). */
  const originOf = (tone) => ({ source: 'TONE3000', url: trustedUrl(tone.url) ? tone.url : SITE, creator: creatorOf(tone), license: tone.license || '', title: tone.title || '' });

  function fileNameOf(model, tone) {
    const ext = kindOf(tone) === 'ir' ? '.wav' : '.nam';
    const base = String((model && model.name) || tone.title || 'model').trim() || 'model';
    return base.toLowerCase().endsWith(ext) ? base : base + ext;
  }

  const licenseText = (id) => LICENSES[id] || String(id || '').toUpperCase();

  // --- several models at once: only those the user ticks, downloaded one after the other ---
  const MAX_BATCH = 20;
  const queueKey = (model, tone) => String(tone.id) + '/' + String(model.id !== undefined ? model.id : model.name);
  const isQueued = (queue, model, tone) => queue.some((q) => q.key === queueKey(model, tone));

  /** The queue with this model added or taken out (a new array); full queues refuse more. */
  function toggleQueued(queue, model, tone) {
    const key = queueKey(model, tone);
    if (queue.some((q) => q.key === key)) return queue.filter((q) => q.key !== key);
    if (queue.length >= MAX_BATCH) return queue;
    return queue.concat([{ key, model, tone }]);
  }

  /** Every model of a tone in the queue, or (when all are already there) none of them. */
  function toggleAll(queue, models, tone) {
    const all = models.every((m) => isQueued(queue, m, tone));
    if (all) return queue.filter((q) => !models.some((m) => q.key === queueKey(m, tone)));
    return models.reduce((q, m) => (isQueued(q, m, tone) ? q : toggleQueued(q, m, tone)), queue);
  }

  const api = { create, ApiError, SESSION_KEY, CLIENT_KEY, SITE, kindOf, categoryOf, collectionOf, originOf, fileNameOf, licenseText, trustedUrl,
    MAX_BATCH, isQueued, toggleQueued, toggleAll };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepTone3000 = api;
})(typeof window !== 'undefined' ? window : globalThis);
