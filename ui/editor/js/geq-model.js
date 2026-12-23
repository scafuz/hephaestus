/*
 * Graphic EQ (hep.geq, hep.geq_bass): band layouts and how the editor shows
 * them. The tables mirror core/engine/src/nodes/geq_node.cpp (the tests
 * compare them). `present` turns the catalog descriptor into what the panels
 * draw: only the bands of the chosen count, as faders named by frequency.
 * Pure functions, no DOM. Plain script: window.HepGraphicEq (module.exports under node).
 */
(function (global) {
  'use strict';

  const TABLES = {
    'hep.geq': {
      5: [100, 300, 800, 2000, 5000],
      7: [100, 200, 400, 800, 1600, 3200, 6400],
      11: [63, 100, 160, 250, 400, 630, 1000, 1600, 2500, 4000, 6300],
    },
    'hep.geq_bass': {
      5: [40, 100, 300, 800, 2500],
      7: [40, 80, 160, 320, 640, 1600, 4000],
      11: [31, 50, 80, 125, 200, 315, 500, 800, 1250, 2500, 5000],
    },
  };
  const COUNTS = [5, 7, 11]; // the `bands` enum, by index
  const BAND = /^band_(\d+)$/;

  const isGeq = (type) => Object.hasOwn(TABLES, type);
  const bandCount = (index) => COUNTS[Math.min(COUNTS.length - 1, Math.max(0, Math.round(index)))];
  const centres = (type, count) => (TABLES[type] || TABLES['hep.geq'])[count] || TABLES['hep.geq'][7];

  /** Peaking Q from the bandwidth up to the midpoints with the neighbours (as the engine). */
  function qAt(c, i) {
    const lo = i > 0 ? c[i - 1] : (c[i] * c[i]) / c[i + 1];
    const hi = i + 1 < c.length ? c[i + 1] : (c[i] * c[i]) / c[i - 1];
    const r = Math.pow(2, Math.log2(hi / lo) / 2);
    return Math.sqrt(r) / (r - 1);
  }

  const plainNum = (v, decimals) => v.toFixed(decimals);
  /** 40 → "40 Hz", 2500 → "2.5 kHz"; `num(value, decimals)` localises the number. */
  function name(hz, num) {
    if (hz < 1000) return hz + ' Hz';
    const decimals = hz % 1000 === 0 ? 0 : hz % 100 === 0 ? 1 : 2;
    return (num || plainNum)(hz / 1000, decimals) + ' kHz';
  }

  /** Fader caption: 63 → "63", 1600 → "1.6k". */
  function short(hz, num) {
    if (hz < 1000) return String(hz);
    const decimals = hz % 1000 === 0 ? 0 : hz % 100 === 0 ? 1 : 2;
    return (num || plainNum)(hz / 1000, decimals) + 'k';
  }

  /** The descriptor as the panels show it for a band-count index; other types come back as they are. */
  function present(d, bandsIndex, num) {
    if (!d || !isGeq(d.type)) return d;
    const c = centres(d.type, bandCount(bandsIndex));
    const params = d.params.flatMap((p) => {
      const m = BAND.exec(p.id);
      if (!m) return [p];
      const k = Number(m[1]);
      return k <= c.length ? [Object.assign({}, p, { name: name(c[k - 1], num), short: short(c[k - 1], num), widget: 'fader', hz: c[k - 1] })] : [];
    });
    return Object.assign({}, d, { params });
  }

  /** Response in dB, 20 Hz – 20 kHz; `p(id, fallback)` reads a parameter. */
  function response(type, p, n) {
    const M = global.HepVizModel || require('./viz-model.js');
    const c = centres(type, bandCount(p('bands', 1)));
    const filters = c.map((hz, i) => M.rbj('peak', hz, qAt(c, i), p('band_' + (i + 1), 0)));
    const level = p('level', 0);
    return M.freqs(n).map((f) => ({ f, db: filters.reduce((s, k) => s + 20 * Math.log10(M.biquadMag(k, f)), level) }));
  }

  const api = { TABLES, COUNTS, isGeq, bandCount, centres, qAt, name, short, present, response };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepGraphicEq = api;
})(typeof window !== 'undefined' ? window : globalThis);
