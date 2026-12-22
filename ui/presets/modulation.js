/*
 * Factory presets: hep.chorus, hep.flanger, hep.phaser, hep.rotary. Each preset
 * lists only what differs from the block's defaults; enums by the engine's
 * English label, bools true/false.
 * Names: ui/locales/<lang>/presets-modulation.js.
 */
(function (root) {
  'use strict';
  const P = (root.HepFactoryPresets = root.HepFactoryPresets || {});

  P['hep.chorus'] = [
    { id: 'subtle-double', params: { model: 'Classic', rate: 0.4, depth: 20, delay: 12, spread: 90, feedback: 0, tone: 8000, mix: 30 } },
    { id: 'dimension-1', params: { model: 'Dimension', rate: 0.25, depth: 30, delay: 8, spread: 100, feedback: 0, tone: 9000, mix: 40 } },
    { id: 'dimension-4', params: { model: 'Dimension', rate: 0.6, depth: 50, delay: 7, spread: 100, feedback: 0, tone: 8000, mix: 50 } },
    { id: 'eighties-clean', params: { model: 'Classic', rate: 0.9, depth: 55, delay: 7, spread: 100, feedback: 0, tone: 9000, mix: 45 } },
    { id: 'warm-ce', params: { model: 'Classic', rate: 0.7, depth: 50, delay: 6, spread: 30, feedback: 0, tone: 3500, mix: 50 } },
    { id: 'jangle-12', params: { model: 'Tri', rate: 1.2, depth: 25, delay: 5, spread: 100, feedback: 0, tone: 12000, mix: 40 } },
    { id: 'tri-chorus', params: { model: 'Tri', rate: 0.6, depth: 55, delay: 9, spread: 100, feedback: 0, tone: 7000, mix: 45 } },
    { id: 'stereo-wide', params: { model: 'Classic', rate: 0.5, depth: 40, delay: 10, spread: 100, feedback: 0, tone: 7000, mix: 50 } },
    { id: 'lush-ensemble', params: { model: 'Tri', rate: 0.35, depth: 70, delay: 14, spread: 100, feedback: 0, tone: 6000, mix: 50 } },
    { id: 'grunge-clone', params: { model: 'Classic', rate: 1.6, depth: 80, delay: 6, spread: 40, feedback: 0, tone: 7000, mix: 50 } },
    { id: 'fast-swirl', params: { model: 'Classic', rate: 4, depth: 30, delay: 5, spread: 100, feedback: 0, tone: 8000, mix: 45 } },
    { id: 'metallic-chorus', params: { model: 'Classic', rate: 0.4, depth: 50, delay: 3, spread: 70, feedback: 50, tone: 7000, mix: 45 } },
    { id: 'ambient-pad', params: { model: 'Tri', rate: 0.15, depth: 90, delay: 18, spread: 100, feedback: 25, tone: 5000, mix: 55 } },
    { id: 'bass-chorus', params: { model: 'Classic', rate: 0.6, depth: 40, delay: 8, spread: 60, feedback: 0, tone: 4000, mix: 30 } },
    { id: 'fretless-shimmer', params: { model: 'Tri', rate: 0.3, depth: 35, delay: 11, spread: 70, feedback: 0, tone: 3000, mix: 40 } },
    { id: 'vibrato', params: { model: 'Vibrato', rate: 5.5, depth: 35, delay: 4, tone: 10000, mix: 100, shape: 'Sine' } },
    { id: 'slow-vibrato', params: { model: 'Vibrato', rate: 2.5, depth: 55, delay: 6, tone: 9000, mix: 100, shape: 'Sine' } },
    { id: 'seasick', params: { model: 'Vibrato', rate: 0.9, depth: 100, delay: 18, tone: 6000, mix: 85, shape: 'Triangle' } },
    { id: 'lofi-warble', params: { model: 'Vibrato', rate: 0.6, depth: 45, delay: 15, tone: 2500, mix: 100, shape: 'Triangle' } },
    { id: 'sync-quarter', params: { model: 'Classic', sync: true, division: '1/4', depth: 50, delay: 8, spread: 100, mix: 45, shape: 'Sine' } },
    { id: 'sync-eighth-throb', params: { model: 'Tri', sync: true, division: '1/8', depth: 45, delay: 6, spread: 100, mix: 45, shape: 'Triangle' } },
  ];

  P['hep.flanger'] = [
    { id: 'subtle-thicken', params: { model: 'Classic', rate: 0.15, depth: 30, manual: 3.5, feedback: 20, mix: 30, stereo: 90, wet_hpf: 20 } },
    { id: 'lead-shimmer', params: { model: 'Classic', rate: 0.5, depth: 40, manual: 2.5, feedback: 30, mix: 35, stereo: 120, wet_hpf: 400 } },
    { id: 'classic-sweep', params: { model: 'Classic', rate: 0.25, depth: 75, manual: 2, feedback: 50, mix: 50, stereo: 90, wet_hpf: 20 } },
    { id: 'eruption', params: { model: 'Classic', rate: 0.08, depth: 85, manual: 2.5, feedback: 65, mix: 50, stereo: 0, wet_hpf: 20 } },
    { id: 'unchained', params: { model: 'Classic', rate: 0.15, depth: 100, manual: 0.6, feedback: 75, mix: 50, stereo: 0, wet_hpf: 20 } },
    { id: 'jet-plane', params: { model: 'Classic', rate: 0.12, depth: 95, manual: 1.2, feedback: 80, mix: 50, stereo: 180, wet_hpf: 20 } },
    { id: 'tape-flange', params: { model: 'Through-zero', rate: 0.1, depth: 100, manual: 1.5, feedback: 0, mix: 50, stereo: 0, wet_hpf: 20 } },
    { id: 'tz-jet', params: { model: 'Through-zero', rate: 0.2, depth: 90, manual: 2, feedback: 50, mix: 50, stereo: 90, wet_hpf: 20 } },
    { id: 'tz-hollow', params: { model: 'Through-zero', rate: 0.15, depth: 90, manual: 1.8, feedback: -50, mix: 50, stereo: 90, wet_hpf: 20 } },
    { id: 'negative-hollow', params: { model: 'Classic', rate: 0.25, depth: 70, manual: 2, feedback: -70, mix: 50, stereo: 90, wet_hpf: 20 } },
    { id: 'negative-jet', params: { model: 'Classic', rate: 0.1, depth: 95, manual: 1, feedback: -85, mix: 50, stereo: 120, wet_hpf: 20 } },
    { id: 'metallic-short', params: { model: 'Classic', rate: 0.5, depth: 30, manual: 0.3, feedback: 85, mix: 50, stereo: 90, wet_hpf: 20 } },
    { id: 'static-comb', params: { model: 'Classic', rate: 0.02, depth: 5, manual: 0.5, feedback: 90, mix: 50, stereo: 0, wet_hpf: 20 } },
    { id: 'fast-wobble', params: { model: 'Classic', rate: 2.5, depth: 50, manual: 1.5, feedback: 40, mix: 50, stereo: 90, wet_hpf: 20 } },
    { id: 'chorus-flange', params: { model: 'Classic', rate: 0.6, depth: 50, manual: 4.5, feedback: 15, mix: 45, stereo: 120, wet_hpf: 20 } },
    { id: 'stereo-swirl', params: { model: 'Classic', rate: 0.4, depth: 80, manual: 1.8, feedback: 60, mix: 50, stereo: 180, wet_hpf: 20 } },
    { id: 'bass-flange', params: { model: 'Classic', rate: 0.2, depth: 70, manual: 2, feedback: 50, mix: 50, stereo: 60, wet_hpf: 250 } },
    { id: 'bass-jet', params: { model: 'Classic', rate: 0.1, depth: 90, manual: 1.3, feedback: 75, mix: 50, stereo: 60, wet_hpf: 180 } },
    { id: 'sync-half', params: { model: 'Classic', sync: true, division: '1/2', depth: 75, manual: 1.8, feedback: 60, mix: 50, stereo: 90 } },
    { id: 'sync-bar-tz', params: { model: 'Through-zero', sync: true, division: '1/1', depth: 95, manual: 1.8, feedback: 30, mix: 50, stereo: 90 } },
    { id: 'sync-eighth-pulse', params: { model: 'Classic', sync: true, division: '1/8', depth: 50, manual: 1.2, feedback: 45, mix: 50, stereo: 180 } },
  ];

  P['hep.phaser'] = [
    { id: 'subtle-movement', params: { model: 'Classic', stages: '4', rate: 0.3, depth: 40, centre: 900, feedback: 15, mix: 30, stereo: 90, shape: 'Sine' } },
    { id: 'script-90', params: { model: 'Classic', stages: '4', rate: 0.6, depth: 100, centre: 600, feedback: 0, mix: 50, stereo: 0, shape: 'Sine' } },
    { id: 'slow-script', params: { model: 'Classic', stages: '4', rate: 0.25, depth: 100, centre: 500, feedback: 0, mix: 50, stereo: 0, shape: 'Sine' } },
    { id: 'block-90', params: { model: 'Classic', stages: '4', rate: 0.6, depth: 100, centre: 700, feedback: 45, mix: 50, stereo: 0, shape: 'Sine' } },
    { id: 'small-stone-color', params: { model: 'Classic', stages: '4', rate: 0.5, depth: 90, centre: 800, feedback: 70, mix: 50, stereo: 0, shape: 'Triangle' } },
    { id: 'funk-fast', params: { model: 'Classic', stages: '4', rate: 3.5, depth: 70, centre: 900, feedback: 40, mix: 50, stereo: 90, shape: 'Sine' } },
    { id: 'log-swoosh', params: { model: 'Classic', stages: '6', rate: 0.4, depth: 85, centre: 700, feedback: 55, mix: 50, stereo: 90, shape: 'Log' } },
    { id: 'stereo-swirl', params: { model: 'Classic', stages: '6', rate: 0.8, depth: 80, centre: 800, feedback: 40, mix: 50, stereo: 180, shape: 'Sine' } },
    { id: 'resonant-jet', params: { model: 'Classic', stages: '6', rate: 0.2, depth: 100, centre: 1200, feedback: 85, mix: 50, stereo: 90, shape: 'Sine' } },
    { id: 'deep-8', params: { model: 'Classic', stages: '8', rate: 0.3, depth: 90, centre: 800, feedback: 60, mix: 50, stereo: 90, shape: 'Sine' } },
    { id: 'ambient-slow', params: { model: 'Classic', stages: '8', rate: 0.07, depth: 80, centre: 700, feedback: 50, mix: 45, stereo: 180, shape: 'Triangle' } },
    { id: 'twelve-stage-sweep', params: { model: 'Classic', stages: '12', rate: 0.15, depth: 100, centre: 1000, feedback: 70, mix: 50, stereo: 180, shape: 'Sine' } },
    { id: 'bi-phase', params: { model: 'Classic', stages: '12', rate: 1, depth: 85, centre: 900, feedback: 60, mix: 50, stereo: 180, shape: 'Triangle' } },
    { id: 'vibe-chorus', params: { model: 'Vibe', rate: 1.2, depth: 85, centre: 700, mix: 50, stereo: 90 } },
    { id: 'vibe-slow', params: { model: 'Vibe', rate: 0.6, depth: 100, centre: 500, mix: 50, stereo: 60 } },
    { id: 'vibe-vibrato', params: { model: 'Vibe', rate: 4.5, depth: 70, centre: 800, mix: 100, stereo: 90 } },
    { id: 'bass-phaser', params: { model: 'Classic', stages: '4', rate: 0.4, depth: 70, centre: 300, feedback: 35, mix: 40, stereo: 60, shape: 'Sine' } },
    { id: 'bass-funk', params: { model: 'Classic', stages: '6', rate: 1.8, depth: 75, centre: 400, feedback: 50, mix: 50, stereo: 60, shape: 'Triangle' } },
    { id: 'sync-quarter', params: { model: 'Classic', stages: '6', sync: true, division: '1/4', depth: 85, centre: 700, feedback: 45, mix: 50, stereo: 90, shape: 'Sine' } },
    { id: 'sync-eighth', params: { model: 'Classic', stages: '4', sync: true, division: '1/8', depth: 80, centre: 800, feedback: 30, mix: 50, stereo: 90, shape: 'Triangle' } },
    { id: 'sync-bar', params: { model: 'Classic', stages: '12', sync: true, division: '1/1', depth: 100, centre: 900, feedback: 55, mix: 50, stereo: 180, shape: 'Sine' } },
  ];

  P['hep.rotary'] = [
    { id: 'chorale', params: { model: 'Open', speed: 'Slow', horn_slow: 0.83, drum_slow: 0.67, accel: 1, drive: 15, balance: 0, width: 90, mic_distance: 35, mix: 100 } },
    { id: 'tremolo', params: { model: 'Open', speed: 'Fast', horn_fast: 6.8, drum_fast: 5.9, accel: 1.2, drive: 20, balance: 0, width: 90, mic_distance: 40, mix: 100 } },
    { id: 'slow-ramp', params: { model: 'Open', speed: 'Slow', accel: 4, drive: 20, balance: 0, width: 100, mic_distance: 40, mix: 100 } },
    { id: 'quick-ramp', params: { model: 'Open', speed: 'Fast', accel: 0.4, drive: 20, balance: 0, width: 90, mic_distance: 40, mix: 100 } },
    { id: 'brake', params: { model: 'Open', speed: 'Brake', accel: 1.5, drive: 20, balance: 0, width: 90, mic_distance: 40, mix: 100 } },
    { id: 'lazy-swirl', params: { model: 'Open', speed: 'Slow', horn_slow: 0.4, drum_slow: 0.3, accel: 2, drive: 10, balance: 0, width: 120, mic_distance: 50, mix: 100 } },
    { id: 'close-mics', params: { model: 'Open', speed: 'Fast', accel: 1.2, drive: 25, balance: 0, width: 120, mic_distance: 15, mix: 100 } },
    { id: 'far-room', params: { model: 'Open', speed: 'Slow', accel: 1.2, drive: 15, balance: 0, width: 180, mic_distance: 90, mix: 100 } },
    { id: 'mono-leslie', params: { model: 'Open', speed: 'Fast', accel: 1.2, drive: 20, balance: 0, width: 0, mic_distance: 40, mix: 100 } },
    { id: 'jazz-organ', params: { model: 'Open', speed: 'Slow', accel: 1, drive: 10, balance: 0, width: 90, mic_distance: 50, mix: 100 } },
    { id: 'rock-organ', params: { model: 'Open', speed: 'Fast', accel: 0.8, drive: 35, balance: 20, width: 100, mic_distance: 30, mix: 100 } },
    { id: 'gospel-scream', params: { model: 'Open', speed: 'Fast', horn_fast: 7.2, drum_fast: 6.2, accel: 0.6, drive: 45, balance: 30, width: 120, mic_distance: 25, mix: 100 } },
    { id: 'closed-mellow', params: { model: 'Closed', speed: 'Slow', accel: 1.2, drive: 15, balance: 0, width: 90, mic_distance: 40, mix: 100 } },
    { id: 'vibratone', params: { model: 'Closed', speed: 'Fast', drum_fast: 6, drum_slow: 1.2, accel: 1, drive: 25, balance: -40, width: 60, mic_distance: 30, mix: 100 } },
    { id: 'drum-heavy', params: { model: 'Open', speed: 'Slow', accel: 1.2, drive: 20, balance: -60, width: 90, mic_distance: 40, mix: 100 } },
    { id: 'horn-heavy', params: { model: 'Open', speed: 'Fast', accel: 1.2, drive: 20, balance: 60, width: 90, mic_distance: 40, mix: 100 } },
    { id: 'guitar-blend', params: { model: 'Open', speed: 'Slow', accel: 1.5, drive: 20, balance: 10, width: 120, mic_distance: 40, mix: 60 } },
    { id: 'subtle-fast', params: { model: 'Open', speed: 'Fast', accel: 1.2, drive: 10, balance: 0, width: 90, mic_distance: 60, mix: 35 } },
    { id: 'bass-rotor', params: { model: 'Open', speed: 'Slow', accel: 2, drive: 10, balance: -70, width: 90, mic_distance: 40, mix: 70 } },
    { id: 'hyper-spin', params: { model: 'Open', speed: 'Fast', horn_fast: 9, drum_fast: 8, accel: 0.3, drive: 30, balance: 0, width: 140, mic_distance: 30, mix: 100 } },
  ];

  if (typeof module !== 'undefined' && module.exports) module.exports = P;
})(typeof window !== 'undefined' ? window : globalThis);
