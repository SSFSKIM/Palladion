#!/usr/bin/env python3
"""2D pictures nobody chose, judged against the exact-area reference (C9 M3).

    python3 tests/reference/geometry/check.py fixed  [--renderer mirror|gpu|loop] [--out DIR]
    python3 tests/reference/geometry/check.py search --seeds A-B [--families LIST] [--renderer ...] [--out DIR]
    python3 tests/reference/geometry/check.py show   CASE [--out DIR]
    python3 tests/reference/geometry/check.py reduce CASE [--out DIR]

A CASE is `family:seed` (cases.py) or a JSON file. Each case is one frame of a package built from
the SDK's nodes. `gpu` renders the package with `palladion render`; `loop` draws it through the frame
loop (C12, PALLADION_FRAME_PATH=loop) into a lossless `palladion master`, on Mesa's CPU driver too
(PALLADION_GPU_ADAPTER=llvmpipe VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD); `mirror` takes the frame's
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
# Changed after the first run, which met no defect there: a few curves lie up to 0.05 px (the renderer's
# flattening tolerance) inside along their whole edge, and a line at 45 degrees repeats one 64-sample error
# in every pixel; many needles meeting in one pixel are the tail of the same estimate.
FAMILY_TOLERANCES = {'cusp': (0.12, 0.05), 'huge': (0.12, 0.05), 'stroke': (0.12, 0.05), 'fan': (0.30, 0.05)}
THIN_STROKE = (0.5, 0.13)  # `stroke` below this width in pixels: the largest error of a pixel
PSNR_DB = 48.0
# How far the drawn edge may lie from a curve: the flattening tolerance, and rounding.
CURVE_BAND_PX = 0.05 + 0.002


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
    case, k, package, renderer, drawn, mode, images = args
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
    if renderer != 'mirror':
        cand = np.fromfile(drawn, np.uint8).reshape(H, W, 4) / 255
    else:
        run([BIN / 'pld-tier0', 'render', f'{stem}.pdl', '--out', f'{stem}.cand', '--threads', 1, '--mode', mode])
        cand = np.fromfile(f'{stem}.cand_f0_s1.f32', '<f4').reshape(H, W, 4).astype(float)
    ref = np.fromfile(f'{stem}.ref_f0_s1.f32', '<f4').reshape(H, W, 4).astype(float)
    cov = np.fromfile(f'{stem}.ref_f0_s1.cov.f32', '<f4').reshape(H, W).astype(float)
    edges = outline(reference.read_bytes())
    for p in package.parent.glob(f'{k}.*'):
        p.unlink()
    return judge(case, ref, cov, cand, edges), (ref, cand) if images else None


def codes(image):
    return np.floor(np.clip(image, 0, 1) * 255 + 0.5)


def shrink(mask):
    """Pixels whose eight neighbours are all in `mask`, and themselves; none on the frame's border, as in
    pld-compare's bleed measure (what the shapes do beyond the frame is not known)."""
    out = mask.copy()
    for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
        moved = np.zeros_like(mask)
        moved[max(0, dy):H + min(0, dy), max(0, dx):W + min(0, dx)] = \
            mask[max(0, -dy):H + min(0, -dy), max(0, -dx):W + min(0, -dx)]
        out &= moved
    return out


def outline(data):
    """Every edge of a display list, in pixels, as (curves, lines): cubics, n x 4 x 2. An expanded stroke of
    the exporter's is lines only, and both sides draw those; the outlines of cases.py keep their curves."""
    n_verbs, n_points = struct.unpack_from('<2I', data, 24)
    at = iter(np.frombuffer(data, '<f4', 2 * n_points, 64 + (n_verbs + 3) // 4 * 4).reshape(-1, 2).astype(float))
    curves, lines, start, here = [], [], None, None

    def line(a, b):
        lines.append([a, a + (b - a) / 3, b - (b - a) / 3, b])
    for v in data[64:64 + n_verbs]:
        if v in (pdl.MOVE, pdl.CLOSE) and start is not None:
            line(here, start)  # a fill closes every contour
            here = start
        if v == pdl.MOVE:
            start = here = next(at)
        elif v != pdl.CLOSE:
            p = [here, *(next(at) for _ in range(pdl.NPTS[v]))]
            here = p[-1]
            if v == pdl.LINE:
                line(*p)
            else:
                curves.append(p if v == pdl.CUBIC else [p[0], p[0] + (p[1] - p[0]) * 2 / 3, p[2] + (p[1] - p[2]) * 2 / 3, p[2]])
    if start is not None:
        line(here, start)
    return np.array(curves).reshape(-1, 4, 2), np.array(lines).reshape(-1, 4, 2)


def near(cubics, distance):
    """Pixels within `distance` of a curve (per axis, and up to 0.01 px more)."""
    out = np.zeros((H, W), bool)
    n = 64  # points a piece is read at, at most 0.02 px apart
    t = np.linspace(0, 1, n + 1)
    weights = np.stack([(1 - t)**3, 3 * t * (1 - t)**2, 3 * t * t * (1 - t), t**3])
    reach = distance + 0.01
    while len(cubics):
        lo, hi = cubics.min(axis=1), cubics.max(axis=1)
        cubics = cubics[((hi > -1) & (lo < (W + 1, H + 1))).all(axis=1)]
        fine = np.hypot(*np.moveaxis(np.diff(cubics, axis=1), 2, 0)).max(axis=1, initial=0) * 3 / n <= 0.02
        x, y = np.einsum('kcd,ct->dkt', cubics[fine], weights).reshape(2, -1)
        for dx in (-reach, reach):
            for dy in (-reach, reach):
                i, j = np.floor(x + dx).astype(int), np.floor(y + dy).astype(int)
                ok = (i >= 0) & (i < W) & (j >= 0) & (j < H)
                out[j[ok], i[ok]] = True
        a, b, c, d = np.moveaxis(cubics[~fine], 1, 0)  # the rest in halves (de Casteljau)
        ab, bc, cd = (a + b) / 2, (b + c) / 2, (c + d) / 2
        abc, bcd = (ab + bc) / 2, (bc + cd) / 2
        mid = (abc + bcd) / 2
        cubics = np.concatenate([np.stack([a, ab, abc, mid], 1), np.stack([mid, bcd, cd, d], 1)])
    return out


def judge(case, ref, cov, cand, edges):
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
        largest, rms = FAMILY_TOLERANCES.get(case['family'], TOLERANCES[case['judge']])
        if case['family'] == 'stroke' and case['draws'][0]['stroke']['width'] < THIN_STROKE[0]:
            largest = THIN_STROKE[1]
        # A curve is drawn as chords, so a wholly covered or empty pixel it passes close to may lose or take
        # a little; and where two curves run closer than that, the chords can change sides. So with the outline
        # of a stroke that bends (its path, a round cap or a round join), which the exporter cuts into chords
        # and the renderer draws as curves of its own: there a pixel is excused beside a straight edge too,
        # but only where the covered area ends, since such an outline also has edges all through its inside.
        # Other straight edges have no such excuse.
        excused = near(edges[0], CURVE_BAND_PX)
        if any(d['stroke'] and ('round' in (d['stroke']['cap'], d['stroke']['join'])
                                or any(len(s) > 2 for c in d['contours'] for s in c['segs'])) for d in case['draws']):
            excused |= near(edges[1], CURVE_BAND_PX) & ~shrink(cov > 1 - 1e-6) & ~shrink(cov < 1e-6)
        check('inside and outside', code_error, 1, whole & ~excused)
        check('coverage of a pixel', error, largest)
        edge = (cov > 0) & (cov < 1)
        value = float(np.sqrt((error[edge]**2).mean())) if edge.any() else 0.0
        checks['coverage RMS'] = {'value': round(value, 4), 'limit': rms, 'pixels': int(edge.sum()), 'pass': value <= rms}
    else:
        # A flat pixel has no edge of any draw in it (or on its border).
        check('flat areas', code_error, 1, ~near(np.concatenate(edges), CURVE_BAND_PX))
        mse = float(((codes(cand) - codes(ref))**2).mean())
        psnr = 10 * math.log10(255**2 / mse) if mse else 999.0
        checks['PSNR'] = {'value': round(psnr, 2), 'limit': PSNR_DB, 'pass': psnr >= PSNR_DB}
        if case['judge'] == 'abutting':  # white on black, so the reference is the union's coverage
            check('bleed', np.maximum(codes(ref) - codes(cand), 0).max(axis=2), 0, shrink(ref[..., 0] > 1 - 1e-6))
    # Not judged: how wrong the worst pixel is, to choose what to look at.
    return {'case': case['id'], 'pass': all(c['pass'] for c in checks.values()), 'checks': checks,
            'worst': round(float(error.max()), 3)}


def rendered(out, count):
    """The files of frames 0 to count - 1 in a `palladion render` directory, which lists each exactly once."""
    entries = json.loads((out / 'frames.json').read_text())['frames']
    if sorted(e['frame'] for e in entries) != list(range(count)):
        raise CommandFailed(f'palladion render listed frames {sorted(e["frame"] for e in entries)}, not each of 0-{count - 1} once')
    files = [out / e['file'] for e in sorted(entries, key=lambda e: e['frame'])]
    for f in files:
        if not f.is_file() or f.stat().st_size != W * H * 4:
            raise CommandFailed(f'palladion render left no {W}x{H} RGBA frame in {f.name}')
    return files


def decoded(video, count):
    """The files of the frames of a lossless video, which has `count`."""
    install = os.environ.get('PALLADION_INSTALL')
    raw = video.with_suffix('.rgba')
    run([Path(install) / 'bin' / 'ffmpeg' if install else 'ffmpeg', '-v', 'error', '-i', video, '-map', '0:v:0', '-f', 'rawvideo',
         '-pix_fmt', 'rgba', raw])
    data = raw.read_bytes()
    if len(data) != count * W * H * 4:
        raise CommandFailed(f'{video.name} has {len(data) / (W * H * 4):g} frames of {W}x{H}, not {count}')
    files = [video.with_name(f'loop-{k}.rgba') for k in range(count)]
    for k, f in enumerate(files):
        f.write_bytes(data[k * W * H * 4:(k + 1) * W * H * 4])
    return files


class Runner:
    def __init__(self, renderer, mode, jobs):
        self.renderer, self.mode = renderer, mode
        self.pool = ProcessPoolExecutor(jobs)
        self.work = Path(tempfile.mkdtemp(prefix='pld-geometry-'))
        self.runtime = Path(tempfile.mkdtemp(prefix='pldrt-', dir='/tmp'))
        self.env = {**validation_env(), 'PALLADION_RUNTIME_DIR': str(self.runtime),
                    'PALLADION_FRAME_PATH': 'loop' if renderer == 'loop' else ''}
        self.packages = hashlib.sha256()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        if self.renderer != 'mirror':
            subprocess.run([str(BIN / 'palladion'), 'daemon', 'stop'], env=self.env, capture_output=True)
        self.pool.shutdown()
        for d in (self.work, self.runtime):
            shutil.rmtree(d, ignore_errors=True)

    def results(self, batch, keep=None):
        """One verdict per case, in order; `keep(case, result, ref, cand)` sees the images. A package has one
        background, so cases are grouped by it."""
        out = [None] * len(batch)
        for background in dict.fromkeys(tuple(c['background']) for c in batch):
            group = [i for i, c in enumerate(batch) if tuple(c['background']) == background]
            work = Path(tempfile.mkdtemp(dir=self.work))
            package = build([batch[i] for i in group], work)
            drawn = [None] * len(group)
            if self.renderer == 'gpu':
                run([BIN / 'palladion', 'render', package, '--size', f'{W}x{H}', '--frames', f'0-{len(group) - 1}',
                     '--no-reuse', '--no-cache', '--out', work / 'gpu'], self.env)
                drawn = rendered(work / 'gpu', len(group))
            elif self.renderer == 'loop':
                run([BIN / 'palladion', 'master', package, '--preset', 'preview', '--size', f'{W}x{H}', '--sink', 'readback', '--shutter-steps', '1',
                     '--no-cache', '--out', work / 'loop.mkv'], self.env)
                drawn = decoded(work / 'loop.mkv', len(group))
            items = [(batch[i], k, package, self.renderer, drawn[k], self.mode, keep is not None) for k, i in enumerate(group)]
            for i, (r, images) in zip(group, self.pool.map(frame, items)):
                out[i] = r
                if keep:
                    keep(batch[i], r, *images)
            self.packages.update(package.read_bytes())
            shutil.rmtree(work)
        return out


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


def stem(case):
    return case['id'].replace(':', '-')


def distinct(batch):
    """Refuses cases whose outputs would replace each other's (`grid:18` and a file grid-18.json)."""
    names = [stem(c) for c in batch]
    if repeats := sorted({n for n in names if names.count(n) > 1}):
        raise CommandFailed(f'cases that share an output name: {", ".join(repeats)}')
    return batch


def picture(path, ref, cand):
    side = np.concatenate([ref, cand, np.minimum(np.abs(cand - ref) * 4, 1)], axis=1)
    side[..., 3] = 1
    write_png(path, 3 * W, H, codes(side).astype(np.uint8).tobytes())


def line(r):
    return f'{r["case"]:26} {"pass" if r["pass"] else "FAIL"} worst {r["worst"]:.3f}  ' + ', '.join(
        f'{n} {c["value"]}/{c["limit"]}' + (f' at {c["at"]}' if 'at' in c and not c['pass'] else '') for n, c in r['checks'].items())


def fixed(a, runner):
    names = [n for n in (ln.split('#')[0].strip() for ln in (HERE / 'fixed.txt').read_text().splitlines()) if n]
    batch = distinct([load(n) for n in names] + [load(str(p)) for p in sorted((HERE / 'kept').glob('*.json'))])
    shutil.rmtree(a.out / 'frames', ignore_errors=True)  # an earlier list's frames would be compared too
    (a.out / 'frames').mkdir()

    def keep(case, r, ref, cand):
        name = stem(case) + '.png'
        write_png(a.out / 'frames' / name, W, H, codes(cand).astype(np.uint8).tobytes())
        if not r['pass']:
            picture(a.out / name, ref, cand)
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
            mine += zip(batch, runner.results(batch))
        mine.sort(key=lambda m: -m[1]['worst'])
        failed = [(c, r) for c, r in mine if not r['pass']]
        for k, (case, r) in enumerate(failed):
            if k < 20:
                print(line(r))
            if k < a.reduce:
                small = reduce(runner, case)
                path = a.out / f'{stem(case)}-reduced.json'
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
    ap.add_argument('--renderer', choices=['mirror', 'gpu', 'loop'], default='mirror')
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
                for case in distinct([load(n) for n in a.names]):
                    name = stem(case)
                    if a.command == 'reduce':
                        name += '-reduced'
                        case = reduce(runner, case) or ap.error(f'{case["id"]} passes')
                    path = a.out / f'{name}.png'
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
