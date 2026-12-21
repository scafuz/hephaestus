/*
 * File manager of the library (ADR-0003): IRs filed in the standard tree
 * (cabinets, instruments, reverbs, …) and NAM models. Browse by category and
 * collection, search, import into a category, rename, move, delete; opened
 * from a block's slot it also picks the file for that slot.
 * Plain script: window.HepAssetManager.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const A = global.HepAssets;
  const I18n = global.HepI18n;
  const { t } = I18n;
  const SVG = 'http://www.w3.org/2000/svg';
  const SPARK_W = 72;
  const SPARK_H = 22;
  const CONFIRM_MS = 3000;
  const KINDS = ['ir', 'nam'];

  /** Translated label of a category path: its last segment ("4x12" → "4×12"). */
  function categoryLabel(path) {
    if (path === A.ALL) return t('files.all');
    if (path === A.UNFILED) return t('files.unfiled');
    const seg = path.split('/').pop();
    return I18n.has('files.segments.' + seg) ? t('files.segments.' + seg) : seg;
  }

  /** "Cabinets › Guitar › 4×12" */
  const categoryTrail = (path) => (path ? path.split('/').map((_, i, all) => categoryLabel(all.slice(0, i + 1).join('/'))).join(' › ') : t('files.unfiled'));

  function sparkSvg(asset) {
    const svg = document.createElementNS(SVG, 'svg');
    svg.setAttribute('viewBox', `0 0 ${SPARK_W} ${SPARK_H}`);
    svg.setAttribute('class', 'am-spark');
    svg.setAttribute('aria-hidden', 'true');
    const d = A.sparkline(asset.metadata && asset.metadata.response, SPARK_W, SPARK_H);
    if (d) {
      const p = document.createElementNS(SVG, 'path');
      p.setAttribute('d', d);
      svg.append(p);
    }
    return svg;
  }

  /**
   * @param {{client: object, toast(text: string): void, describeError(e: object): string}} api
   */
  function create(api) {
    const dlg = el('dialog', { class: 'asset-manager plate', 'aria-label': t('files.title') });
    document.body.append(dlg);
    const state = { kind: 'ir', category: A.ALL, query: '', pick: null, busy: false, source: 'library' };

    const search = el('input', { class: 'lcd am-search', type: 'search', placeholder: t('files.search'), autocomplete: 'off',
      oninput: () => { state.query = search.value; renderList(); } });
    const kindButtons = KINDS.map((k) => el('button', { class: 'mbtn', type: 'button', text: t('files.kind.' + k),
      onclick: () => { state.kind = k; state.category = A.ALL; render(); if (state.source === 't3k') t3k.kindChanged(); } }));
    const fileInput = el('input', { type: 'file', multiple: true, hidden: true, onchange: () => {
      const files = [...fileInput.files];
      fileInput.value = '';
      importFiles(files);
    } });
    const importBtn = el('button', { class: 'mbtn primary', type: 'button', text: t('files.import'), onclick: () => fileInput.click() });
    const t3k = global.HepTone3000Panel.create({ client: api.client, toast: api.toast, describeError: api.describeError,
      kind: () => state.kind, onImported: (a) => { if (state.pick && a.kind === state.pick.kind) pick(a); } });
    const sourceBtn = el('button', { class: 'mbtn t3k-tab', type: 'button', text: 'TONE3000', title: t('t3k.tabTitle'),
      onclick: () => setSource(state.source === 't3k' ? 'library' : 't3k') });
    const title = el('strong', { class: 'etch' });
    const tree = el('nav', { class: 'am-tree', 'aria-label': t('files.categories') });
    const list = el('div', { class: 'am-list', role: 'list' });
    const status = el('span', { class: 'am-status mono' });
    dlg.append(
      el('div', { class: 'am-head' }, el('div', { class: 'screw' }), title, el('div', { class: 'models', role: 'group' }, ...kindButtons),
        search, sourceBtn, importBtn, fileInput,
        el('button', { class: 'mbtn', type: 'button', text: t('files.close'), onclick: () => dlg.close() })),
      el('div', { class: 'am-body' }, tree, list), t3k.root,
      el('div', { class: 'am-foot' }, status));
    dlg.addEventListener('close', () => {
      state.pick = null;
      t3k.hide();
      const box = document.getElementById('toast'); // toasts move into open dialogs: bring it back
      if (box && dlg.contains(box)) document.body.append(box);
    });

    function setSource(source) {
      state.source = source;
      render();
      if (source === 't3k') t3k.show();
      else t3k.hide();
    }
    dlg.ondragover = (e) => { e.preventDefault(); dlg.classList.add('drop'); };
    dlg.ondragleave = () => dlg.classList.remove('drop');
    dlg.ondrop = (e) => { e.preventDefault(); dlg.classList.remove('drop'); importFiles([...(e.dataTransfer ? e.dataTransfer.files : [])]); };

    const assets = () => api.client.assets();
    const placeable = () => state.category !== A.ALL && state.category !== A.UNFILED;

    function renderTree() {
      const counts = A.counts(assets(), state.kind);
      const row = (path, depth) => el('button', {
        class: 'am-cat' + (state.category === path ? ' on' : '') + ((counts.get(path) || 0) ? '' : ' zero'), type: 'button',
        style: `padding-left:${10 + depth * 14}px`, 'aria-pressed': String(state.category === path),
        onclick: () => { state.category = path; render(); },
      }, el('span', { text: categoryLabel(path) }), el('span', { class: 'n', text: String(counts.get(path) || 0) }));
      tree.replaceChildren(row(A.ALL, 0), row(A.UNFILED, 0),
        ...A.treeOf(api.client.assetCategories(state.kind)).map((c) => row(c.path, c.depth)));
    }

    function actionsFor(a) {
      const out = [];
      if (state.pick) out.push(el('button', { class: 'mbtn primary', type: 'button', text: t('files.use'), onclick: () => pick(a) }));
      out.push(el('button', { class: 'mbtn', type: 'button', text: t('files.rename'), onclick: (e) => rename(a, e.target.closest('.am-row')) }));
      const cats = api.client.assetCategories(a.kind);
      if (cats.length) {
        const move = el('select', { class: 'am-move', 'aria-label': t('files.move'), title: t('files.move'),
          onchange: () => change(a, { category: move.value }) },
          el('option', { value: '', text: t('files.unfiled') }), ...cats.map((c) => el('option', { value: c, text: categoryTrail(c) })));
        move.value = a.category || '';
        out.push(move);
      }
      const del = el('button', { class: 'mbtn danger', type: 'button', text: t('files.remove'), onclick: () => {
        if (!del.dataset.armed) {
          del.dataset.armed = '1';
          del.textContent = t('files.confirmRemove');
          setTimeout(() => { delete del.dataset.armed; del.textContent = t('files.remove'); }, CONFIRM_MS);
          return;
        }
        remove(a);
      } });
      out.push(del);
      return out;
    }

    function originBits(a) {
      const o = a.origin || {};
      if (!o.creator && !o.source) return [];
      const text = [o.creator ? t('t3k.by', { creator: o.creator }) : '', o.license ? global.HepTone3000.licenseText(o.license) : '', o.source || '']
        .filter(Boolean).join(' · ');
      const safe = typeof o.url === 'string' && o.url.startsWith('https://');
      return [safe ? el('a', { class: 'am-origin', href: o.url, target: '_blank', rel: 'noopener noreferrer', text }) : el('span', { class: 'am-origin', text })];
    }

    function rowOf(a) {
      const info = global.HepAssetPicker.infoText(a);
      const current = state.pick && state.pick.current === a.id;
      return el('div', { class: 'am-row' + (current ? ' current' : ''), role: 'listitem', 'data-id': a.id,
        ondblclick: () => { if (state.pick) pick(a); } },
        a.kind === 'ir' ? sparkSvg(a) : el('span', { class: 'am-spark nam', text: 'NAM' }),
        el('div', { class: 'am-name' }, el('span', { class: 'nm', text: A.shortName(a.name), title: a.name }),
          el('span', { class: 'mono sub', text: state.category === A.ALL || !placeable() ? categoryTrail(a.category) + ' · ' + info : info }),
          ...originBits(a)),
        el('div', { class: 'am-actions' }, ...actionsFor(a)));
    }

    function renderList() {
      const shown = A.filter(assets(), { kind: state.kind, category: state.category, query: state.query });
      const groups = A.byCollection(shown);
      list.replaceChildren(...(shown.length ? groups.flatMap((g) => [
        el('div', { class: 'am-group etch', text: g.collection || t('files.noCollection') + '', 'data-n': String(g.items.length) }),
        ...g.items.map(rowOf),
      ]) : [el('div', { class: 'empty', text: t('files.empty') })]));
      const where = placeable() ? t('files.importInto', { category: categoryTrail(state.category) }) : t('files.importUnfiled');
      status.textContent = t('files.count', { n: shown.length }) + ' · ' + where;
      importBtn.title = where;
    }

    function render() {
      title.textContent = state.pick ? t('files.pickTitle', { slot: state.pick.slotName }) : t('files.title');
      kindButtons.forEach((b, i) => {
        const on = KINDS[i] === state.kind;
        b.classList.toggle('on', on);
        b.setAttribute('aria-pressed', String(on));
        b.disabled = !!state.pick && !on;
      });
      fileInput.accept = state.kind === 'nam' ? '.nam' : '.wav';
      const online = state.source === 't3k';
      dlg.classList.toggle('online', online);
      sourceBtn.classList.toggle('on', online);
      sourceBtn.setAttribute('aria-pressed', String(online));
      renderTree();
      renderList();
    }

    async function change(a, fields) {
      try {
        await api.client.updateAsset(a.id, fields);
      } catch (e) {
        api.toast(t('files.changeRefused') + '\n' + api.describeError(e));
        render();
      }
    }

    function rename(a, row) {
      const box = row && row.querySelector('.nm');
      if (!box) return;
      const input = el('input', { class: 'lcd am-rename', value: A.shortName(a.name), 'aria-label': t('files.rename') });
      const ext = (a.name.match(/\.(wav|nam)$/i) || [''])[0];
      let done = false;
      const finish = (save) => {
        if (done) return;
        done = true;
        const name = input.value.trim();
        if (save && name && name + ext !== a.name) change(a, { name: name + ext });
        else renderList();
      };
      input.onkeydown = (e) => {
        if (e.key === 'Enter') finish(true);
        if (e.key === 'Escape') { e.preventDefault(); finish(false); }
      };
      input.onblur = () => finish(true);
      box.replaceWith(input);
      input.focus();
      input.select();
    }

    async function remove(a) {
      try {
        await api.client.removeAsset(a.id);
        api.toast(t('files.removed', { name: A.shortName(a.name) }));
      } catch (e) {
        api.toast((e.code === 'in_use' ? t('files.inUse', { name: A.shortName(a.name) }) : t('files.changeRefused')) + '\n' + api.describeError(e));
      }
    }

    async function importFiles(files) {
      if (!files.length || state.busy) return;
      state.busy = true;
      importBtn.disabled = true;
      const placement = placeable() ? { category: state.category } : {};
      let added = 0;
      try {
        for (const [i, file] of files.entries()) {
          status.textContent = t('files.importing', { done: i + 1, total: files.length, name: file.name });
          if (A.kindOfFile(file.name) !== state.kind) { api.toast(t('toast.assetWrongKind', { name: file.name, kind: t('assets.kind.' + state.kind) })); continue; }
          if (file.size > A.MAX_BYTES) { api.toast(t('toast.assetTooLarge', { name: file.name, mb: A.MAX_BYTES >> 20 })); continue; }
          try {
            await api.client.importAsset(file.name, A.toBase64(new Uint8Array(await file.arrayBuffer())), placement);
            added++;
          } catch (e) {
            api.toast(t('toast.assetRejected', { name: file.name }) + '\n' + api.describeError(e));
          }
        }
      } finally {
        state.busy = false;
        importBtn.disabled = false;
      }
      api.toast(t('files.imported', { n: added, total: files.length }));
      renderList();
    }

    function pick(a) {
      const p = state.pick;
      dlg.close();
      if (p) p.onPick(a.id);
    }

    return {
      /** Browse the library; with `pick` ({kind, slotName, current, onPick(id)}) a file is chosen for a slot. */
      open(pickRequest) {
        state.pick = pickRequest || null;
        if (pickRequest) { // start from the slot's file: its category, no leftover search
          state.kind = pickRequest.kind;
          state.query = '';
          search.value = '';
          const cur = assets().find((x) => x.id === pickRequest.current);
          state.category = cur && cur.category ? cur.category : A.ALL;
        }
        render();
        if (state.source === 't3k') t3k.show();
        if (!dlg.open) dlg.showModal();
        const current = list.querySelector('.am-row.current');
        if (current) current.scrollIntoView({ block: 'center' });
        search.focus();
      },
      /** The library changed (another client, an import): redraw if visible. */
      refresh() { if (dlg.open) render(); },
      categoryTrail,
    };
  }

  global.HepAssetManager = { create, categoryLabel, categoryTrail };
})(typeof window !== 'undefined' ? window : globalThis);
