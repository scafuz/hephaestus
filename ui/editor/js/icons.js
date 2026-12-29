/*
 * Block icons, from the design ("Icone effetti"): stroke icons on a 24×24
 * grid, round ends, one path each. Colour comes from CSS (currentColor), so
 * active / bypass / error states only change `color`.
 *
 * Plain script: window.HepIcons; also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  /** Circle as path data (two arcs), so every icon stays a single path. */
  const C = (x, y, r) => `M${x - r} ${y}a${r} ${r} 0 1 0 ${2 * r} 0a${r} ${r} 0 1 0 ${-2 * r} 0`;

  const PATHS = Object.freeze({
    // Utility
    gain: 'M6 5L19 12L6 19Z M2 12H6 M19 12H22',
    mixer: 'M6 3V21 M12 3V21 M18 3V21 M4 14H8 M10 8H14 M16 12H20',
    input: 'M2 12H14 M10 8L14 12L10 16 M15 4H21V20H15',
    output: 'M9 12H21 M17 8L21 12L17 16 M9 4H3V20H9',
    join: 'M2 6H6C10 6 10 12 14 12H22 M2 18H6C10 18 10 12 14 12 M19 9L22 12L19 15',
    split: 'M2 12H8 M8 12C12 12 12 6 16 6H22 M8 12C12 12 12 18 16 18H22 M19 3L22 6L19 9 M19 15L22 18L19 21',
    phase: `${C(12, 12, 8)} M6 18L18 6`,
    tuner: `M3 17a9 9 0 0 1 18 0 M12 17L16 9 M12 8V6 M6.5 11.5L5 10 M17.5 11.5L19 10 M8 21H16 ${C(12, 17, 1)}`,
    looper: `M20 12a8 8 0 1 1-2.3-5.7 M20 4V8H16 ${C(12, 12, 2.5)}`,
    loop: 'M2 8H11a4 4 0 0 1 0 8H5 M8 5L11 8L8 11 M8 13L5 16L8 19 M15 12H22',
    // Not in the design set: balance arrows around a small knob, same grid and stroke.
    pan: `M2 12H8 M16 12H22 M5 9L2 12L5 15 M19 9L22 12L19 15 ${C(12, 12, 3.5)} M12 12L14 9`,
    // Not in the design set (LIVE console): a fader with its cap, a stereo bus, a crosspoint grid.
    fader: 'M12 2V22 M8 14H16V18H8Z M5 4H7 M5 8H7 M5 12H7 M17 4H19 M17 8H19 M17 12H19',
    bus: 'M2 8H22 M2 16H22 M6 4V8 M10 4V8 M14 16V20 M18 16V20',
    matrix: `M3 3H21V21H3Z M3 9H21 M3 15H21 M9 3V21 M15 3V21 ${C(6, 6, 1.2)} ${C(12, 12, 1.2)} ${C(18, 18, 1.2)}`,
    // Filters
    eq: 'M5 3V21 M12 3V21 M19 3V21 M3 9H7 M10 15H14 M17 7H21',
    parametric: 'M2 17C6 17 8 17 10 11C11 6 13 6 14 11C16 17 18 17 22 17 M2 21H22',
    filter: 'M2 19C8 19 9 7 13 7H22 M2 22H22',
    // Not in the design set: a flat response with one narrow notch, same grid and stroke.
    notch: 'M2 8H9.5L12 18L14.5 8H22 M2 21H22',
    wah: `M3 20H21 M5 18L19 9V13L8 18 ${C(5.5, 18.5, 1.2)} M17 4C18.5 5 18.5 7 17 8 M20 3C22.5 5 22.5 8 20 10`,
    autowah: `M3 20H21 M5 18L19 9V13L8 18 ${C(5.5, 18.5, 1.2)} M4 4L6 8L8 4L10 8L12 4`,
    // Dynamics
    gate: 'M2 17H7V7H16V17H22 M11 3V5 M11 19V21',
    comp: 'M12 2V9 M9 6L12 9L15 6 M12 22V15 M9 18L12 15L15 18 M3 12H21',
    limiter: 'M2 19L9 8H22 M2 5H22 M18 2V5',
    sustainer: 'M2 6H6V14 M6 14C10 14 14 15 22 16 M2 20H22',
    // Drive
    boost: 'M12 18V4 M6 10L12 4L18 10 M5 21H19',
    overdrive: 'M2 12C3 7 5 6 7 6H9C11 6 12 9 12 12C12 15 13 18 15 18H17C19 18 21 17 22 12',
    distortion: 'M2 12L4 5H10L12 12L14 19H20L22 12',
    fuzz: 'M2 12L4 6L6 16L8 4L10 18L12 6L14 17L16 5L18 16L20 8L22 12',
    // Preamp and amp
    preamp: 'M8 19V9a4 4 0 0 1 8 0V19Z M10 12H14 M10 15H14 M10 19V22 M12 19V22 M14 19V22 M12 5V3',
    amp: `M2 8H22V20H2Z M2 12H22 M9 8V5H15V8 M5 16H19 M5 18H19 ${C(6, 10, 0.6)} ${C(10, 10, 0.6)} ${C(14, 10, 0.6)} ${C(18, 10, 0.6)}`,
    nam: `M2 9H22V21H2Z M9 9V6H15V9 M6 15L12 12.5 M6 15L12 17.5 M12 12.5L18 15 M12 17.5L18 15 ${C(6, 15, 1.3)} ${C(12, 12.5, 1.3)} ${C(12, 17.5, 1.3)} ${C(18, 15, 1.3)}`,
    // Cabinet and IR
    cab: `M3 3H21V21H3Z ${C(8, 8, 3)} ${C(16, 8, 3)} ${C(8, 16, 3)} ${C(16, 16, 3)}`,
    ir: 'M2 20H22 M4 20V3 M7 20V11 M10 20V14 M13 20V16 M16 20V17.5 M19 20V18.5',
    mic: 'M9 3H15V11a3 3 0 0 1-6 0Z M5 10a7 7 0 0 0 14 0 M12 17V21 M8 21H16',
    // Modulation
    chorus: 'M2 12C5 5 8 5 11 12S17 19 22 12 M2 12C5 19 8 19 11 12S17 5 22 12',
    flanger: 'M2 12C3 5 5 5 6 12S8 19 9 12S10.5 6 11.5 12S13 18 13.8 12S15 7 15.8 12S17 17 17.6 12S18.6 8 19.2 12S20.4 15.5 22 12',
    phaser: `M12 3a9 9 0 0 1 9 9 M12 21a9 9 0 0 1-9-9 M12 7a5 5 0 0 1 5 5 M12 17a5 5 0 0 1-5-5 ${C(12, 12, 1)}`,
    tremolo: 'M2 12C3 9.5 4 9.5 5 12S7 14.5 8 12 M8 12C9 5 10 5 11 12S13 19 14 12 M14 12C15 9.5 16 9.5 17 12S19 14.5 20 12H22 M2 3H22 M2 21H22',
    vibrato: 'M2 12C4 6 6 6 8 12S12 18 14 12S18 6 22 12 M17 3L20 5L17 7 M7 21L4 19L7 17',
    rotary: `M12 12L20 9V15Z M12 12L4 9V15Z ${C(12, 12, 1.5)} M5 4.5A10 10 0 0 1 17 3.5 M17 1V4H14`,
    // Delay
    delay: 'M3 5V19 M8 7V17 M13 9V15 M18 10.5V13.5 M22 11.5V12.5',
    pingpong: `M4 6L20 12L4 18 ${C(4, 6, 1.5)} ${C(20, 12, 1.5)} ${C(4, 18, 1.5)}`,
    tape: `M2 5H22V19H2Z ${C(8, 11, 2.5)} ${C(16, 11, 2.5)} M6 19L8 15H16L18 19`,
    // Reverb
    reverb: `${C(5, 19, 1)} M5 13a6 6 0 0 1 6 6 M5 9a10 10 0 0 1 10 10 M5 5a14 14 0 0 1 14 14`,
    plate: 'M4 8H20V16H4Z M4 8L2 5 M20 8L22 5 M4 16L2 19 M20 16L22 19 M8 12H16',
    spring: 'M2 12H4C5 7 6 7 7 12S9 17 10 12S12 7 13 12S15 17 16 12S18 7 19 12H22 M2 8V16 M22 8V16',
    shimmer: 'M17 2L18 5L21 6L18 7L17 10L16 7L13 6L16 5Z M3 21a7 7 0 0 1 7-7 M3 21a11 11 0 0 1 11-11',
    // Pitch
    pitch: `M9 18V5L20 3V16 ${C(6.5, 18, 2.5)} ${C(17.5, 16, 2.5)}`,
    octaver: `${C(7, 19, 2.5)} ${C(16, 9, 2.5)} M9.5 19V9 M18.5 9V2 M3 14H21`,
    // Not in the design set: a note snapping onto the lines of a pitch grid.
    autotune: `${C(6.5, 17, 2.5)} M9 17V4L13 6 M15 6H22 M15 12H22 M15 18H22 M18.5 7.5V10.5 M17 9L18.5 10.5L20 9`,
    harmonizer: `${C(9, 19, 2)} ${C(9, 14, 2)} ${C(9, 9, 2)} M11 19V3 M15 5H21 M15 9H20`,
    // Synth
    vocoder: 'M5 5a3 3 0 0 1 6 0V10a3 3 0 0 1 -6 0Z M2 10a6 6 0 0 0 12 0 M8 16V21 M5 21H11 M17 6V16 M20 9V13 M23 10.5V11.5', // a microphone and its bands
    synth: 'M2 10H22V21H2Z M6 10V21 M10 10V21 M14 10V21 M18 10V21 M5 10V16H7V10 M13 10V16H15V10 M17 10V16H19V10 M2 6C4 2 6 2 8 6S12 10 14 6',
    osc: 'M2 12H5L8 5L12 19L16 5L19 12H22',
    // Generic block, for types this file does not know yet.
    block: 'M4 4H20V20H4Z M8 9H16 M8 12H16 M8 15H13',
  });

  /** Engine node type → icon. */
  const KIND_BY_TYPE = Object.freeze({
    'hep.amp': 'amp', 'hep.autotune': 'autotune', 'hep.cabsim': 'cab', 'hep.chorus': 'chorus', 'hep.comp': 'comp', 'hep.delay': 'delay',
    'hep.drive': 'overdrive', 'hep.eq': 'parametric', 'hep.feedback': 'notch', 'hep.geq': 'eq', 'hep.geq_bass': 'eq', 'hep.flanger': 'flanger', 'hep.gain': 'gain', 'hep.gate': 'gate',
    'hep.ir': 'ir', 'hep.limiter': 'limiter', 'hep.mix': 'mixer', 'hep.nam': 'nam', 'hep.pan': 'pan',
    'hep.phaser': 'phaser', 'hep.pitch': 'pitch', 'hep.preamp': 'preamp', 'hep.reverb': 'reverb', 'hep.rotary': 'rotary',
    'hep.split': 'split', 'hep.strip': 'fader', 'hep.bus': 'bus', 'hep.matrix': 'matrix', 'hep.synth': 'synth', 'hep.tremolo': 'tremolo', 'hep.vocoder': 'vocoder', 'hep.tuner': 'tuner', 'hep.wah': 'wah',
    'hep:parallel': 'split', // the editor's split + mix pair
    'hep:in': 'input', 'hep:out': 'output', 'hep:split': 'split', 'hep:mix': 'join', // the library's IN, OUT, SPLIT and MIX (ADR-0007)
  });

  const FALLBACK = 'block';
  const PARALLEL = 'hep:parallel';
  const SVG_NS = 'http://www.w3.org/2000/svg';

  const hasIcon = (type) => Object.prototype.hasOwnProperty.call(KIND_BY_TYPE, type);
  const kindOf = (type) => (hasIcon(type) ? KIND_BY_TYPE[type] : FALLBACK);
  const path = (kind) => PATHS[kind] || PATHS[FALLBACK];
  const kinds = () => Object.keys(PATHS);
  /** The design thickens the stroke at small sizes so it does not fade. */
  const strokeWidth = (size) => (size <= 18 ? 1.9 : 1.6);

  /** An <svg class="ico"> for a node type, `size` px square; decorative (aria-hidden). */
  function svg(type, size) {
    const root = document.createElementNS(SVG_NS, 'svg');
    root.setAttribute('viewBox', '0 0 24 24');
    root.setAttribute('width', String(size));
    root.setAttribute('height', String(size));
    root.setAttribute('aria-hidden', 'true');
    root.setAttribute('class', 'ico');
    root.style.strokeWidth = String(strokeWidth(size));
    const p = document.createElementNS(SVG_NS, 'path');
    p.setAttribute('d', path(kindOf(type)));
    root.appendChild(p);
    return root;
  }

  const api = { FALLBACK, PARALLEL, hasIcon, kindOf, path, kinds, strokeWidth, svg };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepIcons = api;
})(typeof window !== 'undefined' ? window : globalThis);
