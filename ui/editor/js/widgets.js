/*
 * DOM widgets of the editor: level meters, gain-reduction bars, knobs and
 * choice buttons. Built once, then updated in place at telemetry rate.
 * Plain script: window.HepWidgets.
 */
(function (global) {
  'use strict';

  const I18n = global.HepI18n;
  const FLOOR_DB = -60;
  const KNOB_SWEEP_DEG = 270;
  const DRAG_PX_FULL_RANGE = 200;

  function el(tag, attrs, ...kids) {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (v === undefined || v === null || v === false) continue;
      if (k.startsWith('on')) e[k] = v;
      else if (k === 'text') e.textContent = v;
      else e.setAttribute(k, v === true ? '' : v);
    }
    for (const k of kids) if (k !== null && k !== undefined) e.append(k);
    return e;
  }

  const pct = (db) => Math.max(0, Math.min(100, ((db - FLOOR_DB) / -FLOOR_DB) * 100));
  const fmtDb = (db) => (db <= FLOOR_DB + 0.5 ? '−∞' : (db > 0 ? '+' : '') + I18n.num(db, 1));

  /**
   * A live number keeps one width, the widest of the texts it can show, so the
   * layout around it never jumps as it changes.
   */
  function fixedWidth(e, samples) {
    e.style.minWidth = global.HepMarquee.widthCh(samples) + 'ch';
    e.classList.add('num');
    return e;
  }
  /** Every text a dB meter can show. */
  const dbSamples = () => [fmtDb(FLOOR_DB + 1), fmtDb(-Infinity), fmtDb(24.9), fmtDb(-0.1)];

  /** Segmented level bar: peak cover, optional peak-hold line. */
  /** Peak bar, vertical (fills upwards) or horizontal (fills to the right), with optional hold line. */
  function levelBar(width, height, withHold, horizontal = false) {
    const cover = el('div', { class: 'cover' });
    const hold = withHold ? el('div', { class: 'hold' }) : null;
    const root = el('div', { class: horizontal ? 'vbar hz' : 'vbar', style: `width:${width}px;height:${height}px` }, cover, el('div', { class: 'seg' }), hold);
    const size = horizontal ? 'width' : 'height';
    const at = horizontal ? 'left' : 'bottom';
    return {
      root,
      set(level) {
        cover.style[size] = 100 - pct(level.peak) + '%';
        if (hold) hold.style[at] = pct(level.hold) + '%';
      },
    };
  }

  /** Gain reduction drawn from the top: 0 dB empty, `min` dB full. */
  function grBar(width, height, minDb) {
    const fill = el('div', { class: 'grfill' });
    const root = el('div', { class: 'vbar gr', style: `width:${width}px;height:${height}px` }, fill, el('div', { class: 'seg' }));
    return { root, set(db) { fill.style.height = Math.max(0, Math.min(100, (db / minDb) * 100)) + '%'; } };
  }

  /** Port meter for the header, one row: name, horizontal bar, dB readout, clip LED (click to reset). */
  function portMeter(name, onResetClip) {
    const bar = levelBar(120, 8, true, true);
    const clip = el('button', { class: 'clip', title: I18n.t('meters.clipTitle'), 'aria-label': I18n.t('meters.clipReset', { name }), onclick: onResetClip });
    const db = fixedWidth(el('span', { class: 'db', text: '−∞' }), dbSamples());
    const root = el('div', { class: 'port', title: name }, el('span', { class: 'pname etch pp', text: name }), bar.root, db, clip);
    return {
      root,
      set(level) {
        bar.set(level);
        db.textContent = fmtDb(level.peak);
        clip.classList.toggle('on', level.clips > 0);
      },
    };
  }

  /**
   * Knob for a continuous parameter. Vertical drag (Shift = fine), wheel,
   * arrow keys, Page Up/Down, Home/End; double click or Enter restores the default.
   * `onChange(value)` gets plain units; `refresh(value)` redraws from outside.
   */
  const NUDGE_MAX_TRIES = 200;

  function knob(p, onChange) {
    const Hep = global.Hep;
    const cap = el('div', { class: 'cap' });
    const wrap = el('div', {
      class: 'knob-wrap', role: 'slider', tabindex: '0', 'aria-label': p.name,
      'aria-valuemin': '0', 'aria-valuemax': '100', title: p.description || p.name,
    }, el('div', { class: 'knob' }, cap));
    // The value box fits the widest text of the range: ends, default and points between.
    const samples = [p.minValue, p.maxValue, p.defaultValue, ...[...Array(21).keys()].map((i) => Hep.param.fromNormalized(p, i / 20))]
      .map((v) => Hep.param.format(p, v));
    const val = fixedWidth(el('span', { class: 'lcd cval' }), samples);
    const root = el('div', { class: 'ctl' }, wrap, el('span', { class: 'cname etch pp', text: p.name }), val);
    let norm = 0;

    function draw(value) {
      norm = Hep.param.toNormalized(p, value);
      const deg = -KNOB_SWEEP_DEG / 2 + norm * KNOB_SWEEP_DEG;
      cap.style.transform = `rotate(${deg}deg)`;
      wrap.style.background = `conic-gradient(from ${-KNOB_SWEEP_DEG / 2}deg, var(--knob-accent, rgba(255,176,32,.55)) 0 ${norm * KNOB_SWEEP_DEG}deg, rgba(0,0,0,.5) 0 ${KNOB_SWEEP_DEG}deg, transparent 0)`;
      const text = Hep.param.format(p, value);
      val.textContent = text;
      wrap.setAttribute('aria-valuenow', String(Math.round(norm * 100)));
      wrap.setAttribute('aria-valuetext', text);
    }
    function setNorm(n) {
      const v = Hep.param.fromNormalized(p, Math.min(1, Math.max(0, n)));
      draw(v);
      onChange(v);
    }
    /** Moves by `delta` of normalized travel, at least one quantization step. */
    function nudge(delta) {
      const current = Hep.param.fromNormalized(p, norm);
      for (let n = norm + delta, i = 0; i < NUDGE_MAX_TRIES && n >= 0 && n <= 1; n += delta, i++) {
        if (Hep.param.fromNormalized(p, n) !== current) return setNorm(n);
      }
      setNorm(delta > 0 ? 1 : 0);
    }

    let drag = null;
    wrap.onpointerdown = (e) => {
      wrap.setPointerCapture(e.pointerId);
      drag = { y: e.clientY, start: norm };
    };
    wrap.onpointermove = (e) => {
      if (!drag) return;
      const scale = e.shiftKey ? 0.2 : 1;
      setNorm(drag.start + ((drag.y - e.clientY) / DRAG_PX_FULL_RANGE) * scale);
    };
    wrap.onpointerup = wrap.onpointercancel = () => { drag = null; };
    wrap.ondblclick = () => { draw(p.default); onChange(p.default); };
    wrap.onwheel = (e) => { e.preventDefault(); if (e.deltaY) nudge(-Math.sign(e.deltaY) * (e.shiftKey ? 0.005 : 0.02)); };
    wrap.onkeydown = (e) => {
      if (e.key === 'Home' || e.key === 'End') { e.preventDefault(); return setNorm(e.key === 'Home' ? 0 : 1); }
      if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); draw(p.default); return onChange(p.default); } // like double click
      const step = { ArrowUp: 0.01, ArrowRight: 0.01, ArrowDown: -0.01, ArrowLeft: -0.01, PageUp: 0.1, PageDown: -0.1 }[e.key];
      if (step === undefined) return;
      e.preventDefault();
      nudge(step * (e.shiftKey ? 0.2 : 1));
    };

    return { root, refresh: draw, isActive: () => drag !== null };
  }

  /** Segmented buttons for enum and bool parameters. */
  function choice(p, onChange) {
    const labels = p.type === 'bool' ? [I18n.t('common.off'), I18n.t('common.on')] : p.enumLabels;
    const buttons = labels.map((label, i) =>
      el('button', { class: 'mbtn', type: 'button', text: label, 'aria-pressed': 'false', onclick: () => onChange(i) }));
    const root = el('div', { class: 'choice', title: p.description || '' },
      el('span', { class: 'cname etch', text: p.name }),
      el('div', { class: 'opts', role: 'group', 'aria-label': p.name }, ...buttons));
    return {
      root,
      refresh(value) {
        const idx = Math.round(value);
        buttons.forEach((b, i) => { b.classList.toggle('on', i === idx); b.setAttribute('aria-pressed', String(i === idx)); });
      },
      isActive: () => false,
    };
  }

  function trigger(p, onChange) {
    const root = el('div', { class: 'choice' }, el('button', { class: 'mbtn', type: 'button', text: p.name, onclick: () => onChange(1) }));
    return { root, refresh() {}, isActive: () => false };
  }

  const FADER_STEPS = 1000;

  /**
   * Vertical fader (graphic EQ bands): a native range input turned upright, so
   * arrows, Page Up/Down, Home/End and screen readers work; double click restores
   * the default. Same interface as the knob.
   */
  function fader(p, onChange) {
    const Hep = global.Hep;
    const input = el('input', { class: 'fader-input', type: 'range', min: '0', max: String(FADER_STEPS), step: '1',
      'aria-label': p.name, title: p.description || p.name });
    const val = el('span', { class: 'lcd fval mono' });
    const root = el('div', { class: 'fader' }, el('div', { class: 'fader-track' }, el('span', { class: 'fader-zero' }), input),
      val, el('span', { class: 'cname etch pp', text: p.short || p.name, title: p.name }));
    let active = false;
    function draw(value) {
      input.value = String(Math.round(Hep.param.toNormalized(p, value) * FADER_STEPS));
      val.textContent = Hep.param.format(p, value).replace(/ dB$/, '');
      input.setAttribute('aria-valuetext', Hep.param.format(p, value));
    }
    input.addEventListener('input', () => {
      const v = Hep.param.fromNormalized(p, Number(input.value) / FADER_STEPS);
      draw(v);
      onChange(v);
    });
    input.addEventListener('pointerdown', () => { active = true; });
    input.addEventListener('pointerup', () => { active = false; });
    input.addEventListener('pointercancel', () => { active = false; });
    input.addEventListener('dblclick', () => { draw(p.default); onChange(p.default); });
    return { root, refresh: draw, isActive: () => active };
  }

  /** Control for any descriptor parameter. */
  function control(p, onChange) {
    if (p.widget === 'fader') return fader(p, onChange);
    if (p.type === 'continuous') return knob(p, onChange);
    if (p.type === 'trigger') return trigger(p, onChange);
    return choice(p, onChange);
  }

  /** Key of a channel mode (HepGraph.channelMode) for the `channels.*` texts: dual mono is its own wording. */
  const channelKey = (info) => (info.mode === 'stereo' && info.dualMono ? 'dualMono' : info.mode);

  /** How a block runs, in words (inspector, block editor). */
  const channelText = (info) => I18n.t('channels.text.' + channelKey(info));

  /**
   * Small M / S / M→S badge. `info` is a HepGraph.channelMode result (a block in
   * the graph) or a capability string (a type in the library).
   */
  function channelBadge(info) {
    if (typeof info === 'string') {
      return el('span', { class: 'ch-badge cap-' + info, text: I18n.t('channels.badge.' + info), title: I18n.t('channels.capability.' + info) });
    }
    return el('span', {
      class: 'ch-badge ch-' + info.mode + (info.dualMono ? ' dual' : ''),
      text: I18n.t('channels.badge.' + info.mode),
      title: I18n.t('channels.title.' + channelKey(info)),
    });
  }

  global.HepWidgets = { el, pct, fmtDb, fixedWidth, dbSamples, levelBar, grBar, portMeter, knob, fader, control, channelBadge, channelText, FLOOR_DB };
})(typeof window !== 'undefined' ? window : globalThis);
