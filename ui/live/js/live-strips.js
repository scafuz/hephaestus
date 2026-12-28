/*
 * The strip bank of the LIVE console: input channels, subgroups, FX or aux
 * returns and main, each with its fader, meter, mute, solo, pan, sends and
 * assigns. Each group ends with a "+" that adds one more. The processing
 * badges and the pencil open the full editor of the strip (live-channel.js).
 * Built once per layout, then refreshed in place (values) and at telemetry rate
 * (meters), so a fader being dragged is never rebuilt under the pointer.
 * The bank scrolls sideways only: everything in a strip fits its height.
 * Plain script: window.HepLiveStrips.
 */
(function (global) {
  'use strict';

  const L = global.HepLiveModel;
  const E = global.HepLiveEdit;
  const { el } = global.HepWidgets;
  const METER_FLOOR_DB = -60;
  const GR_FULL_DB = 20;
  const KEY_STEP_DB = 0.5;
  const LONG_PRESS_MS = 600;
  const FX_COLOR = '#5fd0f0';
  const AUX_COLOR = '#ffd23f';
  const MAIN_COLOR = '#e8ebee';
  const GROUPS = ['input', 'sub', 'fx', 'main'];

  const meterPct = (db) => Math.max(0, Math.min(100, ((db - METER_FLOOR_DB) / -METER_FLOOR_DB) * 100));
  const ringStyle = (db) => {
    const deg = db <= L.OFF_DB ? 0 : L.faderPos(db) * 270;
    return `conic-gradient(from 225deg, #42d4ff 0 ${deg}deg, #22282d ${deg}deg 270deg, transparent 270deg)`;
  };
  // Colours come from a show file: only #rrggbb reaches a style attribute.
  const safeColor = (c, fallback) => (/^#[0-9a-f]{6}$/i.test(c || '') ? c : fallback);

  /** Strip entries of a show, in bank order. */
  function entriesOf(show, t) {
    const label = (id) => E.labelOf(show, id, t);
    const list = show.channels.map((c, i) => Object.assign(label(L.channelId(i)), {
      id: L.channelId(i), kind: 'channel', group: 'input', color: safeColor(c.color, L.COLORS[i % L.COLORS.length]),
      src: c.input === null || c.input === undefined ? '—' : t('live.source', { n: c.input + 1 }),
      inserts: L.insertsOf(c).length,
    }));
    show.subs.forEach((s, k) => list.push(Object.assign(label('sub' + (k + 1)), {
      id: 'sub' + (k + 1), kind: 'bus', group: 'sub', color: safeColor(s.color, L.SUB_COLORS[0]), src: t('live.stereo'),
      inserts: L.insertsOf(s).length,
    })));
    show.fx.forEach((f, k) => {
      const aux = L.busType(f) === L.AUX;
      list.push(Object.assign(label('fxr' + (k + 1)), {
        id: 'fxr' + (k + 1), kind: 'bus', group: 'fx', color: aux ? AUX_COLOR : FX_COLOR, src: aux ? t('live.auxMix') : t('live.stereo'),
        inserts: L.insertsOf(f).length,
      }));
    });
    list.push({ id: 'main', kind: 'main', group: 'main', num: t('live.mainNum'), color: MAIN_COLOR, name: t('live.main'), src: t('live.stereo') });
    return list;
  }

  /** Tap: `tap`; hold (touch) or double click: `hold`. */
  function pressable(node, tap, hold) {
    let timer = null;
    let held = false;
    node.addEventListener('pointerdown', () => {
      held = false;
      timer = setTimeout(() => { held = true; hold(); }, LONG_PRESS_MS);
    });
    const cancel = () => clearTimeout(timer);
    for (const type of ['pointerup', 'pointerleave', 'pointercancel']) node.addEventListener(type, cancel);
    node.addEventListener('click', () => { if (!held) tap(); });
    node.addEventListener('dblclick', hold);
    return node;
  }

  // dB marks beside every fader (the fader law spaces them).
  const SCALE_MARKS = [10, 5, 0, -5, -10, -20, -30, -40, -60, L.OFF_DB];

  function create(root, ctx) {
    const { t } = ctx;
    let views = [];

    const value = (id, p) => ctx.client.valueOf(id, p);
    const on = (id, p) => value(id, p) >= 0.5;
    const faderParam = (e) => (e.kind === 'channel' ? L.layerParam(ctx.layer()) : 'fader');

    function faderControl(e, v) {
      const cap = el('div', { class: 'fcap' });
      const track = el('div', { class: 'fader-track', role: 'slider', tabindex: '0', 'aria-label': t('live.fader', { name: e.name }),
        'aria-valuemin': String(L.OFF_DB), 'aria-valuemax': '10' }, cap);
      v.drag = false;
      const set = (db) => {
        const clamped = Math.max(L.OFF_DB, Math.min(10, db));
        v.draw(clamped);
        ctx.setParam(e.id, faderParam(e), clamped);
      };
      const fromPointer = (ev) => {
        const r = track.getBoundingClientRect();
        set(L.faderDb(1 - (ev.clientY - r.top - 4) / Math.max(1, r.height - 8)));
      };
      track.onpointerdown = (ev) => { track.setPointerCapture(ev.pointerId); v.drag = true; fromPointer(ev); };
      track.onpointermove = (ev) => { if (v.drag) fromPointer(ev); };
      track.onpointerup = track.onpointercancel = () => { v.drag = false; };
      track.ondblclick = () => set(0);
      track.onkeydown = (ev) => {
        const step = { ArrowUp: KEY_STEP_DB, ArrowDown: -KEY_STEP_DB, PageUp: 6, PageDown: -6 }[ev.key];
        if (step === undefined) return;
        ev.preventDefault();
        const now = value(e.id, faderParam(e));
        set(now <= L.OFF_DB && step > 0 ? -60 : now + step);
      };
      return { track, cap };
    }

    /** The dB scale beside a fader, at the positions of the fader law. */
    function faderScale() {
      return el('div', { class: 'fscale', 'aria-hidden': 'true' }, ...SCALE_MARKS.map((db) => el('span', {
        class: db === 0 ? 'zero' : '', style: `bottom:calc(4px + ${L.faderPos(db)} * (100% - 8px))`, text: db <= L.OFF_DB ? '−∞' : L.formatDb(db).replace('.0', ''),
      })));
    }

    /** H G C E (and the inserts of a channel): what runs on the strip; a tap opens its editor. */
    function processing(e) {
      const letters = e.kind === 'channel' ? ['h', 'g', 'c', 'e'] : ['c', 'e'];
      const badges = letters.map((k) => el('span', { class: 'badge', title: t('live.proc.' + k), 'data-proc': k, text: t('live.procShort.' + k) }));
      const ins = e.inserts ? el('span', { class: 'badge on ins', title: t('live.insertsCount', { n: e.inserts }), text: '+' + e.inserts }) : '';
      const button = el('button', { class: 'badges proc', type: 'button', 'aria-label': t('live.edit', { name: e.name }), onclick: () => ctx.edit(e.id) },
        ...badges, ins);
      return { button, badges };
    }

    function assigns(e, show) {
      if (e.kind === 'main') return [];
      const subs = e.kind === 'channel' ? show.subs.map((s, k) => 'sub' + (k + 1)) : [];
      return [...subs, 'main'].map((p) => el('button', {
        class: 'badge', type: 'button', 'data-assign': p, text: p === 'main' ? t('live.mainShort') : p.slice(3),
        'aria-label': t('live.assign', { bus: p === 'main' ? t('live.main') : E.labelOf(show, p, t).name }),
        onclick: () => ctx.setParam(e.id, p, on(e.id, p) ? 0 : 1),
      }));
    }

    function nameButton(e) {
      const button = el('button', { class: 'strip-name', type: 'button', style: `background:${e.color}`, 'aria-label': t('live.select', { name: e.name }),
        title: e.kind === 'main' ? null : t('live.renameTitle') }, el('small', { text: e.num + ' · ' + e.src }), el('b', { text: e.name }));
      return pressable(button, () => ctx.select(e.id), () => { if (e.kind !== 'main') ctx.rename(e.id); });
    }

    function sendRings(v, show) {
      if (!v.rings.length) return '';
      return el('div', { class: 'send-rings' }, ...v.rings.map((r, k) => el('div', { class: 'send-ring', title: E.labelOf(show, 'fx' + (k + 1), t).name },
        r, el('span', { text: String(k + 1) }))));
    }

    function buildStrip(e, show) {
      const v = { e, gr: el('div'), cover: el('div', { class: 'cover' }), panMark: el('i'), db: el('span', { class: 'lcd db' }) };
      v.rings = e.kind === 'channel' ? show.fx.map(() => el('i')) : [];
      v.proc = processing(e);
      v.assigns = assigns(e, show);
      const { track, cap } = faderControl(e, v);
      v.draw = (db) => {
        cap.style.bottom = `calc(4px + ${L.faderPos(db)} * (100% - 8px))`;
        v.db.textContent = L.formatDb(db);
        track.setAttribute('aria-valuenow', String(db));
        track.setAttribute('aria-valuetext', L.formatDb(db) + ' dB');
      };
      v.mute = el('button', { class: 'mbtn mute', type: 'button', text: t('live.muteShort'), 'aria-label': t('live.mute', { name: e.name }),
        onclick: () => ctx.setParam(e.id, 'mute', on(e.id, 'mute') ? 0 : 1) });
      v.solo = e.kind === 'main' ? null : el('button', { class: 'mbtn solo', type: 'button', text: t('live.soloShort'), 'aria-label': t('live.solo', { name: e.name }),
        onclick: () => ctx.toggleSolo(e.id) });
      v.note = e.kind === 'main' ? el('span', { class: 'note' }) : null;
      const edit = el('button', { class: 'mbtn edit', type: 'button', text: '✎', title: t('live.edit', { name: e.name }), 'aria-label': t('live.edit', { name: e.name }),
        onclick: () => ctx.edit(e.id) });
      v.root = el('div', { class: 'strip', 'data-id': e.id },
        nameButton(e),
        el('div', { class: 'strip-tools' }, v.proc.button, edit),
        el('div', { class: 'gr-line', title: t('live.gr') }, v.gr),
        v.note || '',
        sendRings(v, show),
        el('div', { class: 'pan-bar' }, v.panMark),
        el('div', { class: 'fader-zone' }, el('div', { class: 'mtr' }, v.cover), track, faderScale()),
        v.db,
        v.assigns.length ? el('div', { class: 'badges assigns' }, ...v.assigns) : '',
        el('div', { class: 'ms' }, v.mute, v.solo || ''));
      return v;
    }

    /** The "+" at the end of a group. */
    function addTile(group) {
      return el('button', { class: 'add-tile', type: 'button', disabled: !ctx.room(group), 'data-add': group,
        title: t('live.addTitle.' + group), 'aria-label': t('live.addTitle.' + group), onclick: (ev) => ctx.add(group, ev.currentTarget) },
      el('span', { class: 'plus', text: '+' }), el('small', { text: t('live.add.' + group) }));
    }

    function build() {
      const show = ctx.show();
      if (!show) { root.replaceChildren(); views = []; return; }
      views = entriesOf(show, t).map((e) => buildStrip(e, show));
      const kids = [];
      for (const group of GROUPS) {
        kids.push(el('div', { class: 'group-label' }, el('span', { class: 'etch', text: t('live.groups.' + group) })));
        kids.push(...views.filter((v) => v.e.group === group).map((v) => v.root));
        if (group !== 'main') kids.push(addTile(group));
      }
      root.replaceChildren(...kids);
      refresh();
    }

    function refreshProc(v) {
      const id = v.e.id;
      const active = {
        h: value(id, 'hpf') > 20.5,
        g: on(id, 'gate'),
        c: on(id, 'comp'),
        e: on(id, 'eq') && ['eq_low_gain', 'eq_lmid_gain', 'eq_hmid_gain', 'eq_high_gain'].some((p) => value(id, p) !== 0),
      };
      v.proc.badges.forEach((b) => b.classList.toggle('on', Boolean(active[b.dataset.proc])));
    }

    function refresh() {
      const solo = ctx.soloed();
      root.classList.toggle('sof', ctx.layer() !== 'main');
      for (const v of views) {
        const id = v.e.id;
        v.root.classList.toggle('sel', ctx.selected() === id);
        if (!v.drag) v.draw(value(id, faderParam(v.e)));
        v.mute.classList.toggle('on', on(id, 'mute'));
        if (v.solo) v.solo.classList.toggle('on', solo.has(id));
        v.assigns.forEach((b) => b.classList.toggle('on', on(id, b.dataset.assign)));
        v.rings.forEach((r, k) => { r.style.background = ringStyle(value(id, 'send' + (k + 1))); });
        const pan = v.e.kind === 'channel' ? value(id, 'pan') : value(id, 'balance');
        v.panMark.style.left = `${50 + (pan || 0) / 2}%`;
        if (v.note) v.note.textContent = t('live.limiter', { ceiling: L.formatDb(value('lim', 'ceiling')) });
        refreshProc(v);
      }
    }

    function meters(tele) {
      const nodes = (tele && tele.nodes) || {};
      for (const v of views) {
        const m = (nodes[v.e.id] && nodes[v.e.id].meters) || {};
        v.cover.style.height = `${100 - meterPct(m.post === undefined ? METER_FLOOR_DB : m.post)}%`;
        v.gr.style.width = `${Math.min(100, (-(m.gr || 0) / GR_FULL_DB) * 100)}%`;
      }
    }

    return { build, refresh, meters };
  }

  global.HepLiveStrips = { create, entriesOf };
})(typeof window !== 'undefined' ? window : globalThis);
