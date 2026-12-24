/*
 * Audio panel: output device, input device (another one = the engine pairs
 * them), sample rate and buffer, changed while the engine runs (device.select).
 * The graph keeps playing: the engine recompiles it for the new stream.
 * Plain script: window.HepAudioPanel.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const A = global.HepAudioModel;
  const I18n = global.HepI18n;
  const { t } = I18n;

  const khz = (rate) => I18n.num(rate / 1000, rate % 1000 === 0 ? 0 : rate % 100 === 0 ? 1 : 2);

  /**
   * @param {{client: object, toast(text: string): void, describeError(e: object): string}} api
   */
  function create(api) {
    const { client } = api;
    const dlg = el('dialog', { class: 'asset-manager audio-panel plate', 'aria-label': t('audio.title') });
    document.body.append(dlg);
    let list = null;
    let choice = null;
    let busy = false;

    const field = (label, control) => el('label', { class: 'ap-field' }, el('span', { class: 'etch', text: label }), control);
    const select = (onchange) => el('select', { class: 'lcd ap-select', onchange });
    const outSel = select(() => { choice = A.withOutput(list, choice, outSel.value); render(); });
    const inSel = select(() => { choice = A.withInput(list, choice, inSel.value); render(); });
    const rateSel = select(() => { choice = Object.assign({}, choice, { rate: rateSel.value ? Number(rateSel.value) : null }); render(); });
    const bufSel = select(() => { choice = Object.assign({}, choice, { buffer: Number(bufSel.value) }); render(); });
    const fileText = el('div', { class: 'lcd ap-file' });
    const hint = el('p', { class: 'ap-hint' });
    const running = el('p', { class: 'ap-running mono' });
    const notes = el('ul', { class: 'ap-notes' });
    const applyBtn = el('button', { class: 'mbtn primary', type: 'button', text: t('audio.apply'), onclick: apply });
    const inField = field(t('audio.input'), inSel);
    const fileField = field(t('audio.input'), fileText);

    dlg.append(
      el('div', { class: 'am-head' }, el('div', { class: 'screw' }), el('strong', { class: 'etch', text: t('audio.title') }),
        el('div', { class: 'spacer' }),
        el('button', { class: 'mbtn', type: 'button', text: t('audio.refresh'), onclick: () => refresh() }),
        el('button', { class: 'mbtn', type: 'button', text: t('files.close'), onclick: () => dlg.close() })),
      el('div', { class: 'ap-body' },
        el('div', { class: 'ap-grid' }, field(t('audio.output'), outSel), inField, fileField,
          field(t('audio.rate'), rateSel), field(t('audio.buffer'), bufSel)),
        hint, el('div', { class: 'ap-actions' }, running, applyBtn),
        el('div', { class: 'ap-notes-box' }, el('span', { class: 'etch', text: t('audio.notes') }), notes)));

    // The driver (ASIO, WASAPI) is a product name, shown as the engine reports it.
    const deviceLabel = (d) => (d.uid === A.SIM ? t('audio.simulation')
      : [d.name, A.showDrivers(list) && d.driverName, t('audio.channels', { inputs: d.inputs, outputs: d.outputs })]
        .filter(Boolean).join(' · '));
    const option = (value, text, selected) => el('option', { value, text, selected: selected || undefined });

    function fill(sel, options) { sel.replaceChildren(...options); }

    function renderDevices() {
      const devs = (kind) => (kind === 'in' ? A.inputsFor(list, choice.output) : A.outputs(list));
      fill(outSel, devs('out').map((d) => option(d.uid, deviceLabel(d), d.uid === choice.output)));
      const chosen = devs('in').some((d) => d.uid === choice.input);
      fill(inSel, [...(chosen ? [] : [option('', t('audio.choose'), true)]),
        ...devs('in').map((d) => option(d.uid, deviceLabel(d), d.uid === choice.input))]);
      const file = Boolean(list.inputsFromFile);
      inField.hidden = file;
      fileField.hidden = !file;
      fileText.textContent = file ? t('audio.fromFile', { name: list.inputsFromFile.split('/').pop() }) : '';
    }

    function renderStream() {
      const rates = A.rates(list, choice);
      fill(rateSel, [option('', t('audio.auto'), choice.rate === null),
        ...rates.map((r) => option(String(r), khz(r) + ' kHz', r === choice.rate))]);
      const rate = choice.rate || (rates.includes(48000) ? 48000 : rates[0]) || 48000;
      fill(bufSel, A.buffers(list, choice).map((n) => option(String(n),
        t('audio.frames', { frames: n, ms: I18n.num(A.bufferMs(n, rate), 2) }), n === choice.buffer)));
      const paired = !list.inputsFromFile && choice.input && choice.input !== choice.output && choice.output !== A.SIM;
      hint.textContent = choice.input && !rates.length ? t('audio.noRate') : paired ? t('audio.paired') : '';
      hint.classList.toggle('bad', Boolean(choice.input) && !rates.length);
    }

    function renderStatus() {
      const h = client.state.hello;
      running.textContent = h ? t('audio.running', {
        device: h.mode === 'sim' ? t('audio.simulation') : h.device, rate: khz(h.sampleRate), frames: h.bufferFrames }) : '';
      const setup = client.state.setup;
      notes.replaceChildren(...((setup && setup.notes) || []).map((n) => el('li', { text: n.message })));
      applyBtn.disabled = busy || !A.usable(list, choice);
      applyBtn.textContent = busy ? t('audio.applying') : t('audio.apply');
    }

    function render() {
      if (!list || !choice) return;
      renderDevices();
      renderStream();
      renderStatus();
    }

    async function refresh(keepChoice) {
      try {
        list = await client.listDevices();
        const hello = client.state.hello || { sampleRate: null, bufferFrames: 64 };
        choice = keepChoice && choice ? A.withOutput(list, choice, choice.output) : A.initial(list, hello);
        render();
      } catch (e) {
        api.toast(t('audio.listFailed', { message: api.describeError(e) }));
      }
    }

    async function apply() {
      if (busy || !A.usable(list, choice)) return;
      busy = true;
      renderStatus();
      try {
        await client.selectDevice(A.request(choice));
        const h = client.state.hello;
        api.toast(t('audio.applied', { device: h.mode === 'sim' ? t('audio.simulation') : h.device,
          rate: khz(h.sampleRate), frames: h.bufferFrames }));
      } catch (e) {
        api.toast(t('audio.failed', { message: api.describeError(e) }));
      } finally {
        busy = false;
        await refresh(false);
      }
    }

    return {
      open() { dlg.showModal(); refresh(false); },
      /** The stream changed (hello/setup): keep the status line and notes current. */
      onStream() { if (dlg.open && list) renderStatus(); },
    };
  }

  global.HepAudioPanel = { create };
})(window);
