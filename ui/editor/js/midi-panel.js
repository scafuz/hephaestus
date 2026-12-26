/*
 * MIDI panel: input ports (listen, channel), what was last received, MIDI
 * learn for a block's bypass or parameters and for tap tempo, program
 * changes that recall rigs of the engine's library or snapshots of a LIVE
 * show (with learn for GO and back), and the list of
 * mappings with their mode, range and pickup. Every change is sent whole
 * (midi.settings); the engine saves it and tells every client.
 * Plain script: window.HepMidiPanel.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const M = global.HepMidiModel;
  const I18n = global.HepI18n;
  const { t } = I18n;
  const CHANNELS = [...Array(17).keys()]; // 0 = any

  /**
   * @param {{client: object, graph(): object|null, catalog(): Map, toast(text: string): void,
   *          describeError(e: object): string}} api
   */
  function create(api) {
    const { client } = api;
    const dlg = el('dialog', { class: 'asset-manager midi-panel plate', 'aria-label': t('midi.title') });
    document.body.append(dlg);
    const pick = { node: '', target: M.BYPASS, mode: 'toggle' };
    const pc = { number: 1, channel: 0, target: '' }; // target: 'rig:<name>' or 'snap:<1-based>'
    const snapshotsOf = () => {
      const ui = api.graph() && api.graph().ui;
      return ui && ui.kind === 'live' && Array.isArray(ui.snapshots) ? ui.snapshots : null;
    };

    const option = (value, text, selected) => el('option', { value: String(value), text, selected: selected || undefined });
    const channelOptions = (current) => CHANNELS.map((c) => option(c, c ? String(c) : t('midi.anyChannel'), c === current));
    const section = (title, ...children) => el('section', { class: 'mp-section' }, el('span', { class: 'etch', text: title }), ...children);

    const activity = el('div', { class: 'lcd mp-activity mono', text: t('midi.nothingYet') });
    const learnBar = el('div', { class: 'mp-learn', hidden: true });
    const ports = el('div', { class: 'mp-ports' });
    const learnRow = el('div', { class: 'mp-row' });
    const pcRow = el('div', { class: 'mp-row' });
    const mappings = el('div', { class: 'mp-mappings', role: 'list' });

    dlg.append(
      el('div', { class: 'am-head' }, el('div', { class: 'screw' }), el('strong', { class: 'etch', text: t('midi.title') }),
        el('div', { class: 'spacer' }),
        el('button', { class: 'mbtn', type: 'button', text: t('files.close'), onclick: () => dlg.close() })),
      el('div', { class: 'ap-body' }, activity, learnBar,
        section(t('midi.ports'), ports),
        section(t('midi.learnTitle'), learnRow),
        section(t('midi.programTitle'), pcRow),
        section(t('midi.mappings'), mappings)));

    const send = (settings) => client.setMidiSettings(settings).catch((e) => api.toast(t('midi.failed', { message: api.describeError(e) })));
    const state = () => client.midi() || { ports: [], mappings: [], learning: null };
    const nodeName = (id) => {
      const n = api.graph() && api.graph().nodes.find((x) => x.id === id);
      const d = n && api.catalog().get(n.type);
      return d ? `${id} (${d.name})` : id;
    };
    const paramName = (node, param) => {
      const n = api.graph() && api.graph().nodes.find((x) => x.id === node);
      const d = n && api.catalog().get(n.type);
      const p = d && d.params.find((x) => x.id === param);
      return p ? p.name : param;
    };
    function targetText(m) {
      if (m.action === 'bypass') return t('midi.target.bypass', { block: nodeName(m.node) });
      if (m.action === 'rig') return t('midi.target.rig', { rig: m.rig });
      if (m.action === 'tap') return t('midi.target.tap');
      if (m.action === 'snapshot') return t('midi.target.snapshot', { n: m.snapshot });
      if (m.action === 'snapshot.next') return t('midi.target.snapshotNext');
      if (m.action === 'snapshot.prev') return t('midi.target.snapshotPrev');
      return t('midi.target.param', { block: nodeName(m.node), param: paramName(m.node, m.param) });
    }

    function renderPorts() {
      const list = state().ports;
      ports.replaceChildren(...(list.length ? list.map((p) => el('div', { class: 'mp-port' + (p.connected ? ' on' : '') },
        el('span', { class: 'led', title: p.connected ? t('midi.connected') : t('midi.disconnected') }),
        el('span', { class: 'mp-port-name', text: p.port }),
        el('label', { class: 'mp-check' }, el('input', { type: 'checkbox', checked: p.enabled || undefined,
          onchange: (e) => send(M.withPort(state(), p.port, { enabled: e.target.checked })) }), t('midi.listen')),
        el('select', { class: 'lcd ap-select', 'aria-label': t('midi.channel'),
          onchange: (e) => send(M.withPort(state(), p.port, { channel: Number(e.target.value) })) }, ...channelOptions(p.channel))))
        : [el('p', { class: 'ap-hint', text: t('midi.noPorts') })]));
    }

    function renderLearn() {
      const g = api.graph();
      const nodes = g ? g.nodes.filter((n) => api.catalog().get(n.type)) : [];
      if (!nodes.some((n) => n.id === pick.node)) pick.node = nodes.length ? nodes[0].id : '';
      const node = nodes.find((n) => n.id === pick.node);
      const targets = node ? M.targetsFor(api.catalog().get(node.type)) : [];
      if (!targets.some((x) => x.id === pick.target)) pick.target = M.BYPASS;
      const nodeSel = el('select', { class: 'lcd ap-select', 'aria-label': t('midi.block'),
        onchange: (e) => { pick.node = e.target.value; renderLearn(); } }, ...nodes.map((n) => option(n.id, nodeName(n.id), n.id === pick.node)));
      const targetSel = el('select', { class: 'lcd ap-select', 'aria-label': t('midi.control'),
        onchange: (e) => { pick.target = e.target.value; pick.mode = pick.target === M.BYPASS ? 'toggle' : 'absolute'; renderLearn(); } },
      ...targets.map((x) => option(x.id, x.id === M.BYPASS ? t('midi.bypass') : x.name, x.id === pick.target)));
      const modeSel = el('select', { class: 'lcd ap-select', 'aria-label': t('midi.mode'), onchange: (e) => { pick.mode = e.target.value; } },
        option('absolute', t('midi.modes.absolute'), pick.mode === 'absolute'), option('toggle', t('midi.modes.toggle'), pick.mode === 'toggle'));
      learnRow.replaceChildren(nodeSel, targetSel, modeSel,
        el('button', { class: 'mbtn primary', type: 'button', text: t('midi.learn'), disabled: !node || undefined,
          onclick: () => learn(M.mappingFor(pick.node, pick.target, pick.mode)) }),
        el('button', { class: 'mbtn', type: 'button', text: t('midi.learnTap'), onclick: () => learn({ action: 'tap' }) }),
        ...(snapshotsOf() ? [
          el('button', { class: 'mbtn', type: 'button', text: t('midi.learnNext'), onclick: () => learn({ action: 'snapshot.next' }) }),
          el('button', { class: 'mbtn', type: 'button', text: t('midi.learnPrev'), onclick: () => learn({ action: 'snapshot.prev' }) }),
        ] : []));
    }

    function renderProgram() {
      const rigs = client.rigs();
      const snaps = snapshotsOf() || [];
      const targets = [...snaps.map((s, i) => ['snap:' + (i + 1), t('midi.snapshotOption', { n: i + 1, name: s.name || '' })]),
        ...rigs.map((r) => ['rig:' + r, r])];
      if (!targets.some(([v]) => v === pc.target)) pc.target = targets.length ? targets[0][0] : '';
      const number = el('input', { class: 'lcd mp-number', type: 'number', min: '1', max: '128', value: String(pc.number),
        'aria-label': t('midi.program'), onchange: (e) => { pc.number = Math.min(128, Math.max(1, Math.round(Number(e.target.value)) || 1)); } });
      const channel = el('select', { class: 'lcd ap-select', 'aria-label': t('midi.channel'),
        onchange: (e) => { pc.channel = Number(e.target.value); } }, ...channelOptions(pc.channel));
      const rig = el('select', { class: 'lcd ap-select', 'aria-label': t('midi.rig'), onchange: (e) => { pc.target = e.target.value; } },
        ...targets.map(([v, text]) => option(v, text, v === pc.target)));
      const add = el('button', { class: 'mbtn', type: 'button', text: t('midi.add'), disabled: !pc.target || undefined, onclick: () => {
        const [kind, what] = [pc.target.slice(0, pc.target.indexOf(':')), pc.target.slice(pc.target.indexOf(':') + 1)];
        const m = kind === 'snap' ? { message: 'pc', number: M.pcByte(pc.number), action: 'snapshot', snapshot: Number(what) }
          : { message: 'pc', number: M.pcByte(pc.number), action: 'rig', rig: what };
        if (pc.channel) m.channel = pc.channel;
        send(M.withAdded(state(), m));
      } });
      pcRow.replaceChildren(el('span', { class: 'mp-label', text: t('midi.program') }), number, channel, rig, add,
        ...(targets.length ? [] : [el('p', { class: 'ap-hint', text: t('midi.noRigs') })]));
    }

    function rangeInputs(m, i) {
      const [lo, hi] = M.rangeOf(m);
      const pct = (v) => String(Math.round((v / 127) * 100));
      const input = (value, label, which) => el('input', { class: 'lcd mp-number', type: 'number', min: '0', max: '100', value: pct(value),
        'aria-label': label, title: label, onchange: (e) => {
          const v = Math.min(127, Math.max(0, (Number(e.target.value) / 100) * 127));
          send(M.withMapping(state(), i, { range: which === 0 ? [v, hi] : [lo, v] }));
        } });
      return el('span', { class: 'mp-range' }, input(lo, t('midi.rangeLo'), 0), '–', input(hi, t('midi.rangeHi'), 1), '%');
    }

    function mappingRow(m, i) {
      const switchable = m.action === 'param' || m.action === 'bypass';
      return el('div', { class: 'mp-mapping', role: 'listitem' },
        el('span', { class: 'mp-source mono', text: M.sourceText(m, t) }),
        el('span', { class: 'mp-target', text: targetText(m) }),
        switchable ? el('select', { class: 'lcd ap-select', 'aria-label': t('midi.mode'),
          onchange: (e) => send(M.withMapping(state(), i, { mode: e.target.value })) },
        option('absolute', t('midi.modes.absolute'), m.mode !== 'toggle'), option('toggle', t('midi.modes.toggle'), m.mode === 'toggle')) : el('span'),
        M.hasRange(m) ? rangeInputs(m, i) : el('span'),
        m.action === 'param' && m.mode !== 'toggle' ? el('label', { class: 'mp-check', title: t('midi.pickupTitle') },
          el('input', { type: 'checkbox', checked: m.pickup || undefined, onchange: (e) => send(M.withMapping(state(), i, { pickup: e.target.checked })) }),
          t('midi.pickup')) : el('span'),
        el('button', { class: 'mbtn danger', type: 'button', text: '×', title: t('midi.remove'), 'aria-label': t('midi.remove'),
          onclick: () => send(M.withoutMapping(state(), i)) }));
    }

    function renderMappings() {
      const list = state().mappings;
      mappings.replaceChildren(...(list.length ? list.map(mappingRow) : [el('p', { class: 'ap-hint', text: t('midi.noMappings') })]));
    }

    function renderLearning() {
      const l = state().learning;
      learnBar.hidden = !l;
      if (!l) return;
      learnBar.replaceChildren(el('span', { text: t('midi.learning', { target: targetText(l) }) }),
        el('button', { class: 'mbtn', type: 'button', text: t('midi.cancel'), onclick: () => client.cancelMidiLearn().catch(() => {}) }));
    }

    async function learn(mapping) {
      try {
        await client.midiLearn(mapping);
      } catch (e) {
        api.toast(t('midi.failed', { message: api.describeError(e) }));
      }
    }

    function render() {
      if (!dlg.open) return;
      renderPorts();
      renderLearning();
      renderLearn();
      renderProgram();
      renderMappings();
    }

    return {
      /** nodeId (optional): preselect that block for learning. */
      open(nodeId) {
        if (nodeId) { pick.node = nodeId; pick.target = M.BYPASS; pick.mode = 'toggle'; }
        dlg.showModal();
        render();
      },
      /** midi, rigs or graph changed. */
      refresh: render,
      onActivity(a) { activity.textContent = M.activityText(a, t); },
    };
  }

  global.HepMidiPanel = { create };
})(typeof window !== 'undefined' ? window : globalThis);
