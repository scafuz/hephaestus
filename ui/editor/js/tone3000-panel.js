/*
 * TONE3000 tab of the file manager: set the publishable key, sign in with a
 * device code, search tones, open one, download the models you choose (one,
 * or several ticked across tones, fetched one after the other) into
 * the library (filed by gear, with creator and license kept). Each result
 * shows image, title, gear, format and creator, with "Powered by TONE3000"
 * and a link to the full catalog, as the API terms ask.
 * Plain script: window.HepTone3000Panel.
 */
(function (global) {
  'use strict';

  const { el } = global.HepWidgets;
  const A = global.HepAssets;
  const T = global.HepTone3000;
  const { t } = global.HepI18n;
  const GEARS = { nam: ['amp', 'amp-cab', 'pedal', 'outboard'], ir: ['cab', 'space', 'outboard'] };
  const SETTINGS_URL = T.SITE + '/settings';

  /**
   * @param {{client: object, toast(text: string): void, describeError(e: object): string,
   *          kind(): string, onImported(asset: object): void, picking(): boolean}} api
   */
  function create(api) {
    const t3k = T.create({ fetch: global.fetch.bind(global), storage: global.localStorage });
    const root = el('div', { class: 't3k' });
    const state = { query: '', gear: '', page: 1, results: null, tone: null, models: null, busy: false, login: null, queue: [], batch: null };
    let loginTimer = 0;

    // Data from the API: images over https only, links to TONE3000 only.
    const imageOf = (tone) => (tone.images || []).find((u) => typeof u === 'string' && u.startsWith('https://')) || '';
    const gearText = (g) => (global.HepI18n.has('t3k.gear.' + g) ? t('t3k.gear.' + g) : String(g || '—'));
    const errorText = (e) => (e && e.code && global.HepI18n.has('t3k.errors.' + e.code) ? t('t3k.errors.' + e.code) : api.describeError(e));
    const ext = (href, text) => el('a', { href, text, target: '_blank', rel: 'noopener noreferrer' });
    const footer = () => el('div', { class: 't3k-foot' },
      el('span', { class: 'etch', text: t('t3k.poweredBy') }), ext(T.SITE, t('t3k.catalog')),
      t3k.isLinked() ? el('button', { class: 'mbtn', type: 'button', text: t('t3k.logout'), onclick: () => { t3k.logout(); render(); } }) : null);

    function keyView() {
      const input = el('input', { class: 'lcd', value: t3k.clientId(), placeholder: 'pk_…', 'aria-label': t('t3k.keyLabel'), autocomplete: 'off' });
      return el('div', { class: 't3k-card' },
        el('strong', { text: t('t3k.keyTitle') }),
        el('p', { text: t('t3k.keyHelp') }), ext(SETTINGS_URL, t('t3k.keyLink')),
        el('div', { class: 't3k-row' }, input,
          el('button', { class: 'mbtn primary', type: 'button', text: t('t3k.save'), onclick: () => { t3k.setClientId(input.value); render(); } })));
    }

    function stopLogin() {
      clearTimeout(loginTimer);
      state.login = null;
    }

    async function startLogin() {
      try {
        const device = await t3k.startLogin();
        state.login = { device, deadline: Date.now() + device.expiresIn * 1000, interval: device.interval };
        render();
        global.open(device.verificationUriComplete || device.verificationUri, '_blank', 'noopener');
        schedulePoll();
      } catch (e) {
        api.toast(t('t3k.loginFailed') + '\n' + errorText(e));
      }
    }

    function schedulePoll() {
      const l = state.login;
      if (!l) return;
      loginTimer = setTimeout(async () => {
        if (state.login !== l) return;
        if (Date.now() > l.deadline) { stopLogin(); render(); return; }
        try {
          const r = await t3k.pollLogin(l.device);
          if (r === 'linked') { stopLogin(); api.toast(t('t3k.linked')); runSearch(1); return; }
          if (r === 'slow_down') l.interval += 5;
          schedulePoll();
        } catch (e) {
          stopLogin();
          api.toast(t('t3k.loginFailed') + '\n' + errorText(e));
          render();
        }
      }, l.interval * 1000);
    }

    function loginView() {
      const l = state.login;
      if (!l) {
        return el('div', { class: 't3k-card' }, el('strong', { text: t('t3k.loginTitle') }), el('p', { text: t('t3k.loginHelp') }),
          el('div', { class: 't3k-row' },
            el('button', { class: 'mbtn primary', type: 'button', text: t('t3k.login'), onclick: startLogin }),
            el('button', { class: 'mbtn', type: 'button', text: t('t3k.changeKey'), onclick: () => { t3k.setClientId(''); render(); } })));
      }
      return el('div', { class: 't3k-card' }, el('strong', { text: t('t3k.codeTitle') }),
        el('div', { class: 't3k-code lcd', text: l.device.userCode }),
        el('p', {}, t('t3k.codeHelp') + ' ', ext(l.device.verificationUriComplete || l.device.verificationUri, l.device.verificationUri)),
        el('button', { class: 'mbtn', type: 'button', text: t('t3k.cancel'), onclick: () => { stopLogin(); render(); } }));
    }

    async function runSearch(page) {
      if (state.busy) return;
      state.busy = true;
      state.page = page;
      render();
      try {
        const kind = api.kind();
        const res = await t3k.search({ query: state.query, format: kind, gears: state.gear ? [state.gear] : [], page });
        const prev = page > 1 && state.results ? state.results.data : [];
        state.results = Object.assign({}, res, { kind, data: prev.concat(res.data || []) });
      } catch (e) {
        api.toast(t('t3k.searchFailed') + '\n' + errorText(e));
      } finally {
        state.busy = false;
        render();
      }
    }

    function toneCard(tone) {
      const img = imageOf(tone);
      return el('button', { class: 't3k-tone', type: 'button', onclick: () => openTone(tone) },
        img ? el('img', { src: img, alt: '', loading: 'lazy', referrerpolicy: 'no-referrer' }) : el('div', { class: 't3k-noimg', text: (tone.format || '').toUpperCase() }),
        el('span', { class: 'nm', text: tone.title || '' }),
        el('span', { class: 'mono sub', text: [gearText(tone.gear), (tone.format || '').toUpperCase(), T.licenseText(tone.license)].join(' · ') }),
        el('span', { class: 'sub', text: t('t3k.by', { creator: (tone.user && (tone.user.display_name || tone.user.username)) || '—' }) }));
    }

    function searchView() {
      const input = el('input', { class: 'lcd t3k-input', type: 'search', value: state.query, placeholder: t('t3k.search'),
        onkeydown: (e) => { if (e.key === 'Enter') { state.query = input.value; runSearch(1); } } });
      const gears = el('div', { class: 'models', role: 'group' },
        ...['', ...GEARS[api.kind()]].map((g) => el('button', { class: 'mbtn' + (state.gear === g ? ' on' : ''), type: 'button',
          text: g ? t('t3k.gear.' + g) : t('files.all'), onclick: () => { state.gear = g; state.query = input.value; runSearch(1); } })));
      const r = state.results;
      const list = r && r.data.length ? el('div', { class: 't3k-grid' }, ...r.data.map(toneCard))
        : el('div', { class: 'empty', text: state.busy ? t('t3k.searching') : r ? t('files.empty') : t('t3k.searchHint') });
      const more = r && r.page < r.total_pages ? el('button', { class: 'mbtn', type: 'button', text: t('t3k.more', { n: r.total - r.data.length }),
        disabled: state.busy, onclick: () => runSearch(r.page + 1) }) : null;
      return el('div', { class: 't3k-search' },
        el('div', { class: 't3k-row' }, input, el('button', { class: 'mbtn primary', type: 'button', text: t('t3k.find'),
          onclick: () => { state.query = input.value; runSearch(1); } })), gears, list, more);
    }

    async function openTone(tone) {
      state.tone = tone;
      state.models = null;
      render();
      try {
        state.models = await t3k.models(tone.id);
      } catch (e) {
        api.toast(t('t3k.searchFailed') + '\n' + errorText(e));
        state.models = [];
      }
      render();
    }

    /** One model into the library; true when it got there. */
    async function download(model, button, note, tone = state.tone, quiet = false) {
      if (button) button.disabled = true;
      if (note) { note.textContent = t('t3k.downloading'); note.classList.remove('bad'); }
      try {
        const bytes = new Uint8Array(await t3k.download(model));
        if (bytes.length > A.MAX_BYTES) throw Object.assign(new Error('too large'), { code: 'too_large' });
        const ack = await api.client.importAsset(T.fileNameOf(model, tone), A.toBase64(bytes),
          { category: T.categoryOf(tone), collection: T.collectionOf(tone), origin: T.originOf(tone) });
        if (!quiet) api.toast(t(ack.existed ? 'toast.assetExisted' : 'toast.assetImported', { name: ack.asset.name }));
        api.onImported(ack.asset);
        if (button) button.textContent = t('t3k.inLibrary');
        if (note) note.textContent = '';
        return true;
      } catch (e) {
        if (button) button.disabled = false;
        if (note) { note.textContent = errorText(e) + (e && e.message && e.code ? ' — ' + e.message : ''); note.classList.add('bad'); }
        api.toast(t('t3k.downloadFailed', { name: model.name || tone.title }) + '\n' + errorText(e));
        return false;
      }
    }

    /** The ticked models, one after the other; the ones that failed stay ticked. */
    async function downloadQueued() {
      if (state.batch || !state.queue.length) return;
      const items = state.queue;
      state.batch = { done: 0, total: items.length, ok: 0 };
      render();
      const failed = [];
      for (const item of items) {
        const ok = await download(item.model, null, null, item.tone, true);
        state.batch = Object.assign({}, state.batch, { done: state.batch.done + 1, ok: state.batch.ok + (ok ? 1 : 0) });
        if (!ok) failed.push(item);
        render();
      }
      api.toast(t('t3k.batchDone', { ok: state.batch.ok, total: items.length }));
      state.queue = failed;
      state.batch = null;
      render();
    }

    function toggle(next) {
      if (next.length >= T.MAX_BATCH && next.length >= state.queue.length) api.toast(t('t3k.batchFull', { max: T.MAX_BATCH }));
      state.queue = next;
      render();
    }

    /** The ticked models: how many, download them, clear. Shown in results and in a tone. */
    function queueBar() {
      if (!state.queue.length && !state.batch) return null;
      const b = state.batch;
      return el('div', { class: 't3k-queue', role: 'status' },
        el('span', { text: b ? t('t3k.batchProgress', { done: b.done, total: b.total }) : t('t3k.selected', { n: state.queue.length, max: T.MAX_BATCH }) }),
        el('button', { class: 'mbtn primary', type: 'button', text: t('t3k.downloadSelected', { n: state.queue.length }), disabled: !!b, onclick: downloadQueued }),
        el('button', { class: 'mbtn', type: 'button', text: t('t3k.clearSelection'), disabled: !!b, onclick: () => toggle([]) }));
    }

    function toneView() {
      const tone = state.tone;
      const known = new Set(api.client.assets().map((a) => a.name));
      const rows = state.models === null ? [el('div', { class: 'empty', text: t('t3k.loading') })]
        : state.models.length ? state.models.map((m) => {
          const b = el('button', { class: 'mbtn primary', type: 'button', text: known.has(T.fileNameOf(m, tone)) ? t('t3k.again') : t('t3k.download') });
          const note = el('span', { class: 't3k-note', role: 'status' });
          b.onclick = () => download(m, b, note);
          const tick = el('input', { type: 'checkbox', class: 't3k-tick', 'aria-label': t('t3k.tick', { name: m.name || tone.title }),
            checked: T.isQueued(state.queue, m, tone), disabled: !!state.batch, onchange: () => toggle(T.toggleQueued(state.queue, m, tone)) });
          return el('div', { class: 'am-row t3k-model' }, tick, el('span', { class: 'am-spark nam', text: (tone.format || '').toUpperCase() }),
            el('div', { class: 'am-name' }, el('span', { class: 'nm', text: m.name || tone.title }),
              el('span', { class: 'mono sub', text: [m.size, m.architecture_version ? 'A' + m.architecture_version : ''].filter(Boolean).join(' · ') }), note),
            el('div', { class: 'am-actions' }, b));
        }) : [el('div', { class: 'empty', text: t('files.empty') })];
      const img = imageOf(tone);
      const models = state.models || [];
      const allIn = models.length > 0 && models.every((m) => T.isQueued(state.queue, m, tone));
      const tickAll = models.length > 1 ? el('button', { class: 'mbtn', type: 'button', disabled: !!state.batch,
        text: allIn ? t('t3k.untickAll') : t('t3k.tickAll', { n: models.length }), onclick: () => toggle(T.toggleAll(state.queue, models, tone)) }) : null;
      return el('div', { class: 't3k-detail' },
        el('div', { class: 't3k-row' }, el('button', { class: 'mbtn', type: 'button', text: t('t3k.back'), onclick: () => { state.tone = null; render(); } }),
          el('strong', { text: tone.title }), ext(T.trustedUrl(tone.url) ? tone.url : T.SITE, t('t3k.openPage'))),
        el('div', { class: 't3k-head' }, img ? el('img', { src: img, alt: '', referrerpolicy: 'no-referrer' }) : null,
          el('div', {}, el('p', { class: 'sub', text: t('t3k.by', { creator: T.originOf(tone).creator || '—' }) + ' · ' + T.licenseText(tone.license) + ' · ' + gearText(tone.gear) }),
            el('p', { class: 'sub', text: t('t3k.filedIn', { category: global.HepAssetManager.categoryTrail(T.categoryOf(tone)) }) }),
            el('p', { class: 't3k-desc', text: (tone.description || '').slice(0, 400) }))),
        tickAll ? el('div', { class: 't3k-row' }, tickAll) : null,
        el('div', { class: 'am-list' }, ...rows));
    }

    function render() {
      let body;
      if (!t3k.hasClientId()) body = keyView();
      else if (!t3k.isLinked()) body = loginView();
      else body = state.tone ? toneView() : searchView();
      root.replaceChildren(...[t3k.isLinked() ? queueBar() : null, body, footer()].filter(Boolean));
    }

    return {
      root,
      show() {
        if (state.results && state.results.kind !== api.kind()) { state.results = null; state.tone = null; }
        render();
        if (t3k.isLinked() && !state.results && !state.busy) runSearch(1);
      },
      hide() { stopLogin(); },
      kindChanged() { state.results = null; state.tone = null; state.gear = ''; if (t3k.isLinked()) runSearch(1); else render(); },
    };
  }

  global.HepTone3000Panel = { create };
})(typeof window !== 'undefined' ? window : globalThis);
