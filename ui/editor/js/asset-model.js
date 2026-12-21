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

  const api = { MAX_BYTES, withAsset, assetOf, ofKind, kindOfFile, summary, toBase64 };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else global.HepAssets = api;
})(typeof window !== 'undefined' ? window : globalThis);
