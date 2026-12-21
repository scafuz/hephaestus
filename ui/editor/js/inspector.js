/*
 * Inspector of the selected block: one control per descriptor parameter
 * (knobs for continuous, buttons for enum/bool), grouped as the descriptor
 * says, plus IN/OUT meters, the block's own meters and its CPU cost.
 * Plain script: window.HepInspector.
 */
(function (global) {
  'use strict';

  const { el, levelBar, grBar, fmtDb, control } = global.HepWidgets;

  function formatMeter(m, v) {
    if (m.id === 'midi') return v < 0 ? '—' : noteName(v);
    return v.toFixed(1).replace('-', '−') + (m.unit ? ' ' + m.unit : '');
  }

  /** Channels as the block runs in the graph: config "channels" 2 makes a mono-input block stereo. */
  function channelsText(node, d) {
    const ch = node.config && node.config.channels;
    const ins = ch ? Math.max(d.inputs, ch) : d.inputs;
    const outs = ch ? Math.max(d.outputs, ch) : d.outputs;
    const mode = ch === 2 && d.inputs === 1 ? (d.outputs === 1 ? ' · dual mono' : ' · ingresso stereo') : '';
    return `Canali: ${ins} → ${outs}${mode}`;
  }

  const NOTES = ['C', 'C♯', 'D', 'D♯', 'E', 'F', 'F♯', 'G', 'G♯', 'A', 'A♯', 'B'];
  function noteName(midi) {
    const n = Math.round(midi);
    return NOTES[((n % 12) + 12) % 12] + (Math.floor(n / 12) - 1);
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
      host.replaceChildren(el('div', { class: 'empty', text: 'Seleziona un blocco nel grafo' }));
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
          const txt = el('span', { text: '0.0' });
          return { m, root: el('div', { class: 'mcol' }, bar.root, el('span', { class: 'lab', text: m.name }), txt),
            set(v) { bar.set(v); txt.textContent = v.toFixed(1).replace('-', '−'); } };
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
          el('span', { text: `Tipo: ${d.type} v${d.version}` }),
          ...own.filter((o) => o.m.kind !== 'gainReduction').map((o) => o.root)));

      host.replaceChildren(
        el('div', { class: 'insp-head' },
          el('div', { class: 'screw' }),
          el('div', { class: 'who' }, el('strong', { class: 'etch', text: d.name }), el('span', { class: 'mono', text: `${node.id} · ${d.category}` })),
          el('button', { class: 'mbtn primary', type: 'button', text: 'Editor', title: 'Apri l\'editor del blocco (doppio clic sul blocco)', onclick: () => api.onOpen(node.id) }),
          el('button', { class: 'mbtn', type: 'button', text: 'Rimuovi', onclick: () => api.onRemove(node.id) })),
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

    function update(t) {
      if (!view) return;
      const n = Object.hasOwn(t.nodes, view.nodeId) ? t.nodes[view.nodeId] : null;
      if (!n) return;
      view.inM.set(n.in);
      view.outM.set(n.out);
      view.inDb.textContent = fmtDb(n.in.peak);
      view.outDb.textContent = fmtDb(n.out.peak);
      for (const o of view.own) o.set(n.meters[o.m.id] ?? 0);
      const budget = api.budgetUs();
      const share = budget > 0 ? ` · ${((n.cpu.maxUs / budget) * 100).toFixed(1)} % budget` : '';
      view.cpu.textContent = `CPU media ${n.cpu.meanUs.toFixed(1)} µs · max ${n.cpu.maxUs.toFixed(1)} µs${share}`;
    }

    showEmpty();
    const isShowing = (id, d) => !!view && view.nodeId === id && view.descriptor === d;
    return { show, showEmpty, refreshParams, update, isShowing, current: () => view && view.nodeId };
  }

  global.HepInspector = { create, noteName };
})(typeof window !== 'undefined' ? window : globalThis);
