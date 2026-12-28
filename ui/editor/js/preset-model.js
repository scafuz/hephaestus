/*
 * Block presets, the logic without the page: factory presets (ui/presets/,
 * only what differs from the defaults; enums by the engine's English label)
 * and the user's (saved by the engine: every value, as numbers) both become
 * a full set of values for the block's parameters, but for those a factory
 * preset lists in `keep`, those the caller keeps (a LIVE FX return keeps its
 * mix) and, on a console strip or bus, where the channel sits in the mix
 * (trim, fader, pan, mute, routing, sends): a preset is a sound, not a mix.
 * Factory presets marked `desk` are made for a mixing desk: their own group.
 * Plain script: window.HepPresetModel; node: module.exports.
 */
(function (global) {
  'use strict';

  const MAX_NAME = 64;
  const EPS = 1e-6;

  // Params of a console strip or bus that place the channel in the mix: never part of a preset.
  const CONSOLE = new Set(['hep.strip', 'hep.bus']);
  const MIX_POSITION = /^(trim|fader|pan|balance|mute|cut|main|sub\d+|send\d+(_pre)?)$/;
  const inMix = (d, p) => CONSOLE.has(d.type) && MIX_POSITION.test(p.id);
  const settable = (d, kept) => d.params.filter((p) => p.type !== 'trigger' && !inMix(d, p) && !(kept && kept.has(p.id)));

  /** A preset value as the engine's number, or undefined when it does not fit the param. */
  function toNumber(p, v) {
    if (typeof v === 'boolean') return v ? 1 : 0;
    if (typeof v === 'string') {
      const i = (p.enumKeys || p.enumLabels || []).indexOf(v);
      return i >= 0 ? i : undefined;
    }
    if (typeof v !== 'number' || !Number.isFinite(v)) return undefined;
    return Math.min(p.max, Math.max(p.min, v));
  }

  /**
   * Every settable param of the block: its default, or the preset's value. Params the
   * preset `keep`s (e.g. an autotune's key: it belongs to the song) are left out.
   */
  function resolve(d, preset, extraKeep) {
    const given = (preset && preset.params) || {};
    const keep = new Set([...((preset && preset.keep) || []), ...(extraKeep || [])]);
    const out = {};
    for (const p of settable(d, keep)) {
      const v = Object.hasOwn(given, p.id) ? toNumber(p, given[p.id]) : undefined;
      out[p.id] = v === undefined ? p.default : v;
    }
    return out;
  }

  /** The block's current values, to save as a user preset. */
  function capture(d, valueOf, extraKeep) {
    const out = {};
    for (const p of settable(d, new Set(extraKeep || []))) out[p.id] = Number(valueOf(p.id));
    return out;
  }

  const same = (a, b) => Math.abs(a - b) <= EPS * Math.max(1, Math.abs(a), Math.abs(b));

  function assetsDiffer(a, b) {
    const x = a || {};
    const y = b || {};
    const keys = new Set([...Object.keys(x), ...Object.keys(y)]);
    return [...keys].some((k) => x[k] !== y[k]);
  }

  /** Whether the block sounds as the preset: every value (and, for user presets with files, the files). */
  function matches(d, valueOf, preset, assets, extraKeep) {
    const want = resolve(d, preset, extraKeep);
    if (!Object.keys(want).every((id) => same(Number(valueOf(id)), want[id]))) return false;
    return !preset.assets || !assetsDiffer(preset.assets, assets);
  }

  /** [param, value] pairs to send so the block takes `values`. */
  function changes(values, valueOf) {
    return Object.entries(values).filter(([id, v]) => !same(Number(valueOf(id)), v));
  }

  /**
   * The presets of a type for the selector: factory ones in their order, then the user's.
   * nameOf(type, id) gives a factory preset's name in the user's language. group: desk
   * (made for a mixing desk), factory or user; opts.deskFirst puts the desk ones first.
   */
  function entries(type, factory, user, nameOf, opts) {
    const f = ((factory && factory[type]) || []).map((p) => ({ key: 'f:' + p.id, name: nameOf(type, p.id), user: false, group: p.desk ? 'desk' : 'factory', preset: p }));
    const u = ((user && user[type]) || []).map((p) => ({ key: 'u:' + p.name, name: p.name, user: true, group: 'user', preset: p }));
    const ordered = opts && opts.deskFirst ? f.filter((e) => e.group === 'desk').concat(f.filter((e) => e.group !== 'desk')) : f;
    return ordered.concat(u);
  }

  /** The trimmed name, or null when the engine would refuse it. */
  function validName(text) {
    const name = String(text || '').trim();
    if (!name || name.length > MAX_NAME || /[\u0000-\u001f\u007f]/.test(name)) return null;
    return name;
  }

  const api = { resolve, capture, matches, changes, entries, assetsDiffer, validName, MAX_NAME };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepPresetModel = api;
})(typeof window !== 'undefined' ? window : globalThis);
