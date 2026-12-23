/*
 * Sidechain panel of the block editor: which block's output level drives one
 * parameter, the input window of that level (0..127) and the output range of
 * the parameter (0..127 of its travel, shown in its own units). A live bar
 * shows the source level, the window and where the parameter is now.
 * Plain script: window.HepSidechainPanel.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const S = global.HepSidechain;
  const I18n = global.HepI18n;
  const { t } = I18n;

  const pctOf = (v) => (Math.min(S.SCALE, Math.max(0, v)) / S.SCALE * 100).toFixed(1) + '%';

  function numberInput(value, label) {
    return el('input', { class: 'sc-num lcd mono', type: 'number', min: '0', max: String(S.SCALE), step: '1', value: String(value), 'aria-label': label });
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

    const route = () => ({ source: source.value, in: [Number(inMin.value), Number(inMax.value)], out: [Number(outMin.value), Number(outMax.value)] });
    const plain = (scaled) => global.Hep.param.format(param, S.toParam(param, scaled));
    let level = 0;

    function draw() {
      const r = route();
      outMinText.textContent = Number.isFinite(r.out[0]) ? '= ' + plain(r.out[0]) : '';
      outMaxText.textContent = Number.isFinite(r.out[1]) ? '= ' + plain(r.out[1]) : '';
      windowEl.style.left = pctOf(r.in[0]);
      windowEl.style.width = `calc(${pctOf(r.in[1])} - ${pctOf(r.in[0])})`;
      levelEl.style.width = pctOf(level);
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
        field(t('sidechain.out'), outMin, outMinText, el('span', { class: 'dim', text: '…' }), outMax, outMaxText)),
      el('div', { class: 'sc-foot' }, now, err, el('div', { class: 'spacer' }),
        removeBtn,
        el('button', { class: 'mbtn', type: 'button', text: t('sidechain.cancel'), onclick: () => opts.close() }),
        applyBtn));
    draw();

    return {
      root,
      paramId: param.id,
      /** Telemetry of the chosen source: its output peak in dBFS. */
      update(tele) {
        const n = tele && Object.hasOwn(tele.nodes, source.value) ? tele.nodes[source.value] : null;
        level = n ? S.levelOfDb(n.out.peak) : 0;
        draw();
      },
    };
  }

  global.HepSidechainPanel = { create };
})(typeof window !== 'undefined' ? window : globalThis);
