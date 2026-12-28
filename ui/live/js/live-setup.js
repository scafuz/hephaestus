/*
 * The Setup panel of the LIVE console: the engineer builds the console here.
 * Channels (each on an interface input), subgroups and FX or aux buses are
 * added and removed; the console follows the interface when it changes. Four
 * folding sections, one open at a time, so the panel never scrolls.
 * Every change rebuilds the graph (live-layout.js): do it at soundcheck.
 * Plain script: window.HepLiveSetup.
 */
(function (global) {
  'use strict';

  const L = global.HepLiveModel;
  const S = global.HepLiveShow;
  const Y = global.HepLiveLayout;
  const E = global.HepLiveEdit;
  const { el } = global.HepWidgets;
  const SECTIONS = ['channels', 'subs', 'buses', 'interface'];
  const CONFIRM_MS = 3000;

  function create(ctx) {
    const { t } = ctx;
    let open = 'channels';
    let armed = null; // the remove button waiting for its second tap

    const show = () => ctx.show();
    const rebuild = (graphOf) => ctx.rebuild(graphOf).catch(() => {});

    /** Two taps remove: the first one arms the button for a few seconds. */
    function removeButton(key, run) {
      const sure = armed === key;
      return el('button', { class: 'mbtn small danger' + (sure ? ' on' : ''), type: 'button', text: sure ? t('live.removeSure') : '×',
        'aria-label': t('live.removeItem'), title: t('live.removeItem'),
        onclick: () => {
          if (armed !== key) {
            armed = key;
            ctx.refreshSetup();
            setTimeout(() => { if (armed === key) { armed = null; ctx.refreshSetup(); } }, CONFIRM_MS);
            return;
          }
          armed = null;
          run();
        } });
    }

    const nameButton = (s, id) => el('button', { class: 'rename', type: 'button', title: t('live.renameTitle'), onclick: () => ctx.rename(id) },
      el('b', { text: E.labelOf(s, id, t).num + ' · ' + E.labelOf(s, id, t).name }));

    let addStereo = false; // what the add row adds

    function channelRow(s, c, i) {
      const stereo = Boolean(c.stereo);
      const sel = el('select', { class: 'lcd type-select', 'aria-label': t('live.input') }, ...E.sourceOptions(s.io, stereo, t, true));
      sel.value = c.input === null || c.input === undefined ? '' : String(c.input);
      sel.onchange = () => rebuild((g, sh) => Y.change(g, S.setInput(sh, i, sel.value === '' ? null : Number(sel.value))));
      const width = E.widthSwitch(stereo, t, (on) => rebuild((g, sh) => Y.change(g, S.setStereo(sh, i, on))));
      return el('div', { class: 'setup-item' }, nameButton(s, L.channelId(i)), width, sel,
        removeButton('ch' + i, () => rebuild((g, sh) => Y.removeChannel(g, sh, i))));
    }

    /** n channels from `start` on: each stereo one takes the next pair; past the interface, unpatched. */
    function inputsFrom(s, start, n, stereo) {
      const step = stereo ? 2 : 1;
      const last = stereo ? s.io.inputs - 1 : s.io.inputs;
      return Array.from({ length: n }, (_, k) => (start === null || start + k * step >= last ? null : start + k * step));
    }

    function addChannels(s) {
      const room = L.MAX_CHANNELS - s.channels.length;
      const stereo = addStereo;
      const count = el('input', { class: 'lcd count', type: 'number', min: '1', max: String(Math.max(1, room)), value: '1', 'aria-label': t('live.addCount') });
      const from = el('select', { class: 'lcd type-select', 'aria-label': t('live.addFrom') }, ...E.sourceOptions(s.io, stereo, t, true));
      const free = (stereo ? L.freePairs(s) : L.freeInputs(s)).slice(0, room);
      from.value = free.length ? String(free[0]) : '';
      const add = () => {
        const n = Math.max(1, Math.min(room, Number(count.value) | 0));
        const start = from.value === '' ? null : Number(from.value);
        rebuild((g, sh) => Y.change(g, Y.addChannels(sh, inputsFrom(s, start, n, stereo), stereo)));
      };
      const width = E.widthSwitch(stereo, t, (on) => { addStereo = on; ctx.refreshSetup(); });
      return el('div', { class: 'setup-add' },
        el('span', { class: 'etch', text: t('live.addChannels') }), count, width, el('span', { class: 'etch', text: t('live.addFrom') }), from,
        el('button', { class: 'mbtn go', type: 'button', text: t('live.addDo'), disabled: !room, onclick: add }),
        el('button', { class: 'mbtn', type: 'button', text: t(stereo ? 'live.addEveryPair' : 'live.addEveryInput', { n: free.length }),
          disabled: !free.length, onclick: () => rebuild((g, sh) => Y.change(g, Y.addChannels(sh, free, stereo))) }));
    }

    function channelsBody(s) {
      return [el('div', { class: 'setup-grid' }, ...s.channels.map((c, i) => channelRow(s, c, i))), addChannels(s)];
    }

    function subsBody(s) {
      const items = s.subs.map((x, k) => el('div', { class: 'setup-item' }, nameButton(s, 'sub' + (k + 1)),
        removeButton('sub' + k, () => rebuild((g, sh) => Y.removeSub(g, sh, k)))));
      return [el('div', { class: 'setup-grid' }, ...items),
        el('div', { class: 'setup-add' }, el('button', { class: 'mbtn go', type: 'button', text: t('live.addSub'), disabled: s.subs.length >= L.MAX_SUBS,
          onclick: () => rebuild((g, sh) => Y.change(g, Y.addSub(sh))) }))];
    }

    const busTypeName = (type) => (type === L.AUX ? t('live.fx.aux') : ctx.typeName(type));

    function busesBody(s) {
      const items = s.fx.map((f, k) => el('div', { class: 'setup-item' }, nameButton(s, 'fx' + (k + 1)),
        E.typeSelect(L.BUS_TYPES, L.busType(f), t('live.fxEngine'), busTypeName, (type) => rebuild((g, sh) => Y.change(g, S.setFxType(sh, k, type)))),
        removeButton('fx' + k, () => rebuild((g, sh) => Y.removeBus(g, sh, k)))));
      const type = E.typeSelect(L.BUS_TYPES, 'hep.reverb', t('live.fxEngine'), busTypeName, () => {});
      return [el('div', { class: 'setup-grid' }, ...items),
        el('div', { class: 'setup-add' }, type, el('button', { class: 'mbtn go', type: 'button', text: t('live.addBus'), disabled: s.fx.length >= L.MAX_BUSES,
          onclick: () => rebuild((g, sh) => Y.change(g, Y.addBus(sh, type.value))) }),
        el('span', { class: 'sub', text: t('live.busHint') }))];
    }

    function interfaceBody(s) {
      const io = ctx.deviceIo();
      const differs = io && (io.inputs !== s.io.inputs || Math.min(L.MAX_OUTPUTS, io.outputs) !== s.io.outputs);
      return [el('p', { class: 'setup-note', text: t('live.ioConsole', { inputs: s.io.inputs, outputs: s.io.outputs }) }),
        el('p', { class: 'setup-note', text: io ? t('live.ioDevice', { name: ctx.deviceName() || '—', inputs: io.inputs, outputs: io.outputs }) : t('live.ioUnknown') }),
        el('div', { class: 'setup-add' },
          el('button', { class: 'mbtn go', type: 'button', text: t('live.fit'), disabled: !differs,
            onclick: () => rebuild((g, sh) => Y.change(g, Y.fitTo(sh, io))) }),
          el('button', { class: 'mbtn', type: 'button', text: t('live.audio'), onclick: () => ctx.openAudio() }))];
    }

    const BODIES = { channels: channelsBody, subs: subsBody, buses: busesBody, interface: interfaceBody };
    const counts = (s) => ({
      channels: s.channels.length + ' / ' + L.MAX_CHANNELS, subs: s.subs.length + ' / ' + L.MAX_SUBS,
      buses: s.fx.length + ' / ' + L.MAX_BUSES, interface: s.io.inputs + ' × ' + s.io.outputs,
    });

    /** The panel's content: the four sections, `open` unfolded. */
    function render(host) {
      const s = show();
      if (!s) return;
      const n = counts(s);
      host.replaceChildren(el('div', { class: 'setup' }, ...SECTIONS.map((key) => el('section', { class: 'acc' + (key === open ? ' open' : '') },
        el('button', { class: 'acc-head', type: 'button', 'aria-expanded': String(key === open), onclick: () => { open = key === open ? null : key; ctx.refreshSetup(); } },
          el('span', { class: 'etch', text: t('live.setup.' + key) }), el('span', { class: 'mono', text: n[key] })),
        key === open ? el('div', { class: 'acc-body' }, ...BODIES[key](s)) : ''))));
    }

    /** Opens a section (the "+" of a group in the bank). */
    function reveal(key) { open = key; }

    return { render, reveal };
  }

  global.HepLiveSetup = { create };
})(typeof window !== 'undefined' ? window : globalThis);
