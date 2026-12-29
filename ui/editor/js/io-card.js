/*
 * IN and OUT cards of the rig graph (ADR-0007): one per end, bound to an interface
 * port or a stereo pair. A card shows the port names, a picker of the free ports,
 * mono / stereo (icon buttons), its meters and a remove button. An OUT card takes an
 * open end dropped on it (the chain ends there). Plain script: window.HepIoCard.
 */
(function (global) {
  'use strict';

  const { el, levelBar, fixedWidth, dbSamples } = global.HepWidgets;
  const I18n = global.HepI18n;
  const MAX_METERS = 2;
  const END_DRAG = 'text/x-hep-end'; // an open end being dragged to an OUT or a socket
  const SVG_NS = 'http://www.w3.org/2000/svg';

  /** A stroke icon on the 24 grid (one path). */
  function icon(d, size) {
    const svg = document.createElementNS(SVG_NS, 'svg');
    svg.setAttribute('viewBox', '0 0 24 24');
    svg.setAttribute('width', String(size || 16));
    svg.setAttribute('height', String(size || 16));
    svg.setAttribute('aria-hidden', 'true');
    svg.setAttribute('class', 'ico');
    const path = document.createElementNS(SVG_NS, 'path');
    path.setAttribute('d', d);
    svg.append(path);
    return svg;
  }
  const ICON = {
    mono: 'M12 12m-5 0a5 5 0 1 0 10 0a5 5 0 1 0 -10 0',
    stereo: 'M8 12m-5 0a5 5 0 1 0 10 0a5 5 0 1 0 -10 0 M16 12m-5 0a5 5 0 1 0 10 0a5 5 0 1 0 -10 0',
    remove: 'M6 6L18 18 M18 6L6 18',
  };

  const portText = (tag, ports) => tag + (ports.length > 1 ? (ports[0] + 1) + '-' + (ports[1] + 1) : String(ports[0] + 1));

  /**
   * @param {{end: {id, kind, ports}, count: number, names: string[], free: Set<number>, removable: boolean,
   *          warn: string|null, onPort(port: number): void, onWidth(stereo: boolean): void, onRemove(): void,
   *          onConnect(from: string): void}} o
   * @returns {{root: HTMLElement, meters: {port: number, bar: object}[], db: HTMLElement, kind: string}}
   */
  function create(o) {
    const { end } = o;
    const tag = end.kind === 'in' ? 'IN ' : 'OUT ';
    const nameOf = (p) => o.names[p] || tag + (p + 1);
    const label = end.ports.map(nameOf).join(' · ');
    const stereo = end.ports.length > 1;
    const meters = end.ports.slice(0, MAX_METERS).map((p) => ({ port: p, bar: levelBar(10, 52, false) }));
    const db = fixedWidth(el('span', { class: 'mono io-db', text: '−∞' }), dbSamples());
    const fits = (p) => end.ports.every((_, i) => o.free.has(p + i) || end.ports.includes(p + i)) && p + end.ports.length <= o.count;
    const picker = o.count ? el('select', { class: 'lcd io-port', 'aria-label': I18n.t(end.kind === 'in' ? 'io.inputPort' : 'io.outputPort'),
      title: I18n.t('io.portTitle'), onchange: (e) => {
        const port = Number(e.target.value);
        e.target.value = String(end.ports[0]); // shows the port in use until the engine takes the new graph
        o.onPort(port);
      } }, ...Array.from({ length: o.count }, (_, p) => el('option', { value: String(p), text: portText(tag, end.ports.map((q) => p + q - end.ports[0])),
      disabled: !fits(p) && p !== end.ports[0] })))
      : el('span', { class: 'lcd io-port', text: portText(tag, end.ports) });
    if (picker.tagName === 'SELECT') picker.value = String(end.ports[0]);
    const second = end.ports[0] + 1;
    const canStereo = stereo || (second < o.count && o.free.has(second));
    const widthBtn = (s) => el('button', { class: 'mbtn icon io-w' + (s === stereo ? ' on' : ''), type: 'button',
      'aria-label': I18n.t(s ? 'io.stereo' : 'io.mono'), 'aria-pressed': String(s === stereo), disabled: s && !canStereo,
      title: I18n.t(s ? (canStereo ? 'io.stereoTitle' : 'io.stereoBlocked') : 'io.monoTitle'),
      onclick: () => { if (s !== stereo) o.onWidth(s); } }, icon(s ? ICON.stereo : ICON.mono, 14));
    const remove = o.removable ? el('button', { class: 'mbtn icon io-remove', type: 'button', title: I18n.t('io.removeEnd'),
      'aria-label': I18n.t('io.removeEnd'), onclick: () => o.onRemove() }, icon(ICON.remove, 12)) : null;
    const root = el('div', { class: 'io-box brushed io-' + end.kind + (o.warn ? ' warn' : ''), 'data-node': 'end@' + end.id,
      title: o.warn || label },
      el('span', { class: 'io-head' }, el('span', { class: 'etch pp io-label', text: label }), remove || ''),
      picker,
      el('div', { class: 'io-width', role: 'group', 'aria-label': I18n.t('io.width') }, widthBtn(false), widthBtn(true)),
      el('div', { class: 'meters' }, ...meters.map((m) => m.bar.root)), db);
    if (end.kind === 'out') {
      root.ondragover = (e) => {
        if (!e.dataTransfer.types.includes(END_DRAG)) return;
        e.preventDefault();
        root.classList.add('drop');
      };
      root.ondragleave = () => root.classList.remove('drop');
      root.ondrop = (e) => {
        root.classList.remove('drop');
        const from = e.dataTransfer.getData(END_DRAG);
        if (!from) return;
        e.preventDefault();
        o.onConnect(from);
      };
    }
    return { root, meters, db, kind: end.kind };
  }

  global.HepIoCard = { create, icon, ICON, END_DRAG };
})(typeof window !== 'undefined' ? window : globalThis);
