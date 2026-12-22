/*
 * Rig library: the factory rigs (ui/rigs/) by category, searchable; loading
 * one replaces the whole graph (asked twice when the graph has blocks).
 * Plain script: window.HepRigBrowser.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const R = global.HepRigModel;
  const I18n = global.HepI18n;
  const { t } = I18n;
  const ALL = '*';
  const CONFIRM_MS = 3000;

  const rigName = (rig) => (I18n.has('rigs.names.' + rig.id) ? t('rigs.names.' + rig.id) : rig.id);
  const catName = (cat) => (cat === ALL ? t('rigs.all') : I18n.has('rigs.categories.' + cat) ? t('rigs.categories.' + cat) : cat);

  /**
   * @param {{catalog(): Map, graph(): object|null, load(doc: object): void, toast(text: string): void}} api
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
    dlg.append(
      el('div', { class: 'am-head' }, el('div', { class: 'screw' }), el('strong', { class: 'etch', text: t('rigs.title') }), search,
        el('button', { class: 'mbtn', type: 'button', text: t('files.close'), onclick: () => dlg.close() })),
      el('div', { class: 'am-body' }, tree, list));

    const matches = (rig) => {
      if (state.cat !== ALL && rig.cat !== state.cat) return false;
      if (!state.query) return true;
      const text = [rigName(rig), catName(rig.cat), ...R.summary(rig).flat().map(blockName)].join(' ').toLowerCase();
      return state.query.split(/\s+/).every((w) => text.includes(w));
    };

    function renderTree() {
      const cats = [...new Set(rigs().map((r) => r.cat))];
      const count = (c) => (c === ALL ? rigs().length : rigs().filter((r) => r.cat === c).length);
      tree.replaceChildren(...[ALL, ...cats].map((c) => el('button', {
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
      api.load(doc);
      api.toast(t('rigs.loaded', { name: rigName(rig) }));
      dlg.close();
    }

    function renderList() {
      const shown = rigs().filter(matches);
      list.replaceChildren(...(shown.length ? shown.map((rig) => el('div', { class: 'am-row rig-row', role: 'listitem', 'data-rig': rig.id },
        el('div', { class: 'rig-text' },
          el('span', { class: 'rig-name', text: rigName(rig) }),
          el('span', { class: 'rig-cat', text: catName(rig.cat) })),
        el('div', { class: 'rig-chain' }, ...chips(rig)),
        loadButton(rig))) : [el('div', { class: 'empty', text: t('rigs.none') })]));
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
    };
  }

  global.HepRigBrowser = { create };
})(typeof window !== 'undefined' ? window : globalThis);
