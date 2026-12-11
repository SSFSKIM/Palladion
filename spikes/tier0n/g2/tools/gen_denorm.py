"""The denormal rules' test inputs (src/denorm.h; notes/g2.md "Denormals on Metal").

  python3 gen_denorm.py directed OUT.pdl
  python3 gen_denorm.py fuzz OUT.pdl [SEED] [FRAMES]

Four kinds of draw, each placed so that an executor that flushes float32 denormals (Apple GPUs) and one that keeps
them (the CPU, NVIDIA) draw different pixels unless both apply the two rules:
  A  a denormal transform entry over huge local coordinates (rule 1): the entry times the coordinate is a few px;
  B  denormal path points under a scale of 2^126 (rule 1): each such point sits up to 1 px (2 at 4K) off its flush;
  C  curves whose two endpoints have device x (or, Cy, y) that is a computed denormal (normal inputs, the product
     denormal) and whose other coordinate orders them the other way (rule 2): the raw comparison and the flushed one
     pick opposite directions, and a long curve then snaps some interior points differently;
  D  the same with endpoints in 2^-126 .. 2^-99 px, on both sides of rule 2's 2^-100 at both scales (each executor's
     threshold must be the same: below it compares as 0).
`directed` is one frame of each, at fixed values; `fuzz` draws a random share of them (and plain shapes) with random
magnitudes across the band in every frame (group transforms vary per frame; seeded).
"""
import random
import sys

import os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import pdl  # noqa: E402

TWO = 2.0


def p2(e):
    return TWO ** e


def rect(x0, y0, x1, y1):
    return pdl.Path([pdl.MOVE, pdl.LINE, pdl.LINE, pdl.LINE, pdl.CLOSE], [(x0, y0), (x1, y0), (x1, y1), (x0, y1)])


def poly(pts):
    return pdl.Path([pdl.MOVE] + [pdl.LINE] * (len(pts) - 1) + [pdl.CLOSE], list(pts))


def dshape(f, c1, c2, r, quad=False):
    """A closed D: a curve from f to r through the control points, closed by the chord r -> f."""
    if quad:
        return pdl.Path([pdl.MOVE, pdl.QUAD, pdl.CLOSE], [f, c1, r])
    return pdl.Path([pdl.MOVE, pdl.CUBIC, pdl.CLOSE], [f, c1, c2, r])


class Builder:
    def __init__(self, frames):
        self.dl = pdl.DisplayList(width=1920.0, height=1080.0, fps=60.0, frame_count=frames, background=(20, 20, 28, 255))
        self.groups = []  # per group: per frame (m6, opacity)
        self.rng = random.Random(1)

    def group(self, per_frame):
        self.groups.append(per_frame)
        return len(self.groups) - 1

    def draw(self, path, g, rgba, rule=0):
        self.dl.paths.append(path)
        self.dl.paints.append(pdl.Paint(rgba=rgba))
        self.dl.nodes.append(pdl.Node(pdl.DRAW, path=len(self.dl.paths) - 1, paint=len(self.dl.paints) - 1,
                                      fill_rule=rule, group=g))

    def write(self, out):
        n = self.dl.frame_count
        self.dl.n_groups = len(self.groups)
        self.dl.groups = [[self.groups[g][f] for g in range(len(self.groups))] for f in range(n)]
        pdl.write(self.dl, out)


# local coordinates for kind C/D: device x = 2^-64 * local x (the group's a); curves bulge to ~1000 px
A_CD = p2(-64)


def kind_a(b, g, y, den, e):
    """A bar whose width is den * 1.5 * 2^127 (den a denormal transform entry, set by the group)."""
    b.draw(rect(0.0, 0.0, 1.5 * p2(127), 120.0), g, (230, 120, 40, 255))


def kind_b(b, g, cx, cy, s, rng=None):
    """A polygon under scale 2^126 whose vertices have sub-pixel (denormal) components."""
    u = p2(-126)
    d = [0.7, 0.3, 0.55, 0.9, 0.15]
    pts = [(0.0, 0.0), (s * u, d[0] * u), (s * u, s * 0.6 * u), (d[1] * u, s * u), (d[2] * u, d[3] * u)]
    b.draw(poly([(x + cx * u, y + cy * u) for x, y in pts]), g, (60, 200, 120, 200))


def kind_c(b, g, y_hi, y_lo, k1, k2, axis_y=False, quad=False, sign=1.0, rgba=(90, 140, 240, 255), rule=0):
    """A long curve from f to r whose endpoints' x (or y) are k * 2^-70 locally (2^-134 * k px: denormal), ordered
    against their other coordinate."""
    t1, t2 = sign * k1 * p2(-70), sign * k2 * p2(-70)
    far = 1500.0 * p2(64)
    if not axis_y:
        f, r = (t1, y_hi), (t2, y_lo)
        c1, c2 = (far, y_hi - 0.3 * (y_hi - y_lo)), (far, y_lo + 0.3 * (y_hi - y_lo))
    else:
        f, r = (y_hi, t1), (y_lo, t2)
        c1, c2 = (y_hi - 0.3 * (y_hi - y_lo), far), (y_lo + 0.3 * (y_hi - y_lo), far)
    b.draw(dshape(f, c1, c2, r, quad), g, rgba, rule)


def kind_d(b, g, y_hi, y_lo, m1, m2, rgba=(200, 80, 200, 220)):
    """As C with endpoints at m * 2^-100 px (m * 2^-36 locally): the band around rule 2's threshold."""
    far = 1500.0 * p2(64)
    f, r = (m1 * p2(-36), y_hi), (m2 * p2(-36), y_lo)
    b.draw(dshape(f, (far, y_hi - 0.3 * (y_hi - y_lo)), (far, y_lo + 0.3 * (y_hi - y_lo)), r), g, rgba)


def directed(out):
    b = Builder(1)
    # A: per denormal entry a (and one normal control), a bar at x = e
    for i, den in enumerate([0.9 * p2(-126), 0.4 * p2(-126), p2(-140), 3 * p2(-149), 1.1 * p2(-126)]):
        g = b.group([((den, 0.0, 0.0, 1.0, 100.0 + 40.0 * i + 0.37, 40.0), 1.0)])
        kind_a(b, g, 0.0, den, 0.0)
    for i, den in enumerate([0.9 * p2(-126), 0.3 * p2(-126)]):  # the same as a shear: c (x from a huge y, which
        # d = 2^-120 brings to ~190 px) and b (y from a huge x, which a brings to ~190 px)
        g = b.group([((1.0, 0.0, den, p2(-120), 340.0 + 40.0 * i, 40.0), 1.0)])
        b.draw(pdl.Path([pdl.MOVE, pdl.LINE, pdl.LINE, pdl.LINE, pdl.CLOSE],
                        [(0.0, 0.0), (30.0, 0.0), (30.0, 1.5 * p2(127)), (0.0, 1.5 * p2(127))]), g, (240, 200, 60, 255))
        g = b.group([((p2(-120), den, 0.0, 1.0, 440.0 + 40.0 * i, 300.0), 1.0)])
        b.draw(rect(0.0, 0.0, 1.5 * p2(127), 30.0), g, (240, 60, 60, 255))
    # B: four polygons under 2^126 (the 4K scale makes it 2^127, still finite)
    gb = b.group([((p2(126), 0.0, 0.0, p2(126), 0.0, 0.0), 1.0)])
    for i in range(4):
        kind_b(b, gb, 600.0 + 90.0 * i + 0.25 * i, 60.0 + 0.5 * i, 60.0 + 10.0 * i)
    # C: x-endpoint curves at the left edge, and y-endpoint curves at the top edge
    gc = b.group([((A_CD, 0.0, 0.0, 1.0, 0.0, 0.0), 1.0)])
    gcy = b.group([((1.0, 0.0, 0.0, A_CD, 0.0, 0.0), 1.0)])
    cols = [(90, 140, 240, 255), (90, 240, 200, 160), (250, 250, 250, 255), (240, 90, 140, 180)]
    for i in range(12):
        y_hi, y_lo = 1060.0 - 15.0 * i, 200.0 + 13.0 * i
        k1, k2 = 1.0 + i, 3.0 + 2 * i
        kind_c(b, gc, y_hi, y_lo, k1, k2, quad=(i % 3 == 2), sign=(-1.0 if i % 4 == 3 else 1.0),
               rgba=cols[i % 4], rule=i % 2)
        kind_c(b, gcy, 1900.0 - 17.0 * i, 900.0 + 11.0 * i, k1, k2, axis_y=True, quad=(i % 3 == 1),
               rgba=cols[(i + 1) % 4], rule=(i + 1) % 2)
    # D: the band around 2^-100 px (m * 2^-100 at scale 1, 2m at scale 2)
    ms = [0.25, 0.5 * (1 - p2(-24)), 0.5, 0.5 * (1 + p2(-23)), 1 - p2(-24), 1.0, 1 + p2(-23), 2.0, p2(-26), p2(3)]
    for i in range(len(ms) - 1):
        kind_d(b, gc, 1000.0 - 31.0 * i, 400.0 + 9.0 * i, ms[i], ms[i + 1])
    b.write(out)
    print(f"{out}: 1 frame, {len(b.dl.nodes)} draws, {len(b.groups)} groups")


def fuzz(out, seed=1, frames=24):
    rng = random.Random(20261211 * 1000 + seed)
    b = Builder(frames)
    kinds = []

    def band(lo=-149, hi=-95):  # a magnitude across the band, in device px
        return rng.uniform(1.0, 2.0) * p2(rng.randint(lo, hi))
    # groups: a kind each; the parameters vary per frame
    for gi in range(40):
        kind = rng.choice('AABCCCDDNN')
        alt = rng.random() < 0.5  # A: the entry is c (a shear) rather than a; C, D: the endpoints' y rather than x
        per = []
        for f in range(frames):
            if kind == 'A':
                den = band(-149, -120) * rng.choice([1, -1])
                m = (den, 0.0, 0.0, 1.0, rng.uniform(20, 1800), rng.uniform(20, 900)) if not alt else \
                    (1.0, 0.0, den, p2(-120), rng.uniform(20, 1800), rng.uniform(20, 800))
            elif kind == 'B':
                s = p2(rng.randint(124, 126))
                m = (s, 0.0, 0.0, s, rng.uniform(0, 1500), rng.uniform(0, 800))
            elif kind in 'CD':
                a = p2(rng.randint(-66, -60))
                m = (a, 0.0, 0.0, 1.0, 0.0, rng.uniform(-50, 50)) if not alt else \
                    (1.0, 0.0, 0.0, a, rng.uniform(-50, 50), 0.0)
            else:
                m = (1.0, 0.0, 0.0, 1.0, rng.uniform(-200, 200), rng.uniform(-100, 100))
            per.append((m, 1.0))
        kinds.append(kind)
        g = b.group(per)
        for _ in range(rng.randint(1, 4)):
            rgba = (rng.randint(0, 255), rng.randint(0, 255), rng.randint(0, 255), rng.choice([255, 255, 180, 120]))
            rule = rng.randint(0, 1)
            if kind == 'A':  # huge along the axis the denormal entry scales (x via a, or x via c from y)
                big = 1.5 * p2(127)
                h = rng.uniform(20, 200)
                b.draw(pdl.Path([pdl.MOVE, pdl.LINE, pdl.LINE, pdl.LINE, pdl.CLOSE],
                                [(0.0, 0.0), (big, 0.0), (big, h), (0.0, h)]) if not alt else
                       pdl.Path([pdl.MOVE, pdl.LINE, pdl.LINE, pdl.LINE, pdl.CLOSE],
                                [(0.0, 0.0), (h, 0.0), (h, big), (0.0, big)]), g, rgba, rule)
            elif kind == 'B':
                u = p2(-126)
                pts = [(rng.uniform(-1, 1) * u if rng.random() < 0.5 else rng.uniform(1, 300) * u,
                        rng.uniform(-1, 1) * u if rng.random() < 0.5 else rng.uniform(1, 300) * u) for _ in range(5)]
                b.draw(poly(pts), g, rgba, rule)
            elif kind in 'CD':
                # endpoints: tiny locally so the device value lands across the band; the other coordinate opposed
                e0 = rng.randint(-149, -95) + 64
                t1 = rng.uniform(1.0, 2.0) * p2(e0) * rng.choice([1, -1])
                t2 = t1 * rng.choice([0.5, 1 - p2(-24), 1 + p2(-23), 2.0, 3.0, -1.0])
                if kind == 'D':  # straddle 2^-100 px at the group's a: pin one endpoint near it
                    t1 = p2(-100 + 64) * rng.choice([1 - p2(-24), 1.0, 1 + p2(-23), 0.5, 2.0]) * rng.choice([1, -1])
                far = rng.uniform(300, 1700) * p2(64)
                y_hi, y_lo = rng.uniform(500, 1070), rng.uniform(10, 490)
                if rng.random() < 0.5:
                    y_hi, y_lo = y_lo, y_hi
                along_y = alt
                if not along_y:
                    f, r = (t1, y_hi), (t2, y_lo)
                    c1, c2 = (far, y_hi * 0.7 + y_lo * 0.3), (far * rng.uniform(0.5, 1.0), y_lo * 0.7 + y_hi * 0.3)
                else:
                    f, r = (y_hi * 1.6, t1), (y_lo * 1.6, t2)
                    c1, c2 = ((y_hi * 0.7 + y_lo * 0.3) * 1.6, far), ((y_lo * 0.7 + y_hi * 0.3) * 1.6, far * 0.6)
                b.draw(dshape(f, c1, c2, r, quad=rng.random() < 0.3), g, rgba, rule)
            else:
                cx, cy, s = rng.uniform(100, 1800), rng.uniform(100, 980), rng.uniform(5, 120)
                b.draw(dshape((cx, cy), (cx + s, cy - s), (cx + 2 * s, cy + s), (cx + s * 0.5, cy + 2 * s)), g, rgba, rule)
    b.write(out)
    print(f"{out}: {frames} frames, {len(b.dl.nodes)} draws, {len(b.groups)} groups; kinds "
          + ''.join(sorted(kinds)))


if __name__ == '__main__':
    a = sys.argv[1:]
    if a[0] == 'directed':
        directed(a[1])
    elif a[0] == 'fuzz':
        fuzz(a[1], *(int(x) for x in a[2:4]))
    else:
        sys.exit(__doc__)
