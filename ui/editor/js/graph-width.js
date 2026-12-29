/*
 * Mono or stereo on each side of a block, chosen by the player: a chorus or a
 * flanger can run mono, a block on a stereo cable can take only the left side.
 * The choice lives in the wiring (the engine infers a block's channels from
 * it): a mono output leaves the block's right output unused, a mono input
 * leaves its second input unfed or fed the same signal. Pure: never mutates.
 */
(function (root) {
  'use strict';

  const G = root.HepGraph;
  const fail = (text, i18n, vars) => { throw Object.assign(new Error(text), { i18n: 'width.errors.' + i18n, vars: vars || {} }); };
  const fed = (graph, end) => graph.connections.filter((c) => c.to === end).map((c) => c.from).sort();
  const twoInputs = (d) => G.mainInputs(d) >= 2;
  const adaptive = (d) => !!d && G.mainInputs(d) === 1 && (d.maxChannels || 1) >= 2;

  /** The right side next to source `end`, or null when it carries mono only. */
  function rightOf(graph, catalog, end) {
    const e = G.parseEnd(end);
    if (e.node === G.IN) {
      const next = G.endOf(G.IN, e.port + 1);
      return graph.connections.some((c) => c.from === next) ? next : null;
    }
    const node = graph.nodes.find((n) => n.id === e.node);
    if (!node) return null;
    if (G.isRouting(node)) return G.routeChannels(node) === 2 && e.port % 2 === 0 ? G.endOf(e.node, e.port + 1) : null;
    return e.port === 0 && G.portCount(graph, catalog, e.node).outputs >= 2 ? G.endOf(e.node, 1) : null;
  }

  function blockOf(graph, catalog, id) {
    const node = graph.nodes.find((n) => n.id === id);
    if (!node) fail('no block ' + id, 'noBlock');
    const d = catalog.get(node.type);
    return { node, d };
  }

  /**
   * How block `id` runs now and what it may switch to: `input`/`output` are 'mono' or
   * 'stereo'; `canStereoIn` when a stereo signal reaches it and it can take two sides;
   * `canMonoOut` when it has a right output to give up or take back. Null for routing.
   */
  function widthOf(graph, catalog, id) {
    const { node, d } = blockOf(graph, catalog, id);
    if (G.isRouting(node) || !d || d.inputs === 0 || d.outputs === 0) return null;
    const left = fed(graph, G.endOf(id, 0));
    const right = G.isAux(d, 1) ? [] : fed(graph, G.endOf(id, 1)); // a voice input is not a right side
    const input = right.length && right.join('|') !== left.join('|') ? 'stereo' : 'mono';
    const output = graph.connections.some((c) => c.from === G.endOf(id, 1)) ? 'stereo' : 'mono';
    const takesTwo = twoInputs(d) || adaptive(d);
    const canStereoIn = takesTwo && left.length > 0 && left.every((s) => rightOf(graph, catalog, s));
    return { input, output, canStereoIn, canMonoOut: d.outputs >= 2 || input === 'stereo' };
  }

  /** Output to mono (what took the right side takes the left; the blocks after narrow back) or stereo. */
  function setOutput(graph, catalog, id, stereo) {
    const w = widthOf(graph, catalog, id);
    if (!w) return graph;
    if ((w.output === 'stereo') === stereo) return graph;
    if (stereo) {
      if (!w.canMonoOut) fail(`${id} has a mono output only`, 'monoOutput', { block: id });
      return G.propagateStereo(graph, catalog, id);
    }
    const right = G.endOf(id, 1);
    const after = graph.connections.filter((c) => c.from === right).map((c) => G.parseEnd(c.to).node).filter((n) => n !== G.OUT);
    const connections = G.dedupe(graph.connections.map((c) => (c.from === right ? { from: G.endOf(id, 0), to: c.to } : c)));
    return G.narrowStereo(Object.assign({}, graph, { connections }), catalog, after);
  }

  /** Feeds input 1 of `id` from `sources` instead of what fed it. */
  const feedSecond = (graph, id, sources) => Object.assign({}, graph, {
    connections: G.dedupe(graph.connections.filter((c) => c.to !== G.endOf(id, 1)).concat(sources.map((s) => ({ from: s, to: G.endOf(id, 1) })))),
  });

  /** Input to stereo (the right side next to its source) or mono (the left side only). */
  function setInput(graph, catalog, id, stereo) {
    const w = widthOf(graph, catalog, id);
    if (!w) return graph;
    if ((w.input === 'stereo') === stereo) return graph;
    const { d } = blockOf(graph, catalog, id);
    const left = fed(graph, G.endOf(id, 0));
    if (stereo) {
      if (!twoInputs(d) && !adaptive(d)) fail(`${id} is mono only: it cannot take two sides`, 'monoOnly', { block: id });
      if (!w.canStereoIn) fail(`no stereo signal reaches ${id}`, 'noStereo', { block: id });
      const g = feedSecond(graph, id, left.map((s) => rightOf(graph, catalog, s)));
      return adaptive(d) && d.outputs < 2 ? G.propagateStereo(g, catalog, id) : g;
    }
    const g = feedSecond(graph, id, left);
    return twoInputs(d) ? g : G.narrowStereo(g, catalog, [id]);
  }

  /** Gives block `id` back the width `w` it had (after a move rebuilt its wiring), as far as it can. */
  function reapply(graph, catalog, id, w) {
    if (!w) return graph;
    let g = graph;
    try { g = setInput(g, catalog, id, w.input === 'stereo'); } catch (e) { /* the new place has no such signal: keep its own */ }
    try { g = setOutput(g, catalog, id, w.output === 'stereo'); } catch (e) { /* idem */ }
    return g;
  }

  const api = { widthOf, setInput, setOutput, reapply };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.HepGraphWidth = api;
})(typeof window !== 'undefined' ? window : globalThis);
