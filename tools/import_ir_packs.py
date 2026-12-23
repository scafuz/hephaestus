#!/usr/bin/env python3
"""Files IR packs into the Hephaestus library (the asset store), organised.

Packs usually ship each IR in several variants: sample rates ("44.1 kHz",
"48.0 kHz", …) and lengths ("200 ms", "500 ms"). For every IR this keeps the
one at the engine's rate (else the closest) and the wanted length (else the
longest), files it under the standard tree by cabinet size (1x12, 412, LA212…
→ cabinets/guitar/4x12; 410, 8x10, 1x15 → cabinets/bass/…), names the
collection after the pack's folder, and imports it with `dsp-cli asset import`.

Usage:
  tools/import_ir_packs.py <packs dir> [--rate 48000] [--length 500]
                           [--assets DIR] [--cli path/to/dsp-cli] [--dry-run]
                           [--strip-suffix WORD]

Only for files you have the right to use: the library is personal and nothing
here copies them anywhere else.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from collections import defaultdict

DEFAULT_CLI = os.path.join(os.path.dirname(__file__), '..', 'build', 'macos-arm64-release', 'apps', 'dsp-cli', 'dsp-cli')
RATE_RE = re.compile(r'^(\d+(?:\.\d+)?)\s*kHz$', re.I)
LENGTH_RE = re.compile(r'^(\d+)\s*ms$', re.I)
# A cabinet size: "4x12", "1x12", or the speaker count and size run together
# inside a model name ("V412", "LA212", "TI412S", "PPC112"); bass "410", "8x10", "1x15".
SIZE_RE = re.compile(r'(?<!\d)([1248])x?(1[025])(?!\d)', re.I)
GUITAR = {('1', '12'): '1x12', ('2', '12'): '2x12', ('4', '12'): '4x12'}
BASS = {('1', '15'): '1x15', ('2', '10'): '2x10', ('4', '10'): '4x10', ('8', '10'): '8x10'}
COLLECTION_CUT = re.compile(r'\b(Impulse|IR|Collection|WAV)\b.*$', re.I)
BATCH = 64  # files per dsp-cli call


def variant_of(path):
    """(rate Hz or None, length ms or None, the path without those folders)."""
    rate = length = None
    kept = []
    for part in path.split('/'):
        m = RATE_RE.match(part)
        if m:
            rate = int(round(float(m.group(1)) * 1000))
            continue
        m = LENGTH_RE.match(part)
        if m:
            length = int(m.group(1))
            continue
        kept.append(part)
    return rate, length, '/'.join(kept)


def pick(paths, rate, length):
    """One variant per IR: the closest rate, then the wanted length, else the longest."""
    groups = defaultdict(list)
    for p in paths:
        r, l, key = variant_of(p)
        groups[key].append((r, l, p))

    def score(v):
        r, l, _ = v
        rate_miss = abs((r or rate) - rate)
        length_miss = 0 if l in (None, length) else 1
        return (rate_miss, length_miss, -(l or 0))

    return sorted(min(vs, key=score)[2] for vs in groups.values())


def category_of(path):
    """Library category from the cabinet size in the folder or file names, '' if none."""
    folders = path.split('/')[:-1] + [os.path.splitext(path.split('/')[-1])[0]]
    for part in reversed(folders):  # the innermost name is the most specific
        for count, size in SIZE_RE.findall(part):
            key = (count, size)
            if key in GUITAR and 'bass' not in path.lower():
                return 'cabinets/guitar/' + GUITAR[key]
            if key in BASS:
                return 'cabinets/bass/' + BASS[key]
    return ''


def collection_of(path):
    top = path.split('/')[0]
    if top.lower().endswith('.wav'):
        top = os.path.splitext(top)[0]
    name = re.sub(r'[._]+', ' ', top).strip()
    return COLLECTION_CUT.sub('', name).strip() or name


def name_of(path, suffix=''):
    """The file's name, without a trailing word every file of the pack carries (--strip-suffix)."""
    stem = os.path.splitext(os.path.basename(path))[0]
    if suffix:
        stem = re.sub(r'\s+' + re.escape(suffix) + r'$', '', stem, flags=re.I)
    return stem + '.wav'


def import_group(cli, assets, category, collection, files, dry_run, suffix=''):
    print(f'{category or "(no category)"} · {collection}: {len(files)} file(s)')
    if dry_run:
        for f in files:
            print('   ', name_of(f, suffix))
        return 0
    failures = 0
    with tempfile.TemporaryDirectory() as stage:
        staged = []
        for i, f in enumerate(files):  # stage under the clean name: dsp-cli names entries after the file
            target = os.path.join(stage, f'{i:04d}', name_of(f, suffix))
            os.makedirs(os.path.dirname(target))
            shutil.copyfile(f, target)
            staged.append(target)
        for i in range(0, len(staged), BATCH):
            cmd = [cli, 'asset', 'import', *staged[i:i + BATCH], '--category', category, '--collection', collection]
            if assets:
                cmd += ['--assets', assets]
            done = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
            if done.returncode != 0:
                failures += 1
                sys.stderr.write(done.stderr)
    return failures


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('packs')
    ap.add_argument('--rate', type=int, default=48000, help='the engine rate: that variant is kept (default 48000)')
    ap.add_argument('--length', type=int, default=500, help='preferred IR length in ms when packs offer several')
    ap.add_argument('--assets', help='library folder (default: the user library)')
    ap.add_argument('--cli', default=DEFAULT_CLI)
    ap.add_argument('--dry-run', action='store_true', help='print the plan, import nothing')
    ap.add_argument('--strip-suffix', default='', help='a trailing word every file name carries (a vendor tag): dropped from the names')
    a = ap.parse_args()

    root = os.path.abspath(a.packs)
    rel = []
    for d, _, names in os.walk(root):
        rel += [os.path.relpath(os.path.join(d, n), root) for n in names if n.lower().endswith('.wav') and not n.startswith('.')]
    chosen = pick([r.replace(os.sep, '/') for r in rel], a.rate, a.length)
    groups = defaultdict(list)
    for r in chosen:
        groups[(category_of(r), collection_of(r))].append(os.path.join(root, r))
    print(f'{len(rel)} WAV files, {len(chosen)} distinct IRs kept ({a.rate} Hz, {a.length} ms preferred)')
    failures = sum(import_group(a.cli, a.assets, c, k, fs, a.dry_run, a.strip_suffix) for (c, k), fs in sorted(groups.items()))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
