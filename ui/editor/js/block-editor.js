/*
 * Block editor dialog (the "Editors" artboard): header with name, id,
 * channels, latency and CPU; model buttons from the block's `model`
 * parameter; a live visualisation with IN / GR-or-LFO / OUT meters; knobs for
 * continuous parameters and button groups for the options; A/B compare and
 * "reset model" in the footer. Opens on double click on a block or from the
 * inspector. The Sidechain button (only here) picks a control to hook to a
 * block's output level, or edits / removes a hook (sidechain-panel.js).
 * Plain script: window.HepBlockEditor.
 */
(function (global) {
  'use strict';

  const { el, levelBar, grBar, fmtDb, control, channelText } = global.HepWidgets;
  const HISTORY_POINTS = 120;   // GR history: 2 px each on the right of the viz
  const SPECTRUM_FALL_DB = 0.5; // per telemetry message
  const MODEL_PARAM = 'model';

  const I18n = global.HepI18n;
  const { t } = I18n;
  const fmt1 = (v) => I18n.num(v, 1);

  /**
   * @param {{client: object, setParam(node: string, p: string, v: number): void, budgetUs(): number,
   *          bpm(): number, toast(text: string): void, graph(): object, typeName(type: string): string,
   *          setSidechain(node: string, param: string, route: (object|null)): Promise<void>,
   *          presetBar(node: string, local: {valueOf(id: string): number, set(id: string, v: number): void}): ({root: HTMLElement, refresh(): void}|null),
   *          chain?(node: object): (HTMLElement|null), hidden?(param: object, d: object, node: object): boolean, accordion?(d: object): boolean,
 *          tools?(node: object, d: object): ({head: HTMLElement[], body: HTMLElement, refresh(): void, shape: string}|null), fullPage?: boolean}} api
   * Optional, for the LIVE console: `chain` puts a bar on top (the channel's inserts), `hidden`
   * leaves out the controls the console already has, `accordion` folds the controls by group
   * (one open at a time, so the editor never scrolls); without setSidechain there is no Sidechain button.
 * For RIG: `tools` adds the block's power, MIDI, remove, widths, assets and branches (block-tools.js),
 * `fullPage` makes the editor take the whole window.
   */
  function create(api) {
    const dlg = el('dialog', { class: 'block-editor plate' + (api.fullPage ? ' full' : ''), 'aria-label': t('editor.dialogLabel', { name: '' }) });
    document.body.append(dlg);
    let view = null;
    let pending = null; // the block being opened, before its view exists
    let raf = 0;
    let lastFrame = 0;

    const Sc = global.HepSidechain;
    // A hooked parameter shows what the sidechain makes of it now (telemetry), else its own value.
    // Telemetry may lag a removed hook by a frame: only a parameter the graph still hooks counts.
    const driven = (id) => (Sc.routeOf(view.node, id) && view.tele && view.tele.mods && Object.hasOwn(view.tele.mods, id) ? view.tele.mods[id] : undefined);
    const valueOf = (id) => (view.live.has(id) ? view.live.get(id) : driven(id) ?? api.client.valueOf(view.nodeId, id));
    const paramOf = (id) => view.d.params.find((q) => q.id === id);
    const p = (id, fallback) => (paramOf(id) ? valueOf(id) : fallback);
    // The engine's enum label (for logic) and the translated one (for display).
    const enumAt = (id, list, fallback) => {
      const q = paramOf(id);
      return q && q[list] ? q[list][Math.round(valueOf(id))] ?? fallback : fallback;
    };
    const label = (id, fallback) => enumAt(id, 'enumKeys', enumAt(id, 'enumLabels', fallback));
    const text = (id, fallback) => enumAt(id, 'enumLabels', fallback);

    function set(id, v) {
      view.live.set(id, v);
      api.setParam(view.nodeId, id, v);
      refresh();
    }

    function modelRow(d) {
      const mp = d.params.find((q) => q.id === MODEL_PARAM && q.type === 'enum');
      if (!mp) return null;
      const buttons = mp.enumLabels.map((name, i) => el('button', { class: 'mbtn', type: 'button', text: name, 'aria-pressed': 'false', onclick: () => set(MODEL_PARAM, i) }));
      const info = el('span', { class: 'model-text' });
      return {
        root: el('div', { class: 'model-block' }, el('div', { class: 'models', role: 'group', 'aria-label': mp.name }, el('span', { class: 'etch lab', text: mp.name }), ...buttons), info),
        refresh() {
          const idx = Math.round(valueOf(MODEL_PARAM));
          buttons.forEach((b, i) => { b.classList.toggle('on', i === idx); b.setAttribute('aria-pressed', String(i === idx)); });
          const key = (mp.enumKeys || mp.enumLabels)[idx] || '';
          info.textContent = I18n.modelText(d.type, key) || mp.description || d.description;
        },
      };
    }

    function meters() {
      const inM = levelBar(14, 180, true);
      const outM = levelBar(14, 180, true);
      const grM = grBar(14, 180, -24);
      const lfoBar = el('div', { class: 'lfo-bar' }, el('div', { class: 'lfo-fill' }));
      const mid = el('div', { class: 'mcol' }, grM.root, el('span', { class: 'lab', text: 'GR' }));
      const lfoCol = el('div', { class: 'mcol' }, lfoBar, el('span', { class: 'lab', text: 'LFO' }));
      const root = el('div', { class: 'lcd be-meters' },
        el('div', { class: 'mcol' }, inM.root, el('span', { class: 'lab', text: 'IN' })), mid, lfoCol,
        el('div', { class: 'mcol' }, outM.root, el('span', { class: 'lab', text: 'OUT' })));
      return { root, inM, outM, grM, mid, lfoCol, lfoFill: lfoBar.firstChild };
    }

    function controlsFor(d) {
      const knobs = el('div', { class: 'be-knobs' });
      const faders = el('div', { class: 'be-faders' });
      const opts = el('div', { class: 'be-opts' });
      const controls = new Map();
      for (const q of d.params) {
        if (q.id === MODEL_PARAM || (api.hidden && api.hidden(q, d, view ? view.node : pending))) continue;
        const c = control(q, (v) => set(q.id, v));
        if (Sc.canDrive(q)) {
          c.root.dataset.param = q.id;
          c.root.append(el('button', { class: 'sc-badge', type: 'button', text: 'SC', hidden: true, onclick: () => openSidechain(q.id) }));
        }
        controls.set(q.id, c);
        if (q.widget === 'fader') {
          faders.append(c.root);
        } else if (q.type === 'continuous') {
          if (q.group) c.root.append(el('span', { class: 'grp', text: q.group }));
          knobs.append(c.root);
        } else {
          opts.append(c.root);
        }
      }
      return { knobs, faders, opts, controls };
    }

    /** The controls folded by group: a head per group, one group open at a time. */
    function accordionFor(ctl, d) {
      const groups = new Map();
      for (const q of d.params) {
        const c = ctl.controls.get(q.id);
        if (!c) continue;
        const name = q.group || t('editor.mainGroup');
        if (!groups.has(name)) groups.set(name, []);
        groups.get(name).push({ q, c });
      }
      const sections = [...groups.entries()].map(([name, list], i) => {
        const knobs = el('div', { class: 'be-knobs' }, ...list.filter((x) => x.q.type === 'continuous').map((x) => x.c.root));
        const opts = el('div', { class: 'be-opts' }, ...list.filter((x) => x.q.type !== 'continuous').map((x) => x.c.root));
        const body = el('div', { class: 'be-acc-body' }, opts.childElementCount ? opts : '', knobs.childElementCount ? knobs : '');
        const head = el('button', { class: 'be-acc-head etch', type: 'button', 'aria-expanded': String(i === 0), text: name });
        const section = el('section', { class: 'be-acc' + (i === 0 ? ' open' : '') }, head, body);
        head.onclick = () => {
          for (const other of root.children) {
            const open = other === section && !section.classList.contains('open');
            other.classList.toggle('open', open);
            other.firstChild.setAttribute('aria-expanded', String(open));
          }
        };
        return section;
      });
      const root = el('div', { class: 'be-accordion' }, ...sections);
      for (const x of root.querySelectorAll('.grp')) x.remove(); // the head names the group
      return root;
    }

    // --- sidechain ---------------------------------------------------------------
    function setAssign(on) {
      view.assign = on;
      dlg.classList.toggle('sc-assign', on);
      if (!view.scBtn) return;
      view.scBtn.setAttribute('aria-pressed', String(on));
      view.scBtn.classList.toggle('on', on);
      if (on) api.toast(t('sidechain.pick'));
    }

    /** While picking, a press on a control chooses it instead of moving it. */
    function pickControl(e) {
      if (!view || !view.assign) return;
      const host = e.target.closest('[data-param]');
      if (!host) return;
      e.preventDefault();
      e.stopPropagation();
      if (e.type === 'click') openSidechain(host.dataset.param);
    }

    function openSidechain(paramId) {
      const q = paramOf(paramId);
      if (!q) return;
      setAssign(false);
      const g = api.graph();
      const sources = g.nodes.map((n) => ({ id: n.id, label: `${n.id} · ${api.typeName(n.type)}` }));
      const done = () => closeSidechain();
      view.panel = global.HepSidechainPanel.create({
        nodeId: view.nodeId, param: q, route: Sc.routeOf(view.node, paramId), sources,
        initial: Sc.initialRoute(g, view.nodeId, q, api.client.valueOf(view.nodeId, paramId)),
        apply: (route) => api.setSidechain(view.nodeId, paramId, route).then(done),
        remove: () => api.setSidechain(view.nodeId, paramId, null).then(done),
        close: done,
      });
      view.scHost.replaceChildren(view.panel.root);
      view.panel.update(api.client.state.telemetry);
    }

    function closeSidechain() {
      if (!view) return;
      view.panel = null;
      view.scHost.replaceChildren();
    }

    /** SC badge and highlight on every hooked control. */
    function markDriven() {
      for (const [id, c] of view.ctl.controls) {
        const route = Sc.routeOf(view.node, id);
        c.root.classList.toggle('sc-on', !!route);
        const badge = c.root.querySelector(':scope > .sc-badge');
        if (!badge) continue;
        badge.hidden = !route;
        badge.title = route ? t('sidechain.badgeTitle', { source: route.source }) : '';
      }
    }

    // --- A/B ------------------------------------------------------------------
    const snapshot = () => Object.fromEntries(view.d.params.map((q) => [q.id, valueOf(q.id)]));
    function apply(values) { for (const [id, v] of Object.entries(values)) if (valueOf(id) !== v) set(id, v); }
    function toggleAB() {
      const other = view.slot === 'A' ? 'B' : 'A';
      view.slots[view.slot] = snapshot();
      if (view.slots[other]) apply(view.slots[other]);
      view.slot = other;
      view.abBtn.textContent = t('editor.compare', { slot: other });
      api.toast(view.slots[other] ? t('editor.slot', { slot: other }) : t('editor.slotCopy', { slot: other, from: other === 'A' ? 'B' : 'A' }));
    }
    function resetModel() {
      for (const q of view.d.params) if (q.id !== MODEL_PARAM && q.type !== 'trigger' && valueOf(q.id) !== q.default) set(q.id, q.default);
    }

    function open(node, base) {
      if (!node || !base) return;
      // A graphic EQ shows only the bands of its count, as faders named by frequency.
      const d = global.HepGraphicEq.present(base, api.client.valueOf(node.id, 'bands'), I18n.num);
      const model = modelRow(d);
      const m = meters();
      pending = node;
      const ctl = controlsFor(d);
      const tools = api.tools ? api.tools(node, d) : null;
      const folded = api.accordion && api.accordion(d) ? accordionFor(ctl, d) : null;
      const chain = api.chain ? api.chain(node) : null;
      const vizHost = el('div', { class: 'lcd be-viz' });
      const sub = el('span', { class: 'mono sub' });
      const foot = el('span', { class: 'mono be-foot' });
      const presets = api.presetBar ? api.presetBar(node.id, {
        // Built before the view of this block exists: until then the engine's values.
        valueOf: (id) => (view && view.nodeId === node.id ? valueOf(id) : api.client.valueOf(node.id, id)),
        set: (id, v) => set(id, v),
      }) : null;
      const abBtn = el('button', { class: 'mbtn', type: 'button', text: t('editor.compare', { slot: 'A' }), onclick: toggleAB });
      const scBtn = !api.setSidechain ? null : el('button', { class: 'mbtn sc-toggle', type: 'button', text: t('sidechain.button'), title: t('sidechain.buttonTitle'), 'aria-pressed': 'false',
        onclick: () => setAssign(!view.assign) });
      const scHost = el('div', { class: 'sc-host' });
      for (const box of [ctl.knobs, ctl.faders, ctl.opts, folded].filter(Boolean)) {
        box.addEventListener('pointerdown', pickControl, true);
        box.addEventListener('click', pickControl, true);
      }
      dlg.replaceChildren(
        el('div', { class: 'brushed be-head' },
          el('div', { class: 'screw' }),
          el('div', { class: 'who' }, el('strong', { class: 'etch', text: d.name }), sub),
          el('div', { class: 'spacer' }),
          ...(tools ? tools.head : []),
          tools ? el('button', { class: 'mbtn icon', type: 'button', title: t('editor.close'), 'aria-label': t('editor.close'), onclick: close },
            global.HepBlockTools.icon('close')) : el('div', { class: 'screw' })),
        el('div', { class: 'be-body' + (folded ? ' folded' : '') },
          chain || '',
          presets ? presets.root : '',
          tools ? tools.body : '',
          model ? model.root : el('span', { class: 'model-text', text: d.description }),
          el('div', { class: 'be-row' }, vizHost, m.root),
          scHost,
          ctl.faders.childElementCount ? ctl.faders : '',
          folded || ctl.knobs,
          !folded && ctl.opts.childElementCount ? ctl.opts : ''),
        el('div', { class: 'be-footer' }, foot, el('div', { class: 'spacer' }),
          scBtn || '',
          abBtn,
          el('button', { class: 'mbtn', type: 'button', text: t('editor.reset'), title: t('editor.resetTitle'), onclick: resetModel }),
          el('button', { class: 'mbtn primary', type: 'button', text: t('editor.close'), onclick: close })));
      view = {
        nodeId: node.id, node, d, base, model, m, ctl, presets, sub, foot, abBtn, viz: global.HepViz.create(vizHost),
        live: new Map(), history: { gr: [], hold: null }, tele: null, slot: 'A', slots: { A: null, B: null }, t0: performance.now(),
        scBtn, scHost, panel: null, assign: false, tools,
      };
      dlg.classList.remove('sc-assign');
      dlg.setAttribute('aria-label', t('editor.dialogLabel', { name: d.name }));
      refresh();
      if (!dlg.open) dlg.showModal();
      if (!raf) raf = requestAnimationFrame(frame);
    }

    function close() {
      if (dlg.open) dlg.close();
    }
    dlg.addEventListener('close', () => { dlg.classList.remove('sc-assign'); view = null; cancelAnimationFrame(raf); raf = 0; });
    dlg.addEventListener('click', (e) => { if (e.target === dlg) close(); }); // backdrop

    function refresh() {
      if (!view) return;
      if (view.model) view.model.refresh();
      if (view.presets) view.presets.refresh();
      if (view.tools) view.tools.refresh();
      markDriven();
      for (const [id, c] of view.ctl.controls) if (!c.isActive()) c.refresh(valueOf(id));
      const synced = p('sync', 0) >= 0.5;
      // The knob that sync replaces: LFO rate, delay time or reverb pre-delay.
      const free = ['rate', 'time_ms', 'predelay_ms'].map((id) => view.ctl.controls.get(id)).find(Boolean);
      if (free && paramOf('sync')) free.root.classList.toggle('muted', synced);
      const division = view.ctl.controls.get('division');
      if (division) division.root.classList.toggle('muted', !synced);
    }

    /** Parameter changed on the engine (any client): drop our pending value once confirmed. */
    function onParam(msg) {
      if (!view || msg.node !== view.nodeId) return;
      if (msg.param === 'bands' && global.HepGraphicEq.isGeq(view.d.type)) return open(view.node, view.base);
      if (view.live.get(msg.param) === msg.value) view.live.delete(msg.param);
      else if (!view.live.has(msg.param)) refresh();
    }

    function onGraph(doc) {
      if (!view) return;
      const node = doc.nodes.find((n) => n.id === view.nodeId);
      if (!node || node.type !== view.d.type) return close();
      if (view.tools && view.tools.shape !== global.HepBlockTools.shapeOf(node)) return open(node, view.base); // branches, assets
      view.node = node;
      refresh();
    }

    function onTelemetry(tele) {
      if (!view) return;
      const n = Object.hasOwn(tele.nodes, view.nodeId) ? tele.nodes[view.nodeId] : null;
      view.tele = n;
      if (view.panel) view.panel.update(tele);
      if (!n) return;
      if (n.mods) for (const id of Object.keys(n.mods)) {
        const c = view.ctl.controls.get(id);
        if (c && !c.isActive() && !view.live.has(id)) c.refresh(n.mods[id]);
      }
      // A spectrum's peak hold (~7 dB/s fall at the telemetry rate).
      if (n.analysis && n.analysis.bands) view.history.hold = global.HepVizModel.holdBands(view.history.hold, n.analysis.bands, SPECTRUM_FALL_DB);
      view.m.inM.set(n.in);
      view.m.outM.set(n.out);
      const gr = n.meters.gr;
      if (gr !== undefined) {
        view.m.grM.set(gr);
        view.history.gr = view.history.gr.concat([gr]).slice(-HISTORY_POINTS);
      }
      const budget = api.budgetUs();
      const chText = api.channelsOf ? channelText(api.channelsOf(view.nodeId)) : '';
      view.sub.textContent = t('editor.sub', { id: view.nodeId, type: view.d.type, version: view.d.version, channels: chText, peak: fmtDb(n.in.peak), cpu: fmt1(n.cpu.meanUs) }) +
        (budget > 0 ? ' ' + t('editor.cpuShare', { pct: fmt1(n.cpu.maxUs / budget * 100) }) : '');
    }

    /** The library file a slot of the open block points at now (the graph may have changed). */
    function asset(slot) {
      const g = api.client.state.graph;
      const node = g && g.graph.nodes.find((n) => n.id === view.nodeId);
      const id = node && node.assets && node.assets[slot];
      return id ? api.client.assets().find((a) => a.id === id) || null : null;
    }

    function frame(now) {
      raf = 0;
      if (!view) return;
      const dt = lastFrame ? Math.min(0.1, (now - lastFrame) / 1000) : 0;
      lastFrame = now;
      const scene = view.viz.render({
        type: view.d.type, d: view.d, p, label, text, tele: view.tele, history: view.history, bpm: api.bpm(), t: (now - view.t0) / 1000, asset,
      }, dt);
      const hasGr = view.d.meters.some((mm) => mm.id === 'gr');
      const hasLfo = scene.lfo !== undefined;
      view.m.mid.hidden = !hasGr;
      view.m.lfoCol.hidden = !hasLfo || hasGr;
      if (hasLfo) view.m.lfoFill.style.height = ((scene.lfo + 1) * 50).toFixed(1) + '%';
      const synced = p('sync', 0) >= 0.5;
      const vars = { division: text('division', '1/4'), bpm: fmt1(api.bpm()) };
      view.foot.textContent = t(paramOf('sync') ? (synced ? 'editor.footSync' : 'editor.footFree') : 'editor.footTempo', vars);
      raf = requestAnimationFrame(frame);
    }

    return { open, close, onParam, onGraph, onTelemetry, refresh, isOpen: () => !!view };
  }

  global.HepBlockEditor = { create };
})(typeof window !== 'undefined' ? window : globalThis);
