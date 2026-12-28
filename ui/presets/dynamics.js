/*
 * Factory presets: hep.autotune, hep.comp, hep.gate, hep.limiter, hep.pitch, hep.tremolo.
 * Each preset lists only what differs from the block's defaults; enums by
 * the engine's English label, bools true/false.
 * Names: ui/locales/<lang>/presets-dynamics.js.
 */
(function (root) {
  'use strict';
  const P = (root.HepFactoryPresets = root.HepFactoryPresets || {});

  P['hep.comp'] = [
    { id: 'light-leveler', params: { model: 'Studio VCA', threshold: -18, ratio: 2, attack: 15, release: 200, knee: 12, makeup: 2, mix: 100, sc_hpf: 20, release_mode: 'Auto', detector: 'RMS' } },
    { id: 'clean-sparkle', params: { model: 'Opto', threshold: -24, ratio: 3, attack: 20, release: 300, knee: 12, makeup: 4, mix: 100, sc_hpf: 80, release_mode: 'Manual', detector: 'RMS' } },
    { id: 'country-squash', params: { model: 'FET', threshold: -32, ratio: 8, attack: 1, release: 90, knee: 3, makeup: 11, mix: 100, sc_hpf: 20, release_mode: 'Manual', detector: 'Peak' } },
    { id: 'funk-squash', params: { model: 'Studio VCA', threshold: -30, ratio: 6, attack: 3, release: 70, knee: 4, makeup: 8, mix: 100, sc_hpf: 100, release_mode: 'Manual', detector: 'Peak' } },
    { id: 'jangle-pop', params: { model: 'Opto', threshold: -30, ratio: 5, attack: 10, release: 400, knee: 9, makeup: 7, mix: 100, sc_hpf: 120, release_mode: 'Manual', detector: 'RMS' } },
    { id: 'lead-sustain', params: { model: 'Sustainer', threshold: -36, ratio: 8, attack: 5, release: 600, knee: 8, makeup: 14, mix: 100, sc_hpf: 20, release_mode: 'Manual', detector: 'RMS' } },
    { id: 'endless-sustain', params: { model: 'Sustainer', threshold: -42, ratio: 12, attack: 0.5, release: 1200, knee: 10, makeup: 15, mix: 100, sc_hpf: 20, release_mode: 'Manual', detector: 'RMS' } },
    { id: 'blues-touch', params: { model: 'Opto', threshold: -20, ratio: 2.5, attack: 25, release: 250, knee: 12, makeup: 3, mix: 100, sc_hpf: 20, release_mode: 'Auto', detector: 'RMS' } },
    { id: 'chord-glue', params: { model: 'Bus', threshold: -20, ratio: 2, attack: 30, release: 300, knee: 10, makeup: 2.5, mix: 100, sc_hpf: 90, release_mode: 'Auto', detector: 'RMS' } },
    { id: 'parallel-punch', params: { model: 'FET', threshold: -40, ratio: 12, attack: 0.5, release: 60, knee: 2, makeup: 12, mix: 40, sc_hpf: 20, release_mode: 'Manual', detector: 'Peak' } },
    { id: 'parallel-smooth', params: { model: 'Opto', threshold: -36, ratio: 8, attack: 15, release: 500, knee: 12, makeup: 10, mix: 50, sc_hpf: 20, release_mode: 'Manual', detector: 'RMS' } },
    { id: 'transient-snap', params: { model: 'Studio VCA', threshold: -26, ratio: 4, attack: 40, release: 80, knee: 4, makeup: 5, mix: 100, sc_hpf: 20, release_mode: 'Manual', detector: 'Peak' } },
    { id: 'pre-drive-tight', params: { model: 'FET', threshold: -24, ratio: 4, attack: 2, release: 120, knee: 6, makeup: 6, mix: 100, sc_hpf: 150, release_mode: 'Manual', detector: 'Peak' } },
    { id: 'ambient-swell', params: { model: 'Opto', threshold: -42, ratio: 6, attack: 30, release: 1500, knee: 18, makeup: 11, mix: 100, sc_hpf: 20, release_mode: 'Manual', detector: 'RMS' } },
    { id: 'acoustic-polish', params: { model: 'Studio VCA', threshold: -22, ratio: 2.5, attack: 12, release: 150, knee: 10, makeup: 3, mix: 100, sc_hpf: 100, release_mode: 'Auto', detector: 'RMS' } },
    { id: 'peak-tamer', params: { model: 'Studio VCA', threshold: -10, ratio: 20, attack: 0.1, release: 50, knee: 0, makeup: 0, mix: 100, sc_hpf: 20, release_mode: 'Manual', detector: 'Peak' } },
    { id: 'bass-fingerstyle', params: { model: 'Opto', threshold: -24, ratio: 4, attack: 20, release: 250, knee: 10, makeup: 5, mix: 100, sc_hpf: 20, release_mode: 'Manual', detector: 'RMS' } },
    { id: 'bass-slap', params: { model: 'FET', threshold: -28, ratio: 8, attack: 0.5, release: 80, knee: 3, makeup: 9, mix: 100, sc_hpf: 20, release_mode: 'Manual', detector: 'Peak' } },
    { id: 'bass-pick', params: { model: 'Studio VCA', threshold: -26, ratio: 5, attack: 4, release: 120, knee: 6, makeup: 6, mix: 100, sc_hpf: 40, release_mode: 'Manual', detector: 'Peak' } },
    { id: 'bass-even', params: { model: 'Bus', threshold: -22, ratio: 3, attack: 25, release: 350, knee: 12, makeup: 4, mix: 100, sc_hpf: 20, release_mode: 'Auto', detector: 'RMS' } },
    { id: 'bass-parallel', params: { model: 'FET', threshold: -38, ratio: 10, attack: 1, release: 100, knee: 4, makeup: 10, mix: 45, sc_hpf: 20, release_mode: 'Manual', detector: 'Peak' } },
    { id: 'vocal-smooth', desk: true, params: { model: 'Opto', threshold: -22, ratio: 3, attack: 10, release: 200, knee: 10, makeup: 4, sc_hpf: 100 } },
    { id: 'vocal-rock', desk: true, params: { model: 'FET', threshold: -26, ratio: 6, attack: 2, release: 80, knee: 4, makeup: 7, sc_hpf: 80, detector: 'Peak' } },
    { id: 'speech-leveler', desk: true, params: { model: 'Studio VCA', threshold: -26, ratio: 4, attack: 5, release: 150, knee: 8, makeup: 6, sc_hpf: 120, release_mode: 'Auto' } },
    { id: 'kick-punch', desk: true, params: { model: 'Studio VCA', threshold: -18, ratio: 4, attack: 15, release: 80, knee: 4, makeup: 3, sc_hpf: 20, detector: 'Peak' } },
    { id: 'snare-crack', desk: true, params: { model: 'FET', threshold: -20, ratio: 5, attack: 8, release: 100, knee: 3, makeup: 4, detector: 'Peak' } },
    { id: 'di-bass', desk: true, params: { model: 'Opto', threshold: -24, ratio: 4, attack: 15, release: 200, knee: 10, makeup: 4 } },
    { id: 'drum-bus-glue', desk: true, params: { model: 'Bus', threshold: -16, ratio: 4, attack: 10, release: 120, knee: 6, makeup: 2, sc_hpf: 60, release_mode: 'Auto' } },
    { id: 'mix-bus-glue', desk: true, params: { model: 'Bus', threshold: -12, ratio: 2, attack: 30, release: 300, knee: 10, makeup: 1, sc_hpf: 80, release_mode: 'Auto' } },
  ];

  P['hep.gate'] = [
    { id: 'single-coil-hum', params: { threshold: -66, range: -24, attack: 1, hold: 40, release: 200, hysteresis: 6 } },
    { id: 'clean-transparent', params: { threshold: -72, range: -18, attack: 2, hold: 60, release: 400, hysteresis: 8 } },
    { id: 'crunch-tidy', params: { threshold: -56, range: -40, attack: 0.5, hold: 30, release: 120, hysteresis: 6 } },
    { id: 'high-gain-tight', params: { threshold: -48, range: -60, attack: 0.2, hold: 10, release: 60, hysteresis: 6 } },
    { id: 'metal-stutter', params: { threshold: -42, range: -80, attack: 0.05, hold: 0, release: 15, hysteresis: 4 } },
    { id: 'djent-chug', params: { threshold: -45, range: -90, attack: 0.1, hold: 5, release: 30, hysteresis: 5 } },
    { id: 'lead-natural', params: { threshold: -58, range: -36, attack: 0.5, hold: 80, release: 350, hysteresis: 10 } },
    { id: 'ambient-gentle', params: { threshold: -70, range: -15, attack: 5, hold: 150, release: 1200, hysteresis: 10 } },
    { id: 'fuzz-sputter', params: { threshold: -38, range: -70, attack: 0.1, hold: 0, release: 25, hysteresis: 2 } },
    { id: 'bass-tight', params: { threshold: -55, range: -50, attack: 1, hold: 50, release: 150, hysteresis: 6 } },
    { id: 'bass-gentle', params: { threshold: -64, range: -20, attack: 3, hold: 100, release: 500, hysteresis: 8 } },
    { id: 'kick', desk: true, params: { threshold: -40, range: -40, attack: 0.3, hold: 30, release: 120, hysteresis: 6 } },
    { id: 'snare', desk: true, params: { threshold: -35, range: -30, attack: 0.2, hold: 40, release: 150, hysteresis: 6 } },
    { id: 'toms', desk: true, params: { threshold: -38, range: -40, attack: 0.5, hold: 60, release: 300, hysteresis: 8 } },
    { id: 'vocal-bleed', desk: true, params: { threshold: -55, range: -15, attack: 2, hold: 80, release: 300, hysteresis: 8 } },
  ];

  P['hep.limiter'] = [
    { id: 'safety-ceiling', params: { ceiling: -0.3, input: 0, release: 100, link: 100 } },
    { id: 'transparent-catch', params: { ceiling: -1, input: 2, release: 150, link: 100 } },
    { id: 'loud-solid', params: { ceiling: -3, input: 7, release: 60, link: 100 } },
    { id: 'brickwall-squash', params: { ceiling: -8, input: 12, release: 30, link: 100 } },
    { id: 'pumping-crush', params: { ceiling: -10, input: 15, release: 200, link: 100 } },
    { id: 'bass-peak-control', params: { ceiling: -2, input: 4, release: 120, link: 100 } },
    { id: 'headroom-6db', params: { ceiling: -6, input: 0, release: 80, link: 100 } },
    { id: 'wide-stereo', params: { ceiling: -1, input: 6, release: 80, link: 40 } },
    { id: 'fast-recovery', params: { ceiling: -5, input: 9, release: 10, link: 100 } },
    { id: 'main-safety', desk: true, params: { ceiling: -1, release: 80 } },
    { id: 'in-ear-protect', desk: true, params: { ceiling: -6, release: 30 } },
    { id: 'bus-peaks', desk: true, params: { ceiling: -3, release: 60, link: 80 } },
  ];

  // Key, scale and A4 belong to the song: the presets choose only the style.
  const TUNE_KEEP = ['key', 'scale', 'reference'];
  P['hep.autotune'] = [
    { id: 'natural', keep: TUNE_KEEP, params: { speed: 80, amount: 90, mix: 100 } },
    { id: 'pop', keep: TUNE_KEEP, params: { speed: 40, amount: 100, mix: 100 } },
    { id: 'robot', keep: TUNE_KEEP, params: { speed: 0, amount: 100, mix: 100 } },
    { id: 'gentle', keep: TUNE_KEEP, params: { speed: 250, amount: 50, mix: 100 } },
    { id: 'doubler', keep: TUNE_KEEP, params: { speed: 30, amount: 100, mix: 50 } },
  ];

  P['hep.pitch'] = [
    { id: 'octave-up', params: { interval: 12, detune: 0, mix: 50, level: 0, window: 40 } },
    { id: 'octave-down', params: { interval: -12, detune: 0, mix: 55, level: 0, window: 45 } },
    { id: 'bass-octaver', params: { interval: -12, detune: 0, mix: 65, level: 1, window: 70 } },
    { id: 'two-octaves-down', params: { interval: -24, detune: 0, mix: 45, level: 1, window: 80 } },
    { id: 'two-octaves-up', params: { interval: 24, detune: 0, mix: 30, level: -1, window: 30 } },
    { id: 'fifth-up', params: { interval: 7, detune: 0, mix: 40, level: 0, window: 45 } },
    { id: 'fourth-up', params: { interval: 5, detune: 0, mix: 40, level: 0, window: 45 } },
    { id: 'fourth-down', params: { interval: -5, detune: 0, mix: 40, level: 0, window: 50 } },
    { id: 'fifth-down', params: { interval: -7, detune: 0, mix: 45, level: 0, window: 55 } },
    { id: 'major-third', params: { interval: 4, detune: 0, mix: 40, level: 0, window: 45 } },
    { id: 'minor-third', params: { interval: 3, detune: 0, mix: 40, level: 0, window: 45 } },
    { id: 'major-sixth', params: { interval: 9, detune: 0, mix: 35, level: 0, window: 40 } },
    { id: 'power-chord', params: { interval: -5, detune: 0, mix: 50, level: 0, window: 60 } },
    { id: 'twelve-string', params: { interval: 12, detune: 6, mix: 35, level: -1, window: 30 } },
    { id: 'detune-double', params: { interval: 0, detune: 10, mix: 50, level: -1, window: 35 } },
    { id: 'wide-detune', params: { interval: 0, detune: -22, mix: 45, level: -1, window: 60 } },
    { id: 'micro-shift', params: { interval: 0, detune: 5, mix: 30, level: 0, window: 25 } },
    { id: 'whammy-up', params: { interval: 12, detune: 0, mix: 100, level: -1, window: 35 } },
    { id: 'whammy-down', params: { interval: -12, detune: 0, mix: 100, level: 0, window: 55 } },
    { id: 'drop-tune', params: { interval: -2, detune: 0, mix: 100, level: 0, window: 50 } },
    { id: 'half-step-down', params: { interval: -1, detune: 0, mix: 100, level: 0, window: 40 } },
  ];

  P['hep.tremolo'] = [
    { id: 'vintage-amp', params: { model: 'Bias', rate: 4.5, depth: 55, shape: 'Sine', stereo: 0, level: 0, sync: false } },
    { id: 'blackface-trem', params: { model: 'Optical', rate: 6, depth: 70, shape: 'Triangle', stereo: 0, level: 2, sync: false } },
    { id: 'surf-trem', params: { model: 'Optical', rate: 7.5, depth: 85, shape: 'Sine', stereo: 0, level: 3, sync: false } },
    { id: 'brownface-harmonic', params: { model: 'Harmonic', rate: 4, depth: 75, shape: 'Sine', stereo: 0, level: 1, sync: false } },
    { id: 'harmonic-shimmer', params: { model: 'Harmonic', rate: 8, depth: 50, shape: 'Triangle', stereo: 0, level: 1, sync: false } },
    { id: 'slow-pulse', params: { model: 'Optical', rate: 1.2, depth: 60, shape: 'Sine', stereo: 0, level: 0, sync: false } },
    { id: 'subtle-shimmer', params: { model: 'Bias', rate: 5.5, depth: 25, shape: 'Sine', stereo: 0, level: 0, sync: false } },
    { id: 'swamp-throb', params: { model: 'Bias', rate: 3, depth: 90, shape: 'Triangle', stereo: 0, level: 1, sync: false } },
    { id: 'square-chop', params: { model: 'Bias', rate: 6, depth: 100, shape: 'Square', stereo: 0, level: 2, sync: false } },
    { id: 'helicopter', params: { model: 'Bias', rate: 14, depth: 100, shape: 'Square', stereo: 0, level: 2, sync: false } },
    { id: 'stutter-16th', params: { model: 'Bias', depth: 100, shape: 'Square', stereo: 0, level: 2, sync: true, division: '1/16' } },
    { id: 'sync-quarter', params: { model: 'Optical', depth: 70, shape: 'Sine', stereo: 0, level: 0, sync: true, division: '1/4' } },
    { id: 'sync-eighth', params: { model: 'Bias', depth: 75, shape: 'Triangle', stereo: 0, level: 0, sync: true, division: '1/8' } },
    { id: 'sync-triplet', params: { model: 'Bias', depth: 80, shape: 'Sine', stereo: 0, level: 0, sync: true, division: '1/8T' } },
    { id: 'dotted-eighth', params: { model: 'Optical', depth: 75, shape: 'Triangle', stereo: 0, level: 0, sync: true, division: '1/8.' } },
    { id: 'random-steps', params: { model: 'Bias', rate: 6, depth: 70, shape: 'S&H', stereo: 0, level: 1, sync: false } },
    { id: 'stereo-pan', params: { model: 'Bias', rate: 2.5, depth: 80, shape: 'Sine', stereo: 180, level: 0, sync: false } },
    { id: 'slow-autopan', params: { model: 'Optical', rate: 0.4, depth: 70, shape: 'Sine', stereo: 180, level: 0, sync: false } },
    { id: 'ping-pong-chop', params: { model: 'Bias', depth: 100, shape: 'Square', stereo: 180, level: 2, sync: true, division: '1/8' } },
    { id: 'stereo-swirl', params: { model: 'Harmonic', rate: 3.5, depth: 65, shape: 'Sine', stereo: 90, level: 1, sync: false } },
  ];

  if (typeof module !== 'undefined' && module.exports) module.exports = P;
})(typeof window !== 'undefined' ? window : globalThis);
