/* Italian names of the factory presets: hep.strip, hep.bus. */
(function (root) {
  'use strict';
  const messages = {
    presets: {
      'hep.strip': {
        'lead-vocal': 'Voce solista',
        'bright-vocal': 'Voce brillante',
        'backing-vocal': 'Cori',
        'speech': 'Parlato',
        'kick': 'Cassa',
        'snare': 'Rullante',
        'toms': 'Tom',
        'overheads': 'Overhead',
        'bass-di': 'Basso DI',
        'guitar-amp': 'Ampli chitarra microfonato',
        'acoustic-guitar': 'Chitarra acustica',
        'keys': 'Tastiere',
        'playback': 'Base / playback',
      },
      'hep.bus': {
        'drum-bus': 'Bus batteria',
        'vocal-bus': 'Bus voci',
        'mix-glue': 'Colla mix',
        'wedge': 'Spia a pavimento',
        'in-ear': 'Mix in-ear',
      },
    },
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = messages;
  else root.HepI18n.register('it', messages);
})(typeof window !== 'undefined' ? window : globalThis);
