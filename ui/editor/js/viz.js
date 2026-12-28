/*
 * Block-editor visualisation (the LCD of the "Editors" artboard): one SVG
 * 600×220 (grid, reference, fill, two traces, a dot) plus DOM layers for the
 * delay timeline, the rotary rotors and the tuner. Each block type maps to a
 * scene computed from its parameters (HepVizModel) and live telemetry.
 * Plain script: window.HepViz.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const M = global.HepVizModel;
  const SVG = 'http://www.w3.org/2000/svg';
  const W = 600;
  const H = 220;
  const CURVE_W = 340;          // left part: static curve; right part: history
  const HISTORY_X = 360;
  const RESPONSE_POINTS = 150;
  const RESPONSE_DB_PER_PX = 1 / 6;
  const DELAY_WINDOW_S = 3;
  const VIBE_STAGES = [0.15, 0.6, 2.5, 9.0]; // corner ratios of the engine's Vibe model

  const path = (pts) => pts.map((p, i) => (i ? 'L' : 'M') + p[0].toFixed(1) + ' ' + p[1].toFixed(1)).join(' ');
  const xOfF = (f) => Math.log(f / 20) / Math.log(1000) * W;
  const yOfDb = (dbv) => H / 2 - dbv / RESPONSE_DB_PER_PX;
  const I18n = global.HepI18n;
  const T = (key, vars) => I18n.t('viz.' + key, vars);
  const fmt = (v, d) => I18n.num(v, d === undefined ? 1 : d);
  // Same as the inspector's, which the LIVE page does not load.
  const noteName = (midi) => {
    const n = Math.round(midi);
    return I18n.t('notes.names').split(' ')[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 1);
  };
  const fmtHz = (f) => (f >= 1000 ? fmt(f / 1000, 1) + ' kHz' : Math.round(f) + ' Hz');

  const kindOf = (type) => ({
    'hep.comp': 'dyn', 'hep.gate': 'dyn', 'hep.limiter': 'dyn', 'hep.eq': 'eq', 'hep.geq': 'geq', 'hep.geq_bass': 'geq', 'hep.wah': 'wah', 'hep.phaser': 'phaser',
    'hep.flanger': 'comb', 'hep.chorus': 'lfo', 'hep.tremolo': 'lfo', 'hep.drive': 'drive', 'hep.amp': 'amp', 'hep.ir': 'ir', 'hep.nam': 'nam', 'hep.reverb': 'reverb',
    'hep.delay': 'delay', 'hep.rotary': 'rotary', 'hep.tuner': 'tuner', 'hep.pitch': 'pitch', 'hep.synth': 'synth',
    'hep.strip': 'console', 'hep.bus': 'console', 'hep.feedback': 'feedback',
  })[type] || 'none';

  function responseGrid() {
    let g = '';
    for (const f of [100, 1000, 10000]) g += `M${xOfF(f).toFixed(0)} 0 L${xOfF(f).toFixed(0)} ${H} `;
    return g + `M0 ${yOfDb(12)} L${W} ${yOfDb(12)} M0 ${yOfDb(-12)} L${W} ${yOfDb(-12)}`;
  }
  function boxGrid(x0) {
    let g = x0 ? `M${x0} 0 L${x0} ${H} ` : '';
    for (let i = 1; i < 6; i++) g += `M${i * 100} 0 L${i * 100} ${H} `;
    for (let j = 1; j < 4; j++) g += `M0 ${j * 55} L${W} ${j * 55} `;
    return g;
  }
  const responseScene = (pts) => {
    const line = path(pts.map((r, i) => [i / (pts.length - 1) * W, Math.max(0, Math.min(H, yOfDb(r.db)))]));
    return { grid: responseGrid(), ref: `M0 ${H / 2} L${W} ${H / 2}`, line, fill: `${line} L${W} ${H / 2} L0 ${H / 2} Z` };
  };

  /** Phase of the block's LFO, advanced locally at the rate the engine uses. */
  function lfoPhase(c) {
    const hz = M.lfoHz(c.p('sync', 0) >= 0.5, c.label('division', '1/4'), c.bpm, c.p('rate', 0.5));
    return { hz, phase: c.t * hz };
  }

  // --- scenes -------------------------------------------------------------------

  function dynScene(c) {
    const type = c.type;
    const fn = type === 'hep.gate' ? (x) => M.gateOut(x, c.p('threshold', -58), c.p('range', -40))
      : type === 'hep.limiter' ? (x) => M.limiterOut(x, c.p('input', 0), c.p('ceiling', -1))
        : (x) => M.compOut(x, c.p('threshold', -24), c.p('ratio', 4), c.p('knee', 6));
    const X = (dbv) => (dbv - M.DB_FLOOR) / -M.DB_FLOOR * CURVE_W;
    const Y = (dbv) => H - (Math.max(M.DB_FLOOR, dbv) - M.DB_FLOOR) / -M.DB_FLOOR * H;
    const curve = M.staticCurve(fn);
    const inDb = c.tele ? Math.max(M.DB_FLOOR, c.tele.in.peak) : M.DB_FLOOR;
    const gr = c.history.gr;
    const hy = (g) => 10 + Math.min(1, -g / 24) * (H - 20);
    const line2 = gr.length ? path(gr.map((g, i) => [HISTORY_X + i * 2, hy(g)])) : '';
    const last = gr.length ? gr[gr.length - 1] : 0;
    return {
      grid: boxGrid(350), ref: `M0 ${H} L${CURVE_W} 0`, line: path(curve.map((q) => [X(q.x), Y(q.y)])), line2,
      fill: line2 ? `M${HISTORY_X} 10 ${line2.replace(/^M/, 'L')} L${HISTORY_X + (gr.length - 1) * 2} 10 Z` : '',
      dot: [X(inDb), Y(fn(inDb))],
      title: T(type === 'hep.gate' ? 'dyn.titleGate' : 'dyn.title'),
      foot: T('dyn.foot', { gr: fmt(last), threshold: fmt(c.p('threshold', c.p('ceiling', 0))) }) + (type === 'hep.comp' ? ` · ${fmt(c.p('ratio', 4))}:1` : ''),
    };
  }

  function eqScene(c) {
    const s = responseScene(M.eqResponse(c.p, RESPONSE_POINTS));
    return Object.assign(s, { title: T('eq.title'), foot: T('eq.foot') });
  }

  // Console strips and buses: their high-pass and EQ, as hep.eq bands (the EQ switch silences the bands).
  const CONSOLE_EQ = { low_freq: 'eq_low_freq', low_gain: 'eq_low_gain', mid1_freq: 'eq_lmid_freq', mid1_q: 'eq_lmid_q', mid1_gain: 'eq_lmid_gain',
    mid2_freq: 'eq_hmid_freq', mid2_q: 'eq_hmid_q', mid2_gain: 'eq_hmid_gain', high_freq: 'eq_high_freq', high_gain: 'eq_high_gain' };
  function consoleScene(c) {
    const on = c.p('eq', 1) >= 0.5;
    const p = (id, fallback) => {
      if (id === 'hpf') return c.p('hpf', 20);
      const own = CONSOLE_EQ[id];
      if (!own) return id === 'lpf' ? 20000 : id.endsWith('_gain') || id === 'output' ? 0 : fallback;
      return !on && own.endsWith('_gain') ? 0 : c.p(own, fallback);
    };
    const s = responseScene(M.eqResponse(p, RESPONSE_POINTS));
    const m = (c.tele && c.tele.meters) || {};
    return Object.assign(s, { title: T('console.title'), foot: T('console.foot', { gate: fmt(m.gate || 0), gr: fmt(m.gr || 0) }) });
  }

  function geqScene(c) {
    const s = responseScene(global.HepGraphicEq.response(c.type, c.p, RESPONSE_POINTS));
    const n = global.HepGraphicEq.bandCount(c.p('bands', 1));
    return Object.assign(s, { title: T('geq.title', { n }), foot: T('geq.foot', { level: fmt(c.p('level', 0)) }) });
  }

  function wahScene(c) {
    const pos = c.tele && c.tele.meters.position !== undefined ? c.tele.meters.position / 100 : c.p('position', 50) / 100;
    const lo = c.p('freq_min', 350), hi = c.p('freq_max', 2200);
    const centre = lo * Math.pow(hi / lo, pos);
    const q = c.p('q', 4);
    const s = responseScene(M.bandpassResponse(centre, q, RESPONSE_POINTS).map((r) => ({ f: r.f, db: r.db + 6 })));
    return Object.assign(s, { dot: [xOfF(centre), yOfDb(6)], title: T('wah.title', { mode: c.text('mode', 'Pedal') }), foot: T('wah.foot', { centre: fmtHz(centre), q: fmt(q) }) });
  }

  function phaserScene(c) {
    const { hz, phase } = lfoPhase(c);
    const vibe = c.label('model', 'Classic') === 'Vibe';
    const stages = vibe ? 4 : Number(c.label('stages', '6')) || 6;
    const fc = c.p('centre', 700) * Math.pow(2, 2 * c.p('depth', 80) / 100 * M.lfo(c.label('shape', 'Sine'), phase));
    const corners = vibe ? VIBE_STAGES.map((k) => fc * k) : fc;
    const s = responseScene(M.phaserResponse(corners, stages, c.p('mix', 50) / 100, RESPONSE_POINTS));
    return Object.assign(s, { title: vibe ? T('phaser.titleVibe') : T('phaser.title', { stages, notches: stages / 2 }), foot: T('phaser.foot', { hz: fmt(hz, 2), centre: fmtHz(fc) }), lfo: M.lfo(c.label('shape', 'Sine'), phase) });
  }

  function combScene(c) {
    const { hz, phase } = lfoPhase(c);
    const ms = c.p('manual', 1.8) * Math.pow(1 + 3 * c.p('depth', 70) / 100, M.lfo('Triangle', phase));
    const s = responseScene(M.combResponse(ms, c.p('feedback', 50) / 100, c.p('mix', 50) / 100, RESPONSE_POINTS));
    return Object.assign(s, { title: T('comb.title'), foot: T('comb.foot', { ms: fmt(ms, 2), hz: fmt(hz, 2) }), lfo: M.lfo('Triangle', phase) });
  }

  function lfoScene(c) {
    const { hz, phase } = lfoPhase(c);
    const shape = c.label('shape', 'Sine');
    const offset = c.type === 'hep.chorus' ? c.p('spread', 80) / 100 * 0.5 : c.p('stereo', 0) / 360;
    const trace = (off) => path(Array.from({ length: 301 }, (_, i) => [i * 2, H / 2 - M.lfo(shape, i / 150 + off) * 80]));
    const x = (phase % 2) / 2 * W;
    const synced = c.p('sync', 0) >= 0.5;
    return {
      grid: boxGrid(0), ref: `M0 ${H / 2} L${W} ${H / 2}`, line: trace(0), line2: offset ? trace(offset) : '',
      dot: [x, H / 2 - M.lfo(shape, phase % 2) * 80], lfo: M.lfo(shape, phase),
      title: T('lfo.title', { shape: c.text('shape', shape), degrees: Math.round(offset * 360) }),
      foot: synced ? T('lfo.footSync', { division: c.label('division', '1/4'), bpm: fmt(c.bpm), hz: fmt(hz, 2) }) : T('lfo.footFree', { hz: fmt(hz, 2) }),
    };
  }

  function driveScene(c) {
    const model = c.label('model', c.label('shape', 'Overdrive'));
    const curve = M.driveCurve(model, c.p('drive', 5), c.p('bias', 0));
    const pts = Array.from({ length: 121 }, (_, i) => { const xv = i / 60 - 1; return [i / 120 * CURVE_W, H / 2 - curve(xv) * 90]; });
    const hs = M.harmonics(curve, 8);
    let bars = '';
    hs.forEach((h, i) => { const x = 380 + i * 26; bars += `M${x} ${H - 10} L${x} ${(H - 10 - Math.min(1, h) * 170).toFixed(1)} `; });
    return {
      grid: `M360 0 L360 ${H}`, ref: `M0 ${H / 2 + 90} L${CURVE_W} ${H / 2 - 90}`, line: path(pts), line2: bars,
      title: T('drive.title'), foot: T('drive.foot', { model: c.text('model', model), h3: fmt(20 * Math.log10(Math.max(hs[2], 1e-4)), 0) }),
    };
  }

  function ampScene(c) {
    const model = c.label('model', 'Crunch');
    const s = responseScene(M.ampResponse(model, c.p, RESPONSE_POINTS));
    const sag = c.tele && c.tele.meters.sag !== undefined ? c.tele.meters.sag : 0;
    return Object.assign(s, {
      title: T('amp.title'),
      foot: T('amp.foot', { model: c.text('model', model), stages: M.ampStages(model), gain: fmt(c.p('gain', 5)), master: fmt(c.p('master', 5)), sag: fmt(sag) }),
    });
  }

  function irScene(c) {
    const asset = c.asset ? c.asset('ir') : null;
    const response = asset && asset.metadata ? asset.metadata.response : null;
    const s = responseScene(M.irResponse(response, c.p, RESPONSE_POINTS));
    const lo = c.p('low_cut', 20), hi = c.p('high_cut', 20000);
    const foot = asset
      ? T('ir.foot', { name: asset.name, info: global.HepAssetPicker ? global.HepAssetPicker.infoText(asset) : '', mix: Math.round(c.p('mix', 100)) })
      : T('ir.empty');
    const cuts = (lo > 20 ? ' · ' + T('ir.lowCut', { f: fmtHz(lo) }) : '') + (hi < 20000 ? ' · ' + T('ir.highCut', { f: fmtHz(hi) }) : '');
    return Object.assign(s, { title: T('ir.title'), foot: foot + cuts });
  }

  function namScene(c) {
    const asset = c.asset ? c.asset('model') : null;
    if (!asset) return { big: '—', title: T('nam.title'), foot: T('nam.empty') };
    const m = asset.metadata || {};
    const big = m.name || asset.name.replace(/\.nam$/i, '');
    const info = global.HepAssetPicker ? global.HepAssetPicker.infoText(asset) : '';
    const kind = [m.gear_type, m.tone_type].filter(Boolean).join(' · ');
    return { big, title: T('nam.title'), foot: [info, kind, T('nam.input', { db: fmt(c.p('input', 0)) })].filter(Boolean).join(' · ') };
  }

  function reverbScene(c) {
    const decayParam = c.d.params.find((q) => q.id === 'decay');
    const rt60 = decayParam && decayParam.unit === 's' ? c.p('decay', 2) : 0.3 + c.p('decay', 60) / 100 * 5;
    const synced = c.p('sync', 0) >= 0.5;
    const preS = synced ? Math.min(0.5, M.divisionSeconds(c.label('division', '1/4'), c.bpm)) : c.p('predelay_ms', 20) / 1000;
    const span = Math.max(3, rt60 * 1.3);
    const damp = c.p('damping', 45) / 100;
    const env = (rt) => path(Array.from({ length: 301 }, (_, i) => [i * 2, H - 10 - M.reverbEnvelope(i / 300 * span, rt, preS) * 180]));
    const line = env(rt60);
    let er = '';
    for (const r of M.earlyReflections(c.label('model', 'Hall'), preS, c.p('size', 70))) {
      const x = (r.t / span * W).toFixed(1);
      er += `M${x} ${H - 10} L${x} ${(H - 10 - 170 * r.amp).toFixed(1)} `;
    }
    return {
      grid: boxGrid(0), ref: er, line, line2: env(rt60 * (1 - 0.6 * damp)), fill: `${line} L${W} ${H - 10} L0 ${H - 10} Z`,
      title: T('reverb.title'),
      foot: T(synced ? 'reverb.footSync' : 'reverb.foot', { model: c.text('model', ''), rt60: fmt(rt60), division: c.label('division', '1/4'), ms: Math.round(preS * 1000) }),
    };
  }

  function delayScene(c) {
    const synced = c.p('sync', 0) >= 0.5;
    const timeS = synced ? M.divisionSeconds(c.label('division', '1/4'), c.bpm) : c.p('time_ms', 380) / 1000;
    const model = c.label('model', 'Digital');
    const taps = M.delayTaps({ model, timeS, feedback: c.p('feedback', 35) / 100, pingPong: c.p('ping_pong', 0) >= 0.5, ratio: c.p('ratio', 75), maxS: DELAY_WINDOW_S });
    return {
      taps, beatS: 60 / c.bpm,
      title: T('delay.title', { bpm: fmt(c.bpm) }),
      foot: T(synced ? 'delay.footSync' : 'delay.foot', { model: c.text('model', model), division: c.label('division', '1/4'), ms: Math.round(timeS * 1000), feedback: Math.round(c.p('feedback', 35)) }),
    };
  }

  function rotaryScene(c) {
    const horn = c.tele ? c.tele.meters.horn || 0 : 0;
    const drum = c.tele ? c.tele.meters.drum || 0 : 0;
    return {
      rotors: [{ name: T('rotary.horn'), hz: horn }, { name: T('rotary.drum'), hz: drum }],
      title: T('rotary.title', { speed: c.text('speed', 'Slow').toLowerCase() }),
      foot: T('rotary.foot', { horn: fmt(horn, 2), drum: fmt(drum, 2) }),
    };
  }

  function tunerScene(c) {
    const midi = c.tele ? c.tele.meters.midi : -1;
    const cents = c.tele ? c.tele.meters.cents || 0 : 0;
    const ok = midi >= 0;
    return {
      big: ok ? noteName(midi) : '—', cents: ok ? cents : null,
      title: T('tuner.title'), foot: ok ? T('tuner.foot', { hz: fmt(c.tele.meters.freq || 0), cents: (cents > 0 ? '+' : '') + fmt(cents) }) : T('tuner.noSignal'),
    };
  }

  function pitchScene(c) {
    const st = c.p('interval', -12);
    return { big: (st > 0 ? '+' : st < 0 ? '−' : '') + Math.abs(st) + ' st', title: T('pitch.title'), foot: T('pitch.foot', { detune: fmt(c.p('detune', 0)), mix: Math.round(c.p('mix', 50)) }) };
  }

  /** Synth: the amplitude envelope (a 0.3 s note), a dot at the live level; the note in the title. */
  function synthScene(c) {
    const pts = M.adsrPoints({ attackMs: c.p('attack', 5), decayMs: c.p('decay', 300), sustain: c.p('sustain', 80) / 100, releaseMs: c.p('release', 300), holdS: 0.3 });
    const span = pts[pts.length - 1].t;
    // Square-root time axis: short attacks stay visible next to long releases.
    const x = (t) => Math.sqrt(t / span) * (W - 20) + 10;
    const y = (v) => H - 14 - v * (H - 40);
    const line = path(pts.map((p) => [x(p.t), y(p.level)]));
    const midi = c.tele ? c.tele.meters.midi : -1;
    const env = c.tele ? c.tele.meters.env || 0 : 0;
    const note = midi >= 0 ? noteName(midi) : '—';
    return {
      grid: boxGrid(0), line, fill: `${line} L${x(span).toFixed(1)} ${y(0)} L${x(0)} ${y(0)} Z`,
      dot: midi >= 0 ? [x(pts[1].t), y(env)] : null,
      title: T('synth.title', { note }),
      foot: T(c.label('source', 'Oscillators') === 'Guitar' ? 'synth.footGuitar' : 'synth.foot', {
        source: c.text('source', 'Oscillators'), wave1: c.text('wave1', 'Saw'), wave2: c.text('wave2', 'Saw'), filter: c.text('filter', 'LP 24'), cutoff: fmtHz(c.p('cutoff', 1500)),
      }),
    };
  }

  // Anti-feedback: the output spectrum (live fill, peak-hold line, 0 dB at the top, −100 dB at
  // the bottom) under the filter's curve (low cut, manual notch, notches found; 0 dB near the top).
  const SPECTRUM_FLOOR_DB = -100;
  const CUT_TOP = 14;
  const CUT_RANGE_DB = 36;
  const ySpec = (dbv) => Math.min(H, Math.max(0, -dbv / -SPECTRUM_FLOOR_DB * H));
  const yCut = (dbv) => Math.min(H, CUT_TOP - dbv / CUT_RANGE_DB * (H - CUT_TOP));
  function spectrumGrid() {
    let g = '';
    for (const f of [50, 100, 200, 500, 1000, 2000, 5000, 10000]) g += `M${xOfF(f).toFixed(0)} 0 L${xOfF(f).toFixed(0)} ${H} `;
    for (const dbv of [-20, -40, -60, -80]) g += `M0 ${ySpec(dbv)} L${W} ${ySpec(dbv)} `;
    return g;
  }
  function feedbackScene(c) {
    const a = c.tele && c.tele.analysis;
    const notches = (a && a.notches) || [];
    const curve = path(M.feedbackResponse(c.p, notches, RESPONSE_POINTS).map((r, i) => [i / RESPONSE_POINTS * W, yCut(r.db)]));
    const scene = { grid: spectrumGrid(), ref: `M0 ${CUT_TOP} L${W} ${CUT_TOP}`, line: curve, title: T('feedback.title') };
    if (!a || !a.bands || !a.bands.length) return Object.assign(scene, { foot: T('feedback.waiting') });
    const xOfBand = (k) => xOfF(a.lo * Math.pow(a.hi / a.lo, k / (a.bands.length - 1)));
    const live = a.bands.map((b, k) => [xOfBand(k), ySpec(b)]);
    const hold = c.history.hold && c.history.hold.length === a.bands.length ? c.history.hold : a.bands;
    const top = hold.reduce((best, b, k) => (b > hold[best] ? k : best), 0);
    const topHz = a.lo * Math.pow(a.hi / a.lo, top / (a.bands.length - 1));
    const cut = notches.reduce((m, n) => Math.min(m, n[1]), 0);
    return Object.assign(scene, {
      fill: `${path(live)} L${live[live.length - 1][0].toFixed(1)} ${H} L${live[0][0].toFixed(1)} ${H} Z`,
      line2: path(hold.map((b, k) => [xOfBand(k), ySpec(b)])),
      dot: [xOfBand(top), ySpec(hold[top])],
      foot: T('feedback.foot', { peak: fmtHz(topHz), level: fmt(hold[top], 0), notches: notches.length, cut: fmt(cut) }),
    });
  }

  const SCENES = { feedback: feedbackScene, console: consoleScene, synth: synthScene, dyn: dynScene, eq: eqScene, geq: geqScene, wah: wahScene, phaser: phaserScene, comb: combScene, lfo: lfoScene, drive: driveScene, amp: ampScene, ir: irScene, nam: namScene, reverb: reverbScene, delay: delayScene, rotary: rotaryScene, tuner: tunerScene, pitch: pitchScene };

  // --- rendering --------------------------------------------------------------------

  function create(host) {
    const svg = document.createElementNS(SVG, 'svg');
    svg.setAttribute('viewBox', `0 0 ${W} ${H}`);
    svg.setAttribute('preserveAspectRatio', 'none');
    svg.setAttribute('class', 'viz-svg');
    svg.setAttribute('role', 'img');
    const mk = (tag, cls) => { const e = document.createElementNS(SVG, tag); e.setAttribute('class', cls); svg.append(e); return e; };
    const parts = { grid: mk('path', 'v-grid'), ref: mk('path', 'v-ref'), fill: mk('path', 'v-fill'), line2: mk('path', 'v-line2'), line: mk('path', 'v-line') };
    const dot = mk('circle', 'v-dot');
    dot.setAttribute('r', '6');
    const title = el('span', { class: 'viz-title' });
    const foot = el('span', { class: 'viz-foot' });
    const layer = el('div', { class: 'viz-layer' });
    host.replaceChildren(title, svg, layer, foot);
    let layerKind = '';

    function drawTaps(s) {
      if (layerKind !== 'delay') { layer.replaceChildren(el('div', { class: 'v-axis' }), el('span', { class: 'v-lr l', text: 'L' }), el('span', { class: 'v-lr r', text: 'R' }), el('div', { class: 'v-taps' })); layerKind = 'delay'; }
      const box = layer.querySelector('.v-taps');
      const bars = [];
      for (const t of s.taps) {
        const x = (t.t / DELAY_WINDOW_S * 100).toFixed(2) + '%';
        const h = Math.max(6, t.amp * 46) + '%';
        for (const side of t.side === 'LR' ? ['L', 'R'] : [t.side]) {
          bars.push(el('div', { class: 'v-tap' + (t.wide ? ' wide' : ''), style: `left:${x};height:${h};${side === 'L' ? 'bottom:52%' : 'top:52%'}` }));
        }
      }
      for (let b = 0; b * s.beatS <= DELAY_WINDOW_S; b++) bars.push(el('span', { class: 'v-beat', style: `left:${(b * s.beatS / DELAY_WINDOW_S * 100).toFixed(2)}%`, text: String(b) }));
      box.replaceChildren(...bars);
    }

    function drawRotors(s, dt) {
      if (layerKind !== 'rotary') {
        layer.replaceChildren(...s.rotors.map((r) => el('div', { class: 'v-rotor' }, el('div', { class: 'disc' }, el('div', { class: 'arm' }), el('div', { class: 'hub' })), el('span', { class: 'cap' }))));
        layerKind = 'rotary';
        layer.angles = s.rotors.map(() => 0);
      }
      [...layer.children].forEach((node, i) => {
        layer.angles[i] = (layer.angles[i] + s.rotors[i].hz * 360 * dt) % 360;
        node.querySelector('.arm').style.transform = `rotate(${layer.angles[i].toFixed(1)}deg)`;
        node.querySelector('.cap').textContent = `${s.rotors[i].name} · ${fmt(s.rotors[i].hz, 2)} Hz`;
      });
    }

    function drawBig(s) {
      if (layerKind !== 'big') { layer.replaceChildren(el('span', { class: 'v-big' }), el('div', { class: 'v-cents' }, el('div', { class: 'needle' }))); layerKind = 'big'; }
      layer.querySelector('.v-big').textContent = s.big;
      const needle = layer.querySelector('.needle');
      // The cents scale belongs to the tuner (cents: null = no note yet); other big readouts have none.
      layer.querySelector('.v-cents').style.display = s.cents === undefined ? 'none' : '';
      needle.style.display = s.cents === null || s.cents === undefined ? 'none' : '';
      if (s.cents !== null && s.cents !== undefined) needle.style.left = (50 + Math.max(-50, Math.min(50, s.cents))) + '%';
    }

    /**
     * ctx: {type, d, p(id, fallback), label(id, fallback): the engine's (English) enum label, for logic,
     *       text(id, fallback): the same label in the user's language, for display, tele, history:{gr}, bpm, t}.
     * Returns the scene (for meters).
     */
    function render(ctx, dt) {
      const kind = kindOf(ctx.type);
      const s = SCENES[kind] ? SCENES[kind](ctx) : { title: ctx.d.description || '', foot: '' };
      title.textContent = s.title || '';
      foot.textContent = s.foot || '';
      svg.setAttribute('aria-label', s.title || '');
      for (const k of Object.keys(parts)) parts[k].setAttribute('d', s[k] || '');
      svg.style.display = s.taps || s.rotors || s.big !== undefined ? 'none' : '';
      dot.style.display = s.dot ? '' : 'none';
      if (s.dot) { dot.setAttribute('cx', s.dot[0].toFixed(1)); dot.setAttribute('cy', s.dot[1].toFixed(1)); }
      if (s.taps) drawTaps(s);
      else if (s.rotors) drawRotors(s, dt);
      else if (s.big !== undefined) drawBig(s);
      else if (layerKind) { layer.replaceChildren(); layerKind = ''; }
      return s;
    }

    return { render };
  }

  global.HepViz = { create, kindOf };
})(typeof window !== 'undefined' ? window : globalThis);
