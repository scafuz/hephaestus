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
  const PSEUDO = new Set([IN, OUT, SPLIT]);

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

    /** A library tile dropped on a cable ("<key>") or an open end ("open:<end>"). */
    function insert(target, type) {
      if (!PSEUDO.has(type)) return enqueue((g) => api.insertBlock(g, target, type));
      if (type === IN) return toast(t('io.inGoesAlone'));
      return enqueue((g) => {
        const open = target.startsWith('open:');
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

    /** A library tile clicked: IN and OUT appear unwired, SPLIT goes after the selection. */
    function click(type) {
      if (type === IN) return addEnd('in');
      if (type === OUT) return addEnd('out');
      return insert(null, type);
    }

    /** An IN from the library dropped on a socket: a new IN on a free port, wired there. */
    const inToSocket = (to, type) => enqueue((g) => {
      if (type !== IN) return toast(t('io.socketTakesIn')), null;
      const p = freePort(g, 'in');
      if (p === null) return null;
      return keep(Wire.connect(Ends.addEnd(g, catalog(), 'in', [p]), catalog(), G.endOf(G.IN, p), to));
    });

    return {
      PSEUDO, IN, OUT, SPLIT, insert, click, inToSocket, addEnd,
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

  global.HepRigIoActions = { create, IN, OUT, SPLIT };
})(typeof window !== 'undefined' ? window : globalThis);
