#!/usr/bin/env python3
"""2D pictures nobody chose, judged against the exact-area reference (C9 M3).

    python3 tests/reference/geometry/check.py fixed  [--renderer mirror|gpu] [--out DIR]
    python3 tests/reference/geometry/check.py search --seeds A-B [--families LIST] [--renderer ...] [--out DIR]
    python3 tests/reference/geometry/check.py show   CASE [--out DIR]
    python3 tests/reference/geometry/check.py reduce CASE [--out DIR]

A CASE is `family:seed` (cases.py) or a JSON file. Each case is one frame of a package built from
the SDK's nodes. `gpu` renders the package with `palladion render`; `mirror` takes the frame's
display list from the engine's exporter (pld-overlay-pdl) and draws it with Tier 0's CPU path
(pld-tier0), which needs no GPU. The reference is pld-exact of the same exported list, except in the
families of cases.OWN_OUTLINE: the exporter expands strokes with the renderer's own stroker, so there
the reference's outline is cases.stroke_outline's.

`search` reduces the first failures of each family and writes them to DIR as JSON, with pictures: the
reference, the drawn frame and the difference, side by side. A reduced failure that was a defect is
kept in `kept/`, and `fixed` replays it with the sample in `fixed.txt`. `fixed --out DIR` leaves its
frames in DIR/frames, for `pld-compare dir` to hold against another host's.

Exit status: 0 passed; 1 a case failed; 2 a command failed.
"""
import argparse
import hashlib
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
BIN = ROOT / 'build' / 'release' / 'bin'
sys.path[:0] = [str(HERE), str(HERE.parent / 'fixtures'), str(ROOT / 'python'), str(ROOT / 'examples' / 'tools')]
import cases  # noqa: E402
import pdl  # noqa: E402
from cases import H, W  # noqa: E402
from reference_check import validation_env, write_png  # noqa: E402

BATCH = 64
# C9's table, registered before any run: the largest coverage error of a pixel and the RMS over edge pixels.
TOLERANCES = {'coverage': (0.12, 0.025), 'coverage-dense': (0.25, 0.05)}
PSNR_DB = 48.0
CODE = 1 / 255


class CommandFailed(Exception):
    pass


def run(cmd, env=None):
    p = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, env=env, cwd=ROOT)
    if p.returncode != 0:
        raise CommandFailed(f'{Path(cmd[0]).name} {cmd[1]} exited {p.returncode}: {p.stderr.strip()[-1500:]}')
    return p.stdout


# ---- a package with one case per frame ------------------------------------------------------

def verbs_points(d):
    verbs, points = [], []
    for c in d['contours']:
        verbs.append(0)
        points.append(c['p'])
        for s in c['segs']:
            verbs.append(len(s) // 2)
            points += [s[i:i + 2] for i in range(0, len(s), 2)]
        if c['closed']:
            verbs.append(4)
    return verbs, points


def build(batch, work):
    from palladion.core import Group, Path as Shape, Scene

    background = batch[0]['background']
    # 32 px to the unit, so that a coordinate on a pixel boundary is exact in the package.
    scene = Scene(fps=30, background=tuple(c / 255 for c in background), frame_height=H / 32)
    beats = []
    for k, case in enumerate(batch):
        nodes = []
        for i, d in enumerate(case['draws']):
            verbs, points = verbs_points(d)
            s = d['stroke']
            style = {'join': s['join'], 'cap': s['cap'], 'miter_limit': s['miter']} if s else {'fill_rule': d['rule']}
            n = Shape(verbs, [((x - W / 2) / 32, (H / 2 - y) / 32) for x, y in points], key=f'c{k}d{i}', **style)
            n.z_index = float(i)
            paint = tuple(c / 255 for c in d['color'])
            if s:
                n.stroke_color, n.stroke_opacity, n.stroke_width = paint, d['alpha'], s['width'] / 32
                n.fill_opacity = 0.0
            else:
                n.fill_color, n.fill_opacity = paint, d['alpha']
                n.stroke_opacity = 0.0
            nodes.append(n)
        group = Group(*nodes, key=f'c{k}')
        group.visible = 0.0
        beats.append(scene.beat(1 / 30, label=f'c{k}'))
        group.follow('visible', lambda t: 1.0, during=beats[-1], release=True)
        scene.add(group)
    scene.timeline = scene.seq(*beats)
    wire, package = work / 'cases.wire', work / 'cases.pldn'
    wire.write_bytes(scene.to_wire())
    run([ROOT / 'build/release/cpp/ir/pld-ir', 'build', wire, '-o', package])
    return package


# ---- one frame three ways ---------------------------------------------------------------------

def own_pdl(d):
    dl = pdl.DisplayList(W, H, 30, 1, (*cases.BLACK, 255))
    verbs, points = verbs_points(cases.stroke_outline(d))
    dl.draw(pdl.Path(verbs, [pdl.pt(*p) for p in points]), (*d['color'], 255), 0, opacity=d['alpha'])
    return dl.to_bytes()


def frame(args):
    """One case: its verdict, and with `images` the reference and the drawn frame (RGBA, sRGB-encoded in [0, 1])."""
    case, k, package, drawn, mode, images = args
    stem = package.with_name(str(k))
    run([BIN / 'pld-overlay-pdl', package, '--frame', k, '--size', f'{W}x{H}', '--out', f'{stem}.pdl'])
    reference = Path(f'{stem}.pdl')
    listed = struct.unpack_from('<I', reference.read_bytes(), 44)[0]
    if listed != len(case['draws']):
        raise CommandFailed(f'{case["id"]}: the frame lists {listed} draws, the case has {len(case["draws"])}')
    if case['family'] in cases.OWN_OUTLINE:
        reference = Path(f'{stem}.own.pdl')
        reference.write_bytes(own_pdl(case['draws'][0]))
    run([BIN / 'pld-exact', reference, '--out', f'{stem}.ref', '--coverage', '--threads', 1])
    if drawn:
        cand = np.fromfile(drawn, np.uint8).reshape(H, W, 4) / 255
    else:
        run([BIN / 'pld-tier0', 'render', f'{stem}.pdl', '--out', f'{stem}.cand', '--threads', 1, '--mode', mode])
        cand = np.fromfile(f'{stem}.cand_f0_s1.f32', '<f4').reshape(H, W, 4).astype(float)
    ref = np.fromfile(f'{stem}.ref_f0_s1.f32', '<f4').reshape(H, W, 4).astype(float)
    cov = np.fromfile(f'{stem}.ref_f0_s1.cov.f32', '<f4').reshape(H, W).astype(float)
    for p in package.parent.glob(f'{k}.*'):
        p.unlink()
    return judge(case, ref, cov, cand), (ref, cand) if images else None


def codes(image):
    return np.floor(np.clip(image, 0, 1) * 255 + 0.5)


def shrink(mask):
    """Pixels whose neighbours (those inside the frame) are all in `mask`, and themselves."""
    out = mask.copy()
    for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
        moved = np.ones_like(mask)
        moved[max(0, dy):H + min(0, dy), max(0, dx):W + min(0, dx)] = \
            mask[max(0, -dy):H + min(0, -dy), max(0, -dx):W + min(0, -dx)]
        out &= moved
    return out


def touched(case):
    """Pixels a curve passes through."""
    out = np.zeros((H, W), bool)

    def mark(p):
        xs, ys = [v[0] for v in p], [v[1] for v in p]
        x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
        if x1 < 0 or y1 < 0 or x0 >= W or y0 >= H:
            return
        if x1 - x0 <= 0.5 and y1 - y0 <= 0.5:
            out[max(0, int(y0)):int(y1) + 1, max(0, int(x0)):int(x1) + 1] = True
            return
        left, right = [p[0]], [p[-1]]  # de Casteljau's halves
        while len(p) > 1:
            p = [((a[0] + b[0]) / 2, (a[1] + b[1]) / 2) for a, b in zip(p, p[1:])]
            left.append(p[0])
            right.append(p[-1])
        mark(left)
        mark(right[::-1])

    for d in case['draws']:
        for c in d['contours']:
            at = c['p']
            for s in [*c['segs'], c['p']]:
                p = [at, *(s[i:i + 2] for i in range(0, len(s), 2))]
                at = p[-1]
                mark(p)
    return out


def judge(case, ref, cov, cand):
    """The row of C9's table the case belongs to. `value` over `limit` fails; `at` is the worst pixel."""
    error = np.abs(cand - ref).max(axis=2)
    checks = {}

    def check(name, values, limit, where=None):
        values = values if where is None else np.where(where, values, 0)
        y, x = np.unravel_index(int(values.argmax()), values.shape)
        checks[name] = {'value': round(float(values[y, x]), 4), 'limit': limit, 'at': [int(x), int(y)],
                        'pass': bool(values[y, x] <= limit)}

    whole = np.abs(cov - np.round(cov)) < 1e-6
    code_error = np.abs(codes(cand) - codes(ref)).max(axis=2)
    if case['judge'] in TOLERANCES:
        largest, rms = TOLERANCES[case['judge']]
        # A curve is drawn as chords up to 0.05 px inside it, so there a pixel the curve only passes
        # close to may take a little coverage; polygons have no such excuse.
        straight = all(len(s) == 2 for d in case['draws'] for c in d['contours'] for s in c['segs']) and not case['draws'][0]['stroke']
        inside = 'inside and outside'
        check(inside, code_error, 1, whole if straight else shrink(whole))
        if not checks[inside]['pass'] and not straight and not case['draws'][0]['stroke']:
            # Where a shape's own curves run closer together than that, the chords can change sides and
            # leave a sliver between them inside a wholly covered pixel: a pixel with an edge in it.
            check(inside, code_error, 1, shrink(whole & ~touched(case)))
        check('coverage of a pixel', error, largest)
        edge = (cov > 0) & (cov < 1)
        value = float(np.sqrt((error[edge]**2).mean())) if edge.any() else 0.0
        checks['coverage RMS'] = {'value': round(value, 4), 'limit': rms, 'pixels': int(edge.sum()), 'pass': value <= rms}
    else:
        # A pixel is flat when the reference has one colour around it and every draw covers it wholly
        # or not at all, or the draws that share it add up to whole coverage.
        near = np.stack([np.roll(ref, (dy, dx), (0, 1)) for dy in (-1, 0, 1) for dx in (-1, 0, 1)])
        flat = shrink(whole) & ((near.max(0) - near.min(0)).max(axis=2) < 1e-6)
        check('flat areas', code_error, 1, flat)
        mse = float(((codes(cand) - codes(ref))**2).mean())
        psnr = 10 * math.log10(255**2 / mse) if mse else 999.0
        checks['PSNR'] = {'value': round(psnr, 2), 'limit': PSNR_DB, 'pass': psnr >= PSNR_DB}
        if case['judge'] == 'abutting':  # white on black, so the reference is the union's coverage
            check('bleed', np.maximum(codes(ref) - codes(cand), 0).max(axis=2), 0, shrink(ref[..., 0] > 1 - 1e-6))
    # Not judged: how wrong the worst pixel is, to choose what to look at.
    return {'case': case['id'], 'pass': all(c['pass'] for c in checks.values()), 'checks': checks,
            'worst': round(float(error.max()), 3)}


class Runner:
    def __init__(self, renderer, mode, jobs):
        self.renderer, self.mode = renderer, mode
        self.pool = ProcessPoolExecutor(jobs)
        self.work = Path(tempfile.mkdtemp(prefix='pld-geometry-'))
        self.runtime = Path(tempfile.mkdtemp(prefix='pldrt-', dir='/tmp'))
        self.env = {**validation_env(), 'PALLADION_RUNTIME_DIR': str(self.runtime)}
        self.packages = hashlib.sha256()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        if self.renderer == 'gpu':
            subprocess.run([str(BIN / 'palladion'), 'daemon', 'stop'], env=self.env, capture_output=True)
        self.pool.shutdown()
        for d in (self.work, self.runtime):
            shutil.rmtree(d, ignore_errors=True)

    def results(self, batch, keep=None):
        """One verdict per case; `keep(case, result, ref, cand)` sees the images. A package has one
        background, so cases are grouped by it."""
        out = {}
        for background in dict.fromkeys(tuple(c['background']) for c in batch):
            group = [c for c in batch if tuple(c['background']) == background]
            work = Path(tempfile.mkdtemp(dir=self.work))
            package = build(group, work)
            drawn = [None] * len(group)
            if self.renderer == 'gpu':
                run([BIN / 'palladion', 'render', package, '--size', f'{W}x{H}', '--frames', f'0-{len(group) - 1}',
                     '--no-reuse', '--no-cache', '--out', work / 'gpu'], self.env)
                for e in json.loads((work / 'gpu' / 'frames.json').read_text())['frames']:
                    drawn[e['frame']] = work / 'gpu' / e['file']
            work_items = [(c, k, package, drawn[k], self.mode, keep is not None) for k, c in enumerate(group)]
            for case, (r, images) in zip(group, self.pool.map(frame, work_items)):
                out[case['id']] = r
                if keep:
                    keep(case, r, *images)
            self.packages.update(package.read_bytes())
            shutil.rmtree(work)
        return [out[c['id']] for c in batch]


# ---- reduction ---------------------------------------------------------------------------------

def smaller(case):
    """Cases one step simpler than `case`, the largest steps first."""
    def replaced(path, value):
        new = json.loads(json.dumps(case))
        at = new
        for k in path[:-1]:
            at = at[k]
        at[path[-1]] = value
        return new

    def parts(items, least):
        n = len(items)
        size = n // 2
        while size:
            for i in range(0, n, size):
                rest = items[:i] + items[i + size:]
                if len(rest) >= least:
                    yield rest
            size //= 2

    for rest in parts(case['draws'], 1):
        yield replaced(['draws'], rest)
    for i, d in enumerate(case['draws']):
        for rest in parts(d['contours'], 1):
            yield replaced(['draws', i, 'contours'], rest)
        for j, c in enumerate(d['contours']):
            at = ['draws', i, 'contours', j]
            for rest in parts(c['segs'], 1):
                yield replaced([*at, 'segs'], rest)
            for k, s in enumerate(c['segs']):
                if len(s) > 2:
                    yield replaced([*at, 'segs', k], s[-2:])
            for unit in (16, 1, 1 / 4, 1 / 64, 1 / 1024):
                snapped = {**c, 'p': [round(v / unit) * unit for v in c['p']],
                           'segs': [[round(v / unit) * unit for v in s] for s in c['segs']]}
                if snapped != c:
                    yield replaced(at, snapped)
        if d['alpha'] != 1:
            yield replaced(['draws', i, 'alpha'], 1.0)
        for field, plain in (('cap', 'butt'), ('join', 'bevel')):
            if d['stroke'] and d['stroke'][field] != plain:
                yield replaced(['draws', i, 'stroke', field], plain)


def reduce(runner, case, tries=600):
    failing = [n for n, c in runner.results([case])[0]['checks'].items() if not c['pass']]
    if not failing:
        return None

    def fails(c):
        nonlocal tries
        tries -= 1
        try:
            return not runner.results([c])[0]['checks'][failing[0]]['pass']
        except CommandFailed:  # a step that makes no scene
            return False

    progress = True
    while progress and tries > 0:
        progress = False
        for c in smaller(case):
            if tries <= 0:
                break
            if fails(c):
                case, progress = c, True
                break
    return case


# ---- commands --------------------------------------------------------------------------------

def load(name):
    if name.endswith('.json'):
        case = json.loads(Path(name).read_text())
        return {**case, 'id': Path(name).stem}
    return cases.case(name)


def picture(path, ref, cand):
    side = np.concatenate([ref, cand, np.minimum(np.abs(cand - ref) * 4, 1)], axis=1)
    side[..., 3] = 1
    write_png(path, 3 * W, H, codes(side).astype(np.uint8).tobytes())


def line(r):
    return f'{r["case"]:26} {"pass" if r["pass"] else "FAIL"} worst {r["worst"]:.3f}  ' + ', '.join(
        f'{n} {c["value"]}/{c["limit"]}' + (f' at {c["at"]}' if 'at' in c and not c['pass'] else '') for n, c in r['checks'].items())


def fixed(a, runner):
    names = [n for n in (ln.split('#')[0].strip() for ln in (HERE / 'fixed.txt').read_text().splitlines()) if n]
    batch = [load(n) for n in names] + [load(str(p)) for p in sorted((HERE / 'kept').glob('*.json'))]
    shutil.rmtree(a.out / 'frames', ignore_errors=True)  # an earlier list's frames would be compared too
    (a.out / 'frames').mkdir()

    def keep(case, r, ref, cand):
        name = case['id'].replace(':', '-') + '.png'
        write_png(a.out / 'frames' / name, W, H, codes(cand).astype(np.uint8).tobytes())
        if not r['pass']:
            picture(a.out / name, ref, cand)
    colour = [c for c in batch if c['judge'] == 'colour']
    for case in colour:  # one package has one background
        case['background'] = colour[0]['background']
    results = runner.results(batch, keep)
    for r in results:
        print(line(r))
    return results


def search(a, runner):
    lo, _, hi = a.seeds.partition('-')
    seeds = range(int(lo), int(hi or lo) + 1)
    results = []
    for family in a.families.split(',') if a.families else list(cases.FAMILIES):
        mine = []
        for i in range(0, len(seeds), BATCH):
            batch = [cases.case(f'{family}:{s}') for s in seeds[i:i + BATCH]]
            for case in batch:  # one package has one background
                case['background'] = batch[0]['background']
            mine += zip(batch, runner.results(batch))
        mine.sort(key=lambda m: -m[1]['worst'])
        failed = [(c, r) for c, r in mine if not r['pass']]
        for k, (case, r) in enumerate(failed):
            if k < 20:
                print(line(r))
            if k < a.reduce:
                small = {**reduce(runner, case), 'id': case['id']}
                path = a.out / f'{case["id"].replace(":", "-")}.json'
                path.write_text(json.dumps(small) + '\n')
                show_one(runner, small, path.with_suffix('.png'))
        names = list(mine[0][1]['checks'])
        worst = {n: (min if n == 'PSNR' else max)(r['checks'][n]['value'] for _, r in mine) for n in names}
        print(f'{family}: {len(mine)} cases, {len(failed)} failed ('
              + ', '.join(f'{n} {sum(not r["checks"][n]["pass"] for _, r in mine)}, worst {worst[n]}' for n in names)
              + '); look at ' + ', '.join(f'{r["case"]} ({r["worst"]})' for _, r in mine[:3]), flush=True)
        results += [r for _, r in mine]
    return results


def show_one(runner, case, path):
    [r] = runner.results([case], lambda c, r, ref, cand: picture(path, ref, cand))
    print(line(r) + f'\n  {path}')
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('command', choices=['fixed', 'search', 'show', 'reduce'])
    ap.add_argument('names', nargs='*')
    ap.add_argument('--renderer', choices=['mirror', 'gpu'], default='mirror')
    ap.add_argument('--mode', default='hybrid64', help='the mirror\'s mode; `analytic` conflates, to see the checks fail')
    ap.add_argument('--seeds', default='0-63')
    ap.add_argument('--families', default='')
    ap.add_argument('--reduce', type=int, default=2, help='failures to reduce per family')
    ap.add_argument('--jobs', type=int, default=min(16, os.cpu_count() or 1))
    ap.add_argument('--out', type=Path, default=Path('geometry.out'))
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    t0 = time.monotonic()
    with Runner(a.renderer, a.mode, a.jobs) as runner:
        try:
            if a.command in ('fixed', 'search'):
                results = (fixed if a.command == 'fixed' else search)(a, runner)
            else:
                results = []
                for name in a.names:
                    case = load(name)
                    if a.command == 'reduce':
                        case = reduce(runner, case) or ap.error(f'{name} passes')
                    path = a.out / (Path(name).stem.replace(':', '-') + '.png')
                    path.with_suffix('.json').write_text(json.dumps(case) + '\n')
                    results.append(show_one(runner, case, path))
        except CommandFailed as e:
            print(f'geometry: {e}', file=sys.stderr)
            return 2
        summary = {'renderer': a.renderer, 'packages': runner.packages.hexdigest(), 'seconds': round(time.monotonic() - t0, 1),
                   'cases': len(results), 'failed': [r['case'] for r in results if not r['pass']], 'results': results}
    (a.out / 'geometry.json').write_text(json.dumps(summary, indent=1) + '\n')
    print(f'{len(results)} cases on the {a.renderer} in {summary["seconds"]} s, {len(summary["failed"])} failed')
    return 1 if summary['failed'] else 0


if __name__ == '__main__':
    sys.exit(main())
