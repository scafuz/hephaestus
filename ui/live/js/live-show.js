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

  /** The effects an item inserts, in order: a channel before its strip, a subgroup before its bus, an FX or aux bus before its return. */
  function setItemInserts(show, id, inserts) {
    const [list, index] = slot(show, id);
    if (list === 'outputs') throw new Error('an output has no inserts');
    if (inserts.length > L.MAX_INSERTS) throw new Error('at most ' + L.MAX_INSERTS + ' inserts');
    for (const type of inserts) if (!L.INSERT_TYPES.includes(type)) throw new Error('not an insert effect: ' + type);
    return withItem(show, list, index, { inserts: [...inserts] });
  }

  /** The effects a channel inserts before its strip, in order. */
  function setInserts(show, channel, inserts) {
    if (channel < 0 || channel >= show.channels.length) throw new Error('unknown channel');
    return setItemInserts(show, L.channelId(channel), inserts);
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
    const stereo = Boolean(show.channels[channel].stereo);
    const last = stereo ? show.io.inputs - 1 : show.io.inputs;
    if (input !== null && !(Number.isInteger(input) && input >= 0 && input < last)) {
      throw new Error(stereo ? 'no input pair ' + (input + 1) : 'no such input ' + input);
    }
    return withItem(show, 'channels', channel, { input });
  }

  /** A channel made stereo (its input and the next one) or mono; unpatched when its pair does not exist. */
  function setStereo(show, channel, stereo) {
    if (channel < 0 || channel >= show.channels.length) throw new Error('unknown channel');
    const { stereo: _was, ...rest } = show.channels[channel];
    const fits = rest.input === null || rest.input === undefined || rest.input + 1 < show.io.inputs;
    const next = stereo ? Object.assign({}, rest, { stereo: true }, fits ? {} : { input: null }) : rest;
    return Object.assign({}, show, { channels: show.channels.map((c, i) => (i === channel ? next : c)) });
  }

  /**
   * What recalling `snap` would do, for the scene list: channels open or closed by
   * their fader, channels and buses muted, and how many values differ from now
   * (valueOf(node, param) reads the console as it is).
   */
  function sceneSummary(show, snap, valueOf) {
    const values = (snap && snap.values) || {};
    const fader = (id) => (values[id] && typeof values[id].fader === 'number' ? values[id].fader : null);
    const channels = show.channels.map((c, i) => L.channelId(i)).filter((id) => fader(id) !== null);
    const open = channels.filter((id) => fader(id) > L.OFF_DB).length;
    const items = [...show.channels.map((c, i) => L.channelId(i)), ...show.subs.map((x, k) => 'sub' + (k + 1)), ...show.fx.map((x, k) => 'fxr' + (k + 1))];
    const muted = items.filter((id) => values[id] && values[id].mute >= 0.5);
    let changes = 0;
    for (const [node, params] of Object.entries(values)) {
      for (const [param, value] of Object.entries(params || {})) if (valueOf(node, param) !== value) changes += 1;
    }
    return { open, closed: channels.length - open, muted, changes };
  }

  const api = { MAX_NAME, rename, setKey, setInserts, setItemInserts, setFxType, setInput, setStereo, sceneSummary };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepLiveShow = api;
})(typeof window !== 'undefined' ? window : globalThis);
