'use strict';
// Run: node --test ui/editor/test/*.test.js
const test = require('node:test');
const assert = require('node:assert/strict');
const path = require('node:path');
const { execFileSync } = require('node:child_process');
const fs = require('node:fs');
const I18n = require('../../lib/i18n.js');
const check = require('../../tools/i18n-check.js');

const locales = check.loadLocales();
for (const [lang, m] of Object.entries(locales)) I18n.register(lang, m);

test('language choice: request, then saved, then browser, then English', () => {
  assert.equal(I18n.choose({ query: 'it', saved: 'en', browser: ['en-US'] }), 'it');
  assert.equal(I18n.choose({ query: 'xx', saved: 'it', browser: ['en-US'] }), 'it');
  assert.equal(I18n.choose({ browser: ['de-DE', 'it-IT'] }), 'it');
  assert.equal(I18n.choose({ browser: ['de-DE'] }), 'en');
  assert.equal(I18n.choose({}), 'en');
});

test('t(): interpolation, fallback to English, then the key itself', () => {
  I18n.setLang('it');
  assert.equal(I18n.t('graph.nodes', { count: 3, max: 64 }), 'Nodi 3 / 64');
  I18n.register('it', { ui: { onlyEnglish: undefined } });
  I18n.register('en', { ui: { testOnlyEn: 'english {x}' } });
  assert.equal(I18n.t('testOnlyEn', { x: 1 }), 'english 1');
  assert.equal(I18n.t('no.such.key'), 'no.such.key');
  assert.equal(I18n.t('graph.nodes', { count: 1 }), 'Nodi 1 / {max}', 'missing vars stay visible');
});

test('numbers follow the language and use a true minus sign', () => {
  I18n.setLang('it');
  assert.equal(I18n.num(-3.25, 1), '\u22123,3');
  I18n.setLang('en');
  assert.equal(I18n.num(-3.25, 2), '\u22123.25');
  assert.equal(I18n.num(1234.5, 1), '1234.5', 'no grouping');
  assert.equal(I18n.num(-0.01, 1), '0.0', 'no negative zero');
});

test('localizeDescriptor translates a copy and keeps the engine labels in enumKeys', () => {
  const d = {
    type: 'hep.comp', name: 'Compressor', category: 'dynamics', description: 'x',
    params: [{ id: 'model', name: 'Model', type: 'enum', enumLabels: ['Studio VCA', 'Opto'], group: '' },
      { id: 'sc_hpf', name: 'SC HPF', type: 'continuous', group: 'Advanced' }],
    meters: [{ id: 'gr', name: 'GR' }],
  };
  I18n.setLang('it');
  const it = I18n.localizeDescriptor(d);
  assert.notEqual(it.name, 'Compressor');
  assert.deepEqual(it.params[0].enumKeys, ['Studio VCA', 'Opto']);
  assert.notEqual(it.params[1].group, 'Advanced');
  assert.equal(d.name, 'Compressor', 'original untouched');
  assert.equal(I18n.localizeDescriptor(d), it, 'memoised');
  assert.ok(I18n.modelText('hep.comp', 'Opto').length > 10);
  I18n.setLang('en');
  assert.equal(I18n.localizeDescriptor(d).name, 'Compressor', 'English falls back to the engine');
});

test('asset slots are translated like parameters', () => {
  const d = { type: 'hep.ir', name: 'IR Loader', category: 'cab', description: 'x', params: [],
    assets: [{ id: 'ir', name: 'Impulse response', kind: 'ir', description: 'WAV' }] };
  I18n.setLang('it');
  const it = I18n.localizeDescriptor(d);
  assert.equal(it.assets[0].kind, 'ir');
  assert.notEqual(it.assets[0].name, 'Impulse response');
  I18n.setLang('en');
  assert.equal(I18n.localizeDescriptor(d).assets[0].name, 'Impulse response');
});

test('every language has every interface key of English, with the same placeholders', () => {
  const problems = Object.entries(locales).filter(([l]) => l !== 'en').flatMap(([l, m]) => check.checkUi(locales.en, m, l));
  assert.deepEqual(problems, []);
});

test('block strings cover the engine catalog (when dsp-cli is built)', (t) => {
  const cli = path.join(__dirname, '..', '..', '..', 'build', 'macos-arm64-release', 'apps', 'dsp-cli', 'dsp-cli');
  if (!fs.existsSync(cli)) return t.skip('dsp-cli not built');
  const catalog = JSON.parse(execFileSync(cli, ['nodes'], { encoding: 'utf8' }));
  assert.deepEqual(check.checkAll(locales, catalog), []);
});

test('every t() key used in the UI sources exists in English', () => {
  const root = path.join(__dirname, '..', '..');
  const files = ['editor/js', 'dev'].flatMap((dir) => fs.readdirSync(path.join(root, dir)).filter((f) => /\.(js|html)$/.test(f)).map((f) => path.join(root, dir, f)))
    .concat([path.join(root, 'editor', 'index.html')]);
  const en = check.flatten(locales.en.ui);
  const missing = [];
  for (const file of files) {
    const src = fs.readFileSync(file, 'utf8');
    for (const m of src.matchAll(/(?:\bt|I18n\.t)\('([a-zA-Z_.]+)'|data-i18n(?:-[a-z]+)?="([a-zA-Z_.]+)"/g)) {
      const key = m[1] || m[2];
      if (key.endsWith('.')) continue; // a prefix helper such as T = (k) => t('viz.' + k)
      if (!(key in en)) missing.push(path.basename(file) + ': ' + key);
    }
    for (const m of src.matchAll(/\bT\('([a-zA-Z_.]+)'/g)) if (!(('viz.' + m[1]) in en)) missing.push(path.basename(file) + ': viz.' + m[1]);
  }
  assert.deepEqual(missing, []);
});

test('every segment of the engine\'s IR category tree has a label in every language', () => {
  const src = fs.readFileSync(path.join(__dirname, '../../../core/control/src/asset_categories.cpp'), 'utf8');
  const paths = [...src.matchAll(/^\s*"([a-z0-9x/-]+)",$/gm)].map((m) => m[1]);
  assert.ok(paths.includes('cabinets/guitar/4x12'), 'tree parsed');
  const segments = new Set(paths.flatMap((p) => p.split('/')));
  for (const [lang, m] of Object.entries(locales)) {
    for (const s of segments) assert.equal(typeof m.ui.files.segments[s], 'string', `${lang}: files.segments.${s}`);
  }
});
