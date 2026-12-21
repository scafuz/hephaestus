/*
 * Editor wiring: protocol client ↔ header, block library, graph view,
 * inspector and port meters. Graph edits are computed with HepGraph and sent
 * as graph.load: the engine validates, compiles off the audio thread and
 * swaps atomically, so a rejected edit changes nothing.
 */
(function () {
  'use strict';

  const { el, portMeter } = window.HepWidgets;
  const G = window.HepGraph;
  const $ = (id) => document.getElementById(id);
  const TOAST_MS = 6000;

  const query = new URLSearchParams(location.search);
  const DEFAULT_ADDRESS = '127.0.0.1:8787';
  const LOCAL_ADDRESS = /^(127\.0\.0\.1|localhost|\[::1\]):\d{1,5}$/; // the engine only listens locally
  const requested = query.get('ws') || DEFAULT_ADDRESS;
  const address = LOCAL_ADDRESS.test(requested) ? requested : DEFAULT_ADDRESS;
  const token = query.get('token') || '';
  const client = window.Hep.connect('ws://' + address + '/?token=' + encodeURIComponent(token));

  let selected = null;
  let portViews = { in: [], out: [] };

  // --- feedback -------------------------------------------------------------
  let toastTimer = null;
  function toast(text) {
    const t = $('toast');
    t.textContent = text;
    t.classList.add('show');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => t.classList.remove('show'), TOAST_MS);
  }
  function describeError(e) {
    if (!e) return 'errore sconosciuto';
    const diags = (e.diagnostics || []).filter((d) => d.severity !== 'warning').map((d) => '• ' + d.message + (d.path ? ' (' + d.path + ')' : ''));
    return [(e.code ? e.code + ': ' : '') + (e.message || ''), ...diags].join('\n');
  }
  if (address !== requested) toast('Indirizzo ws ignorato (solo 127.0.0.1/localhost): uso ' + DEFAULT_ADDRESS);
  if (!token) toast('Manca il token: apri l\'indirizzo stampato da "dsp-cli serve", oppure usa ./start.sh');

  // --- helpers --------------------------------------------------------------
  const catalog = () => client.nodeTypes();
  const graphDoc = () => client.state.graph && client.state.graph.graph;

  function readoutOf(node, d) {
    if (!d) return '';
    const p = d.params.find((x) => x.type === 'continuous') || d.params[0];
    return p ? p.name + ' ' + window.Hep.param.format(p, client.valueOf(node.id, p.id)) : '';
  }

  function baseId(type) {
    return type.replace(/^.*\./, '').replace(/[^A-Za-z0-9_-]/g, '') || 'node';
  }

  // --- graph edits ----------------------------------------------------------
  // Edits run one at a time and each is computed from the graph the engine
  // confirmed last, so a quick double click or insert+delete never loses one.
  let editQueue = Promise.resolve();
  function enqueue(build) {
    editQueue = editQueue.then(async () => {
      const g = graphDoc();
      if (!g) return;
      let edit;
      try {
        edit = build(g); // { doc, select } or null
      } catch (e) {
        return toast(e.message);
      }
      if (!edit) return;
      try {
        await client.loadGraph(edit.doc);
        selected = edit.select;
        renderGraph();
      } catch (e) {
        toast('Modifica rifiutata dal motore\n' + describeError(e));
      }
    });
  }

  function insert(cableKeyOf, type) {
    enqueue((g) => {
      const key = typeof cableKeyOf === 'function' ? cableKeyOf(g) : cableKeyOf;
      if (!key) {
        toast('Nessun cavo su cui inserire il blocco');
        return null;
      }
      const id = G.uniqueId(g, baseId(type));
      return { doc: G.insertNode(g, catalog(), key, type, id), select: id };
    });
  }

  function remove(id) {
    enqueue((g) => (g.nodes.some((n) => n.id === id) ? { doc: G.removeNode(g, catalog(), id), select: null } : null));
  }

  function load(doc) {
    enqueue(() => ({ doc, select: null }));
  }

  // --- views ----------------------------------------------------------------
  const graphView = window.HepGraphView.create($('graph'), {
    onSelect(id) { selected = id; renderGraph(); },
    onInsert: insert,
    onRemove: remove,
    onOpen: (id) => openEditor(id),
  });

  function setParam(n, p, v) {
      client.setParam(n, p, v);
      const node = graphDoc().nodes.find((x) => x.id === n);
      if (node) graphView.setReadout(n, readoutOf(Object.assign({}, node, { params: Object.assign({}, node.params, { [p]: v }) }), catalog().get(node.type)));
  }

  const inspector = window.HepInspector.create($('inspector'), {
    valueOf: (n, p) => client.valueOf(n, p),
    setParam,
    onRemove: remove,
    onOpen: openEditor,
    budgetUs: () => budgetUs(),
  });

  const budgetUs = () => (client.state.telemetry ? client.state.telemetry.host.budgetUs : 0);
  const blockEditor = window.HepBlockEditor.create({
    client, budgetUs, toast,
    bpm: () => client.tempo(),
    setParam(n, p, v) { setParam(n, p, v); inspector.refreshParams(); },
  });
  function openEditor(id) {
    const node = graphDoc() && graphDoc().nodes.find((n) => n.id === id);
    if (!node) return;
    selected = id;
    renderGraph();
    blockEditor.open(node, catalog().get(node.type));
  }

  const tempoBar = window.HepTempoBar.create($('tempo'), {
    bpm: () => client.tempo(),
    setBpm: (bpm) => client.setTempo(bpm).catch((e) => toast('Tempo rifiutato\n' + describeError(e))),
  });

  function renderGraph() {
    const g = graphDoc();
    if (!g || !client.state.catalog) return;
    if (selected && !g.nodes.some((n) => n.id === selected)) selected = null;
    const cat = catalog();
    const focused = document.activeElement && document.activeElement.dataset ? document.activeElement.dataset.node : null;
    graphView.render(g, cat, client.state.setup, selected, readoutOf);
    if (focused) graphView.focus(focused);
    $('graph-nodes').textContent = `Nodi ${g.nodes.length} / 64`;
    $('graph-title').textContent = `Grafo · ${g.io.inputs} IN · ${g.io.outputs} OUT`;
    $('preset-name').textContent = (g.name || 'senza nome').toUpperCase();
    $('preset-sub').textContent = `GRAFO · GENERAZIONE ${client.state.graph.generation}`;
    const node = selected && g.nodes.find((n) => n.id === selected);
    if (!node) return inspector.showEmpty();
    const d = cat.get(node.type);
    if (inspector.isShowing(node.id, d)) return inspector.refreshParams(); // keeps a knob drag alive
    inspector.show(node, d);
  }

  function renderLibrary() {
    const filter = $('lib-search').value.trim().toLowerCase();
    const byCat = new Map();
    for (const d of client.state.catalog.nodeTypes) {
      const hay = (d.name + ' ' + d.type + ' ' + d.category + ' ' + d.description).toLowerCase();
      if (filter && !hay.includes(filter)) continue;
      if (!byCat.has(d.category)) byCat.set(d.category, []);
      byCat.get(d.category).push(d);
    }
    const items = [];
    for (const [cat, list] of [...byCat].sort((a, b) => a[0].localeCompare(b[0]))) {
      items.push(el('div', { class: 'lib-cat etch', text: cat }));
      for (const d of list.sort((a, b) => a.name.localeCompare(b.name))) {
        const b = el('button', {
          class: 'mbtn lib-item', type: 'button', draggable: 'true', title: d.description,
          onclick: () => insert((g) => G.cableAfter(g, selected), d.type),
          ondragstart: (e) => { e.dataTransfer.setData(window.HepGraphView.DRAG_TYPE, d.type); e.dataTransfer.effectAllowed = 'copy'; },
        }, el('span', { text: d.name }), el('span', { class: 'mono', text: `${d.inputs}→${d.outputs}` }));
        items.push(b);
      }
    }
    $('lib-list').replaceChildren(...(items.length ? items : [el('div', { class: 'sub', text: 'Nessun blocco' })]));
  }

  function buildPorts(t) {
    const setup = client.state.setup;
    for (const kind of ['in', 'out']) {
      const list = kind === 'in' ? t.inputs : t.outputs;
      if (portViews[kind].length === list.length) continue;
      const names = setup && (kind === 'in' ? setup.inputPorts : setup.outputPorts);
      portViews[kind] = list.map((_, i) => {
        const p = names && names[i];
        const name = p ? p.name + (p.channel === null ? ' ✕' : '') : (kind === 'in' ? 'IN ' : 'OUT ') + (i + 1);
        return portMeter(name, () => client.resetPeaks().catch((e) => toast(describeError(e))));
      });
      $(kind === 'in' ? 'ports-in' : 'ports-out').replaceChildren(...portViews[kind].map((m) => m.root));
    }
  }

  function updateHeader(t) {
    const h = t.host;
    const sr = h.sampleRate || (client.state.hello && client.state.hello.sampleRate) || 48000;
    $('st-rate').textContent = (sr / 1000).toFixed(1).replace('.', ',') + ' kHz';
    $('st-block').textContent = `${h.bufferFrames} fr · ${((h.bufferFrames / sr) * 1000).toFixed(3).replace('.', ',')} ms`;
    $('st-lat').textContent = `Latenza ${t.engine.latencySamples} smp`;
    $('graph-lat').textContent = `${t.engine.latencySamples} smp · ${((t.engine.latencySamples / sr) * 1000).toFixed(2).replace('.', ',')} ms`;
    const x = $('st-xrun');
    x.textContent = String(h.overloads);
    x.className = h.overloads > 0 ? 'bad' : 'ok';
    $('st-nan').textContent = 'NaN/Inf ' + t.engine.nonFiniteSamples;
    const ratio = h.budgetUs > 0 ? h.maxCallbackUs / h.budgetUs : 0;
    $('load-txt').textContent = `${h.maxCallbackUs.toFixed(0)} / ${h.budgetUs.toFixed(0)} µs`;
    $('load-rest').style.width = Math.max(0, 100 - ratio * 100) + '%';
  }

  // --- protocol events --------------------------------------------------------
  client
    .on('open', () => { $('conn-dot').classList.add('on'); $('st-conn').lastChild.textContent = 'connesso'; })
    .on('close', () => { $('conn-dot').classList.remove('on'); $('st-conn').lastChild.textContent = 'disconnesso'; })
    .on('hello', (h) => {
      $('st-mode').textContent = h.mode === 'sim' ? 'SIMULAZIONE' : 'LIVE';
      $('st-device').textContent = h.device || '—';
    })
    .on('catalog', () => { renderLibrary(); renderGraph(); })
    .on('setup', () => { portViews = { in: [], out: [] }; renderGraph(); })
    .on('graph', () => { portViews = { in: [], out: [] }; renderGraph(); tempoBar.refresh(); blockEditor.onGraph(graphDoc()); })
    .on('tempo', () => tempoBar.refresh())
    .on('param', (m) => {
      inspector.refreshParams();
      blockEditor.onParam(m);
      const node = graphDoc() && graphDoc().nodes.find((n) => n.id === m.node);
      if (node) graphView.setReadout(m.node, readoutOf(node, catalog().get(node.type)));
    })
    .on('requestError', (e) => toast(describeError(e)))
    .on('error', (e) => { if (e.id === undefined) toast(describeError(e)); })
    .on('telemetry', (t) => {
      buildPorts(t);
      t.inputs.forEach((m, i) => portViews.in[i] && portViews.in[i].set(m));
      t.outputs.forEach((m, i) => portViews.out[i] && portViews.out[i].set(m));
      graphView.update(t);
      inspector.update(t);
      blockEditor.onTelemetry(t);
      updateHeader(t);
    });

  // --- controls ---------------------------------------------------------------
  $('lib-search').oninput = renderLibrary;
  $('btn-reset').onclick = () => client.resetPeaks().catch((e) => toast(describeError(e)));
  $('btn-save').onclick = () => {
    const g = graphDoc();
    if (!g) return;
    const blob = new Blob([JSON.stringify(g, null, 2) + '\n'], { type: 'application/json' });
    const a = el('a', { href: URL.createObjectURL(blob), download: (g.name || 'preset') + '.json' });
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 1000);
  };
  $('btn-open').onclick = () => $('file-open').click();
  $('file-open').onchange = async (e) => {
    const file = e.target.files[0];
    e.target.value = '';
    if (!file) return;
    let doc;
    try {
      doc = JSON.parse(await file.text());
    } catch (err) {
      return toast('File non valido: ' + err.message);
    }
    load(doc);
  };
  // Delete with nothing focused removes the selected block; a focused block
  // handles Delete itself. Other controls (knobs, buttons, search) keep their keys.
  document.addEventListener('keydown', (e) => {
    if (!selected || e.key !== 'Delete') return;
    const a = document.activeElement;
    if (a && a !== document.body) return;
    e.preventDefault();
    remove(selected);
  });
})();
