/*
 * Block editor dialog (the "Editors" artboard): header with name, id,
 * channels, latency and CPU; model buttons from the block's `model`
 * parameter; a live visualisation with IN / GR-or-LFO / OUT meters; knobs for
 * continuous parameters and button groups for the options; A/B compare and
 * "reset model" in the footer. Opens on double click on a block or from the
 * inspector. Plain script: window.HepBlockEditor.
 */
(function (global) {
  'use strict';

  const { el, levelBar, grBar, fmtDb, control } = global.HepWidgets;
  const HISTORY_POINTS = 120;   // GR history: 2 px each on the right of the viz
  const MODEL_PARAM = 'model';

  /** One-line descriptions of the models shown under the model buttons (by label, case-insensitive). */
  const MODEL_TEXT = {
    'studio vca': 'VCA trasparente: attacco e rilascio come impostati, ginocchio morbido.',
    opto: 'Cella ottica: attacco morbido, rilascio che rallenta con la compressione. Per voce e clean.',
    fet: 'FET: attacco velocissimo e carattere aggressivo sui transienti.',
    bus: 'Bus/glue: dolce, rilascio automatico in due tempi. Tiene insieme il suono.',
    sustainer: 'Sustainer: allunga le note, rilascio lungo. Soglia bassa e makeup alto.',
    boost: 'Boost: guadagno pulito con tono, satura appena.',
    overdrive: 'Overdrive: clipping morbido simmetrico con enfasi sui medi.',
    distortion: 'Distortion: clipping duro, più compressione, armoniche dispari.',
    fuzz: 'Fuzz: saturazione estrema; il bias rende asimmetrico e "sputacchiante" il suono.',
    'bass od': 'Bass OD: sotto il crossover il basso resta pulito, sopra distorce.',
    classic: 'Classico: la versione di riferimento dell\'effetto.',
    tri: 'Tri-chorus: tre voci a 120°, più denso.',
    dimension: 'Dimension: lento e sottile, quasi senza oscillazione di intonazione, molto largo.',
    vibrato: 'Vibrato: solo segnale modulato, niente dry.',
    'through-zero': 'Through-zero: il ritardo passa per lo zero, il "jet" profondo.',
    vibe: 'Vibe: quattro stadi sfalsati e LFO asimmetrico tipo fotocellula.',
    bias: 'Bias: tremolo morbido da valvola.',
    optical: 'Optical: accensione rapida e spegnimento lento, come una fotocellula.',
    harmonic: 'Harmonic: bassi e alti modulati in controfase.',
    open: 'Cabinet aperto: ambiente e larghezza piena.',
    closed: 'Cabinet chiuso: meno ambiente, più stretto e scuro.',
    digital: 'Digitale: ripetizioni pulite.',
    tape: 'Nastro: saturazione, wow e flutter, alti che calano a ogni ripetizione.',
    analog: 'Analogico/BBD: ripetizioni scure e un po\' sporche.',
    multitap: 'Multitap: quattro tap ritmici alternati L/R.',
    reverse: 'Reverse: finestre lunghe quanto il tempo riprodotte al contrario.',
    dual: 'Dual: due linee indipendenti, la destra a tempo × rapporto.',
    room: 'Room: piccola stanza, prime riflessioni marcate.',
    hall: 'Hall: coda lunga e diffusa.',
    plate: 'Plate: densità immediata, brillante, senza prime riflessioni.',
    spring: 'Spring: molla dispersiva, il "boing" degli ampli.',
    ambient: 'Ambient: lunghissimo e modulato, attacco morbido.',
    shimmer: 'Shimmer: ottava sopra nel feedback.',
  };

  const fmt1 = (v) => v.toFixed(1).replace('.', ',');

  /**
   * @param {{client: object, setParam(node: string, p: string, v: number): void, budgetUs(): number,
   *          bpm(): number, toast(text: string): void}} api
   */
  function create(api) {
    const dlg = el('dialog', { class: 'block-editor plate', 'aria-label': 'Editor blocco' });
    document.body.append(dlg);
    let view = null;
    let raf = 0;
    let lastFrame = 0;

    const valueOf = (id) => (view.live.has(id) ? view.live.get(id) : api.client.valueOf(view.nodeId, id));
    const paramOf = (id) => view.d.params.find((q) => q.id === id);
    const p = (id, fallback) => (paramOf(id) ? valueOf(id) : fallback);
    const label = (id, fallback) => {
      const q = paramOf(id);
      return q && q.enumLabels ? q.enumLabels[Math.round(valueOf(id))] : fallback;
    };

    function set(id, v) {
      view.live.set(id, v);
      api.setParam(view.nodeId, id, v);
      refresh();
    }

    function modelRow(d) {
      const mp = d.params.find((q) => q.id === MODEL_PARAM && q.type === 'enum');
      if (!mp) return null;
      const buttons = mp.enumLabels.map((name, i) => el('button', { class: 'mbtn', type: 'button', text: name, 'aria-pressed': 'false', onclick: () => set(MODEL_PARAM, i) }));
      const text = el('span', { class: 'model-text' });
      return {
        root: el('div', { class: 'model-block' }, el('div', { class: 'models', role: 'group', 'aria-label': 'Modello' }, el('span', { class: 'etch lab', text: 'Modello' }), ...buttons), text),
        refresh() {
          const idx = Math.round(valueOf(MODEL_PARAM));
          buttons.forEach((b, i) => { b.classList.toggle('on', i === idx); b.setAttribute('aria-pressed', String(i === idx)); });
          const name = mp.enumLabels[idx] || '';
          text.textContent = MODEL_TEXT[name.toLowerCase()] || mp.description || d.description;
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
      const opts = el('div', { class: 'be-opts' });
      const controls = new Map();
      for (const q of d.params) {
        if (q.id === MODEL_PARAM) continue;
        const c = control(q, (v) => set(q.id, v));
        controls.set(q.id, c);
        if (q.type === 'continuous') {
          if (q.group) c.root.append(el('span', { class: 'grp', text: q.group }));
          knobs.append(c.root);
        } else {
          opts.append(c.root);
        }
      }
      return { knobs, opts, controls };
    }

    // --- A/B ------------------------------------------------------------------
    const snapshot = () => Object.fromEntries(view.d.params.map((q) => [q.id, valueOf(q.id)]));
    function apply(values) { for (const [id, v] of Object.entries(values)) if (valueOf(id) !== v) set(id, v); }
    function toggleAB() {
      const other = view.slot === 'A' ? 'B' : 'A';
      view.slots[view.slot] = snapshot();
      if (view.slots[other]) apply(view.slots[other]);
      view.slot = other;
      view.abBtn.textContent = 'Confronta A/B · ' + other;
      api.toast(`Impostazione ${other}${view.slots[other] ? '' : ' (copia di ' + (other === 'A' ? 'B' : 'A') + ': modificala per confrontare)'}`);
    }
    function resetModel() {
      for (const q of view.d.params) if (q.id !== MODEL_PARAM && q.type !== 'trigger' && valueOf(q.id) !== q.default) set(q.id, q.default);
    }

    function open(node, d) {
      if (!node || !d) return;
      const model = modelRow(d);
      const m = meters();
      const ctl = controlsFor(d);
      const vizHost = el('div', { class: 'lcd be-viz' });
      const sub = el('span', { class: 'mono sub' });
      const foot = el('span', { class: 'mono be-foot' });
      const abBtn = el('button', { class: 'mbtn', type: 'button', text: 'Confronta A/B · A', onclick: toggleAB });
      dlg.replaceChildren(
        el('div', { class: 'brushed be-head' },
          el('div', { class: 'screw' }),
          el('div', { class: 'who' }, el('strong', { class: 'etch', text: d.name }), sub),
          el('div', { class: 'spacer' }),
          el('div', { class: 'screw' })),
        el('div', { class: 'be-body' },
          model ? model.root : el('span', { class: 'model-text', text: d.description }),
          el('div', { class: 'be-row' }, vizHost, m.root),
          ctl.knobs,
          ctl.opts.childElementCount ? ctl.opts : ''),
        el('div', { class: 'be-footer' }, foot, el('div', { class: 'spacer' }),
          abBtn,
          el('button', { class: 'mbtn', type: 'button', text: 'Reset modello', onclick: resetModel }),
          el('button', { class: 'mbtn primary', type: 'button', text: 'Chiudi', onclick: close })));
      view = {
        nodeId: node.id, node, d, model, m, ctl, sub, foot, abBtn, viz: global.HepViz.create(vizHost),
        live: new Map(), history: { gr: [] }, tele: null, slot: 'A', slots: { A: null, B: null }, t0: performance.now(),
      };
      dlg.setAttribute('aria-label', 'Editor ' + d.name);
      refresh();
      if (!dlg.open) dlg.showModal();
      if (!raf) raf = requestAnimationFrame(frame);
    }

    function close() {
      if (dlg.open) dlg.close();
    }
    dlg.addEventListener('close', () => { view = null; cancelAnimationFrame(raf); raf = 0; });
    dlg.addEventListener('click', (e) => { if (e.target === dlg) close(); }); // backdrop

    function refresh() {
      if (!view) return;
      if (view.model) view.model.refresh();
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
      if (view.live.get(msg.param) === msg.value) view.live.delete(msg.param);
      else if (!view.live.has(msg.param)) refresh();
    }

    function onGraph(doc) {
      if (!view) return;
      const node = doc.nodes.find((n) => n.id === view.nodeId);
      if (!node || node.type !== view.d.type) return close();
      view.node = node;
      refresh();
    }

    function onTelemetry(t) {
      if (!view) return;
      const n = Object.hasOwn(t.nodes, view.nodeId) ? t.nodes[view.nodeId] : null;
      view.tele = n;
      if (!n) return;
      view.m.inM.set(n.in);
      view.m.outM.set(n.out);
      const gr = n.meters.gr;
      if (gr !== undefined) {
        view.m.grM.set(gr);
        view.history.gr = view.history.gr.concat([gr]).slice(-HISTORY_POINTS);
      }
      const budget = api.budgetUs();
      const ch = view.node.config && view.node.config.channels;
      const chText = ch === 2 ? (view.d.inputs === 1 && view.d.outputs === 1 ? 'dual mono' : 'stereo') : `${view.d.inputs}→${view.d.outputs} ch`;
      view.sub.textContent = `${view.nodeId} · ${view.d.type} v${view.d.version} · ${chText} · IN ${fmtDb(n.in.peak)} · CPU ${fmt1(n.cpu.meanUs)} µs` +
        (budget > 0 ? ` (${fmt1(n.cpu.maxUs / budget * 100)} % max)` : '');
    }

    function frame(now) {
      raf = 0;
      if (!view) return;
      const dt = lastFrame ? Math.min(0.1, (now - lastFrame) / 1000) : 0;
      lastFrame = now;
      const scene = view.viz.render({
        type: view.d.type, d: view.d, p, label, tele: view.tele, history: view.history, bpm: api.bpm(), t: (now - view.t0) / 1000,
      }, dt);
      const hasGr = view.d.meters.some((mm) => mm.id === 'gr');
      const hasLfo = scene.lfo !== undefined;
      view.m.mid.hidden = !hasGr;
      view.m.lfoCol.hidden = !hasLfo || hasGr;
      if (hasLfo) view.m.lfoFill.style.height = ((scene.lfo + 1) * 50).toFixed(1) + '%';
      const synced = p('sync', 0) >= 0.5;
      view.foot.textContent = paramOf('sync')
        ? (synced ? `Sync al tempo globale · ${label('division', '1/4')} a ${fmt1(api.bpm())} BPM` : `Tempo libero · tempo globale ${fmt1(api.bpm())} BPM`)
        : `Tempo globale ${fmt1(api.bpm())} BPM`;
      raf = requestAnimationFrame(frame);
    }

    return { open, close, onParam, onGraph, onTelemetry, isOpen: () => !!view };
  }

  global.HepBlockEditor = { create };
})(typeof window !== 'undefined' ? window : globalThis);
