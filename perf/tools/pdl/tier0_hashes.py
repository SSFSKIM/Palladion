#!/usr/bin/env python3
"""The hash of every strip buffer and resolved overlay of S1's four fixtures (the gate's
`tier0-strip-hashes`): generates the fixtures into a private temporary directory and runs
`pld-tier0 hashes` over them, all frames, at the given scales. Prints the hash and
disagreement counts; exit 0: the thread counts agree, 1: they disagree, 2: a command failed.
With --compare (the gate's `tier0-strip-identity`), checks that two hosts' files hold the
expected number of lines and are identical. Nothing a child prints is forwarded, and no path
is printed (harness.py).

usage: tier0_hashes.py --bin DIR --out FILE [--scales LIST]
       tier0_hashes.py --compare FILE FILE --lines N
"""
import argparse
import re
import sys
import tempfile
from pathlib import Path

from harness import FIXTURES, GENERATOR, guard, run

PROG = 'tier0_hashes'


def compare(files, lines):
    """1 with a fixed message unless both files exist, hold `lines` lines, and are identical."""
    data = []
    for i, f in enumerate(files):
        try:
            data.append(f.read_bytes())
        except OSError:
            sys.stderr.write(f'{PROG}: hash file {i + 1} of 2 cannot be read\n')
            return 1
    counts = [d.count(b'\n') for d in data]
    if counts != [lines, lines]:
        sys.stderr.write(f'{PROG}: {counts[0]} and {counts[1]} lines, expected {lines}\n')
        return 1
    if data[0] != data[1]:
        sys.stderr.write(f'{PROG}: the hash files differ\n')
        return 1
    print(f'{lines} hashes equal on both hosts')
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--bin', type=Path, help="the build's bin/ (pld-tier0)")
    ap.add_argument('--out', type=Path)
    ap.add_argument('--scales', default='1,2')
    ap.add_argument('--compare', nargs=2, type=Path, metavar='FILE')
    ap.add_argument('--lines', type=int)
    a = ap.parse_args(argv)
    if a.compare:
        if a.lines is None:
            ap.error('--compare needs --lines')
        return compare(a.compare, a.lines)
    if not a.bin or not a.out:
        ap.error('--bin and --out are needed')
    scales = ','.join(str(int(s)) for s in a.scales.split(','))
    with tempfile.TemporaryDirectory(prefix='pld-tier0-hashes-') as tmp:
        work = Path(tmp)
        run(PROG, [sys.executable, GENERATOR, '--out', work, *FIXTURES], 'generate.py')
        pdls = sorted(work / f'{fx}.pdl' for fx in FIXTURES)
        p = run(PROG, [a.bin / 'pld-tier0', 'hashes', *pdls, '--scales', scales, '--out', a.out], 'pld-tier0 hashes',
                ok=(0, 1))
    m = re.fullmatch(r'(\d+) hashes, (\d+) disagreements across thread counts', p.stdout.strip().splitlines()[-1])
    if not m:
        sys.stderr.write(f'{PROG}: pld-tier0 hashes printed no summary\n')
        return 2
    hashes, disagreements = int(m[1]), int(m[2])
    print(f'{hashes} hashes, {disagreements} disagreements across thread counts')
    return 1 if disagreements or p.returncode else 0


if __name__ == '__main__':
    guard(PROG, main)
