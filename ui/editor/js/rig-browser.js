/*
 * Rig library: the factory rigs (ui/rigs/) by category, searchable; loading
 * one replaces the whole graph (asked twice when the graph has blocks).
 * "In the library" lists the rigs saved in the engine (what MIDI program
 * changes recall): the current rig or a factory one can be saved there.
 * Plain script: window.HepRigBrowser.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const R = global.HepRigModel;
  const I18n = global.HepI18n;
  const { t } = I18n;
  const ALL = '*';
  const SAVED = '@saved';
  const CONFIRM_MS = 3000;

  const rigName = (rig) => (I18n.has('rigs.names.' + rig.id) ? t('rigs.names.' + rig.id) : rig.id);
  const catName = (cat) => (cat === ALL ? t('rigs.all') : cat === SAVED ? t('rigs.saved') : I18n.has('rigs.categories.' + cat) ? t('rigs.categories.' + cat) : cat);

  /**
   * @param {{catalog(): Map, graph(): object|null, load(doc: object): void, toast(text: string): void,
   *          client: object, describeError(e: object): string, loaded?(rig: object): void}} api
   * loaded: told which rig is about to play ({kind: 'factory', id} or {kind: 'saved', name}).
   */
  function create(api) {
    const rigs = () => global.HepFactoryRigs || [];
    const dlg = el('dialog', { class: 'asset-manager rig-browser plate', 'aria-label': t('rigs.title') });
    document.body.append(dlg);
    const state = { cat: ALL, query: '', armed: null, armedAt: 0 };

    const blockName = (type) => {
      const d = api.catalog().get(type);
      return d ? d.name : type.replace(/^hep\./, '');
    };
    const chips = (rig) => R.summary(rig).map((s) => (Array.isArray(s)
      ? el('span', { class: 'rig-chip par', text: s.map(blockName).join(' ∥ ') })
      : el('span', { class: 'rig-chip', text: blockName(s) })));

    const search = el('input', { class: 'lcd am-search', type: 'search', placeholder: t('rigs.search'), autocomplete: 'off',
      oninput: () => { state.query = search.value.trim().toLowerCase(); renderList(); } });
    const tree = el('nav', { class: 'am-tree', 'aria-label': t('rigs.categories') });
    const list = el('div', { class: 'am-list', role: 'list' });
    const saveName = el('input', { class: 'lcd rig-save-name', type: 'text', maxlength: '64', placeholder: t('rigs.saveName'),
      'aria-label': t('rigs.saveName'), onkeydown: (e) => { if (e.key === 'Enter') saveCurrent(); } });
    dlg.append(
      el('div', { class: 'am-head' }, el('div', { class: 'screw' }), el('strong', { class: 'etch', text: t('rigs.title') }), search,
        saveName, el('button', { class: 'mbtn primary', type: 'button', text: t('rigs.save'), title: t('rigs.saveTitle'), onclick: saveCurrent }),
        el('button', { class: 'mbtn', type: 'button', text: t('files.close'), onclick: () => dlg.close() })),
      el('div', { class: 'am-body' }, tree, list));

    const matches = (rig) => {
      if (state.cat !== ALL && rig.cat !== state.cat) return false;
      if (!state.query) return true;
      const text = [rigName(rig), catName(rig.cat), ...R.summary(rig).flat().map(blockName)].join(' ').toLowerCase();
      return state.query.split(/\s+/).every((w) => text.includes(w));
    };

    const saved = () => api.client.rigs();
    const fail = (e) => api.toast(t('rigs.libraryFailed', { message: api.describeError(e) }));

    function saveCurrent() {
      const name = saveName.value.trim() || (api.graph() && api.graph().name) || '';
      if (!name) return saveName.focus();
      api.client.saveRig(name).then(() => { api.toast(t('rigs.savedToast', { name })); saveName.value = ''; }, fail);
    }

    function addFactory(rig) {
      let doc;
      try {
        doc = R.build(rig, api.catalog(), global.HepFactoryPresets || {}, rigName(rig));
      } catch (e) {
        return api.toast(t('rigs.broken', { reason: e.message }));
      }
      api.client.saveRig(rigName(rig), doc).then(() => api.toast(t('rigs.savedToast', { name: rigName(rig) })), fail);
    }

    // Saved rigs: load (asked twice over a graph with blocks) or delete (asked twice).
    function armed(key) { return state.armed === key && Date.now() - state.armedAt < CONFIRM_MS; }
    function arm(key) {
      state.armed = key;
      state.armedAt = Date.now();
      renderList();
      setTimeout(() => { if (state.armed === key) { state.armed = null; renderList(); } }, CONFIRM_MS);
    }
    function savedRow(name) {
      const loadKey = 'load:' + name;
      const removeKey = 'remove:' + name;
      const load = () => {
        const g = api.graph();
        if (g && g.nodes.length > 0 && !armed(loadKey)) return arm(loadKey);
        state.armed = null;
        if (api.loaded) api.loaded({ kind: 'saved', name });
        api.client.loadRig(name).then(() => { api.toast(t('rigs.loaded', { name })); dlg.close(); }, fail);
      };
      const remove = () => {
        if (!armed(removeKey)) return arm(removeKey);
        state.armed = null;
        api.client.removeRig(name).catch(fail);
      };
      return el('div', { class: 'am-row rig-row saved', role: 'listitem' },
        el('div', { class: 'rig-text' }, el('span', { class: 'rig-name', text: name }), el('span', { class: 'rig-cat', text: t('rigs.saved') })),
        el('div', { class: 'rig-chain' }),
        el('div', { class: 'rig-actions' },
          el('button', { class: 'mbtn rig-load' + (armed(loadKey) ? ' armed' : ' primary'), type: 'button',
            text: armed(loadKey) ? t('rigs.confirm') : t('rigs.load'), title: t('rigs.loadTitle'), onclick: load }),
          el('button', { class: 'mbtn rig-load' + (armed(removeKey) ? ' armed' : ''), type: 'button',
            text: armed(removeKey) ? t('rigs.confirmRemove') : t('rigs.remove'), onclick: remove })));
    }

    function renderTree() {
      const cats = [...new Set(rigs().map((r) => r.cat))];
      const count = (c) => (c === ALL ? rigs().length : c === SAVED ? saved().length : rigs().filter((r) => r.cat === c).length);
      tree.replaceChildren(...[SAVED, ALL, ...cats].map((c) => el('button', {
        class: 'am-cat' + (state.cat === c ? ' on' : ''), type: 'button', 'aria-pressed': String(state.cat === c),
        onclick: () => { state.cat = c; render(); },
      }, el('span', { class: 'pp', text: catName(c) }), el('span', { class: 'n', text: String(count(c)) }))));
    }

    function loadButton(rig) {
      const armed = state.armed === rig.id && Date.now() - state.armedAt < CONFIRM_MS;
      return el('button', { class: 'mbtn rig-load' + (armed ? ' armed' : ' primary'), type: 'button',
        text: armed ? t('rigs.confirm') : t('rigs.load'), title: t('rigs.loadTitle'),
        onclick: () => choose(rig) });
    }

    function choose(rig) {
      const g = api.graph();
      const replacing = g && g.nodes.length > 0;
      if (replacing && !(state.armed === rig.id && Date.now() - state.armedAt < CONFIRM_MS)) {
        state.armed = rig.id;
        state.armedAt = Date.now();
        renderList();
        setTimeout(() => { if (state.armed === rig.id) { state.armed = null; renderList(); } }, CONFIRM_MS);
        return;
      }
      state.armed = null;
      let doc;
      try {
        doc = R.build(rig, api.catalog(), global.HepFactoryPresets || {}, rigName(rig));
      } catch (e) {
        api.toast(t('rigs.broken', { reason: e.message }));
        return;
      }
      if (api.loaded) api.loaded({ kind: 'factory', id: rig.id });
      api.load(doc);
      api.toast(t('rigs.loaded', { name: rigName(rig) }));
      dlg.close();
    }

    function renderList() {
      if (state.cat === SAVED) {
        const names = saved().filter((n) => !state.query || n.toLowerCase().includes(state.query));
        list.replaceChildren(...(names.length ? names.map(savedRow) : [el('div', { class: 'empty', text: t('rigs.noneSaved') })]));
        return;
      }
      const shown = rigs().filter(matches);
      list.replaceChildren(...(shown.length ? shown.map((rig) => el('div', { class: 'am-row rig-row', role: 'listitem', 'data-rig': rig.id },
        el('div', { class: 'rig-text' },
          el('span', { class: 'rig-name', text: rigName(rig) }),
          el('span', { class: 'rig-cat', text: catName(rig.cat) })),
        el('div', { class: 'rig-chain' }, ...chips(rig)),
        el('div', { class: 'rig-actions' }, loadButton(rig),
          el('button', { class: 'mbtn rig-load', type: 'button', text: t('rigs.toLibrary'), title: t('rigs.toLibraryTitle'),
            onclick: () => addFactory(rig) })))) : [el('div', { class: 'empty', text: t('rigs.none') })]));
    }

    function render() {
      renderTree();
      renderList();
    }

    return {
      open() {
        state.armed = null;
        render();
        dlg.showModal();
        search.focus();
      },
      /** The engine's library changed. */
      refresh() { if (dlg.open) render(); },
    };
  }

  global.HepRigBrowser = { create };
})(typeof window !== 'undefined' ? window : globalThis);
