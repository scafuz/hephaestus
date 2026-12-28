/*
 * The drawer at the bottom of the LIVE console: Setup (live-setup.js), the
 * mix matrix (crosspoints, output levels, alignment delays), the sidechain
 * routes and the FX or aux buses. A tab opens it, the same tab folds it away,
 * so the strips get the whole height when nothing else is needed.
 * Plain script: window.HepLiveTabs.
 */
(function (global) {
  'use strict';

  const L = global.HepLiveModel;
  const E = global.HepLiveEdit;
  const S = global.HepLiveShow;
  const Y = global.HepLiveLayout;
  const { el, control } = global.HepWidgets;
  const Icons = global.HepIcons;
  const TABS = ['setup', 'matrix', 'side', 'fx'];
  const METER_FLOOR_DB = -60;
  const XP_ON_DB = 0;
  const XP_MIN_DB = -40;
  const XP_STEPS = [-3, -0.5, 0.5, 3];
  const OUTPUT_CONTROLS = ['level', 'delay', 'mute'];
  // What each FX engine card summarises: the engine's main setting.
  const FX_SUMMARY = { 'hep.reverb': ['model', 'decay'], 'hep.delay': ['time_ms', 'feedback'] };

  const pct = (db) => Math.max(0, Math.min(100, ((db - METER_FLOOR_DB) / -METER_FLOOR_DB) * 100));

  function create(parts, ctx) {
    const { t } = ctx;
    let tab = null; // null = folded
    let outSel = 0;
    let xpSel = { r: 0, c: 0 };
    let view = null;
    const value = (id, p) => ctx.client.valueOf(id, p);
    const show = () => ctx.show();
    const label = (id) => E.labelOf(show(), id, t);
    const fullName = (id) => label(id).num + ' · ' + label(id).name;

    function rowLabel(row) {
      return row === 'main_l' || row === 'main_r' ? t('live.rows.' + row) : fullName(row);
    }
    const outLabel = (c) => (show().outputs[c] && show().outputs[c].name) || t('live.out', { n: c + 1 });

    const xpParam = (r, c) => `x_${r + 1}_${c + 1}`;
    const clampXp = (db) => (db < XP_MIN_DB ? L.OFF_DB : Math.min(10, Math.round(db * 2) / 2));

    /** A tap selects the crosspoint; the panel beside the table switches it and sets its level. Arrows still nudge it. */
    function crosspoint(r, c) {
      const param = xpParam(r, c);
      const b = el('button', { class: 'xp', type: 'button', 'data-param': param, 'data-row': String(r),
        onclick: () => { xpSel = { r, c }; refreshMatrix(); } });
      b.onkeydown = (e) => {
        if (e.key !== 'ArrowUp' && e.key !== 'ArrowDown') return;
        e.preventDefault();
        const now = value('mtx', param);
        const next = now <= L.OFF_DB ? (e.key === 'ArrowUp' ? XP_MIN_DB : L.OFF_DB) : now + (e.key === 'ArrowUp' ? 0.5 : -0.5);
        ctx.setParam('mtx', param, clampXp(next));
      };
      return b;
    }

    function crosspointPanel() {
      const name = el('strong', { class: 'xp-name' });
      const lcd = el('span', { class: 'lcd xp-value' });
      const bar = el('i');
      const nudge = (d) => {
        const param = xpParam(xpSel.r, xpSel.c);
        const now = value('mtx', param);
        ctx.setParam('mtx', param, clampXp((now <= L.OFF_DB ? XP_ON_DB : now) + d));
      };
      const steps = XP_STEPS.map((d) => el('button', { class: 'mbtn', type: 'button', text: (d > 0 ? '+' : '−') + ctx.num(Math.abs(d), d % 1 ? 1 : 0),
        'aria-label': t('live.xpStep', { d: (d > 0 ? '+' : '−') + ctx.num(Math.abs(d), d % 1 ? 1 : 0) }), onclick: () => nudge(d) }));
      const toggle = el('button', { class: 'mbtn xp-toggle', type: 'button', onclick: () => {
        const param = xpParam(xpSel.r, xpSel.c);
        ctx.setParam('mtx', param, value('mtx', param) <= L.OFF_DB ? XP_ON_DB : L.OFF_DB);
      } });
      const root = el('div', { class: 'xp-panel', role: 'group', 'aria-label': t('live.xpSelected') },
        el('span', { class: 'etch section-title', text: t('live.xpSelected') }), name,
        el('div', { class: 'xp-meter' }, lcd, el('div', { class: 'bar' }, bar)),
        el('div', { class: 'xp-steps' }, ...steps, toggle));
      return { root, name, lcd, bar, toggle };
    }

    function refreshCrosspointPanel(p) {
      const db = value('mtx', xpParam(xpSel.r, xpSel.c));
      const on = db > L.OFF_DB;
      p.name.textContent = t('live.xpRoute', { row: rowLabel(view.rows[xpSel.r]), out: outLabel(xpSel.c) });
      p.lcd.textContent = on ? L.formatDb(db) + ' dB' : t('live.xpOffValue');
      p.lcd.classList.toggle('off', !on);
      p.bar.style.width = `${on ? Math.max(0, Math.min(100, ((db - XP_MIN_DB) / (10 - XP_MIN_DB)) * 100)) : 0}%`;
      p.toggle.textContent = on ? t('live.xpOff') : t('live.xpOn');
      p.toggle.classList.toggle('go', !on);
    }

    function outputControls() {
      const d = ctx.descriptor('mtx');
      return new Map(OUTPUT_CONTROLS.map((k) => {
        const id = `out_${outSel + 1}_${k}`;
        return [id, control(d.params.find((x) => x.id === id), (v) => ctx.setParam('mtx', id, v))];
      }));
    }

    function buildMatrix() {
      const outs = show().io.outputs;
      const rows = L.matrixRows(show());
      const head = el('tr', {}, el('th', { scope: 'col', text: t('live.matrixSource') }),
        ...Array.from({ length: outs }, (_, c) => el('th', { scope: 'col' }, outLabel(c), el('br'), el('small', { 'data-delay': String(c) }))));
      const body = rows.map((row, r) => el('tr', {}, el('th', { scope: 'row', text: rowLabel(row) }),
        ...Array.from({ length: outs }, (_, c) => el('td', {}, crosspoint(r, c)))));
      outSel = Math.min(outSel, outs - 1);
      xpSel = { r: Math.min(xpSel.r, rows.length - 1), c: Math.min(xpSel.c, outs - 1) };
      const xpPanel = crosspointPanel();
      const outRows = Array.from({ length: outs }, (_, c) => el('div', { class: 'mx-out' },
        el('button', { class: 'mbtn n' + (c === outSel ? ' on' : ''), type: 'button', text: outLabel(c), title: t('live.renameTitle'), 'aria-pressed': String(c === outSel),
          onclick: () => { outSel = c; render(); }, ondblclick: () => ctx.rename('out' + (c + 1)) }),
        el('div', { class: 'bar' }, el('i', { 'data-out': String(c) })), el('span', { class: 'd', 'data-delay': String(c) })));
      const controls = outputControls();
      parts.body.replaceChildren(el('div', { class: 'mx-wrap' },
        el('div', { class: 'mx-scroll' }, el('table', { class: 'mx' }, el('thead', {}, head), el('tbody', {}, ...body))),
        el('div', { class: 'mx-outs' }, xpPanel.root, el('span', { class: 'etch section-title', text: t('live.outputs') }), el('div', { class: 'mx-out-list' }, ...outRows),
          el('div', { class: 'sel-controls' }, ...[...controls.values()].map((w) => w.root)))));
      return { controls, rows, xpPanel };
    }

    function refreshMatrix() {
      for (const b of parts.body.querySelectorAll('.xp')) {
        const db = value('mtx', b.dataset.param);
        const on = db > L.OFF_DB;
        b.classList.toggle('on', on);
        const r = Number(b.dataset.row);
        const sel = r === xpSel.r && Number(b.dataset.param.split('_')[2]) - 1 === xpSel.c;
        b.classList.toggle('sel', sel);
        b.setAttribute('aria-pressed', String(sel));
        b.textContent = on ? L.formatDb(db) : '—';
        const c = Number(b.dataset.param.split('_')[2]);
        b.setAttribute('aria-label', t('live.crosspoint', { row: rowLabel(view.rows[Number(b.dataset.row)]), out: outLabel(c - 1), value: on ? L.formatDb(db) + ' dB' : '—' }));
      }
      for (const s of parts.body.querySelectorAll('[data-delay]')) {
        s.textContent = t('live.delay', { ms: ctx.num(value('mtx', `out_${Number(s.dataset.delay) + 1}_delay`), 1) });
      }
      for (const [id, w] of view.controls) if (!w.isActive()) w.refresh(value('mtx', id));
      refreshCrosspointPanel(view.xpPanel);
    }

    /** Changing a key rewires the console; the compressor listens to its key from then on. */
    function setKey(target, source) {
      const params = source ? { comp: 1, comp_key: 1 } : { comp_key: 0 };
      ctx.rebuild((g, sh) => Y.change(g, S.setKey(sh, target, source), { [target]: params })).catch(() => {});
    }

    function sourceSelect(target, current, onChange) {
      const sources = show().channels.map((c, i) => L.channelId(i)).filter((id) => id !== target);
      const sel = el('select', { class: 'lcd type-select', 'aria-label': t('live.keyFrom'), onchange: () => onChange(sel.value || null) },
        el('option', { value: '', text: t('live.keyNone') }), ...sources.map((id) => el('option', { value: id, text: fullName(id) })));
      sel.value = current || '';
      return sel;
    }

    function sideCard(id) {
      const item = E.itemOf(show(), id);
      return el('div', { class: 'lcd card column' },
        el('b', { text: fullName(id) }),
        el('label', { class: 'p' }, t('live.keyFrom') + ' ', sourceSelect(id, item.key, (v) => setKey(id, v))),
        el('div', { class: 'side-row' },
          el('button', { class: 'mbtn', type: 'button', 'data-comp': id, text: t('live.chips.comp'),
            onclick: () => ctx.setParam(id, 'comp', value(id, 'comp') >= 0.5 ? 0 : 1) }),
          el('span', { class: 'p', 'data-thr': id }),
          el('button', { class: 'mbtn', type: 'button', text: t('live.fxEdit'), onclick: () => ctx.edit(id) })),
        el('div', { class: 'lvl' }, el('i', { 'data-gr': id })));
    }

    function buildSide() {
      const s = show();
      const targets = [...s.channels.map((c, i) => L.channelId(i)), ...s.subs.map((x, k) => 'sub' + (k + 1))];
      const routed = targets.filter((id) => E.itemOf(s, id).key);
      const free = targets.filter((id) => !E.itemOf(s, id).key);
      const target = el('select', { class: 'lcd type-select', 'aria-label': t('live.keyTarget') },
        ...free.map((id) => el('option', { value: id, text: fullName(id) })));
      let source = null;
      const pick = el('span');
      const refreshPick = () => pick.replaceChildren(sourceSelect(target.value, null, (v) => { source = v; }));
      target.onchange = () => { source = null; refreshPick(); };
      refreshPick();
      const add = el('div', { class: 'side-add' }, el('span', { class: 'etch', text: t('live.keyAdd') }), target, pick,
        el('button', { class: 'mbtn go', type: 'button', text: t('live.keyRoute'), onclick: () => { if (source && target.value) setKey(target.value, source); } }));
      const cards = routed.length ? el('div', { class: 'cards' }, ...routed.map(sideCard)) : el('p', { class: 'side-empty', text: t('live.sideNone') });
      parts.body.replaceChildren(el('div', { class: 'side-wrap' }, cards, free.length && s.channels.length > 1 ? add : ''));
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
      return (FX_SUMMARY[d.type] || []).map((pid) => {
        const p = d.params.find((x) => x.id === pid);
        return p ? p.name + ' ' + global.Hep.param.format(p, value(id, pid)) : '';
      }).filter(Boolean).join(' · ');
    }

    function fxCard(s, f, k) {
      const type = L.busType(f);
      const aux = type === L.AUX;
      const id = (aux ? 'fxr' : 'fx') + (k + 1);
      const d = ctx.descriptor(id);
      const senders = s.channels.filter((c, i) => value(L.channelId(i), 'send' + (k + 1)) > L.OFF_DB).length;
      return el('div', { class: 'lcd card' },
        el('span', { class: 'well' }, Icons.svg(aux ? 'hep.bus' : type, 32)),
        el('div', { class: 'info' },
          el('button', { class: 'rename', type: 'button', title: t('live.renameTitle'), onclick: () => ctx.rename('fx' + (k + 1)) },
            el('b', { text: fullName('fx' + (k + 1)) })),
          el('span', { class: 'p', text: aux ? t('live.auxMix') : d ? fxSummary(id, d) : '' }),
          el('div', { class: 'lvl' }, el('i', { 'data-fxr': 'fxr' + (k + 1) })),
          el('span', { class: 's', text: senders ? t('live.fxSources', { n: senders }) : t('live.fxNoSources') }),
          el('div', { class: 'side-row' },
            el('button', { class: 'mbtn', type: 'button', text: t('live.fxEdit'), onclick: () => ctx.edit(id) }),
            el('button', { class: 'mbtn', type: 'button', text: t('live.layerOn'), onclick: () => ctx.setLayer('fx' + (k + 1)) }))));
    }

    function buildFx() {
      const s = show();
      const body = s.fx.length ? el('div', { class: 'cards' }, ...s.fx.map((f, k) => fxCard(s, f, k)))
        : el('p', { class: 'side-empty', text: t('live.fxNone') });
      parts.body.replaceChildren(el('div', { class: 'side-wrap' }, body));
      return {};
    }

    function buildSetup() {
      ctx.setup.render(parts.body);
      return {};
    }

    const BUILD = { setup: buildSetup, matrix: buildMatrix, side: buildSide, fx: buildFx };

    function render() {
      if (!show()) return;
      parts.tabs.replaceChildren(...TABS.map((k) => el('button', {
        class: 'mbtn' + (k === tab ? ' on' : ''), type: 'button', role: 'tab', 'aria-selected': String(k === tab), 'aria-expanded': String(k === tab),
        text: t('live.tabs.' + k), onclick: () => { tab = k === tab ? null : k; render(); },
      })));
      parts.plate.classList.toggle('folded', tab === null);
      parts.help.textContent = tab ? t('live.help.' + tab) : t('live.help.folded');
      parts.body.hidden = tab === null;
      view = tab ? BUILD[tab]() : null;
      refresh();
    }

    function refresh() {
      if (!show() || !tab) return;
      if (tab === 'matrix') refreshMatrix();
      else if (tab === 'side') refreshSide();
    }

    function meters(tele) {
      if (!tele || !tab) return;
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

    /** Opens a tab; null folds the drawer. */
    function openTab(k) { tab = k; render(); }

    return { render, refresh, meters, tab: () => tab, open: openTab };
  }

  global.HepLiveTabs = { create };
})(typeof window !== 'undefined' ? window : globalThis);
