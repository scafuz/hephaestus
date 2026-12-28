/*
 * The insert palette of the LIVE editor: every effect a channel can insert,
 * as tiles with the effect's icon and its translated name, grouped by the
 * library's sections in signal-chain order. "+ Insert" in the chain bar opens
 * it; a tile adds that insert. groups() is pure; create() builds the panel.
 *
 * Plain script: window.HepLivePalette; also a CommonJS module for the tests.
 */
(function (global) {
  'use strict';

  const node = typeof module !== 'undefined' && module.exports;
  const Lib = node ? require('../../editor/js/library-model.js') : global.HepLibraryModel;
  const ICON_PX = 28;

  /**
   * Insert types → [{ id, items: [{ type, name, category }] }] in section order.
   * Types the catalog does not describe (an engine without them) stay out.
   * @param {string[]} types
   * @param {Map<string, {type: string, category: string}>} catalog
   * @param {(d: object) => string} nameOf the translated name of a descriptor
   */
  function groups(types, catalog, nameOf) {
    const items = types.filter((type) => catalog.has(type)).map((type) => {
      const d = catalog.get(type);
      return { type, name: nameOf(d), category: d.category };
    });
    return Lib.group(items, (a, b) => a.name.localeCompare(b.name));
  }

  /**
   * The palette panel, hidden until open().
   * @param {{t: Function, types: string[], catalog: Map, nameOf: Function, onPick(type: string): void, onClose(): void}} api
   */
  function create(api) {
    const { el } = global.HepWidgets;
    const Icons = global.HepIcons;
    const { t } = api;
    const tile = (item) => el('button', { class: 'tile', type: 'button', role: 'menuitem', 'aria-label': t('live.palette.add', { name: item.name }),
      onclick: () => api.onPick(item.type) },
    Icons.svg(item.type, ICON_PX), el('span', { class: 'tile-label', text: item.name, title: item.name }));
    const sections = groups(api.types, api.catalog, api.nameOf).map((g) => el('div', { class: 'palette-group', role: 'group', 'aria-label': t('library.sections.' + g.id) },
      el('span', { class: 'etch', text: t('library.sections.' + g.id) }), el('div', { class: 'palette-tiles' }, ...g.items.map(tile))));
    return el('div', { class: 'palette', role: 'menu', 'aria-label': t('live.palette.title') },
      el('div', { class: 'palette-head' },
        el('span', { class: 'etch', text: t('live.palette.title') }),
        el('span', { class: 'sub', text: t('live.palette.hint') }),
        el('span', { class: 'spacer' }),
        el('button', { class: 'mbtn small', type: 'button', text: '×', 'aria-label': t('live.palette.close'), onclick: api.onClose })),
      ...sections);
  }

  const api = { groups, create };
  if (node) module.exports = api;
  else global.HepLivePalette = api;
})(typeof window !== 'undefined' ? window : globalThis);
