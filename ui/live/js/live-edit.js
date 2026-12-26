/*
 * Editing pieces shared by the LIVE console views: the rename dialog (name and
 * colour of a channel, subgroup, FX bus or output), an effect selector and a
 * panel with every setting of a node (inserts, FX engines).
 * Plain script: window.HepLiveEdit.
 */
(function (global) {
  'use strict';

  const L = global.HepLiveModel;
  const S = global.HepLiveShow;
  const { el, control } = global.HepWidgets;

  // The item of the show a strip or card stands for: FX returns are named as their FX bus.
  const showItem = (id) => (/^fxr\d+$/.test(id) ? 'fx' + id.slice(3) : id);
  const hasColor = (id) => /^(ch|sub)\d+$/.test(id);

  /** <select> of effect types; '' = none when `none` is given. */
  function typeSelect(types, value, label, typeName, onChange, none) {
    const options = [...(none ? [['', none]] : []), ...types.map((type) => [type, typeName(type)])];
    const s = el('select', { class: 'lcd type-select', 'aria-label': label, onchange: () => onChange(s.value) },
      ...options.map(([v, text]) => el('option', { value: v, text })));
    s.value = value || '';
    return s;
  }

  /** Every setting of a node (no triggers), grouped as the descriptor groups them. */
  function paramPanel(nodeId, d, ctx) {
    const widgets = new Map();
    const kids = [];
    let group = null;
    for (const p of d.params.filter((x) => x.type !== 'trigger')) {
      if (p.group && p.group !== group) kids.push(el('span', { class: 'etch grp', text: p.group }));
      group = p.group || group;
      const w = control(p, (v) => ctx.setParam(nodeId, p.id, v));
      widgets.set(p.id, w);
      kids.push(w.root);
    }
    const root = el('div', { class: 'sel-controls' }, ...kids);
    const refresh = () => { for (const [pid, w] of widgets) if (!w.isActive()) w.refresh(ctx.client.valueOf(nodeId, pid)); };
    refresh();
    return { root, refresh };
  }

  /** The rename dialog; open(id) for ch*, sub*, fx* / fxr* and out*. */
  function renameDialog(ctx) {
    const { t } = ctx;
    const input = el('input', { class: 'lcd save-name', maxlength: String(S.MAX_NAME), autocomplete: 'off', id: 'rename-name' });
    const swatches = el('div', { class: 'swatches', role: 'radiogroup', 'aria-label': t('live.color') });
    const label = el('label', { class: 'etch section-title', for: 'rename-name' });
    const form = el('form', { method: 'dialog' }, label, input, swatches,
      el('div', { class: 'save-buttons' },
        el('button', { class: 'mbtn', type: 'button', text: t('live.cancel'), onclick: () => dlg.close() }),
        el('button', { class: 'mbtn go', type: 'submit', text: t('live.apply') })));
    const dlg = el('dialog', { class: 'plate save-dialog' }, form);
    document.body.append(dlg);
    let target = null;
    let color = null;

    function paint() {
      for (const b of swatches.children) b.setAttribute('aria-checked', String(b.dataset.color === color));
    }

    function open(id, current, placeholder) {
      target = showItem(id);
      label.textContent = t('live.renameAsk', { name: placeholder });
      input.value = current.name || '';
      input.placeholder = placeholder;
      color = current.color || null;
      swatches.hidden = !hasColor(target);
      swatches.replaceChildren(...L.COLORS.map((c) => el('button', {
        type: 'button', role: 'radio', class: 'swatch', style: `background:${c}`, 'data-color': c, 'aria-label': c,
        onclick: () => { color = c; paint(); },
      })));
      paint();
      dlg.showModal();
      input.focus();
    }

    form.onsubmit = (e) => {
      e.preventDefault();
      dlg.close();
      const change = { name: input.value };
      if (hasColor(target) && color) change.color = color;
      ctx.changeShow((show) => S.rename(show, target, change));
    };
    return { open };
  }

  /** The show entry of an id: { name, color } as stored (null name = default). */
  function itemOf(show, id) {
    const m = /^(ch|sub|fx|out)(\d+)$/.exec(showItem(id));
    if (!m) return null;
    const list = { ch: 'channels', sub: 'subs', fx: 'fx', out: 'outputs' }[m[1]];
    return show[list][Number(m[2]) - 1] || null;
  }

  global.HepLiveEdit = { typeSelect, paramPanel, renameDialog, itemOf, showItem };
})(typeof window !== 'undefined' ? window : globalThis);
