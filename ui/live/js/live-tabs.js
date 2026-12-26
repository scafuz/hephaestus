/*
 * The bottom tabs of the LIVE console: the mix matrix (crosspoints, output
 * levels, alignment delays), the sidechain routes and the four FX buses.
 * Plain script: window.HepLiveTabs.
 */
(function (global) {
  'use strict';

  const L = global.HepLiveModel;
  const E = global.HepLiveEdit;
  const S = global.HepLiveShow;
  const { el, control } = global.HepWidgets;
  const Icons = global.HepIcons;
  const TABS = ['matrix', 'side', 'fx'];
  const METER_FLOOR_DB = -60;
  const XP_ON_DB = 0;
  const XP_MIN_DB = -40;
  const XP_DRAG_PX_PER_DB = 4;
  const OUTPUT_CONTROLS = ['level', 'delay', 'mute'];
  // What each FX engine card summarises: the engine's main setting.
  const FX_SUMMARY = { 'hep.reverb': ['model', 'decay'], 'hep.delay': ['time_ms', 'feedback'] };

  const pct = (db) => Math.max(0, Math.min(100, ((db - METER_FLOOR_DB) / -METER_FLOOR_DB) * 100));

  function create(parts, ctx) {
    const { t } = ctx;
    let tab = 'matrix';
    let outSel = 0;
    let fxSel = null;
    let view = null;
    const value = (id, p) => ctx.client.valueOf(id, p);
    const show = () => ctx.show();

    function rowLabel(row) {
      const s = show();
      if (row === 'main_l' || row === 'main_r') return t('live.rows.' + row);
      const k = Number(row.slice(-1)) - 1;
      if (row.startsWith('sub')) return t('live.subName', { n: k + 1 }) + ' · ' + (s.subs[k].name || t('live.subs.' + s.subs[k].role));
      return t('live.fxName', { n: k + 1 }) + ' · ' + (s.fx[k].name || t('live.fx.' + s.fx[k].role));
    }
    const outLabel = (c) => (show().outputs[c] && show().outputs[c].name) || t('live.out', { n: c + 1 });

    function crosspoint(r, c) {
      const param = `x_${r + 1}_${c + 1}`;
      const b = el('button', { class: 'xp', type: 'button', 'data-param': param });
      let drag = null;
      b.onpointerdown = (e) => { b.setPointerCapture(e.pointerId); drag = { y: e.clientY, start: value('mtx', param), moved: false }; };
      b.onpointermove = (e) => {
        if (!drag) return;
        const delta = (drag.y - e.clientY) / XP_DRAG_PX_PER_DB;
        if (Math.abs(delta) < 1 && !drag.moved) return;
        drag.moved = true;
        const from = drag.start <= L.OFF_DB ? XP_MIN_DB : drag.start;
        ctx.setParam('mtx', param, Math.round(Math.max(XP_MIN_DB, Math.min(10, from + delta)) * 2) / 2);
      };
      b.onpointerup = () => {
        if (drag && !drag.moved) ctx.setParam('mtx', param, value('mtx', param) <= L.OFF_DB ? XP_ON_DB : L.OFF_DB);
        drag = null;
      };
      b.onpointercancel = () => { drag = null; };
      b.onkeydown = (e) => {
        if (e.key !== 'ArrowUp' && e.key !== 'ArrowDown') return;
        e.preventDefault();
        const now = value('mtx', param);
        const next = now <= L.OFF_DB ? (e.key === 'ArrowUp' ? XP_MIN_DB : L.OFF_DB) : now + (e.key === 'ArrowUp' ? 0.5 : -0.5);
        ctx.setParam('mtx', param, next < XP_MIN_DB ? L.OFF_DB : Math.min(10, next));
      };
      return b;
    }

    function buildMatrix() {
      const outs = show().io.outputs;
      const head = el('tr', {}, el('th', { scope: 'col', text: t('live.matrixSource') }),
        ...Array.from({ length: outs }, (_, c) => el('th', { scope: 'col' }, outLabel(c), el('br'), el('small', { 'data-delay': String(c) }))));
      const rows = L.MATRIX_ROWS.map((row, r) => el('tr', {}, el('th', { scope: 'row', text: rowLabel(row) }),
        ...Array.from({ length: outs }, (_, c) => el('td', {}, crosspoint(r, c)))));
      const table = el('table', { class: 'mx' }, el('thead', {}, head), el('tbody', {}, ...rows));
      const outRows = Array.from({ length: outs }, (_, c) => el('div', { class: 'mx-out' },
        el('button', { class: 'mbtn n', type: 'button', text: outLabel(c), title: t('live.renameTitle'), 'aria-pressed': String(c === outSel),
          onclick: () => { outSel = c; render(); }, ondblclick: () => ctx.rename('out' + (c + 1)) }),
        el('div', { class: 'bar' }, el('i', { 'data-out': String(c) })), el('span', { class: 'd', 'data-delay': String(c) })));
      const d = ctx.descriptor('mtx');
      const controls = new Map(OUTPUT_CONTROLS.map((k) => {
        const id = `out_${outSel + 1}_${k}`;
        const p = d.params.find((x) => x.id === id);
        return [id, control(p, (v) => ctx.setParam('mtx', id, v))];
      }));
      parts.body.replaceChildren(el('div', { class: 'mx-wrap' }, el('div', { class: 'mx-scroll' }, table),
        el('div', { class: 'mx-outs' }, el('span', { class: 'etch section-title', text: t('live.outputs') }), ...outRows,
          el('div', { class: 'sel-controls' }, ...[...controls.values()].map((w) => w.root)))));
      return { controls };
    }

    function refreshMatrix() {
      for (const b of parts.body.querySelectorAll('.xp')) {
        const db = value('mtx', b.dataset.param);
        const on = db > L.OFF_DB;
        b.classList.toggle('on', on);
        b.textContent = on ? L.formatDb(db) : '—';
        const [, r, c] = b.dataset.param.split('_').map(Number);
        b.setAttribute('aria-label', t('live.crosspoint', { row: rowLabel(L.MATRIX_ROWS[r - 1]), out: outLabel(c - 1), value: on ? L.formatDb(db) + ' dB' : '—' }));
      }
      for (const s of parts.body.querySelectorAll('[data-delay]')) {
        s.textContent = t('live.delay', { ms: ctx.num(value('mtx', `out_${Number(s.dataset.delay) + 1}_delay`), 1) });
      }
      if (view && view.controls) for (const [id, w] of view.controls) if (!w.isActive()) w.refresh(value('mtx', id));
    }

    /** Changing a key rewires the console; the compressor listens to its key from then on. */
    function setKey(target, source) {
      const params = source ? { comp: 1, comp_key: 1 } : { comp_key: 0 };
      ctx.reshape((show) => S.setKey(show, target, source), { [target]: params });
    }

    function sourceSelect(entries, target, value, onChange) {
      const sources = entries.filter((e) => e.kind === 'channel' && e.id !== target);
      const sel = el('select', { class: 'lcd type-select', 'aria-label': t('live.keyFrom'), onchange: () => onChange(sel.value || null) },
        el('option', { value: '', text: t('live.keyNone') }), ...sources.map((e) => el('option', { value: e.id, text: e.num + ' · ' + e.name })));
      sel.value = value || '';
      return sel;
    }

    function sideCard(s, entries, e) {
      const item = E.itemOf(s, e.id);
      return el('div', { class: 'lcd card column' },
        el('b', { text: e.num + ' · ' + e.name }),
        el('label', { class: 'p' }, t('live.keyFrom') + ' ', sourceSelect(entries, e.id, item.key, (v) => setKey(e.id, v))),
        el('div', { class: 'side-row' },
          el('button', { class: 'mbtn', type: 'button', 'data-comp': e.id, text: t('live.chips.comp'),
            onclick: () => ctx.setParam(e.id, 'comp', value(e.id, 'comp') >= 0.5 ? 0 : 1) }),
          el('span', { class: 'p', 'data-thr': e.id })),
        el('div', { class: 'lvl' }, el('i', { 'data-gr': e.id })));
    }

    function buildSide() {
      const s = show();
      const entries = global.HepLiveStrips.entriesOf(s, t);
      const targets = entries.filter((e) => e.kind === 'channel' || /^sub\d+$/.test(e.id));
      const routed = targets.filter((e) => E.itemOf(s, e.id).key);
      const free = targets.filter((e) => !E.itemOf(s, e.id).key);
      const target = el('select', { class: 'lcd type-select', 'aria-label': t('live.keyTarget') },
        ...free.map((e) => el('option', { value: e.id, text: e.num + ' · ' + e.name })));
      let source = null;
      const pick = el('span');
      const refreshPick = () => pick.replaceChildren(sourceSelect(entries, target.value, null, (v) => { source = v; }));
      target.onchange = () => { source = null; refreshPick(); };
      refreshPick();
      const add = el('div', { class: 'side-add' }, el('span', { class: 'etch', text: t('live.keyAdd') }), target, pick,
        el('button', { class: 'mbtn go', type: 'button', text: t('live.keyRoute'), onclick: () => { if (source && target.value) setKey(target.value, source); } }));
      const cards = routed.length ? el('div', { class: 'cards' }, ...routed.map((e) => sideCard(s, entries, e)))
        : el('p', { class: 'side-empty', text: t('live.sideNone') });
      parts.body.replaceChildren(el('div', { class: 'side-wrap' }, cards, free.length ? add : null));
      return {};
    }

    function refreshSide() {
      for (const b of parts.body.querySelectorAll('[data-comp]')) {
        const on = value(b.dataset.comp, 'comp') >= 0.5;
        b.classList.toggle('on', on);
        b.setAttribute('aria-pressed', String(on));
      }
      for (const x of parts.body.querySelectorAll('[data-thr]')) {
        x.textContent = t('live.sideRoute', { thr: L.formatDb(value(x.dataset.thr, 'comp_thr')) });
      }
    }

    function fxSummary(id, d) {
      const fields = FX_SUMMARY[d.type] || [];
      return fields.map((pid) => {
        const p = d.params.find((x) => x.id === pid);
        return p ? p.name + ' ' + global.Hep.param.format(p, value(id, pid)) : '';
      }).filter(Boolean).join(' · ');
    }

    function fxCard(s, f, k) {
      const id = 'fx' + (k + 1);
      const d = ctx.descriptor(id);
      const senders = s.channels.filter((c, i) => value(L.channelId(i), 'send' + (k + 1)) > L.OFF_DB).length;
      const engine = E.typeSelect(Object.keys(L.FX_TYPES), d ? d.type : '', t('live.fxEngine'), ctx.typeName,
        (type) => ctx.reshape((show) => S.setFxType(show, k, type)));
      return el('div', { class: 'lcd card' + (fxSel === k ? ' sel' : '') },
        el('span', { class: 'well' }, Icons.svg(d ? d.type : '', 32)),
        el('div', { class: 'info' },
          el('button', { class: 'rename', type: 'button', title: t('live.renameTitle'), onclick: () => ctx.rename(id) },
            el('b', { text: t('live.fxName', { n: k + 1 }) + ' · ' + (f.name || t('live.fx.' + f.role)) })),
          el('span', { class: 'p', text: d ? fxSummary(id, d) : '' }),
          el('div', { class: 'lvl' }, el('i', { 'data-fxr': 'fxr' + (k + 1) })),
          el('span', { class: 's', text: senders ? t('live.fxSources', { n: senders }) : t('live.fxNoSources') }),
          el('div', { class: 'side-row' }, engine,
            el('button', { class: 'mbtn' + (fxSel === k ? ' on' : ''), type: 'button', text: t('live.fxEdit'), 'aria-pressed': String(fxSel === k),
              onclick: () => { fxSel = fxSel === k ? null : k; render(); } }))));
    }

    function buildFx() {
      const s = show();
      const cards = el('div', { class: 'cards' }, ...s.fx.map((f, k) => fxCard(s, f, k)));
      const d = fxSel !== null ? ctx.descriptor('fx' + (fxSel + 1)) : null;
      const panel = d ? E.paramPanel('fx' + (fxSel + 1), d, ctx) : null;
      parts.body.replaceChildren(el('div', { class: 'side-wrap' }, cards, panel ? panel.root : null));
      return { panel };
    }

    function render() {
      if (!show()) return;
      parts.tabs.replaceChildren(...TABS.map((k) => el('button', {
        class: 'mbtn' + (k === tab ? ' on' : ''), type: 'button', role: 'tab', 'aria-selected': String(k === tab), text: t('live.tabs.' + k),
        onclick: () => { tab = k; render(); },
      })));
      parts.help.textContent = t('live.help.' + tab);
      view = tab === 'matrix' ? buildMatrix() : tab === 'side' ? buildSide() : buildFx();
      refresh();
    }

    function refresh() {
      if (!show()) return;
      if (tab === 'matrix') refreshMatrix();
      else if (tab === 'side') refreshSide();
      else if (view && view.panel) view.panel.refresh();
    }

    function meters(tele) {
      if (!tele) return;
      for (const i of parts.body.querySelectorAll('[data-out]')) {
        const o = (tele.outputs || [])[Number(i.dataset.out)];
        i.style.width = `${pct(o ? o.peak : METER_FLOOR_DB)}%`;
      }
      for (const i of parts.body.querySelectorAll('[data-fxr]')) {
        const n = tele.nodes && tele.nodes[i.dataset.fxr];
        i.style.width = `${pct(n && n.meters ? n.meters.post : METER_FLOOR_DB)}%`;
      }
      for (const i of parts.body.querySelectorAll('[data-gr]')) {
        const n = tele.nodes && tele.nodes[i.dataset.gr];
        i.style.width = `${Math.min(100, (-((n && n.meters && n.meters.gr) || 0) / 20) * 100)}%`;
      }
    }

    return { render, refresh, meters, tab: () => tab };
  }

  global.HepLiveTabs = { create };
})(typeof window !== 'undefined' ? window : globalThis);
