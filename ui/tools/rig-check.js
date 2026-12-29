#!/usr/bin/env node
/*
 * Checks the factory rigs in ui/rigs/*.js against a node catalog
 * (`dsp-cli nodes > catalog.json`):
 *  - ids are kebab-case and unique, every rig has a category;
 *  - every rig builds (rig-model.js): known blocks, params and options,
 *    factory presets that exist; no branch leading nowhere, no unfed block, no
 *    unused IN or silent OUT (graph-ends.js diagnose);
 *  - every rig and category has a name in every language
 *    (ui/locales/<lang>/rigs.js) and no language names one that does not exist.
 * Usage: node ui/tools/rig-check.js --catalog catalog.json [--counts] [--out dir]
 *   --out writes each built graph as <dir>/<id>.json (for dsp-cli validate / render).
 * Exit 1 on problems.
 */
'use strict';

const fs = require('node:fs');
const path = require('node:path');
const R = require('../editor/js/rig-model.js');
global.HepGraph = require('../editor/js/graph-model.js');
const Ends = require('../editor/js/graph-ends.js');

const UI_DIR = path.join(__dirname, '..');
const ID = /^[a-z0-9]+(-[a-z0-9]+)*$/;

const jsFiles = (dir, re) => fs.readdirSync(dir).filter((f) => re.test(f)).sort().map((f) => path.join(dir, f));

function loadRigs() {
  return jsFiles(path.join(UI_DIR, 'rigs'), /\.js$/).flatMap((f) => require(f));
}

function loadPresets() {
  return Object.assign({}, ...jsFiles(path.join(UI_DIR, 'presets'), /\.js$/).map((f) => require(f)));
}

/** {lang → {names, categories}} */
function loadNames() {
  const root = path.join(UI_DIR, 'locales');
  const out = {};
  for (const lang of fs.readdirSync(root).filter((f) => fs.statSync(path.join(root, f)).isDirectory()).sort()) {
    const file = path.join(root, lang, 'rigs.js');
    const m = fs.existsSync(file) ? require(file) : {};
    out[lang] = (m && m.ui && m.ui.rigs) || {};
  }
  return out;
}

function namesProblems(rigs, names) {
  const problems = [];
  const ids = new Set(rigs.map((r) => r.id));
  const cats = new Set(rigs.map((r) => r.cat));
  for (const [lang, n] of Object.entries(names)) {
    const rn = n.names || {};
    const cn = n.categories || {};
    for (const id of ids) if (!rn[id]) problems.push(`${lang}: no name for rig ${id}`);
    for (const id of Object.keys(rn)) if (!ids.has(id)) problems.push(`${lang}: names unknown rig ${id}`);
    for (const c of cats) if (!cn[c]) problems.push(`${lang}: no name for category ${c}`);
  }
  return problems;
}

function check(catalog, rigs, presets, names, outDir) {
  const problems = [];
  const types = new Map(catalog.nodeTypes.map((d) => [d.type, d]));
  const seen = new Set();
  for (const rig of rigs) {
    if (!rig || typeof rig.id !== 'string' || !ID.test(rig.id)) { problems.push(`rig ${rig && rig.id}: id must be kebab-case`); continue; }
    if (seen.has(rig.id)) problems.push(`rig ${rig.id}: duplicate id`);
    seen.add(rig.id);
    if (typeof rig.cat !== 'string' || !ID.test(rig.cat)) problems.push(`rig ${rig.id}: category must be kebab-case`);
    try {
      const doc = R.build(rig, types, presets, rig.id);
      // A branch leading nowhere, a block nothing feeds, an unused IN: the rig is broken (ADR-0007).
      for (const d of Ends.diagnose(doc, types).filter((x) => x.level !== 'info')) problems.push(`rig ${rig.id}: ${d.i18n} at ${d.at}`);
      if (outDir) fs.writeFileSync(path.join(outDir, rig.id + '.json'), JSON.stringify(doc, null, 2) + '\n');
    } catch (e) {
      problems.push(e.message);
    }
  }
  return problems.concat(namesProblems(rigs, names));
}

if (require.main === module) {
  const arg = (name) => { const i = process.argv.indexOf(name); return i > 0 ? process.argv[i + 1] : null; };
  const catalogPath = arg('--catalog');
  if (!catalogPath) {
    process.stderr.write('usage: rig-check.js --catalog catalog.json [--counts] [--out dir]\n');
    process.exit(2);
  }
  const outDir = arg('--out');
  if (outDir) fs.mkdirSync(outDir, { recursive: true });
  const rigs = loadRigs();
  const problems = check(JSON.parse(fs.readFileSync(catalogPath, 'utf8')), rigs, loadPresets(), loadNames(), outDir);
  if (process.argv.includes('--counts')) {
    const counts = new Map();
    for (const r of rigs) counts.set(r.cat, (counts.get(r.cat) || 0) + 1);
    for (const [c, n] of counts) process.stdout.write(`${c}: ${n}\n`);
    process.stdout.write(`total: ${rigs.length}\n`);
  }
  if (problems.length) {
    process.stdout.write(problems.join('\n') + '\n');
    process.exit(1);
  }
  process.stdout.write('rigs ok\n');
}

module.exports = { check };
