/*
 * Global tempo: BPM display, beat LEDs, ± nudge and TAP (also the T key).
 * The engine owns the tempo (tempo.set); tap timing is measured here.
 * Plain script: window.HepTempoBar.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const I18n = global.HepI18n;
  const { t } = I18n;
  const MIN_BPM = 30;
  const MAX_BPM = 300;
  const TAP_WINDOW_MS = 2500; // taps further apart start a new measurement
  const TAP_KEEP = 5;
  const NUDGE_BPM = 0.5;
  const NUDGE_BPM_COARSE = 5;
  const BEATS_PER_BAR = 4;
  const LED_ON_FRACTION = 0.35;
  const TAP_FLASH_MS = 150;

  const clampBpm = (v) => Math.min(MAX_BPM, Math.max(MIN_BPM, v));
  const round1 = (v) => Math.round(v * 10) / 10;

  /** BPM from tap times (ms, ascending): mean interval of the recent run, or null. */
  function bpmFromTaps(taps) {
    if (taps.length < 2) return null;
    const span = taps[taps.length - 1] - taps[0];
    return round1(clampBpm(60000 / (span / (taps.length - 1))));
  }

  /**
   * @param {HTMLElement} host
   * @param {{bpm(): number, setBpm(bpm: number): void}} api
   */
  function create(host, api) {
    let taps = [];
    let t0 = performance.now(); // beat 1 of the LED cycle
    let raf = 0;

    const value = el('span', { class: 'bpm', text: '—' });
    const leds = Array.from({ length: BEATS_PER_BAR }, () => el('span', { class: 'beat' }));
    const tapBtn = el('button', { class: 'mbtn tap', type: 'button', text: 'TAP', 'aria-label': t('tempo.tapLabel'), onclick: tap });
    const nudge = (sign) => (e) => api.setBpm(round1(clampBpm(api.bpm() + sign * (e.shiftKey ? NUDGE_BPM_COARSE : NUDGE_BPM))));

    host.replaceChildren(el('div', { class: 'lcd tempo' },
      el('div', { class: 'tempo-read' },
        el('span', { class: 'tempo-src', text: t('tempo.title') }),
        el('span', { class: 'tempo-val' }, value, el('small', { text: ' BPM' }))),
      el('div', { class: 'beats', 'aria-hidden': 'true' }, ...leds),
      el('div', { class: 'nudge' },
        el('button', { class: 'mbtn', type: 'button', text: '+', 'aria-label': t('tempo.up'), onclick: nudge(1) }),
        el('button', { class: 'mbtn', type: 'button', text: '−', 'aria-label': t('tempo.down'), onclick: nudge(-1) })),
      tapBtn));

    function tap() {
      const now = performance.now();
      taps = taps.filter((at) => now - at < TAP_WINDOW_MS).concat([now]).slice(-TAP_KEEP);
      t0 = now;
      tapBtn.classList.add('on');
      setTimeout(() => tapBtn.classList.remove('on'), TAP_FLASH_MS);
      const bpm = bpmFromTaps(taps);
      if (bpm !== null) api.setBpm(bpm);
    }

    function frame() {
      raf = 0;
      const beatMs = 60000 / api.bpm();
      const elapsed = performance.now() - t0;
      const beat = Math.floor(elapsed / beatMs) % BEATS_PER_BAR;
      const lit = (elapsed % beatMs) / beatMs < LED_ON_FRACTION;
      leds.forEach((l, i) => {
        l.classList.toggle('on', lit && i === beat);
        l.classList.toggle('one', lit && i === beat && i === 0);
      });
      schedule();
    }
    const reduced = global.matchMedia ? global.matchMedia('(prefers-reduced-motion: reduce)') : null;
    function schedule() {
      if (!raf && !(reduced && reduced.matches) && !document.hidden) raf = requestAnimationFrame(frame);
    }
    document.addEventListener('visibilitychange', schedule);
    if (reduced) reduced.addEventListener('change', schedule);
    document.addEventListener('keydown', (e) => {
      if (e.key !== 't' && e.key !== 'T') return;
      if (e.metaKey || e.ctrlKey || e.altKey) return;
      const tag = document.activeElement && document.activeElement.tagName;
      if (tag === 'INPUT' || tag === 'TEXTAREA') return;
      tap();
    });
    schedule();

    return {
      /** The engine's tempo changed (tempo message, graph load). */
      refresh() { value.textContent = I18n.num(api.bpm(), 1); },
    };
  }

  global.HepTempoBar = { create, bpmFromTaps };
})(typeof window !== 'undefined' ? window : globalThis);
