/*
 * Inspector of the selected block: one control per descriptor parameter
 * (knobs for continuous, buttons for enum/bool), grouped as the descriptor
 * says, plus IN/OUT meters, the block's own meters and its CPU cost.
 * Plain script: window.HepInspector.
 */
(function (global) {
  'use strict';

  const { el, levelBar, grBar, fmtDb, control } = global.HepWidgets;
  const I18n = global.HepI18n;
  const { t } = I18n;

  function formatMeter(m, v) {
    if (m.id === 'midi') return v < 0 ? '—' : noteName(v);
    return I18n.num(v, 1) + (m.unit ? ' ' + m.unit : '');
  }

  /** Channels as the block runs in the graph: config "channels" 2 makes a mono-input block stereo. */
  function channelsText(node, d) {
    const ch = node.config && node.config.channels;
    const ins = ch ? Math.max(d.inputs, ch) : d.inputs;
    const outs = ch ? Math.max(d.outputs, ch) : d.outputs;
    const mode = ch === 2 && d.inputs === 1 ? t(d.outputs === 1 ? 'inspector.dualMono' : 'inspector.stereoInput') : '';
    return t('inspector.channels', { inputs: ins, outputs: outs }) + (mode ? ' · ' + mode : '');
  }

  /** MIDI note → name in the user's language (notes.names: 12 names, space-separated) and octave. */
  function noteName(midi) {
    const n = Math.round(midi);
    return t('notes.names').split(' ')[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 1);
  }

  /**
   * @param {HTMLElement} host
   * @param {{valueOf(node: string, param: string): number, setParam(node: string, param: string, v: number): void,
   *          onRemove(id: string): void, onOpen(id: string): void, budgetUs(): number}} api
   */
  function create(host, api) {
    let view = null; // { nodeId, controls: Map(paramId → control), meters }

    function showEmpty() {
      view = null;
      host.replaceChildren(el('div', { class: 'empty', text: t('inspector.empty') }));
    }

    function show(node, d) {
      if (!node || !d) return showEmpty();
      const controls = new Map();
      const sections = [];
      for (const [group, params] of global.Hep.param.groups(d)) {
        if (group) sections.push(el('div', { class: 'insp-group etch', text: group }));
        const grid = el('div', { class: 'knobs' });
        for (const p of params) {
          const c = control(p, (v) => api.setParam(node.id, p.id, v));
          c.refresh(api.valueOf(node.id, p.id));
          controls.set(p.id, c);
          grid.append(c.root);
        }
        sections.push(grid);
      }

      const inM = levelBar(12, 90, true);
      const outM = levelBar(12, 90, true);
      const inDb = el('span', { text: '−∞' });
      const outDb = el('span', { text: '−∞' });
      const own = d.meters.map((m) => {
        if (m.kind === 'gainReduction') {
          const bar = grBar(12, 90, m.min);
          const txt = el('span', { text: I18n.num(0, 1) });
          return { m, root: el('div', { class: 'mcol' }, bar.root, el('span', { class: 'lab', text: m.name }), txt),
            set(v) { bar.set(v); txt.textContent = I18n.num(v, 1); } };
        }
        const txt = el('span', { class: 'lcd value-meter', text: '—' });
        return { m, root: el('div', { class: 'mcol' }, el('span', { class: 'lab', text: m.name }), txt),
          set(v) { txt.textContent = formatMeter(m, v); } };
      });
      const cpu = el('span', { text: 'CPU —' });
      const meterBox = el('div', { class: 'lcd insp-meters' },
        el('div', { class: 'bars' },
          el('div', { class: 'mcol' }, inM.root, el('span', { class: 'lab', text: 'IN' }), inDb),
          el('div', { class: 'mcol' }, outM.root, el('span', { class: 'lab', text: 'OUT' }), outDb),
          ...own.filter((o) => o.m.kind === 'gainReduction').map((o) => o.root)),
        el('div', { class: 'info' },
          cpu,
          el('span', { text: channelsText(node, d) }),
          el('span', { text: t('inspector.type', { type: d.type, version: d.version }) }),
          ...own.filter((o) => o.m.kind !== 'gainReduction').map((o) => o.root)));

      host.replaceChildren(
        el('div', { class: 'insp-head' },
          el('div', { class: 'screw' }),
          el('div', { class: 'who' }, el('strong', { class: 'etch', text: d.name }), el('span', { class: 'mono', text: `${node.id} · ${d.categoryName || d.category}` })),
          el('button', { class: 'mbtn primary', type: 'button', text: t('inspector.editor'), title: t('inspector.editorTitle'), onclick: () => api.onOpen(node.id) }),
          el('button', { class: 'mbtn', type: 'button', text: t('inspector.remove'), onclick: () => api.onRemove(node.id) })),
        el('p', { class: 'sub', style: 'margin:0', text: d.description }),
        ...sections,
        meterBox);
      view = { nodeId: node.id, descriptor: d, controls, inM, outM, inDb, outDb, own, cpu };
    }

    /** A parameter changed elsewhere (another client, MIDI later): redraw unless being dragged. */
    function refreshParams() {
      if (!view) return;
      for (const [pid, c] of view.controls) if (!c.isActive()) c.refresh(api.valueOf(view.nodeId, pid));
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
      const budget = api.budgetUs();
      const share = budget > 0 ? ' · ' + t('inspector.cpuShare', { pct: I18n.num((n.cpu.maxUs / budget) * 100, 1) }) : '';
      view.cpu.textContent = t('inspector.cpu', { mean: I18n.num(n.cpu.meanUs, 1), max: I18n.num(n.cpu.maxUs, 1) }) + share;
    }

    showEmpty();
    const isShowing = (id, d) => !!view && view.nodeId === id && view.descriptor === d;
    return { show, showEmpty, refreshParams, update, isShowing, current: () => view && view.nodeId };
  }

  global.HepInspector = { create, noteName };
})(typeof window !== 'undefined' ? window : globalThis);
