#!/usr/bin/env python3
"""Tier 0's GPU resolve against its CPU mirror on S1's four fixtures (the gate's `tier0-gpu`,
C1 K5.b): generates the fixtures into a private temporary directory and runs `pld-tier0-gpu
check` over them, frames 0-3 at 1080p and 4K in every mode and wide-tile width, under the
backend's validation (on macOS Metal's debug layer and shader validation, which Metal reads when
the process starts). Prints the tool's summary line, which is numbers and the adapter's name.
Exit 0: within FD15 everywhere, identical across widths, zero backend errors; 1: a check failed;
2: a command failed. Frames and the b_s and entity hashes go to --out for `tier0-xbackend`.

usage: gpu_check.py --bin DIR --out DIR [--frames LIST] [--scales LIST]
"""
import argparse
import os
import platform
import sys
import tempfile
from pathlib import Path

from harness import FIXTURES, GENERATOR, guard, run

PROG = 'gpu_check'


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--bin', required=True, type=Path, help="the build's bin/ (pld-tier0-gpu)")
    ap.add_argument('--out', required=True, type=Path)
    ap.add_argument('--frames', default='0-3')
    ap.add_argument('--scales', default='1,2')
    a = ap.parse_args(argv)
    if platform.system() == 'Darwin':
        os.environ.update(MTL_DEBUG_LAYER='1', MTL_SHADER_VALIDATION='1', MTL_DEBUG_LAYER_ERROR_MODE='assert')
    with tempfile.TemporaryDirectory(prefix='pld-tier0-gpu-') as tmp:
        work = Path(tmp)
        run(PROG, [sys.executable, GENERATOR, '--out', work, *FIXTURES], 'generate.py')
        pdls = sorted(work / f'{fx}.pdl' for fx in FIXTURES)
        p = run(PROG, [a.bin / 'pld-tier0-gpu', 'check', *pdls, '--out', a.out, '--frames', a.frames,
                       '--scales', a.scales], 'pld-tier0-gpu check', ok=(0, 1))
    lines = p.stdout.strip().splitlines()
    if not lines or not lines[-1].startswith('{"backend"'):
        sys.stderr.write(f'{PROG}: pld-tier0-gpu check printed no summary\n')
        return 2
    print(lines[-1])
    return p.returncode


if __name__ == '__main__':
    guard(PROG, main)
