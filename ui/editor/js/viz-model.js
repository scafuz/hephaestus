/*
 * Numbers behind the block-editor visualisations, computed from the block's
 * parameters (pure functions, no DOM): transfer curves, frequency responses,
 * LFO shapes, delay taps, reverb envelopes. Values are what the DSP does as
 * closely as a picture needs; the live parts (gain reduction, rotor speed,
 * wah position) come from telemetry in viz.js.
 * UMD: window.HepVizModel in the page, module.exports under node:test.
 */
(function (global) {
  'use strict';

  const SR = 48000;
  const DB_FLOOR = -72;
  const DIVISION_BEATS = { '1/1': 4, '1/2': 2, '1/2.': 3, '1/4': 1, '1/4.': 1.5, '1/4T': 2 / 3, '1/8': 0.5, '1/8.': 0.75, '1/8T': 1 / 3, '1/16': 0.25 };

  const range = (n, f) => Array.from({ length: n }, (_, i) => f(i));
  const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
  const db = (mag) => 20 * Math.log10(Math.max(mag, 1e-9));

  // --- dynamics --------------------------------------------------------------

  /** Compressor static curve (soft knee, as the engine computes it), in → out dB. */
  function compOut(inDb, thr, ratio, knee) {
    const over = inDb - thr;
    if (knee > 0 && Math.abs(over) <= knee / 2) {
      const x = over + knee / 2;
      return inDb + (1 / ratio - 1) * (x * x) / (2 * knee);
    }
    return over > 0 ? thr + over / ratio : inDb;
  }
  function gateOut(inDb, thr, rangeDb) { return inDb < thr ? inDb + rangeDb : inDb; }
  function limiterOut(inDb, inputDb, ceiling) { return Math.min(inDb + inputDb, ceiling); }

  /** [{x: in dB, y: out dB}] from DB_FLOOR to 0 for a curve function. */
  function staticCurve(fn) { return range(-DB_FLOOR + 1, (i) => ({ x: DB_FLOOR + i, y: Math.max(DB_FLOOR, fn(DB_FLOOR + i)) })); }

  // --- filters ---------------------------------------------------------------

  /** RBJ cookbook biquads (as core/dsp/biquad.hpp): {b0,b1,b2,a1,a2} normalised by a0. */
  function rbj(kind, f, q, gainDb) {
    const w = 2 * Math.PI * clamp(f, 10, SR * 0.49) / SR;
    const cw = Math.cos(w);
    const sw = Math.sin(w);
    const A = Math.pow(10, (gainDb || 0) / 40);
    const alpha = sw / (2 * (q || Math.SQRT1_2));
    let c;
    if (kind === 'lowpass') c = [(1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha];
    else if (kind === 'highpass') c = [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha];
    else if (kind === 'peak') c = [1 + alpha * A, -2 * cw, 1 - alpha * A, 1 + alpha / A, -2 * cw, 1 - alpha / A];
    else {
      const sa = 2 * Math.sqrt(A) * (sw / 2) * Math.SQRT2; // shelf slope S = 1
      c = kind === 'lowShelf'
        ? [A * ((A + 1) - (A - 1) * cw + sa), 2 * A * ((A - 1) - (A + 1) * cw), A * ((A + 1) - (A - 1) * cw - sa), (A + 1) + (A - 1) * cw + sa, -2 * ((A - 1) + (A + 1) * cw), (A + 1) + (A - 1) * cw - sa]
        : [A * ((A + 1) + (A - 1) * cw + sa), -2 * A * ((A - 1) + (A + 1) * cw), A * ((A + 1) + (A - 1) * cw - sa), (A + 1) - (A - 1) * cw + sa, 2 * ((A - 1) - (A + 1) * cw), (A + 1) - (A - 1) * cw - sa];
    }
    return { b0: c[0] / c[3], b1: c[1] / c[3], b2: c[2] / c[3], a1: c[4] / c[3], a2: c[5] / c[3] };
  }

  /** |H(f)| of a biquad. */
  function biquadMag(k, f) {
    const w = 2 * Math.PI * f / SR;
    const re = (a, b, c) => a + b * Math.cos(w) + c * Math.cos(2 * w);
    const im = (b, c) => -(b * Math.sin(w) + c * Math.sin(2 * w));
    const nr = re(k.b0, k.b1, k.b2), ni = im(k.b1, k.b2);
    const dr = re(1, k.a1, k.a2), di = im(k.a1, k.a2);
    return Math.sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
  }

  /** Log-spaced frequencies 20 Hz – 20 kHz. */
  const freqs = (n) => range(n + 1, (i) => 20 * Math.pow(1000, i / n));

  /** Response of hep.eq in dB at each frequency; `p(id, fallback)` reads a parameter. */
  function eqResponse(p, n) {
    const bands = [
      rbj('highpass', p('hpf', 20)),
      rbj('lowShelf', p('low_freq', 100), 0, p('low_gain', 0)),
      rbj('peak', p('mid1_freq', 400), p('mid1_q', 1), p('mid1_gain', 0)),
      rbj('peak', p('mid2_freq', 1200), p('mid2_q', 1), p('mid2_gain', 0)),
      rbj('peak', p('mid3_freq', 3000), p('mid3_q', 1), p('mid3_gain', 0)),
      rbj('highShelf', p('high_freq', 6000), 0, p('high_gain', 0)),
      rbj('lowpass', p('lpf', 20000)),
    ];
    const out = p('output', 0);
    return freqs(n).map((f) => ({ f, db: bands.reduce((s, k) => s + db(biquadMag(k, f)), out) }));
  }

  /** Band-pass (state-variable) response around `centre` with quality `q`, normalised to 0 dB peak. */
  function bandpassResponse(centre, q, n) {
    return freqs(n).map((f) => {
      const r = f / centre;
      return { f, db: db((r / q) / Math.sqrt((1 - r * r) ** 2 + (r / q) ** 2) * q) };
    });
  }

  /** Phaser: dry + first-order all-passes (feedback ignored), 0 dB = unity. `fc` is one corner for all `stages` or an array of corners (Vibe). */
  function phaserResponse(fc, stages, mix, n) {
    const corners = Array.isArray(fc) ? fc : Array.from({ length: stages }, () => fc);
    return freqs(n).map((f) => {
      const phi = corners.reduce((s, c) => s - 2 * Math.atan(f / c), 0);
      const re = (1 - mix) + mix * Math.cos(phi);
      const im = mix * Math.sin(phi);
      return { f, db: db(Math.hypot(re, im)) };
    });
  }

  /** Flanger comb: x + mix·(x·z^-d) with feedback g, delay `ms`. */
  function combResponse(ms, feedback, mix, n) {
    const d = ms / 1000;
    return freqs(n).map((f) => {
      const w = 2 * Math.PI * f * d;
      const g = clamp(feedback, -0.95, 0.95);
      // y = x + mix·(H·x − x) with H = e^{-jwd}/(1 − g e^{-jwd})
      const den = { re: 1 - g * Math.cos(w), im: g * Math.sin(w) };
      const num = { re: Math.cos(w), im: -Math.sin(w) };
      const s = den.re * den.re + den.im * den.im;
      const H = { re: (num.re * den.re + num.im * den.im) / s, im: (num.im * den.re - num.re * den.im) / s };
      return { f, db: db(Math.hypot(1 - mix + mix * H.re, mix * H.im)) };
    });
  }

  // --- LFO / tempo -----------------------------------------------------------

  /** Bipolar LFO value at `phase` (cycles) for a shape label. */
  function lfo(shape, phase) {
    const x = phase - Math.floor(phase);
    const s = String(shape || 'Sine').toLowerCase();
    if (s.startsWith('tri')) return 1 - 4 * Math.abs(x - 0.5);
    if (s.startsWith('sq')) return x < 0.5 ? 1 : -1;
    if (s.startsWith('s&h') || s.startsWith('random')) return Math.sin(Math.floor(phase * 4) * 12.9898) * 0.9;
    if (s.startsWith('log')) { const v = Math.sin(2 * Math.PI * x); return v > 0 ? Math.sqrt(v) : -v * v; }
    return Math.sin(2 * Math.PI * x);
  }

  /** Seconds of a division label at `bpm`. */
  function divisionSeconds(label, bpm) { return (DIVISION_BEATS[label] || 1) * 60 / clamp(bpm, 30, 300); }

  /** LFO rate in Hz: synced to the tempo or free. */
  function lfoHz(synced, divisionLabel, bpm, rateHz) { return synced ? 1 / divisionSeconds(divisionLabel, bpm) : rateHz; }

  // --- drive -----------------------------------------------------------------

  // Gain staging and clippers of core/engine/src/nodes/drive_models.hpp (keep in step):
  // [base dB, dB per drive step, bias offset at ±100 %, clipper, starve depth].
  const DRIVE_MODELS = {
    boost: [0, 2.0, 0.3, 'gentle', 0],
    overdrive: [12, 3.2, 0.3, 'soft', 0],
    distortion: [22, 4.4, 0.3, 'hard', 0],
    fuzz: [30, 3.5, 0.5, 'fuzz', 0.02],
    'bass od': [10, 4.0, 0.3, 'soft', 0],
  };
  const DRIVE_FULL_SCALE = 0.25; // x = 1: a DI note peaking at −12 dBFS
  const CLIPPERS = {
    gentle: (v) => 2 * Math.tanh(0.5 * v),
    soft: Math.tanh,
    hard: (v) => clamp(v, -1, 1),
    fuzz: Math.tanh,
  };
  const starve = (v, d) => (d <= 0 ? v : v * v ** 4 / (v ** 4 + d ** 4));

  /**
   * Transfer curve of a drive model as the engine runs it (pre-emphasis left out):
   * x in −1..1 is the input note (1 = −12 dBFS peak), y is normalised to −1..1.
   */
  function driveCurve(model, drive, bias) {
    const [base, step, biasOffset, clip, starveDepth] = DRIVE_MODELS[String(model || 'Overdrive').toLowerCase()] || DRIVE_MODELS.overdrive;
    const g = Math.pow(10, (base + (drive || 0) * step) / 20) * DRIVE_FULL_SCALE;
    const b = (bias || 0) / 100;
    const offset = biasOffset * b;
    const deadZone = starveDepth * Math.max(0, -b) * Math.pow(10, (base + (drive || 0) * step) / 20);
    const f = CLIPPERS[clip];
    const raw = (x) => f((clip === 'fuzz' ? starve(g * x, deadZone) : g * x) + offset) - f(offset);
    const norm = Math.max(Math.abs(raw(1)), Math.abs(raw(-1)), 1e-9);
    return (x) => raw(x) / norm;
  }

  /** Harmonic levels H1..Hn (H1 = 1) of a full-scale sine through `curve`, by DFT. */
  function harmonics(curve, n) {
    const N = 256;
    const y = range(N, (i) => curve(Math.sin(2 * Math.PI * i / N)));
    const mags = range(n, (h) => {
      let re = 0, im = 0;
      for (let i = 0; i < N; i++) { re += y[i] * Math.cos(2 * Math.PI * (h + 1) * i / N); im -= y[i] * Math.sin(2 * Math.PI * (h + 1) * i / N); }
      return Math.hypot(re, im);
    });
    return mags.map((m) => m / (mags[0] || 1));
  }

  // --- delay / reverb ----------------------------------------------------------

  /**
   * Repeats of a delay within `maxS` seconds: [{t (s), amp (0..1), side: 'L'|'R'|'LR', width}].
   * model labels: Digital, Tape, Analog, Multitap, Reverse, Dual (others → Digital).
   */
  function delayTaps({ model, timeS, feedback, pingPong, ratio, maxS }) {
    const m = String(model || 'Digital').toLowerCase();
    const fb = clamp(feedback, 0, 0.95);
    const taps = [];
    if (m === 'multitap') {
      [0.25, 0.75, 1, 1.5].forEach((k, i) => taps.push({ t: k * timeS, amp: [0.9, 0.6, 0.8, 0.5][i], side: i % 2 ? 'R' : 'L' }));
      for (let n = 1; 1.5 * timeS + n * timeS <= maxS && n < 12; n++) taps.push({ t: 1.5 * timeS + n * timeS, amp: 0.5 * fb ** n, side: n % 2 ? 'L' : 'R' });
    } else if (m === 'dual') {
      const r = (ratio || 75) / 100;
      for (let n = 1; n < 24; n++) {
        if (n * timeS <= maxS) taps.push({ t: n * timeS, amp: fb ** (n - 1), side: 'L' });
        if (n * timeS * r <= maxS) taps.push({ t: n * timeS * r, amp: fb ** (n - 1), side: 'R' });
      }
    } else {
      for (let n = 1; n * timeS <= maxS && n < 24; n++) {
        const side = pingPong ? (n % 2 ? 'L' : 'R') : 'LR';
        taps.push({ t: n * timeS, amp: fb ** (n - 1), side });
      }
    }
    return taps.filter((t) => t.amp > 0.01).map((t) => Object.assign(t, { wide: m === 'reverse' }));
  }

  /** Reverb energy envelope (0..1) at t seconds: pre-delay then exponential decay to −60 dB at `rt60`. */
  function reverbEnvelope(t, rt60, preS) {
    if (t < preS) return 0;
    return Math.exp(-6.908 * (t - preS) / Math.max(rt60, 0.05));
  }

  /** Early reflection times (s) and levels for room-like models; none for plate/spring. */
  function earlyReflections(model, preS, size) {
    const m = String(model || '').toLowerCase();
    if (!m.includes('room') && !m.includes('hall')) return [];
    const spread = (m.includes('room') ? 0.004 : 0.009) * (0.4 + (size === undefined ? 0.7 : size / 100));
    return range(9, (i) => ({ t: preS + 0.004 + i * i * spread * 0.25, amp: Math.pow(0.82, i) }));
  }

  const api = {
    SR, DB_FLOOR, compOut, gateOut, limiterOut, staticCurve, rbj, biquadMag, freqs, eqResponse, bandpassResponse,
    phaserResponse, combResponse, lfo, divisionSeconds, lfoHz, driveCurve, harmonics, delayTaps, reverbEnvelope,
    earlyReflections,
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepVizModel = api;
})(typeof window !== 'undefined' ? window : globalThis);
