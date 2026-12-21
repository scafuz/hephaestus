/*
 * English interface strings: the reference language. Every other language
 * must have the same keys and the same {placeholders}
 * (check: node ui/tools/i18n-check.js). Block (node) strings: nodes.js.
 */
(function (root) {
  'use strict';
  const messages = {
    meta: { name: 'English' },
    ui: {
      common: { on: 'On', off: 'Off' },
      header: {
        tagline: 'Guitar / bass multi-effect',
        callbackMax: 'Callback max',
        open: 'Open…',
        export: 'Export',
        untitled: 'untitled',
        generation: 'GRAPH · GENERATION {n}',
        language: 'Language',
      },
      status: {
        connected: 'connected',
        disconnected: 'disconnected',
        sim: 'SIMULATION',
        live: 'LIVE',
        block: '{frames} fr · {ms} ms',
        latency: 'Latency {samples} smp',
      },
      library: {
        title: 'Block library',
        search: 'Search',
        searchPlaceholder: 'e.g. delay, chorus…',
        hint: 'Drag a block onto a cable to insert it. Click: adds it after the selected block. Double click a block to open its editor. Delete removes the selected block. T = tap tempo.',
        empty: 'No blocks',
      },
      graph: {
        title: 'Graph · {inputs} IN · {outputs} OUT',
        nodes: 'Nodes {count} / {max}',
        chainLatency: 'Chain latency',
        latency: '{samples} smp · {ms} ms',
        resetPeaks: 'Reset peaks',
        resetPeaksTitle: 'Clear the peak and clip indicators of every meter',
        unknownType: '{type} (unknown)',
        channels: '{inputs}→{outputs} ch',
        channelsStereo: '{inputs}→{outputs} ch · stereo',
        cableTitle: '{from} → {to} · {channels} ch · drop a block here',
        noInputs: '{name} has no inputs: it cannot go on a cable',
        noOutputs: '{name} has no outputs: it cannot go on a cable',
      },
      ports: {
        inputs: 'Inputs · dBFS peak',
        outputs: 'Outputs · dBFS peak',
        in: 'IN {n}',
        out: 'OUT {n}',
      },
      inspector: {
        title: 'Inspector',
        empty: 'Select a block in the graph',
        channels: 'Channels: {inputs} → {outputs}',
        dualMono: 'dual mono',
        stereoInput: 'stereo input',
        type: 'Type: {type} v{version}',
        editor: 'Editor',
        editorTitle: 'Open the block editor (double click the block)',
        remove: 'Remove',
        cpu: 'CPU mean {mean} µs · max {max} µs',
        cpuShare: '{pct} % of budget',
      },
      meters: {
        clipTitle: 'Clip: click to clear',
        clipReset: 'Clear clip {name}',
      },
      notes: { names: 'C C♯ D D♯ E F F♯ G G♯ A A♯ B' },
      tempo: {
        title: 'TEMPO · TAP',
        tapLabel: 'Tap tempo (T key)',
        up: 'Faster (Shift: by 5)',
        down: 'Slower (Shift: by 5)',
      },
      editor: {
        dialogLabel: 'Editor {name}',
        compare: 'Compare A/B · {slot}',
        slot: 'Setting {slot}',
        slotCopy: 'Setting {slot} (a copy of {from}: change it to compare)',
        reset: 'Reset model',
        resetTitle: 'Every parameter but the model back to its default',
        close: 'Close',
        stereo: 'stereo',
        sub: '{id} · {type} v{version} · {channels} · IN {peak} · CPU {cpu} µs',
        cpuShare: '({pct} % max)',
        footSync: 'Synced to the global tempo · {division} at {bpm} BPM',
        footFree: 'Free time · global tempo {bpm} BPM',
        footTempo: 'Global tempo {bpm} BPM',
      },
      viz: {
        dyn: {
          title: 'Static curve IN→OUT · gain reduction history (blue, last 8 s)',
          titleGate: 'Static curve IN→OUT · attenuation history (blue)',
          foot: 'GR {gr} dB · threshold {threshold} dB',
        },
        eq: { title: 'Response 20 Hz–20 kHz · ±12 dB', foot: 'minimum phase · no latency' },
        wah: { title: 'Band-pass filter · {mode}', foot: 'centre {centre} · Q {q}' },
        phaser: {
          title: 'Moving notches · {stages} stages · {notches} notches',
          titleVibe: 'Vibe · 4 staggered stages · wide, uneven notches',
          foot: 'LFO {hz} Hz · centre {centre}',
        },
        comb: { title: 'Flanger comb filter · modulated delay', foot: 'delay {ms} ms · LFO {hz} Hz' },
        lfo: {
          title: 'LFO · shape {shape} · L (amber) / R (blue) {degrees}° apart',
          footSync: 'sync {division} at {bpm} BPM → {hz} Hz',
          footFree: 'free → {hz} Hz',
        },
        drive: { title: 'Transfer curve · harmonics H1–H8', foot: '{model} · H3 {h3} dB below the fundamental' },
        reverb: {
          title: 'Decay envelope · lows/mids (amber) and highs (blue) · early reflections',
          foot: '{model} · RT60 {rt60} s · pre-delay {ms} ms',
          footSync: '{model} · RT60 {rt60} s · pre-delay {division} = {ms} ms',
        },
        delay: {
          title: 'Repeats timeline · 0–3 s · grid at {bpm} BPM',
          foot: '{model} · free {ms} ms · feedback {feedback} %',
          footSync: '{model} · {division} = {ms} ms · feedback {feedback} %',
        },
        rotary: {
          horn: 'Horn',
          drum: 'Drum',
          title: 'Rotors · speed {speed} · as measured by the engine',
          foot: 'horn {horn} Hz · drum {drum} Hz',
        },
        tuner: { title: 'Tuner · note and deviation in cents', foot: '{hz} Hz · {cents} cents', noSignal: 'no stable signal' },
        pitch: { title: 'Interval · transposition', foot: 'detune {detune} cents · mix {mix} %' },
      },
      toast: {
        addressIgnored: 'ws address ignored (127.0.0.1/localhost only): using {address}',
        missingToken: 'Missing token: open the address printed by "dsp-cli serve", or use ./start.sh',
        editRejected: 'The engine rejected the change',
        noCable: 'No cable to insert the block on',
        tempoRejected: 'Tempo rejected',
        badFile: 'Invalid file: {reason}',
      },
      errors: {
        unknown: 'unknown error',
        disconnected: 'not connected to the engine',
        bad_request: 'malformed request',
        internal_error: 'engine internal error',
        invalid_graph: 'invalid graph',
        invalid_value: 'invalid value',
        unknown_node: 'unknown block',
        unknown_param: 'unknown parameter',
        unknown_type: 'unknown block type',
      },
      dev: {
        title: 'Hephaestus · developer console',
        inputs: 'Inputs',
        modules: 'Modules',
        outputs: 'Outputs',
      },
    },
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = messages;
  else root.HepI18n.register('en', messages);
})(typeof window !== 'undefined' ? window : globalThis);
