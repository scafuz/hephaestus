/*
 * Signal graph view: input ports → blocks in columns → output ports, with
 * SVG cables. A library block dropped on a cable is inserted there; a block
 * of the graph dropped on a cable moves there. Split and mix (parallel
 * routing) show one cable per branch.
 * Plain script: window.HepGraphView.
 */
(function (global) {
  'use strict';

  const { el, levelBar, grBar, fmtDb, channelBadge } = global.HepWidgets;
  const G = global.HepGraph;
  const SVG = 'http://www.w3.org/2000/svg';
  const I18n = global.HepI18n;
  const DRAG_TYPE = 'text/x-hep-type';   // a library block being dragged
  const NODE_DRAG = 'text/x-hep-node';   // a block of the graph being moved
  const MAX_IO_METERS = 4;
  const COL_W = 124 + 44;  // block width + column gap (editor.css)
  const IO_W = 84 + 44;
  const ROW_GAP = 34;      // .graph-grid row gap (editor.css)
  const RETURN_INSET = 14;
  const STEREO_GAP = 2.5;  // px between the centre of a stereo cable and each of its two lines

  /** Splits column elements into rows that fit `width` (at least two per row). */
  function chunkRows(items, width) {
    const rows = [];
    let row = [];
    let used = 0;
    for (const it of items) {
      if (row.length >= 2 && used + it.w > width) {
        rows.push(row);
        row = [];
        used = 0;
      }
      row.push(it.el);
      used += it.w;
    }
    if (row.length) rows.push(row);
    return rows;
  }

  /**
   * @param {HTMLElement} host
   * @param {{onSelect(id: string|null): void, onInsert(cableKey: string, type: string): void, onRemove(id: string): void,
   *          onOpen(id: string): void, onMove(cableKey: string, id: string): void}} actions
   */
  function create(host, actions) {
    let blocks = new Map(); // node id → { root, inM, outM, gr, cpu, read }
    let ioMeters = { in: [], out: [] };
    let cableEls = [];
    let grid = null;
    let svg = null;

    const ioBox = (label, ports, kind) => {
      const meters = ports.slice(0, MAX_IO_METERS).map((p) => ({ port: p, bar: levelBar(10, 64, false) }));
      ioMeters[kind] = meters;
      const db = el('span', { class: 'mono', style: 'font-size:10px;color:var(--amber)', text: '−∞' });
      meters.db = db;
      return el('div', { class: 'io-box brushed', 'data-node': kind },
        el('span', { class: 'etch', style: 'font-size:10px;color:var(--bright);text-align:center', text: label }),
        el('div', { class: 'meters' }, ...meters.map((m) => m.bar.root)), db);
    };

    function blockEl(node, d, selected, readout, ch) {
      const inM = levelBar(6, 46, false);
      const outM = levelBar(6, 46, false);
      const grMeter = d && d.meters.find((m) => m.kind === 'gainReduction');
      const gr = grMeter ? grBar(6, 46, grMeter.min) : null;
      const cpu = el('span', { class: 'd', text: 'CPU —' });
      const read = el('span', { text: readout });
      const routing = G.isRouting(node);
      const root = el('button', {
        class: 'block' + (selected ? ' sel' : '') + (routing ? ' junction' : ''), type: 'button', 'data-node': node.id,
        draggable: routing ? 'false' : 'true', title: routing ? '' : I18n.t('graph.dragToMove'),
        ondragstart: (e) => {
          e.dataTransfer.setData(NODE_DRAG, node.id);
          e.dataTransfer.effectAllowed = 'move';
          host.classList.add('moving');
          root.classList.add('dragging');
        },
        ondragend: () => { host.classList.remove('moving'); root.classList.remove('dragging'); },
        'aria-pressed': selected ? 'true' : 'false', 'aria-keyshortcuts': 'Delete',
        // A click re-renders the graph (new elements), so the browser's dblclick never fires: e.detail counts clicks.
        onclick: (e) => (e.detail >= 2 ? actions.onOpen(node.id) : actions.onSelect(node.id)),
        onkeydown: (e) => {
          if (e.key === 'Delete') { e.preventDefault(); actions.onRemove(node.id); }
          if (e.key === 'Enter' && e.shiftKey) { e.preventDefault(); actions.onOpen(node.id); }
        },
      },
      el('span', { class: 'name etch' }, el('span', { class: 'led' }), el('span', { class: 'id', text: node.id }), d ? channelBadge(ch) : null),
      el('span', { class: 'kind', text: routing ? I18n.t('graph.branches', { n: G.branchCount(node) })
        : d ? `${d.name} · ${d.categoryName || d.category}` : I18n.t('graph.unknownType', { type: node.type }) }),
      el('span', { class: 'body' },
        el('span', { class: 'meters' }, inM.root, outM.root, gr && gr.root),
        el('span', { class: 'read mono' }, read, cpu)));
      return { root, inM, outM, gr, grId: grMeter && grMeter.id, cpu, read };
    }

    function cablePath(a, b) {
      if (b.x < a.x) {
        // Next row: out to the right, down into the gap under a's row, back left, down into b.
        const midY = a.rowBottom + ROW_GAP / 2;
        return `M ${a.x} ${a.y} H ${a.x + RETURN_INSET} V ${midY} H ${b.x - RETURN_INSET} V ${b.y} H ${b.x}`;
      }
      const dx = Math.max(24, (b.x - a.x) / 2);
      return `M ${a.x} ${a.y} C ${a.x + dx} ${a.y}, ${b.x - dx} ${b.y}, ${b.x} ${b.y}`;
    }

    function drawCables(graph) {
      if (!grid || !svg) return;
      const box = grid.getBoundingClientRect();
      // A split's outputs and a mix's inputs are spread over its height, one per branch.
      const anchor = (id, side, branch) => {
        const e = grid.querySelector(`[data-node="${CSS.escape(id)}"]`);
        if (!e) return null;
        const r = e.getBoundingClientRect();
        const row = e.closest('.graph-row').getBoundingClientRect();
        const node = graph.nodes.find((n) => n.id === id);
        const spread = node && ((node.type === G.SPLIT && side === 'out') || (node.type === G.MIX && side === 'in'));
        const y = spread ? r.top + ((branch + 0.5) / G.branchCount(node)) * r.height : r.top + r.height / 2;
        return { x: (side === 'out' ? r.right : r.left) - box.left, y: y - box.top, rowBottom: row.bottom - box.top };
      };
      svg.replaceChildren();
      svg.setAttribute('width', String(grid.scrollWidth));
      svg.setAttribute('height', String(grid.scrollHeight));
      cableEls = [];
      for (const c of G.cables(graph)) {
        const a = anchor(c.from, 'out', c.fromBranch);
        const b = anchor(c.to, 'in', c.toBranch);
        if (!a || !b) continue;
        const d = cablePath(a, b);
        const stereo = c.edges.length > 1;
        const hit = document.createElementNS(SVG, 'path');
        hit.setAttribute('d', d);
        hit.setAttribute('class', 'hit');
        // Stereo: two thin parallel lines (left above, right below); mono: one line.
        const lines = (stereo ? [['cable side l', -STEREO_GAP], ['cable side r', STEREO_GAP]] : [['cable', 0]]).map(([cls, dy]) => {
          const line = document.createElementNS(SVG, 'path');
          line.setAttribute('d', d);
          line.setAttribute('class', cls);
          if (dy) line.setAttribute('transform', `translate(0 ${dy})`);
          return line;
        });
        const setDrop = (on) => lines.forEach((l) => l.classList.toggle('drop', on));
        const title = document.createElementNS(SVG, 'title');
        title.textContent = I18n.t(stereo ? 'graph.cableStereo' : 'graph.cableMono', { from: c.from, to: c.to });
        hit.append(title);
        hit.ondragover = (e) => {
          const types = e.dataTransfer.types;
          if (!types.includes(DRAG_TYPE) && !types.includes(NODE_DRAG)) return;
          e.preventDefault();
          e.dataTransfer.dropEffect = types.includes(NODE_DRAG) ? 'move' : 'copy';
          setDrop(true);
        };
        hit.ondragleave = () => setDrop(false);
        hit.ondrop = (e) => {
          e.preventDefault();
          setDrop(false);
          host.classList.remove('moving');
          const moved = e.dataTransfer.getData(NODE_DRAG);
          if (moved) return actions.onMove(c.key, moved);
          const type = e.dataTransfer.getData(DRAG_TYPE);
          if (type) actions.onInsert(c.key, type);
        };
        svg.append(hit, ...lines);
        cableEls.push(...lines);
      }
    }

    /** Full rebuild: call when the graph, the catalog or the selection change. */
    function render(graph, catalog, setup, selectedId, readoutOf) {
      blocks = new Map();
      const usedIn = [...new Set(graph.connections.filter((c) => c.from.startsWith('in:')).map((c) => G.parseEnd(c.from).port))].sort((a, b) => a - b);
      const usedOut = [...new Set(graph.connections.filter((c) => c.to.startsWith('out:')).map((c) => G.parseEnd(c.to).port))].sort((a, b) => a - b);
      const portName = (list, i, fallback) => (list && list[i] ? list[i].name : fallback + (i + 1));
      const inLabel = usedIn.map((i) => portName(setup && setup.inputPorts, i, 'IN ')).join(' · ') || 'IN';
      const outLabel = usedOut.map((i) => portName(setup && setup.outputPorts, i, 'OUT ')).join(' · ') || 'OUT';

      const cols = G.layout(graph).columns.map((ids) => el('div', { class: 'graph-col' }, ...ids.map((id) => {
        const node = graph.nodes.find((n) => n.id === id);
        const d = catalog.get(node.type);
        const b = blockEl(node, d, id === selectedId, readoutOf(node, d), G.channelMode(graph, catalog, id));
        blocks.set(id, b);
        return b.root;
      })));
      svg = document.createElementNS(SVG, 'svg');
      svg.setAttribute('class', 'cables');
      const items = [
        { el: el('div', { class: 'graph-col' }, ioBox(inLabel, usedIn, 'in')), w: IO_W },
        ...cols.map((c) => ({ el: c, w: COL_W })),
        { el: el('div', { class: 'graph-col' }, ioBox(outLabel, usedOut, 'out')), w: IO_W },
      ];
      const width = Math.max(2 * COL_W, host.clientWidth - 32);
      lastPerRowWidth = width;
      grid = el('div', { class: 'graph-grid' },
        ...chunkRows(items, width).map((r) => el('div', { class: 'graph-row' }, ...r)),
        svg);
      host.replaceChildren(grid);
      requestAnimationFrame(() => drawCables(graph));
      return { nodeCount: graph.nodes.length };
    }

    /** Telemetry update, in place. */
    function update(tele) {
      for (const [id, b] of blocks) {
        const n = Object.hasOwn(tele.nodes, id) ? tele.nodes[id] : null;
        if (!n) continue;
        b.inM.set(n.in);
        b.outM.set(n.out);
        if (b.gr) b.gr.set(n.meters[b.grId] ?? 0);
        b.cpu.textContent = 'CPU ' + I18n.num(n.cpu.maxUs, 1) + 'µs';
      }
      for (const kind of ['in', 'out']) {
        const list = kind === 'in' ? tele.inputs : tele.outputs;
        let peak = -120;
        for (const m of ioMeters[kind]) {
          const lv = list[m.port];
          if (!lv) continue;
          m.bar.set(lv);
          peak = Math.max(peak, lv.peak);
        }
        if (ioMeters[kind].db) ioMeters[kind].db.textContent = fmtDb(peak);
      }
    }

    function setReadout(id, text) {
      const b = blocks.get(id);
      if (b) b.read.textContent = text;
    }

    let lastArgs = null;
    let lastPerRowWidth = 0;
    const ro = new ResizeObserver(() => {
      if (!lastArgs) return;
      const width = Math.max(2 * COL_W, host.clientWidth - 32);
      if (Math.floor(width / COL_W) !== Math.floor(lastPerRowWidth / COL_W)) render(...lastArgs); // rows change
      else drawCables(lastArgs[0]);
    });
    ro.observe(host);

    return {
      render(...args) { lastArgs = args; return render(...args); },
      update,
      setReadout,
      focus(id) { const b = blocks.get(id); if (b) b.root.focus({ preventScroll: true }); },
      DRAG_TYPE,
    };
  }

  global.HepGraphView = { create, DRAG_TYPE, NODE_DRAG };
})(typeof window !== 'undefined' ? window : globalThis);
