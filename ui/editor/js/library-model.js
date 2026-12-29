/*
 * Block library sections. The engine's categories are fine-grained (reverb,
 * delay, cab…) and stay on the blocks; the library groups them into the few
 * sections players look for, in signal-chain order. Pure, never mutates.
 *
 * Plain script: window.HepLibraryModel; also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  /** Sections in display order; `categories` are the engine's. */
  const SECTIONS = Object.freeze([
    { id: 'io', categories: ['io'] },                             // IN, OUT, SPLIT: the rig's ends and branches (ADR-0007)
    { id: 'drive', categories: ['drive', 'dynamics', 'filter'] }, // gain, dynamics and EQ: tone shaping around the amp
    { id: 'sim', categories: ['amp', 'cab'] },                    // amp, preamp, NAM, cab sim, IR
    { id: 'mod', categories: ['modulation', 'pitch', 'synth'] },
    { id: 'time', categories: ['delay', 'reverb'] },
    { id: 'util', categories: ['utility', 'routing'] },
  ].map(Object.freeze));
  const OTHER = 'other';
  // Categories never offered as blocks: the LIVE console's nodes are built by its own page.
  const HIDDEN = new Set(['console']);

  const BY_CATEGORY = new Map(SECTIONS.flatMap((s) => s.categories.map((c) => [c, s.id])));

  /** Section id of an engine category; unknown ones (a new node type) go to OTHER. */
  const sectionOf = (category) => BY_CATEGORY.get(category) || OTHER;

  /**
   * Descriptors ({category, …}) → [{ id, items }] in section order, OTHER last,
   * empty sections and HIDDEN categories dropped, items sorted with `compare`.
   */
  function group(items, compare) {
    const order = [...SECTIONS.map((s) => s.id), OTHER];
    return order
      .map((id) => ({ id, items: items.filter((d) => !HIDDEN.has(d.category) && sectionOf(d.category) === id).sort(compare) }))
      .filter((g) => g.items.length > 0);
  }

  const api = { SECTIONS, OTHER, HIDDEN, sectionOf, group };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepLibraryModel = api;
})(typeof window !== 'undefined' ? window : globalThis);
