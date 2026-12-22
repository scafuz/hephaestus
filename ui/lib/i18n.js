/*
 * Hephaestus UI translations. Plain script (no modules, no build) like
 * hep-client.js: pages load it, then one file per language and area from
 * ui/locales/<lang>/ (ui.js: interface strings, nodes.js: block strings),
 * each calling HepI18n.register(lang, messages).
 *
 * Interface strings: t('area.key', {name: value}), looked up in the chosen
 * language, then English, then the key itself (a visible gap, never a crash).
 * Block strings: the engine's English descriptors are the source; a language
 * translates them under nodes.<type> and localizeDescriptor() returns a
 * translated copy (enumKeys keeps the engine's labels for code to compare).
 * Language: ?lang=xx, then the saved choice, then the browser, then English.
 * UMD: window.HepI18n in pages, module.exports under node:test.
 */
(function (global) {
  'use strict';

  const FALLBACK = 'en';
  const STORAGE_KEY = 'hep.lang';
  const MINUS = '\u2212';

  const catalogs = new Map(); // lang → merged messages
  let current = FALLBACK;
  let localized = new WeakMap(); // descriptor → translated copy, for `current`

  const isObject = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);

  function merge(a, b) {
    const out = Object.assign({}, a);
    for (const [k, v] of Object.entries(b || {})) out[k] = isObject(v) && isObject(out[k]) ? merge(out[k], v) : v;
    return out;
  }

  function lookup(obj, path) {
    let node = obj;
    for (const part of path) {
      if (!isObject(node) || !Object.hasOwn(node, part)) return undefined;
      node = node[part];
    }
    return node;
  }

  /** First value found for `path` in the current language, then English. */
  function find(path) {
    for (const lang of current === FALLBACK ? [FALLBACK] : [current, FALLBACK]) {
      const v = lookup(catalogs.get(lang), path);
      if (v !== undefined) return v;
    }
    return undefined;
  }

  function interpolate(text, vars) {
    if (!vars) return text;
    return text.replace(/\{(\w+)\}/g, (m, name) => (Object.hasOwn(vars, name) ? String(vars[name]) : m));
  }

  // --- registry and language choice ------------------------------------------------

  /** Add (or extend) a language; later calls merge into earlier ones. */
  function register(lang, messages) {
    catalogs.set(lang, merge(catalogs.get(lang) || {}, messages));
    localized = new WeakMap();
  }

  /** Registered languages: [{code, name}] (name from meta.name, in that language). */
  function languages() {
    return [...catalogs.entries()].map(([code, m]) => ({ code, name: (m.meta && m.meta.name) || code }));
  }

  const supported = (lang) => catalogs.has(lang);
  const base = (tag) => String(tag || '').toLowerCase().split(/[-_]/)[0];

  /**
   * Pick the language: explicit request, saved choice, browser languages, English.
   * @param {{query?: string|null, saved?: string|null, browser?: string[]}} sources
   */
  function choose(sources) {
    const candidates = [sources.query, sources.saved, ...(sources.browser || [])].map(base);
    return candidates.find(supported) || FALLBACK;
  }

  function setLang(lang) {
    current = supported(lang) ? lang : FALLBACK;
    localized = new WeakMap();
    return current;
  }

  /** Browser start-up: choose from the page URL, localStorage and navigator; sets <html lang>. */
  function init() {
    let saved = null;
    try { saved = global.localStorage.getItem(STORAGE_KEY); } catch (e) { saved = null; } // storage may be disabled
    const query = global.location ? new URLSearchParams(global.location.search).get('lang') : null;
    const browser = global.navigator ? [...(global.navigator.languages || []), global.navigator.language] : [];
    setLang(choose({ query, saved, browser }));
    if (global.document) global.document.documentElement.lang = current;
    return current;
  }

  /** Remember the user's choice for the next visits. */
  function save(lang) {
    try { global.localStorage.setItem(STORAGE_KEY, lang); } catch (e) { /* storage disabled: choice lasts this page only */ }
  }

  // --- interface strings -----------------------------------------------------------

  /** Interface string `key` (dotted, under `ui`) with {placeholders} filled from `vars`. */
  function t(key, vars) {
    const v = find(['ui', ...key.split('.')]);
    return typeof v === 'string' ? interpolate(v, vars) : key;
  }

  /** Whether `key` exists in the current language or English. */
  const has = (key) => typeof find(['ui', ...key.split('.')]) === 'string';

  /** Protocol error code → readable text (the engine's own message stays as detail). */
  const errorText = (code) => (has('errors.' + code) ? t('errors.' + code) : code);

  /** Number with `decimals` fixed digits, the language's decimal mark and a true minus sign. */
  function num(value, decimals) {
    const d = decimals === undefined ? 1 : decimals;
    if (!Number.isFinite(value)) return value > 0 ? '∞' : value < 0 ? MINUS + '∞' : '—';
    const shown = Math.abs(value) < 0.5 * Math.pow(10, -d) ? 0 : value; // no "−0.0"
    const text = new Intl.NumberFormat(current, { minimumFractionDigits: d, maximumFractionDigits: d, useGrouping: false }).format(shown);
    return text.replace('-', MINUS);
  }

  /** Copy every [data-i18n*] attribute's string into the element (text, title, placeholder, aria-label). */
  function applyDom(root) {
    const scope = root || global.document;
    for (const e of scope.querySelectorAll('[data-i18n]')) e.textContent = t(e.dataset.i18n);
    for (const [attr, prop] of [['title', 'i18nTitle'], ['placeholder', 'i18nPlaceholder'], ['aria-label', 'i18nAria']]) {
      for (const e of scope.querySelectorAll(`[data-i18n-${attr === 'aria-label' ? 'aria' : attr}]`)) e.setAttribute(attr, t(e.dataset[prop]));
    }
  }

  // --- block (node descriptor) strings ---------------------------------------------------

  const nodeText = (type, ...path) => find(['nodes', type, ...path]);
  const category = (cat) => find(['categories', cat]) || cat;
  const group = (g) => (g ? find(['groups', g]) || g : g);
  /** One-line description of a block model (keyed by the engine's English label), or ''. */
  const modelText = (type, label) => nodeText(type, 'models', label) || '';
  /** Name of a factory preset (ui/locales/<lang>/presets-*.js), or its id. */
  const presetName = (type, id) => find(['presets', type, id]) || id;

  function localizeParam(type, p) {
    const tr = (field) => nodeText(type, 'params', p.id, field);
    const out = Object.assign({}, p, { name: tr('name') || p.name, description: tr('description') || p.description || '', group: group(p.group || '') });
    if (Array.isArray(p.enumLabels)) {
      out.enumKeys = p.enumLabels;
      out.enumLabels = p.enumLabels.map((l) => nodeText(type, 'params', p.id, 'labels', l) || l);
    }
    return out;
  }

  /** Translated copy of an engine descriptor (memoised); the original is never changed. */
  function localizeDescriptor(d) {
    if (!d) return d;
    if (localized.has(d)) return localized.get(d);
    const out = Object.assign({}, d, {
      name: nodeText(d.type, 'name') || d.name,
      description: nodeText(d.type, 'description') || d.description,
      categoryName: category(d.category),
      params: d.params.map((p) => localizeParam(d.type, p)),
      meters: (d.meters || []).map((m) => Object.assign({}, m, { name: nodeText(d.type, 'meters', m.id, 'name') || m.name })),
      assets: (d.assets || []).map((a) => Object.assign({}, a, {
        name: nodeText(d.type, 'assets', a.id, 'name') || a.name,
        description: nodeText(d.type, 'assets', a.id, 'description') || a.description,
      })),
    });
    localized.set(d, out);
    return out;
  }

  const api = {
    FALLBACK, register, languages, choose, setLang, init, save, lang: () => current,
    t, has, errorText, num, applyDom, category, group, modelText, presetName, localizeDescriptor,
    /** Raw merged messages of a language (tools and tests). */
    messages: (lang) => catalogs.get(lang),
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepI18n = api;
})(typeof window !== 'undefined' ? window : globalThis);
