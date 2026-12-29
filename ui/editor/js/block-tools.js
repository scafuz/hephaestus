/*
 * The tools of one block in the full-page block editor, beside its parameters: power
 * (bypass), MIDI, remove, input / output mono-stereo, the assets it loads (IR, NAM) and,
 * for a split or mix, its branches. Buttons are icons with a tooltip.
 * Plain script: window.HepBlockTools.
 */
(function (global) {
  'use strict';

  const { el, channelBadge, channelText } = global.HepWidgets;
  const I18n = global.HepI18n;
  const { t } = I18n;
  const G = () => global.HepGraph;
  const SVG_NS = 'http://www.w3.org/2000/svg';
  const ICON = {
    power: 'M12 3V12 M6.3 7.2A8 8 0 1 0 17.7 7.2',
    midi: 'M12 12m-9 0a9 9 0 1 0 18 0a9 9 0 1 0 -18 0 M8 10h.01 M12 8h.01 M16 10h.01 M9 14h.01 M15 14h.01',
    trash: 'M4 7H20 M9 7V4H15V7 M6 7L7 20H17L18 7',
    close: 'M6 6L18 18 M18 6L6 18',
    plus: 'M12 5V19 M5 12H19',
  };

  /** A stroke icon on the 24 grid. */
  function icon(name, size) {
    const svg = document.createElementNS(SVG_NS, 'svg');
    svg.setAttribute('viewBox', '0 0 24 24');
    svg.setAttribute('width', String(size || 18));
    svg.setAttribute('height', String(size || 18));
    svg.setAttribute('aria-hidden', 'true');
    svg.setAttribute('class', 'ico');
    const path = document.createElementNS(SVG_NS, 'path');
    path.setAttribute('d', ICON[name]);
    svg.append(path);
    return svg;
  }

  // Branches and assets change what the tools show: a new shape rebuilds them.
  const shapeOf = (node) => JSON.stringify([(node && node.config) || {}, (node && node.assets) || {}]);

  /** An icon button: the tooltip and the accessible name say what it does. */
  const iconBtn = (name, title, onclick, cls) => el('button', { class: 'mbtn icon ' + (cls || ''), type: 'button', title, 'aria-label': title, onclick }, icon(name));

  /**
   * @param {{isBypassed(n: string): boolean, setBypass(n: string, on: boolean): void, openMidi(n: string): void,
   *          midiCount(n: string): number, remove(n: string): void, channelsOf(n: string): object,
   *          widthOf(n: string): (object|null), setWidth(n: string, side: string, stereo: boolean): void,
   *          addBranch(n: string): void, removeBranch(n: string, b: number): void,
   *          assets(): object[], assetOf(n: string, slot: string): (string|null), setAsset(n: string, slot: string, id: string): void,
   *          importAsset(n: string, slot: object, file: File): void, browseAssets(n: string, slot: object): void,
   *          categoryTrail(path: string): string, feedable(n: string): object[], ports(): {count: number, names: string[]},
 *          feed(to: string, port: (number|null)): void, openSources(to: string): object[], feedFrom(to: string, from: string): void}} api
   */
  function create(api) {
    /** The tools of `node` (descriptor `d`): head buttons, a body section, and refresh(). */
    function build(node, d) {
      const id = node.id;
      const power = iconBtn('power', t('inspector.bypassTitle'), () => api.setBypass(id, !api.isBypassed(id)), 'power');
      power.setAttribute('aria-keyshortcuts', 'B');
      const midi = iconBtn('midi', t('inspector.midiTitle'), () => api.openMidi(id), 'midi');
      const midiCount = el('span', { class: 'count' });
      midi.append(midiCount);
      const remove = iconBtn('trash', t('inspector.remove'), () => api.remove(id), 'danger');
      const ch = el('span', { class: 'insp-ch' });
      const width = el('div', { class: 'insp-width' });
      const pickers = (d.assets || []).map((slot) => global.HepAssetPicker.create(slot, {
        assets: () => api.assets(),
        current: () => api.assetOf(id, slot.id),
        select: (a) => api.setAsset(id, slot.id, a),
        importFile: (file) => api.importAsset(id, slot, file),
        browse: () => api.browseAssets(id, slot),
        categoryTrail: (path) => api.categoryTrail(path),
      }));
      const inputs = el('div', { class: 'be-inputs' });
      const body = el('div', { class: 'be-tools' }, el('div', { class: 'be-tools-row' }, ch, width), branchBox(node) || '', inputs, ...pickers.map((p) => p.root));

      function refresh() {
        const off = api.isBypassed(id);
        power.classList.toggle('off', off);
        power.setAttribute('aria-pressed', String(!off));
        power.title = (off ? t('inspector.bypassed') : t('inspector.active')) + ' · ' + t('inspector.bypassTitle');
        const n = api.midiCount(id);
        midiCount.textContent = n ? String(n) : '';
        const info = api.channelsOf(id);
        ch.replaceChildren(channelBadge(info), ' ' + t('inspector.channels', { mode: channelText(info) }));
        width.replaceChildren(...widthSwitches(id));
        for (const p of pickers) p.refresh();
        inputs.replaceChildren(...inputPickers(id));
      }
      refresh();
      // A split or mix has no bypass: the engine passes its branches through anyway.
      return { head: G().isRouting(node) ? [midi, remove] : [power, midi, remove], body, refresh, shape: shapeOf(node) };
    }

    /** Split / mix: the branch count, add a branch, remove one. */
    function branchBox(node) {
      if (!G().isRouting(node)) return null;
      const n = G().branchCount(node);
      return el('div', { class: 'branches' },
        el('span', { class: 'lab etch', text: t('inspector.branches', { n }) }),
        el('button', { class: 'mbtn icon', type: 'button', title: t('inspector.addBranch'), 'aria-label': t('inspector.addBranch'),
          disabled: n >= G().MAX_BRANCHES, onclick: () => api.addBranch(node.id) }, icon('plus', 16)),
        ...[...Array(n).keys()].map((b) => el('button', { class: 'mbtn', type: 'button', text: t('inspector.removeBranch', { n: b + 1 }),
          title: t('inspector.removeBranchTitle'), onclick: () => api.removeBranch(node.id, b) })));
    }

    /** A picker per input wired by choice (a vocoder's voice, a free mix branch): which interface input feeds it. */
    function inputPickers(id) {
      const list = api.feedable(id);
      if (!list.length) return [];
      const { count, names } = api.ports();
      const portName = (p) => 'IN ' + (p + 1) + (names[p] ? ' · ' + names[p] : '');
      const row = (f) => {
        const label = f.kind === 'aux' ? f.name : t('graph.branch', { n: f.branch + 1 });
        const src = f.source;
        // Open ends (a split's free branch, a chain leading nowhere) close the graph into a parallel.
        const ends = f.kind === 'branch' ? api.openSources(f.to) : [];
        if (src && src.kind === 'block' && !ends.some((o) => o.from === src.from)) ends.unshift({ from: src.from, node: src.id, branch: null });
        const endName = (o) => (o.branch === null ? o.node : o.node + ' · ' + t('graph.branch', { n: o.branch + 1 }));
        const select = el('select', { class: 'lcd asset-select', 'aria-label': label, title: t('graph.inputTitle'),
          onchange: (e) => {
            const v = e.target.value;
            if (v.startsWith('e:')) api.feedFrom(f.to, v.slice(2));
            else api.feed(f.to, v === '' ? null : Number(v.slice(2)));
          } },
          el('option', { value: '', text: t('graph.noInput') }),
          el('optgroup', { label: t('graph.interfaceInputs') }, ...Array.from({ length: count }, (_, p) => el('option', { value: 'p:' + p, text: portName(p) }))),
          ends.length ? el('optgroup', { label: t('graph.openEnds') }, ...ends.map((o) => el('option', { value: 'e:' + o.from, text: endName(o) }))) : '');
        select.value = !src ? '' : src.kind === 'in' ? 'p:' + src.port : 'e:' + src.from;
        return el('label', { class: 'be-input' }, el('span', { class: 'lab etch', text: label }), select);
      };
      return [el('span', { class: 'lab etch be-inputs-title', text: t('graph.inputs') }), ...list.map(row)];
    }

    /** Input / output mono or stereo, where the block can choose (HepGraphWidth). */
    function widthSwitches(id) {
      const w = api.widthOf(id);
      if (!w) return [];
      const side = (key, now, canStereo) => {
        const btn = (stereo) => {
          const on = (now === 'stereo') === stereo;
          const allowed = on || !stereo || canStereo;
          return el('button', { class: 'mbtn' + (on ? ' on' : ''), type: 'button', text: t(stereo ? 'width.stereo' : 'width.mono'),
            'aria-pressed': String(on), disabled: !allowed, title: t('width.' + key + (stereo ? 'Stereo' : 'Mono') + (allowed ? '' : 'Blocked')),
            onclick: () => { if (!on) api.setWidth(id, key, stereo); } });
        };
        return el('div', { class: 'insp-width-side' }, el('span', { class: 'lab pp', text: t('width.' + key) }),
          el('div', { class: 'io-width', role: 'group', 'aria-label': t('width.' + key) }, btn(false), btn(true)));
      };
      return [side('input', w.input, w.canStereoIn), side('output', w.output, w.canMonoOut)];
    }

    return { build };
  }

  global.HepBlockTools = { create, icon, shapeOf };
})(typeof window !== 'undefined' ? window : globalThis);
