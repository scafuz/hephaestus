#!/usr/bin/env node
/*
 * Checks the translation files in ui/locales/<lang>/{ui,nodes}.js:
 *  - every interface key of English (the reference) exists in each language,
 *    with the same {placeholders}; keys English does not have are reported;
 *  - with a node catalog (`dsp-cli nodes > catalog.json`), every block string
 *    (name, description, params, enum labels, meters, asset slots, categories, groups) is
 *    translated and every model has its description in every language.
 * Usage: node ui/tools/i18n-check.js [--catalog catalog.json]   (exit 1 on gaps)
 */
'use strict';

const fs = require('node:fs');
const path = require('node:path');

const LOCALES_DIR = path.join(__dirname, '..', 'locales');
const REFERENCE = 'en';
const AREAS = ['ui', 'nodes', 'live'];

const isObject = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);

/** Areas extend each other (live.js adds ui.live to ui.js), as HepI18n.register merges them. */
function deepMerge(a, b) {
  const out = Object.assign({}, a);
  for (const [k, v] of Object.entries(b)) out[k] = isObject(v) && isObject(out[k]) ? deepMerge(out[k], v) : v;
  return out;
}

/** {lang → merged messages} from every ui/locales/<lang>/<area>.js. */
function loadLocales(dir) {
  const root = dir || LOCALES_DIR;
  const out = {};
  for (const lang of fs.readdirSync(root).filter((f) => fs.statSync(path.join(root, f)).isDirectory()).sort()) {
    out[lang] = {};
    for (const area of AREAS) {
      const file = path.join(root, lang, area + '.js');
      if (fs.existsSync(file)) out[lang] = deepMerge(out[lang], require(file));
    }
  }
  return out;
}

/** Flatten nested strings: {a: {b: 'x'}} → {'a.b': 'x'}. */
function flatten(obj, prefix) {
  const out = {};
  for (const [k, v] of Object.entries(obj || {})) {
    const key = prefix ? prefix + '.' + k : k;
    if (isObject(v)) Object.assign(out, flatten(v, key));
    else out[key] = v;
  }
  return out;
}

const placeholders = (s) => [...String(s).matchAll(/\{(\w+)\}/g)].map((m) => m[1]).sort().join(',');

/** Interface-string problems of `lang` against the reference. */
function checkUi(ref, other, lang) {
  const a = flatten(ref.ui);
  const b = flatten(other.ui);
  const problems = [];
  for (const key of Object.keys(a)) {
    if (!(key in b)) problems.push(`${lang}: missing ui.${key}`);
    else if (placeholders(a[key]) !== placeholders(b[key])) problems.push(`${lang}: ui.${key} placeholders {${placeholders(b[key])}} ≠ {${placeholders(a[key])}}`);
  }
  for (const key of Object.keys(b)) if (!(key in a)) problems.push(`${lang}: ui.${key} is not in ${REFERENCE}`);
  if (!other.meta || !other.meta.name) problems.push(`${lang}: missing meta.name`);
  return problems;
}

/** Block-string problems of `lang` against the engine catalog (English needs only model texts). */
function checkNodes(catalog, messages, lang) {
  const problems = [];
  const types = catalog.nodeTypes || catalog;
  const full = lang !== REFERENCE;
  const node = (type) => (messages.nodes || {})[type] || {};
  const need = (ok, what) => { if (!ok) problems.push(`${lang}: missing ${what}`); };
  for (const d of types) {
    const n = node(d.type);
    if (full) {
      need(n.name, `nodes.${d.type}.name`);
      need(n.description, `nodes.${d.type}.description`);
      for (const m of d.meters || []) need(n.meters && n.meters[m.id] && n.meters[m.id].name, `nodes.${d.type}.meters.${m.id}.name`);
      for (const a of d.assets || []) {
        const ta = (n.assets || {})[a.id] || {};
        need(ta.name, `nodes.${d.type}.assets.${a.id}.name`);
        if (a.description) need(ta.description, `nodes.${d.type}.assets.${a.id}.description`);
      }
      need((messages.categories || {})[d.category], `categories.${d.category}`);
    }
    for (const p of d.params) {
      const tp = (n.params || {})[p.id] || {};
      if (full) {
        need(tp.name, `nodes.${d.type}.params.${p.id}.name`);
        if (p.description) need(tp.description, `nodes.${d.type}.params.${p.id}.description`);
        if (p.group) need((messages.groups || {})[p.group], `groups.${p.group}`);
        for (const l of p.enumLabels || []) need(tp.labels && tp.labels[l] !== undefined, `nodes.${d.type}.params.${p.id}.labels.${l}`);
      }
      if (p.id === 'model') for (const l of p.enumLabels || []) need(n.models && n.models[l], `nodes.${d.type}.models.${l}`);
    }
  }
  return [...new Set(problems)];
}

function checkAll(locales, catalog) {
  const ref = locales[REFERENCE];
  if (!ref) return [`no ${REFERENCE} locale`];
  const problems = [];
  for (const [lang, messages] of Object.entries(locales)) {
    if (lang !== REFERENCE) problems.push(...checkUi(ref, messages, lang));
    if (catalog) problems.push(...checkNodes(catalog, messages, lang));
  }
  return problems;
}

if (require.main === module) {
  const i = process.argv.indexOf('--catalog');
  const catalog = i > 0 ? JSON.parse(fs.readFileSync(process.argv[i + 1], 'utf8')) : null;
  const problems = checkAll(loadLocales(), catalog);
  for (const p of problems) process.stdout.write(p + '\n');
  process.stdout.write(problems.length ? `${problems.length} problem(s)\n` : 'translations complete\n');
  process.exit(problems.length ? 1 : 0);
}

module.exports = { loadLocales, flatten, checkUi, checkNodes, checkAll, REFERENCE };
