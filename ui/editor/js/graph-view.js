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
  const Ends = global.HepGraphEnds;
  const Wire = global.HepGraphWire;
  const SVG = 'http://www.w3.org/2000/svg';
  const I18n = global.HepI18n;
  const DRAG_TYPE = 'text/x-hep-type';   // a library block being dragged
  const NODE_DRAG = 'text/x-hep-node';   // a block of the graph being moved
  const END_DRAG = 'text/x-hep-end';     // an open end being dragged to an OUT or a socket (io-card.js)
  const MAX_IO_METERS = 4;
  const COL_W = 124 + 44;  // block width + column gap (editor.css)
  const IO_W = 84 + 44;
  const MID_Y = 124 / 2;   // the blocks' midline: cables leave IN / OUT cards there, so the main line stays straight
  const ROW_GAP = 34;      // .graph-grid row gap (editor.css)
  const RETURN_INSET = 14;
  const STEREO_GAP = 2.5;  // px between the centre of a stereo cable and each of its two lines
  const LANE = 7;          // px between the return lanes of parallel branches

  /**
   * Splits column elements into rows that fit `width` (at least two per row). A column marked
   * `keep` (an IN feeding the next one) moves to the new row with the column it feeds.
   */
  function chunkRows(items, width, indent = 0) {
    const rows = [];
    let row = [];
    let used = 0;
    for (const it of items) {
      if (row.length >= 2 && used + it.w > width) {
        const carried = row.length >= 3 && row[row.length - 1].keep ? [row.pop()] : [];
        rows.push(row.map((x) => x.el));
        row = carried;
        used = indent + carried.reduce((n, x) => n + x.w, 0);
      }
      row.push(it);
      used += it.w;
    }
    row = row.map((x) => x.el);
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
    let catalogOf = new Map();
    let engineWarnings = []; // from the engine's last graph.load ack (engine-warnings.js)
    let grid = null;
    let svg = null;

    const ioId = (endId) => 'end@' + endId;

    /** IN or OUT card of an end (io-card.js), registered for the meters. */
    function endCard(graph, catalog, end, io, ends, warn) {
      const names = (io.names && io.names[end.kind]) || [];
      const count = io[end.kind] || 0;
      const used = new Set(ends.filter((e) => e.kind === end.kind && e.id !== end.id).flatMap((e) => e.ports));
      const free = new Set(Array.from({ length: count }, (_, p) => p).filter((p) => !used.has(p)));
      const card = global.HepIoCard.create({
        end, count, names, free, warn,
        removable: ends.filter((e) => e.kind === end.kind).length > 1,
        onPort: (port) => actions.onEndPort(end.id, port),
        onWidth: (stereo) => actions.onEndWidth(end.id, stereo),
        onRemove: () => actions.onEndRemove(end.id),
        onConnect: (from) => actions.onConnect(from, G.endOf(G.OUT, end.ports[0])),
      });
      ioBoxes.push(card);
      return card.root;
    }

    /** "SC" on a block with parameters hooked to a sidechain; the title lists them. */
    function sidechainBadge(node, d) {
      const routes = Object.entries((node && node.sidechain) || {});
      if (!routes.length) return null;
      const nameOf = (id) => ((d && d.params.find((p) => p.id === id)) || { name: id }).name;
      const list = routes.map(([id, r]) => I18n.t('sidechain.blockRoute', { param: nameOf(id), source: r.source })).join('\n');
      return el('span', { class: 'sc-badge', text: 'SC', title: I18n.t('sidechain.blockTitle') + '\n' + list,
        'aria-label': I18n.t('sidechain.blockTitle') });
    }

    function blockEl(node, d, selected, readout, ch, graph, warn) {
      const inM = levelBar(6, 46, false);
      const outM = levelBar(6, 46, false);
      const grMeter = d && d.meters.find((m) => m.kind === 'gainReduction');
      const gr = grMeter ? grBar(6, 46, grMeter.min) : null;
      const cpu = el('span', { class: 'd pp', text: 'CPU —' });
      const read = el('span', { class: 'pp', text: readout });
      const routing = G.isRouting(node);
      // The preset's name when the block sounds as one, else the block's own: never the same word twice.
      const titleEl = el('span', { class: 'id pp' });
      const kindEl = el('span', { class: 'kind pp' });
      const naming = (preset) => {
        titleEl.textContent = preset || (d ? d.name : node.id);
        kindEl.textContent = routing ? I18n.t('graph.branches', { n: G.branchCount(node) })
          : !d ? I18n.t('graph.unknownType', { type: node.type }) : preset ? d.name
          : (d.categoryName || d.category) === d.name ? '' : d.categoryName || d.category;
      };
      naming(actions.presetOf ? actions.presetOf(node, d) : null);
      const root = el('button', {
        class: 'block' + (selected ? ' sel' : '') + (routing ? ' junction' : '') + (node.bypass ? ' off' : ''), type: 'button', 'data-node': node.id,
        draggable: routing ? 'false' : 'true', title: routing ? node.id : node.id + ' · ' + I18n.t('graph.dragToMove'),
        ondragstart: (e) => {
          e.dataTransfer.setData(NODE_DRAG, node.id);
          e.dataTransfer.effectAllowed = 'move';
          host.classList.add('moving');
          root.classList.add('dragging');
        },
        ondragend: () => { host.classList.remove('moving'); root.classList.remove('dragging'); },
        'aria-pressed': selected ? 'true' : 'false', 'aria-keyshortcuts': 'Delete B',
        'aria-description': node.bypass ? I18n.t('graph.bypassed') : undefined,
        // A click (or Enter, Space) opens the full-page block editor; it also selects the block.
        onclick: () => actions.onOpen(node.id),
        onkeydown: (e) => {
          if (e.key === 'Delete') { e.preventDefault(); actions.onRemove(node.id); }
          if ((e.key === 'b' || e.key === 'B') && !routing && actions.onBypass) { e.preventDefault(); actions.onBypass(node.id); }
        },
      },
      el('span', { class: 'name etch' }, el('span', { class: 'led' }), window.HepIcons.svg(node.type, 16), titleEl, sidechainBadge(node, d), d ? channelBadge(ch) : null),
      kindEl,
      el('span', { class: 'body' },
        el('span', { class: 'meters' }, inM.root, outM.root, gr && gr.root),
        el('span', { class: 'read mono' }, read, cpu)));
      const sockets = socketsEl(node, d, graph);
      if (sockets) root.append(sockets);
      if (warn) {
        root.classList.add('warn');
        root.title = warn;
      }
      return { root, inM, outM, gr, grId: grMeter && grMeter.id, cpu, read, naming };
    }

    /**
     * The auxiliary inputs of a block (a vocoder's voice): a socket each, where cables arrive.
     * An open end or an IN from the library dropped on a free one wires it.
     */
    function socketsEl(node, d, graph) {
      const list = global.HepGraphMix.feedable(graph, catalogOf, node.id);
      if (!list.length) return null;
      return el('span', { class: 'sockets' }, ...list.map((f) => {
        const to = f.to;
        const name = f.kind === 'aux' ? f.name : I18n.t('graph.branch', { n: f.branch + 1 });
        const fed = !!f.source;
        const sock = el('span', { class: 'socket' + (fed ? ' fed' : ''), 'data-node': 'sock@' + to, text: name,
          title: I18n.t(fed ? 'graph.socketFed' : 'graph.socketTitle', { name }) });
        if (!fed) {
          dropTarget(sock, [END_DRAG, DRAG_TYPE], (type, value) => (type === END_DRAG ? actions.onConnect(value, to) : actions.onInsertAtSocket(to, value)));
        }
        return sock;
      }));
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
        const card = id.startsWith('end@') || id.startsWith('open~');
        const y = spread ? r.top + ((branch + 0.5) / G.branchCount(node)) * r.height
          : card ? r.top + Math.min(MID_Y, r.height / 2) : r.top + r.height / 2;
        return { x: (side === 'out' ? r.right : r.left) - box.left, y: y - box.top, rowBottom: row.bottom - box.top, row: e.closest('.graph-row') };
      };
      svg.replaceChildren();
      svg.setAttribute('width', String(grid.scrollWidth));
      svg.setAttribute('height', String(grid.scrollHeight));
      cableEls = [];
      // Every piece first, then tracks in the gaps between rows, then the drawing.
      const segs = [];
      for (const view of laneViews) {
        for (const c of G.cables(view.sub, catalogOf)) {
          for (const piece of byEnd(c, view.ends)) {
            const a = anchor(piece.from, 'out', c.fromBranch);
            // Into a socket (a vocoder's voice, a free mix branch) the cable lands on it.
            const b = anchor('sock@' + piece.edges[0].to, 'in', 0) || anchor(piece.to, 'in', c.toBranch);
            if (!a || !b) continue;
            for (const [p, q] of segmentsOf(L.route(c, view.lay), a, b, anchor)) segs.push({ p, q, piece });
          }
        }
        for (const o of view.lay.opens.values()) { // a dashed stub from the source to its drop box
          const e = G.parseEnd(o.from);
          const src = e.node === G.IN ? ioId(endOfPort(view.ends, 'in', e.port).id) : e.node;
          const p = anchor(src, 'out', G.branchOf(graph.nodes.find((n) => n.id === e.node), e.port));
          const q = anchor(o.id, 'in', 0);
          if (p && q) segs.push({ p, q, stub: true });
        }
      }
      const R = global.HepCableRoute;
      const geo = { colW: COL_W, gap: ROW_GAP, inset: RETURN_INSET, step: LANE };
      const tracked = R.assignTracks(segs, geo);
      if (widenGaps(tracked, geo)) return requestAnimationFrame(() => drawCables(graph)); // rows moved: anchors again
      for (const sg of tracked) {
        const local = sg.kind === 'gap' ? Object.assign({}, geo, { gap: R.gapFor(sg.tracks, geo) }) : geo;
        const pts = sg.kind === 'gap' ? R.gapPoints(sg.p, sg.q, sg.track, sg.tracks, local, sg.dirTrack, sg.riseRank) : null;
        const radius = R.radiusFor(sg.tracks);
        const d = pts ? R.rounded(pts, radius) : R.curve(sg.p, sg.q);
        if (sg.stub) drawStub(d);
        else drawSegment(sg.piece, d, pts && [R.rounded(R.offset(pts, -STEREO_GAP), radius), R.rounded(R.offset(pts, STEREO_GAP), radius)]);
      }
    }

    /**
     * Gives each row the room its wrapping cables need below it (more cables, a wider gap).
     * True when a row changed: the blocks moved and the cables must be measured again.
     */
    function widenGaps(tracked, geo) {
      const need = new Map(); // row element → tracks through the gap below it
      for (const sg of tracked) if (sg.kind === 'gap' && sg.p.row) need.set(sg.p.row, Math.max(need.get(sg.p.row) || 0, sg.tracks));
      let changed = false;
      for (const row of grid.querySelectorAll('.graph-row')) {
        const extra = R0().gapFor(need.get(row) || 0, geo) - geo.gap;
        const want = extra > 0 ? extra + 'px' : '';
        if (row.style.marginBottom !== want) {
          row.style.marginBottom = want;
          changed = true;
        }
      }
      return changed;
    }
    const R0 = () => global.HepCableRoute;

    const endOfPort = (ends, kind, port) => ends.find((x) => x.kind === kind && x.ports.includes(port)) || { id: kind + ':' + port };

    /** A cable's edges grouped by the IN and OUT cards they leave from or reach. */
    function byEnd(c, ends) {
      const groups = new Map();
      for (const edge of c.edges) {
        const f = G.parseEnd(edge.from);
        const t = G.parseEnd(edge.to);
        const from = f.node === G.IN ? ioId(endOfPort(ends, 'in', f.port).id) : c.from;
        const to = t.node === G.OUT ? ioId(endOfPort(ends, 'out', t.port).id) : c.to;
        const k = from + '>' + to;
        if (!groups.has(k)) groups.set(k, Object.assign({}, c, { from, to, edges: [] }));
        groups.get(k).edges.push(edge);
      }
      return [...groups.values()];
    }

    function drawStub(d) {
      const line = document.createElementNS(SVG, 'path');
      line.setAttribute('d', d);
      line.setAttribute('class', 'cable open');
      svg.append(line);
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

    /** One drawn piece of cable; `sides` (an orthogonal route) gives a stereo cable its two parallel paths. */
    function drawSegment(c, d, sides) {
      const stereo = c.edges.length > 1;
      const hit = document.createElementNS(SVG, 'path');
      hit.setAttribute('d', d);
      hit.setAttribute('class', 'hit');
      // Stereo: two thin parallel lines (left above, right below); mono: one line.
      const lines = (stereo ? [['cable side l', -STEREO_GAP, 0], ['cable side r', STEREO_GAP, 1]] : [['cable', 0, -1]]).map(([cls, dy, k]) => {
        const line = document.createElementNS(SVG, 'path');
        line.setAttribute('d', sides && k >= 0 ? sides[k] : d);
        line.setAttribute('class', cls);
        if (dy && !sides) line.setAttribute('transform', `translate(0 ${dy})`);
        return line;
      });
      const setDrop = (on) => lines.forEach((l) => l.classList.toggle('drop', on));
      const title = document.createElementNS(SVG, 'title');
      const named = (id) => (id.startsWith('end@') ? id.slice(4).toUpperCase().replace(':', ' ') : id);
      title.textContent = I18n.t(stereo ? 'graph.cableStereo' : 'graph.cableMono', { from: named(c.from), to: named(c.to) });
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
    function laneColumns(view, catalog, graph, selectedId, readoutOf, warnOf, cardOf) {
      const { sub, lay } = view;
      const slotById = new Map([...lay.slots.values()].map((x) => [x.id, x]));
      const passById = new Map([...lay.passes.values()].flatMap((p) => p.ids.map((id) => [id, p])));
      return view.columns.map((ids) => el('div', { class: 'graph-col' }, ...ids.map((id) => {
        if (id.startsWith('end@')) return cardOf(id.slice(4));
        if (slotById.has(id)) return slotEl(slotById.get(id));
        if (lay.opens.has(id)) return openEl(lay.opens.get(id));
        if (passById.has(id)) return el('div', { class: 'branch-pass' + (passById.get(id).small ? ' small' : ''), 'data-node': id, 'aria-hidden': 'true' });
        const node = sub.nodes.find((n) => n.id === id);
        const d = catalog.get(node.type);
        const b = blockEl(node, d, id === selectedId, readoutOf(node, d), G.channelMode(graph, catalog, id), graph, warnOf(id));
        blocks.set(id, b);
        return b.root;
      })));
    }

    /** Accepts a drag of `types` on `root`, marking it while it hovers. */
    function dropTarget(root, types, onDrop) {
      root.ondragover = (e) => {
        if (!types.some((x) => e.dataTransfer.types.includes(x))) return;
        e.preventDefault();
        root.classList.add('drop');
      };
      root.ondragleave = () => root.classList.remove('drop');
      root.ondrop = (e) => {
        root.classList.remove('drop');
        host.classList.remove('moving');
        const type = types.find((x) => e.dataTransfer.types.includes(x));
        if (!type) return;
        e.preventDefault();
        onDrop(type, e.dataTransfer.getData(type));
      };
    }

    /**
     * An open end (graph-wire.js): drop a library block or an OUT here to carry the chain on;
     * drag it onto an OUT card or a socket to wire it there.
     */
    function openEl(open) {
      const root = el('div', { class: 'open-end', 'data-node': open.id, draggable: 'true', tabindex: '0',
        title: I18n.t('graph.openEndTitle'), 'aria-label': I18n.t('graph.openEndTitle'),
        ondragstart: (e) => {
          e.dataTransfer.setData(END_DRAG, open.from);
          e.dataTransfer.effectAllowed = 'link';
        } },
      el('span', { class: 'etch', text: '+' }), el('span', { class: 'sub', text: I18n.t('graph.openEnd') }));
      dropTarget(root, [DRAG_TYPE], (type, value) => actions.onInsert(open.key, value));
      return root;
    }

    /**
     * Full rebuild: call when the graph, the catalog or the selection change. One lane per
     * independent path (input block → blocks → output block), its rows wrapping as before.
     * ports: { in: count, out: count, names: { in: [], out: [] } } of the interface.
     */
    function render(graph, catalog, setup, selectedId, readoutOf, ports) {
      blocks = new Map();
      ioBoxes = [];
      catalogOf = catalog;
      const io = ports || { in: 0, out: 0, names: {} };
      const ends = Ends.ends(graph, catalog);
      const chains = Ends.components(graph, catalog);
      const opens = Wire.openEnds(graph, catalog);
      const findings = Ends.diagnose(graph, catalog);
      const warnOf = (at) => findings.filter((f) => f.at === at).map((f) => I18n.t(f.i18n, f.vars)).join('\n') || null;
      const width = Math.max(2 * COL_W, host.clientWidth - 32);
      lastPerRowWidth = width;
      const owns = (chain, from) => {
        const e = G.parseEnd(from);
        return e.node === G.IN ? chain.ins.some((x) => x.ports.includes(e.port)) : chain.nodes.includes(e.node);
      };
      laneViews = chains.map((chain) => {
        const sub = Ends.subgraph(graph, chain);
        const lay = L.placeholders(sub, opens.filter((o) => owns(chain, o.from)));
        const placed = L.placeIns(lay, chain.ins, sub); // an IN feeding deep sits by its block
        return { key: chain.key, chain, ends: chain.ins.concat(chain.outs), sub, lay, lead: placed.lead, columns: placed.columns };
      });
      const column = (list) => el('div', { class: 'graph-col' }, ...list.map((e) => endCard(graph, catalog, e, io, ends, warnOf(e.id))));
      const rows = laneViews.flatMap((view, i) => {
        const items = [
          ...(view.lead.length ? [{ el: column(view.lead), w: IO_W }] : []),
          ...laneColumns(view, catalog, graph, selectedId, readoutOf, warnOf,
            (endId) => endCard(graph, catalog, view.chain.ins.find((e) => e.id === endId), io, ends, warnOf(endId)))
            .map((c, k) => ({ el: c, w: COL_W, keep: view.columns[k].some((id) => id.startsWith('end@')) })),
          ...(view.chain.outs.length ? [{ el: column(view.chain.outs), w: IO_W }] : []),
        ];
        // Wrapped rows start under the first block, not under the INs: every row shares one grid of columns.
        const indent = view.lead.length ? IO_W : 0;
        return chunkRows(items, width, indent).map((r, j) => el('div', { class: 'graph-row' + (i > 0 && j === 0 ? ' lane-start' : ''),
          style: j > 0 && indent ? `padding-left:${indent}px` : '' }, ...r));
      });
      svg = document.createElementNS(SVG, 'svg');
      svg.setAttribute('class', 'cables');
      grid = el('div', { class: 'graph-grid' }, ...(rows.length ? rows : [el('div', { class: 'graph-empty sub', text: I18n.t('graph.empty') })]), svg);
      host.replaceChildren(warningsEl(findings.concat(engineWarnings)), grid);
      requestAnimationFrame(() => drawCables(graph));
      return { nodeCount: graph.nodes.length, chains, findings };
    }

    /** Errors and warnings of the graph (graph-diagnose.js), above it; notes stay on their cards. */
    function warningsEl(findings) {
      const shown = findings.filter((f) => f.level !== 'info');
      if (!shown.length) return el('div', { class: 'graph-warnings', hidden: true });
      return el('ul', { class: 'graph-warnings', role: 'status' },
        ...shown.map((f) => el('li', { class: f.level, text: I18n.t(f.i18n, f.vars) })));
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

    function setReadout(id, text, preset) {
      const b = blocks.get(id);
      if (!b) return;
      b.read.textContent = text;
      if (preset !== undefined) b.naming(preset);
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
      setEngineWarnings(list) { engineWarnings = list; },
      focus(id) { const b = blocks.get(id); if (b) b.root.focus({ preventScroll: true }); },
      DRAG_TYPE,
    };
  }

  global.HepGraphView = { create, DRAG_TYPE, NODE_DRAG, END_DRAG };
})(typeof window !== 'undefined' ? window : globalThis);
