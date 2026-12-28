/*
 * Factory rigs for the four-cable method (format: ui/editor/js/rig-model.js):
 * the real amp stays in the chain, wired as in docs/specification.md §4:
 * guitar → Hi-Z 1 (input 1) → drives and dynamics → FX Send 1 L (output 3)
 * → amp input; amp FX send → FX Return 1 L (input 3) → modulation, delay,
 * reverb → Main L (output 1) → amp FX return (or Main L/R into a stereo power
 * amp). The same port numbers on a 4×4 interface. No amp or cab simulation:
 * the amp does that. Names: ui/locales/<lang>/rigs.js.
 */
(function (root) {
  'use strict';

  const block = (t) => (preset, p) => (preset ? { t, preset, p } : { t, p });
  const [comp, drive, gate, wah, chorus, trem, delay, verb] = ['comp', 'drive', 'gate', 'wah', 'chorus', 'tremolo', 'delay', 'reverb'].map(block);
  const [HIZ_1, FX_RETURN_1L] = [0, 2]; // inputs
  const [MAIN_L, MAIN_R, FX_SEND_1L] = [0, 1, 2]; // outputs
  /** Guitar → amp input, then amp send → amp return (Main L, or Main L/R when stereo). */
  const fourCable = (front, loop, stereo) => [{ in: HIZ_1, out: FX_SEND_1L, chain: front },
    { in: FX_RETURN_1L, out: stereo ? [MAIN_L, MAIN_R] : MAIN_L, chain: loop }];

  const rigs = [
    { id: 'four-cable-essentials', cat: 'four-cable', paths: fourCable([comp('light-leveler'), drive('transparent-od')],
      [delay('analog-warm'), verb('small-room')]) },
    { id: 'four-cable-boost-lead', cat: 'four-cable', paths: fourCable([drive('clean-boost'), drive('blues-od')],
      [delay('dotted-eighth'), verb('concert-hall')]) },
    { id: 'four-cable-tight-modern', cat: 'four-cable', paths: fourCable([gate('high-gain-tight'), drive('metal-tightener')],
      [delay('tape-echo'), verb('bright-plate')]) },
    { id: 'four-cable-wah-fuzz', cat: 'four-cable', paths: fourCable([wah('classic-wah'), drive('vintage-fuzz')],
      [trem('vintage-amp'), verb('amp-spring')]) },
    { id: 'four-cable-ambient', cat: 'four-cable', paths: fourCable([comp('clean-sparkle'), drive('transparent-od')],
      [chorus('dimension-1'), delay('dotted-eighth'), verb('ambient-pad')]) },
    { id: 'four-cable-stereo-return', cat: 'four-cable', paths: fourCable([comp('light-leveler'), drive('transparent-od')],
      [chorus('stereo-wide'), delay('ping-pong'), verb('concert-hall')], true) },
  ];

  if (typeof module !== 'undefined' && module.exports) module.exports = rigs;
  else root.HepFactoryRigs = (root.HepFactoryRigs || []).concat(rigs);
})(typeof window !== 'undefined' ? window : globalThis);
