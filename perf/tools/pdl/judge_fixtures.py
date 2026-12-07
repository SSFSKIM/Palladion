#!/usr/bin/env python3
"""Tier 0 against the exact-area reference on S1's four fixtures, within C1 FD15.

Drives the reference harness only through its commands (tests/reference/README.md): the
fixture generator, `pld-exact` for the reference and its exact coverage, `pld-compare` with
FD15's named profiles. Tier 0 renders through `pld-tier0` (this directory's importer, strip
builder and CPU resolve mirror), composited over the list's background in sRGB-encoded values.

`hybrid64` (the masters' mode) is judged: F-abut-white by `f-abut-white` with the interior,
F-abut-color and F-axis by `psnr-48`, F-coverage by `f-coverage`. `analytic` and `mask64` are
measured for information. Frames are rendered, compared and deleted one at a time (a 4K float
frame is 133 MB). Exit 0: every judged check passed; 1: one failed; 2: a command failed.

usage: judge_fixtures.py --bin DIR [--fixtures LIST] [--frames LIST] [--scales LIST]
                         [--modes LIST] [--threads N] [--json OUT]

The repository is public (C1 FD2): what this prints names fixtures and tools, never a machine's
paths; a failing command's output is forwarded with absolute paths cut to their last component.
"""
import argparse
import json
import math
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
GENERATOR = ROOT / 'tests/reference/fixtures/generate.py'
FIXTURES = ['F-abut-white', 'F-abut-color', 'F-axis', 'F-coverage']
JUDGED = 'hybrid64'
PROFILE = {'F-abut-white': 'f-abut-white', 'F-abut-color': 'psnr-48', 'F-axis': 'psnr-48', 'F-coverage': 'f-coverage'}


ABSOLUTE = re.compile(r'(?<![\w.~-])(?:[A-Za-z]:)?(?:/[^\s/:\'"`,;()\[\]{}]+)+/?')


def scrub(text):
    """Absolute paths reduced to their last component, as '.../name'."""
    return ABSOLUTE.sub(lambda m: '.../' + m.group(0).rstrip('/').rsplit('/', 1)[-1], text)


def run(cmd, what, ok=(0,)):
    """Runs cmd; on an unexpected exit names `what` (a tool and a case) and the scrubbed tail of
    its output, then exits 2."""
    p = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    if p.returncode not in ok:
        tail = '\n'.join((p.stdout + p.stderr).strip().splitlines()[-20:])
        sys.stderr.write(f'judge_fixtures: {what} exited {p.returncode}\n{scrub(tail)}\n')
        raise SystemExit(2)
    return p


def frames_of(spec):
    out = []
    for part in spec.split(','):
        a, _, b = part.partition('-')
        out += list(range(int(a), int(b or a) + 1))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--bin', required=True, type=Path, help='the build\'s bin/ (pld-exact, pld-compare, pld-tier0)')
    ap.add_argument('--fixtures', default=','.join(FIXTURES))
    ap.add_argument('--frames', default='0-3')
    ap.add_argument('--scales', default='1,2')
    ap.add_argument('--modes', default='hybrid64,analytic,mask64')
    ap.add_argument('--threads', default='0')
    ap.add_argument('--json', type=Path)
    a = ap.parse_args(argv)
    fixtures = a.fixtures.split(',')
    unknown = set(fixtures) - set(FIXTURES)
    if unknown:
        ap.error(f'unknown fixtures {sorted(unknown)}')
    exact, compare, tier0 = (a.bin / n for n in ('pld-exact', 'pld-compare', 'pld-tier0'))
    with tempfile.TemporaryDirectory(prefix='pld-tier0-judge-') as tmp:
        work = Path(tmp)
        run([sys.executable, GENERATOR, '--out', work, *fixtures], 'generate.py')
        rows, failed = [], []
        for fx in fixtures:
            pdl = work / f'{fx}.pdl'
            for scale in a.scales.split(','):
                for fr in frames_of(a.frames):
                    ref = work / 'ref'
                    case = f'{fx} frame {fr} scale {scale}'
                    run([exact, pdl, '--out', ref, '--frames', fr, '--scales', scale, '--coverage'], f'pld-exact {case}')
                    stem = f'_f{fr}_s{scale}'
                    ref_img, cov = Path(f'{ref}{stem}.f32'), Path(f'{ref}{stem}.cov.f32')
                    w, h = json.loads(Path(f'{ref}{stem}.json').read_text())['frame_size']
                    size = f'{w}x{h}'
                    for mode in a.modes.split(','):
                        cand = work / f'cand-{mode}'
                        r = run([tier0, 'render', pdl, '--out', cand, '--frames', fr, '--scales', scale, '--mode', mode,
                                 '--threads', a.threads], f'pld-tier0 {case} {mode}')
                        stats = json.loads(r.stdout.splitlines()[-1])
                        img = Path(f'{cand}{stem}.f32')
                        row = {'fixture': fx, 'frame': fr, 'scale': int(scale), 'mode': mode, 'size': [w, h],
                               'overflows': stats['overflows'], 'complex_tiles': stats['complex_tiles']}
                        cmd = [compare, 'image', ref_img, img, '--size', size]
                        if fx.startswith('F-abut'):
                            cmd += ['--interior', cov]
                        judged = mode == JUDGED
                        if judged and PROFILE[fx] != 'f-coverage':
                            cmd += ['--profile', PROFILE[fx]]
                        d = json.loads(run(cmd, f'pld-compare image {case} {mode}', ok=(0, 1)).stdout)
                        row['psnr_db'] = d['psnr_db']
                        row['max_code'] = d['max_abs_code']
                        if 'bleed' in d:
                            row['bleed_code'] = max(d['bleed']['bleed_code'])
                        checks = d.get('checks', [])
                        if fx == 'F-coverage':
                            cmd = [compare, 'coverage', cov, img, '--size', size]
                            if judged:
                                cmd += ['--profile', 'f-coverage']
                            c = json.loads(run(cmd, f'pld-compare coverage {case} {mode}', ok=(0, 1)).stdout)
                            row['coverage_max'] = c['max']
                            row['coverage_rms_edge'] = c['rms_edge']
                            checks = c.get('checks', [])
                        if judged:
                            row['checks'] = checks
                            row['pass'] = bool(checks) and all(k['pass'] for k in checks)
                            if not row['pass']:
                                failed.append(row)
                        rows.append(row)
                        img.unlink()
                        print(fmt(row), flush=True)
                    for p in work.glob('ref_*'):
                        p.unlink()
    summary = summarise(rows)
    print('\nworst over frames and scales:')
    for line in summary:
        print('  ' + line)
    if a.json:
        a.json.write_text(json.dumps({'rows': rows, 'failed': failed}, indent=1) + '\n')
    print(f'\n{len(rows)} renders, {sum(r["mode"] == JUDGED for r in rows)} judged, {len(failed)} failed')
    return 1 if failed else 0


def fmt(r):
    s = f'{r["fixture"]:13} f{r["frame"]} s{r["scale"]} {r["mode"]:9}'
    psnr = 'identical' if r['psnr_db'] is None else f'{r["psnr_db"]:.2f} dB'
    s += f' psnr {psnr:>9} max {r["max_code"]:3}'
    if 'bleed_code' in r:
        s += f' bleed {r["bleed_code"]:3}'
    if 'coverage_max' in r:
        s += f' cov max {r["coverage_max"]:.4f} rms {r["coverage_rms_edge"]:.4f}'
    if 'pass' in r:
        s += '  PASS' if r['pass'] else '  FAIL'
    return s


def summarise(rows):
    out = []
    keys = sorted({(r['fixture'], r['mode']) for r in rows}, key=lambda k: (FIXTURES.index(k[0]), k[1]))
    for fx, mode in keys:
        rs = [r for r in rows if r['fixture'] == fx and r['mode'] == mode]
        psnrs = [r['psnr_db'] if r['psnr_db'] is not None else math.inf for r in rs]
        s = f'{fx:13} {mode:9} min psnr {min(psnrs):.2f} dB, max code {max(r["max_code"] for r in rs)}'
        if 'bleed_code' in rs[0]:
            s += f', bleed {max(r["bleed_code"] for r in rs)}'
        if 'coverage_max' in rs[0]:
            s += f', coverage max {max(r["coverage_max"] for r in rs):.4f} rms {max(r["coverage_rms_edge"] for r in rs):.4f}'
        out.append(s)
    return out


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError) as e:  # a missing tool, an unreadable report
        sys.stderr.write(f'judge_fixtures: {type(e).__name__}: {scrub(str(e))}\n')
        sys.exit(2)
