/*
 * Factory presets: hep.strip, hep.bus (the LIVE console's channel and bus).
 * A starting point for a source, as on a mixing desk: high-pass, gate,
 * compressor and EQ only. Trim, fader, pan, mute, routing and sends are never
 * part of a preset (preset-model.js), so picking one does not move the mix.
 * Each preset lists only what differs from the block's defaults.
 * Names: ui/locales/<lang>/presets-console.js.
 */
(function (root) {
  'use strict';
  const P = (root.HepFactoryPresets = root.HepFactoryPresets || {});

  P['hep.strip'] = [
    { id: 'lead-vocal', desk: true, params: { hpf: 100, comp: true, comp_thr: -20, comp_ratio: 3, comp_att: 5, comp_rel: 120, comp_makeup: 3,
      eq_lmid_gain: -2.5, eq_lmid_freq: 300, eq_lmid_q: 1.2, eq_hmid_gain: 3, eq_hmid_freq: 3200, eq_high_gain: 2, eq_high_freq: 10000 } },
    { id: 'bright-vocal', desk: true, params: { hpf: 120, comp: true, comp_thr: -20, comp_ratio: 3, comp_att: 5, comp_rel: 100, comp_makeup: 3,
      eq_lmid_gain: -2, eq_lmid_freq: 400, eq_hmid_gain: 2.5, eq_hmid_freq: 4000, eq_hmid_q: 1.2, eq_high_gain: 3, eq_high_freq: 12000 } },
    { id: 'backing-vocal', desk: true, params: { hpf: 150, comp: true, comp_thr: -22, comp_ratio: 4, comp_att: 5, comp_rel: 120, comp_makeup: 3,
      eq_lmid_gain: -3, eq_lmid_freq: 350, eq_hmid_gain: 1.5, eq_hmid_freq: 3000 } },
    { id: 'speech', desk: true, params: { hpf: 120, gate: true, gate_thr: -55, gate_range: 15, gate_rel: 250, comp: true, comp_thr: -24, comp_ratio: 4,
      comp_att: 3, comp_rel: 100, comp_makeup: 5, eq_lmid_gain: -3, eq_lmid_freq: 250, eq_hmid_gain: 3, eq_hmid_freq: 3000 } },
    { id: 'kick', desk: true, params: { hpf: 30, gate: true, gate_thr: -40, gate_range: 40, gate_att: 0.5, gate_rel: 120, comp: true, comp_thr: -18,
      comp_ratio: 4, comp_att: 15, comp_rel: 80, comp_makeup: 2, eq_low_gain: 4, eq_low_freq: 60, eq_lmid_gain: -6, eq_lmid_freq: 350, eq_lmid_q: 1.5,
      eq_hmid_gain: 4, eq_hmid_freq: 4000, eq_hmid_q: 1.5 } },
    { id: 'snare', desk: true, params: { hpf: 80, gate: true, gate_thr: -35, gate_range: 30, gate_att: 0.3, gate_rel: 150, comp: true, comp_thr: -20,
      comp_ratio: 4, comp_att: 8, comp_rel: 100, comp_makeup: 3, eq_low_gain: 2, eq_low_freq: 200, eq_lmid_gain: -3, eq_lmid_freq: 500,
      eq_hmid_gain: 3, eq_hmid_freq: 5000, eq_high_gain: 2, eq_high_freq: 10000 } },
    { id: 'toms', desk: true, params: { hpf: 60, gate: true, gate_thr: -38, gate_range: 40, gate_att: 0.5, gate_rel: 250, eq_low_gain: 3,
      eq_low_freq: 100, eq_lmid_gain: -4, eq_lmid_freq: 400, eq_hmid_gain: 3, eq_hmid_freq: 4000 } },
    { id: 'overheads', desk: true, params: { hpf: 150, eq_lmid_gain: -2, eq_lmid_freq: 400, eq_high_gain: 3, eq_high_freq: 12000 } },
    { id: 'bass-di', desk: true, params: { hpf: 35, comp: true, comp_thr: -24, comp_ratio: 4, comp_att: 15, comp_rel: 200, comp_makeup: 4,
      eq_low_gain: 3, eq_low_freq: 80, eq_lmid_gain: -3, eq_lmid_freq: 250, eq_hmid_gain: 2, eq_hmid_freq: 1200 } },
    { id: 'guitar-amp', desk: true, params: { hpf: 90, eq_lmid_gain: -2, eq_lmid_freq: 300, eq_hmid_gain: 2, eq_hmid_freq: 2500,
      eq_high_gain: -2, eq_high_freq: 10000 } },
    { id: 'acoustic-guitar', desk: true, params: { hpf: 90, comp: true, comp_thr: -22, comp_ratio: 3, comp_att: 10, comp_rel: 150, comp_makeup: 3,
      eq_lmid_gain: -4, eq_lmid_freq: 220, eq_lmid_q: 1.4, eq_hmid_gain: 2, eq_hmid_freq: 3500, eq_high_gain: 3, eq_high_freq: 12000 } },
    { id: 'keys', desk: true, params: { hpf: 50, comp: true, comp_thr: -18, comp_ratio: 2, comp_att: 20, comp_rel: 200, comp_makeup: 1,
      eq_lmid_gain: -2, eq_lmid_freq: 350, eq_high_gain: 1.5, eq_high_freq: 10000 } },
    { id: 'playback', desk: true, params: { hpf: 25, eq: false } },
  ];

  P['hep.bus'] = [
    { id: 'drum-bus', desk: true, params: { comp: true, comp_thr: -16, comp_ratio: 4, comp_att: 10, comp_rel: 120, comp_makeup: 2,
      eq_low_gain: 1, eq_low_freq: 80, eq_hmid_gain: 1, eq_hmid_freq: 4000 } },
    { id: 'vocal-bus', desk: true, params: { comp: true, comp_thr: -14, comp_ratio: 2, comp_att: 20, comp_rel: 200, comp_makeup: 1.5,
      eq_lmid_gain: -1.5, eq_lmid_freq: 300, eq_high_gain: 1.5, eq_high_freq: 10000 } },
    { id: 'mix-glue', desk: true, params: { comp: true, comp_thr: -12, comp_ratio: 2, comp_att: 30, comp_rel: 300, comp_makeup: 1 } },
    { id: 'wedge', desk: true, params: { eq_low_gain: -4, eq_low_freq: 150, eq_lmid_gain: -3, eq_lmid_freq: 250, eq_hmid_gain: -2,
      eq_hmid_freq: 2500, eq_hmid_q: 2 } },
    { id: 'in-ear', desk: true, params: { comp: true, comp_thr: -12, comp_ratio: 3, comp_att: 5, comp_rel: 100, comp_makeup: 1,
      eq_low_gain: 1, eq_high_gain: 1, eq_high_freq: 10000 } },
  ];

  if (typeof module !== 'undefined' && module.exports) module.exports = P;
})(typeof window !== 'undefined' ? window : globalThis);
