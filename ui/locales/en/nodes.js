/*
 * English strings for the engine's nodes (blocks). The engine's own English
 * names and descriptions are the fallback, so this file only adds display
 * names for categories and the texts shown under the model buttons.
 * Keys: node type → model label (the engine's English enum label).
 */
(function (root) {
  'use strict';
  const messages = {
    categories: {
      amp: 'Amp',
      cab: 'Cab',
      delay: 'Delay',
      drive: 'Drive',
      dynamics: 'Dynamics',
      filter: 'Filter',
      modulation: 'Modulation',
      pitch: 'Pitch',
      reverb: 'Reverb',
      utility: 'Utility',
      routing: 'Routing',
      synth: 'Synth',
      console: 'Console',
    },
    nodes: {
      'hep.amp': {
        models: {
          Clean: 'Clean: American-style, two stages and lots of headroom, scooped mids; breaks up only when pushed hard.',
          Chime: 'Chime: class-A British-style, bright top-boost tone stack, chimey highs and early breakup.',
          Crunch: 'Crunch: vintage British-style, three stages, mid-forward crunch that cleans up with the guitar volume.',
          Lead: 'Lead: hot-rodded British-style, four stages, singing sustain for solos.',
          'High Gain': 'High Gain: modern, four stages, tight lows and a V-shaped tone stack.',
          Bass: 'Bass: full lows and a clean-ish tone that grinds when pushed.',
        },
      },
      'hep.chorus': {
        models: {
          Classic: 'Classic two-voice chorus: a gently modulated delay, the 80s sound.',
          Tri: 'Tri-chorus: three voices 120° apart, denser and more enveloping.',
          Dimension: 'Dimension: slow and subtle, almost no pitch wobble, very wide.',
          Vibrato: 'Vibrato: modulated signal only, no dry; the pitch itself sways.',
        },
      },
      'hep.comp': {
        models: {
          'Studio VCA': 'Transparent VCA: attack and release as set, soft knee. Clean, precise control.',
          Opto: 'Optical cell: soft attack, release that slows after long compression. Great for cleans and vocals.',
          FET: 'FET: very fast attack and an aggressive character on transients, peak detector.',
          Bus: 'Bus/glue: gentle compression with a two-stage auto release; holds the sound together.',
          Sustainer: 'Sustainer: stretches notes with a long release without lifting the noise floor. Low threshold, high makeup.',
        },
      },
      'hep.delay': {
        models: {
          Digital: 'Digital: clean, faithful repeats, darkened only by the feedback filters.',
          Tape: 'Tape: saturation, wow and flutter; the highs fade with every repeat.',
          Analog: 'Analog/BBD: dark, slightly gritty repeats with a light modulation.',
          Multitap: 'Multitap: four rhythmic taps alternating left and right.',
          Reverse: 'Reverse: windows as long as the time, played backwards.',
          Dual: 'Dual: two independent lines, the right one at time × ratio.',
        },
      },
      'hep.preamp': {
        models: {
          '12AX7': '12AX7: the high-gain triode of most guitar amps; warm, rounded clipping that cleans up with the guitar volume.',
          '12AT7': '12AT7: a lower-gain triode with more headroom; sparkly cleans and a gentle edge of breakup.',
          EF86: 'EF86: a pentode, hot and articulate; chimey cleans and a raw, open crunch.',
          JFET: 'JFET: soft, valve-like square-law clipping with plenty of even harmonics.',
          Silicon: 'Silicon: a tight, bright transistor stage with a firmer knee.',
          Germanium: 'Germanium: soft, warm and asymmetric, with a slightly dark top end; bias changes it a lot.',
          'Op-amp': 'Op-amp: clean and wide until the rails, then hard and symmetric (odd harmonics).',
        },
      },
      'hep.drive': {
        models: {
          Boost: 'Boost: clean gain with a tone control, barely saturates.',
          Overdrive: 'Overdrive: soft symmetric clipping with a mid hump.',
          Distortion: 'Distortion: hard clipping, more compression and odd harmonics.',
          Fuzz: 'Fuzz: extreme saturation; bias makes it asymmetric and sputtery.',
          'Bass OD': 'Bass OD: below the 150 Hz crossover the bass stays clean, above it distorts.',
        },
      },
      'hep.flanger': {
        models: {
          Classic: 'Classic: a short modulated delay with feedback, the metallic flanger sweep.',
          'Through-zero': 'Through-zero: the delay crosses zero against a delayed dry signal, the deep tape jet.',
        },
      },
      'hep.phaser': {
        models: {
          Classic: 'Classic: a chain of identical all-pass stages with feedback; the stage count sets how many notches sweep.',
          Vibe: 'Vibe: four staggered stages and an asymmetric photocell-style LFO, no feedback.',
        },
      },
      'hep.reverb': {
        models: {
          Room: 'Room: a small room, strong early reflections and a short tail.',
          Hall: 'Hall: a large hall, long and diffuse tail.',
          Plate: 'Plate: instant, bright density with no early reflections.',
          Spring: 'Spring: a dispersive spring with the boing and chirp of amp reverbs.',
          Ambient: 'Ambient: very long and modulated with a soft attack, for pads and textures.',
          Shimmer: 'Shimmer: a wide tail with an octave-up pitch shift in the feedback.',
        },
      },
      'hep.rotary': {
        models: {
          Open: 'Open cabinet: full room sound and a wide image, bright horn.',
          Closed: 'Closed cabinet: louvres shut, darker and narrower, less room.',
        },
      },
      'hep.tremolo': {
        models: {
          Bias: 'Bias: smooth valve tremolo, the round throb of vintage amps.',
          Optical: 'Optical: fast on, slow off, like a photocell.',
          Harmonic: 'Harmonic: lows and highs modulated in antiphase, a pulse with filter movement.',
        },
      },
    },
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = messages;
  else root.HepI18n.register('en', messages);
})(typeof window !== 'undefined' ? window : globalThis);
