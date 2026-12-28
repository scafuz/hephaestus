/*
 * Signal graph view: input ports → blocks in columns → output ports, with
 * SVG cables. A library block dropped on a cable is inserted there; a block
 * of the graph dropped on a cable moves there. Split and mix (parallel
 * routing) show one cable per branch.
 * Plain script: window.HepGraphView.
 */
(function (global) {
  'use strict';

  const { el, levelBar, grBar, fmtDb, channelBadge, fixedWidth, dbSamples } = global.HepWidgets;
  const G = global.HepGraph;
  const L = global.HepGraphLayout;
  const IO = global.HepGraphIo;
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
  const LANE = 7;          // px between the return lanes of parallel branches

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
    let ioBoxes = []; // { kind, meters: [{port, bar}], db }
    let laneViews = []; // { key, sub, lay } of the drawn lanes
    let cableEls = [];
    let grid = null;
    let svg = null;

    const ioId = (kind, laneKey) => kind + '@' + laneKey;

    /**
     * The input or output block of a lane: the port names, a picker of the free ports
     * (a stereo end takes two side by side) and its meters.
     */
    const ioBox = (graph, lane, kind, ports, multi) => {
      const mine = kind === 'in' ? lane.ins : lane.outs;
      const meters = mine.slice(0, MAX_IO_METERS).map((p) => ({ port: p, bar: levelBar(10, 64, false) }));
      const db = fixedWidth(el('span', { class: 'mono', style: 'font-size:10px;color:var(--amber);text-align:center', text: '−∞' }), dbSamples());
      ioBoxes.push({ kind, meters, db });
      const names = (ports.names && ports.names[kind]) || [];
      const tag = kind === 'in' ? 'IN ' : 'OUT ';
      const nameOf = (p) => names[p] || tag + (p + 1);
      const label = mine.map(nameOf).join(' · ') || tag.trim();
      const width = Math.max(1, mine.length);
      const free = new Set(IO.freePorts(graph, kind, ports[kind] || 0, lane.key));
      const fits = (p) => Array.from({ length: width }, (_, i) => p + i).every((q) => free.has(q));
      const text = (p) => tag + (width > 1 ? (p + 1) + '-' + (p + width) : String(p + 1));
      const picker = mine.length && ports[kind] ? el('select', { class: 'lcd io-port', 'aria-label': I18n.t(kind === 'in' ? 'io.inputPort' : 'io.outputPort'),
        title: I18n.t('io.portTitle'), onchange: (e) => {
          // Shows the port in use until the engine takes the new graph (a refused move changes nothing).
          const port = Number(e.target.value);
          e.target.value = String(mine[0]);
          actions.onPort(lane.key, kind, port);
        } },
        ...Array.from({ length: ports[kind] }, (_, p) => el('option', { value: String(p), text: text(p), disabled: !fits(p) && p !== mine[0] })))
        : null;
      if (picker) picker.value = String(mine[0]);
      // Mono or stereo: stereo takes the next port too, when it is free and on the interface.
      const canStereo = mine.length > 1 || (mine.length === 1 && mine[0] + 1 < (ports[kind] || 0) && free.has(mine[0] + 1));
      const widthBtn = (stereo) => el('button', { class: 'mbtn io-w' + (stereo === mine.length > 1 ? ' on' : ''), type: 'button',
        text: I18n.t(stereo ? 'io.stereo' : 'io.mono'), 'aria-pressed': String(stereo === mine.length > 1),
        disabled: stereo && !canStereo, title: I18n.t(stereo ? (canStereo ? 'io.stereoTitle' : 'io.stereoBlocked') : 'io.monoTitle'),
        onclick: () => { if (stereo !== mine.length > 1) actions.onWidth(lane.key, kind, stereo); } });
      const widthSwitch = mine.length ? el('div', { class: 'io-width', role: 'group', 'aria-label': I18n.t('io.width') }, widthBtn(false), widthBtn(true)) : null;
      const remove = multi && kind === 'in' ? el('button', { class: 'io-remove', type: 'button', text: '✕', title: I18n.t('io.removeLane'),
        'aria-label': I18n.t('io.removeLane'), onclick: () => actions.onRemoveLane(lane.key) }) : null;
      return el('div', { class: 'io-box brushed', 'data-node': ioId(kind, lane.key) }, remove || '',
        el('span', { class: 'etch pp io-label', text: label, title: label }), picker || '', widthSwitch || '',
        el('div', { class: 'meters' }, ...meters.map((m) => m.bar.root)), db);
    };

    /** "SC" on a block with parameters hooked to a sidechain; the title lists them. */
    function sidechainBadge(node, d) {
      const routes = Object.entries((node && node.sidechain) || {});
      if (!routes.length) return null;
      const nameOf = (id) => ((d && d.params.find((p) => p.id === id)) || { name: id }).name;
      const list = routes.map(([id, r]) => I18n.t('sidechain.blockRoute', { param: nameOf(id), source: r.source })).join('\n');
      return el('span', { class: 'sc-badge', text: 'SC', title: I18n.t('sidechain.blockTitle') + '\n' + list,
        'aria-label': I18n.t('sidechain.blockTitle') });
    }

    function blockEl(node, d, selected, readout, ch) {
      const inM = levelBar(6, 46, false);
      const outM = levelBar(6, 46, false);
      const grMeter = d && d.meters.find((m) => m.kind === 'gainReduction');
      const gr = grMeter ? grBar(6, 46, grMeter.min) : null;
      const cpu = el('span', { class: 'd pp', text: 'CPU —' });
      const read = el('span', { class: 'pp', text: readout });
      const routing = G.isRouting(node);
      const root = el('button', {
        class: 'block' + (selected ? ' sel' : '') + (routing ? ' junction' : '') + (node.bypass ? ' off' : ''), type: 'button', 'data-node': node.id,
        draggable: routing ? 'false' : 'true', title: routing ? '' : I18n.t('graph.dragToMove'),
        ondragstart: (e) => {
          e.dataTransfer.setData(NODE_DRAG, node.id);
          e.dataTransfer.effectAllowed = 'move';
          host.classList.add('moving');
          root.classList.add('dragging');
        },
        ondragend: () => { host.classList.remove('moving'); root.classList.remove('dragging'); },
        'aria-pressed': selected ? 'true' : 'false', 'aria-keyshortcuts': 'Delete B',
        'aria-description': node.bypass ? I18n.t('graph.bypassed') : undefined,
        // A click re-renders the graph (new elements), so the browser's dblclick never fires: e.detail counts clicks.
        onclick: (e) => (e.detail >= 2 ? actions.onOpen(node.id) : actions.onSelect(node.id)),
        onkeydown: (e) => {
          if (e.key === 'Delete') { e.preventDefault(); actions.onRemove(node.id); }
          if ((e.key === 'b' || e.key === 'B') && !routing && actions.onBypass) { e.preventDefault(); actions.onBypass(node.id); }
          if (e.key === 'Enter' && e.shiftKey) { e.preventDefault(); actions.onOpen(node.id); }
        },
      },
      el('span', { class: 'name etch' }, el('span', { class: 'led' }), el('span', { class: 'id pp', text: node.id }), sidechainBadge(node, d), d ? channelBadge(ch) : null),
      el('span', { class: 'kind' }, window.HepIcons.svg(node.type, 18), el('span', { class: 'pp', text: routing ? I18n.t('graph.branches', { n: G.branchCount(node) })
        : d ? `${d.name} · ${d.categoryName || d.category}` : I18n.t('graph.unknownType', { type: node.type }) })),
      el('span', { class: 'body' },
        el('span', { class: 'meters' }, inM.root, outM.root, gr && gr.root),
        el('span', { class: 'read mono' }, read, cpu)));
      return { root, inM, outM, gr, grId: grMeter && grMeter.id, cpu, read };
    }

    /** Placeholder of an empty branch: a drop target for library blocks and moved blocks. */
    function slotEl(slot) {
      const root = el('div', { class: 'branch-slot', 'data-node': slot.id, title: I18n.t('graph.emptyBranchTitle') },
        el('span', { class: 'etch', text: I18n.t('graph.branch', { n: slot.branch + 1 }) }),
        el('span', { class: 'sub', text: I18n.t('graph.emptyBranch') }));
      root.ondragover = (e) => {
        const types = e.dataTransfer.types;
        if (!types.includes(DRAG_TYPE) && !types.includes(NODE_DRAG)) return;
        e.preventDefault();
        root.classList.add('drop');
      };
      root.ondragleave = () => root.classList.remove('drop');
      root.ondrop = (e) => {
        e.preventDefault();
        root.classList.remove('drop');
        host.classList.remove('moving');
        const moved = e.dataTransfer.getData(NODE_DRAG);
        if (moved) return actions.onMove(slot.key, moved);
        const type = e.dataTransfer.getData(DRAG_TYPE);
        if (type) actions.onInsert(slot.key, type);
      };
      return root;
    }

    /**
     * Cable between two anchors. Going back to the next row, parallel branches
     * take nested lanes so they never cross: the lowest branch turns down
     * first, runs back highest and comes down furthest left.
     */
    function cablePath(a, b, lane, lanes) {
      if (b.x < a.x) {
        const step = lanes > 1 ? Math.min(LANE, (ROW_GAP - 10) / (lanes - 1)) : 0;
        const inv = lanes - 1 - lane;
        const midY = a.rowBottom + 5 + inv * step;
        return `M ${a.x} ${a.y} H ${a.x + RETURN_INSET + inv * step} V ${midY} H ${b.x - RETURN_INSET - lane * step} V ${b.y} H ${b.x}`;
      }
      const dx = Math.max(24, (b.x - a.x) / 2);
      return `M ${a.x} ${a.y} C ${a.x + dx} ${a.y}, ${b.x - dx} ${b.y}, ${b.x} ${b.y}`;
    }

    /** Branch of a cable and how many branches share its routing node. */
    function laneOf(graph, c) {
      const routing = [c.from, c.to].map((id) => graph.nodes.find((n) => n.id === id)).filter((n) => G.isRouting(n));
      const lanes = Math.max(1, ...routing.map((n) => G.branchCount(n)));
      return [Math.min(lanes - 1, Math.max(c.fromBranch, c.toBranch)), lanes];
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
      for (const view of laneViews) {
        const end = (id, kind) => (id === (kind === 'in' ? G.IN : G.OUT) ? ioId(kind, view.key) : id);
        for (const c of G.cables(view.sub)) {
          const a = anchor(end(c.from, 'in'), 'out', c.fromBranch);
          const b = anchor(end(c.to, 'out'), 'in', c.toBranch);
          if (!a || !b) continue;
          const [lane, lanes] = laneOf(graph, c);
          for (const [p, q] of segmentsOf(L.route(c, view.lay), a, b, anchor)) drawSegment(c, cablePath(p, q, lane, lanes));
        }
      }
    }

    /**
     * Pieces of a cable along its waypoints: around a slot (a visible box),
     * straight through a pass (invisible), so a short branch stays on its row.
     */
    function segmentsOf(stops, a, b, anchor) {
      const segments = [];
      let from = a;
      for (const stop of stops.slice(1, -1)) {
        const pin = anchor(stop.id, 'in');
        const pout = anchor(stop.id, 'out');
        if (!pin || !pout) continue;
        segments.push([from, pin]);
        if (stop.kind === 'pass') segments.push([pin, pout]);
        from = pout;
      }
      segments.push([from, b]);
      return segments;
    }

    function drawSegment(c, d) {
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

    /** The columns of one lane: its blocks, parallel placeholders and passes. */
    function laneColumns(sub, lay, catalog, graph, selectedId, readoutOf) {
      const slotById = new Map([...lay.slots.values()].map((x) => [x.id, x]));
      const passById = new Map([...lay.passes.values()].flatMap((p) => p.ids.map((id) => [id, p])));
      return lay.columns.map((ids) => el('div', { class: 'graph-col' }, ...ids.map((id) => {
        if (slotById.has(id)) return slotEl(slotById.get(id));
        if (passById.has(id)) return el('div', { class: 'branch-pass' + (passById.get(id).small ? ' small' : ''), 'data-node': id, 'aria-hidden': 'true' });
        const node = sub.nodes.find((n) => n.id === id);
        const d = catalog.get(node.type);
        const b = blockEl(node, d, id === selectedId, readoutOf(node, d), G.channelMode(graph, catalog, id));
        blocks.set(id, b);
        return b.root;
      })));
    }

    /**
     * Full rebuild: call when the graph, the catalog or the selection change. One lane per
     * independent path (input block → blocks → output block), its rows wrapping as before.
     * ports: { in: count, out: count, names: { in: [], out: [] } } of the interface.
     */
    function render(graph, catalog, setup, selectedId, readoutOf, ports) {
      blocks = new Map();
      ioBoxes = [];
      const found = IO.lanes(graph);
      const lanes = found.length ? found : [{ key: 'in0', ins: [], outs: [], nodes: [] }];
      const io = ports || { in: 0, out: 0, names: {} };
      const width = Math.max(2 * COL_W, host.clientWidth - 32);
      lastPerRowWidth = width;
      laneViews = lanes.map((lane) => {
        const sub = found.length ? IO.subgraph(graph, lane) : graph;
        return { key: lane.key, lane, sub, lay: L.placeholders(sub) };
      });
      const rows = laneViews.flatMap((view, i) => {
        const items = [
          { el: el('div', { class: 'graph-col' }, ioBox(graph, view.lane, 'in', io, lanes.length > 1)), w: IO_W },
          ...laneColumns(view.sub, view.lay, catalog, graph, selectedId, readoutOf).map((c) => ({ el: c, w: COL_W })),
          { el: el('div', { class: 'graph-col' }, ioBox(graph, view.lane, 'out', io, lanes.length > 1)), w: IO_W },
        ];
        return chunkRows(items, width).map((r, j) => el('div', { class: 'graph-row' + (i > 0 && j === 0 ? ' lane-start' : '') }, ...r));
      });
      svg = document.createElementNS(SVG, 'svg');
      svg.setAttribute('class', 'cables');
      grid = el('div', { class: 'graph-grid' }, ...rows, svg);
      host.replaceChildren(grid);
      requestAnimationFrame(() => drawCables(graph));
      return { nodeCount: graph.nodes.length, lanes: found };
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
      for (const box of ioBoxes) {
        const list = box.kind === 'in' ? tele.inputs : tele.outputs;
        let peak = -120;
        for (const m of box.meters) {
          const lv = list[m.port];
          if (!lv) continue;
          m.bar.set(lv);
          peak = Math.max(peak, lv.peak);
        }
        box.db.textContent = fmtDb(peak);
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
