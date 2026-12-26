/*
 * The Shows dialog of Hephaestus LIVE: the shows saved in this app's library
 * (its own folder, never the RIG's rigs), to open or delete, and New show.
 * Plain script: window.HepLiveShows.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;

  /** @param {{client: object, t: Function, toast(text: string): void, report(e: object): void, newShow(): Promise<void>}} api */
  function create(api) {
    const { client, t } = api;
    const list = el('div', { class: 'shows-list', role: 'list' });
    const dlg = el('dialog', { class: 'plate save-dialog shows-dialog', 'aria-label': t('live.shows') },
      el('div', { class: 'shows-head' }, el('span', { class: 'etch section-title', text: t('live.shows') }),
        el('button', { class: 'mbtn', type: 'button', text: t('live.cancel'), onclick: () => dlg.close() })),
      list,
      el('p', { class: 'side-empty', text: t('live.newShowHint') }),
      el('div', { class: 'save-buttons' },
        el('button', { class: 'mbtn go', type: 'button', text: t('live.newShow'), onclick: () => { dlg.close(); api.newShow(); } })));
    document.body.append(dlg);

    async function openShow(name) {
      try {
        await client.loadRig(name);
        dlg.close();
        api.toast(t('live.opened', { name }));
      } catch (e) { api.report(e); }
    }

    // Two clicks: the first turns the button into "Delete?".
    function removeButton(name) {
      const b = el('button', { class: 'mbtn danger', type: 'button', text: t('live.remove') });
      b.onclick = async () => {
        if (!b.dataset.sure) {
          b.dataset.sure = '1';
          b.textContent = t('live.removeSure');
          return;
        }
        try {
          await client.removeRig(name);
          api.toast(t('live.removed', { name }));
        } catch (e) { api.report(e); }
      };
      return b;
    }

    function render() {
      if (!dlg.open) return;
      const names = client.rigs();
      list.replaceChildren(...(names.length ? names.map((name) => el('div', { class: 'shows-row', role: 'listitem' },
        el('span', { class: 'name', text: name }),
        el('button', { class: 'mbtn', type: 'button', text: t('live.open'), onclick: () => openShow(name) }),
        removeButton(name))) : [el('p', { class: 'side-empty', text: t('live.showsEmpty') })]));
    }

    return {
      open() { dlg.showModal(); render(); },
      refresh: render,
    };
  }

  global.HepLiveShows = { create };
})(typeof window !== 'undefined' ? window : globalThis);
