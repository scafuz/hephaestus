/*
 * Sidechain panel of the block editor: which block's output level drives one
 * parameter, the input window of that level (0..127) and the output range of
 * the parameter (0..127 of its travel, shown in its own units), and how
 * smoothly it follows (attack / release). A live bar shows the source level as
 * the route follows it, the window and where the parameter is now.
 * Plain script: window.HepSidechainPanel.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const S = global.HepSidechain;
  const I18n = global.HepI18n;
  const { t } = I18n;

  const pctOf = (v) => (Math.min(S.SCALE, Math.max(0, v)) / S.SCALE * 100).toFixed(1) + '%';

  function numberInput(value, label, min = 0, max = S.SCALE) {
    return el('input', { class: 'sc-num lcd mono', type: 'number', min: String(min), max: String(max), step: '1', value: String(value), 'aria-label': label });
  }

  /** Fast / smooth / slow buttons plus the attack and release they set (ms). */
  function responseRow(start, onChange) {
    const fallback = S.RESPONSES[S.DEFAULT_RESPONSE];
    const attack = numberInput(start.attack ?? fallback.attack, t('sidechain.attack'), S.MIN_MS, S.MAX_MS);
    const release = numberInput(start.release ?? fallback.release, t('sidechain.release'), S.MIN_MS, S.MAX_MS);
    const buttons = Object.keys(S.RESPONSES).map((key) => el('button', {
      class: 'mbtn', type: 'button', text: t('sidechain.response.' + key), title: t('sidechain.response.' + key + 'Title'), 'aria-pressed': 'false',
      onclick: () => { attack.value = String(S.RESPONSES[key].attack); release.value = String(S.RESPONSES[key].release); onChange(); },
    }));
    for (const input of [attack, release]) input.addEventListener('input', onChange);
    const times = () => ({ attack: Number(attack.value), release: Number(release.value) });
    return {
      times,
      buttons: el('div', { class: 'opts sc-resp', role: 'group', 'aria-label': t('sidechain.response.label') }, ...buttons),
      attack, release,
      draw() {
        const key = S.responseOf(times());
        Object.keys(S.RESPONSES).forEach((k, i) => { buttons[i].classList.toggle('on', k === key); buttons[i].setAttribute('aria-pressed', String(k === key)); });
      },
    };
  }

  /** The route's follower over `dt` seconds (as the engine, at telemetry rate): what the bar shows. */
  function follow(env, peak, route, dt) {
    const ms = peak > env ? route.attack : route.release;
    return Number.isFinite(ms) && ms > 0 ? env + (1 - Math.exp(-dt * 1000 / ms)) * (peak - env) : peak;
  }

  /**
   * @param {{nodeId: string, param: object, route: (object|null), sources: {id: string, label: string}[],
   *          initial: object, apply(route: object): void, remove(): void, close(): void}} opts
   */
  function create(opts) {
    const { param } = opts;
    const start = opts.route || opts.initial;
    const source = el('select', { class: 'sc-source', 'aria-label': t('sidechain.source') },
      ...opts.sources.map((s) => el('option', { value: s.id, text: s.label })));
    source.value = start.source;
    const inMin = numberInput(start.in[0], t('sidechain.inMin'));
    const inMax = numberInput(start.in[1], t('sidechain.inMax'));
    const outMin = numberInput(start.out[0], t('sidechain.outMin'));
    const outMax = numberInput(start.out[1], t('sidechain.outMax'));
    const outMinText = el('span', { class: 'sc-plain mono' });
    const outMaxText = el('span', { class: 'sc-plain mono' });
    const windowEl = el('div', { class: 'sc-window' });
    const levelEl = el('div', { class: 'sc-level' });
    const now = el('span', { class: 'sc-now mono' });
    const err = el('span', { class: 'sc-err', role: 'alert' });
    const applyBtn = el('button', { class: 'mbtn primary', type: 'button', text: t('sidechain.apply'), onclick: () => apply() });
    const removeBtn = opts.route ? el('button', { class: 'mbtn', type: 'button', text: t('sidechain.remove'), onclick: () => opts.remove() }) : '';

    const response = responseRow(start, () => draw());
    const route = () => Object.assign({ source: source.value, in: [Number(inMin.value), Number(inMax.value)], out: [Number(outMin.value), Number(outMax.value)] },
      response.times());
    const plain = (scaled) => global.Hep.param.format(param, S.toParam(param, scaled));
    let level = 0;   // 0..127 as the route follows the source
    let env = 0;     // linear, between telemetry frames
    let lastT = null;

    function draw() {
      const r = route();
      outMinText.textContent = Number.isFinite(r.out[0]) ? '= ' + plain(r.out[0]) : '';
      outMaxText.textContent = Number.isFinite(r.out[1]) ? '= ' + plain(r.out[1]) : '';
      windowEl.style.left = pctOf(r.in[0]);
      windowEl.style.width = `calc(${pctOf(r.in[1])} - ${pctOf(r.in[0])})`;
      levelEl.style.width = pctOf(level);
      response.draw();
      const problem = S.check(r);
      err.textContent = problem ? t(problem) : '';
      applyBtn.disabled = !!problem;
      now.textContent = problem ? '' : t('sidechain.now', { level: I18n.num(level, 0), value: plain(S.output(r, level)) });
    }

    function apply() {
      const r = route();
      if (S.check(r)) return draw();
      opts.apply(r);
    }

    for (const input of [inMin, inMax, outMin, outMax]) input.addEventListener('input', draw);
    source.addEventListener('change', draw);

    const field = (label, ...children) => el('label', { class: 'sc-field' }, el('span', { class: 'etch lab', text: label }), ...children);
    const root = el('section', { class: 'sc-panel lcd', 'aria-label': t('sidechain.title', { param: param.name }) },
      el('div', { class: 'sc-head' },
        el('strong', { class: 'etch', text: t('sidechain.title', { param: param.name }) }),
        el('span', { class: 'sub', text: t('sidechain.hint') })),
      el('div', { class: 'sc-grid' },
        field(t('sidechain.source'), source),
        el('div', { class: 'sc-meter', title: t('sidechain.meterTitle') }, windowEl, levelEl),
        field(t('sidechain.in'), inMin, el('span', { class: 'dim', text: '…' }), inMax),
        field(t('sidechain.out'), outMin, outMinText, el('span', { class: 'dim', text: '…' }), outMax, outMaxText),
        field(t('sidechain.response.label'), response.buttons),
        field(t('sidechain.times'), response.attack, el('span', { class: 'dim', text: t('sidechain.attackShort') }),
          response.release, el('span', { class: 'dim', text: t('sidechain.releaseShort') }))),
      el('div', { class: 'sc-foot' }, now, err, el('div', { class: 'spacer' }),
        removeBtn,
        el('button', { class: 'mbtn', type: 'button', text: t('sidechain.cancel'), onclick: () => opts.close() }),
        applyBtn));
    draw();

    return {
      root,
      paramId: param.id,
      /** Telemetry of the chosen source: its output peak in dBFS, followed with the route's times. */
      update(tele) {
        const n = tele && Object.hasOwn(tele.nodes, source.value) ? tele.nodes[source.value] : null;
        const peak = n ? Math.pow(10, n.out.peak / 20) : 0;
        const dt = lastT === null || !tele ? 0 : Math.max(0, (tele.t - lastT) / 1000);
        lastT = tele ? tele.t : null;
        env = dt > 0 ? follow(env, peak, route(), dt) : peak;
        level = S.levelOfDb(env > 0 ? 20 * Math.log10(env) : -120);
        draw();
      },
    };
  }

  global.HepSidechainPanel = { create };
})(typeof window !== 'undefined' ? window : globalThis);
