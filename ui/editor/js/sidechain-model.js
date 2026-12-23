/*
 * Sidechain routes of the graph document (docs/protocol/ui-engine-v1.md): a
 * parameter follows the output level of a block. Pure functions, no DOM; every
 * edit returns a new graph. The scale math mirrors core/engine/src/sidechain.cpp
 * so the editor can preview what the engine will do.
 * Plain script: window.HepSidechain (module.exports under node for the tests).
 */
(function (global) {
  'use strict';

  const SCALE = 127;     // 0..127 for the source level and the parameter travel
  const FLOOR_DB = -60;  // level 0 on the scale; 127 = 0 dBFS
  const MIN_MS = 1;      // attack and release limits
  const MAX_MS = 5000;
  // How a route follows its source: attack / release in ms. Fast is the engine's default.
  const RESPONSES = {
    fast: { attack: 5, release: 120 },
    smooth: { attack: 30, release: 400 },
    slow: { attack: 150, release: 1500 },
  };
  const DEFAULT_RESPONSE = 'fast';
  const NEW_RESPONSE = 'smooth'; // new hooks glide; "fast" is there for tight tracking

  const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));

  /** Source level in dBFS → 0..127. */
  const levelOfDb = (db) => clamp((db - FLOOR_DB) / -FLOOR_DB, 0, 1) * SCALE;

  /** Level 0..127 → output 0..127 through route.in → route.out. */
  function output(route, level) {
    const [lo, hi] = route.in;
    const t = hi > lo ? clamp((level - lo) / (hi - lo), 0, 1) : 0;
    return route.out[0] + t * (route.out[1] - route.out[0]);
  }

  /** 0..127 of the knob travel → plain value (taper, step, enum and bool rounding). */
  function toParam(d, scaled) {
    const t = clamp(scaled / SCALE, 0, 1);
    let v = d.taper === 'log' && d.min > 0 ? d.min * Math.pow(d.max / d.min, t) : d.min + t * (d.max - d.min);
    if (d.type === 'enum' || d.type === 'bool') v = Math.round(v);
    else if (d.step > 0) v = d.min + Math.round((v - d.min) / d.step) * d.step;
    return clamp(v, d.min, d.max);
  }

  /** Plain value → 0..127 of the knob travel. */
  function toScale(d, value) {
    const v = clamp(value, d.min, d.max);
    const t = d.taper === 'log' && d.min > 0 ? Math.log(v / d.min) / Math.log(d.max / d.min) : (v - d.min) / (d.max - d.min);
    return t * SCALE;
  }

  const canDrive = (d) => !!d && d.type !== 'trigger';

  /** null when the engine will take the route, else the i18n key of the reason. */
  function check(route) {
    if (!route || !route.source) return 'sidechain.error.source';
    const values = [...route.in, ...route.out];
    if (values.length !== 4 || values.some((v) => !Number.isFinite(v) || v < 0 || v > SCALE)) return 'sidechain.error.range';
    if (route.in[0] >= route.in[1]) return 'sidechain.error.order';
    const times = [route.attack, route.release].filter((v) => v !== undefined);
    if (times.some((v) => !Number.isFinite(v) || v < MIN_MS || v > MAX_MS)) return 'sidechain.error.time';
    return null;
  }

  /** Which response the route's times are (missing = the engine default), else 'custom'. */
  function responseOf(route) {
    const fallback = RESPONSES[DEFAULT_RESPONSE];
    const attack = route.attack ?? fallback.attack;
    const release = route.release ?? fallback.release;
    return Object.keys(RESPONSES).find((k) => RESPONSES[k].attack === attack && RESPONSES[k].release === release) || 'custom';
  }

  /** The route with a response's times. */
  const withResponse = (route, key) => Object.assign({}, route, RESPONSES[key]);

  const routes = (node) => (node && node.sidechain) || {};
  const has = (node) => Object.keys(routes(node)).length > 0;
  const routeOf = (node, paramId) => (Object.hasOwn(routes(node), paramId) ? routes(node)[paramId] : null);

  /** The node with its routes replaced; no `sidechain` key when none is left. */
  function withRoutes(node, next) {
    const copy = Object.assign({}, node);
    if (Object.keys(next).length) copy.sidechain = next;
    else delete copy.sidechain;
    return copy;
  }

  const mapNodes = (graph, fn) => Object.assign({}, graph, { nodes: graph.nodes.map(fn) });

  function set(graph, nodeId, paramId, route) {
    return mapNodes(graph, (n) => (n.id === nodeId ? withRoutes(n, Object.assign({}, routes(n), { [paramId]: route })) : n));
  }

  function remove(graph, nodeId, paramId) {
    return mapNodes(graph, (n) => {
      if (n.id !== nodeId || !routeOf(n, paramId)) return n;
      const next = Object.assign({}, routes(n));
      delete next[paramId];
      return withRoutes(n, next);
    });
  }

  /** The block feeding this one's first input, else the block itself. */
  function defaultSource(graph, nodeId) {
    const c = graph.connections.find((x) => x.to === nodeId + ':0');
    const from = c ? c.from.slice(0, c.from.lastIndexOf(':')) : '';
    return from && from !== 'in' && graph.nodes.some((n) => n.id === from) ? from : nodeId;
  }

  /** A fresh route: whole input scale, from where the knob is now to the top. */
  function initialRoute(graph, nodeId, d, value) {
    const route = { source: defaultSource(graph, nodeId), in: [0, SCALE], out: [Math.round(toScale(d, value) * 10) / 10, SCALE] };
    return withResponse(route, NEW_RESPONSE);
  }

  const api = { SCALE, FLOOR_DB, MIN_MS, MAX_MS, RESPONSES, DEFAULT_RESPONSE, responseOf, withResponse, levelOfDb, output, toParam, toScale, canDrive, check, routes, has, routeOf, set, remove, defaultSource, initialRoute };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepSidechain = api;
})(typeof window !== 'undefined' ? window : globalThis);
