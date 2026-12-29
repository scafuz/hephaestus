/*
 * Factory presets: hep.delay, hep.reverb, hep.synth, hep.vocoder. Each preset lists only
 * what differs from the block's defaults; enums by the engine's English label,
 * bools true/false.
 * Names: ui/locales/<lang>/presets-time.js.
 */
(function (root) {
  'use strict';
  const P = (root.HepFactoryPresets = root.HepFactoryPresets || {});

  P['hep.delay'] = [
    // Short and vintage
    { id: 'doubler', params: { model: 'Dual', time_ms: 28, ratio: 150, feedback: 0, mix: 30, modulation: 20, width: 100 } },
    { id: 'slapback', params: { model: 'Tape', time_ms: 110, feedback: 5, mix: 30, tone: 4500, hpf: 120, saturation: 15, wow: 8, flutter: 10 } },
    { id: 'rockabilly', params: { model: 'Tape', time_ms: 140, feedback: 25, mix: 32, tone: 4000, hpf: 150, saturation: 20, wow: 10, flutter: 12 } },
    { id: 'tape-echo', params: { model: 'Tape', time_ms: 330, feedback: 35, mix: 28, tone: 3500, hpf: 100, saturation: 25, wow: 25, flutter: 25 } },
    { id: 'tape-space', params: { model: 'Tape', time_ms: 260, feedback: 55, mix: 30, tone: 2800, hpf: 200, saturation: 35, wow: 40, flutter: 30 } },
    { id: 'analog-warm', params: { model: 'Analog', time_ms: 300, feedback: 40, mix: 25, tone: 2200, hpf: 20, saturation: 20, wow: 30, flutter: 20, modulation: 15 } },
    { id: 'analog-chorus-echo', params: { model: 'Analog', time_ms: 420, feedback: 35, mix: 30, tone: 2500, hpf: 60, modulation: 55, wow: 30, flutter: 20 } },
    // Lead and rhythmic
    { id: 'eighties-lead', params: { model: 'Digital', time_ms: 450, feedback: 30, mix: 25, tone: 6000, hpf: 100, modulation: 25, width: 100 } },
    { id: 'dotted-eighth', params: { model: 'Digital', sync: true, division: '1/8.', feedback: 30, mix: 30, tone: 6500, hpf: 150, modulation: 10, width: 100 } },
    { id: 'quarter-analog', params: { model: 'Analog', sync: true, division: '1/4', feedback: 30, mix: 25, tone: 3000, hpf: 80, modulation: 10 } },
    { id: 'ducked-lead', params: { model: 'Digital', time_ms: 480, feedback: 35, mix: 32, tone: 5000, hpf: 120, ducking: -12, duck_threshold: -35, duck_release: 400 } },
    { id: 'long-lead', params: { model: 'Digital', time_ms: 620, feedback: 40, mix: 28, tone: 4500, hpf: 150, modulation: 15, ducking: -6, duck_threshold: -40, duck_release: 500 } },
    { id: 'ping-pong', params: { model: 'Digital', time_ms: 375, ping_pong: true, feedback: 40, mix: 30, tone: 5000, hpf: 100, width: 100 } },
    { id: 'dual-wide', params: { model: 'Dual', time_ms: 400, ratio: 75, feedback: 35, mix: 30, tone: 4500, modulation: 15, width: 100 } },
    { id: 'multitap-rhythm', params: { model: 'Multitap', time_ms: 500, feedback: 25, mix: 30, tone: 5000, hpf: 100, width: 100 } },
    { id: 'triplet-taps', params: { model: 'Multitap', sync: true, division: '1/4T', feedback: 20, mix: 28, tone: 4000, hpf: 150 } },
    // Bass
    { id: 'bass-echo', params: { model: 'Analog', time_ms: 250, feedback: 20, mix: 18, tone: 1800, hpf: 150, modulation: 0 } },
    // Textures and extremes
    { id: 'reverse-solo', params: { model: 'Reverse', time_ms: 600, feedback: 20, mix: 45, tone: 7000, hpf: 100 } },
    { id: 'ambient-wash', params: { model: 'Digital', time_ms: 800, feedback: 65, mix: 40, tone: 2500, hpf: 250, modulation: 45, ping_pong: true, width: 100 } },
    { id: 'dub-echo', params: { model: 'Tape', time_ms: 500, feedback: 75, mix: 35, tone: 1600, hpf: 300, saturation: 50, wow: 35, flutter: 30 } },
    { id: 'runaway', params: { model: 'Tape', time_ms: 300, feedback: 105, mix: 35, tone: 2500, hpf: 150, saturation: 40, wow: 30, flutter: 20 } },
    { id: 'wet-only', params: { model: 'Digital', time_ms: 400, feedback: 35, mix: 50, kill_dry: true, tone: 5000, hpf: 100 } },
    { id: 'vocal-slap', desk: true, keep: ['mix', 'kill_dry'], params: { model: 'Tape', time_ms: 110, feedback: 10, tone: 4000, hpf: 150, wow: 10, flutter: 10 } },
    { id: 'vocal-quarter', desk: true, keep: ['mix', 'kill_dry'], params: { sync: true, division: '1/4', feedback: 25, tone: 5000, hpf: 200, ducking: -9 } },
    { id: 'vocal-dotted', desk: true, keep: ['mix', 'kill_dry'], params: { sync: true, division: '1/8.', feedback: 30, tone: 4500, hpf: 200, ducking: -9 } },
    { id: 'ballad-echo', desk: true, keep: ['mix', 'kill_dry'], params: { model: 'Tape', sync: true, division: '1/4', feedback: 40, tone: 3000, hpf: 180, ducking: -6 } },
  ];

  P['hep.reverb'] = [
    // Rooms
    { id: 'tight-ambience', params: { model: 'Room', decay: 0.4, size: 20, predelay_ms: 2, mix: 18, damping: 50, diffusion: 80 } },
    { id: 'small-room', params: { model: 'Room', decay: 0.8, size: 35, predelay_ms: 5, mix: 20, damping: 55 } },
    { id: 'garage-room', params: { model: 'Room', decay: 1.0, size: 45, predelay_ms: 8, mix: 22, damping: 70, high_cut: 4000, diffusion: 50 } },
    { id: 'live-room', params: { model: 'Room', decay: 1.2, size: 60, predelay_ms: 10, mix: 22, damping: 40, high_cut: 10000 } },
    { id: 'echo-chamber', params: { model: 'Room', decay: 1.6, size: 80, predelay_ms: 40, mix: 25, damping: 45, diffusion: 50 } },
    { id: 'bass-ambience', params: { model: 'Room', decay: 0.6, size: 30, predelay_ms: 5, mix: 15, low_cut: 300, damping: 55 } },
    // Plates and springs
    { id: 'bright-plate', params: { model: 'Plate', decay: 1.8, predelay_ms: 10, mix: 22, damping: 20, low_cut: 200, high_cut: 14000, diffusion: 85 } },
    { id: 'vocal-plate', params: { model: 'Plate', decay: 2.5, predelay_ms: 40, mix: 20, damping: 35, low_cut: 250, high_cut: 11000, modulation: 25 } },
    { id: 'big-80s-plate', params: { model: 'Plate', decay: 4, predelay_ms: 60, mix: 30, damping: 25, high_cut: 12000, diffusion: 85 } },
    { id: 'amp-spring', params: { model: 'Spring', decay: 1.8, mix: 25, diffusion: 60, damping: 45, high_cut: 5000, predelay_ms: 0 } },
    { id: 'surf-spring', params: { model: 'Spring', decay: 3, mix: 50, diffusion: 90, damping: 30, low_cut: 200, high_cut: 6500, predelay_ms: 0 } },
    // Halls
    { id: 'concert-hall', params: { model: 'Hall', decay: 2.8, size: 75, predelay_ms: 25, mix: 22, damping: 45, bass: 1.3 } },
    { id: 'dark-hall', params: { model: 'Hall', decay: 3.5, size: 70, predelay_ms: 20, mix: 25, damping: 75, high_cut: 5000, bass: 1.6, crossover: 400 } },
    { id: 'ducked-lead-hall', params: { model: 'Hall', decay: 3, size: 70, predelay_ms: 30, mix: 30, ducking: -12 } },
    { id: 'synced-hall', params: { model: 'Hall', decay: 2.5, size: 65, sync: true, division: '1/16', mix: 28 } },
    { id: 'cathedral', params: { model: 'Hall', decay: 8, size: 100, predelay_ms: 60, mix: 35, damping: 55, low_cut: 120, bass: 1.4, modulation: 40 } },
    { id: 'wet-only-hall', params: { model: 'Hall', decay: 3, size: 70, predelay_ms: 20, mix: 50, kill_dry: true } },
    // Ambient and shimmer
    { id: 'ambient-pad', params: { model: 'Ambient', decay: 6, size: 85, predelay_ms: 20, mix: 40, modulation: 55, damping: 50 } },
    { id: 'infinite-wash', params: { model: 'Ambient', decay: 20, size: 100, predelay_ms: 30, mix: 45, modulation: 60, damping: 60, low_cut: 250 } },
    { id: 'subtle-shimmer', params: { model: 'Shimmer', decay: 3.5, size: 70, shimmer: 25, mix: 25, predelay_ms: 20 } },
    { id: 'shimmer-octave', params: { model: 'Shimmer', decay: 5, size: 80, shimmer: 50, mix: 35, predelay_ms: 30 } },
    { id: 'heavenly-shimmer', params: { model: 'Shimmer', decay: 10, size: 100, shimmer: 85, mix: 45, predelay_ms: 40, modulation: 50, low_cut: 300 } },
    { id: 'lead-vocal-plate', desk: true, keep: ['mix', 'kill_dry'], params: { model: 'Plate', decay: 1.8, predelay_ms: 40, damping: 50, low_cut: 200, high_cut: 8000 } },
    { id: 'drum-room', desk: true, keep: ['mix', 'kill_dry'], params: { model: 'Room', decay: 0.8, size: 35, predelay_ms: 5, low_cut: 150 } },
    { id: 'snare-plate', desk: true, keep: ['mix', 'kill_dry'], params: { model: 'Plate', decay: 1.2, predelay_ms: 10, low_cut: 250, high_cut: 10000 } },
    { id: 'ballad-hall', desk: true, keep: ['mix', 'kill_dry'], params: { model: 'Hall', decay: 2.6, size: 80, predelay_ms: 25, low_cut: 180, high_cut: 7000 } },
    { id: 'short-ambience', desk: true, keep: ['mix', 'kill_dry'], params: { model: 'Room', decay: 0.5, size: 20, predelay_ms: 0, low_cut: 200, high_cut: 8000 } },
  ];

  P['hep.synth'] = [
    // Oscillator leads
    { id: 'saw-lead', params: { source: 'Oscillators', wave1: 'Saw', wave2: 'Saw', detune: 12, cutoff: 2000, resonance: 25, filter_env: 40, glide: 60, vibrato: 15, lfo_rate: 5.5, ensemble: 15 } },
    { id: 'square-lead', params: { source: 'Oscillators', wave1: 'Square', wave2: 'Square', interval: 12, osc_mix: 30, detune: 5, cutoff: 2500, resonance: 15, filter_env: 30, vibrato: 10, ensemble: 10, level: -6 } },
    { id: 'fifth-lead', params: { source: 'Oscillators', wave1: 'Saw', wave2: 'Saw', interval: 7, osc_mix: 45, detune: 6, cutoff: 2200, resonance: 20, filter_env: 35, ensemble: 20, dynamics: 40 } },
    { id: 'glide-lead', params: { source: 'Oscillators', wave1: 'Saw', wave2: 'Saw', detune: 15, glide: 250, cutoff: 1800, resonance: 35, filter_env: 50, vibrato: 20, lfo_rate: 5 } },
    { id: 'seventies-mono', params: { source: 'Oscillators', wave1: 'Saw', wave2: 'Square', interval: -12, osc_mix: 40, sub: 20, cutoff: 900, resonance: 45, filter_env: 55, filter_decay: 600, glide: 80, velocity: 60, ensemble: 0, level: -4 } },
    { id: 'sine-flute', params: { source: 'Oscillators', wave1: 'Sine', wave2: 'Triangle', osc_mix: 30, detune: 3, noise: 8, filter: 'LP 12', cutoff: 4000, resonance: 0, filter_env: 0, attack: 60, release: 250, vibrato: 20, ensemble: 0, level: -4 } },
    { id: 'chiptune', params: { source: 'Oscillators', wave1: 'Square', wave2: 'Square', interval: 12, detune: 0, glide: 0, filter: 'LP 12', cutoff: 12000, resonance: 0, filter_env: 0, attack: 1, sustain: 100, release: 30, vibrato: 25, lfo_rate: 7, ensemble: 0, level: -7 } },
    { id: 'synth-pluck', params: { source: 'Oscillators', wave1: 'Saw', wave2: 'Square', detune: 10, cutoff: 700, resonance: 30, filter_env: 70, filter_decay: 180, attack: 1, decay: 250, sustain: 0, release: 200, ensemble: 30, level: 4 } },
    { id: 'eighties-brass', params: { source: 'Oscillators', wave1: 'Saw', wave2: 'Saw', detune: 15, cutoff: 600, resonance: 10, filter_env: 60, filter_decay: 350, keytrack: 60, attack: 40, decay: 500, sustain: 70, release: 200, velocity: 70, ensemble: 30, level: 3 } },
    // Bass
    { id: 'sub-bass', params: { source: 'Oscillators', wave1: 'Sine', wave2: 'Triangle', osc_mix: 20, sub: 30, cutoff: 400, resonance: 5, filter_env: 10, keytrack: 100, glide: 10, attack: 3, release: 120, ensemble: 0, dry: -6, level: -4 } },
    { id: 'funk-synth-bass', params: { source: 'Oscillators', wave1: 'Saw', wave2: 'Square', sub: 30, cutoff: 300, resonance: 45, filter_env: 70, filter_decay: 250, keytrack: 60, decay: 300, sustain: 60, glide: 20, velocity: 70, ensemble: 0, level: -4 } },
    { id: 'wobble-bass', params: { source: 'Oscillators', wave1: 'Saw', wave2: 'Saw', detune: 10, sub: 40, cutoff: 250, resonance: 55, filter_env: 20, wobble: 60, lfo_rate: 3, ensemble: 0, level: -5 } },
    { id: 'bass-fuzz-synth', params: { source: 'Guitar', direct: 40, square: 70, octave_down: 30, cutoff: 1200, resonance: 15, filter_env: 20, ensemble: 0, dry: -8 } },
    // Guitar source: pads and textures
    { id: 'string-pad', params: { source: 'Guitar', direct: 100, octave_down: 25, attack: 600, sustain: 100, release: 1500, cutoff: 3000, resonance: 5, filter_env: 0, ensemble: 80 } },
    { id: 'swell-pad', params: { source: 'Guitar', direct: 100, octave_up: 20, attack: 1200, sustain: 100, release: 2500, cutoff: 2500, filter_env: 0, ensemble: 60 } },
    { id: 'warm-blend-pad', params: { source: 'Guitar', direct: 100, octave_down: 15, attack: 400, sustain: 100, release: 1200, cutoff: 1800, filter_env: 0, ensemble: 70, dry: -6 } },
    { id: 'octave-organ', params: { source: 'Guitar', direct: 100, octave_down: 60, octave_up: 50, filter: 'LP 12', cutoff: 5000, resonance: 0, filter_env: 0, attack: 5, sustain: 100, release: 80, ensemble: 35, level: -4 } },
    { id: 'fuzz-synth', params: { source: 'Guitar', direct: 30, square: 100, octave_down: 30, cutoff: 2500, resonance: 30, filter_env: 30, dynamics: 60, ensemble: 0, level: -3 } },
    { id: 'envelope-funk', params: { source: 'Guitar', direct: 100, square: 30, cutoff: 500, resonance: 60, filter_env: 80, filter_decay: 220, velocity: 80, ensemble: 0, dynamics: 70, level: 0 } },
    { id: 'auto-filter', params: { source: 'Guitar', direct: 100, cutoff: 800, resonance: 50, filter_env: 0, wobble: 50, lfo_rate: 2, ensemble: 20, dynamics: 70, level: 1 } },
    { id: 'layered-lead', params: { source: 'Both', wave1: 'Saw', wave2: 'Square', direct: 70, cutoff: 2200, resonance: 20, filter_env: 35, vibrato: 10, ensemble: 25, level: -3 } },
  ];

  // Carrier on input 1 (guitar or synth), voice on input 2.
  P['hep.vocoder'] = [
    { id: 'classic-robot', params: { bands: '16', attack: 3, release: 40, noise: 10, sibilance: 30, width: 40 } },
    { id: 'crisp-speech', params: { bands: '32', attack: 2, release: 35, noise: 15, sibilance: 55, width: 50 } },
    { id: 'vintage-8', params: { bands: '8', attack: 8, release: 90, noise: 5, sibilance: 20, width: 30, level: 2 } },
    { id: 'choir', params: { bands: '24', attack: 15, release: 220, noise: 5, sibilance: 15, width: 90, level: 1 } },
    { id: 'deep-voice', params: { bands: '24', formant: -5, attack: 6, release: 80, noise: 8, sibilance: 25, width: 50 } },
    { id: 'chipmunk', params: { bands: '24', formant: 6, attack: 3, release: 50, noise: 10, sibilance: 40, width: 50 } },
    { id: 'whisper', params: { bands: '32', attack: 2, release: 60, noise: 80, sibilance: 70, width: 60, level: 3 } },
    { id: 'slow-pad', params: { bands: '16', attack: 60, release: 450, noise: 0, sibilance: 10, width: 100 } },
    { id: 'blend-talk', params: { bands: '16', attack: 4, release: 60, noise: 10, sibilance: 30, width: 50, mix: 60 } },
    { id: 'wide-stereo', params: { bands: '24', attack: 5, release: 70, noise: 10, sibilance: 35, width: 100 } },
  ];

  if (typeof module !== 'undefined' && module.exports) module.exports = P;
})(typeof window !== 'undefined' ? window : globalThis);
