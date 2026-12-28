/*
 * The full editor of a LIVE console item, in an overlay: the RIG's block
 * editor (HepBlockEditor) with what a console needs on top: the chain bar
 * (input → inserts → channel, the compressor key; a bus's engine) and the
 * controls folded by group. What the strip already shows (fader, mute, routing)
 * stays out, and so do the sends and subgroups the console does not have.
 * Plain script: window.HepLiveChannel.
 */
(function (global) {
  'use strict';

  const L = global.HepLiveModel;
  const S = global.HepLiveShow;
  const Y = global.HepLiveLayout;
  const E = global.HepLiveEdit;
  const A = global.HepAssets;
  const I18n = global.HepI18n;
  const { el } = global.HepWidgets;
  const ON_STRIP = new Set(['fader', 'mute', 'cut', 'main']);
  const ASSIGN = /^sub(\d+)$/;
  const SEND = /^send(\d+)(_pre)?$/;
  const CONSOLE_TYPES = new Set(['hep.strip', 'hep.bus']);

  // The console item a node belongs to: a channel (its strip and inserts), a subgroup, a bus, main.
  function ownerOf(id) {
    let m = /^ch(\d+)(?:_i(\d+))?$/.exec(id);
    if (m) return { kind: 'channel', index: Number(m[1]) - 1 };
    m = /^sub(\d+)$/.exec(id);
    if (m) return { kind: 'sub', index: Number(m[1]) - 1 };
    m = /^fxr?(\d+)$/.exec(id);
    if (m) return { kind: 'bus', index: Number(m[1]) - 1 };
    return { kind: 'main' };
  }

  function create(ctx) {
    const { t } = ctx;
    let current = null;
    let pending = null; // reopen on this node once the rebuilt console arrives
    let paletteFor = null; // the channel whose insert palette is open

    const show = () => ctx.show();
    const nodeOf = (id) => (ctx.graph() ? ctx.graph().nodes.find((n) => n.id === id) : null);

    /** The descriptor shown: localized, with sends and subgroups named as on this console. */
    function present(node) {
      const raw = ctx.client.nodeTypes().get(node.type);
      if (!raw) return null;
      const d = I18n.localizeDescriptor(raw);
      if (node.type !== 'hep.strip') return d;
      const s = show();
      const params = d.params.map((q) => {
        const send = SEND.exec(q.id);
        if (send && !send[2]) return Object.assign({}, q, { name: E.labelOf(s, 'fx' + send[1], t).name });
        if (send) return Object.assign({}, q, { name: t('live.sendPre', { name: E.labelOf(s, 'fx' + send[1], t).name }) });
        return q;
      });
      return Object.assign({}, d, { params });
    }

    function hidden(q, d) {
      if (!CONSOLE_TYPES.has(d.type)) return false;
      if (ON_STRIP.has(q.id)) return true;
      const s = show();
      if (d.type !== 'hep.strip' || !s) return false;
      if (ASSIGN.test(q.id)) return true; // the strip has its assign buttons
      const send = SEND.exec(q.id);
      return Boolean(send && Number(send[1]) > s.fx.length);
    }

    const chip = (text, id, extra) => el('button', Object.assign({
      class: 'mbtn chip' + (current === id ? ' on' : ''), type: 'button', text, 'aria-pressed': String(current === id),
      onclick: () => open(id),
    }, extra || {}));

    /**
     * Wiring changes rebuild the console; the editor opens again on `then` (or the same node)
     * once the new graph arrives (onGraph): the ack may come first, with the old graph still current.
     */
    function rewire(graphOf, then) {
      pending = then || current;
      ctx.rebuild(graphOf).catch(() => { pending = null; });
    }

    function onGraph(doc) {
      if (pending && doc && doc.nodes.some((n) => n.id === pending)) {
        const id = pending;
        pending = null;
        open(id);
        return;
      }
      editor.onGraph(doc);
    }

    function keySelect(s, target) {
      const item = E.itemOf(s, target);
      const sources = s.channels.map((c, i) => L.channelId(i)).filter((id) => id !== target);
      const sel = el('select', { class: 'lcd type-select', 'aria-label': t('live.keyFrom') },
        el('option', { value: '', text: t('live.keyNone') }), ...sources.map((id) => el('option', { value: id, text: E.labelOf(s, id, t).num + ' · ' + E.labelOf(s, id, t).name })));
      sel.value = (item && item.key) || '';
      sel.onchange = () => {
        const source = sel.value || null;
        const params = source ? { comp: 1, comp_key: 1 } : { comp_key: 0 };
        rewire((g, sh) => Y.change(g, S.setKey(sh, target, source), { [target]: params }));
      };
      return el('label', { class: 'chain-field' }, el('span', { class: 'etch', text: t('live.keyFrom') }), sel);
    }

    function inputSelect(s, index) {
      const sel = el('select', { class: 'lcd type-select', 'aria-label': t('live.input') },
        el('option', { value: '', text: t('live.noSource') }),
        ...Array.from({ length: s.io.inputs }, (_, i) => el('option', { value: String(i), text: t('live.source', { n: i + 1 }) })));
      const input = s.channels[index].input;
      sel.value = input === null || input === undefined ? '' : String(input);
      sel.onchange = () => rewire((g, sh) => Y.change(g, S.setInput(sh, index, sel.value === '' ? null : Number(sel.value))));
      return el('label', { class: 'chain-field' }, el('span', { class: 'etch', text: t('live.input') }), sel);
    }

    function insertChip(s, index, type, j) {
      const id = L.insertId(index, j);
      const bypassed = ctx.client.isBypassed(id);
      const name = chip(ctx.typeName(type), id);
      name.prepend(global.HepIcons.svg(type, 16));
      return el('span', { class: 'chain-insert' + (bypassed ? ' bypassed' : '') },
        name,
        el('button', { class: 'mbtn small' + (bypassed ? '' : ' on'), type: 'button', text: t('live.insertOn'), 'aria-pressed': String(!bypassed),
          title: t('live.insertOnTitle'), onclick: () => ctx.client.setBypass(id, !bypassed).then(() => open(current)).catch(ctx.report) }),
        el('button', { class: 'mbtn small', type: 'button', text: '×', title: t('live.insertRemove'), 'aria-label': t('live.insertRemove'),
          onclick: () => rewire((g, sh) => Y.removeInsert(g, sh, index, j), current === id ? L.channelId(index) : null) }));
    }

    /** The file of an IR or NAM insert: its name, and the library to pick or import another. */
    function fileField(node, slot) {
      const id = node.assets && node.assets[slot.id];
      const file = id ? ctx.client.assets().find((a) => a.id === id) : null;
      const name = file ? file.name : t('live.fileNone');
      return el('span', { class: 'chain-field chain-file' },
        el('span', { class: 'etch', text: slot.name }),
        el('span', { class: 'lcd file-name', text: name, title: name }),
        el('button', { class: 'mbtn small', type: 'button', text: t('live.fileChoose'), title: t('live.fileTitle'),
          onclick: () => ctx.pickFile({ kind: slot.kind, slotName: slot.name, current: id || null,
            onPick: (picked) => rewire((g) => A.withAsset(g, node.id, slot.id, picked), node.id) }) }));
    }

    function filesOf(node) {
      const d = present(node);
      return d && d.assets && d.assets.length ? d.assets.map((slot) => fileField(node, slot)) : [];
    }

    function channelChain(s, index) {
      const id = L.channelId(index);
      const inserts = L.insertsOf(s.channels[index]);
      const add = inserts.length < L.MAX_INSERTS ? el('button', { class: 'mbtn chip add' + (paletteFor === index ? ' on' : ''), type: 'button',
        text: t('live.insertAdd'), 'aria-haspopup': 'menu', 'aria-expanded': String(paletteFor === index),
        onclick: () => { paletteFor = paletteFor === index ? null : index; open(current); } }) : null;
      return [inputSelect(s, index), el('span', { class: 'arrow', text: '→' }),
        ...inserts.map((type, j) => insertChip(s, index, type, j)), add || '',
        el('span', { class: 'arrow', text: '→' }), chip(t('live.stripChip'), id), keySelect(s, id)];
    }

    /** Tiles of every effect a channel can insert; a tap adds it and opens it. */
    function insertPalette(s, index) {
      const inserts = L.insertsOf(s.channels[index]);
      return global.HepLivePalette.create({
        t, types: L.INSERT_TYPES, catalog: ctx.client.nodeTypes(), nameOf: (d) => ctx.typeName(d.type),
        onPick: (type) => {
          paletteFor = null;
          rewire((g, sh) => Y.change(g, S.setInserts(sh, index, [...inserts, type])), L.insertId(index, inserts.length));
        },
        onClose: () => { paletteFor = null; open(current); },
      });
    }

    function busChain(s, index) {
      const type = L.busType(s.fx[index]);
      const engine = E.typeSelect(L.BUS_TYPES, type, t('live.fxEngine'), (x) => (x === L.AUX ? t('live.fx.aux') : ctx.typeName(x)), (next) => {
        if (next && next !== type) rewire((g, sh) => Y.change(g, S.setFxType(sh, index, next)), 'fxr' + (index + 1));
      });
      return [el('label', { class: 'chain-field' }, el('span', { class: 'etch', text: t('live.fxEngine') }), engine),
        type === L.AUX ? '' : chip(ctx.typeName(type), 'fx' + (index + 1)), el('span', { class: 'arrow', text: '→' }),
        chip(t('live.returnChip'), 'fxr' + (index + 1))];
    }

    function chain(node) {
      const s = show();
      if (!s) return null;
      const owner = ownerOf(node.id);
      let parts;
      if (owner.kind === 'channel' && s.channels[owner.index]) parts = channelChain(s, owner.index);
      else if (owner.kind === 'sub' && s.subs[owner.index]) parts = [chip(E.labelOf(s, 'sub' + (owner.index + 1), t).name, 'sub' + (owner.index + 1)), keySelect(s, 'sub' + (owner.index + 1))];
      else if (owner.kind === 'bus' && s.fx[owner.index]) parts = busChain(s, owner.index);
      else parts = [chip(t('live.main'), 'main'), el('span', { class: 'arrow', text: '→' }), chip(ctx.typeName('hep.limiter'), 'lim')];
      const files = filesOf(node);
      const bar = el('div', { class: 'chain-bar', role: 'group', 'aria-label': t('live.chain') }, ...parts);
      const palette = owner.kind === 'channel' && paletteFor === owner.index ? insertPalette(s, owner.index) : '';
      const filesBar = files.length ? el('div', { class: 'chain-bar files', role: 'group', 'aria-label': t('live.files') }, ...files) : '';
      return el('div', { class: 'chain-stack' }, bar, palette, filesBar);
    }

    const editor = global.HepBlockEditor.create({
      client: ctx.client, toast: ctx.toast, budgetUs: ctx.budgetUs, bpm: () => ctx.client.tempo(),
      setParam: (n, p, v) => ctx.setParam(n, p, v), presetBar: null, graph: ctx.graph, typeName: ctx.typeName,
      chain, hidden, accordion: (d) => CONSOLE_TYPES.has(d.type),
    });

    function open(id) {
      const node = nodeOf(id);
      const d = node && present(node);
      if (!d) { current = null; paletteFor = null; editor.close(); return; }
      if (ownerOf(id).kind !== 'channel' || ownerOf(id).index !== paletteFor) paletteFor = null;
      current = id;
      editor.open(node, d);
    }

    return {
      open,
      onParam: (msg) => editor.onParam(msg),
      onGraph,
      onTelemetry: (tele) => editor.onTelemetry(tele),
      isOpen: () => editor.isOpen(),
    };
  }

  global.HepLiveChannel = { create, ownerOf };
})(typeof window !== 'undefined' ? window : globalThis);
