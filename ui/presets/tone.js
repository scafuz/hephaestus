/*
 * Factory presets: hep.amp, hep.cabsim, hep.drive, hep.eq, hep.feedback, hep.geq, hep.geq_bass, hep.preamp, hep.wah. Each preset
 * lists only what differs from the block's defaults; enums by the engine's
 * English label, bools true/false.
 * Names: ui/locales/<lang>/presets-tone.js.
 */
(function (root) {
  'use strict';
  const P = (root.HepFactoryPresets = root.HepFactoryPresets || {});

  // Guitar cleans → edge of breakup → British crunch → leads → high gain → bass.
  P['hep.amp'] = [
    { id: 'sparkle-clean', params: { model: 'Clean', gain: 2.5, bass: 5, mid: 4, treble: 6.5, presence: 6, depth: 5, master: 4, sag: 15, bright: true, level: -3 } },
    { id: 'jazz-clean', params: { model: 'Clean', gain: 3, bass: 6.5, mid: 5, treble: 3, presence: 3.5, depth: 5.5, master: 5, sag: 10, bright: false, level: 3 } },
    { id: 'funk-clean', params: { model: 'Clean', gain: 3, bass: 4, mid: 6, treble: 7, presence: 6.5, depth: 4, master: 4.5, sag: 10, bright: true, level: -6 } },
    { id: 'country-twang', params: { model: 'Clean', gain: 3.5, bass: 4, mid: 6.5, treble: 7.5, presence: 7, depth: 4.5, master: 5, sag: 20, bright: true, level: -8 } },
    { id: 'chime-jangle', params: { model: 'Chime', gain: 3.5, bass: 4.5, mid: 5, treble: 6.5, presence: 6, depth: 5, master: 5, sag: 30, bright: true } },
    { id: 'edge-of-breakup', params: { model: 'Chime', gain: 5.5, bass: 5, mid: 6, treble: 5.5, presence: 5.5, depth: 5, master: 6.5, sag: 45, bright: false } },
    { id: 'texas-blues', params: { model: 'Clean', gain: 6.5, bass: 5.5, mid: 6.5, treble: 5.5, presence: 5.5, depth: 5.5, master: 7, sag: 50, bright: false, level: -10 } },
    { id: 'british-crunch', params: { model: 'Crunch', gain: 5.5, bass: 5, mid: 7, treble: 6, presence: 6, depth: 5, master: 6, sag: 35, bright: false } },
    { id: 'classic-rock', params: { model: 'Crunch', gain: 7.5, bass: 6, mid: 7, treble: 6.5, presence: 6, depth: 5.5, master: 7, sag: 30, bright: false } },
    { id: 'cranked-british', params: { model: 'Crunch', gain: 9, bass: 4.5, mid: 7.5, treble: 7, presence: 7, depth: 5, master: 8.5, sag: 55, bright: true } },
    { id: 'hot-rod-rhythm', params: { model: 'Lead', gain: 6.5, bass: 5, mid: 6.5, treble: 6, presence: 5.5, depth: 5.5, master: 5.5, sag: 30, bright: false } },
    { id: 'singing-lead', params: { model: 'Lead', gain: 8, bass: 5, mid: 8, treble: 5, presence: 4.5, depth: 5.5, master: 6, sag: 40, bright: false } },
    { id: '80s-metal', params: { model: 'Lead', gain: 9, bass: 6, mid: 4, treble: 7, presence: 7, depth: 6, master: 6, sag: 25, bright: false } },
    { id: 'modern-high-gain', params: { model: 'High Gain', gain: 7, bass: 6, mid: 5, treble: 6, presence: 6, depth: 6.5, master: 5, sag: 15, bright: false } },
    { id: 'scooped-metal', params: { model: 'High Gain', gain: 8, bass: 7, mid: 2.5, treble: 7, presence: 7, depth: 7, master: 5, sag: 10, bright: false } },
    { id: 'djent', params: { model: 'High Gain', gain: 6, bass: 3.5, mid: 6.5, treble: 7, presence: 8, depth: 4, master: 5, sag: 5, bright: false } },
    { id: 'doom-sludge', params: { model: 'High Gain', gain: 9.5, bass: 8, mid: 6, treble: 4, presence: 3.5, depth: 8.5, master: 7, sag: 60, bright: false } },
    { id: 'bass-clean', params: { model: 'Bass', gain: 3.5, bass: 6, mid: 5, treble: 5, presence: 5, depth: 5.5, master: 5, sag: 15, bright: false, level: 10 } },
    { id: 'bass-motown', params: { model: 'Bass', gain: 3.5, bass: 7, mid: 6, treble: 2.5, presence: 3, depth: 6, master: 5, sag: 35, bright: false, level: 12 } },
    { id: 'bass-modern-hifi', params: { model: 'Bass', gain: 2, bass: 6.5, mid: 3.5, treble: 7, presence: 6.5, depth: 6, master: 4, sag: 10, bright: true, level: 10 } },
    { id: 'bass-growl', params: { model: 'Bass', gain: 7, bass: 6, mid: 7, treble: 6, presence: 5.5, depth: 5.5, master: 7, sag: 40, bright: false, level: -2 } },
    { id: 'bass-rock-drive', params: { model: 'Bass', gain: 9, bass: 5.5, mid: 7.5, treble: 6.5, presence: 6, depth: 5, master: 8, sag: 30, bright: false, level: -4 } },
  ];

  // Guitar cabs small → large, mic voicings, then bass cabs.
  P['hep.cabsim'] = [
    { id: 'small-combo-1x8', params: { low_cut: 150, high_cut: 4500, resonance_hz: 180, resonance_db: 6, mid_db: 2, presence_db: 1 } },
    { id: 'tweed-2x10', params: { low_cut: 120, high_cut: 5500, resonance_hz: 150, resonance_db: 5, mid_db: 1, presence_db: 2 } },
    { id: 'american-1x12', params: { low_cut: 90, high_cut: 7000, resonance_hz: 130, resonance_db: 3, mid_db: -4, presence_db: 2 } },
    { id: 'open-back-1x12', params: { low_cut: 80, high_cut: 6500, resonance_hz: 120, resonance_db: 3, mid_db: -2, presence_db: 3 } },
    { id: 'class-a-2x12', params: { low_cut: 80, high_cut: 6000, resonance_hz: 105, resonance_db: 4, mid_db: -1, presence_db: 4 } },
    { id: 'jazz-1x15', params: { low_cut: 60, high_cut: 3500, resonance_hz: 90, resonance_db: 4, mid_db: -1, presence_db: -3, level: 2 } },
    { id: 'british-4x12', params: { low_cut: 75, high_cut: 5000, resonance_hz: 95, resonance_db: 6, mid_db: 1, presence_db: 3 } },
    { id: 'modern-4x12', params: { low_cut: 70, high_cut: 6000, resonance_hz: 85, resonance_db: 7, mid_db: -2, presence_db: 5 } },
    { id: 'tight-4x12', params: { low_cut: 110, high_cut: 6500, resonance_hz: 100, resonance_db: 4, mid_db: -1, presence_db: 6 } },
    { id: 'doom-4x12', params: { low_cut: 50, high_cut: 4500, resonance_hz: 75, resonance_db: 9, mid_db: 0, presence_db: 0 } },
    { id: 'lead-fizz-tamer', params: { low_cut: 90, high_cut: 4200, resonance_hz: 110, resonance_db: 5, mid_db: 2, presence_db: -2 } },
    { id: 'mid-forward', params: { low_cut: 100, high_cut: 5500, resonance_hz: 120, resonance_db: 4, mid_db: 5, presence_db: 2 } },
    { id: 'dark-ribbon', params: { low_cut: 70, high_cut: 4000, resonance_hz: 110, resonance_db: 5, mid_db: 0, presence_db: -4, level: 2 } },
    { id: 'bright-condenser', params: { low_cut: 60, high_cut: 9000, resonance_hz: 110, resonance_db: 3, mid_db: -3, presence_db: 5 } },
    { id: 'flat-full-range', params: { low_cut: 50, high_cut: 12000, resonance_hz: 110, resonance_db: 0, mid_db: 0, presence_db: 0 } },
    { id: 'lo-fi-radio', params: { low_cut: 250, high_cut: 2500, resonance_hz: 300, resonance_db: 8, mid_db: 6, presence_db: -6 } },
    { id: 'bass-8x10', params: { low_cut: 40, high_cut: 4500, resonance_hz: 70, resonance_db: 6, mid_db: -2, presence_db: 1 } },
    { id: 'bass-4x10-tweeter', params: { low_cut: 40, high_cut: 10000, resonance_hz: 80, resonance_db: 4, mid_db: -4, presence_db: 6 } },
    { id: 'bass-vintage-1x15', params: { low_cut: 40, high_cut: 3000, resonance_hz: 75, resonance_db: 8, mid_db: 0, presence_db: -4, level: 2 } },
    { id: 'bass-modern-2x12', params: { low_cut: 45, high_cut: 6000, resonance_hz: 90, resonance_db: 5, mid_db: 2, presence_db: 3 } },
  ];

  // Boosts → overdrives → distortions → fuzzes → bass.
  // Valve cleans → cascaded valve gain → pentode, FET, transistors → diode pedals → bass.
  P['hep.preamp'] = [
    { id: 'tweed-clean', params: { model: '12AX7', stages: '1', drive: 2, bass: 1, treble: 2, bright: true } },
    { id: 'jazz-warm', params: { model: '12AT7', stages: '1', drive: 1.5, bass: 3, mid: 0, treble: -4 } },
    { id: 'glassy-clean', params: { model: '12AT7', stages: '1', drive: 3, mid: -2, treble: 3, bright: true } },
    { id: 'edge-of-breakup', params: { model: '12AX7', stages: '2', drive: 3.5, mid: 1 } },
    { id: 'blues-cascade', params: { model: '12AX7', stages: '2', drive: 5.5, mid: 3, treble: 1 } },
    { id: 'brit-crunch', params: { model: '12AX7', stages: '2', drive: 7, bass: -2, mid: 4, treble: 2 } },
    { id: 'high-gain-cascade', params: { model: '12AX7', stages: '3', drive: 7, bass: -3, mid: -2, treble: 3 } },
    { id: 'saturated-lead', params: { model: '12AX7', stages: '3', drive: 9, bass: -2, mid: 4, treble: 0, level: -3 } },
    { id: 'pentode-chime', params: { model: 'EF86', stages: '1', drive: 3, treble: 2, bright: true } },
    { id: 'pentode-grind', params: { model: 'EF86', stages: '2', drive: 6, mid: 2, level: -1.5 } },
    { id: 'fet-boost', params: { model: 'JFET', stages: '1', drive: 2.5, level: 3 } },
    { id: 'fet-crunch', params: { model: 'JFET', stages: '2', drive: 6, mid: 2, treble: 1 } },
    { id: 'treble-booster', params: { model: 'Silicon', stages: '1', drive: 4, bass: -6, treble: 4 } },
    { id: 'silicon-distortion', params: { model: 'Silicon', stages: '2', drive: 6, clip: 'Silicon', mid: 2, level: -3 } },
    { id: 'germanium-boost', params: { model: 'Germanium', stages: '1', drive: 3, bias: -20 } },
    { id: 'germanium-fuzz', params: { model: 'Germanium', stages: '3', drive: 8, clip: 'Germanium', bias: -40, treble: -2, level: -2 } },
    { id: 'green-overdrive', params: { model: 'Op-amp', stages: '1', drive: 4, clip: 'Silicon', bass: -4, mid: 4, level: -1 } },
    { id: 'led-distortion', params: { model: 'Op-amp', stages: '2', drive: 6, clip: 'LED', treble: 1, level: -4 } },
    { id: 'asymmetric-drive', params: { model: 'JFET', stages: '2', drive: 5, clip: 'Asymmetric' } },
    { id: 'bass-di-grit', params: { model: '12AT7', stages: '2', drive: 4, bass: 2, blend: 50 } },
    { id: 'bass-fuzz', params: { model: 'Germanium', stages: '2', drive: 7, clip: 'Germanium', blend: 40 } },
  ];

  P['hep.drive'] = [
    { id: 'clean-boost', params: { model: 'Boost', drive: 3, tone: 10000, bass: 0, treble: 0 } },
    { id: 'treble-booster', params: { model: 'Boost', drive: 6, tone: 12000, bass: -8, treble: 4, level: -9 } },
    { id: 'solo-boost', params: { model: 'Boost', drive: 4, tone: 6000, bass: -3, treble: -1 } },
    { id: 'transparent-od', params: { model: 'Overdrive', drive: 3, tone: 6000, bass: 0, treble: 1, blend: 35, level: 3 } },
    { id: 'mid-hump-od', params: { model: 'Overdrive', drive: 5, tone: 3500, bass: -6, treble: 0 } },
    { id: 'metal-tightener', params: { model: 'Overdrive', drive: 1, tone: 4500, bass: -9, treble: 0, level: 6 } },
    { id: 'blues-od', params: { model: 'Overdrive', drive: 6, tone: 4000, bass: 1, treble: 0, bias: 20 } },
    { id: 'blues-crunch', params: { model: 'Overdrive', drive: 4, tone: 5500, bass: 2, treble: 1, blend: 15 } },
    { id: 'classic-distortion', params: { model: 'Distortion', drive: 6, tone: 3800, bass: 0, treble: 0, level: 2 } },
    { id: 'british-crunch-box', params: { model: 'Distortion', drive: 4.5, tone: 5000, bass: -2, treble: 2, bias: 15 } },
    { id: 'high-gain-dist', params: { model: 'Distortion', drive: 8.5, tone: 5000, bass: 3, treble: 2, gate: -60 } },
    { id: 'scooped-metal', params: { model: 'Distortion', drive: 9, tone: 6500, bass: 6, treble: 5, gate: -55 } },
    { id: 'vintage-fuzz', params: { model: 'Fuzz', drive: 6, tone: 5000, bass: 0, treble: 0, bias: 20, level: 2 } },
    { id: 'fuzz-lead', params: { model: 'Fuzz', drive: 6, tone: 7000, bass: -2, treble: 4, bias: 30 } },
    { id: 'wall-of-fuzz', params: { model: 'Fuzz', drive: 8, tone: 3000, bass: 4, treble: -2, level: 3 } },
    { id: 'sputter-fuzz', params: { model: 'Fuzz', drive: 7, tone: 4000, bias: -60, level: 3 } },
    { id: 'doom', params: { model: 'Fuzz', drive: 10, tone: 2200, bass: 8, treble: -4, gate: -60, level: 3 } },
    { id: 'bass-od', params: { model: 'Bass OD', drive: 5, tone: 4000 } },
    { id: 'bass-grind', params: { model: 'Bass OD', drive: 8, tone: 6000, treble: 4, bias: 10 } },
    { id: 'bass-parallel-dirt', params: { model: 'Distortion', drive: 7, tone: 5500, bass: 0, treble: 3, blend: 40, level: 2 } },
    { id: 'bass-fuzz-blend', params: { model: 'Fuzz', drive: 8, tone: 4000, bass: 0, treble: 0, blend: 50, level: 3 } },
  ];

  // Corrective → character → bass → special.
  P['hep.eq'] = [
    { id: 'mid-scoop', params: { low_gain: 2, mid1_gain: -6, mid1_freq: 500, mid1_q: 0.8, high_gain: 2 } },
    { id: 'solo-mid-push', params: { mid2_gain: 5, mid2_freq: 900, mid2_q: 0.8, output: 1 } },
    { id: 'tighten-lows', params: { hpf: 100, mid1_gain: -2, mid1_freq: 200, mid1_q: 1 } },
    { id: 'de-mud', params: { mid1_gain: -5, mid1_freq: 250, mid1_q: 1.4 } },
    { id: 'presence-lift', params: { mid3_gain: 4, mid3_freq: 3500, mid3_q: 0.8, high_gain: 2, high_freq: 8000 } },
    { id: 'air-shelf', params: { high_gain: 4, high_freq: 10000 } },
    { id: 'twang-tamer', params: { mid1_gain: 1.5, mid1_freq: 300, mid3_gain: -4, mid3_freq: 3500, mid3_q: 1.5, high_gain: -3, lpf: 9000 } },
    { id: 'fizz-killer', params: { mid3_gain: -3, mid3_freq: 5000, mid3_q: 1, lpf: 7000 } },
    { id: 'harsh-notch', params: { mid3_gain: -8, mid3_freq: 4500, mid3_q: 4 } },
    { id: 'cut-through-mix', params: { hpf: 90, mid1_gain: -2, mid1_freq: 250, mid2_gain: 3, mid2_freq: 1500, mid2_q: 1 } },
    { id: 'thick-rhythm', params: { low_gain: 3, low_freq: 110, mid1_gain: 2, mid1_freq: 250, mid1_q: 0.8, high_gain: -1 } },
    { id: 'sparkle-clean', params: { hpf: 60, mid1_gain: -2, mid1_freq: 400, high_gain: 4, high_freq: 6000 } },
    { id: 'jazz-warmth', params: { low_gain: 2, low_freq: 120, high_gain: -6, high_freq: 4000, lpf: 6000, output: 1.5 } },
    { id: 'humbucker-to-single', params: { mid1_gain: -4, mid1_freq: 450, mid3_gain: 3, mid3_freq: 3000 } },
    { id: 'single-to-humbucker', params: { mid1_gain: 4, mid1_freq: 500, high_gain: -2 } },
    { id: 'acoustic-sim', params: { hpf: 90, mid1_gain: -6, mid1_freq: 300, mid1_q: 0.7, mid3_gain: 3, mid3_freq: 3000, high_gain: 6, high_freq: 8000, output: -2 } },
    { id: 'telephone', params: { hpf: 400, mid2_gain: 6, mid2_freq: 1500, mid2_q: 0.7, lpf: 3000, output: 2 } },
    { id: 'bass-slap-smile', params: { low_gain: 5, low_freq: 80, mid1_gain: -6, mid1_freq: 600, mid1_q: 0.7, high_gain: 5, high_freq: 5000, output: -1 } },
    { id: 'bass-tight-lows', params: { hpf: 35, low_gain: 3, low_freq: 70, mid1_gain: -3, mid1_freq: 250 } },
    { id: 'bass-growl-mids', params: { mid1_gain: -2, mid1_freq: 250, mid2_gain: 5, mid2_freq: 800, mid2_q: 0.9 } },
    { id: 'bass-clarity', params: { hpf: 30, mid3_gain: 4, mid3_freq: 2500, mid3_q: 1 } },
    { id: 'vocal-clarity', desk: true, params: { hpf: 100, mid1_gain: -3, mid1_freq: 300, mid1_q: 1.2, mid3_gain: 3, mid3_freq: 3200, high_gain: 2, high_freq: 10000 } },
    { id: 'speech-intelligibility', desk: true, params: { hpf: 120, mid1_gain: -3, mid1_freq: 250, mid3_gain: 3, mid3_freq: 3000, lpf: 12000 } },
    { id: 'kick-click', desk: true, params: { hpf: 30, low_gain: 4, low_freq: 60, mid1_gain: -6, mid1_freq: 350, mid1_q: 1.5, mid3_gain: 4, mid3_freq: 4000, mid3_q: 1.5 } },
    { id: 'snare-body', desk: true, params: { hpf: 80, mid1_gain: 2, mid1_freq: 200, mid2_gain: -3, mid2_freq: 500, mid3_gain: 3, mid3_freq: 5000 } },
    { id: 'bass-di-clean', desk: true, params: { hpf: 35, low_gain: 3, low_freq: 80, mid1_gain: -3, mid1_freq: 250, mid2_gain: 2, mid2_freq: 1200 } },
    { id: 'acoustic-body', desk: true, params: { hpf: 90, mid1_gain: -4, mid1_freq: 220, mid1_q: 1.4, mid3_gain: 2, mid3_freq: 3500, high_gain: 3, high_freq: 12000 } },
    { id: 'overheads-air', desk: true, params: { hpf: 150, mid1_gain: -2, mid1_freq: 400, high_gain: 3, high_freq: 12000 } },
    { id: 'wedge-ring-out', desk: true, params: { hpf: 120, mid1_gain: -3, mid1_freq: 250, mid2_gain: -3, mid2_freq: 1000, mid2_q: 4, mid3_gain: -3, mid3_freq: 2500, mid3_q: 4 } },
  ];

  // Pedal voicings → fixed (cocked) → envelope → LFO sweeps.
  P['hep.wah'] = [
    { id: 'classic-wah', params: { mode: 'Pedal', freq_min: 400, freq_max: 2200, q: 5 } },
    { id: 'vintage-wah', params: { mode: 'Pedal', freq_min: 450, freq_max: 1800, q: 6 } },
    { id: 'wide-range-wah', params: { mode: 'Pedal', freq_min: 300, freq_max: 3200, q: 4 } },
    { id: 'parallel-wah', params: { mode: 'Pedal', freq_min: 350, freq_max: 2200, q: 6, mix: 60 } },
    { id: 'bass-wah', params: { mode: 'Pedal', freq_min: 200, freq_max: 1200, q: 4, mix: 80 } },
    { id: 'cocked-honk', params: { mode: 'Pedal', position: 35, freq_min: 350, freq_max: 2200, q: 8 } },
    { id: 'cocked-mid', params: { mode: 'Pedal', position: 55, freq_min: 350, freq_max: 2200, q: 6 } },
    { id: 'cocked-bright', params: { mode: 'Pedal', position: 75, freq_min: 350, freq_max: 2200, q: 5 } },
    { id: 'soft-auto', params: { mode: 'Auto', freq_min: 350, freq_max: 2000, q: 3, sensitivity: 45, attack: 25, release: 400 } },
    { id: 'funk-auto', params: { mode: 'Auto', freq_min: 350, freq_max: 2500, q: 6, sensitivity: 70, attack: 8, release: 150 } },
    { id: 'quack', params: { mode: 'Auto', freq_min: 400, freq_max: 3200, q: 9, sensitivity: 90, attack: 2, release: 80 } },
    { id: 'squelch', params: { mode: 'Auto', freq_min: 300, freq_max: 4500, q: 12, sensitivity: 100, attack: 1, release: 60 } },
    { id: 'envelope-bass', params: { mode: 'Auto', freq_min: 200, freq_max: 1500, q: 6, sensitivity: 75, attack: 10, release: 200, mix: 85 } },
    { id: 'synth-bass-filter', params: { mode: 'Auto', freq_min: 200, freq_max: 2200, q: 10, sensitivity: 90, attack: 3, release: 120 } },
    { id: 'slow-sweep', params: { mode: 'LFO', freq_min: 350, freq_max: 2200, q: 5, rate: 0.25 } },
    { id: 'gentle-sweep', params: { mode: 'LFO', freq_min: 400, freq_max: 1800, q: 4, rate: 0.6, mix: 50 } },
    { id: 'medium-sweep', params: { mode: 'LFO', freq_min: 350, freq_max: 2500, q: 5, rate: 1.5 } },
    { id: 'fast-throb', params: { mode: 'LFO', freq_min: 500, freq_max: 1500, q: 3, rate: 5 } },
    { id: 'bass-slow-sweep', params: { mode: 'LFO', freq_min: 200, freq_max: 1000, q: 4, rate: 0.4, mix: 80 } },
  ];

  // Graphic EQs: guitar (bands at 100 Hz – 6.4 kHz with 7) and bass (40 Hz – 4 kHz with 7).
  P['hep.geq'] = [
    { id: 'solo-mid-push', params: { bands: '7', band_4: 4, band_5: 5, band_6: 2, level: 1 } },
    { id: 'metal-scoop', params: { bands: '7', band_1: 3, band_3: -3, band_4: -6, band_5: -3, band_6: 2, band_7: 3 } },
    { id: 'clean-sparkle', params: { bands: '7', band_1: -2, band_6: 3, band_7: 5 } },
    { id: 'de-mud', params: { bands: '7', band_2: -4, band_3: -3 } },
    { id: 'simple-mid-boost', params: { bands: '5', band_3: 6, level: -1 } },
    { id: 'smile-11', params: { bands: '11', band_1: 4, band_2: 3, band_5: -3, band_6: -5, band_7: -3, band_10: 3, band_11: 4 } },
  ];
  P['hep.geq_bass'] = [
    { id: 'slap', params: { bands: '7', band_1: 4, band_2: 3, band_4: -4, band_5: -5, band_6: 2, band_7: 5 } },
    { id: 'growl', params: { bands: '7', band_3: -2, band_5: 4, band_6: 3 } },
    { id: 'vintage-thump', params: { bands: '7', band_2: 4, band_3: 2, band_6: -4, band_7: -6 } },
    { id: 'tight-lows', params: { bands: '7', band_1: -6, band_2: 2, band_3: -2 } },
    { id: 'sub-and-click', params: { bands: '11', band_1: 3, band_2: 3, band_6: -4, band_7: -3, band_10: 4, band_11: 2 } },
  ];

  // Anti-feedback for amplified acoustic instruments: automatic notches plus the manual low cut and body notch.
  P['hep.feedback'] = [
    { id: 'stage', params: { low_cut: 70 } },
    { id: 'loud-stage', params: { sensitivity: 70, depth: 24, low_cut: 90, notch_freq: 110, notch_depth: 6 } },
    { id: 'quiet-room', params: { sensitivity: 30, depth: 12, width: 'Narrow', low_cut: 50 } },
    { id: 'body-boom', params: { mode: 'Off', low_cut: 80, notch_freq: 100, notch_depth: 9 } },
    { id: 'acoustic-bass', params: { sensitivity: 45, low_cut: 35, notch_freq: 75, notch_depth: 6 } },
    { id: 'vocal-mic', desk: true, params: { sensitivity: 55, low_cut: 100 } },
    { id: 'wedge-monitor', desk: true, params: { sensitivity: 60, depth: 21, width: 'Narrow', low_cut: 120 } },
    { id: 'lectern', desk: true, params: { sensitivity: 65, depth: 21, low_cut: 120, notch_freq: 200, notch_depth: 4 } },
  ];

  if (typeof module !== 'undefined' && module.exports) module.exports = P;
})(typeof window !== 'undefined' ? window : globalThis);
