/*
 * Inspector of the selected block: one control per descriptor parameter
 * (knobs for continuous, buttons for enum/bool), grouped as the descriptor
 * says, the block's files (IR, NAM model: asset slots), plus IN/OUT meters,
 * the block's own meters and its CPU cost.
 * Plain script: window.HepInspector.
 */
(function (global) {
  'use strict';

  const { el, levelBar, grBar, fmtDb, control, channelBadge, channelText, fixedWidth, dbSamples } = global.HepWidgets;
  const I18n = global.HepI18n;
  const { t } = I18n;

  function formatMeter(m, v) {
    if (m.id === 'midi') return v < 0 ? '—' : noteName(v);
    return I18n.num(v, 1) + (m.unit ? ' ' + m.unit : '');
  }

  /** MIDI note → name in the user's language (notes.names: 12 names, space-separated) and octave. */
  function noteName(midi) {
    const n = Math.round(midi);
    return t('notes.names').split(' ')[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 1);
  }

  /**
   * @param {HTMLElement} host
   * @param {{valueOf(node: string, param: string): number, setParam(node: string, param: string, v: number): void,
   *          onRemove(id: string): void, onOpen(id: string): void, budgetUs(): number,
   *          assets(): object[], assetOf(node: string, slot: string): (string|null),
   *          setAsset(node: string, slot: string, id: (string|null)): void,
   *          importAsset(node: string, slot: object, file: File): void,
   *          browseAssets(node: string, slot: object): void, categoryTrail(path: string): string,
   *          presetBar(node: string): ({root: HTMLElement, refresh(): void}|null)}} api
   */
  function create(host, api) {
    let view = null; // { nodeId, controls: Map(paramId → control), meters }

    function showEmpty() {
      view = null;
      host.replaceChildren(el('div', { class: 'empty', text: t('inspector.empty') }));
    }

    /** A mix declares eight branch levels: only those of its branches are shown. */
    function visible(node, d) {
      // A graphic EQ shows the bands of its count, as faders named by frequency.
      if (global.HepGraphicEq.isGeq(node.type)) return global.HepGraphicEq.present(d, api.valueOf(node.id, 'bands'), I18n.num);
      if (node.type !== global.HepGraph.MIX) return d;
      const n = global.HepGraph.branchCount(node);
      return Object.assign({}, d, { params: d.params.filter((p) => {
        const m = /^level_(\d+)$/.exec(p.id);
        return !m || Number(m[1]) <= n;
      }) });
    }

    /** Split / mix: the branch count, add a branch, remove one. */
    function branchBox(node) {
      if (!global.HepGraph.isRouting(node)) return null;
      const n = global.HepGraph.branchCount(node);
      return el('div', { class: 'branches' },
        el('span', { class: 'lab etch', text: t('inspector.branches', { n }) }),
        el('button', { class: 'mbtn primary', type: 'button', text: t('inspector.addBranch'), disabled: n >= global.HepGraph.MAX_BRANCHES,
          onclick: () => api.addBranch(node.id) }),
        ...[...Array(n).keys()].map((b) => el('button', { class: 'mbtn', type: 'button', text: t('inspector.removeBranch', { n: b + 1 }),
          title: t('inspector.removeBranchTitle'), onclick: () => api.removeBranch(node.id, b) })));
    }

    function show(node, shown) {
      if (!node || !shown) return showEmpty();
      const d = visible(node, shown);
      const controls = new Map();
      const sections = [];
      for (const [group, params] of global.Hep.param.groups(d)) {
        if (group) sections.push(el('div', { class: 'insp-group etch', text: group }));
        const grid = el('div', { class: 'knobs' });
        const faders = el('div', { class: 'faders' });
        for (const p of params) {
          const c = control(p, (v) => api.setParam(node.id, p.id, v));
          c.refresh(api.valueOf(node.id, p.id));
          markDriven(c, node, p.id);
          controls.set(p.id, c);
          (p.widget === 'fader' ? faders : grid).append(c.root);
        }
        if (faders.childElementCount) sections.push(faders);
        sections.push(grid);
      }

      const presets = api.presetBar ? api.presetBar(node.id) : null;
      const pickers = (d.assets || []).map((slot) => global.HepAssetPicker.create(slot, {
        assets: () => api.assets(),
        current: () => api.assetOf(node.id, slot.id),
        select: (id) => api.setAsset(node.id, slot.id, id),
        importFile: (file) => api.importAsset(node.id, slot, file),
        browse: () => api.browseAssets(node.id, slot),
        categoryTrail: (path) => api.categoryTrail(path),
      }));

      const inM = levelBar(12, 90, true);
      const outM = levelBar(12, 90, true);
      const inDb = fixedWidth(el('span', { text: '−∞' }), dbSamples());
      const outDb = fixedWidth(el('span', { text: '−∞' }), dbSamples());
      const own = d.meters.map((m) => {
        if (m.kind === 'gainReduction') {
          const bar = grBar(12, 90, m.min);
          const txt = fixedWidth(el('span', { text: I18n.num(0, 1) }), [I18n.num(m.min, 1), I18n.num(-99.9, 1)]);
          return { m, root: el('div', { class: 'mcol' }, bar.root, el('span', { class: 'lab pp', text: m.name }), txt),
            set(v) { bar.set(v); txt.textContent = I18n.num(v, 1); } };
        }
        const txt = fixedWidth(el('span', { class: 'lcd value-meter', text: '—' }),
          m.id === 'midi' ? ['C#-1', 'C#10', '—'] : [formatMeter(m, -9999.9), formatMeter(m, 99999.9)]);
        return { m, root: el('div', { class: 'mcol' }, el('span', { class: 'lab pp', text: m.name }), txt),
          set(v) { txt.textContent = formatMeter(m, v); } };
      });
      const bypassBtn = el('button', { class: 'mbtn bypass-btn', type: 'button', title: t('inspector.bypassTitle'),
        'aria-keyshortcuts': 'B', onclick: () => api.setBypass(node.id, !api.isBypassed(node.id)) });
      const midiBtn = el('button', { class: 'mbtn midi-btn', type: 'button', title: t('inspector.midiTitle'), onclick: () => api.openMidi(node.id) });
      const cpu = el('span', { text: 'CPU —' });
      const chEl = el('span', { class: 'insp-ch' });
      const widthEl = el('div', { class: 'insp-width' });
      const meterBox = el('div', { class: 'lcd insp-meters' },
        el('div', { class: 'bars' },
          el('div', { class: 'mcol' }, inM.root, el('span', { class: 'lab', text: 'IN' }), inDb),
          el('div', { class: 'mcol' }, outM.root, el('span', { class: 'lab', text: 'OUT' }), outDb),
          ...own.filter((o) => o.m.kind === 'gainReduction').map((o) => o.root)),
        el('div', { class: 'info' },
          cpu,
          chEl,
          el('span', { text: t('inspector.type', { type: d.type, version: d.version }) }),
          ...own.filter((o) => o.m.kind !== 'gainReduction').map((o) => o.root)));

      host.replaceChildren(
        el('div', { class: 'insp-head' },
          el('div', { class: 'screw' }),
          el('div', { class: 'who' }, el('strong', { class: 'etch', text: d.name }), el('span', { class: 'mono pp', text: `${node.id} · ${d.categoryName || d.category}` })),
          el('button', { class: 'mbtn primary', type: 'button', text: t('inspector.editor'), title: t('inspector.editorTitle'), onclick: () => api.onOpen(node.id) }),
          el('button', { class: 'mbtn', type: 'button', text: t('inspector.remove'), onclick: () => api.onRemove(node.id) })),
        el('div', { class: 'insp-bypass' }, el('span', { class: 'led' }), bypassBtn, midiBtn,
          el('p', { class: 'sub', style: 'margin:0', text: d.description })),
        widthEl,
        ...[presets && presets.root].filter(Boolean),
        // branchBox is null for blocks that are not split/mix: never print it.
        ...[branchBox(node)].filter(Boolean),
        ...pickers.map((p) => p.root),
        ...sections,
        meterBox);
      view = { nodeId: node.id, descriptor: shown, shape: shapeOf(node), controls, pickers, presets, inM, outM, inDb, outDb, own, cpu, chEl, widthEl, bypassBtn, midiBtn, mods: {} };
      showChannels();
      showBypass();
    }

    /** A hooked parameter: SC badge, highlight. Hooks are made and removed in the block editor only. */
    function markDriven(c, node, paramId) {
      const route = node.sidechain && Object.hasOwn(node.sidechain, paramId) ? node.sidechain[paramId] : null;
      if (!route) return;
      c.root.classList.add('sc-on');
      c.root.append(el('span', { class: 'sc-badge', text: 'SC', title: t('sidechain.inspectorTitle', { source: route.source }) }));
    }

    /** A parameter changed elsewhere (another client, MIDI later): redraw unless being dragged. */
    /** Mono/stereo as the wiring runs the block now (the graph may have changed around it). */
    function showChannels() {
      if (!view || !api.channelsOf) return;
      const info = api.channelsOf(view.nodeId);
      view.chEl.replaceChildren(channelBadge(info), ' ' + t('inspector.channels', { mode: channelText(info) }));
      view.widthEl.replaceChildren(...widthSwitches(view.nodeId));
    }

    /** Ingresso / uscita mono or stereo, where the block can choose (HepGraphWidth). */
    function widthSwitches(nodeId) {
      const w = api.widthOf ? api.widthOf(nodeId) : null;
      if (!w) return [];
      const side = (key, now, canStereo, canMono) => {
        const btn = (stereo) => {
          const on = (now === 'stereo') === stereo;
          const allowed = on || (stereo ? canStereo : canMono);
          return el('button', { class: 'mbtn' + (on ? ' on' : ''), type: 'button', text: t(stereo ? 'width.stereo' : 'width.mono'),
            'aria-pressed': String(on), disabled: !allowed, title: t('width.' + key + (stereo ? 'Stereo' : 'Mono') + (allowed ? '' : 'Blocked')),
            onclick: () => { if (!on) api.setWidth(nodeId, key, stereo); } });
        };
        return el('div', { class: 'insp-width-side' }, el('span', { class: 'lab pp', text: t('width.' + key) }),
          el('div', { class: 'io-width', role: 'group', 'aria-label': t('width.' + key) }, btn(false), btn(true)));
      };
      return [side('input', w.input, w.canStereoIn, true), side('output', w.output, w.canMonoOut, true)];
    }

    function showBypass() {
      if (!view) return;
      const off = api.isBypassed(view.nodeId);
      view.bypassBtn.textContent = off ? t('inspector.bypassed') : t('inspector.active');
      view.bypassBtn.setAttribute('aria-pressed', off ? 'true' : 'false');
      view.bypassBtn.classList.toggle('off', off);
      const n = api.midiCount ? api.midiCount(view.nodeId) : 0;
      view.midiBtn.textContent = n ? t('inspector.midiCount', { n }) : t('inspector.midi');
    }

    function refreshParams() {
      showChannels();
      if (!view) return;
      showBypass();
      for (const p of view.pickers) p.refresh();
      if (view.presets) view.presets.refresh();
      for (const [pid, c] of view.controls) if (!c.isActive()) c.refresh(view.mods[pid] ?? api.valueOf(view.nodeId, pid));
    }

    function update(tele) {
      if (!view) return;
      const n = Object.hasOwn(tele.nodes, view.nodeId) ? tele.nodes[view.nodeId] : null;
      if (!n) return;
      view.inM.set(n.in);
      view.outM.set(n.out);
      view.inDb.textContent = fmtDb(n.in.peak);
      view.outDb.textContent = fmtDb(n.out.peak);
      for (const o of view.own) o.set(n.meters[o.m.id] ?? 0);
      view.mods = n.mods || {};
      for (const [pid, v] of Object.entries(view.mods)) {
        const c = view.controls.get(pid);
        if (c && !c.isActive()) c.refresh(v);
      }
      const budget = api.budgetUs();
      const share = budget > 0 ? ' · ' + t('inspector.cpuShare', { pct: I18n.num((n.cpu.maxUs / budget) * 100, 1) }) : '';
      view.cpu.textContent = t('inspector.cpu', { mean: I18n.num(n.cpu.meanUs, 1), max: I18n.num(n.cpu.maxUs, 1) }) + share;
    }

    showEmpty();
    // Branches change the controls, hooks their badges.
    // A graphic EQ's band count too: it changes the faders.
    const shapeOf = (node) => JSON.stringify([(node && node.config) || {}, Object.keys((node && node.sidechain) || {}),
      node && global.HepGraphicEq.isGeq(node.type) ? api.valueOf(node.id, 'bands') : null]);
    const isShowing = (id, d, node) => !!view && view.nodeId === id && view.descriptor === d && (!node || view.shape === shapeOf(node));
    return { show, showEmpty, refreshParams, update, isShowing, current: () => view && view.nodeId };
  }

  global.HepInspector = { create, noteName };
})(typeof window !== 'undefined' ? window : globalThis);
