/*
 * Editor wiring: protocol client ↔ header, block library, graph view,
 * block editor and port meters. Graph edits are computed with HepGraph and sent
 * as graph.load: the engine validates, compiles off the audio thread and
 * swaps atomically, so a rejected edit changes nothing.
 */
(function () {
  'use strict';

  const I18n = window.HepI18n;
  I18n.init();
  I18n.applyDom();
  // Labels never wrap: too long ones scroll back and forth (lib/marquee.js).
  window.HepMarquee.watch(document.body, ['.etch', '.cname', '.branch-slot .sub', '.insp-meters .info > *']);
  const { t } = I18n;
  window.Hep.param.localize({ num: I18n.num, on: t('common.on'), off: t('common.off') });
  const { el } = window.HepWidgets;
  const G = window.HepGraph;
  const $ = (id) => document.getElementById(id);
  const TOAST_MS = 6000;
  const MAX_NODES = 320; // kMaxGraphNodes
  const DSP_AMBER = 0.7; // callback share of the budget: amber, then red (the old load bar marks)
  const DSP_RED = 0.9;
  const SIM_PORTS = 8;   // a simulated interface offers the reference ports (core/audio io_profile)
  const MAX_PORTS = 16;

  const Endpoint = window.HepEndpoint;
  const endpoint = Endpoint.resolve(location, window.localStorage);
  if (endpoint.mustPair) {
    location.assign(Endpoint.pairUrl(location)); // a device's page, not paired yet
    return;
  }
  const client = window.Hep.connect(endpoint.url);
  Endpoint.watch(client, endpoint, location, window.localStorage);

  let selected = null;

  // --- feedback -------------------------------------------------------------
  let toastTimer = null;
  /** The toast box; a dialog that rebuilt its content may have taken it away: make a new one. */
  function toastBox() {
    const found = $('toast');
    if (found) return found;
    const box = document.createElement('div');
    box.className = 'toast';
    box.id = 'toast';
    box.setAttribute('role', 'alert');
    document.body.append(box);
    return box;
  }

  function toast(text) {
    const box = toastBox();
    // A modal dialog sits in the top layer: show the toast inside it, or it stays hidden behind.
    const modal = [...document.querySelectorAll('dialog[open]')].pop();
    const host = modal || document.body;
    if (box.parentNode !== host) host.append(box);
    box.textContent = text;
    box.classList.add('show');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => box.classList.remove('show'), TOAST_MS);
  }
  /** Protocol error → text: the code in the user's language, then the engine's own (English) details. */
  function describeError(e) {
    if (!e) return t('errors.unknown');
    const diags = (e.diagnostics || []).filter((d) => d.severity !== 'warning').map((d) => '• ' + d.message + (d.path ? ' (' + d.path + ')' : ''));
    return [(e.code ? I18n.errorText(e.code) + ': ' : '') + (e.message || ''), ...diags].join('\n');
  }
  if (endpoint.ignored) toast(t('toast.addressIgnored', { address: Endpoint.DEFAULT_ADDRESS }));
  if (endpoint.missingToken) toast(t('toast.missingToken'));

  // --- helpers --------------------------------------------------------------
  // Block descriptors in the user's language (memoised copies; the engine's labels stay in enumKeys).
  const catalog = () => new Map([...client.nodeTypes()].map(([k, d]) => [k, I18n.localizeDescriptor(d)]));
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
        return toast(e.i18n ? t(e.i18n, e.vars) : e.message);
      }
      if (!edit) return;
      try {
        const ack = await client.loadGraph(edit.doc);
        graphView.setEngineWarnings(window.HepEngineWarnings.fromAck(ack)); // e.g. latency not compensated at a sum
        selected = edit.select;
        renderGraph();
      } catch (e) {
        toast(t('toast.editRejected') + '\n' + describeError(e));
      }
    });
    return editQueue;
  }

  /** Hooks a parameter to a block's level (route) or unhooks it (null). */
  function setSidechain(nodeId, paramId, route) {
    const S = window.HepSidechain;
    return enqueue((g) => ({ doc: route ? S.set(g, nodeId, paramId, route) : S.remove(g, nodeId, paramId), select: nodeId }));
  }

  // --- parallel chains and moves (graph-parallel.js) ---
  const Par = window.HepGraphParallel;
  const PARALLEL = 'hep:parallel'; // library pseudo-type: a split + mix pair

  /** A library block on a cable ("<key>") or an open end ("open:<end>"): the edit, or null. */
  function insertBlock(g, key, type) {
    if (!key) {
      toast(t('toast.noCable'));
      return null;
    }
    if (type === PARALLEL) {
      if (key.startsWith('open:')) return toast(t('io.splitOnCable')), null;
      const doc = Par.insertParallel(g, catalog(), key, 2);
      return { doc, select: doc.nodes.find((n) => n.type === G.SPLIT && !g.nodes.some((x) => x.id === n.id)).id };
    }
    const id = G.uniqueId(g, baseId(type));
    return { doc: window.HepGraphWire.insertAt(g, catalog(), key, type, id), select: id };
  }

  function insert(cableKeyOf, type) {
    if (rigIo.PSEUDO.has(type)) return typeof cableKeyOf === 'function' ? rigIo.click(type) : rigIo.insert(cableKeyOf, type);
    enqueue((g) => insertBlock(g, typeof cableKeyOf === 'function' ? cableKeyOf(g) : cableKeyOf, type));
  }

  function move(key, id) {
    enqueue((g) => {
      if (!g.nodes.some((n) => n.id === id)) return null;
      // The block keeps the mono/stereo the player chose, where its new place allows it.
      const doc = Width.reapply(Par.moveNode(g, catalog(), id, key), catalog(), id, Width.widthOf(g, catalog(), id));
      return doc === g ? null : { doc, select: id };
    });
  }

  function remove(id) {
    enqueue((g) => (g.nodes.some((n) => n.id === id) ? { doc: Par.remove(g, catalog(), id), select: null } : null));
  }

  const branchEdit = (fn) => enqueue((g) => ({ doc: fn(g), select: selected }));
  const addBranch = (id) => branchEdit((g) => Par.addBranch(g, catalog(), id));
  const removeBranch = (id, b) => branchEdit((g) => {
    const doc = Par.removeBranch(g, catalog(), id, b);
    if (!doc.nodes.some((n) => n.id === selected)) selected = null; // the parallel dissolved
    return doc;
  });

  // --- inputs, outputs and free wiring (ADR-0007: graph-ends.js, graph-wire.js) ----------
  /** Ports the interface offers and their names: what the IN and OUT cards pick from. */
  function interfacePorts(g) {
    const setup = client.state.setup || {};
    const sim = client.state.hello && client.state.hello.mode === 'sim';
    const count = (device, own) => Math.min(MAX_PORTS, Math.max(own, sim ? SIM_PORTS : device || 0));
    const names = (list) => (list || []).map((p) => (p && p.name) || '');
    return { in: count(setup.deviceInputs, g.io.inputs), out: count(setup.deviceOutputs, g.io.outputs),
      names: { in: names(setup.inputPorts), out: names(setup.outputPorts) } };
  }
  const rigIo = window.HepRigIoActions.create({
    enqueue, catalog, ports: interfacePorts, selected: () => selected, toast, t,
    insertBlock: (g, target, type) => insertBlock(g, target, type),
  });

  function load(doc) {
    enqueue(() => ({ doc, select: null }));
  }

  // --- views ----------------------------------------------------------------
  const graphView = window.HepGraphView.create($('graph'), {
    onSelect(id) { selected = id; renderGraph(); },
    presetOf,
    onInsert: insert,
    onMove: move,
    onRemove: remove,
    onOpen: (id) => openEditor(id),
    onBypass: (id) => toggleBypass(id),
    onEndPort: (id, port) => rigIo.rebind(id, port),
    onEndWidth: (id, stereo) => rigIo.setWidth(id, stereo),
    onEndRemove: (id) => rigIo.remove(id),
    onConnect: (from, to) => rigIo.connect(from, to),
    onInsertAtSocket: (to, type) => rigIo.inToSocket(to, type),
  });

  function toggleBypass(id) {
    client.setBypass(id, !client.isBypassed(id)).catch((e) => toast(describeError(e)));
  }

  function setParam(n, p, v) {
      client.setParam(n, p, v);
      const node = graphDoc().nodes.find((x) => x.id === n);
      if (node) graphView.setReadout(n, readoutOf(Object.assign({}, node, { params: Object.assign({}, node.params, { [p]: v }) }), catalog().get(node.type)));
  }

  /** Mono/stereo of a block, from the wiring of the current graph. */
  const channelsOf = (id) => G.channelMode(graphDoc(), catalog(), id);
  const Width = window.HepGraphWidth;
  const widthOf = (id) => (graphDoc() && graphDoc().nodes.some((n) => n.id === id) ? Width.widthOf(graphDoc(), catalog(), id) : null);
  const setBlockWidth = (id, side, stereo) =>
    enqueue((g) => ({ doc: side === 'input' ? Width.setInput(g, catalog(), id, stereo) : Width.setOutput(g, catalog(), id, stereo), select: id }));

  // --- files of the blocks (IR, NAM: ADR-0003) -----------------------------------
  const Assets = window.HepAssets;
  function setAsset(nodeId, slot, assetId) {
    enqueue((g) => (g.nodes.some((n) => n.id === nodeId) ? { doc: Assets.withAsset(g, nodeId, slot, assetId), select: nodeId } : null));
  }
  async function importAsset(nodeId, slot, file) {
    const kind = Assets.kindOfFile(file.name);
    if (kind !== slot.kind) return toast(t('toast.assetWrongKind', { name: file.name, kind: t('assets.kind.' + slot.kind) }));
    if (file.size > Assets.MAX_BYTES) return toast(t('toast.assetTooLarge', { name: file.name, mb: Assets.MAX_BYTES >> 20 }));
    toast(t('assets.importing', { name: file.name }));
    try {
      const data = Assets.toBase64(new Uint8Array(await file.arrayBuffer()));
      const ack = await client.importAsset(file.name, data);
      toast(t(ack.existed ? 'toast.assetExisted' : 'toast.assetImported', { name: ack.asset.name }));
      setAsset(nodeId, slot.id, ack.asset.id);
    } catch (e) {
      toast(t('toast.assetRejected', { name: file.name }) + '\n' + describeError(e));
    }
  }

  const files = window.HepAssetManager.create({ client, toast, describeError });
  const rigs = window.HepRigBrowser.create({ catalog, graph: graphDoc, load: (doc) => load(doc), toast, client, describeError,
    loaded: (rig) => rigBar.fromLibrary(rig) });
  const rigBar = window.HepRigBar.create({ client, catalog, graph: graphDoc, load: (doc) => load(doc), openLibrary: () => rigs.open(), toast, describeError });
  $('rig-nav-host').replaceWith(rigBar.nav);
  { // One main display: the rig's name, then its tempo and TAP (canvas Main).
    const name = rigBar.nav.querySelector('.rig-lcd');
    const display = el('div', { class: 'lcd rig-display' });
    name.replaceWith(display);
    display.append(name, $('tempo'));
  }
  $('header-buttons').append(...rigBar.buttons);
  const audio = window.HepAudioPanel.create({ client, toast, describeError });
  const midiPanel = window.HepMidiPanel.create({ client, graph: graphDoc, catalog, toast, describeError });
  function browseAssets(nodeId, slot) {
    files.open({ kind: slot.kind, slotName: slot.name, current: Assets.assetOf(graphDoc() && graphDoc().nodes.find((x) => x.id === nodeId), slot.id),
      onPick: (id) => setAsset(nodeId, slot.id, id) });
  }

  // --- block presets (preset-bar.js): factory ones ship with the page, the user's live in the engine ---
  const PM = window.HepPresetModel;
  /** The name of the preset the block sounds as now, or null (shown on its card). */
  function presetOf(node, d) {
    if (!d || G.isRouting(node)) return null;
    const list = PM.entries(d.type, window.HepFactoryPresets || {}, client.presets(), I18n.presetName);
    const hit = list.find((e) => PM.matches(d, (id) => client.valueOf(node.id, id), e.preset, node.assets));
    return hit ? hit.name : null;
  }
  /** Values (and files, when they change) of a preset onto a block: files need a graph edit, values alone do not. */
  function applyPreset(nodeId, values, assets, setOne) {
    if (!assets) {
      for (const [id, v] of PM.changes(values, (id) => client.valueOf(nodeId, id))) setOne(id, v);
      return;
    }
    enqueue((g) => {
      const node = g.nodes.find((n) => n.id === nodeId);
      if (!node) return null;
      let doc = Object.assign({}, g, { nodes: g.nodes.map((n) => (n.id === nodeId ? Object.assign({}, n, { params: Object.assign({}, n.params, values) }) : n)) });
      for (const [slot, id] of Object.entries(assets)) doc = Assets.withAsset(doc, nodeId, slot, id);
      return { doc, select: nodeId };
    });
  }
  /** local: the block editor's own view of the values (it shows knobs before the engine echoes them). */
  function presetBar(nodeId, local) {
    const node = () => graphDoc() && graphDoc().nodes.find((n) => n.id === nodeId);
    const d = node() && catalog().get(node().type);
    if (!d || !d.params.some((p) => p.type !== 'trigger')) return null;
    const valueOf = local ? local.valueOf : (id) => client.valueOf(nodeId, id);
    const setOne = local ? local.set : (id, v) => setParam(nodeId, id, v);
    return window.HepPresetBar.create({
      nodeId,
      descriptor: () => d,
      valueOf,
      assets: () => Object.assign({}, node() && node().assets),
      apply: (values, assets) => applyPreset(nodeId, values, assets, setOne),
      userPresets: () => client.presets(),
      save: (name, params, assets) => client.savePreset(d.type, name, params, assets),
      remove: (name) => client.removePreset(d.type, name),
      toast,
      describeError,
    });
  }

  const blockTools = window.HepBlockTools.create({
    addBranch,
    removeBranch,
    browseAssets,
    categoryTrail: (path) => files.categoryTrail(path),
    channelsOf,
    widthOf,
    setWidth: setBlockWidth,
    assets: () => client.assets(),
    assetOf: (n, slot) => Assets.assetOf(graphDoc() && graphDoc().nodes.find((x) => x.id === n), slot),
    setAsset,
    importAsset,
    setBypass: (n, on) => client.setBypass(n, on).catch((e) => toast(describeError(e))),
    isBypassed: (n) => client.isBypassed(n),
    openMidi: (n) => midiPanel.open(n),
    midiCount: (n) => (client.midi() ? window.HepMidiModel.mappingsOf(client.midi(), n).length : 0),
    remove: (n) => { blockEditor.close(); remove(n); },
    feedable: (n) => (graphDoc() ? window.HepGraphMix.feedable(graphDoc(), catalog(), n) : []),
    ports: () => {
      const p = interfacePorts(graphDoc());
      return { count: p.in, names: p.names.in };
    },
    feed: (to, port) => rigIo.feed(to, port),
    openSources: (to) => (graphDoc() ? window.HepGraphMix.openSources(graphDoc(), catalog(), to) : []),
    feedFrom: (to, from) => rigIo.feedFrom(to, from),
  });

  const budgetUs = () => (client.state.telemetry ? client.state.telemetry.host.budgetUs : 0);
  const blockEditor = window.HepBlockEditor.create({
    client, budgetUs, toast, channelsOf,
    bpm: () => client.tempo(),
    setParam,
    presetBar,
    tools: (node, d) => blockTools.build(node, d),
    fullPage: true,
    // A mix declares eight branch levels: only those of its branches are shown.
    hidden: (q, d, node) => {
      const m = node && node.type === G.MIX && /^level_(\d+)$/.exec(q.id);
      return !!m && Number(m[1]) > G.branchCount(node);
    },
    graph: () => graphDoc(),
    typeName: (type) => (catalog().get(type) ? catalog().get(type).name : type),
    setSidechain,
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
    setBpm: (bpm) => client.setTempo(bpm).catch((e) => toast(t('toast.tempoRejected') + '\n' + describeError(e))),
  });

  function renderGraph() {
    const g = graphDoc();
    if (!g || !client.state.catalog) return;
    if (selected && !g.nodes.some((n) => n.id === selected)) selected = null;
    const cat = catalog();
    const focused = document.activeElement && document.activeElement.dataset ? document.activeElement.dataset.node : null;
    graphView.render(g, cat, client.state.setup, selected, readoutOf, interfacePorts(g));
    if (focused) graphView.focus(focused);
    $('graph-nodes').textContent = t('graph.nodes', { count: g.nodes.length, max: MAX_NODES });
    $('graph-title').textContent = t('graph.title', { inputs: g.io.inputs, outputs: g.io.outputs });
  }

  /** One library tile: icon over the name; click adds after the selection, drag drops on a cable. */
  function libTile({ type, name, title, badge = null, parallel = false }) {
    return el('button', {
      class: 'mbtn lib-item' + (parallel ? ' parallel' : ''), type: 'button', draggable: 'true', title: `${name} — ${title}`,
      'aria-label': name,
      onclick: () => insert((g) => G.cableAfter(g, selected), type),
      ondragstart: (e) => { e.dataTransfer.setData(window.HepGraphView.DRAG_TYPE, type); e.dataTransfer.effectAllowed = 'copy'; },
    }, window.HepIcons.svg(type, 24), el('span', { class: 'lib-name', text: name }), badge);
  }

  /** The library folds into a rail of icons; the choice is remembered on this browser. */
  const LIB_COLLAPSED_KEY = 'hep.editor.libraryCollapsed';
  function setLibraryCollapsed(collapsed) {
    const lib = $('library');
    lib.classList.toggle('collapsed', collapsed);
    const toggle = $('lib-toggle');
    toggle.setAttribute('aria-expanded', collapsed ? 'false' : 'true');
    const label = t(collapsed ? 'library.expand' : 'library.collapse');
    toggle.title = label;
    toggle.setAttribute('aria-label', label);
    try { localStorage.setItem(LIB_COLLAPSED_KEY, collapsed ? '1' : '0'); } catch (e) { /* storage disabled: lasts this page only */ }
  }
  function savedLibraryCollapsed() {
    try { return localStorage.getItem(LIB_COLLAPSED_KEY) === '1'; } catch (e) { return false; }
  }

  const sectionName = (id) => t(`library.sections.${id}`);

  function renderLibrary() {
    const L = window.HepLibraryModel;
    const filter = $('lib-search').value.trim().toLowerCase();
    // Search both the translated and the engine's English words, and the section name.
    const matches = (words) => !filter || words.join(' ').toLowerCase().includes(filter);
    const blocks = client.state.catalog.nodeTypes
      .filter((engine) => !G.isRouting(engine)) // split and mix come as the "Parallel" pair
      .map((engine) => ({ engine, d: I18n.localizeDescriptor(engine) }))
      .filter(({ engine, d }) => matches([d.name, d.type, d.categoryName, d.description, engine.name, engine.category, sectionName(L.sectionOf(d.category))]))
      .map(({ d }) => d);
    const types = new Set(client.state.catalog.nodeTypes.map((d) => d.type));
    const offerParallel = types.has(G.SPLIT) && types.has(G.MIX)
      && matches([t('library.parallel'), t('library.parallelTitle'), sectionName('util'), 'parallel split mix']);
    const parallel = offerParallel ? [{ type: PARALLEL, category: 'routing', name: t('library.parallel'), description: t('library.parallelTitle'), parallel: true }] : [];
    // IN, OUT and SPLIT: the rig's ends and a split whose branches end anywhere (ADR-0007).
    const ioTile = (type, key) => ({ type, category: 'io', name: t('library.io.' + key), description: t('library.io.' + key + 'Title'), parallel: true });
    const io = [ioTile(rigIo.IN, 'in'), ioTile(rigIo.OUT, 'out'), ...(types.has(G.SPLIT) ? [ioTile(rigIo.SPLIT, 'split')] : []),
      ...(types.has(G.MIX) ? [ioTile(rigIo.MIX, 'mix')] : [])]
      .filter((d) => matches([d.name, d.description, sectionName('io')]));
    // Parallel first in its section, then by name.
    const byName = (a, b) => (b.parallel ? 1 : 0) - (a.parallel ? 1 : 0) || a.name.localeCompare(b.name, I18n.lang());
    const items = L.group([...io, ...parallel, ...blocks], byName).flatMap((g) => [
      el('div', { class: 'lib-cat etch', text: sectionName(g.id) }),
      ...g.items.map((d) => libTile(d.parallel
        ? { type: d.type, name: d.name, title: d.description, parallel: true }
        : { type: d.type, name: d.name, title: d.description, badge: window.HepWidgets.channelBadge(G.capability(d)) })),
    ]);
    $('lib-list').replaceChildren(...(items.length ? items : [el('div', { class: 'sub', text: t('library.empty') })]));
  }

  function updateHeader(tele) {
    const h = tele.host;
    const sr = h.sampleRate || (client.state.hello && client.state.hello.sampleRate) || 48000;
    const lat = tele.engine.latencySamples;
    $('st-rate').textContent = I18n.num(sr / 1000, 1) + ' kHz';
    $('st-block').textContent = t('status.frames', { frames: h.bufferFrames });
    $('st-block').title = t('status.block', { frames: h.bufferFrames, ms: I18n.num((h.bufferFrames / sr) * 1000, 3) });
    $('st-lat').textContent = t('status.latency', { samples: lat });
    $('graph-lat').textContent = t('graph.latency', { samples: lat, ms: I18n.num((lat / sr) * 1000, 2) });
    const x = $('st-xrun');
    x.textContent = String(h.overloads);
    x.className = h.overloads > 0 ? 'bad' : 'ok';
    const nan = tele.engine.nonFiniteSamples;
    $('st-nan').hidden = !nan;
    $('st-nan').textContent = 'NaN/Inf ' + nan;
    const ratio = h.budgetUs > 0 ? h.maxCallbackUs / h.budgetUs : 0;
    const load = $('load-txt');
    load.textContent = t('status.dsp', { pct: Math.round(ratio * 100) });
    load.title = t('status.dspTitle', { max: h.maxCallbackUs.toFixed(0), budget: h.budgetUs.toFixed(0) });
    load.className = ratio >= DSP_RED ? 'bad' : ratio >= DSP_AMBER ? 'warn' : '';
  }

  // --- protocol events --------------------------------------------------------
  client
    .on('open', () => { $('conn-dot').classList.add('on'); $('st-conn').lastChild.textContent = t('status.connected'); })
    .on('close', () => { $('conn-dot').classList.remove('on'); $('st-conn').lastChild.textContent = t('status.disconnected'); })
    .on('hello', (h) => {
      $('st-device').textContent = h.mode === 'sim' ? t('audio.simulation') : h.mode === 'plugin' ? t('status.plugin') : (h.device || '—');
      $('st-device').title = $('st-device').textContent;
      // Inside a DAW the host owns the audio device and the MIDI ports.
      $('btn-audio').hidden = h.mode === 'plugin';
      $('btn-midi').hidden = h.mode === 'plugin';
      audio.onStream();
    })
    .on('catalog', () => { renderLibrary(); renderGraph(); })
    .on('setup', () => { renderGraph(); audio.onStream(); })
    .on('graph', () => { renderGraph(); rigBar.onGraph(); tempoBar.refresh(); blockEditor.onGraph(graphDoc()); })
    .on('tempo', () => tempoBar.refresh())
    .on('bypass', () => { renderGraph(); rigBar.render(); blockEditor.refresh(); })
    .on('midi', (m) => { onMidiState(m); midiPanel.refresh(); blockEditor.refresh(); })
    .on('rigs', () => { midiPanel.refresh(); rigs.refresh(); rigBar.onRigs(); })
    .on('midi.activity', (a) => { midiPanel.onActivity(a); flashMidi(); })
    .on('assets', () => { blockEditor.refresh(); files.refresh(); })
    .on('presets', () => blockEditor.refresh())
    .on('param', (m) => {
      if (m.param === 'bands') renderGraph(); // a graphic EQ's band count rebuilds its faders
      blockEditor.onParam(m);
      const node = graphDoc() && graphDoc().nodes.find((n) => n.id === m.node);
      if (node) graphView.setReadout(m.node, readoutOf(node, catalog().get(node.type)), presetOf(node, catalog().get(node.type)));
      rigBar.render();
    })
    .on('requestError', (e) => toast(describeError(e)))
    .on('error', (e) => { if (e.id === undefined) toast(describeError(e)); })
    .on('telemetry', (tele) => {
      graphView.update(tele);
      blockEditor.onTelemetry(tele);
      updateHeader(tele);
    });

  // --- language ---------------------------------------------------------------
  // Switching reloads the page: every view is rebuilt in the new language and the
  // engine keeps its state (graph, parameters, tempo), so nothing is lost.
  $('lang').replaceChildren(...I18n.languages().map((l) => el('button', {
    class: 'mbtn' + (l.code === I18n.lang() ? ' on' : ''), type: 'button', text: l.code.toUpperCase(), title: l.name,
    'aria-pressed': String(l.code === I18n.lang()), lang: l.code,
    onclick: () => {
      if (l.code === I18n.lang()) return;
      I18n.save(l.code);
      const url = new URL(location.href);
      url.searchParams.delete('lang');
      location.replace(url.href);
    },
  })));

  // --- controls ---------------------------------------------------------------
  $('lib-search').oninput = renderLibrary;
  $('lib-toggle').onclick = () => setLibraryCollapsed(!$('library').classList.contains('collapsed'));
  setLibraryCollapsed(savedLibraryCollapsed());
  $('btn-reset').onclick = () => client.resetPeaks().catch((e) => toast(describeError(e)));
  // Header menu (gear): audio, MIDI, files, open, export, language; closes on any choice or outside click.
  const menu = $('header-menu');
  const setMenu = (open) => { menu.hidden = !open; $('btn-menu').setAttribute('aria-expanded', String(open)); };
  $('btn-menu').onclick = (e) => { e.stopPropagation(); setMenu(menu.hidden); };
  menu.addEventListener('click', (e) => { if (e.target.closest('.mbtn') && !e.target.closest('.lang')) setMenu(false); });
  document.addEventListener('click', (e) => { if (!menu.hidden && !menu.contains(e.target)) setMenu(false); });
  document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && !menu.hidden) setMenu(false); });
  $('btn-export').onclick = () => {
    const g = graphDoc();
    if (!g) return;
    const blob = new Blob([JSON.stringify(g, null, 2) + '\n'], { type: 'application/json' });
    const a = el('a', { href: URL.createObjectURL(blob), download: (g.name || 'preset') + '.json' });
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 1000);
  };
  $('btn-open').onclick = () => $('file-open').click();
  $('btn-files').onclick = () => files.open();
  $('btn-rigs').onclick = () => rigs.open();
  $('btn-audio').onclick = () => audio.open();
  $('btn-midi').onclick = () => midiPanel.open();

  // --- MIDI: header light, learn feedback -------------------------------------
  let midiLight = null;
  function flashMidi() {
    $('midi-led').classList.add('on');
    clearTimeout(midiLight);
    midiLight = setTimeout(() => $('midi-led').classList.remove('on'), 120);
  }
  let wasLearning = null;
  function onMidiState(m) {
    if (wasLearning && !m.learning) {
      const made = m.mappings.find((x) => x.action === wasLearning.action && x.node === wasLearning.node &&
        x.param === wasLearning.param);
      if (made) toast(t('midi.learned', { source: window.HepMidiModel.sourceText(made, t) }));
    }
    wasLearning = m.learning;
    renderGraph();
  }
  $('file-open').onchange = async (e) => {
    const file = e.target.files[0];
    e.target.value = '';
    if (!file) return;
    let doc;
    try {
      doc = JSON.parse(await file.text());
    } catch (err) {
      return toast(t('toast.badFile', { reason: err.message }));
    }
    load(doc);
  };
  // Delete with nothing focused removes the selected block; a focused block
  // handles Delete itself. Other controls (knobs, buttons, search) keep their keys.
  document.addEventListener('keydown', (e) => {
    if (!selected || (e.key !== 'Delete' && e.key.toLowerCase() !== 'b') || e.metaKey || e.ctrlKey || e.altKey) return;
    const a = document.activeElement;
    if (a && a !== document.body) return;
    e.preventDefault();
    if (e.key === 'Delete') remove(selected);
    else if (!G.isRouting(graphDoc().nodes.find((n) => n.id === selected) || {})) toggleBypass(selected);
  });
})();
