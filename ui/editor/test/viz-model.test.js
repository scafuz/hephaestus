'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const V = require('../js/viz-model.js');

const near = (a, b, tol, msg) => assert.ok(Math.abs(a - b) <= tol, `${msg || ''} ${a} vs ${b}`);

test('compressor curve: unity below the knee, 1/ratio above, engine knee value', () => {
  near(V.compOut(-40, -24, 4, 6), -40, 1e-9, 'below');
  near(V.compOut(-12, -24, 4, 6), -21, 1e-9, 'above');
  near(V.compOut(-24, -24, 4, 6), -24 + (0.25 - 1) * 9 / 12, 1e-9, 'at threshold');
});

test('gate drops by its range below threshold; limiter never passes the ceiling', () => {
  assert.equal(V.gateOut(-70, -58, -40), -110);
  assert.equal(V.gateOut(-30, -58, -40), -30);
  assert.equal(V.limiterOut(-0.5, 3, -1), -1);
});

test('RBJ biquads: peak gives its gain at centre, shelves their gain far on their side, pass filters −3 dB', () => {
  const mag = (k, f) => 20 * Math.log10(V.biquadMag(k, f));
  near(mag(V.rbj('peak', 1000, 1.4, 6), 1000), 6, 0.01, 'peak');
  near(mag(V.rbj('lowShelf', 100, 0, -5), 20), -5, 0.3, 'low shelf');
  near(mag(V.rbj('highShelf', 6000, 0, 4), 20000), 4, 0.4, 'high shelf');
  near(mag(V.rbj('lowpass', 1000), 1000), -3.01, 0.05, 'lowpass');
  near(mag(V.rbj('highpass', 1000), 1000), -3.01, 0.05, 'highpass');
});

test('flat EQ is flat; a mid boost shows where it is', () => {
  const flat = V.eqResponse((id, d) => ({ hpf: 10, lpf: 23900 }[id] ?? (id.endsWith('gain') || id === 'output' ? 0 : d)), 60);
  assert.ok(flat.filter((r) => r.f > 40 && r.f < 15000).every((r) => Math.abs(r.db) < 0.5));
  const boosted = V.eqResponse((id, d) => (id === 'mid2_gain' ? 9 : id === 'hpf' ? 10 : id === 'lpf' ? 23900 : d), 120);
  const peak = boosted.reduce((a, b) => (b.db > a.db ? b : a));
  assert.ok(peak.f > 900 && peak.f < 1600, `peak at ${peak.f}`);
});

test('phaser all-pass notches: two stages make one notch near the corner frequency', () => {
  const r = V.phaserResponse(700, 2, 0.5, 300);
  const notch = r.reduce((a, b) => (b.db < a.db ? b : a));
  near(notch.f, 700, 80, 'notch');
  assert.ok(notch.db < -30);
});

test('flanger comb: first notch at 1/(2·delay) without feedback', () => {
  const r = V.combResponse(1, 0, 0.5, 400);
  const low = r.filter((x) => x.f < 800).reduce((a, b) => (b.db < a.db ? b : a));
  near(low.f, 500, 25);
});

test('tempo: divisions and synced LFO rate', () => {
  near(V.divisionSeconds('1/4', 120), 0.5, 1e-12);
  near(V.divisionSeconds('1/8.', 120), 0.375, 1e-12);
  near(V.lfoHz(true, '1/8', 120, 0.3), 4, 1e-12);
  near(V.lfoHz(false, '1/8', 120, 0.3), 0.3, 1e-12);
});

test('LFO shapes stay within ±1', () => {
  for (const s of ['Sine', 'Triangle', 'Square', 'S&H', 'Log']) {
    for (let i = 0; i < 100; i++) assert.ok(Math.abs(V.lfo(s, i / 37)) <= 1 + 1e-12, s);
  }
});

test('drive harmonics: hard clipping has stronger odd harmonics than a boost; fuzz bias adds even ones', () => {
  const dist = V.harmonics(V.driveCurve('Distortion', 8, 0), 8);
  const boost = V.harmonics(V.driveCurve('Boost', 1, 0), 8);
  assert.ok(dist[2] > boost[2] + 0.05);
  const fuzz = V.harmonics(V.driveCurve('Fuzz', 1, 60), 8);
  assert.ok(fuzz[1] > 0.02, `H2 ${fuzz[1]}`);
});

test('drive curve follows the engine gains: noon distortion is already square on a soft note', () => {
  // x = 1 is a DI note peaking at −12 dBFS; x = 0.25 a soft one (−24 dBFS).
  const dist = V.driveCurve('Distortion', 5, 0);
  assert.ok(dist(0.25) > 0.95, `dist(0.25) ${dist(0.25)}`);
  const odClean = V.driveCurve('Overdrive', 0, 0);
  assert.ok(Math.abs(odClean(0.1) / odClean(1) - 0.1 / Math.tanh(1)) < 0.02, 'drive 0: almost linear on soft notes');
  const h3 = (model, drive) => V.harmonics(V.driveCurve(model, drive, 0), 4)[2];
  assert.ok(h3('Overdrive', 10) > h3('Overdrive', 0) * 2);
  assert.ok(Math.abs(V.driveCurve('Boost', 0, 0)(0.5) - 0.5) < 0.05, 'boost at 0 is unity');
  // Distortion and Fuzz start from 22 and 30 dB of gain: even at 0 a normal note clips.
  assert.ok(V.driveCurve('Distortion', 0, 0)(0.5) > 0.95, 'distortion at 0 clips a normal note');
  assert.ok(V.driveCurve('Fuzz', 0, 0)(0.3) > 0.9, 'fuzz at 0 is already saturated');
});

test('delay taps: digital repeats every time, ping-pong alternates, multitap fractions, dual ratio', () => {
  const d = V.delayTaps({ model: 'Digital', timeS: 0.5, feedback: 0.5, pingPong: false, maxS: 3 });
  assert.deepEqual(d.slice(0, 3).map((t) => t.t), [0.5, 1, 1.5]);
  near(d[1].amp, 0.5, 1e-12);
  const pp = V.delayTaps({ model: 'Digital', timeS: 0.5, feedback: 0.5, pingPong: true, maxS: 3 });
  assert.deepEqual(pp.slice(0, 2).map((t) => t.side), ['L', 'R']);
  const mt = V.delayTaps({ model: 'Multitap', timeS: 0.4, feedback: 0.3, maxS: 3 });
  assert.deepEqual(mt.slice(0, 4).map((t) => +t.t.toFixed(3)), [0.1, 0.3, 0.4, 0.6]);
  const dual = V.delayTaps({ model: 'Dual', timeS: 0.4, feedback: 0.3, ratio: 75, maxS: 3 });
  assert.ok(dual.some((t) => t.side === 'R' && Math.abs(t.t - 0.3) < 1e-9));
});

test('reverb envelope reaches −60 dB at RT60 after the pre-delay', () => {
  assert.equal(V.reverbEnvelope(0.01, 2, 0.02), 0);
  near(20 * Math.log10(V.reverbEnvelope(2.02, 2, 0.02)), -60, 0.01);
  assert.equal(V.earlyReflections('Plate', 0.02, 50).length, 0);
  assert.ok(V.earlyReflections('Room', 0.02, 50).length > 0);
});

test('amp tone stack: same analytic response as the engine, scooped family, knobs act on their bands', () => {
  near(V.toneStackDb('american', 0.5, 0.5, 0.5, 500), -20.155, 0.01, 'american noon 500 Hz (engine value)');
  near(V.toneStackDb('british', 0.5, 0.5, 0.5, 1000), -8.038, 0.01, 'british noon 1 kHz (engine value)');
  const dip = (fam) => V.toneStackDb(fam, 0.5, 0.5, 0.5, 500) - Math.max(V.toneStackDb(fam, 0.5, 0.5, 0.5, 80), V.toneStackDb(fam, 0.5, 0.5, 0.5, 5000));
  assert.ok(dip('american') < dip('british') - 3, `dips ${dip('american')} ${dip('british')}`);
  assert.ok(V.toneStackDb('modern', 1, 0.5, 0.5, 80) > V.toneStackDb('modern', 0, 0.5, 0.5, 80) + 6);
  assert.ok(V.toneStackDb('bass', 0.5, 0.5, 1, 4000) > V.toneStackDb('bass', 0.5, 0.5, 0, 4000) + 6);
});

test('amp response: normalised to 0 dB at its peak; presence lifts the highs, depth the lows', () => {
  const knobs = (over) => (id, d) => (id in over ? over[id] : d);
  const at = (r, f) => r.reduce((a, b) => (Math.abs(b.f - f) < Math.abs(a.f - f) ? b : a)).db;
  const noon = V.ampResponse('Crunch', knobs({}), 120);
  near(Math.max(...noon.map((r) => r.db)), 0, 1e-9);
  const bright = V.ampResponse('Crunch', knobs({ presence: 10 }), 120);
  assert.ok(at(bright, 6000) - at(bright, 300) > at(noon, 6000) - at(noon, 300) + 6);
  const deep = V.ampResponse('Crunch', knobs({ depth: 10 }), 120);
  assert.ok(at(deep, 100) - at(deep, 1000) > at(noon, 100) - at(noon, 1000) + 6);
  assert.equal(V.ampStages('High Gain'), 4);
  assert.equal(V.ampStages('unknown'), 3, 'unknown models fall back to Crunch');
});

test('irResponse follows the stored curve, with the cuts and mix of the block', () => {
  const p = (vals) => (id, fallback) => (id in vals ? vals[id] : fallback);
  // Stored curve: −0.4 dB per point from 20 Hz upwards (a dark cab), 0 dB at 20 Hz.
  const response = { minHz: 20, maxHz: 20000, db: Array.from({ length: 96 }, (_, i) => -0.4 * i) };
  const flat = V.irResponse(response, p({}), 64);
  assert.equal(flat.length, 65);
  assert.ok(Math.abs(Math.max(...flat.map((r) => r.db))) < 1e-9, 'top at 0 dB');
  assert.ok(Math.abs(flat[0].db - flat[64].db - 38) < 0.5, 'falls like the IR');
  const cut = V.irResponse(response, p({ low_cut: 400 }), 64);
  assert.ok(cut[0].db < flat[0].db - 20, 'low cut removes the lows');
  const dry = V.irResponse(response, p({ mix: 0 }), 64);
  assert.ok(dry.every((r) => Math.abs(r.db) < 1e-6), 'mix 0 is flat');
  const none = V.irResponse(null, p({}), 64);
  assert.ok(none.every((r) => Math.abs(r.db) < 1e-6), 'no IR: flat');
});

test('synth ADSR: rises to 1 in the attack, settles on the sustain, ends silent', () => {
  const pts = V.adsrPoints({ attackMs: 10, decayMs: 100, sustain: 0.5, releaseMs: 200, holdS: 0.3 });
  near(pts[1].t, 0.01, 1e-12, 'attack end');
  assert.equal(pts[1].level, 1);
  const held = pts.find((p) => Math.abs(p.t - 0.31) < 1e-9);
  near(held.level, 0.5, 1e-9, 'sustain');
  const last = pts[pts.length - 1];
  near(last.t, 0.51, 1e-9, 'release end');
  assert.ok(last.level < 0.5 * 0.002, 'release reaches -60 dB');
  for (let i = 1; i < pts.length; i++) assert.ok(pts[i].t >= pts[i - 1].t, 'time only moves forward');
});

test('the anti-feedback curve cuts at each notch, the manual notch and below the low cut', () => {
  const p = (id, fallback) => ({ width: 1, low_cut: 120, notch_freq: 200, notch_depth: 9 })[id] ?? fallback;
  const r = V.feedbackResponse(p, [[1250, -12], [3000, -6]], 400);
  const at = (hz) => r.reduce((best, x) => (Math.abs(Math.log(x.f / hz)) < Math.abs(Math.log(best.f / hz)) ? x : best)).db;
  assert.ok(at(1250) < -10, 'the first notch');
  assert.ok(at(3000) < -5 && at(3000) > -7);
  assert.ok(at(200) < -8, 'the manual notch');
  assert.ok(at(30) < -12, 'the low cut');
  assert.ok(Math.abs(at(1250 * 1.5)) < 0.5, 'a notch, not a filter');
  const flat = V.feedbackResponse((id, f) => (id === 'low_cut' ? 20 : id === 'notch_depth' ? 0 : f), [], 100);
  assert.ok(flat.every((x) => Math.abs(x.db) < 0.6 || x.f < 40), 'nothing set: flat');
});

test('the spectrum hold keeps peaks and lets them fall slowly', () => {
  const first = V.holdBands(null, [-60, -20, -80], 1);
  assert.deepEqual(first, [-60, -20, -80]);
  const next = V.holdBands(first, [-70, -50, -30], 1);
  assert.deepEqual(next, [-61, -21, -30]);
  assert.deepEqual(V.holdBands([-10, -10], [-60, -60, -60], 1), [-60, -60, -60], 'another band count starts over');
});
