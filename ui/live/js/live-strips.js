/*
 * The strip bank of the LIVE console: input channels, subgroups, FX returns
 * and main, each with its fader, meter, mute, solo, pan, sends and assigns.
 * Built once per show, then refreshed in place (values) and at telemetry rate
 * (meters), so a fader being dragged is never rebuilt under the pointer.
 * Plain script: window.HepLiveStrips.
 */
(function (global) {
  'use strict';

  const L = global.HepLiveModel;
  const { el } = global.HepWidgets;
  const METER_FLOOR_DB = -60;
  const GR_FULL_DB = 20;
  const KEY_STEP_DB = 0.5;
  const FX_COLOR = '#5fd0f0';
  const MAIN_COLOR = '#e8ebee';

  const meterPct = (db) => Math.max(0, Math.min(100, ((db - METER_FLOOR_DB) / -METER_FLOOR_DB) * 100));
  const ringStyle = (db) => {
    const deg = db <= L.OFF_DB ? 0 : L.faderPos(db) * 270;
    return `conic-gradient(from 225deg, #42d4ff 0 ${deg}deg, #22282d ${deg}deg 270deg, transparent 270deg)`;
  };

  /** Strip entries of a show, in bank order, with their group heads. */
  // Colours come from a show file: only #rrggbb reaches a style attribute.
  const safeColor = (c, fallback) => (/^#[0-9a-f]{6}$/i.test(c || '') ? c : fallback);

  function entriesOf(show, t) {
    const list = show.channels.map((c, i) => ({
      id: L.channelId(i), kind: 'channel', group: 'input', num: String(i + 1), color: safeColor(c.color, L.COLORS[i % L.COLORS.length]),
      name: c.name || t('live.channel', { n: i + 1 }),
      src: c.input === null ? '—' : t('live.source', { n: c.input + 1 }),
    }));
    show.subs.forEach((s, k) => list.push({
      id: 'sub' + (k + 1), kind: 'bus', group: 'sub', num: t('live.subName', { n: k + 1 }), color: safeColor(s.color, L.COLORS[0]),
      name: s.name || t('live.subs.' + s.role), src: t('live.stereo'),
    }));
    show.fx.forEach((f, k) => list.push({
      id: 'fxr' + (k + 1), kind: 'bus', group: 'fx', num: t('live.fxName', { n: k + 1 }), color: FX_COLOR,
      name: f.name || t('live.fx.' + f.role), src: t('live.stereo'),
    }));
    list.push({ id: 'main', kind: 'main', group: 'main', num: t('live.mainNum'), color: MAIN_COLOR, name: t('live.main'), src: t('live.stereo') });
    return list;
  }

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

    function badges(e) {
      const letters = e.kind === 'channel' ? ['h', 'g', 'c', 'e'] : ['c', 'e'];
      return letters.map((k) => el('span', { class: 'badge', title: t('live.proc.' + k), 'data-proc': k, text: t('live.procShort.' + k) }));
    }

    function assigns(e) {
      const ids = e.kind === 'channel' ? ['sub1', 'sub2', 'sub3', 'sub4', 'main'] : e.kind === 'bus' ? ['main'] : [];
      return ids.map((p) => el('button', {
        class: 'badge', type: 'button', 'data-assign': p, text: p === 'main' ? t('live.mainShort') : p.slice(3),
        'aria-label': t('live.assign', { bus: p === 'main' ? t('live.main') : t('live.subName', { n: p.slice(3) }) }),
        onclick: () => ctx.setParam(e.id, p, on(e.id, p) ? 0 : 1),
      }));
    }

    function buildStrip(e) {
      const v = { e };
      const name = el('button', { class: 'strip-name', type: 'button', style: `background:${e.color}`, 'aria-label': t('live.select', { name: e.name }),
        title: e.kind === 'main' ? null : t('live.renameTitle'),
        onclick: () => ctx.select(e.id), ondblclick: e.kind === 'main' ? null : () => ctx.rename(e.id) }, el('small', { text: e.num + ' · ' + e.src }), el('b', { text: e.name }));
      v.gr = el('div');
      v.cover = el('div', { class: 'cover' });
      v.rings = e.kind === 'channel' ? [1, 2, 3, 4].map((k) => el('i')) : [];
      v.panMark = el('i');
      v.db = el('span', { class: 'lcd db' });
      v.badges = badges(e);
      v.assigns = assigns(e);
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
      const note = e.kind === 'main' ? el('span', { class: 'note', 'data-note': 'limiter' }) : el('span', { class: 'note', text: e.src });
      v.note = note;
      v.root = el('div', { class: 'strip', 'data-id': e.id },
        name,
        el('div', { class: 'badges' }, ...v.badges),
        el('div', { class: 'gr-line', title: t('live.gr') }, v.gr),
        note,
        el('div', { class: 'send-rings' }, ...v.rings.map((r, k) => el('div', { class: 'send-ring' }, r, el('span', { text: t('live.fxShort', { n: k + 1 }) })))),
        el('div', { class: 'pan-bar' }, v.panMark),
        el('div', { class: 'fader-zone' }, el('div', { class: 'mtr' }, v.cover), track),
        v.db,
        el('div', { class: 'badges' }, ...v.assigns),
        el('div', { class: 'ms' }, v.mute, v.solo));
      return v;
    }

    function build() {
      const show = ctx.show();
      if (!show) { root.replaceChildren(); views = []; return; }
      const entries = entriesOf(show, t);
      views = entries.map(buildStrip);
      const kids = [];
      let group = null;
      views.forEach((v) => {
        if (v.e.group !== group) {
          group = v.e.group;
          kids.push(el('div', { class: 'group-label' }, el('span', { class: 'etch', text: t('live.groups.' + group) })));
        }
        kids.push(v.root);
      });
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
      v.badges.forEach((b) => b.classList.toggle('on', Boolean(active[b.dataset.proc])));
    }

    function refresh() {
      const solo = ctx.soloed();
      root.parentElement.classList.toggle('sof', ctx.layer() !== 'main');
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
        if (v.note.dataset.note === 'limiter') v.note.textContent = t('live.limiter', { ceiling: L.formatDb(value('lim', 'ceiling')) });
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
