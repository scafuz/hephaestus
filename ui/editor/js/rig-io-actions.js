/*
 * Editor actions on a rig's inputs, outputs and free wiring (ADR-0007): the library's
 * IN, OUT and SPLIT tiles, the IN / OUT cards, open ends and sockets. Each action
 * queues a graph edit (app.js enqueue) built with graph-ends.js and graph-wire.js.
 * Plain script: window.HepRigIoActions.
 */
(function (global) {
  'use strict';

  const G = global.HepGraph;
  const Ends = global.HepGraphEnds;
  const Wire = global.HepGraphWire;
  const IN = 'hep:in';
  const OUT = 'hep:out';
  const SPLIT = 'hep:split';
  const MIX = 'hep:mix';
  const PSEUDO = new Set([IN, OUT, SPLIT, MIX]);

  /**
   * @param {{enqueue(build: function): void, catalog(): Map, ports(g: object): {in: number, out: number},
   *          selected(): string|null, toast(text: string): void, t(key: string, vars?: object): string,
   *          insertBlock(g: object, target: string, type: string): {doc: object, select: string}}} api
   */
  function create(api) {
    const { enqueue, catalog, ports, selected, toast, t } = api;
    const keep = (doc) => ({ doc, select: selected() });

    /** A free port for a new end, or null (told to the player). */
    function freePort(g, kind) {
      const p = Ends.freePort(g, catalog(), kind, ports(g)[kind]);
      if (p === null) toast(t(kind === 'in' ? 'io.noFreeInput' : 'io.noFreeOutput'));
      return p;
    }

    /** A new, unwired IN or OUT on the first free port. */
    const addEnd = (kind) => enqueue((g) => {
      const p = freePort(g, kind);
      return p === null ? null : keep(Ends.addEnd(g, catalog(), kind, [p]));
    });

    /** A library tile dropped on a cable ("<key>") or an open end ("open:<end>"); a function picks it from the graph. */
    function insert(at, type) {
      if (!PSEUDO.has(type)) return enqueue((g) => api.insertBlock(g, typeof at === 'function' ? at(g) : at, type));
      if (type === IN) return toast(t('io.inGoesAlone'));
      return enqueue((g) => {
        const target = typeof at === 'function' ? at(g) : at;
        if (!target) return toast(t('toast.noCable')), null;
        const open = target.startsWith('open:');
        if (type === MIX) {
          const id = G.uniqueId(g, 'mix');
          return { doc: global.HepGraphMix.insertMix(g, catalog(), target, id), select: id };
        }
        if (type === SPLIT) {
          if (open) return toast(t('io.splitOnCable')), null;
          const doc = Wire.insertSplit(g, catalog(), target, 2);
          return { doc, select: doc.nodes[doc.nodes.length - 1].id };
        }
        const p = freePort(g, 'out');
        if (p === null) return null;
        if (!open) return keep(Wire.tapToOut(g, catalog(), target, [p]));
        const withOut = Ends.addEnd(g, catalog(), 'out', [p]);
        return keep(Wire.connect(withOut, catalog(), target.slice(5), G.endOf(G.OUT, p)));
      });
    }

    /** A library tile clicked: IN and OUT appear unwired, SPLIT and MIX go after the selection. */
    function click(type) {
      if (type === IN) return addEnd('in');
      if (type === OUT) return addEnd('out');
      return insert((g) => G.cableAfter(g, selected()), type);
    }

    /** Whether `end` is input `to` or, on a stereo mix branch, its right side. */
    function sameInput(g, end, to) {
      if (end === to) return true;
      const t0 = G.parseEnd(to);
      const node = g.nodes.find((n) => n.id === t0.node);
      return !!node && node.type === G.MIX && G.routeChannels(node) === 2 && end === G.endOf(t0.node, t0.port + 1);
    }

    /**
     * What feeds input `to` (a vocoder's voice, a free branch of a mix): interface input `port`,
     * through its IN (made when there is none), or nothing (null).
     */
    const feed = (to, port) => enqueue((g) => {
      const t0 = G.parseEnd(to);
      const node = g.nodes.find((n) => n.id === t0.node);
      const pair = node && node.type === G.MIX && G.routeChannels(node) === 2 ? G.endOf(t0.node, t0.port + 1) : null;
      const cut = Object.assign({}, g, { connections: g.connections.filter((c) => c.to !== to && c.to !== pair) });
      if (port === null) return keep(cut);
      const owner = Ends.ends(cut, catalog()).find((e) => e.kind === 'in' && e.ports.includes(port));
      const withIn = owner ? cut : Ends.addEnd(cut, catalog(), 'in', [port]);
      return keep(Wire.connect(withIn, catalog(), G.endOf(G.IN, owner ? owner.ports[0] : port), to));
    });

    /** An IN from the library dropped on a socket: a new IN on a free port, wired there. */
    const inToSocket = (to, type) => enqueue((g) => {
      if (type !== IN) return toast(t('io.socketTakesIn')), null;
      const p = freePort(g, 'in');
      if (p === null) return null;
      return keep(Wire.connect(Ends.addEnd(g, catalog(), 'in', [p]), catalog(), G.endOf(G.IN, p), to));
    });

    return {
      PSEUDO, IN, OUT, SPLIT, MIX, insert, click, inToSocket, addEnd, feed,
      /** An open end (a split's free branch…) feeds input `to` instead of what fed it. */
      feedFrom: (to, from) => enqueue((g) => keep(Wire.connect(Object.assign({}, g, { connections: g.connections.filter((c) => !sameInput(g, c.to, to)) }), catalog(), from, to))),
      connect: (from, to) => enqueue((g) => keep(Wire.connect(g, catalog(), from, to))),
      disconnect: (from, to) => enqueue((g) => keep(Wire.disconnect(g, catalog(), from, to))),
      rebind: (id, port) => enqueue((g) => keep(Ends.rebind(g, catalog(), id, port))),
      setWidth: (id, stereo) => enqueue((g) => {
        const kind = id.startsWith('in:') ? 'in' : 'out';
        return keep(Ends.setEndWidth(g, catalog(), id, stereo, ports(g)[kind]));
      }),
      remove: (id) => enqueue((g) => keep(Ends.removeEnd(g, catalog(), id))),
    };
  }

  global.HepRigIoActions = { create, IN, OUT, SPLIT, MIX };
})(typeof window !== 'undefined' ? window : globalThis);
