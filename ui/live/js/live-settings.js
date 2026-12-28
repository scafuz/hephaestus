/*
 * The settings window of the LIVE console, opened by the gear in the header:
 * vertical tabs for Audio, Show, Language and MIDI. Each tab says what is in
 * use now; the full panels (audio interface, show library, MIDI mapping) open
 * from their tab. The language is picked here directly.
 * Plain script: window.HepLiveSettings.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const TABS = ['audio', 'show', 'lang', 'midi'];

  /**
   * @param {{t: Function, I18n: object, audioLine(): string, showLine(): string,
   *          openAudio(): void, openShows(): void, openMidi(): void}} ctx
   */
  function create(ctx) {
    const { t, I18n } = ctx;
    let tab = 'audio';
    const panel = el('div', { class: 'settings-panel', role: 'tabpanel' });
    const tabs = el('div', { class: 'settings-tabs', role: 'tablist', 'aria-orientation': 'vertical', 'aria-label': t('live.settings') });
    const dlg = el('dialog', { class: 'plate settings-dialog', 'aria-label': t('live.settings') },
      el('div', { class: 'settings-head' },
        el('span', { class: 'etch', text: t('live.settings') }),
        el('span', { class: 'spacer' }),
        el('button', { class: 'mbtn icon', type: 'button', text: '×', 'aria-label': t('live.close'), onclick: () => dlg.close() })),
      el('div', { class: 'settings-body' }, tabs, panel));
    document.body.append(dlg);

    /** Closes this window, then opens a full panel (one modal at a time). */
    const handOff = (openPanel) => () => { dlg.close(); openPanel(); };
    const note = (text) => el('p', { class: 'settings-note', text });
    const action = (text, run) => el('div', { class: 'settings-actions' }, el('button', { class: 'mbtn go', type: 'button', text, onclick: handOff(run) }));

    function language() {
      return I18n.languages().map((l) => el('button', {
        class: 'settings-option' + (l.code === I18n.lang() ? ' on' : ''), type: 'button', role: 'radio', lang: l.code,
        'aria-checked': String(l.code === I18n.lang()), text: l.name,
        onclick: () => {
          if (l.code === I18n.lang()) return;
          I18n.save(l.code);
          const url = new URL(location.href);
          url.searchParams.delete('lang');
          location.replace(url.href);
        },
      }));
    }

    const BODIES = {
      audio: () => [el('div', { class: 'lcd settings-lcd', text: ctx.audioLine() }), note(t('live.settingsAudioNote')), action(t('live.settingsOpenAudio'), ctx.openAudio)],
      show: () => [el('div', { class: 'lcd settings-lcd', text: ctx.showLine() }), note(t('live.newShowHint')), action(t('live.settingsOpenShows'), ctx.openShows)],
      lang: () => [el('span', { class: 'etch section-title', text: t('live.settingsLang') }),
        el('div', { class: 'settings-options', role: 'radiogroup', 'aria-label': t('live.settingsLang') }, ...language()), note(t('live.settingsLangNote'))],
      midi: () => [note(t('live.settingsMidiNote')), action(t('live.settingsOpenMidi'), ctx.openMidi)],
    };

    function render() {
      tabs.replaceChildren(...TABS.map((k) => el('button', {
        class: 'mbtn' + (k === tab ? ' on' : ''), type: 'button', role: 'tab', 'aria-selected': String(k === tab),
        text: t('live.settingsTabs.' + k), onclick: () => { tab = k; render(); },
      })));
      panel.setAttribute('aria-label', t('live.settingsTabs.' + tab));
      panel.replaceChildren(...BODIES[tab]());
    }

    return {
      open() { render(); dlg.showModal(); },
      isOpen: () => dlg.open,
    };
  }

  global.HepLiveSettings = { create };
})(typeof window !== 'undefined' ? window : globalThis);
