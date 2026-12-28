/*
 * Preset bar of a block: pick a factory or user preset, save the current
 * sound under a name (inline field, no browser dialog), delete a user preset
 * (press twice). Shown in the inspector and in the block editor.
 * Plain script: window.HepPresetBar.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const M = global.HepPresetModel;
  const I18n = global.HepI18n;
  const { t } = I18n;
  const CONFIRM_MS = 3000;

  // The preset last chosen per block, kept while the page lives: the bar is rebuilt often.
  const chosen = new Map();

  /**
   * @param {{nodeId: string, descriptor(): object, valueOf(id: string): number, assets(): object,
   *          apply(values: object, assets: (object|undefined)): void, userPresets(): object,
   *          save(name: string, params: object, assets: object): Promise<any>,
   *          remove(name: string): Promise<any>, toast(text: string): void, describeError(e: any): string,
   *          keep?: string[], deskFirst?: boolean}} api
   * keep: params no preset touches here (a LIVE FX return keeps its mix); deskFirst: mixer-desk presets on top.
   */
  function create(api) {
    const d = () => api.descriptor();
    const keep = api.keep || [];
    const list = () => M.entries(d().type, global.HepFactoryPresets || {}, api.userPresets(), I18n.presetName, { deskFirst: !!api.deskFirst });
    const select = el('select', { class: 'asset-select preset-select', 'aria-label': t('presets.choose'), title: t('presets.choose'),
      onchange: () => pick(select.value) });
    const name = el('input', { class: 'preset-name', type: 'text', maxlength: String(M.MAX_NAME), placeholder: t('presets.namePlaceholder'),
      'aria-label': t('presets.name'), onkeydown: (e) => { if (e.key === 'Enter') commit(); if (e.key === 'Escape') closeSave(); } });
    const ok = el('button', { class: 'mbtn primary', type: 'button', text: t('presets.ok'), onclick: commit });
    const cancel = el('button', { class: 'mbtn', type: 'button', text: t('presets.cancel'), onclick: closeSave });
    const saveRow = el('div', { class: 'preset-save', hidden: true }, name, ok, cancel);
    const saveBtn = el('button', { class: 'mbtn', type: 'button', text: t('presets.save'), title: t('presets.saveTitle'), onclick: openSave });
    const del = el('button', { class: 'mbtn danger', type: 'button', text: t('presets.remove'), title: t('presets.removeTitle'), onclick: removeChosen });
    const root = el('div', { class: 'preset-bar' },
      el('div', { class: 'preset-row' }, el('span', { class: 'lab etch', text: t('presets.label') }), select, saveBtn, del), saveRow);

    function current() {
      const entries = list();
      const key = chosen.get(api.nodeId);
      return { entries, entry: entries.find((e) => e.key === key) || null };
    }

    function pick(key) {
      const entry = list().find((e) => e.key === key);
      if (!entry) return;
      chosen.set(api.nodeId, key);
      const assets = entry.user && entry.preset.assets && M.assetsDiffer(entry.preset.assets, api.assets()) ? entry.preset.assets : undefined;
      api.apply(M.resolve(d(), entry.preset, keep), assets);
      refresh();
    }

    function openSave() {
      const { entry } = current();
      saveRow.hidden = false;
      name.value = entry && entry.user ? entry.name : '';
      name.focus();
      name.select();
    }
    function closeSave() { saveRow.hidden = true; }

    async function commit() {
      const n = M.validName(name.value);
      if (!n) return api.toast(t('presets.badName', { max: M.MAX_NAME }));
      try {
        await api.save(n, M.capture(d(), api.valueOf, keep), api.assets());
        chosen.set(api.nodeId, 'u:' + n);
        closeSave();
        api.toast(t('presets.saved', { name: n }));
      } catch (e) {
        api.toast(t('presets.saveFailed') + '\n' + api.describeError(e));
      }
    }

    async function removeChosen() {
      const { entry } = current();
      if (!entry || !entry.user) return;
      if (!del.dataset.armed) {
        del.dataset.armed = '1';
        del.textContent = t('presets.confirmRemove');
        setTimeout(() => { delete del.dataset.armed; del.textContent = t('presets.remove'); }, CONFIRM_MS);
        return;
      }
      try {
        await api.remove(entry.name);
        chosen.delete(api.nodeId);
        api.toast(t('presets.removed', { name: entry.name }));
      } catch (e) {
        api.toast(t('presets.removeFailed') + '\n' + api.describeError(e));
      }
    }

    let drawn = ''; // what the list shows now: rebuilt only when it changes (an open list stays open)

    function option(e, label) { return el('option', { value: e.key, text: label || e.name }); }

    /** Redraw the list and the shown name: "Name *" once a knob moved away from the preset. */
    function refresh() {
      const { entries, entry } = current();
      const valueOf = (id) => api.valueOf(id);
      const fits = (e) => M.matches(d(), valueOf, e.preset, api.assets(), keep);
      const exact = entry && fits(entry);
      const found = exact ? entry : entries.find(fits);
      const shown = found || entry;
      const signature = I18n.lang() + '|' + entries.map((e) => e.key).join(',') + '|' + (shown ? shown.key : '') + '|' + !!found;
      if (signature === drawn) return;
      drawn = signature;
      const head = el('option', { value: '', text: shown ? '' : t('presets.none'), disabled: true });
      // Groups in the order the entries come (desk first in LIVE), each once.
      const order = [...new Set(entries.map((e) => e.group))];
      const groups = order.map((g) => el('optgroup', { label: t('presets.' + g) },
        ...entries.filter((e) => e.group === g).map((e) => option(e, e === shown && !found ? e.name + ' *' : ''))));
      if (!entries.length) head.textContent = t('presets.empty');
      select.replaceChildren(head, ...groups);
      select.value = shown ? shown.key : '';
      if (found) chosen.set(api.nodeId, found.key);
      select.disabled = !entries.length;
      del.hidden = !(shown && shown.user);
    }

    refresh();
    return { root, refresh };
  }

  global.HepPresetBar = { create };
})(typeof window !== 'undefined' ? window : globalThis);
