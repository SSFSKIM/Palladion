#!/usr/bin/env python3
"""Tier 0's GPU resolve, Metal against Vulkan (the gate's `tier0-xbackend`, C1 FD15): before
comparing, checks that each host's `tier0-gpu` output holds every expected case, the colour and
b_s frame of each fixture x frame x scale x mode and its exact.tsv row, and nothing else, so two
hosts that miss the same frames cannot pass. Then runs `pld-compare dir` over the frames (every
pixel within one code) and requires the exact.tsv files (b_s and entity hashes) to be equal.
Prints counts and case names only, never a path. Exit 0: complete and equal; 1: a check failed;
2: a command failed.

usage: xbackend_check.py --compare PLD_COMPARE --inputs DIR --out FILE [--frames LIST] [--scales LIST]
  DIR holds mac/ and l4/, each a tier0-gpu artifacts directory (frames/, exact.tsv).
"""
import argparse
import re
import sys
from pathlib import Path

from harness import FIXTURES, MODES, guard, run

PROG = 'xbackend_check'
HOSTS = ('mac', 'l4')
DIGEST = re.compile(r'[0-9a-f]{64}')  # BLAKE3, lowercase hex


def frames_of(spec):
    out = []
    for part in spec.split(','):
        lo, _, hi = part.partition('-')
        out += range(int(lo), int(hi or lo) + 1)
    return out


def expected_cases(frames, scales):
    return [f'{fx}_f{fr}_s{s}_{m}' for fx in FIXTURES for s in scales for fr in frames for m in MODES]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--compare', required=True, type=Path, help='pld-compare')
    ap.add_argument('--inputs', required=True, type=Path)
    ap.add_argument('--out', required=True, type=Path, help="pld-compare's report")
    ap.add_argument('--frames', default='0-3')
    ap.add_argument('--scales', default='1,2')
    a = ap.parse_args(argv)
    cases = expected_cases(frames_of(a.frames), a.scales.split(','))
    want_files = {f'{c}{suffix}.png' for c in cases for suffix in ('', '_bs')}
    rows = {}
    for host in HOSTS:
        d = a.inputs / host
        # Regular files only: a directory, link or other entry under an expected name does not count.
        have = ({p.name for p in (d / 'frames').iterdir() if p.is_file() and not p.is_symlink()}
                if (d / 'frames').is_dir() else set())
        missing, extra = sorted(want_files - have), sorted(have - want_files)
        if missing or extra:
            sys.stderr.write(f'{PROG}: {host}: {len(missing)} frames missing, {len(extra)} unexpected'
                             + (f' (first missing: {missing[0]})' if missing else '') + '\n')
            return 1
        tsv = d / 'exact.tsv'
        lines = tsv.read_text().splitlines() if tsv.is_file() else []
        fields = [line.split('\t') for line in lines]
        keys = [f[0] for f in fields]
        if sorted(keys) != sorted(cases):
            sys.stderr.write(f'{PROG}: {host}: exact.tsv has {len(keys)} rows, not the {len(cases)} expected cases\n')
            return 1
        bad = sum(len(f) != 2 or not DIGEST.fullmatch(f[1]) for f in fields)
        if bad:
            sys.stderr.write(f'{PROG}: {host}: {bad} exact.tsv rows without one BLAKE3 digest\n')
            return 1
        rows[host] = sorted(lines)
    if rows['mac'] != rows['l4']:
        differ = sum(x != y for x, y in zip(rows['mac'], rows['l4']))
        sys.stderr.write(f'{PROG}: {differ} of {len(cases)} b_s and entity hashes differ\n')
        return 1
    # Inside the inputs directory: pld-compare's report names its inputs.
    p = run(PROG, [a.compare.resolve(), 'dir', 'mac/frames/', 'l4/frames/', '--profile', 'within-1'],
            'pld-compare dir', ok=(0, 1), cwd=a.inputs)
    a.out.write_text(p.stdout)
    if p.returncode != 0:
        sys.stderr.write(f'{PROG}: frames differ by more than one code (pld-compare exited {p.returncode})\n')
        return 1
    print(f'{len(want_files)} frames within one code, {len(cases)} b_s and entity hashes equal')
    return 0


if __name__ == '__main__':
    guard(PROG, main)
