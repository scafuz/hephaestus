/*
 * MIDI panel choices (docs/midi.md): the engine's 'midi' state → the settings
 * it accepts back (midi.settings), readable sources and targets, learnable
 * targets of a block. Program changes are shown 1..128, sent as bytes 0..127.
 * Pure, never mutates.
 *
 * Plain script: window.HepMidiModel; also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  const BYPASS = '@bypass';
  const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];

  /** The settings document of a midi state (no live fields: connected, learning). */
  function settingsOf(state) {
    return {
      ports: (state.ports || []).map((p) => ({ port: p.port, enabled: p.enabled !== false, channel: p.channel || 0 })),
      mappings: (state.mappings || []).map((m) => Object.assign({}, m)),
    };
  }

  function withPort(state, port, changes) {
    const s = settingsOf(state);
    const known = s.ports.some((p) => p.port === port);
    const ports = known ? s.ports.map((p) => (p.port === port ? Object.assign({}, p, changes) : p))
      : s.ports.concat([Object.assign({ port, enabled: true, channel: 0 }, changes)]);
    return Object.assign({}, s, { ports });
  }

  function withMapping(state, index, changes) {
    const s = settingsOf(state);
    return Object.assign({}, s, { mappings: s.mappings.map((m, i) => (i === index ? Object.assign({}, m, changes) : m)) });
  }

  function withoutMapping(state, index) {
    const s = settingsOf(state);
    return Object.assign({}, s, { mappings: s.mappings.filter((_, i) => i !== index) });
  }

  function withAdded(state, mapping) {
    const s = settingsOf(state);
    return Object.assign({}, s, { mappings: s.mappings.concat([mapping]) });
  }

  const pcDisplay = (byte) => byte + 1;
  const pcByte = (display) => display - 1;
  const noteName = (n) => NOTE_NAMES[n % 12] + (Math.floor(n / 12) - 1);

  function messageText(message, number, t) {
    if (message === 'pc') return t('midi.src.pc', { number: pcDisplay(number) });
    if (message === 'note') return t('midi.src.note', { name: noteName(number) });
    return t('midi.src.cc', { number });
  }

  /** "CC 20 · ch 1 · FCB1010" (port only when the mapping names one). */
  function sourceText(m, t) {
    const parts = [messageText(m.message, m.number, t)];
    if (m.bank !== undefined) parts.push(t('midi.src.bank', { n: m.bank }));
    parts.push(m.channel ? t('midi.src.channel', { n: m.channel }) : t('midi.src.anyChannel'));
    if (m.port) parts.push(m.port);
    return parts.join(' · ');
  }

  /** A received message, for the activity line. */
  function activityText(a, t) {
    const head = messageText(a.message, a.number, t) + (a.message === 'cc' ? ' = ' + a.value : '');
    return [head, t('midi.src.channel', { n: a.channel }), a.port].join(' · ');
  }

  /** What a block offers to MIDI: its bypass, then every automatable parameter but triggers. */
  function targetsFor(descriptor) {
    const params = (descriptor && descriptor.params) || [];
    return [{ id: BYPASS }].concat(params.filter((p) => p.automatable !== false && p.type !== 'trigger').map((p) => ({ id: p.id, name: p.name })));
  }

  /** The mapping to learn for a target of a block. */
  function mappingFor(node, target, mode) {
    if (target === BYPASS) return { action: 'bypass', node, mode: mode || 'toggle' };
    const m = { action: 'param', node, param: target };
    return mode === 'toggle' ? Object.assign(m, { mode }) : m;
  }

  const mappingsOf = (state, node) => (state.mappings || []).filter((m) => m.node === node);
  // Parameters have a range (absolute: its travel; toggle: the two values it switches between).
  const hasRange = (m) => m.action === 'param';
  const rangeOf = (m) => (Array.isArray(m.range) ? m.range.slice() : [0, 127]);

  const api = { BYPASS, settingsOf, withPort, withMapping, withoutMapping, withAdded, pcDisplay, pcByte, noteName,
    sourceText, activityText, targetsFor, mappingFor, mappingsOf, hasRange, rangeOf };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepMidiModel = api;
})(typeof window !== 'undefined' ? window : globalThis);
