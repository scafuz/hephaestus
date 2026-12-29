/*
 * Warnings the engine returns when it takes a graph (graph.load ack, English text) as
 * findings the graph view shows like its own (graph-diagnose.js): the known ones get a
 * translated text. Pure. Plain script: window.HepEngineWarnings; CommonJS for the tests.
 */
(function (global) {
  'use strict';

  const LATENCY = /different latency \((\d+) vs (\d+) samples\)/;

  /** ack ({warnings: [{severity, path, message}]}) → [{level, i18n, vars, at}]. */
  function fromAck(ack) {
    const list = (ack && Array.isArray(ack.warnings) && ack.warnings) || [];
    return list.map((w) => {
      const m = LATENCY.exec(String(w.message || ''));
      const base = { level: w.severity === 'error' ? 'error' : 'warning' };
      return Object.assign(base, m ? { i18n: 'graph.warn.latency', vars: { min: Number(m[1]), max: Number(m[2]) } }
        : { i18n: 'graph.warn.engine', vars: { message: String(w.message || '') } }, { at: String(w.path || '') });
    });
  }

  const api = { fromAck };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepEngineWarnings = api;
})(typeof window !== 'undefined' ? window : globalThis);
