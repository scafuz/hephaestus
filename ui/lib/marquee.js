/*
 * Labels never wrap: a text wider than its box scrolls slowly back and forth
 * ("ping pong") instead of wrapping or being cut. Elements opt in with the
 * `pp` class (or a selector registered with watch()); a single observer
 * re-measures them when their text or size changes and toggles the motion.
 * Users who ask for reduced motion get an ellipsis instead (CSS).
 * Also: widthCh(), the width in characters that fits every value a numeric
 * readout can show, so live numbers never make the layout jump.
 * Plain script: window.HepMarquee; Node: module.exports (pure parts only).
 */
(function (global) {
  'use strict';

  const SPEED_PX_S = 28;   // scrolling speed
  const MIN_SECONDS = 2.5; // one way, plus the pauses at both ends (CSS keyframes)
  const SLACK_PX = 1;      // sub-pixel overflow is not worth moving for
  const PAUSE_SHARE = 0.3; // part of each way spent still at an end (matches the keyframes)

  /** Motion for a content `contentW` px wide in a box `availW` px wide. */
  function plan(contentW, availW) {
    const overflow = contentW - availW;
    if (availW <= 0 || overflow <= SLACK_PX) return { on: false, shift: 0, seconds: 0 };
    const seconds = Math.max(MIN_SECONDS, overflow / SPEED_PX_S / (1 - PAUSE_SHARE));
    return { on: true, shift: -Math.round(overflow * 10) / 10, seconds: Math.round(seconds * 10) / 10 };
  }

  const sameShift = (a, b) => Math.abs(a - b) < SLACK_PX;

  /** Width in `ch` fitting every sample text (monospace or tabular digits). */
  const widthCh = (samples) => samples.reduce((w, s) => Math.max(w, [...String(s)].length), 0);

  // --- DOM side ---------------------------------------------------------------------
  const selectors = ['.pp'];

  function measure(e) {
    const style = global.getComputedStyle(e);
    const avail = e.clientWidth - parseFloat(style.paddingLeft) - parseFloat(style.paddingRight);
    const range = global.document.createRange();
    range.selectNodeContents(e);
    const p = plan(range.getBoundingClientRect().width, avail);
    const current = parseFloat(e.style.getPropertyValue('--pp-shift')) || 0;
    if (!p.on) {
      if (e.classList.contains('pp-on')) {
        e.classList.remove('pp-on');
        e.style.removeProperty('--pp-shift');
      }
      return;
    }
    if (e.classList.contains('pp-on') && sameShift(current, p.shift)) return; // keep it running smoothly
    e.style.setProperty('--pp-shift', p.shift + 'px');
    e.style.setProperty('--pp-time', p.seconds + 's');
    e.classList.add('pp-on');
  }

  function watch(root, extraSelectors) {
    selectors.push(...(extraSelectors || []));
    const sel = selectors.join(',');
    let pending = new Set();
    let all = true;
    let frame = 0;
    const flush = () => {
      frame = 0;
      const targets = all ? [...root.querySelectorAll(sel)] : [...pending];
      pending = new Set();
      all = false;
      for (const e of targets) if (e.isConnected) measure(e);
    };
    const schedule = () => { if (!frame) frame = global.requestAnimationFrame(flush); };
    const collect = (node) => {
      const e = node.nodeType === 1 ? node : node.parentElement;
      if (!e) return;
      const own = e.closest(sel);
      if (own) pending.add(own);
      if (node.nodeType === 1) for (const x of e.querySelectorAll(sel)) pending.add(x);
    };
    new global.MutationObserver((records) => {
      for (const r of records) {
        if (r.type === 'characterData') collect(r.target);
        else { collect(r.target); r.addedNodes.forEach(collect); }
      }
      if (pending.size) schedule();
    }).observe(root, { subtree: true, childList: true, characterData: true });
    new global.ResizeObserver(() => { all = true; schedule(); }).observe(root);
    if (global.document.fonts) global.document.fonts.ready.then(() => { all = true; schedule(); });
    schedule();
  }

  const api = { plan, sameShift, widthCh, watch, SPEED_PX_S, MIN_SECONDS };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepMarquee = api;
})(typeof window !== 'undefined' ? window : globalThis);
