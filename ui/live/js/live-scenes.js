/*
 * The scene list of the LIVE header: the ☰ button opens it under the header.
 * Tapping a scene picks it and shows its setup (faders open or closed, mutes,
 * how many values GO would change); GO, here or in the header, loads the
 * picked scene and closes the list. With nothing picked GO goes to the next one.
 * Plain script: window.HepLiveScenes.
 */
(function (global) {
  'use strict';

  const S = global.HepLiveShow;
  const E = global.HepLiveEdit;
  const { el } = global.HepWidgets;

  /**
   * @param {HTMLElement} root the popover box (hidden until open)
   * @param {HTMLElement} toggle the ☰ button
   * @param {{t: Function, show(): object|null, valueOf(node: string, param: string): number,
   *          recall(index: number): void, changed(): void}} ctx
   */
  function create(root, toggle, ctx) {
    const { t } = ctx;
    let isOpen = false;
    let picked = null;

    const snapshots = () => (ctx.show() && ctx.show().snapshots) || [];

    function row(snap, i, current) {
      const inUse = i === current;
      const ready = i === picked;
      const tag = inUse ? t('live.sceneInUse') : ready ? t('live.sceneReady') : '';
      return el('button', { class: 'scene-row' + (inUse ? ' in-use' : '') + (ready ? ' ready' : ''), type: 'button', 'aria-pressed': String(ready),
        onclick: () => pick(i) },
      el('span', { class: 'n', text: String(i + 1).padStart(2, '0') }),
      el('span', { class: 'name', text: snap.name }),
      el('span', { class: 'tag', text: tag }));
    }

    function previewLines(show, snap) {
      const s = S.sceneSummary(show, snap, ctx.valueOf);
      const muted = s.muted.map((id) => E.labelOf(show, id, t).name).join(', ');
      const line = (k, v) => el('span', { class: 'pv-line' }, el('b', { text: k }), ' ', v);
      return [
        line(t('live.sceneFaders'), t('live.sceneFadersLine', { open: s.open, closed: s.closed })),
        line(t('live.sceneMute'), muted || t('live.sceneMuteNone')),
        line(t('live.sceneChanges'), t('live.sceneChangesLine', { n: s.changes })),
      ];
    }

    function render() {
      root.hidden = !isOpen;
      toggle.setAttribute('aria-expanded', String(isOpen));
      toggle.classList.toggle('on', isOpen);
      if (!isOpen) return;
      const show = ctx.show();
      const snaps = snapshots();
      const snap = picked === null ? null : snaps[picked];
      root.replaceChildren(
        el('div', { class: 'scene-list' },
          el('span', { class: 'etch', text: t('live.scenesHead', { name: (show && show.name) || t('live.untitled') }) }),
          ...snaps.map((x, i) => row(x, i, show.current))),
        el('div', { class: 'scene-preview' },
          el('span', { class: 'etch', text: t('live.scenePreview') }),
          el('div', { class: 'lcd pv' }, el('strong', { text: snap ? String(picked + 1).padStart(2, '0') + ' · ' + snap.name : '—' }),
            ...(snap ? previewLines(show, snap) : [])),
          el('span', { class: 'pv-hint', text: snap ? t('live.sceneHintGo') : t('live.sceneHint') }),
          el('span', { class: 'spacer' }),
          el('div', { class: 'pv-buttons' },
            el('button', { class: 'mbtn', type: 'button', text: t('live.close'), onclick: close }),
            el('button', { class: 'mbtn go', type: 'button', text: t('live.go'), disabled: snap ? null : true, onclick: go }))));
    }

    function pick(i) {
      picked = i === picked ? null : i;
      render();
      ctx.changed();
    }

    function open() { isOpen = true; render(); }
    function close() { isOpen = false; render(); }

    /** Loads the picked scene (or the next one) and closes the list. */
    function go() {
      const show = ctx.show();
      if (!show) return;
      const index = picked === null ? show.current + 1 : picked;
      picked = null;
      isOpen = false;
      render();
      ctx.changed();
      ctx.recall(index);
    }

    /** A new show or snapshot list: a pick that no longer exists is dropped. */
    function refresh() {
      if (picked !== null && picked >= snapshots().length) picked = null;
      render();
    }

    toggle.onclick = () => (isOpen ? close() : open());
    return { go, refresh, close, picked: () => picked };
  }

  global.HepLiveScenes = { create };
})(typeof window !== 'undefined' ? window : globalThis);
