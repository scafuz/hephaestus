/*
 * Files a graph cites (ADR-0003): IRs and NAM models live in the engine's
 * asset store and a node points at one per slot, { assets: { ir: "sha256:…" } }.
 * Pure functions: window.HepAssets in the browser, module.exports under Node.
 */
(function (global) {
  'use strict';

  const MAX_BYTES = 32 * 1024 * 1024; // the engine store's limit
  const EXTENSIONS = { wav: 'ir', nam: 'nam' };
  const BASE64_CHUNK = 0x8000;

  /** New graph with `slot` of `nodeId` pointing at `assetId` (null clears it). */
  function withAsset(graph, nodeId, slot, assetId) {
    if (!graph.nodes.some((n) => n.id === nodeId)) throw new Error('unknown node ' + nodeId);
    const nodes = graph.nodes.map((n) => {
      if (n.id !== nodeId) return n;
      const assets = Object.assign({}, n.assets);
      if (assetId) assets[slot] = assetId;
      else delete assets[slot];
      const next = Object.assign({}, n, { assets });
      if (!Object.keys(assets).length) delete next.assets;
      return next;
    });
    return Object.assign({}, graph, { nodes });
  }

  const assetOf = (node, slot) => (node && node.assets && node.assets[slot]) || null;

  /** The store's files of one kind, by name. */
  function ofKind(list, kind) {
    return (list || []).filter((a) => a.kind === kind).sort((a, b) => a.name.localeCompare(b.name, undefined, { sensitivity: 'base' }));
  }

  /** 'ir' or 'nam' from a file name, null for anything else. */
  function kindOfFile(name) {
    const m = /\.([A-Za-z0-9]+)$/.exec(name || '');
    return (m && EXTENSIONS[m[1].toLowerCase()]) || null;
  }

  /** What the UI shows under the selector. */
  function summary(asset) {
    if (!asset) return null;
    const rateKHz = Math.round(asset.sampleRate / 100) / 10;
    if (asset.kind === 'ir') return { kind: 'ir', channels: asset.channels, ms: Math.round(asset.seconds * 1000), rateKHz };
    const m = asset.metadata || {};
    const gear = [m.gear_make, m.gear_model].filter(Boolean).join(' ') || m.name || '';
    return { kind: 'nam', gear, by: m.modeled_by || '', rateKHz };
  }

  /** Standard base64 of a Uint8Array (chunked: no call-stack limit on big files). */
  function toBase64(bytes) {
    let bin = '';
    for (let i = 0; i < bytes.length; i += BASE64_CHUNK) bin += String.fromCharCode.apply(null, bytes.subarray(i, i + BASE64_CHUNK));
    return typeof btoa === 'function' ? btoa(bin) : Buffer.from(bin, 'binary').toString('base64');
  }

  // --- library (file manager) -----------------------------------------------------

  const ALL = '*';      // pseudo-category: every file of the kind
  const UNFILED = '';   // files not yet in the tree
  const SPARK_RANGE_DB = 30; // the sparkline shows the top 30 dB of the curve

  /** Category paths → [{path, depth, segment}], keeping the engine's order. */
  function treeOf(paths) {
    return (paths || []).map((path) => {
      const parts = path.split('/');
      return { path, depth: parts.length - 1, segment: parts[parts.length - 1] };
    });
  }

  const inBranch = (category, branch) => category === branch || category.startsWith(branch + '/');

  /** Files per category (each counted in all its ancestors), plus ALL and UNFILED. */
  function counts(list, kind) {
    const out = new Map([[ALL, 0], [UNFILED, 0]]);
    for (const a of list || []) {
      if (a.kind !== kind) continue;
      out.set(ALL, out.get(ALL) + 1);
      const cat = a.category || '';
      if (!cat) { out.set(UNFILED, out.get(UNFILED) + 1); continue; }
      const parts = cat.split('/');
      for (let i = 1; i <= parts.length; i++) {
        const p = parts.slice(0, i).join('/');
        out.set(p, (out.get(p) || 0) + 1);
      }
    }
    return out;
  }

  const byName = (a, b) => a.name.localeCompare(b.name, undefined, { sensitivity: 'base', numeric: true });

  /** Files of `kind` in a branch (ALL, UNFILED or a path) whose name or collection has every word of `query`. */
  function filter(list, { kind, category, query }) {
    const words = String(query || '').toLowerCase().split(/\s+/).filter(Boolean);
    return (list || []).filter((a) => {
      if (a.kind !== kind) return false;
      const cat = a.category || '';
      if (category !== ALL && (category === UNFILED ? cat !== '' : !inBranch(cat, category))) return false;
      const text = (a.name + ' ' + (a.collection || '')).toLowerCase();
      return words.every((w) => text.includes(w));
    }).sort(byName);
  }

  /** [{collection, items}] by collection name; files without one last. */
  function byCollection(list) {
    const groups = new Map();
    for (const a of list) {
      const key = a.collection || '';
      if (!groups.has(key)) groups.set(key, []);
      groups.get(key).push(a);
    }
    return [...groups.entries()]
      .sort(([x], [y]) => (x === '') - (y === '') || x.localeCompare(y, undefined, { sensitivity: 'base' }))
      .map(([collection, items]) => ({ collection, items: items.slice().sort(byName) }));
  }

  const shortName = (name) => String(name || '').replace(/\.(wav|nam)$/i, '');

  /** SVG path of a stored IR curve ({db[]}) in a w×h box, top of the curve at the top. */
  function sparkline(response, w, h) {
    if (!response || !response.db || response.db.length < 2) return '';
    const top = Math.max(...response.db);
    const n = response.db.length;
    return response.db.map((v, i) => {
      const x = (i / (n - 1)) * w;
      const y = Math.min(h, Math.max(0, ((top - v) / SPARK_RANGE_DB) * h));
      return (i ? 'L' : 'M') + x.toFixed(1) + ' ' + y.toFixed(1);
    }).join(' ');
  }

  const api = { MAX_BYTES, withAsset, assetOf, ofKind, kindOfFile, summary, toBase64,
    ALL, UNFILED, treeOf, counts, filter, byCollection, shortName, sparkline };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepAssets = api;
})(typeof window !== 'undefined' ? window : globalThis);
