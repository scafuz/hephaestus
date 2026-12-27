/*
 * Hephaestus UI protocol client, v1 (docs/protocol/ui-engine-v1.md).
 * Plain script (no modules, no build): works from file:// pages, Claude Design
 * exports, the plugin WebView and the device. Exposes window.Hep.
 */
(function (global) {
  'use strict';

  const SEND_INTERVAL_MS = 16;      // coalesce knob drags to ~60 messages/s per parameter
  const RECONNECT_MAX_MS = 5000;
  const DEFAULT_TEMPO_BPM = 120;    // engine default when a graph carries no "tempo"

  // Display conventions; a page in another language replaces them with param.localize().
  let display = { num: (v, decimals) => v.toFixed(decimals).replace('-', '\u2212'), on: 'on', off: 'off' };

  // --- parameter helpers: every module panel uses these, generated or hand-made ---
  const param = {
    /** Number formatting and on/off words for format(): {num(value, decimals), on, off}. */
    localize(options) { display = Object.assign({}, display, options); },
    // Control travel 0..1 ↔ plain value, honouring the descriptor taper.
    toNormalized(d, value) {
      const v = Math.min(d.max, Math.max(d.min, value));
      if (d.taper === 'log') return Math.log(v / d.min) / Math.log(d.max / d.min);
      return (v - d.min) / (d.max - d.min);
    },
    fromNormalized(d, x) {
      const t = Math.min(1, Math.max(0, x));
      let v = d.taper === 'log' ? d.min * Math.pow(d.max / d.min, t) : d.min + t * (d.max - d.min);
      if (d.step > 0) v = d.min + Math.round((v - d.min) / d.step) * d.step;
      return Math.min(d.max, Math.max(d.min, v));
    },
    format(d, value) {
      if (d.type === 'bool') return value >= 0.5 ? display.on : display.off;
      if (d.type === 'enum') return d.enumLabels[Math.round(value)] ?? String(value);
      if (d.type === 'trigger') return '';
      if (d.unit === 'dB' && value <= -119.95) return '−∞ dB';
      const text = display.num(value, d.decimals);
      if (!d.unit) return text;
      return d.unit.startsWith(':') || d.unit === '%' || d.unit === '°' ? text + d.unit : text + ' ' + d.unit; // 4.0:1, 45%, 90°
    },
    // Descriptor params grouped by panel section, in declaration order ('' = main).
    groups(descriptor) {
      const out = new Map();
      for (const p of descriptor.params) {
        const g = p.group || '';
        if (!out.has(g)) out.set(g, []);
        out.get(g).push(p);
      }
      return out;
    },
  };

  function connect(url, opts) {
    const options = opts || {};
    const listeners = {};
    const pending = new Map();
    const queued = new Map();   // "node/param" → value waiting to be sent
    let ws = null;
    let nextId = 1;
    let retryMs = 250;
    let flushTimer = null;
    let closed = false;

    const state = { connected: false, hello: null, catalog: null, setup: null, graph: null, telemetry: null, assets: [], assetCategories: { ir: [], nam: [] } };

    function emit(type, payload) {
      for (const fn of listeners[type] || []) fn(payload, state);
      for (const fn of listeners['*'] || []) fn(payload, state);
    }

    function nodeTypes() {
      const m = new Map();
      for (const t of (state.catalog && state.catalog.nodeTypes) || []) m.set(t.type, t);
      return m;
    }

    function applyBypass(msg) {
      const node = state.graph && state.graph.graph.nodes.find((n) => n.id === msg.node);
      if (!node) return;
      if (msg.bypass) node.bypass = true;
      else delete node.bypass;
    }

    function applyParam(msg) {
      const node = state.graph && state.graph.graph.nodes.find((n) => n.id === msg.node);
      if (node) node.params = Object.assign({}, node.params, { [msg.param]: msg.value });
    }

    function onMessage(event) {
      let msg;
      try { msg = JSON.parse(event.data); } catch (e) { return; }
      if (msg.type === 'hello' || msg.type === 'catalog' || msg.type === 'graph' || msg.type === 'telemetry') {
        state[msg.type] = msg;
      } else if (msg.type === 'setup') {
        state.setup = msg.setup;
      } else if (msg.type === 'assets') {
        state.assets = Array.isArray(msg.assets) ? msg.assets : [];
        if (msg.categories) state.assetCategories = msg.categories;
      } else if (msg.type === 'presets') {
        state.presets = msg.presets && typeof msg.presets === 'object' ? msg.presets : {};
      } else if (msg.type === 'param') {
        applyParam(msg);
      } else if (msg.type === 'params' && Array.isArray(msg.params)) {
        msg.params.forEach(applyParam);
      } else if (msg.type === 'ui' && state.graph) {
        state.graph = Object.assign({}, state.graph, { graph: Object.assign({}, state.graph.graph, { ui: msg.ui }) });
      } else if (msg.type === 'bypass') {
        applyBypass(msg);
      } else if (msg.type === 'midi') {
        state.midi = msg;
      } else if (msg.type === 'rigs') {
        state.rigs = Array.isArray(msg.rigs) ? msg.rigs : [];
      } else if (msg.type === 'tempo' && state.graph) {
        state.graph = Object.assign({}, state.graph, { graph: Object.assign({}, state.graph.graph, { tempo: msg.bpm }) });
      }
      if ((msg.type === 'ack' || msg.type === 'error' || msg.type === 'pong') && pending.has(msg.id)) {
        const { resolve, reject } = pending.get(msg.id);
        pending.delete(msg.id);
        (msg.type === 'error' ? reject : resolve)(msg);
      }
      emit(msg.type, msg);
    }

    function open() {
      ws = new WebSocket(url);
      ws.onopen = () => { state.connected = true; retryMs = 250; emit('open', null); };
      ws.onmessage = onMessage;
      ws.onclose = (e) => {
        state.connected = false;
        for (const { reject } of pending.values()) reject({ type: 'error', code: 'disconnected' });
        pending.clear();
        emit('close', { code: e.code, reason: e.reason });
        if (!closed && options.reconnect !== false) {
          setTimeout(open, retryMs);
          retryMs = Math.min(RECONNECT_MAX_MS, retryMs * 2);
        }
      };
    }

    function request(msg) {
      return new Promise((resolve, reject) => {
        if (!ws || ws.readyState !== WebSocket.OPEN) return reject({ type: 'error', code: 'disconnected' });
        const id = nextId++;
        pending.set(id, { resolve, reject });
        ws.send(JSON.stringify(Object.assign({}, msg, { id })));
      });
    }

    function flush() {
      flushTimer = null;
      for (const [key, value] of queued) {
        const [node, p] = key.split('/');
        request({ type: 'param.set', node, param: p, value }).catch((e) => emit('requestError', e));
      }
      queued.clear();
    }

    open();
    return {
      state,
      on(type, fn) { (listeners[type] = listeners[type] || []).push(fn); return this; },
      request,
      nodeTypes,
      descriptorOf(nodeId) {
        const node = state.graph && state.graph.graph.nodes.find((n) => n.id === nodeId);
        return node ? nodeTypes().get(node.type) : undefined;
      },
      // Current value of a parameter: graph document, else descriptor default.
      valueOf(nodeId, paramId) {
        const node = state.graph && state.graph.graph.nodes.find((n) => n.id === nodeId);
        if (node && node.params && paramId in node.params) return node.params[paramId];
        const d = node && nodeTypes().get(node.type);
        const p = d && d.params.find((x) => x.id === paramId);
        return p ? p.default : undefined;
      },
      // Coalesced: safe to call on every pointer move.
      setParam(node, p, value) {
        queued.set(node + '/' + p, value);
        if (!flushTimer) flushTimer = setTimeout(flush, SEND_INTERVAL_MS);
      },
      // Many values at once (a LIVE snapshot): [{ node, param, value }], at most 2048.
      // The ack carries { applied, errors }; every client then gets one 'params'.
      setParams(list) { return request({ type: 'param.batch', params: list }); },
      // The graph's "ui" object (a LIVE show's names, colours, snapshots): stored
      // without recompiling; every client then gets 'ui'.
      ui() { return (state.graph && state.graph.graph.ui) || null; },
      setUi(ui) { return request({ type: 'graph.ui', ui }); },
      // Recalls snapshot `index` (0-based) of the LIVE show: the engine applies the
      // values that differ and stores it as current; clients get 'params' and 'ui'.
      recallSnapshot(index) { return request({ type: 'snapshot.recall', index }); },
      // Bypass on or off (the engine crossfades); every client then gets 'bypass'.
      setBypass(node, bypass) { return request({ type: 'node.bypass', node, bypass }); },
      isBypassed(nodeId) {
        const node = state.graph && state.graph.graph.nodes.find((n) => n.id === nodeId);
        return Boolean(node && node.bypass);
      },
      loadGraph(graph) { return request({ type: 'graph.load', graph }); },
      // Global tempo in BPM (saved with the graph; 120 when the graph has none).
      tempo() { return (state.graph && state.graph.graph.tempo) || DEFAULT_TEMPO_BPM; },
      setTempo(bpm) { return request({ type: 'tempo.set', bpm }); },
      resetPeaks() { return request({ type: 'telemetry.reset' }); },
      // Audio devices the engine can switch to: the ack carries
      // { devices, current, currentInput, inputsFromFile } (see docs/protocol).
      listDevices() { return request({ type: 'device.list' }); },
      // fields: { device, inputDevice?, sampleRate? (null = auto), bufferFrames? }. On success every
      // client gets hello, setup and graph again; the ack carries the engine's notes.
      selectDevice(fields) { return request(Object.assign({ type: 'device.select' }, fields)); },
      // IR (.wav) or NAM model (.nam) into the engine's store; data is base64.
      // The ack carries { asset, existed }; every client then gets 'assets'.
      // placement: { category, collection } (optional).
      importAsset(name, data, placement) { return request(Object.assign({ type: 'asset.import', name, data }, placement || {})); },
      // fields: any of { name, category, collection }. The file itself never changes.
      updateAsset(id, fields) { return request(Object.assign({ type: 'asset.update', asset: id }, fields)); },
      // Refused ('in_use') while the current graph uses the file.
      removeAsset(id) { return request({ type: 'asset.remove', asset: id }); },
      assets() { return state.assets; },
      // The user's block presets, saved by the engine: { type: [{ name, params, assets? }] }.
      // Saving a name again replaces it; every client then gets 'presets'.
      presets() { return state.presets || {}; },
      savePreset(nodeType, name, params, assets) {
        const msg = { type: 'preset.save', nodeType, name, params };
        if (assets && Object.keys(assets).length) msg.assets = assets;
        return request(msg);
      },
      removePreset(nodeType, name) { return request({ type: 'preset.remove', nodeType, name }); },
      // MIDI (docs/midi.md). state.midi: { ports, mappings, learning }; 'midi.activity' events show what arrives.
      midi() { return state.midi || null; },
      setMidiSettings(settings) { return request({ type: 'midi.settings', settings }); },
      // mapping without its source: the next controller moved becomes it.
      midiLearn(mapping) { return request({ type: 'midi.learn', mapping }); },
      cancelMidiLearn() { return request({ type: 'midi.learn.cancel' }); },
      // The engine's rig library (what program changes recall): names in state.rigs.
      rigs() { return state.rigs || []; },
      // graph omitted: the current one, live values included.
      saveRig(name, graph) { return request(Object.assign({ type: 'rig.save', name }, graph ? { graph } : {})); },
      loadRig(name) { return request({ type: 'rig.load', name }); },
      removeRig(name) { return request({ type: 'rig.remove', name }); },
      assetCategories(kind) { return (state.assetCategories && state.assetCategories[kind]) || []; },
      close() { closed = true; if (ws) ws.close(); },
    };
  }

  global.Hep = { connect, param, PROTOCOL: 1 };
})(typeof window !== 'undefined' ? window : globalThis);
