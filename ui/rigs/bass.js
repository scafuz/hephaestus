/*
 * Factory rigs for bass (format: ui/editor/js/rig-model.js). As in factory
 * bass banks: a compressor nearly always, drive mostly blended with a clean
 * path so the low end stays, delay and reverb rare.
 * Names: ui/locales/<lang>/rigs.js.
 */
(function (root) {
  'use strict';

  const block = (t) => (preset, p) => (preset ? { t, preset, p } : { t, p });
  const [amp, cab, drive, pre, comp, gate, eq, wah] = ['amp', 'cabsim', 'drive', 'preamp', 'comp', 'gate', 'eq', 'wah'].map(block);
  const [chorus, pitch, synth, verb, limiter] = ['chorus', 'pitch', 'synth', 'reverb', 'limiter'].map(block);

  const rigs = [
    { id: 'studio-di-bass', cat: 'bass', trim: -3.5, chain: [comp('bass-even'), amp('bass-modern-hifi'), cab('bass-4x10-tweeter'), eq('bass-clarity')] },
    { id: 'vintage-tube-bass', cat: 'bass', trim: -18.5, chain: [comp('bass-fingerstyle'), amp('bass-motown'), cab('bass-vintage-1x15')] },
    { id: 'fingerstyle-di', cat: 'bass', trim: -2.5, chain: [comp('bass-fingerstyle'), pre('bass-di-grit'), eq('bass-tight-lows')] },
    { id: 'grit-rock-bass', cat: 'bass', trim: -8.5, chain: [comp('bass-pick'), drive('bass-od'), amp('bass-rock-drive'), cab('bass-8x10')] },
    { id: 'parallel-fuzz-bass', cat: 'bass', trim: -9.5, chain: [comp('bass-pick'),
      { par: [[], [drive('bass-fuzz-blend', { blend: 0 }), eq(null, { hpf: 150 })]], levels: [0, -4] }, amp('bass-growl'), cab('bass-8x10')] },
    { id: 'overdriven-pick-bass', cat: 'bass', trim: -10, chain: [gate('bass-tight'), comp('bass-pick'), drive('bass-grind'), amp('bass-rock-drive'), cab('bass-modern-2x12')] },
    { id: 'parallel-amp-bass', cat: 'bass', trim: -12.5, chain: [comp('bass-even'),
      { par: [[amp('bass-clean'), cab('bass-8x10')], [drive('bass-grind'), amp('bass-growl'), cab('bass-modern-2x12'), eq(null, { hpf: 120 })]], levels: [0, -3] }] },
    { id: 'slap-comp-bass', cat: 'bass', trim: -5.5, chain: [comp('bass-slap'), amp('bass-modern-hifi'), cab('bass-4x10-tweeter'), eq('bass-slap-smile')] },
    { id: 'envelope-filter-bass', cat: 'bass', trim: 3.5, chain: [comp('bass-even'), wah('envelope-bass'), amp('bass-clean'), cab('bass-8x10')] },
    { id: 'octave-synth-bass', cat: 'bass', trim: -10.5, chain: [comp('bass-even'), pitch('bass-octaver'), synth('funk-synth-bass')] },
    { id: 'chorus-fretless', cat: 'bass', trim: -16.5, chain: [comp('bass-fingerstyle'), amp('bass-motown'), cab('bass-vintage-1x15'), chorus('fretless-shimmer'),
      verb('bass-ambience')] },
    { id: 'sub-synth-blend', cat: 'bass', trim: -14.5, chain: [{ par: [[amp('bass-clean'), cab('bass-8x10')], [synth('sub-bass')]], levels: [0, -4] },
      limiter('bass-peak-control')] },
  ];

  if (typeof module !== 'undefined' && module.exports) module.exports = rigs;
  else root.HepFactoryRigs = (root.HepFactoryRigs || []).concat(rigs);
})(typeof window !== 'undefined' ? window : globalThis);
