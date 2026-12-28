#!/usr/bin/env node
/*
 * Checks the factory block presets in ui/presets/*.js against a node catalog
 * (`dsp-cli nodes > catalog.json`):
 *  - every type exists; preset ids are kebab-case and unique per type;
 *  - every param id exists; continuous values are numbers within [min, max],
 *    enums are one of the engine's English labels, bools are true/false;
 *  - no preset equals the defaults or another preset of the same type;
 *  - no console strip or bus preset places the channel in the mix (trim, fader, pan, mute,
 *    routing, sends): those are skipped when applied (preset-model.js);
 *  - every preset has a name in every language (ui/locales/<lang>/presets-*.js)
 *    and no language names a preset that does not exist.
 * Usage: node ui/tools/preset-check.js --catalog catalog.json [--counts]   (exit 1 on problems)
 */
'use strict';

const fs = require('node:fs');
const path = require('node:path');

const UI_DIR = path.join(__dirname, '..');
const ID = /^[a-z0-9]+(-[a-z0-9]+)*$/;
const CONSOLE = new Set(['hep.strip', 'hep.bus']);
const MIX_POSITION = /^(trim|fader|pan|balance|mute|cut|main|sub\d+|send\d+(_pre)?)$/;

/** {type → [preset]} from every ui/presets/*.js. */
function loadPresets(dir) {
  const root = dir || path.join(UI_DIR, 'presets');
  const out = {};
  for (const f of fs.readdirSync(root).filter((x) => x.endsWith('.js')).sort()) {
    Object.assign(out, require(path.join(root, f)));
  }
  return out;
}

/** {lang → {type → {id → name}}} from ui/locales/<lang>/presets-*.js. */
function loadNames(dir) {
  const root = dir || path.join(UI_DIR, 'locales');
  const out = {};
  for (const lang of fs.readdirSync(root).filter((f) => fs.statSync(path.join(root, f)).isDirectory()).sort()) {
    out[lang] = {};
    for (const f of fs.readdirSync(path.join(root, lang)).filter((x) => /^presets-.*\.js$/.test(x)).sort()) {
      const m = require(path.join(root, lang, f));
      for (const [type, names] of Object.entries((m && m.presets) || {})) out[lang][type] = Object.assign(out[lang][type] || {}, names);
    }
  }
  return out;
}

/** Problems with one value of `param` (catalog descriptor). */
function valueProblem(param, value) {
  if (param.type === 'enum') return param.enumLabels.includes(value) ? null : `not one of ${param.enumLabels.join(', ')}`;
  if (param.type === 'bool') return typeof value === 'boolean' ? null : 'must be true or false';
  if (param.type === 'trigger') return 'a trigger cannot be part of a preset';
  if (typeof value !== 'number' || !Number.isFinite(value)) return 'must be a number';
  if (value < param.min || value > param.max) return `out of range [${param.min}, ${param.max}]`;
  return null;
}

/** Full value list (defaults + overrides) as a comparable key. */
function fullKey(descriptor, params) {
  return JSON.stringify(descriptor.params.map((p) => {
    if (!Object.hasOwn(params, p.id)) return p.default;
    const v = params[p.id];
    if (p.type === 'enum') return p.enumLabels.indexOf(v);
    if (p.type === 'bool') return v ? 1 : 0;
    return v;
  }));
}

function check(catalog, presets, names) {
  const problems = [];
  const types = new Map(catalog.nodeTypes.map((d) => [d.type, d]));
  for (const [type, list] of Object.entries(presets)) {
    const d = types.get(type);
    if (!d) { problems.push(`${type}: unknown node type`); continue; }
    if (!Array.isArray(list)) { problems.push(`${type}: presets must be an array`); continue; }
    const ids = new Set();
    const seen = new Map([[fullKey(d, {}), '(defaults)']]);
    for (const p of list) {
      const where = `${type}/${p && p.id}`;
      if (!p || typeof p.id !== 'string' || !ID.test(p.id)) { problems.push(`${where}: id must be kebab-case`); continue; }
      if (ids.has(p.id)) problems.push(`${where}: duplicate id`);
      ids.add(p.id);
      if (!p.params || typeof p.params !== 'object') { problems.push(`${where}: params missing`); continue; }
      for (const [id, value] of Object.entries(p.params)) {
        const param = d.params.find((x) => x.id === id);
        if (!param) { problems.push(`${where}: unknown param ${id}`); continue; }
        if (CONSOLE.has(type) && MIX_POSITION.test(id)) { problems.push(`${where}: ${id} places the channel in the mix, not part of a sound`); continue; }
        const why = valueProblem(param, value);
        if (why) problems.push(`${where}: ${id} = ${JSON.stringify(value)} ${why}`);
      }
      const key = fullKey(d, p.params);
      if (seen.has(key)) problems.push(`${where}: same settings as ${seen.get(key)}`);
      else seen.set(key, p.id);
      for (const lang of Object.keys(names)) {
        const name = names[lang][type] && names[lang][type][p.id];
        if (typeof name !== 'string' || !name.trim()) problems.push(`${lang}: no name for ${where}`);
      }
    }
    for (const lang of Object.keys(names)) {
      for (const id of Object.keys(names[lang][type] || {})) if (!ids.has(id)) problems.push(`${lang}: name for unknown preset ${type}/${id}`);
    }
  }
  for (const lang of Object.keys(names)) {
    for (const type of Object.keys(names[lang])) if (!presets[type]) problems.push(`${lang}: names for ${type}, which has no presets`);
  }
  return problems;
}

module.exports = { loadPresets, loadNames, check, valueProblem };

if (require.main === module) {
  const at = process.argv.indexOf('--catalog');
  if (at < 0 || !process.argv[at + 1]) {
    process.stderr.write('usage: preset-check.js --catalog catalog.json [--counts]\n');
    process.exit(2);
  }
  const catalog = JSON.parse(fs.readFileSync(process.argv[at + 1], 'utf8'));
  const presets = loadPresets();
  const problems = check(catalog, presets, loadNames());
  if (process.argv.includes('--counts')) {
    for (const [type, list] of Object.entries(presets)) process.stdout.write(`${type}: ${list.length}\n`);
  }
  for (const p of problems) process.stdout.write(p + '\n');
  process.stdout.write(problems.length ? `${problems.length} problem(s)\n` : 'presets ok\n');
  process.exit(problems.length ? 1 : 0);
}
