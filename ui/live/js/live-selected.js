/*
 * The selected channel of the LIVE console (the aside of the design): its
 * chain, compressor and EQ curves, gain-reduction and input meters, every
 * setting as a knob and the four sends with pre/post. Built when the
 * selection changes, refreshed in place.
 * Plain script: window.HepLiveSelected.
 */
(function (global) {
  'use strict';

  const L = global.HepLiveModel;
  const E = global.HepLiveEdit;
  const S = global.HepLiveShow;
  const { el, control } = global.HepWidgets;
  const Icons = global.HepIcons;
  const SVG_NS = 'http://www.w3.org/2000/svg';
  const METER_FLOOR_DB = -60;
  const GR_FULL_DB = 20;
  const CURVE_POINTS = 96;
  const EQ_RANGE_DB = 18;

  // Settings shown as controls, by node kind (ids of hep.strip and hep.bus).
  const STRIP_CONTROLS = ['trim', 'phase', 'hpf', 'pan', 'gate_thr', 'gate_range', 'gate_att', 'gate_rel',
    'comp_thr', 'comp_ratio', 'comp_att', 'comp_rel', 'comp_makeup',
    'eq_low_gain', 'eq_low_freq', 'eq_lmid_gain', 'eq_lmid_freq', 'eq_lmid_q', 'eq_hmid_gain', 'eq_hmid_freq', 'eq_hmid_q', 'eq_high_gain', 'eq_high_freq'];
  const BUS_CONTROLS = ['balance', 'comp_thr', 'comp_ratio', 'comp_att', 'comp_rel', 'comp_makeup',
    'eq_low_gain', 'eq_low_freq', 'eq_lmid_gain', 'eq_lmid_freq', 'eq_hmid_gain', 'eq_hmid_freq', 'eq_high_gain', 'eq_high_freq'];
  const LIMITER_CONTROLS = ['ceiling', 'input', 'release'];
  // Chain chips: [live.chips key, icon type, toggle param or null].
  const STRIP_CHAIN = [['trim', 'hep.gain', null], ['hpf', 'hep.eq', null], ['gate', 'hep.gate', 'gate'], ['comp', 'hep.comp', 'comp'],
    ['eq', 'hep.geq', 'eq'], ['pan', 'hep.pan', null]];
  const BUS_CHAIN = [['comp', 'hep.comp', 'comp'], ['eq', 'hep.geq', 'eq'], ['balance', 'hep.pan', null]];

  function svg(viewBox, label) {
    const s = document.createElementNS(SVG_NS, 'svg');
    s.setAttribute('viewBox', viewBox);
    s.setAttribute('preserveAspectRatio', 'none');
    s.setAttribute('role', 'img');
    s.setAttribute('aria-label', label);
    return s;
  }
  function path(d, stroke, extra) {
    const p = document.createElementNS(SVG_NS, 'path');
    p.setAttribute('d', d);
    p.setAttribute('fill', 'none');
    p.setAttribute('stroke', stroke);
    for (const [k, v] of Object.entries(extra || {})) p.setAttribute(k, v);
    return p;
  }

  function create(root, ctx) {
    const { t } = ctx;
    let view = null;

    const value = (id, p) => ctx.client.valueOf(id, p);

    function controlsFor(id, d, ids) {
      const widgets = new Map();
      for (const pid of ids) {
        const p = d.params.find((x) => x.id === pid);
        if (!p) continue;
        widgets.set(pid, control(p, (v) => ctx.setParam(id, pid, v)));
      }
      return widgets;
    }

    /** The controls with a heading where the section (Gate, Compressor, EQ…) changes. */
    function withGroups(d, widgets) {
      const out = [];
      let group = null;
      for (const [pid, w] of widgets) {
        const g = (d.params.find((x) => x.id === pid) || {}).group || '';
        if (g && g !== group) out.push(el('span', { class: 'etch grp', text: g }));
        group = g || group;
        out.push(w.root);
      }
      return out;
    }

    function chainOf(id, kind) {
      const chips = kind === 'channel' ? STRIP_CHAIN : kind === 'bus' ? BUS_CHAIN : [];
      return chips.map(([label, icon, param]) => {
        const b = el('button', { class: 'mbtn' + (param ? '' : ' static'), type: 'button', 'data-toggle': param || '',
          'aria-pressed': param ? 'false' : null, onclick: param ? () => ctx.setParam(id, param, value(id, param) >= 0.5 ? 0 : 1) : null },
        Icons.svg(icon, 14), t('live.chips.' + label));
        return b;
      });
    }

    function sendsOf(id, d) {
      return [1, 2, 3, 4].map((k) => {
        const p = d.params.find((x) => x.id === 'send' + k);
        const w = control(Object.assign({}, p, { name: t('live.fxName', { n: k }) }), (v) => ctx.setParam(id, 'send' + k, v));
        const pp = el('button', { class: 'mbtn pp-toggle', type: 'button', onclick: () => ctx.setParam(id, 'send' + k + '_pre', value(id, 'send' + k + '_pre') >= 0.5 ? 0 : 1) });
        return { k, w, pp, root: el('div', { class: 'ctl' }, w.root, pp) };
      });
    }

    /** The inserts of a channel: an effect per slot, its bypass and every setting. */
    function insertsOf(id) {
      const ch = Number(id.slice(2)) - 1;
      const list = ctx.show().channels[ch].inserts || [];
      const slots = [];
      const roots = Array.from({ length: L.MAX_INSERTS }, (_, j) => {
        const type = list[j] || '';
        const label = t('live.insertN', { n: j + 1 });
        const choose = E.typeSelect(L.INSERT_TYPES, type, label, ctx.typeName, (next) => {
          const inserts = [...list.slice(0, j), next, ...list.slice(j + 1)].filter(Boolean);
          ctx.reshape((show) => S.setInserts(show, ch, inserts));
        }, t('live.insertNone'));
        const nodeId = L.insertId(ch, j);
        const d = type ? ctx.descriptor(nodeId) : null;
        if (!d) return el('div', { class: 'insert' }, el('div', { class: 'insert-head' }, el('span', { class: 'etch', text: label }), choose));
        const panel = E.paramPanel(nodeId, d, ctx);
        const bypass = el('button', { class: 'mbtn', type: 'button', text: t('live.insertOn'),
          onclick: () => ctx.client.setBypass(nodeId, !ctx.client.isBypassed(nodeId)).catch(ctx.report) });
        slots.push({ nodeId, panel, bypass });
        return el('div', { class: 'insert' }, el('div', { class: 'insert-head' }, el('span', { class: 'etch', text: label }), choose, bypass), panel.root);
      });
      return { roots, slots };
    }

    function build() {
      const id = ctx.selected();
      const show = ctx.show();
      const entry = show && global.HepLiveStrips.entriesOf(show, t).find((e) => e.id === id);
      const d = entry && ctx.descriptor(entry.kind === 'main' ? 'lim' : id);
      if (!entry || !d) { root.replaceChildren(); view = null; return; }
      const kind = entry.kind;
      const v = { id, kind };
      v.db = el('span', { class: 'lcd' });
      const head = el('div', { class: 'sel-head' }, el('span', { class: 'chip', style: `background:${entry.color}` }),
        el('div', { class: 'names' }, kind === 'main' ? el('span', { class: 'etch', text: entry.num + ' · ' + entry.name })
          : el('button', { class: 'etch rename', type: 'button', text: entry.num + ' · ' + entry.name, title: t('live.renameTitle'), onclick: () => ctx.rename(id) }),
          el('span', { class: 'mono', text: t('live.sourceLine', { src: entry.src, kind: t(kind === 'channel' ? 'live.kindChannel' : 'live.kindBus') }) })),
        v.db);
      v.chain = chainOf(id, kind);
      v.compLabel = el('span');
      v.compSvg = svg('0 0 100 100', t('live.compCurve'));
      v.eqLabel = el('span');
      v.eqSvg = svg('0 0 300 80', t('live.eqCurve'));
      v.grBar = el('i');
      v.lvlBar = el('i');
      const meters = el('div', { class: 'lcd vmeters' },
        el('div', {}, el('div', { class: 'bar gr' }, v.grBar), el('span', { text: t('live.meterGr') })),
        el('div', {}, el('div', { class: 'bar lvl' }, v.lvlBar), el('span', { text: t('live.meterIn') })));
      const controlIds = kind === 'channel' ? STRIP_CONTROLS : kind === 'bus' ? BUS_CONTROLS : LIMITER_CONTROLS;
      v.target = kind === 'main' ? 'lim' : id;
      v.controls = controlsFor(v.target, d, controlIds);
      v.sends = kind === 'channel' ? sendsOf(id, d) : [];
      const kids = [head];
      if (v.chain.length) kids.push(el('span', { class: 'etch section-title', text: t('live.chain') }), el('div', { class: 'chain' }, ...v.chain));
      if (kind !== 'main') {
        kids.push(el('div', { class: 'curves' }, el('div', { class: 'lcd curve' }, v.compLabel, v.compSvg), meters));
        kids.push(el('div', { class: 'lcd eq-curve' }, v.eqLabel, v.eqSvg));
      }
      v.inserts = kind === 'channel' ? insertsOf(id) : { roots: [], slots: [] };
      if (v.inserts.roots.length) kids.push(el('span', { class: 'etch section-title', text: t('live.inserts') }), ...v.inserts.roots);
      if (v.sends.length) kids.push(el('span', { class: 'etch section-title', text: t('live.sends') }), el('div', { class: 'sel-sends' }, ...v.sends.map((s) => s.root)));
      kids.push(el('span', { class: 'etch section-title', text: t('live.controls') }), el('div', { class: 'sel-controls' }, ...withGroups(d, v.controls)));
      root.replaceChildren(...kids);
      view = v;
      refresh();
    }

    function drawComp(v) {
      const on = value(v.id, 'comp') >= 0.5;
      const thr = value(v.id, 'comp_thr');
      const ratio = value(v.id, 'comp_ratio');
      v.compLabel.textContent = on ? t('live.compLine', { thr: L.formatDb(thr), ratio: ctx.num(ratio, 1) }) : t('live.compOff');
      const x = (db) => ((db - METER_FLOOR_DB) / -METER_FLOOR_DB) * 100;
      const y = (db) => 100 - x(db);
      const knee = Math.max(METER_FLOOR_DB, thr);
      const curve = on ? `M0 100 L${x(knee)} ${y(knee)} L100 ${y(L.compOut(0, thr, ratio))}` : 'M0 100 L100 0';
      v.dot = document.createElementNS(SVG_NS, 'circle');
      v.dot.setAttribute('r', '4');
      v.dot.setAttribute('fill', '#bff1ff');
      v.comp = { on, thr, ratio, x, y };
      v.compSvg.replaceChildren(path('M0 100 L100 0', '#11323d', { 'stroke-dasharray': '3 3' }),
        path(curve, '#42d4ff', { 'stroke-width': '2.5' }), v.dot);
    }

    function drawEq(v) {
      const params = {};
      for (const k of ['eq', 'hpf', 'eq_low_gain', 'eq_low_freq', 'eq_lmid_gain', 'eq_lmid_freq', 'eq_lmid_q',
        'eq_hmid_gain', 'eq_hmid_freq', 'eq_hmid_q', 'eq_high_gain', 'eq_high_freq']) {
        const val = value(v.id, k);
        if (val !== undefined) params[k] = val;
      }
      const hpf = params.hpf;
      v.eqLabel.textContent = params.eq >= 0.5
        ? t('live.eqLine', { hpf: hpf === undefined || hpf <= 20.5 ? t('live.hpfOff') : Math.round(hpf) + ' Hz' }) : t('live.eqOff');
      const pts = L.eqCurve(params, ctx.sampleRate(), CURVE_POINTS);
      const d = pts.map((p, i) => `${i ? 'L' : 'M'}${((i / (CURVE_POINTS - 1)) * 300).toFixed(1)} ${(40 - (Math.max(-EQ_RANGE_DB, Math.min(EQ_RANGE_DB, p.db)) / EQ_RANGE_DB) * 38).toFixed(1)}`).join(' ');
      v.eqSvg.replaceChildren(path('M0 40 L300 40', '#11323d'), path(d, '#42d4ff', { 'stroke-width': '2' }));
    }

    function refresh() {
      const v = view;
      if (!v) return;
      const faderId = v.kind === 'channel' ? L.layerParam(ctx.layer()) : 'fader';
      v.db.textContent = L.formatDb(value(v.id, faderId));
      v.chain.forEach((b) => {
        if (!b.dataset.toggle) return;
        const on = value(v.id, b.dataset.toggle) >= 0.5;
        b.classList.toggle('on', on);
        b.setAttribute('aria-pressed', String(on));
      });
      for (const [pid, w] of v.controls) if (!w.isActive()) w.refresh(value(v.target, pid));
      for (const slot of v.inserts.slots) {
        slot.panel.refresh();
        const on = !ctx.client.isBypassed(slot.nodeId);
        slot.bypass.classList.toggle('on', on);
        slot.bypass.setAttribute('aria-pressed', String(on));
      }
      for (const s of v.sends) {
        if (!s.w.isActive()) s.w.refresh(value(v.id, 'send' + s.k));
        const pre = value(v.id, 'send' + s.k + '_pre') >= 0.5;
        s.pp.textContent = t(pre ? 'live.pre' : 'live.post');
        s.pp.classList.toggle('on', pre);
      }
      if (v.kind !== 'main') { drawComp(v); drawEq(v); }
    }

    function meters(tele) {
      const v = view;
      if (!v || v.kind === 'main') return;
      const n = (tele && tele.nodes && tele.nodes[v.id]) || {};
      const gr = (n.meters && n.meters.gr) || 0;
      const inDb = n.in ? n.in.peak : METER_FLOOR_DB;
      v.grBar.style.height = `${Math.min(100, (-gr / GR_FULL_DB) * 100)}%`;
      v.lvlBar.style.height = `${Math.max(0, Math.min(100, ((inDb - METER_FLOOR_DB) / -METER_FLOOR_DB) * 100))}%`;
      if (v.comp && v.dot) {
        const level = Math.max(METER_FLOOR_DB, Math.min(0, inDb));
        const out = v.comp.on ? L.compOut(level, v.comp.thr, v.comp.ratio) : level;
        v.dot.setAttribute('cx', String(v.comp.x(level)));
        v.dot.setAttribute('cy', String(v.comp.y(out)));
      }
    }

    return { build, refresh, meters };
  }

  global.HepLiveSelected = { create };
})(typeof window !== 'undefined' ? window : globalThis);
