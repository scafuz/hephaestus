/* English names of the factory presets: hep.strip, hep.bus. */
(function (root) {
  'use strict';
  const messages = {
    presets: {
      'hep.strip': {
        'lead-vocal': 'Lead vocal',
        'bright-vocal': 'Bright vocal',
        'backing-vocal': 'Backing vocal',
        'speech': 'Speech',
        'kick': 'Kick',
        'snare': 'Snare',
        'toms': 'Toms',
        'overheads': 'Overheads',
        'bass-di': 'Bass DI',
        'guitar-amp': 'Guitar amp mic',
        'acoustic-guitar': 'Acoustic guitar',
        'keys': 'Keys',
        'playback': 'Playback',
      },
      'hep.bus': {
        'drum-bus': 'Drum bus',
        'vocal-bus': 'Vocal bus',
        'mix-glue': 'Mix glue',
        'wedge': 'Wedge monitor',
        'in-ear': 'In-ear mix',
      },
    },
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = messages;
  else root.HepI18n.register('en', messages);
})(typeof window !== 'undefined' ? window : globalThis);
