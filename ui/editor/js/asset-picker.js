/*
 * One asset slot of a block (ADR-0003): a selector over the library's files of
 * the slot's kind, an Import button and a drop zone, and a line describing the
 * chosen file. Choosing or importing calls back; the app edits the graph.
 * Plain script: window.HepAssetPicker.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const A = global.HepAssets;
  const I18n = global.HepI18n;
  const { t } = I18n;

  function infoText(asset) {
    const s = A.summary(asset);
    if (!s) return '';
    if (s.kind === 'ir') {
      const channels = s.channels === 2 ? t('assets.stereo') : t('assets.mono');
      return t('assets.infoIr', { channels, ms: s.ms, rate: I18n.num(s.rateKHz, 1) });
    }
    const main = t('assets.infoNam', { gear: s.gear || asset.name, rate: I18n.num(s.rateKHz, 1) });
    return s.by ? main + ' · ' + t('assets.by', { by: s.by }) : main;
  }

  /**
   * @param {{id: string, name: string, kind: string, description: string}} slot
   * @param {{assets(): object[], current(): (string|null), select(id: (string|null)): void,
   *          importFile(file: File): void, browse(): void, categoryTrail(path: string): string}} api
   */
  function create(slot, api) {
    const select = el('select', { class: 'asset-select', 'aria-label': slot.name, onchange: () => api.select(select.value || null) });
    const accept = slot.kind === 'nam' ? '.nam' : '.wav';
    const file = el('input', { type: 'file', accept, hidden: true, onchange: () => {
      const f = file.files[0];
      file.value = '';
      if (f) api.importFile(f);
    } });
    const kind = t('assets.kind.' + slot.kind);
    const button = el('button', { class: 'mbtn', type: 'button', text: t('assets.import'), title: t('assets.importTitle', { kind }), onclick: () => file.click() });
    const browse = el('button', { class: 'mbtn', type: 'button', text: t('files.browse'), title: t('files.browseTitle'), onclick: () => api.browse() });
    const info = el('span', { class: 'asset-info mono' });
    const root = el('div', { class: 'asset-slot', title: slot.description },
      el('span', { class: 'etch lab', text: slot.name }), select, browse, button, file, info);

    root.ondragover = (e) => { e.preventDefault(); root.classList.add('drop'); };
    root.ondragleave = () => root.classList.remove('drop');
    root.ondrop = (e) => {
      e.preventDefault();
      root.classList.remove('drop');
      const f = e.dataTransfer && e.dataTransfer.files[0];
      if (f) api.importFile(f);
    };

    function refresh() {
      const current = api.current();
      const list = A.ofKind(api.assets(), slot.kind);
      const known = list.find((a) => a.id === current);
      // Grouped by category, then collection: "Cabinets › Guitar › 4×12 · Celestion VOX".
      const groups = new Map();
      for (const a of list) {
        const label = api.categoryTrail(a.category || '') + (a.collection ? ' · ' + a.collection : '');
        if (!groups.has(label)) groups.set(label, []);
        groups.get(label).push(a);
      }
      const options = [el('option', { value: '', text: t('assets.none') }),
        ...[...groups.entries()].sort(([x], [y]) => x.localeCompare(y)).map(([label, items]) => el('optgroup', { label },
          ...items.slice().sort((x, y) => x.name.localeCompare(y.name, undefined, { numeric: true }))
            .map((a) => el('option', { value: a.id, text: A.shortName(a.name) }))))];
      if (current && !known) options.push(el('option', { value: current, text: t('assets.missing') }));
      select.replaceChildren(...options);
      select.value = current || '';
      info.textContent = known ? infoText(known) : current ? t('assets.missing') : '';
      root.classList.toggle('missing', !!current && !known);
    }

    refresh();
    return { root, refresh };
  }

  global.HepAssetPicker = { create, infoText };
})(typeof window !== 'undefined' ? window : globalThis);
