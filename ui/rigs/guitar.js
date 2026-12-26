/*
 * Factory rigs for guitar (format: ui/editor/js/rig-model.js). The chains
 * follow what factory banks of common multi-effects do (block order, drives
 * as boosts in front of the amp, reverb on nearly every rig, delay on most,
 * about a quarter with parallel paths: wet/dry, two amps, two cabs, stereo
 * spread). Blocks start from their factory presets (ui/presets/).
 * Names: ui/locales/<lang>/rigs.js.
 */
(function (root) {
  'use strict';

  const block = (t) => (preset, p) => (preset ? { t, preset, p } : { t, p });
  const [amp, cab, drive, pre, comp, gate, eq, wah] = ['amp', 'cabsim', 'drive', 'preamp', 'comp', 'gate', 'eq', 'wah'].map(block);
  const [chorus, flanger, phaser, trem, rotary, pitch, synth] = ['chorus', 'flanger', 'phaser', 'tremolo', 'rotary', 'pitch', 'synth'].map(block);
  const [delay, verb, pan] = ['delay', 'reverb', 'pan'].map(block);
  /** Dry path ∥ effects path; `wet` is the effects branch level in dB. */
  const wetDry = (steps, wet) => ({ par: [[], steps], levels: [0, wet] });
  const wetDelay = (p) => delay(null, Object.assign({ mix: 100, kill_dry: true }, p));
  const wetVerb = (p) => verb(null, Object.assign({ mix: 100, kill_dry: true }, p));

  const rigs = [
    // --- clean ---------------------------------------------------------------------------
    { id: 'glass-clean', cat: 'clean', trim: 12, chain: [comp('clean-sparkle'), amp('sparkle-clean'), cab('american-1x12'), chorus('subtle-double'),
      delay(null, { time_ms: 420, feedback: 22, mix: 18 }), verb('bright-plate', { mix: 22 })] },
    { id: 'chorus-clean', cat: 'clean', trim: 12.5, chain: [comp('light-leveler'), amp('sparkle-clean'), cab('open-back-1x12'), chorus('eighties-clean'),
      delay(null, { time_ms: 400, feedback: 25, mix: 20 }), verb('concert-hall', { mix: 22 })] },
    { id: 'studio-clean', cat: 'clean', trim: 3.5, chain: [gate('single-coil-hum'), comp('clean-sparkle'), amp('funk-clean', { level: 0 }), cab('american-1x12'),
      eq('air-shelf'), verb('small-room')] },
    { id: 'wide-stereo-clean', cat: 'clean', trim: 10, chain: [comp('light-leveler'), amp('sparkle-clean'), cab('american-1x12'),
      wetDry([chorus('stereo-wide', { mix: 100 }), wetDelay({ time_ms: 380, feedback: 25 })], -6), verb('concert-hall', { mix: 20 })] },
    { id: 'dual-cab-clean', cat: 'clean', trim: 2.5, chain: [comp('clean-sparkle'), amp('sparkle-clean'), { par: [[cab('american-1x12')], [cab('class-a-2x12')]] },
      delay(null, { time_ms: 400, feedback: 22, mix: 18 }), verb('concert-hall', { mix: 20 })] },
    { id: 'eighties-clean', cat: 'clean', trim: 10, chain: [comp('clean-sparkle'), amp('sparkle-clean'), cab('american-1x12'), chorus('dimension-4'),
      delay('eighties-lead', { mix: 20 }), verb('big-80s-plate')] },
    { id: 'tremolo-clean', cat: 'clean', trim: 16.5, chain: [amp('sparkle-clean'), cab('american-1x12'), trem('blackface-trem'), verb('amp-spring')] },
    { id: 'phase-clean', cat: 'clean', trim: 13.5, chain: [comp('light-leveler'), amp('sparkle-clean'), cab('open-back-1x12'), phaser('slow-script'),
      delay(null, { time_ms: 360, feedback: 20, mix: 16 }), verb('small-room')] },
    { id: 'rotary-clean', cat: 'clean', trim: -3, chain: [amp('jazz-clean'), cab('open-back-1x12'), rotary('chorale'), verb('live-room')] },
    { id: 'parallel-chorus-clean', cat: 'clean', trim: 10, chain: [comp('clean-sparkle'), amp('sparkle-clean'), cab('american-1x12'),
      wetDry([chorus('lush-ensemble', { mix: 100 })], -4), verb('concert-hall', { mix: 20 })] },

    // --- country / twang -----------------------------------------------------------------
    { id: 'chicken-pick-twang', cat: 'country', trim: 6, chain: [comp('country-squash'), amp('country-twang'), cab('american-1x12'), delay('slapback'),
      verb('amp-spring', { mix: 18 })] },
    { id: 'nashville-compressed', cat: 'country', trim: -1, chain: [comp('country-squash'), drive('clean-boost'), amp('country-twang'), cab('american-1x12'),
      comp(null, { model: 'Opto', threshold: -20, ratio: 3, makeup: 3 }), delay(null, { model: 'Analog', time_ms: 120, feedback: 10, mix: 22 }), verb('amp-spring')] },
    { id: 'slapback-clean', cat: 'country', trim: 9.5, chain: [amp('sparkle-clean'), cab('tweed-2x10'), delay('slapback'), verb('small-room')] },
    { id: 'country-overdrive', cat: 'country', trim: -7.5, chain: [comp('country-squash'), drive('transparent-od'), amp('edge-of-breakup'), cab('american-1x12'),
      delay('slapback'), verb('amp-spring')] },
    { id: 'steel-swell', cat: 'country', trim: 12.5, chain: [comp('ambient-swell'), amp('country-twang'), cab('american-1x12'),
      wetDry([wetDelay({ time_ms: 420, feedback: 30 }), wetVerb({ model: 'Hall', decay: 3 })], -6)] },

    // --- rockabilly / surf ---------------------------------------------------------------
    { id: 'rockabilly-slap', cat: 'surf', trim: -6, chain: [amp('edge-of-breakup'), cab('tweed-2x10'), delay('rockabilly'), verb('amp-spring')] },
    { id: 'surf-spring-drip', cat: 'surf', trim: 14.5, chain: [amp('sparkle-clean'), cab('american-1x12'), trem('surf-trem'), verb('surf-spring')] },

    // --- chime / edge of breakup ---------------------------------------------------------
    { id: 'bright-chime', cat: 'chime', trim: 1, chain: [amp('chime-jangle'), cab('class-a-2x12'), verb('small-room')] },
    { id: 'trem-chime', cat: 'chime', trim: 3.5, chain: [amp('chime-jangle'), cab('class-a-2x12'), trem('vintage-amp'), verb('amp-spring')] },
    { id: 'boosted-chime', cat: 'chime', trim: -9, chain: [drive('treble-booster'), amp('edge-of-breakup'), cab('class-a-2x12'), delay('analog-warm'), verb('small-room')] },
    { id: 'jangle-twelve', cat: 'chime', trim: 6.5, chain: [comp('jangle-pop'), amp('chime-jangle'), cab('class-a-2x12'), pitch('twelve-string'), chorus('jangle-12'),
      verb('bright-plate')] },
    { id: 'pentode-breakup', cat: 'chime', trim: 1.5, chain: [pre('pentode-chime'), amp('chime-jangle', { gain: 3 }), cab('class-a-2x12'), delay('tape-echo', { mix: 15 }),
      verb('small-room')] },
    { id: 'chime-dual-amp', cat: 'chime', trim: -7.5, chain: [{ par: [[amp('chime-jangle'), cab('class-a-2x12')], [amp('edge-of-breakup'), cab('british-4x12')]], levels: [0, -3] },
      verb('live-room')] },

    // --- funk / soul ---------------------------------------------------------------------
    { id: 'envelope-funk', cat: 'funk', trim: 9.5, chain: [wah('funk-auto'), comp('funk-squash'), amp('funk-clean'), cab('american-1x12'), verb('small-room')] },
    { id: 'pedal-wah-funk', cat: 'funk', trim: 10, chain: [wah('classic-wah', { position: 60 }), comp('funk-squash'), drive('clean-boost', { drive: 1 }), amp('funk-clean'),
      cab('american-1x12'), verb('amp-spring', { mix: 15 })] },
    { id: 'neo-soul-clean', cat: 'funk', trim: 4, chain: [comp('light-leveler'), amp('jazz-clean'), cab('open-back-1x12'), chorus('warm-ce'), trem('subtle-shimmer'),
      verb('vocal-plate')] },
    { id: 'funk-phase-split', cat: 'funk', trim: 9, chain: [comp('funk-squash'), amp('funk-clean'), cab('american-1x12'), wetDry([phaser('funk-fast', { mix: 100 })], -3),
      verb('small-room')] },

    // --- jazz / fusion -------------------------------------------------------------------
    { id: 'warm-archtop', cat: 'jazz', trim: -6, chain: [comp('light-leveler'), amp('jazz-clean'), cab('jazz-1x15'), eq('jazz-warmth'), verb('small-room')] },
    { id: 'jazz-room', cat: 'jazz', trim: -1.5, chain: [amp('jazz-clean'), cab('jazz-1x15'), verb('live-room')] },
    { id: 'fusion-clean', cat: 'jazz', trim: -1, chain: [comp('clean-sparkle'), amp('jazz-clean'), cab('open-back-1x12'), chorus('subtle-double'),
      delay(null, { time_ms: 380, feedback: 20, mix: 20 }), verb('concert-hall', { mix: 20 })] },
    { id: 'fusion-lead', cat: 'jazz', trim: -10, chain: [comp('lead-sustain'), drive('transparent-od'), amp('singing-lead', { gain: 6 }), cab('mid-forward'),
      delay(null, { time_ms: 450, feedback: 30, mix: 22 }), verb('concert-hall', { mix: 20 })] },

    // --- blues ---------------------------------------------------------------------------
    { id: 'texas-boost', cat: 'blues', trim: -7, chain: [drive('blues-od'), amp('texas-blues'), cab('tweed-2x10'), verb('amp-spring')] },
    { id: 'smooth-blues-lead', cat: 'blues', trim: -9.5, chain: [comp('blues-touch'), drive('blues-od'), amp('edge-of-breakup'), cab('american-1x12'), delay('analog-warm'),
      verb('small-room')] },
    { id: 'slow-blues-spring', cat: 'blues', trim: -3.5, chain: [amp('texas-blues'), cab('tweed-2x10'), verb('amp-spring', { mix: 25 })] },
    { id: 'fuzz-blues', cat: 'blues', trim: -7, chain: [drive('vintage-fuzz'), amp('edge-of-breakup'), cab('american-1x12'), verb('small-room')] },
    { id: 'vibe-blues', cat: 'blues', trim: -4, chain: [phaser('vibe-chorus'), drive('blues-crunch'), amp('texas-blues'), cab('tweed-2x10'), verb('amp-spring')] },
    { id: 'green-od-blues', cat: 'blues', trim: -8.5, chain: [pre('green-overdrive'), amp('british-crunch', { gain: 4 }), cab('british-4x12'), delay('quarter-analog'),
      verb('small-room')] },
    { id: 'tweed-cascade', cat: 'blues', trim: 2.5, chain: [pre('blues-cascade'), amp('sparkle-clean', { gain: 3 }), cab('tweed-2x10'), verb('garage-room')] },
    { id: 'blues-wet-dry', cat: 'blues', trim: -7, chain: [comp('blues-touch'), drive('blues-od'), amp('texas-blues'), cab('tweed-2x10'),
      wetDry([wetDelay({ model: 'Analog', time_ms: 360, feedback: 30 }), wetVerb({ model: 'Hall', decay: 2.2 })], -8)] },

    // --- classic rock / crunch -----------------------------------------------------------
    { id: 'vintage-stack-crunch', cat: 'classic-rock', trim: -7, chain: [amp('british-crunch'), cab('british-4x12'), verb('live-room')] },
    { id: 'seventies-rock-rhythm', cat: 'classic-rock', trim: -10, chain: [drive('clean-boost'), amp('classic-rock'), cab('british-4x12'), delay('tape-echo', { mix: 15 }),
      verb('small-room')] },
    { id: 'phased-crunch', cat: 'classic-rock', trim: -6, chain: [phaser('script-90'), amp('british-crunch'), cab('british-4x12'), verb('live-room')] },
    { id: 'flanged-crunch', cat: 'classic-rock', trim: -10, chain: [amp('cranked-british'), cab('british-4x12'), flanger('unchained'), verb('live-room')] },
    { id: 'cranked-stack', cat: 'classic-rock', trim: -8.5, chain: [drive('treble-booster'), amp('cranked-british'), cab('british-4x12'), delay('tape-echo', { mix: 15 }),
      verb('live-room')] },
    { id: 'arena-rock', cat: 'classic-rock', trim: -8, chain: [gate('crunch-tidy'), drive('mid-hump-od'), amp('classic-rock'), cab('british-4x12'), chorus('subtle-double'),
      delay(null, { time_ms: 420, feedback: 30, mix: 20 }), verb('big-80s-plate')] },
    { id: 'southern-rock', cat: 'classic-rock', trim: -8.5, chain: [drive('transparent-od'), amp('classic-rock', { gain: 6 }), cab('american-1x12'), delay('analog-warm'),
      verb('small-room')] },
    { id: 'preamp-crunch', cat: 'classic-rock', trim: -6.5, chain: [pre('brit-crunch'), amp('british-crunch', { gain: 3 }), cab('british-4x12'), verb('small-room')] },
    { id: 'crunch-dual-cab', cat: 'classic-rock', trim: -14.5, chain: [amp('classic-rock'), { par: [[cab('british-4x12')], [cab('open-back-1x12')]] }, delay('tape-echo', { mix: 15 }),
      verb('live-room')] },
    { id: 'crunch-wet-dry', cat: 'classic-rock', trim: -7, chain: [amp('british-crunch'), cab('british-4x12'),
      wetDry([wetDelay({ model: 'Tape', time_ms: 400, feedback: 30 }), wetVerb({ model: 'Plate', decay: 1.8 })], -8)] },

    // --- hard rock -----------------------------------------------------------------------
    { id: 'hot-rodded-rhythm', cat: 'hard-rock', trim: -8, chain: [gate('crunch-tidy'), drive('mid-hump-od'), amp('hot-rod-rhythm'), cab('british-4x12'),
      eq('cut-through-mix'), verb('small-room')] },
    { id: 'boosted-stack', cat: 'hard-rock', trim: -6, chain: [gate('crunch-tidy'), drive('metal-tightener'), amp('hot-rod-rhythm'), cab('modern-4x12'), verb('live-room')] },
    { id: 'eighties-hard-rock', cat: 'hard-rock', trim: -8.5, chain: [gate('high-gain-tight'), amp('80s-metal'), cab('british-4x12'), chorus('subtle-double'),
      delay('eighties-lead', { mix: 18 }), verb('big-80s-plate')] },
    { id: 'grunge', cat: 'hard-rock', trim: -6, chain: [drive('high-gain-dist'), amp('british-crunch'), cab('british-4x12'), chorus('grunge-clone'), verb('garage-room')] },
    { id: 'distortion-into-crunch', cat: 'hard-rock', trim: -9, chain: [drive('classic-distortion'), amp('edge-of-breakup'), cab('british-4x12'), verb('live-room')] },
    { id: 'hard-rock-dual-amp', cat: 'hard-rock', trim: -6.5, chain: [gate('crunch-tidy'), drive('metal-tightener'),
      { par: [[amp('hot-rod-rhythm'), cab('british-4x12')], [amp('classic-rock'), cab('american-1x12')]], levels: [0, -3] }, verb('small-room')] },

    // --- metal / high gain ---------------------------------------------------------------
    { id: 'tight-modern-rhythm', cat: 'metal', trim: -4.5, chain: [gate('high-gain-tight'), drive('metal-tightener'), amp('modern-high-gain'), cab('tight-4x12'),
      eq('tighten-lows'), verb('tight-ambience')] },
    { id: 'djent-gated', cat: 'metal', trim: -5, chain: [gate('djent-chug'), drive('metal-tightener'), amp('djent'), cab('tight-4x12'), eq('fizz-killer'),
      verb('tight-ambience')] },
    { id: 'doom-sludge', cat: 'metal', trim: -7.5, chain: [drive('doom'), amp('doom-sludge'), cab('doom-4x12'), verb('dark-hall', { mix: 18 })] },
    { id: 'scooped-thrash', cat: 'metal', trim: -5.5, chain: [gate('metal-stutter'), drive('metal-tightener'), amp('scooped-metal'), cab('modern-4x12'), verb('tight-ambience')] },
    { id: 'cascade-metal', cat: 'metal', trim: -5.5, chain: [gate('high-gain-tight'), pre('high-gain-cascade'), amp('modern-high-gain', { gain: 4 }), cab('modern-4x12'),
      eq('fizz-killer'), verb('tight-ambience')] },
    { id: 'dual-amp-wall', cat: 'metal', trim: -7.5, chain: [gate('high-gain-tight'), drive('metal-tightener'),
      { par: [[amp('modern-high-gain'), cab('tight-4x12'), pan(null, { pan: -0.7 })], [amp('scooped-metal'), cab('modern-4x12'), pan(null, { pan: 0.7 })]] },
      verb('tight-ambience')] },
    { id: 'metal-dual-cab', cat: 'metal', trim: -11, chain: [gate('high-gain-tight'), drive('metal-tightener'), amp('modern-high-gain'),
      { par: [[cab('tight-4x12')], [cab('modern-4x12')]] }, verb('tight-ambience')] },
    { id: 'octave-wall', cat: 'metal', trim: -5.5, chain: [gate('djent-chug'), wetDry([pitch('octave-down', { mix: 100 })], -6), drive('metal-tightener'), amp('djent'),
      cab('tight-4x12'), verb('tight-ambience')] },

    // --- lead ----------------------------------------------------------------------------
    { id: 'singing-lead', cat: 'lead', trim: -9, chain: [comp('lead-sustain'), drive('solo-boost'), amp('singing-lead'), cab('british-4x12'), delay('long-lead'),
      verb('concert-hall', { mix: 22 })] },
    { id: 'shred-lead', cat: 'lead', trim: -7.5, chain: [gate('lead-natural'), drive('metal-tightener'), amp('80s-metal'), cab('modern-4x12'), delay('ducked-lead'),
      verb('ducked-lead-hall')] },
    { id: 'dotted-delay-lead', cat: 'lead', trim: -9.5, tempo: 120, chain: [drive('transparent-od'), amp('singing-lead'), cab('british-4x12'), delay('dotted-eighth'),
      verb('concert-hall', { mix: 22 })] },
    { id: 'wah-solo', cat: 'lead', trim: -8, chain: [wah('classic-wah'), drive('mid-hump-od'), amp('singing-lead'), cab('british-4x12'), delay('eighties-lead'),
      verb('live-room')] },
    { id: 'fluid-legato', cat: 'lead', trim: -4, chain: [comp('endless-sustain'), amp('modern-high-gain', { gain: 6 }), cab('lead-fizz-tamer'), chorus('subtle-double'),
      delay('long-lead'), verb('concert-hall', { mix: 22 })] },
    { id: 'harmony-lead', cat: 'lead', trim: -9.5, chain: [drive('solo-boost'), amp('singing-lead'), cab('british-4x12'), wetDry([pitch('major-third', { mix: 100 })], -6),
      delay('long-lead'), verb('concert-hall', { mix: 20 })] },
    { id: 'stereo-delay-lead', cat: 'lead', trim: -11.5, chain: [drive('transparent-od'), amp('singing-lead'), cab('british-4x12'),
      { par: [[delay(null, { time_ms: 300, feedback: 30, mix: 30 }), pan(null, { pan: -0.8 })], [delay(null, { time_ms: 450, feedback: 30, mix: 30 }), pan(null, { pan: 0.8 })]] },
      verb('concert-hall', { mix: 20 })] },
    { id: 'preamp-lead', cat: 'lead', trim: -1.5, chain: [pre('saturated-lead'), amp('sparkle-clean', { gain: 3 }), cab('mid-forward'), delay('long-lead'), verb('dark-hall')] },

    // --- fuzz / psych --------------------------------------------------------------------
    { id: 'octave-fuzz', cat: 'fuzz', trim: -6, chain: [pitch('octave-up', { mix: 40 }), drive('fuzz-lead'), amp('edge-of-breakup'), cab('american-1x12'), verb('small-room')] },
    { id: 'vibe-psych', cat: 'fuzz', trim: -7.5, chain: [drive('vintage-fuzz'), phaser('vibe-slow'), amp('british-crunch', { gain: 3 }), cab('british-4x12'),
      delay('tape-echo', { mix: 18 }), verb('amp-spring')] },
    { id: 'germanium-fuzz', cat: 'fuzz', trim: -3.5, chain: [pre('germanium-fuzz'), amp('edge-of-breakup'), cab('american-1x12'), flanger('classic-sweep'), verb('small-room')] },
    { id: 'stoner-wall', cat: 'fuzz', trim: -12.5, chain: [drive('wall-of-fuzz'), amp('doom-sludge', { gain: 4 }), { par: [[cab('doom-4x12')], [cab('british-4x12')]] },
      verb('dark-hall', { mix: 18 })] },

    // --- ambient / swells ----------------------------------------------------------------
    { id: 'dotted-swell', cat: 'ambient', trim: 12, tempo: 120, chain: [comp('ambient-swell'), amp('sparkle-clean'), cab('american-1x12'), delay('dotted-eighth'),
      delay('ambient-wash'), verb('cathedral')] },
    { id: 'shimmer-pad', cat: 'ambient', trim: 19, chain: [comp('ambient-swell'), amp('sparkle-clean'), cab('american-1x12'), chorus('ambient-pad'), delay('ambient-wash'),
      verb('heavenly-shimmer')] },
    { id: 'swell-cloud', cat: 'ambient', chain: [comp('ambient-swell'), amp('jazz-clean'), cab('open-back-1x12'), delay('ambient-wash'), verb('infinite-wash')] },
    { id: 'worship-drive', cat: 'ambient', trim: -3.5, tempo: 72, chain: [comp('light-leveler'), drive('transparent-od'), amp('chime-jangle'), cab('class-a-2x12'),
      delay('dotted-eighth'), verb('cathedral')] },
    { id: 'wet-dry-ambient', cat: 'ambient', trim: 12.5, chain: [amp('sparkle-clean'), cab('american-1x12'), wetDry([delay('wet-only'), verb('wet-only-hall')], -4)] },
    { id: 'pulse-ambient', cat: 'ambient', trim: 13, chain: [amp('sparkle-clean'), cab('american-1x12'), trem('slow-pulse'), delay('ambient-wash'), verb('ambient-pad')] },
    { id: 'parallel-shimmer', cat: 'ambient', trim: 1.5, chain: [comp('ambient-swell'), amp('chime-jangle'), cab('class-a-2x12'), delay('dotted-eighth'),
      wetDry([wetVerb({ model: 'Shimmer', decay: 8, shimmer: 60 })], -6)] },
    { id: 'guitar-and-pad', cat: 'ambient', trim: -7.5, chain: [{ par: [[amp('sparkle-clean'), cab('american-1x12')], [synth('swell-pad')]], levels: [0, -6] },
      delay('ambient-wash'), verb('cathedral')] },

    // --- acoustic simulation -------------------------------------------------------------
    { id: 'piezo-strum', cat: 'acoustic', trim: 5, chain: [comp('acoustic-polish'), eq('acoustic-sim'), chorus('subtle-double', { mix: 20 }), verb('live-room')] },
    // A real acoustic guitar on stage: feedback suppressor first, then the piezo voicing.
    { id: 'acoustic-live', cat: 'acoustic', trim: 5, chain: [{ t: 'feedback', preset: 'stage' }, comp('acoustic-polish'), eq('acoustic-sim'),
      verb('live-room', { mix: 18 })] },
    { id: 'acoustic-drive-blend', cat: 'acoustic', trim: -2.5, chain: [comp('acoustic-polish'),
      { par: [[eq('acoustic-sim')], [drive('blues-od'), amp('edge-of-breakup'), cab('american-1x12')]], levels: [0, -6] }, verb('live-room')] },

    // --- synth / experimental ------------------------------------------------------------
    { id: 'synth-lead', cat: 'synth', trim: -12.5, chain: [synth('saw-lead'), delay('eighties-lead'), verb('concert-hall', { mix: 22 })] },
    { id: 'reverse-dream', cat: 'synth', trim: 10, chain: [amp('sparkle-clean'), cab('american-1x12'), delay('reverse-solo'), verb('shimmer-octave')] },
    { id: 'synth-guitar-layer', cat: 'synth', trim: -11.5, chain: [{ par: [[drive('blues-od'), amp('singing-lead'), cab('british-4x12')], [synth('layered-lead')]], levels: [0, -4] },
      delay('long-lead'), verb('concert-hall', { mix: 20 })] },
  ];

  if (typeof module !== 'undefined' && module.exports) module.exports = rigs;
  else root.HepFactoryRigs = (root.HepFactoryRigs || []).concat(rigs);
})(typeof window !== 'undefined' ? window : globalThis);
