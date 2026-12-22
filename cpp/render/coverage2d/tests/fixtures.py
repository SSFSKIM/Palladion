#!/usr/bin/env python3
"""N5's 2D function against the exact-area reference on FD15's four fixtures.

`pld-n5-oracle` renders each fixture's four frames at 1080p and 4K, and `pld-compare` judges its
final RGBA8 against `pld-exact` with FD15's profiles: F-abut-white by `f-abut-white` (zero bleed
inside the union, so no seam where edges abut, and 48 dB), F-abut-color and F-axis by `psnr-48`,
F-coverage by `f-coverage`. The reference is computed from geometry; no renderer's output is one.

The seam control shows that the bleed check catches a seam. It draws F-abut-white's even and odd
draws as two pictures with the same oracle and puts one over the other. Each picture is right
alone, but a pixel on an edge they share gets a + b - ab instead of a + b, which is the seam that
the function's shared samples prevent. The control passes only when `pld-compare` reports bleed.

usage: fixtures.py --bin DIR [--fixtures LIST] [--frames LIST] [--scales LIST] [--json OUT]

Exit 0: every check passed and every seam control was caught; 1: one was not; 2: a command failed.
As in perf/tools/pdl, no child's output and no path is printed: the repository is public.
"""
import argparse
import json
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / 'perf/tools/pdl'))
import harness  # noqa: E402
from judge_fixtures import PROFILE, fmt, frames_of, summarise  # noqa: E402

sys.path.insert(0, str(harness.GENERATOR.parent))
import generate  # noqa: E402

PROG = 'coverage2d-fixtures'
SEAM = 'F-abut-white'


def run(cmd, what, ok=(0,)):
    return harness.run(PROG, cmd, what, ok)


class Judge:
    def __init__(self, bin_dir, work):
        self.exact, self.compare, self.oracle = (bin_dir / n for n in ('pld-exact', 'pld-compare', 'pld-n5-oracle'))
        self.work = work

    def reference(self, fixture, frame, scale, case):
        """The exact image, its exact coverage and its (width, height)."""
        out = self.work / 'ref'
        run([self.exact, self.work / f'{fixture}.pdl', '--out', out, '--frames', frame, '--scales', scale, '--coverage'],
            f'pld-exact {case}')
        stem = f'{out}_f{frame}_s{scale}'
        return Path(f'{stem}.f32'), Path(f'{stem}.cov.f32'), json.loads(Path(f'{stem}.json').read_text())['frame_size']

    def render(self, name, frame, scale, case):
        out = self.work / f'{name}.rgba8'
        run([self.oracle, 'render', self.work / f'{name}.pdl', frame, scale, out], f'pld-n5-oracle {case}')
        return out

    def measure(self, fixture, ref, image, case):
        """FD15's measures and verdict of one RGBA8 image, which pld-compare refuses at any other size."""
        img, cov, (w, h) = ref
        common = ['--size', f'{w}x{h}', '--cand-format', 'rgba8']
        cmd = [self.compare, 'image', img, image, *common]
        if fixture.startswith('F-abut'):
            cmd += ['--interior', cov]
        if fixture != 'F-coverage':
            cmd += ['--profile', PROFILE[fixture]]
        d = json.loads(run(cmd, f'pld-compare image {case}', ok=(0, 1)).stdout)
        m = {'psnr_db': d['psnr_db'], 'max_code': d['max_abs_code']}
        checks = d['checks']
        if 'bleed' in d:
            m['bleed_code'] = max(d['bleed']['bleed_code'])
            m['interior_pixels'] = d['bleed']['interior_pixels']
            # Zero bleed over no pixels would say nothing.
            checks.append({'check': 'the eroded interior has pixels', 'pass': m['interior_pixels'] > 0,
                           'value': str(m['interior_pixels'])})
        if fixture == 'F-coverage':
            c = json.loads(run([self.compare, 'coverage', cov, image, *common, '--profile', PROFILE[fixture]],
                               f'pld-compare coverage {case}', ok=(0, 1)).stdout)
            m['coverage_max'], m['coverage_rms_edge'] = c['max'], c['rms_edge']
            checks += c['checks']
        m['checks'] = checks
        m['pass'] = bool(checks) and all(k['pass'] for k in checks)
        return m

    def seam_control(self, ref, frame, scale, case):
        """F-abut-white with every edge between an even and an odd draw conflated."""
        w, h = ref[2]
        half = [self.render(f'seam-{k}', frame, scale, f'{case} seam control').read_bytes() for k in (0, 1)]
        if any(len(b) != w * h * 4 for b in half):
            sys.stderr.write(f'{PROG}: pld-n5-oracle {case} seam control wrote the wrong size\n')
            raise SystemExit(2)
        # White over white on opaque black: the three colour channels are equal and alpha is 255.
        grey = bytes(255 - ((255 - a) * (255 - b) + 127) // 255 for a, b in zip(half[0][::4], half[1][::4]))
        image = bytearray(b'\xff') * (w * h * 4)
        for c in range(3):
            image[c::4] = grey
        path = self.work / 'seam.rgba8'
        path.write_bytes(image)
        m = self.measure(SEAM, ref, path, f'{case} seam control')
        m['caught'] = m['interior_pixels'] > 0 and m['bleed_code'] > 0 and not m['pass']
        return m


def write_seam_halves(work):
    for k in (0, 1):
        dl, _ = generate.abut(False)
        dl.nodes = dl.nodes[k::2]
        (work / f'seam-{k}.pdl').write_bytes(dl.to_bytes())


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--bin', required=True, type=Path, help="the build's bin/ (pld-n5-oracle, pld-exact, pld-compare)")
    ap.add_argument('--fixtures', default=','.join(harness.FIXTURES))
    ap.add_argument('--frames', default='0-3')
    ap.add_argument('--scales', default='1,2', help='1 is 1080p, 2 is 4K')
    ap.add_argument('--json', type=Path)
    a = ap.parse_args(argv)
    fixtures = a.fixtures.split(',')
    if set(fixtures) - set(harness.FIXTURES):
        ap.error(f'fixtures are {",".join(harness.FIXTURES)}')
    frames, scales = frames_of(a.frames), [int(s) for s in a.scales.split(',')]
    if not frames:
        ap.error('--frames names no frame')
    rows, controls = [], []
    with tempfile.TemporaryDirectory(prefix='pld-coverage2d-') as tmp:
        work = Path(tmp)
        judge = Judge(a.bin, work)
        run([sys.executable, harness.GENERATOR, '--out', work, *fixtures], 'generate.py')
        if SEAM in fixtures:
            write_seam_halves(work)
        for fx in fixtures:
            for scale in scales:
                for fr in frames:
                    case = f'{fx} frame {fr} scale {scale}'
                    at = {'fixture': fx, 'frame': fr, 'scale': scale}
                    ref = judge.reference(fx, fr, scale, case)
                    row = {**at, 'mode': 'n5', **judge.measure(fx, ref, judge.render(fx, fr, scale, case), case)}
                    rows.append(row)
                    print(fmt(row), flush=True)
                    if fx == SEAM and fr == frames[0]:
                        c = {**at, **judge.seam_control(ref, fr, scale, case)}
                        controls.append(c)
                        print(f'{fx:13} f{fr} s{scale} seam control: bleed {c["bleed_code"]} codes, '
                              f'{"CAUGHT" if c["caught"] else "MISSED"}', flush=True)
                    for p in work.glob('ref_*'):  # a 4K float frame is 133 MB
                        p.unlink()
    failed = [r for r in rows if not r['pass']]
    missed = [c for c in controls if not c['caught']]
    print('\nworst over frames and scales:')
    for line in summarise(rows):
        print('  ' + line)
    if a.json:
        a.json.write_text(json.dumps({'rows': rows, 'seam_controls': controls}, indent=1) + '\n')
    print(f'\n{len(rows)} judged, {len(failed)} failed; {len(controls)} seam controls, {len(missed)} missed')
    return 1 if failed or missed else 0


if __name__ == '__main__':
    harness.guard(PROG, main)
