/*
 * The rig in the header: which rig plays (factory or one of yours) and
 * whether it changed, arrows to step to the previous or next rig (pressed
 * twice when the changes are not saved), Save (overwrites your rig) and
 * Save as (a name typed in place, no browser dialog). The logic is in
 * rig-session.js; the library dialog is rig-browser.js.
 * Plain script: window.HepRigBar.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const S = global.HepRigSession;
  const R = global.HepRigModel;
  const I18n = global.HepI18n;
  const { t } = I18n;
  const CONFIRM_MS = 3000;
  const MAX_NAME = 64;
  const STORE_KEY = 'hep.rig.current'; // { rig, graphName }: which rig the engine's graph is, across page reloads

  function remembered(storage) {
    try { return JSON.parse(storage.getItem(STORE_KEY) || 'null'); } catch { return null; }
  }
  function remember(storage, rig, graphName) {
    try { storage.setItem(STORE_KEY, JSON.stringify({ rig, graphName })); } catch { /* storage off: the name still identifies most rigs */ }
  }

  const arrow = (d) => el('span', { 'aria-hidden': 'true', text: d < 0 ? '◀' : '▶' });
  // Save and save as: icons with a tooltip (a floppy; with a plus for a new name).
  const SAVE_ICON = 'M5 3H16L21 8V21H3V3H5Z M7 3V8H15V3 M7 21V14H17V21';
  const SAVE_AS_ICON = SAVE_ICON + ' M19 1V7 M16 4H22';
  function icon(d) {
    const ns = 'http://www.w3.org/2000/svg';
    const svg = document.createElementNS(ns, 'svg');
    for (const [k, v] of [['viewBox', '0 0 24 24'], ['width', '20'], ['height', '20'], ['fill', 'none'], ['stroke', 'currentColor'],
      ['stroke-width', '1.8'], ['stroke-linejoin', 'round'], ['stroke-linecap', 'round'], ['aria-hidden', 'true']]) svg.setAttribute(k, v);
    const path = document.createElementNS(ns, 'path');
    path.setAttribute('d', d);
    svg.append(path);
    return svg;
  }

  /**
   * @param {{client: object, catalog(): Map, graph(): (object|null), load(doc: object): void,
   *          openLibrary(): void, toast(text: string): void, describeError(e: any): string, storage?: Storage}} api
   */
  function create(api) {
    const factory = () => global.HepFactoryRigs || [];
    const storage = api.storage || global.localStorage;
    const graphName = () => (api.graph() && api.graph().name) || '';
    /** The rig plays and its values are the reference: remembered for the next page load. */
    function settle() {
      state.base = print();
      remember(storage, state.current, graphName());
    }
    const nameOf = (rig) => (I18n.has('rigs.names.' + rig.id) ? t('rigs.names.' + rig.id) : rig.id);
    const state = { current: null, base: null, pending: false, known: false, armed: null, armedAt: 0, overwrite: null };

    const sub = el('small', { text: '—' });
    const name = el('strong', { text: '—' });
    const lcd = el('button', { class: 'lcd rig-lcd', type: 'button', title: t('rigbar.libraryTitle'), onclick: () => api.openLibrary() }, sub, name);
    const prev = el('button', { class: 'mbtn icon rig-step', type: 'button', title: t('rigbar.prev'), 'aria-label': t('rigbar.prev'), onclick: () => go(-1) }, arrow(-1));
    const next = el('button', { class: 'mbtn icon rig-step', type: 'button', title: t('rigbar.next'), 'aria-label': t('rigbar.next'), onclick: () => go(1) }, arrow(1));
    const field = el('input', { class: 'lcd rig-name-field', type: 'text', maxlength: String(MAX_NAME), placeholder: t('rigbar.namePlaceholder'),
      'aria-label': t('rigbar.name'), onkeydown: (e) => { if (e.key === 'Enter') commitAs(); if (e.key === 'Escape') closeAs(); },
      oninput: () => { state.overwrite = null; okBtn.textContent = t('rigbar.ok'); } });
    const okBtn = el('button', { class: 'mbtn primary', type: 'button', text: t('rigbar.ok'), onclick: commitAs });
    const pop = el('div', { class: 'plate rig-save-pop', hidden: true, role: 'dialog', 'aria-label': t('rigbar.saveAs') },
      el('span', { class: 'etch', text: t('rigbar.saveAs') }), field, okBtn,
      el('button', { class: 'mbtn', type: 'button', text: t('rigbar.cancel'), onclick: closeAs }));
    const saveBtn = el('button', { class: 'mbtn icon', type: 'button', 'aria-label': t('rigbar.save'), onclick: save }, icon(SAVE_ICON));
    const saveAsBtn = el('button', { class: 'mbtn icon go', type: 'button', 'aria-label': t('rigbar.saveAs'), title: t('rigbar.saveAsTitle'), onclick: openAs }, icon(SAVE_AS_ICON));
    const nav = el('div', { class: 'rig-nav' }, lcd, prev, next, pop);
    const buttons = [saveBtn, saveAsBtn];

    const fail = (e) => api.toast(t('rigs.libraryFailed', { message: api.describeError(e) }));
    const print = () => {
      const g = api.graph();
      return g ? S.fingerprint(g, (n, p) => api.client.valueOf(n, p), (n) => api.client.isBypassed(n)) : null;
    };
    const dirty = () => !!api.graph() && api.graph().nodes.length > 0 && state.base !== null && print() !== state.base;
    const displayName = (rig) => (!rig ? '' : rig.kind === 'saved' ? rig.name : nameOf(factory().find((r) => r.id === rig.id) || { id: rig.id }));

    function lineOf(rig) {
      if (!rig) return t('rigbar.untitled');
      if (rig.kind === 'saved') return t('rigbar.mine');
      const f = factory().find((r) => r.id === rig.id);
      const cat = f && I18n.has('rigs.categories.' + f.cat) ? t('rigs.categories.' + f.cat) : '';
      return t('rigbar.factory') + (cat ? ' · ' + cat : '');
    }

    function render() {
      const changed = dirty();
      const g = api.graph();
      const shown = displayName(state.current) || (g && g.name) || t('header.untitled');
      name.textContent = shown.toUpperCase() + (changed ? ' *' : '');
      sub.textContent = armedNow() ? t('rigbar.confirmStep') : lineOf(state.current) + (changed ? ' · ' + t('rigbar.changed') : '');
      lcd.classList.toggle('changed', changed);
      lcd.classList.toggle('armed', armedNow());
      saveBtn.title = state.current && state.current.kind === 'saved' ? t('rigbar.saveTitle', { name: state.current.name }) : t('rigbar.saveAsTitle');
    }

    const armedNow = () => state.armed !== null && Date.now() - state.armedAt < CONFIRM_MS;

    /** A rig was loaded (header arrows or library): its values become the reference once the graph arrives. */
    function loaded(rig) {
      state.current = rig;
      state.pending = true;
      state.known = true;
      render();
    }

    // Marked before loading: the engine's graph can arrive before the request settles.
    function loadRig(rig) {
      const before = { current: state.current, pending: state.pending };
      const undo = () => { state.current = before.current; state.pending = before.pending; render(); };
      if (rig.kind === 'saved') {
        loaded(rig);
        api.client.loadRig(rig.name).catch((e) => { undo(); fail(e); });
        return;
      }
      const f = factory().find((r) => r.id === rig.id);
      let doc;
      try {
        doc = R.build(f, api.catalog(), global.HepFactoryPresets || {}, nameOf(f));
      } catch (e) {
        api.toast(t('rigs.broken', { reason: e.message }));
        return;
      }
      loaded(rig);
      api.load(doc);
    }

    function go(dir) {
      const target = S.step(state.current, factory(), api.client.rigs(), dir);
      if (!target) return;
      if (dirty() && !(armedNow() && state.armed === dir)) {
        state.armed = dir;
        state.armedAt = Date.now();
        render();
        setTimeout(() => { if (state.armed === dir) { state.armed = null; render(); } }, CONFIRM_MS);
        return;
      }
      state.armed = null;
      loadRig(target);
    }

    function saveAs(n) {
      return api.client.saveRig(n).then(() => {
        state.current = { kind: 'saved', name: n };
        settle();
        api.toast(t('rigs.savedToast', { name: n }));
        render();
      }, fail);
    }

    function save() {
      if (state.current && state.current.kind === 'saved') return saveAs(state.current.name);
      return openAs();
    }

    function openAs() {
      pop.hidden = false;
      state.overwrite = null;
      okBtn.textContent = t('rigbar.ok');
      field.value = displayName(state.current) || (api.graph() && api.graph().name) || '';
      field.focus();
      field.select();
    }
    function closeAs() { pop.hidden = true; }

    function commitAs() {
      const n = field.value.trim();
      if (!n || n.length > MAX_NAME || /[\u0000-\u001f\u007f]/.test(n)) return api.toast(t('rigbar.badName', { max: MAX_NAME }));
      const mine = state.current && state.current.kind === 'saved' && state.current.name === n;
      if (!mine && api.client.rigs().includes(n) && state.overwrite !== n) {
        state.overwrite = n;
        okBtn.textContent = t('rigbar.overwrite');
        return;
      }
      closeAs();
      saveAs(n);
    }

    /** Every graph from the engine: the reference after a load; the first one tells which rig plays. */
    function onGraph() {
      const g = api.graph();
      if (!g) return;
      if (!state.known) {
        state.known = true;
        const kept = remembered(storage);
        // The library may arrive after the graph: a remembered rig is trusted while the graph keeps its name.
        const same = kept && kept.rig && kept.graphName === graphName();
        state.current = same ? kept.rig : S.identify(graphName(), factory(), api.client.rigs(), nameOf);
        state.base = print();
      }
      if (state.pending) {
        state.pending = false;
        settle();
      }
      render();
    }

    /** A rig loaded from the library dialog. */
    function fromLibrary(rig) { loaded(rig); }

    /** The engine's library arrived or changed: an unknown graph may now be one of your rigs. */
    function onRigs() {
      if (state.known && !state.current) state.current = S.identify(graphName(), factory(), api.client.rigs(), nameOf);
      render();
    }

    return { nav, buttons, render, onGraph, onRigs, fromLibrary };
  }

  global.HepRigBar = { create };
})(typeof window !== 'undefined' ? window : globalThis);
