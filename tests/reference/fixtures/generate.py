#!/usr/bin/env python3
"""Generators for S1's Tier-0 fixtures F-abut-white, F-abut-color, F-axis and F-coverage.

usage: generate.py --out DIR [NAME ...]      (default: all of them)

Writes DIR/<NAME>.pdl (PDL v1, ../PDL-FORMAT.md) and DIR/<NAME>.json (what the fixture is,
for people; never needed to render). Each fixture is 1920 x 1080 units, black background,
4 frames, every draw in group 1; render at scale 1 for 1080p and 2 for 4K.

The first three are byte-identical to the files S1 measured (spike/s1 spikes/s1/data/, built by
spikes/s1/workloads/src/fixtures.rs), so S1's figures and C1 FD15's tolerances apply to them
unchanged. Every file is the same on every host: arithmetic is IEEE double with no fused
multiply-add, transcendental functions come from detmath, and test_fixtures.py pins each
file's SHA-256.

F-coverage is not S1's file. S1 set its text line in a GPL-licensed face, whose outlines are
never committed (CLAUDE.md); here the same line is set in New Computer Modern Italic, under the
GUST Font License, and its outlines come from f_coverage_glyphs.json (see
F-COVERAGE-GLYPHS-NOTICE.txt). Its shapes are S1's, byte for byte.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import detmath  # noqa: E402
from pdl import Affine, DisplayList, Path, f32, pt  # noqa: E402

W, H = 1920.0, 1080.0
CX, CY = W / 2.0, H / 2.0
TAU = 6.283185307179586
FRAC_PI_2 = 1.5707963267948966
NAMES = ('F-abut-white', 'F-abut-color', 'F-axis', 'F-coverage')
WHITE = (255, 255, 255, 255)


class Rng:
    """SplitMix64, as S1's builder."""

    def __init__(self, seed):
        self.s = seed

    def next_u64(self):
        self.s = (self.s + 0x9E3779B97F4A7C15) & 0xFFFFFFFFFFFFFFFF
        z = self.s
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & 0xFFFFFFFFFFFFFFFF
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & 0xFFFFFFFFFFFFFFFF
        return z ^ (z >> 31)

    def f(self):
        return (self.next_u64() >> 11) / 9007199254740992.0

    def range(self, a, b):
        return a + (b - a) * self.f()

    def saturated(self):
        h = self.f() * 360.0
        s = self.range(0.65, 1.0)
        v = self.range(0.75, 1.0)
        return hsv(h, s, v) + (255,)


def _round_half_away(x):
    import math
    r = math.floor(x)
    return r + 1 if x - r >= 0.5 else r


def hsv(h, s, v):
    import math
    c = v * s
    hp = math.fmod(h, 360.0) / 60.0
    x = c * (1.0 - abs(math.fmod(hp, 2.0) - 1.0))
    r, g, b = [(c, x, 0.0), (x, c, 0.0), (0.0, c, x), (0.0, x, c), (x, 0.0, c), (c, 0.0, x)][min(int(hp), 5)]
    m = v - c
    q = lambda t: int(min(max(_round_half_away((t + m) * 255.0), 0), 255))  # noqa: E731
    return (q(r), q(g), q(b))


def rotate_deg(deg):
    return Affine.rotate_deg(deg, detmath.sin, detmath.cos)


def fixture_frame(fr):
    if fr == 0:
        return Affine()
    if fr == 1:
        return Affine.translate(0.37, 0.61)
    if fr == 2:
        return Affine.about(rotate_deg(7.0), CX, CY)
    return Affine.about(Affine.scale(1.13), CX, CY)


def axis_frame(fr):
    if fr == 0:
        return Affine()
    if fr == 1:
        return Affine.translate(0.37, 0.61)
    if fr == 2:
        return Affine.translate(0.29, -0.41).mul(Affine.about(Affine.scale(1.07), CX, CY))
    return Affine.translate(-0.17, 0.23).mul(Affine.about(Affine.scale(1.13, 0.91), CX, CY))


FRAMES_NOTE = ('group 1 per frame: f0 identity; f1 translate(0.37, 0.61); f2 rotate 7 deg about (960, 540); '
               'f3 scale 1.13 about (960, 540)')


def new_dl():
    return DisplayList(W, H, 60.0, 4, (0, 0, 0, 255))


def polyline(points, closed):
    p = Path()
    for i, (x, y) in enumerate(points):
        (p.move_to if i == 0 else p.line_to)(pt(x, y))
    if closed:
        p.close()
    return p


def rect(x0, y0, x1, y1):
    return polyline([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], True)


def circle(cx, cy, r):
    p = Path()
    p.move_to(pt(cx + r, cy))
    a0, a1 = 0.0, TAU
    import math
    n = max(math.ceil(abs(a1 - a0) / FRAC_PI_2 - 1e-9), 1)
    da = (a1 - a0) / n
    k = 4.0 / 3.0 * detmath.tan(da / 4.0)
    for i in range(n):
        t0 = a0 + da * i
        t1 = t0 + da
        s0, c0 = detmath.sin(t0), detmath.cos(t0)
        s1, c1 = detmath.sin(t1), detmath.cos(t1)
        p.cubic_to(pt(cx + r * (c0 - k * s0), cy + r * (s0 + k * c0)),
                   pt(cx + r * (c1 + k * s1), cy + r * (s1 - k * c1)),
                   pt(cx + r * c1, cy + r * s1))
    p.close()
    return p


# ---------------------------------------------------------------- F-abut

def wedges(cx, cy, r, n, a0):
    c = pt(cx, cy)
    th = [a0 + TAU * k / n for k in range(n + 1)]
    pts = [pt(cx + r * detmath.cos(th[k]), cy + r * detmath.sin(th[k])) for k in range(n)]

    def arc(k):
        t0, t1 = th[k], th[k + 1]
        kk = 4.0 / 3.0 * detmath.tan((t1 - t0) / 4.0)
        s0, c0 = detmath.sin(t0), detmath.cos(t0)
        s1, c1 = detmath.sin(t1), detmath.cos(t1)
        return (pt(cx + r * (c0 - kk * s0), cy + r * (s0 + kk * c0)),
                pt(cx + r * (c1 + kk * s1), cy + r * (s1 - kk * c1)), pts[(k + 1) % n])

    shapes, union = [], Path()
    union.move_to(pts[0])
    for k in range(n):
        p = Path()
        p.move_to(c)
        p.line_to(pts[k])
        c1, c2, e = arc(k)
        p.cubic_to(c1, c2, e)
        p.line_to(c)
        p.close()
        shapes.append(p)
        union.cubic_to(c1, c2, e)
    union.close()
    return shapes


def mesh(x0, y0, x1, y1, nx, ny, rng):
    dx, dy = (x1 - x0) / nx, (y1 - y0) / ny
    v = [None] * ((nx + 1) * (ny + 1))
    for j in range(ny + 1):
        for i in range(nx + 1):
            x = x0 + dx * i
            y = y0 + dy * j
            if 0 < i < nx:
                x += rng.range(-0.3, 0.3) * dx
            if 0 < j < ny:
                y += rng.range(-0.3, 0.3) * dy
            v[j * (nx + 1) + i] = pt(x, y)
    at = lambda i, j: v[j * (nx + 1) + i]  # noqa: E731

    def tri(a, b, c):
        p = Path()
        p.move_to(a)
        p.line_to(b)
        p.line_to(c)
        p.close()
        return p

    shapes = []
    for j in range(ny):
        for i in range(nx):
            a, b, c, d = at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)
            if rng.f() < 0.5:
                shapes += [tri(a, b, c), tri(a, c, d)]
            else:
                shapes += [tri(a, b, d), tri(b, c, d)]
    return shapes


def bands(x0, y0, x1, y1, nb, rng):
    segs = 8
    h = (x1 - x0) / segs
    sp = (y1 - y0) / nb
    curves = []
    for i in range(nb + 1):
        base = y0 + sp * i
        ph1 = rng.range(0.0, 6.3)
        ph2 = rng.range(0.0, 6.3)
        a1, a2 = 0.22 * sp, 0.1 * sp
        l1, l2 = (x1 - x0) / 2.3, (x1 - x0) / 5.7

        def y(x):
            return base + a1 * detmath.sin(TAU * x / l1 + ph1) + a2 * detmath.sin(TAU * x / l2 + ph2)

        def dy(x):
            return (a1 * TAU / l1 * detmath.cos(TAU * x / l1 + ph1)
                    + a2 * TAU / l2 * detmath.cos(TAU * x / l2 + ph2))

        knots = []
        for k in range(segs + 1):
            x = x0 + h * k
            knots.append((x, y(x), dy(x)))
        pts = [pt(k[0], k[1]) for k in knots]
        c = []
        for k in range(segs):
            xa, ya, da = knots[k]
            xb, yb, db = knots[k + 1]
            c.append((pts[k], pt(xa + h / 3.0, ya + da * h / 3.0), pt(xb - h / 3.0, yb - db * h / 3.0), pts[k + 1]))
        curves.append(c)

    def band(top, bot):
        p = Path()
        p.move_to(top[0][0])
        for s in top:
            p.cubic_to(s[1], s[2], s[3])
        p.line_to(bot[-1][3])
        for s in reversed(bot):
            p.cubic_to(s[2], s[1], s[0])
        p.close()
        return p

    return [band(curves[i], curves[i + 1]) for i in range(nb)]


def voronoi(x0, y0, x1, y1, rng):
    gx, gy = 20, 15
    seeds = []
    for j in range(gy):
        for i in range(gx):
            sx = x0 + (x1 - x0) * (i + rng.range(0.1, 0.9)) / gx
            sy = y0 + (y1 - y0) * (j + rng.range(0.1, 0.9)) / gy
            seeds.append((sx, sy))
    boxp = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    cells = []
    for i, si in enumerate(seeds):
        poly = list(boxp)
        for j, sj in enumerate(seeds):
            if i == j or ((si[0] - sj[0]) * (si[0] - sj[0]) + (si[1] - sj[1]) * (si[1] - sj[1])) > 200.0 * 200.0:
                continue
            a, b = sj[0] - si[0], sj[1] - si[1]
            c = a * (si[0] + sj[0]) / 2.0 + b * (si[1] + sj[1]) / 2.0
            out = []
            for k in range(len(poly)):
                p, q = poly[k], poly[(k + 1) % len(poly)]
                ip, iq = a * p[0] + b * p[1] <= c, a * q[0] + b * q[1] <= c
                if ip:
                    out.append(p)
                if ip != iq:
                    t = (c - a * p[0] - b * p[1]) / (a * (q[0] - p[0]) + b * (q[1] - p[1]))
                    out.append((p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1])))
            poly = out
        cells.append(poly)
    canon = []

    def find(p):
        for k, q in enumerate(canon):
            if abs(p[0] - q[0]) < 1e-6 and abs(p[1] - q[1]) < 1e-6:
                return k
        canon.append(p)
        return len(canon) - 1

    idx = []
    for cell in cells:
        v = []
        for p in cell:
            k = find(p)
            if not v or v[-1] != k:
                v.append(k)
        while len(v) > 1 and v[0] == v[-1]:
            v.pop()
        idx.append(v)
    vf = [pt(*p) for p in canon]
    shapes = []
    for v in idx:
        if len(v) >= 3:
            p = Path()
            p.move_to(vf[v[0]])
            for k in v[1:]:
                p.line_to(vf[k])
            p.close()
            shapes.append(p)
    return shapes


def abut(color):
    rng = Rng(0x5151AB07)
    quads = [
        ('a_wedges', wedges(480.0, 270.0, 230.0, 97, 0.1)),
        ('b_mesh', mesh(1020.0, 50.0, 1860.0, 490.0, 24, 14, rng)),
        ('c_bands', bands(60.0, 590.0, 900.0, 1030.0, 18, rng)),
        ('d_voronoi', voronoi(1020.0, 590.0, 1860.0, 1030.0, rng)),
    ]
    dl = new_dl()
    g = dl.add_group(lambda fr: (fixture_frame(fr), 1.0))
    crng = Rng(0xC0100E5)
    for _name, shapes in quads:
        for s in shapes:
            dl.draw(s, crng.saturated() if color else WHITE, g)
    meta = {
        'purpose': ('conflation fixture, random saturated opaque colours (seed 0xC0100E5)' if color else
                    'conflation fixture: opaque white on black; any value below 255 strictly inside the union '
                    'of the abutting shapes is conflation bleed'),
        'quadrants': {
            'a_wedges': 'disc r=230 split into 97 wedges (shared straight radial edges, outer arc one cubic per wedge)',
            'b_mesh': 'jittered 24x14 quad mesh split into 672 triangles (shared straight edges at arbitrary angles)',
            'c_bands': '18 horizontal bands between wavy cubic curves (shared curved edges, reversed traversal)',
            'd_voronoi': 'Voronoi diagram of 300 seeded points clipped to a box',
        },
        'shared_edges': 'shared edges use bit-identical float32 endpoints and control points, traversed in reverse',
        'interior': 'the union interior for the bleed measure is where the sum of the draws\' exact coverages is 1 '
                    '(pld-exact --coverage), eroded by 1 pixel',
        'frames': FRAMES_NOTE,
    }
    return dl, meta


# ---------------------------------------------------------------- F-axis

def axis():
    rng = Rng(0xA815)
    dl = new_dl()
    g = dl.add_group(lambda fr: (axis_frame(fr), 1.0))

    def add(x0, y0, x1, y1, rgba):
        p = Path()
        p.move_to((x0, y0))
        p.line_to((x1, y0))
        p.line_to((x1, y1))
        p.line_to((x0, y1))
        p.close()
        dl.draw(p, rgba, g)

    xs = [80.0]
    while xs[-1] < 820.0:
        xs.append(xs[-1] + rng.range(17.0, 90.0))
    ys = [80.0]
    while ys[-1] < 640.0:
        ys.append(ys[-1] + rng.range(13.0, 80.0))
    xs = [f32(v + rng.range(0.05, 0.95)) for v in xs]
    ys = [f32(v + rng.range(0.05, 0.95)) for v in ys]
    for j in range(len(ys) - 1):
        for i in range(len(xs) - 1):
            add(xs[i], ys[j], xs[i + 1], ys[j + 1], rng.saturated())
    widths = [0.1, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.25, 2.5,
              2.75, 3.0]
    x = 960.5
    for k, w in enumerate(widths):
        x0 = x + rng.range(0.0, 1.0)
        y0 = 80.0 + rng.range(0.0, 1.0) + (k % 3) * 7.0
        x1 = x0 + w
        y1 = y0 + 250.0 + rng.range(0.0, 50.0)
        add(f32(x0), f32(y0), f32(x1), f32(y1), WHITE)
        x += w + 9.0
    y = 400.5
    for k, w in enumerate(widths):
        y0 = y + rng.range(0.0, 1.0)
        x0 = 960.0 + rng.range(0.0, 1.0) + (k % 3) * 7.0
        x1 = x0 + 300.0 + rng.range(0.0, 60.0)
        add(f32(x0), f32(y0), f32(x1), f32(y0 + w), WHITE)
        y += w + 9.0
    for k in range(40):
        w = rng.range(0.1, 3.0)
        x0 = 1450.0 + (k % 10) * 40.0 + rng.range(0.0, 1.0)
        y0 = 90.0 + (k // 10) * 130.0 + rng.range(0.0, 1.0)
        c = rng.saturated()
        if k % 2 == 0:
            add(f32(x0), f32(y0), f32(x0 + w), f32(y0 + 100.0), c)
        else:
            add(f32(x0), f32(y0), f32(x0 + 30.0), f32(y0 + w), c)
    for k in range(8):
        x0 = 300.0 + k * 140.0 + rng.range(0.0, 1.0)
        y0 = 760.0 + (k % 3) * 60.0 + rng.range(0.0, 1.0)
        c = rng.saturated()[:3] + ((96, 128, 160, 200)[k % 4],)
        x1 = x0 + 230.0 + rng.range(0.0, 1.0)
        y1 = y0 + 160.0 + rng.range(0.0, 1.0)
        add(f32(x0), f32(y0), f32(x1), f32(y1), c)
    meta = {
        'purpose': ('axis-aligned rectangles with exactly computable area: a grid of abutting rectangles with '
                    'random fractional shared boundaries, isolated thin rectangles 0.1-3 units, overlapping '
                    'translucent rectangles'),
        'path_shape': 'every path is MoveTo (x0,y0), LineTo (x1,y0), LineTo (x1,y1), LineTo (x0,y1), Close',
        'frames': ('group 1 per frame (axis-aligned only): f0 identity; f1 translate(0.37, 0.61); '
                   'f2 translate(0.29, -0.41) * scale 1.07 about (960, 540); '
                   'f3 translate(-0.17, 0.23) * scale (1.13, 0.91) about (960, 540)'),
    }
    return dl, meta


# ---------------------------------------------------------------- F-coverage

def _bits_f32(u):
    import struct
    return struct.unpack('<f', struct.pack('<I', u))[0]


def load_glyphs():
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, 'f_coverage_glyphs.json')) as fh:
        doc = json.load(fh)
    out = []
    for gl in doc['glyphs']:
        p = Path()
        p.verbs = [int(c) for c in gl['verbs']]
        b = gl['points']
        p.points = [(_bits_f32(b[i]), _bits_f32(b[i + 1])) for i in range(0, len(b), 2)]
        out.append((p, tuple(_bits_f32(u) for u in gl['local'])))
    return out


def coverage():
    dl = new_dl()
    g = dl.add_group(lambda fr: (fixture_frame(fr), 1.0))
    rng = Rng(0xC0FE)
    items = []  # (path, local f32 matrix, kind)
    cell, cols, x_org, y_org = 44.0, 40, 40.0, 30.0
    for k in range(360):
        col, row = k % cols, k // cols
        cx = x_org + cell * (col + 0.5) + rng.range(-0.5, 0.5)
        cy = y_org + cell * (row + 0.5) + rng.range(-0.5, 0.5)
        if k < 180:
            ang, shape = float(k), [(-18.0, -1.25), (18.0, -1.25), (18.0, 1.25), (-18.0, 1.25)]
        else:
            ang, shape = (k - 180) + 0.5, [(-18.0, -4.0), (18.0, 0.0), (-18.0, 4.0)]
        r = ang * (3.141592653589793 / 180.0)
        s, c = detmath.sin(r), detmath.cos(r)
        poly = [(cx + c * x - s * y, cy + s * x + c * y) for x, y in shape]
        items.append((polyline(poly, True), None, 'thin_quad' if k < 180 else 'thin_triangle'))
    radii = [0.5, 0.7, 1.0, 1.4, 2.0, 2.8, 4.0, 5.6, 8.0, 11.0, 16.0, 22.0, 32.0, 45.0, 64.0, 90.0, 128.0, 200.0]
    x = 40.0
    for r in radii:
        cx = x + r + rng.range(0.0, 1.0)
        cy = 680.0 + rng.range(0.0, 1.0)
        items.append((circle(cx, cy, r), None, 'circle'))
        x = cx + r + 14.0
    assert x < W - 20.0
    for p, local in load_glyphs():
        items.append((p, local, 'glyph'))
    # every pair of items at least 2 units apart (conservative control-point boxes), so each
    # pixel's coverage belongs to one path
    boxes = []
    for p, m, _ in items:
        a = Affine(m if m is not None else (1.0, 0.0, 0.0, 1.0, 0.0, 0.0))
        q = [a.apply(x, y) for x, y in p.points]
        boxes.append((min(v[0] for v in q), min(v[1] for v in q), max(v[0] for v in q), max(v[1] for v in q)))
    order = sorted(range(len(boxes)), key=lambda i: boxes[i][0])
    for n, i in enumerate(order):
        for j in order[n + 1:]:
            if boxes[j][0] - boxes[i][2] >= 2.0:
                break
            a, b = boxes[i], boxes[j]
            sep = max(b[0] - a[2], a[0] - b[2], b[1] - a[3], a[1] - b[3])
            assert sep >= 2.0, f'F-coverage: items {i} and {j} are {sep:.2f} apart'
    for p, m, _ in items:
        dl.draw(p, WHITE, g, local=m)
    meta = {
        'purpose': ('single-path coverage calibration: isolated opaque white shapes on black, no two within 2 '
                    'units, so every pixel\'s coverage belongs to one path and the rendered value is the coverage'),
        'content': {
            'thin_quads': '180 rectangles 36 x 2.5 rotated at every whole degree 0..179, random sub-pixel offsets',
            'thin_triangles': '180 isosceles triangles (36 long, base 8) at every degree + 0.5',
            'circles': f'{len(radii)} circles, radii {radii}, 4 cubics per circle',
            'text': ('48 glyph paths: "Sphinx of black quartz, judge my vow. 0123456789 (Typst)" set by '
                     'Typst 0.15.1 in New Computer Modern Italic (GUST Font License), 34 units, tracking '
                     '0.16 em (f_coverage_glyphs.json)'),
        },
        'frames': FRAMES_NOTE,
    }
    return dl, meta


BUILDERS = {
    'F-abut-white': lambda: abut(False),
    'F-abut-color': lambda: abut(True),
    'F-axis': axis,
    'F-coverage': coverage,
}


def build(name):
    """(PDL bytes, sidecar dict) of one fixture."""
    dl, meta = BUILDERS[name]()
    side = {'name': name, 'format': 'PDL v1 (tests/reference/PDL-FORMAT.md)',
            'canvas': [W, H], 'frames': dl.frame_count, 'background_rgba': list(dl.background),
            'render_scales': {'1080p': 1, '4K': 2}, 'draws': len(dl.nodes), 'groups': 'all draws use group 1'}
    side.update(meta)
    return dl.to_bytes(), side


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--out', required=True)
    ap.add_argument('names', nargs='*', metavar='NAME')
    o = ap.parse_args(argv)
    names = o.names or list(NAMES)
    for n in names:
        if n not in BUILDERS:
            ap.error(f'unknown fixture {n}; known: {", ".join(NAMES)}')
    os.makedirs(o.out, exist_ok=True)
    for n in names:
        data, side = build(n)
        for ext, content, mode in (('.pdl', data, 'wb'), ('.json', json.dumps(side, indent=1) + '\n', 'w')):
            tmp = os.path.join(o.out, f'.{n}{ext}.tmp')
            with open(tmp, mode) as fh:
                fh.write(content)
            os.replace(tmp, os.path.join(o.out, n + ext))
        print(f'{n}: {len(data)} bytes, {side["draws"]} draws')
    return 0


if __name__ == '__main__':
    sys.exit(main())
