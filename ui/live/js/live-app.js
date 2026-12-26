/*
 * Hephaestus LIVE wiring (docs/adr/0005-live-console.md): protocol client ↔
 * header (show, snapshots, GO, layers, status), strip bank, selected channel
 * and tabs. Everything played during a show is a parameter (param.set,
 * param.batch); the show's own data (names, snapshots) is the graph's "ui"
 * object (graph.ui). Only "New show" loads a graph.
 */
(function () {
  'use strict';

  const I18n = window.HepI18n;
  I18n.init();
  I18n.applyDom();
  const { t } = I18n;
  window.Hep.param.localize({ num: I18n.num, on: t('common.on'), off: t('common.off') });
  window.HepMarquee.watch(document.body, ['.strip-name b', '.cname']);
  const L = window.HepLiveModel;
  const Edit = window.HepLiveEdit;
  const { el } = window.HepWidgets;
  const $ = (id) => document.getElementById(id);
  const TOAST_MS = 5000;
  const LAYERS = ['main', 'fx1', 'fx2', 'fx3', 'fx4'];

  const query = new URLSearchParams(location.search);
  const DEFAULT_ADDRESS = '127.0.0.1:8787';
  const LOCAL_ADDRESS = /^(127\.0\.0\.1|localhost|\[::1\]):\d{1,5}$/; // the engine only listens locally
  const requested = query.get('ws') || DEFAULT_ADDRESS;
  const address = LOCAL_ADDRESS.test(requested) ? requested : DEFAULT_ADDRESS;
  const client = window.Hep.connect('ws://' + address + '/?token=' + encodeURIComponent(query.get('token') || ''));
  document.title = t('live.title');

  // --- feedback ---------------------------------------------------------------
  let toastTimer = null;
  function toast(text) {
    const box = $('toast');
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
  if (address !== requested) toast(t('toast.addressIgnored', { address: DEFAULT_ADDRESS }));

  // --- state ------------------------------------------------------------------
  const graphDoc = () => client.state.graph && client.state.graph.graph;
  const show = () => L.showOf(graphDoc());
  const rawTypes = () => client.nodeTypes();
  let selected = 'ch1';
  let layer = 'main';
  let soloed = new Set();

  function descriptor(id) {
    const node = graphDoc() && graphDoc().nodes.find((n) => n.id === id);
    const d = node && rawTypes().get(node.type);
    return d ? I18n.localizeDescriptor(d) : null;
  }

  const typeName = (type) => {
    const d = rawTypes().get(type);
    return d ? I18n.localizeDescriptor(d).name : type;
  };

  const ctx = {
    client, t, num: I18n.num, show, descriptor, typeName, report,
    selected: () => selected,
    layer: () => layer,
    soloed: () => soloed,
    sampleRate: () => (client.state.hello && client.state.hello.sampleRate) || 48000,
    select(id) { selected = id; selectedView.build(); strips.refresh(); },
    setParam(node, param, value) { client.setParam(node, param, value); },
    /** Names, colours: only the "ui" object changes. */
    changeShow(change) {
      try {
        client.setUi(change(show())).catch(report);
      } catch (e) { report({ message: e.message }); }
    },
    /** Keys, inserts, FX engines: the console is rebuilt, every value kept. */
    reshape(change, overrides) {
      try {
        const next = change(show());
        client.loadGraph(L.reshape(graphDoc(), next, overrides)).then(() => toast(t('live.rewired')), report);
      } catch (e) { report({ message: e.message }); }
    },
    rename(id) {
      const s = show();
      const entry = window.HepLiveStrips.entriesOf(s, t).find((e) => e.id === id);
      const item = Edit.itemOf(s, id);
      if (!item) return;
      const fallback = id.startsWith('out') ? t('live.out', { n: id.slice(3) }) : entry ? entry.num : id;
      renamer.open(id, item, fallback);
    },
    toggleSolo(id) {
      const next = new Set(soloed);
      if (next.has(id)) next.delete(id); else next.add(id);
      soloed = next;
      applySolo();
    },
  };

  const renamer = Edit.renameDialog(ctx);
  const midiPanel = window.HepMidiPanel.create({ client, graph: graphDoc, catalog: rawTypes, toast, describeError });
  const strips = window.HepLiveStrips.create($('strips'), ctx);
  const selectedView = window.HepLiveSelected.create($('selected'), ctx);
  const tabs = window.HepLiveTabs.create({ tabs: $('tabs'), help: $('tab-help'), body: $('tab-body') }, ctx);

  /** Sends only the cuts that change; the engine glides every one of them. */
  function applySolo() {
    const g = graphDoc();
    if (!g) return;
    const list = L.soloChanges(g, soloed).filter((c) => client.valueOf(c.node, c.param) !== c.value);
    if (list.length) client.setParams(list).catch(report);
    strips.refresh();
  }

  // --- header -----------------------------------------------------------------
  function fxName(k) {
    const s = show();
    const f = s && s.fx[k - 1];
    return f ? f.name || t('live.fx.' + f.role) : t('live.fxName', { n: k });
  }

  function renderLayers() {
    $('layers').replaceChildren(...LAYERS.map((l) => el('button', {
      class: 'mbtn' + (l === layer ? ' on' : ''), type: 'button', 'aria-pressed': String(l === layer),
      text: l === 'main' ? t('live.layerMain') : t('live.fxName', { n: l.slice(2) }),
      title: l === 'main' ? null : fxName(Number(l.slice(2))),
      onclick: () => { layer = l; renderLayers(); strips.refresh(); selectedView.refresh(); },
    })));
    const banner = $('sof-banner');
    banner.hidden = layer === 'main';
    banner.textContent = layer === 'main' ? '' : t('live.sendsOnFader', { fx: t('live.fxName', { n: layer.slice(2) }) + ' · ' + fxName(Number(layer.slice(2))) });
  }

  function renderShowLine() {
    const s = show();
    const snaps = (s && s.snapshots) || [];
    const current = s ? s.current : -1;
    $('show-line').textContent = t('live.showLine', { name: (s && s.name) || t('live.untitled'), n: current + 1, total: snaps.length });
    $('snap-name').textContent = snaps[current] ? snaps[current].name : t('live.noSnapshot');
    $('snap-prev').disabled = !s || current <= 0;
    $('snap-go').disabled = !s || current + 1 >= snaps.length;
    $('btn-store').disabled = !s;
    $('btn-save').disabled = !s;
  }

  function renderStatus(tele) {
    const h = (tele && tele.host) || {};
    if (h.sampleRate) $('st-rate').textContent = t('live.rateLine', { rate: I18n.num(h.sampleRate / 1000, 1), frames: h.bufferFrames });
    const g = graphDoc();
    if (g) $('st-io').textContent = t('live.ioLine', { inputs: g.io.inputs, outputs: g.io.outputs });
    const x = $('st-xrun');
    x.textContent = String(h.overloads || 0);
    x.className = h.overloads > 0 ? 'bad' : 'ok';
    if (h.budgetUs) $('st-dsp').textContent = t('live.dsp', { pct: Math.round((h.maxCallbackUs / h.budgetUs) * 100) });
    const hello = client.state.hello;
    $('st-device').textContent = (hello && hello.device) || '—';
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

  async function newShow() {
    const setup = client.state.setup;
    const g = graphDoc();
    const io = {
      inputs: (setup && setup.device && setup.device.inputs) || (g && g.io.inputs) || 2,
      outputs: Math.min(16, (setup && setup.device && setup.device.outputs) || (g && g.io.outputs) || 2),
    };
    const s = L.defaultShow(io);
    try {
      await client.loadGraph(L.buildGraph(s));
      toast(t('live.built', { channels: s.channels.length, outputs: s.io.outputs }));
    } catch (e) { report(e); }
  }

  // --- rendering ----------------------------------------------------------------
  let lastGeneration = null;
  function rebuild() {
    const s = show();
    $('console').hidden = !s;
    $('tabs-plate').hidden = !s;
    $('no-show').hidden = Boolean(s) || !graphDoc();
    const setup = client.state.setup;
    const ins = (setup && setup.device && setup.device.inputs) || 0;
    const outs = (setup && setup.device && setup.device.outputs) || 0;
    $('btn-new-show').title = t('live.newShowTitle', { inputs: ins, outputs: outs });
    if (s && !window.HepLiveStrips.entriesOf(s, t).some((e) => e.id === selected)) selected = 'ch1';
    renderLayers();
    renderShowLine();
    strips.build();
    selectedView.build();
    tabs.render();
  }
  let refreshQueued = false;
  function queueRefresh() {
    if (refreshQueued) return;
    refreshQueued = true;
    requestAnimationFrame(() => {
      refreshQueued = false;
      strips.refresh();
      selectedView.refresh();
      tabs.refresh();
    });
  }

  client
    .on('open', () => { $('conn-dot').classList.add('on'); $('st-conn-text').textContent = t('live.connected'); })
    .on('close', () => { $('conn-dot').classList.remove('on'); $('st-conn-text').textContent = t('live.disconnected'); })
    .on('graph', (msg) => {
      // A new console starts with nothing soloed: clear cuts a previous page left behind.
      if (msg.generation !== lastGeneration) {
        lastGeneration = msg.generation;
        soloed = new Set();
        if (show()) applySolo();
      }
      rebuild();
    })
    .on('ui', () => { renderShowLine(); renderLayers(); strips.build(); selectedView.build(); tabs.render(); })
    .on('param', queueRefresh)
    .on('params', queueRefresh)
    .on('bypass', queueRefresh)
    .on('requestError', report)
    .on('midi', () => midiPanel.refresh())
    .on('rigs', () => { midiPanel.refresh(); shows.refresh(); })
    .on('midi.activity', (a) => midiPanel.onActivity(a))
    .on('telemetry', (tele) => {
      renderStatus(tele);
      strips.meters(tele);
      selectedView.meters(tele);
      tabs.meters(tele);
    });

  // --- language -----------------------------------------------------------------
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

  // --- controls -------------------------------------------------------------------
  $('snap-go').onclick = () => recall(show().current + 1);
  $('snap-prev').onclick = () => recall(show().current - 1);
  $('btn-store').onclick = store;
  $('btn-save').onclick = askName;
  $('btn-new-show').onclick = newShow;
  $('btn-midi').onclick = () => midiPanel.open();
  const shows = window.HepLiveShows.create({ client, t, toast, report, newShow });
  $('btn-shows').onclick = () => shows.open();
  $('btn-open-show').onclick = () => shows.open();
  $('save-form').onsubmit = (e) => {
    e.preventDefault();
    $('save-dialog').close();
    save($('save-name').value);
  };
  $('save-cancel').onclick = () => $('save-dialog').close();
  renderShowLine();
})();
