/*
 * Hephaestus LIVE wiring (docs/adr/0005-live-console.md): protocol client ↔
 * header (show, snapshots, GO, layers, status), strip bank, the drawer
 * (setup, matrix, sidechain, buses) and the full editor of an item in an
 * overlay. Everything played during a show is a parameter (param.set,
 * param.batch); the show's own data (names, snapshots) is the graph's "ui"
 * object. Building the console (live-layout.js) loads a new graph.
 */
(function () {
  'use strict';

  const I18n = window.HepI18n;
  I18n.init();
  I18n.applyDom();
  const { t } = I18n;
  window.Hep.param.localize({ num: I18n.num, on: t('common.on'), off: t('common.off') });
  window.HepMarquee.watch(document.body, ['.strip-name b', '.cname', '.show-box strong', '.show-box small', '.card .p', '.card .s', '.scene-row .name', '.tile-label']);
  const L = window.HepLiveModel;
  const Y = window.HepLiveLayout;
  const Edit = window.HepLiveEdit;
  const { el } = window.HepWidgets;
  const $ = (id) => document.getElementById(id);
  const TOAST_MS = 5000;

  const Endpoint = window.HepEndpoint;
  const endpoint = Endpoint.resolve(location, window.localStorage);
  if (endpoint.mustPair) {
    location.assign(Endpoint.pairUrl(location)); // a device's page, not paired yet
    return;
  }
  const client = window.Hep.connect(endpoint.url);
  Endpoint.watch(client, endpoint, location, window.localStorage);
  document.title = t('live.title');

  // --- feedback ---------------------------------------------------------------
  let toastTimer = null;
  /** The toast box; a dialog that rebuilt its content may have taken it away: make a new one. */
  function toastBox() {
    const found = $('toast');
    if (found) return found;
    const box = document.createElement('div');
    box.className = 'toast';
    box.id = 'toast';
    box.setAttribute('role', 'status');
    document.body.append(box);
    return box;
  }

  function toast(text) {
    const box = toastBox();
    const modal = [...document.querySelectorAll('dialog[open]')].pop();
    const host = modal || document.body;
    if (box.parentNode !== host) host.append(box);
    box.textContent = text;
    box.classList.add('show');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => box.classList.remove('show'), TOAST_MS);
  }
  const describeError = (e) => (e && e.code ? I18n.errorText(e.code) + (e.message ? ': ' + e.message : '') : (e && e.message) || t('errors.unknown'));
  const report = (e) => toast(describeError(e));
  if (endpoint.ignored) toast(t('toast.addressIgnored', { address: Endpoint.DEFAULT_ADDRESS }));

  // --- state ------------------------------------------------------------------
  const graphDoc = () => client.state.graph && client.state.graph.graph;
  const show = () => L.showOf(graphDoc());
  const rawTypes = () => client.nodeTypes();
  let selected = null;
  let layer = 'main';
  let soloed = new Set();
  let budget = 0;

  function descriptor(id) {
    const node = graphDoc() && graphDoc().nodes.find((n) => n.id === id);
    const d = node && rawTypes().get(node.type);
    return d ? I18n.localizeDescriptor(d) : null;
  }

  const typeName = (type) => {
    const d = rawTypes().get(type);
    return d ? I18n.localizeDescriptor(d).name : type;
  };

  const device = () => (client.state.setup && client.state.setup.device) || null;
  const ROOM = { input: () => show().channels.length < L.MAX_CHANNELS, sub: () => show().subs.length < L.MAX_SUBS, fx: () => show().fx.length < L.MAX_BUSES };

  const ctx = {
    client, t, num: I18n.num, show, graph: graphDoc, descriptor, typeName, report, toast, describeError,
    budgetUs: () => budget,
    selected: () => selected,
    layer: () => layer,
    soloed: () => soloed,
    select(id) { selected = id; strips.refresh(); },
    setLayer(l) { layer = l; renderLayers(); strips.refresh(); },
    setParam(node, param, value) { client.setParam(node, param, value); },
    /** Names, colours: only the "ui" object changes. */
    changeShow(change) {
      try {
        client.setUi(change(show())).catch(report);
      } catch (e) { report({ message: e.message }); }
    },
    /** Layout, inputs, inserts, keys, engines: graphOf(graph, show) is the new console; the audio restarts briefly. */
    rebuild(graphOf) {
      let next;
      try {
        next = graphOf(graphDoc(), show());
      } catch (e) {
        report({ message: e.message });
        return Promise.reject(e);
      }
      return client.loadGraph(next).then(() => toast(t('live.rewired')), (e) => { report(e); throw e; });
    },
    rename(id) {
      const s = show();
      const item = Edit.itemOf(s, id);
      if (item) renamer.open(id, item, Edit.labelOf(s, id, t).name);
    },
    edit(id) { channel.open(id === 'main' ? 'main' : id); },
    room: (group) => Boolean(show()) && ROOM[group](),
    add(group) {
      if (group === 'sub') { ctx.rebuild((g, s) => Y.change(g, Y.addSub(s))).catch(() => {}); return; }
      setup.reveal(group === 'input' ? 'channels' : 'buses');
      tabs.open('setup');
    },
    deviceIo: () => (device() ? { inputs: device().inputs || 0, outputs: device().outputs || 0 } : null),
    deviceName: () => (client.state.hello && client.state.hello.device) || '',
    openAudio: () => audio.open(),
    refreshSetup: () => { if (tabs.tab() === 'setup') tabs.render(); },
    toggleSolo(id) {
      const next = new Set(soloed);
      if (next.has(id)) next.delete(id); else next.add(id);
      soloed = next;
      applySolo();
    },
  };

  const renamer = Edit.renameDialog(ctx);
  const midiPanel = window.HepMidiPanel.create({ client, graph: graphDoc, catalog: rawTypes, toast, describeError });
  const audio = window.HepAudioPanel.create({ client, toast, describeError });
  const setup = window.HepLiveSetup.create(ctx);
  ctx.setup = setup;
  const files = window.HepAssetManager.create({ client, toast, describeError });
  ctx.pickFile = (request) => files.open(request);
  const channel = window.HepLiveChannel.create(ctx);
  const strips = window.HepLiveStrips.create($('strips'), ctx);
  const scenes = window.HepLiveScenes.create($('scenes'), $('btn-scenes'), {
    t, show, valueOf: (node, param) => client.valueOf(node, param), recall: (i) => recall(i), changed: () => renderShowLine(),
  });
  const tabs = window.HepLiveTabs.create({ plate: $('tabs-plate'), tabs: $('tabs'), help: $('tab-help'), body: $('tab-body') }, ctx);

  /** Sends only the cuts that change; the engine glides every one of them. */
  function applySolo() {
    const g = graphDoc();
    if (!g) return;
    const list = L.soloChanges(g, soloed).filter((c) => client.valueOf(c.node, c.param) !== c.value);
    if (list.length) client.setParams(list).catch(report);
    strips.refresh();
  }

  // --- header -----------------------------------------------------------------
  function renderLayers() {
    const s = show();
    const list = s ? L.layers(s) : ['main'];
    if (!list.includes(layer)) layer = 'main';
    $('layers').replaceChildren(...list.map((l) => el('button', {
      class: 'mbtn' + (l === layer ? ' on' : ''), type: 'button', 'aria-pressed': String(l === layer),
      text: l === 'main' ? t('live.layerMain') : Edit.labelOf(s, l, t).num,
      title: l === 'main' ? null : Edit.labelOf(s, l, t).name,
      onclick: () => ctx.setLayer(l),
    })));
    const banner = $('sof-banner');
    banner.hidden = layer === 'main';
    banner.textContent = layer === 'main' ? '' : t('live.sendsOnFader', { fx: Edit.labelOf(s, layer, t).num + ' · ' + Edit.labelOf(s, layer, t).name });
  }

  function renderShowLine() {
    const s = show();
    const snaps = (s && s.snapshots) || [];
    const current = s ? s.current : -1;
    const picked = scenes ? scenes.picked() : null;
    const ready = picked !== null && Boolean(snaps[picked]);
    $('show-box').classList.toggle('ready', ready);
    $('show-line').textContent = ready ? t('live.sceneReadyLine', { n: picked + 1, total: snaps.length })
      : t('live.showLine', { name: (s && s.name) || t('live.untitled'), n: current + 1, total: snaps.length });
    const shown = ready ? snaps[picked] : snaps[current];
    $('snap-name').textContent = shown ? shown.name : t('live.noSnapshot');
    $('snap-go').disabled = !s || (!ready && current + 1 >= snaps.length);
    $('snap-go').classList.toggle('armed', ready);
    $('snap-go').title = ready ? t('live.goPicked') : t('live.goTitle');
    $('btn-store').disabled = !s;
    $('btn-save').disabled = !s;
  }

  let lastHost = {};
  function renderStatus(tele) {
    const h = (tele && tele.host) || {};
    if (h.sampleRate) lastHost = h;
    if (h.sampleRate) $('st-rate').textContent = t('live.rateLine', { rate: I18n.num(h.sampleRate / 1000, 1), frames: h.bufferFrames });
    budget = h.budgetUs || budget;
    const g = graphDoc();
    if (g) $('st-io').textContent = t('live.ioLine', { inputs: g.io.inputs, outputs: g.io.outputs });
    const x = $('st-xrun');
    x.textContent = String(h.overloads || 0);
    x.className = h.overloads > 0 ? 'bad' : 'ok';
    if (h.budgetUs) $('st-dsp').textContent = t('live.dsp', { pct: Math.round((h.maxCallbackUs / h.budgetUs) * 100) });
  }

  function renderDevice() {
    const hello = client.state.hello;
    $('st-device').textContent = hello ? (hello.mode === 'sim' ? t('audio.simulation') : hello.device || '—') : '—';
  }

  // --- snapshots --------------------------------------------------------------
  async function recall(index) {
    const s = show();
    const snap = s && s.snapshots[index];
    if (!snap) return;
    try {
      await client.recallSnapshot(index);
      toast(t('live.recalled', { n: index + 1, name: snap.name }));
    } catch (e) { report(e); }
  }

  async function store() {
    const s = show();
    if (!s) return;
    const at = s.current + 1;
    const snap = L.capture(graphDoc(), rawTypes(), t('live.snapshotName', { n: s.snapshots.length + 1 }));
    const snapshots = [...s.snapshots.slice(0, at), snap, ...s.snapshots.slice(at)];
    try {
      await client.setUi(Object.assign({}, s, { snapshots, current: at }));
      toast(t('live.stored', { n: at + 1 }));
    } catch (e) { report(e); }
  }

  // --- show: save, new ----------------------------------------------------------
  function askName() {
    const s = show();
    const input = $('save-name');
    input.value = (s && s.name) || '';
    $('save-dialog').showModal();
    input.focus();
  }

  async function save(name) {
    const s = show();
    const clean = name.trim();
    if (!s || !clean) return;
    try {
      await client.setUi(Object.assign({}, s, { name: clean }));
      await client.saveRig(clean);
      toast(t('live.saved', { name: clean }));
    } catch (e) { report(e); }
  }

  /** An empty console for the interface: the engineer builds it from the Setup drawer. */
  async function newShow() {
    const io = ctx.deviceIo() || (graphDoc() ? graphDoc().io : { inputs: 2, outputs: 2 });
    const s = L.defaultShow(io);
    try {
      await client.loadGraph(L.buildGraph(s));
      toast(t('live.built', { inputs: s.io.inputs, outputs: s.io.outputs }));
      setup.reveal('channels');
      tabs.open('setup');
    } catch (e) { report(e); }
  }

  // --- rendering ----------------------------------------------------------------
  let lastGeneration = null;
  function rebuildView() {
    const s = show();
    $('console').hidden = !s;
    $('tabs-plate').hidden = !s;
    $('no-show').hidden = Boolean(s) || !graphDoc();
    const io = ctx.deviceIo();
    $('btn-new-show').title = t('live.newShowTitle', { inputs: io ? io.inputs : 0, outputs: io ? io.outputs : 0 });
    renderLayers();
    scenes.refresh();
    renderShowLine();
    strips.build();
    tabs.render();
  }
  let refreshQueued = false;
  function queueRefresh() {
    if (refreshQueued) return;
    refreshQueued = true;
    requestAnimationFrame(() => {
      refreshQueued = false;
      strips.refresh();
      tabs.refresh();
    });
  }

  client
    .on('open', () => { $('conn-dot').classList.add('on'); $('st-conn-text').textContent = t('live.connected'); })
    .on('close', () => { $('conn-dot').classList.remove('on'); $('st-conn-text').textContent = t('live.disconnected'); })
    .on('hello', () => { renderDevice(); audio.onStream(); })
    .on('setup', () => { audio.onStream(); ctx.refreshSetup(); })
    .on('graph', (msg) => {
      // A new console starts with nothing soloed: clear cuts a previous page left behind.
      if (msg.generation !== lastGeneration) {
        lastGeneration = msg.generation;
        soloed = new Set();
        if (show()) applySolo();
      }
      rebuildView();
      channel.onGraph(graphDoc());
    })
    .on('ui', () => { scenes.refresh(); renderShowLine(); renderLayers(); strips.build(); tabs.render(); })
    .on('param', (msg) => { channel.onParam(msg); queueRefresh(); })
    .on('params', queueRefresh)
    .on('bypass', queueRefresh)
    .on('requestError', report)
    .on('assets', () => files.refresh())
    .on('midi', () => midiPanel.refresh())
    .on('rigs', () => { midiPanel.refresh(); shows.refresh(); })
    .on('midi.activity', (a) => midiPanel.onActivity(a))
    .on('telemetry', (tele) => {
      renderStatus(tele);
      strips.meters(tele);
      tabs.meters(tele);
      channel.onTelemetry(tele);
    });

  // --- controls -------------------------------------------------------------------
  $('snap-go').onclick = () => scenes.go();
  $('btn-store').onclick = store;
  $('btn-save').onclick = askName;
  $('btn-new-show').onclick = newShow;
  const shows = window.HepLiveShows.create({ client, t, toast, report, newShow });
  const settings = window.HepLiveSettings.create({
    t, I18n,
    audioLine: () => {
      const hello = client.state.hello;
      if (!hello || !lastHost.sampleRate) return t('live.settingsAudioNone');
      const name = hello.mode === 'sim' ? t('audio.simulation') : hello.device || '—';
      return t('live.settingsAudio', { device: name, rate: I18n.num(lastHost.sampleRate / 1000, 1), frames: lastHost.bufferFrames });
    },
    showLine: () => {
      const s = show();
      return s ? t('live.settingsShow', { name: s.name || t('live.untitled'), n: s.snapshots.length }) : t('live.settingsShowNone');
    },
    openAudio: () => audio.open(), openShows: () => shows.open(), openMidi: () => midiPanel.open(),
  });
  $('btn-settings').onclick = () => settings.open();
  $('btn-open-show').onclick = () => shows.open();
  $('save-form').onsubmit = (e) => {
    e.preventDefault();
    $('save-dialog').close();
    save($('save-name').value);
  };
  $('save-cancel').onclick = () => $('save-dialog').close();
  renderShowLine();
})();
