/*
 * Editing a LIVE show (docs/adr/0005-live-console.md): names and colours,
 * sidechain key sources, channel inputs and inserts, and what each bus runs. Names and colours
 * only change the graph's "ui" object; keys, inserts and engines change the
 * wiring, so the page rebuilds the console with HepLiveModel.reshape.
 * Pure: every function returns a new show and throws on a bad request.
 *
 * Plain script: window.HepLiveShow; also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  const L = typeof module !== 'undefined' && module.exports ? require('./live-model.js') : global.HepLiveModel;
  const MAX_NAME = 32;
  const COLOR = /^#[0-9a-f]{6}$/i;

  // Where an id lives in the show: [list, index].
  function slot(show, id) {
    const m = /^(ch|sub|fx|out)(\d+)$/.exec(id || '');
    const list = m && { ch: 'channels', sub: 'subs', fx: 'fx', out: 'outputs' }[m[1]];
    const index = m ? Number(m[2]) - 1 : -1;
    if (!list || !show[list] || index < 0 || index >= show[list].length) throw new Error('unknown console item ' + id);
    return [list, index];
  }

  function withItem(show, list, index, patch) {
    return Object.assign({}, show, { [list]: show[list].map((x, i) => (i === index ? Object.assign({}, x, patch) : x)) });
  }

  /** A new name (blank = the default one) and/or colour for a channel, subgroup, FX bus or output. */
  function rename(show, id, change) {
    const [list, index] = slot(show, id);
    const patch = {};
    if ('name' in change) {
      const clean = String(change.name || '').trim().slice(0, MAX_NAME);
      patch.name = clean || null;
    }
    if ('color' in change) {
      if (!COLOR.test(change.color || '')) throw new Error('bad colour');
      patch.color = change.color.toLowerCase();
    }
    return withItem(show, list, index, patch);
  }

  /** The channel whose direct out feeds the compressor key of a channel or subgroup; null clears it. */
  function setKey(show, target, source) {
    const [list, index] = slot(show, target);
    if (list !== 'channels' && list !== 'subs') throw new Error('only channels and subgroups have a key');
    if (source !== null && !L.keySource(show, source, target)) throw new Error('bad key source ' + source);
    return withItem(show, list, index, { key: source });
  }

  /** The effects a channel inserts before its strip, in order. */
  function setInserts(show, channel, inserts) {
    if (channel < 0 || channel >= show.channels.length) throw new Error('unknown channel');
    if (inserts.length > L.MAX_INSERTS) throw new Error('at most ' + L.MAX_INSERTS + ' inserts');
    for (const type of inserts) if (!L.INSERT_TYPES.includes(type)) throw new Error('not an insert effect: ' + type);
    return withItem(show, 'channels', channel, { inserts: [...inserts] });
  }

  /** What a bus runs: an FX engine, or 'aux' (a monitor or aux mix). Its default name follows. */
  function setFxType(show, index, type) {
    if (index < 0 || index >= show.fx.length) throw new Error('unknown FX bus');
    if (!L.BUS_TYPES.includes(type)) throw new Error('not an FX engine: ' + type);
    return withItem(show, 'fx', index, { type, role: undefined });
  }

  /** The interface input a channel listens to; null = none. */
  function setInput(show, channel, input) {
    if (channel < 0 || channel >= show.channels.length) throw new Error('unknown channel');
    if (input !== null && !(Number.isInteger(input) && input >= 0 && input < show.io.inputs)) throw new Error('no such input ' + input);
    return withItem(show, 'channels', channel, { input });
  }

  const api = { MAX_NAME, rename, setKey, setInserts, setFxType, setInput };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepLiveShow = api;
})(typeof window !== 'undefined' ? window : globalThis);
