/*
 * The rig in use, the logic without the page: which rig it is (factory or
 * saved), whether it changed since it was loaded or saved (a fingerprint of
 * its blocks, wires, files, bypass and live values) and which rig the header
 * arrows step to (within the list it comes from, wrapping around).
 * A rig is { kind: 'factory', id } or { kind: 'saved', name }; null: untitled.
 * Plain script: window.HepRigSession; node: module.exports.
 */
(function (global) {
  'use strict';

  const DIGITS = 5; // values compared to 5 significant digits: engine float noise is no change

  const round = (v) => (typeof v === 'number' && Number.isFinite(v) ? Number(v.toPrecision(DIGITS)) : v);

  /**
   * @param {object} graph the graph document
   * @param {(node: string, param: string) => number} valueOf live value of a param
   * @param {(node: string) => boolean} [bypassed]
   * @returns {string}
   */
  function fingerprint(graph, valueOf, bypassed) {
    const nodes = (graph.nodes || []).map((n) => [n.id, n.type,
      Object.keys(n.params || {}).sort().map((p) => [p, round(valueOf(n.id, p))]),
      Object.entries(n.assets || {}).sort(), !!(bypassed && bypassed(n.id))]);
    return JSON.stringify([graph.io, nodes, graph.connections || []]);
  }

  const same = (a, b) => !!a && !!b && a.kind === b.kind && (a.kind === 'saved' ? a.name === b.name : a.id === b.id);

  /**
   * The rig `dir` (+1 / -1) away from `current` in its own list; null when there is none.
   * @param {({kind: string, id?: string, name?: string}|null)} current
   * @param {{id: string}[]} factory
   * @param {string[]} saved names, in library order
   * @param {number} dir
   */
  function step(current, factory, saved, dir) {
    const fromSaved = current && current.kind === 'saved' && saved.length > 0;
    const list = fromSaved ? saved.map((name) => ({ kind: 'saved', name })) : factory.map((r) => ({ kind: 'factory', id: r.id }));
    if (!list.length) return null;
    const at = list.findIndex((r) => same(r, current));
    if (at < 0) return dir < 0 ? list[list.length - 1] : list[0];
    return list[(at + dir + list.length) % list.length];
  }

  /**
   * The rig a graph is, from its name: a saved rig of that name, else a factory rig.
   * @param {string} name
   * @param {(rig: object) => string} nameOf a factory rig's name in the user's language
   */
  function identify(name, factory, saved, nameOf) {
    if (!name) return null;
    if (saved.includes(name)) return { kind: 'saved', name };
    const rig = factory.find((r) => nameOf(r) === name);
    return rig ? { kind: 'factory', id: rig.id } : null;
  }

  const api = { fingerprint, step, identify, same };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepRigSession = api;
})(typeof window !== 'undefined' ? window : globalThis);
