"""Writes cpp/render/shadows/src/points.inc: where a lamp is asked, and from where in a pixel and when.

    python3 shaders/shadows/points.py > cpp/render/shadows/src/points.inc        (needs scipy; a minute or two)

Four runs of 64 points of a scrambled Sobol sequence in five dimensions, two over the lamp, two over the pixel, one over
the shutter. Every run, and every few in a row of one, are well spread by themselves. The k-th of each run lies in the same
cell of a grid on the lamp, so one of each k is even whichever runs they come from, and all four runs together are four
times as fine. How neighbouring pixels share them is shared_rays.slang's. Of 200 scrambles the one whose points stand
farthest apart is taken.

The points are then moved over the lamp, once for a disc and once for a rectangle, until windows of 9 x 9 pixels, the
filter's widest, with two, four and eight rays each, tell a straight edge best, whichever way it runs and up to 400 pixels
wide: even points make an edge along the rows come in steps, since the window's rows and the points' heights fall together.
That is fitted to shareOf and to pointOf, of which shared_rays.slang and many_rays.slang each has its own from the third
ray on: change them and this file together. The mean error of two rays falls by a fifth under edges 30 pixels wide, by two
fifths under wide ones.
"""

import math

import numpy as np
from scipy.stats import qmc

RUN, RUNS = 64, 4  # a block of 16 pixels shares a run


def spread(points, size):
    head = points[:size]
    apart = np.abs(head[:, None] - head[None]) + np.eye(size)[..., None] * 9
    on = lambda a, b: np.sqrt((apart[..., a:b] ** 2).sum(2)).min() * math.sqrt(size)  # noqa: E731
    return on(0, 2) + 0.5 * on(2, 4)


def nested(points):
    bits = int(math.log2(RUN))
    across, down = 1 << (bits + 1) // 2, 1 << bits // 2
    cell = lambda p: np.floor(p[:, 0] * across).astype(int) * down + np.floor(p[:, 1] * down).astype(int)  # noqa: E731
    first = cell(points[:RUN])
    assert len(set(first)) == RUN
    out = [points[:RUN]]
    for k in range(1, RUNS):
        part = points[k * RUN : (k + 1) * RUN]
        at = {c: i for i, c in enumerate(cell(part))}
        out.append(part[[at[c] for c in first]])
    return np.concatenate(out)


found = [qmc.Sobol(5, scramble=True, seed=seed).random(RUN * RUNS) for seed in range(200)]
best = max(found, key=lambda points: sum(spread(points, size) for size in (4, 16, RUN * RUNS)))
points = nested(best)

SIDE, FILTER = 40, np.array([1, 2, 2, 2, 2, 2, 2, 2, 1.0]) / 16


def onto_disc(p):
    x, y = 2 * p[:, 0] - 1, 2 * p[:, 1] - 1
    wide = np.abs(x) > np.abs(y)
    r = np.where(wide, x, y)
    turn = np.where(wide, math.pi / 4 * y / x, math.pi / 2 - math.pi / 4 * x / y)
    return np.stack([r * np.cos(turn), r * np.sin(turn)], 1)


def on_disc(t, normal):  # the part of it on one side of a line
    t = np.clip(t, -1, 1)
    return 1 - (np.arccos(t) - t * np.sqrt(1 - t * t)) / math.pi


def on_square(t, normal):
    a, b = np.abs(normal) + 1e-6
    ramp = lambda v: np.maximum(v, 0) ** 2  # noqa: E731
    return np.clip((ramp(t + a + b) - ramp(t + a - b) - ramp(t - a + b) + ramp(t - a - b)) / (8 * a * b), 0, 1)


def point_of(x, y, ray, many):  # shareOf, and pointOf of many_rays.slang or of shared_rays.slang
    share = x & 1 | (y & 1) << 1 | (x >> 1 & 1) << 2 | (y >> 1 & 1) << 3 | (x >> 2 & 1) << 4 | (y >> 2 & 1) << 5
    two = ray >> 1
    turned = (two & 1) * 15 ^ (two >> 1 & 1) * 6 ^ (two >> 2 & 1) * 3
    if not many:
        return 64 * (share >> 4) + 32 * two + 2 * (share & 15) + (ray & 1)
    return (64 * ((share >> 4) + (ray >> 2)) + 32 * (two & 1) + 2 * ((share ^ turned) & 15) + (ray & 1)) & (RUN * RUNS - 1)


def filtered(a):
    for _ in range(2):
        p = np.pad(a, ((4, 4), (0, 0)))
        a = sum(w * p[k : k + SIDE] for k, w in enumerate(FILTER)).T
    return a


def kept_on(d, seen):
    if seen is on_square:
        return np.clip(d, -0.999, 0.999)
    r = np.linalg.norm(d, axis=1)
    return d * (np.minimum(r, 0.999) / np.maximum(r, 1e-9))[:, None]


def fitted(d, pixel, seen, steps=12000):
    rng = np.random.default_rng(5)
    line = np.linspace(-1.5, 1.5, 3001)
    y, x = np.mgrid[0:SIDE, 0:SIDE]
    asks = [[point_of(x, y, k, many) for k in range(rays)] for rays, many in ((2, True), (4, True), (4, False), (8, True))]
    inside = np.zeros((SIDE, SIDE))
    inside[8:-8, 8:-8] = 1
    mean, square = np.zeros_like(d), np.zeros_like(d)
    for step in range(steps):
        slope = np.zeros_like(d)
        for _ in range(4):
            # An edge `width` pixels wide with its normal at `turn`, drawn soft enough to have a slope.
            asked = asks[int(rng.choice([0, 0, 0, 1, 2, 3]))]
            width = math.exp(rng.uniform(math.log(14), math.log(400)))
            turn = rng.random() * 2 * math.pi if rng.random() < 0.7 else rng.integers(4) * math.pi / 2 + rng.normal() * 0.02
            normal = np.array([math.cos(turn), math.sin(turn)])
            at = ((x + 0.5 - SIDE / 2) * normal[0] + (y + 0.5 - SIDE / 2) * normal[1]) / (width / 2) + rng.uniform(-1.2, 1.2)
            soft = max(0.35 / width, 0.004)
            each = [1 / (1 + np.exp(-np.clip((at + pixel[k] @ normal / (width / 2) - d[k] @ normal) / soft, -30, 30))) for k in asked]
            true = filtered(seen(at, normal))
            # An error in the dark foot of an edge shows most.
            off = filtered((filtered(sum(each) / len(asked)) - true) * inside / (0.03 + 0.6 * true) ** 1.2)
            for k, v in zip(asked, each):
                np.add.at(slope, k.ravel(), -(off * v * (1 - v) / soft).ravel()[:, None] * normal * min(width, 60) / inside.sum())
        # What one surface asks by itself, a run or its beginning, stays even.
        for n, weight in ((64, 0.02), (16, 0.01), (8, 0.005), (4, 0.003)):
            for turn in rng.random(3) * math.pi:
                normal = np.array([math.cos(turn), math.sin(turn)])
                v = (d @ normal).reshape(-1, n)
                order = np.argsort(v, 1)
                off = np.empty_like(v)
                np.put_along_axis(off, order, np.take_along_axis(v, order, 1) - np.interp((np.arange(n) + 0.5) / n, seen(line, normal), line), 1)
                slope += weight * off.ravel()[:, None] * normal
        mean, square = 0.9 * mean + 0.1 * slope, 0.999 * square + 0.001 * slope**2
        rate = 0.004 * (1 - step / steps) + 0.0002
        d = kept_on(d - rate * mean / (np.sqrt(square / (1 - 0.999 ** (step + 1))) + 1e-9), seen)
    return d


pixel = points[:, 2:4] - 0.5
print("// Written by shaders/shadows/points.py, in parts of 2^24.")
print(f"constexpr std::uint32_t kPoints4[{RUN * RUNS}][5] = {{")
for row in np.floor(points * 2**24).astype(int):
    print("{" + ", ".join(str(v) for v in row) + "},")
print("};")
print("// Where the first two are asked on a lamp, in half sizes from its middle: on a disc, on a rectangle.")
print(f"constexpr std::int32_t kOnLamp[2][{RUN * RUNS}][2] = {{")
for d in (fitted(onto_disc(points), pixel, on_disc), fitted(2 * points[:, :2] - 1, pixel, on_square)):
    print("{")
    for row in np.rint(d * 2**24).astype(int):
        print("{" + ", ".join(str(v) for v in row) + "},")
    print("},")
print("};")
