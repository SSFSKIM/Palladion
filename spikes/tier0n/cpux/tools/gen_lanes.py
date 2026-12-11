"""The CPU executor's lane bound under test (cpux.cpp: int32 lanes for edges whose dx and dy are below 2^(30 - F) grid
units, 1,024 px at F = 10; longer ones lane by lane in int64).

  python3 gen_lanes.py OUT.pdl [SEED] [FRAMES]

Each frame shows one group of straight edges whose span (the larger of |dx|, |dy|) lies on both sides of 1,024 px:
1,000-1,050 px as drawn (the bound at 1080p) and 500-525 px (the bound at 4K, scale 2), shallow and steep, at
irrational-looking slopes and sub-pixel offsets so that mask samples fall near the edge. Every edge is shared by two
draws of different colours (one each side), so the pixels it crosses are complex and take 64-sample masks; a third,
translucent draw over part of each pair adds an entry with its own long edge. `tier0n-cpux check` compares the
executor with G2's model on the file at 1080p and 4K.
"""
import math
import os
import random
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
import pdl  # noqa: E402

W, H = 1920.0, 1080.0
SPANS = [1000.0, 1012.5, 1020.25, 1023.0, 1023.99, 1024.0, 1024.01, 1025.0, 1030.75, 1040.0, 1050.0]
SPANS_4K = [s / 2 for s in SPANS]


def quad(a, b, c, d):
    return pdl.Path([pdl.MOVE, pdl.LINE, pdl.LINE, pdl.LINE, pdl.CLOSE], [a, b, c, d])


def main(out, seed=1, frames=6):
    rng = random.Random(seed)
    dl = pdl.DisplayList(width=W, height=H, fps=60.0, frame_count=frames, background=(16, 18, 24, 255))
    ident = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)

    def draw(path, g, rgba, rule=0):
        dl.paths.append(path)
        dl.paints.append(pdl.Paint(rgba=rgba))
        dl.nodes.append(pdl.Node(pdl.DRAW, path=len(dl.paths) - 1, paint=len(dl.paints) - 1, fill_rule=rule, group=g))

    for g in range(frames):
        for i, span in enumerate(SPANS + SPANS_4K):
            steep = (i + g) % 2 == 1
            t = rng.uniform(-0.35, 0.35) + 1e-3 * math.sqrt(2) * (i + 1)  # slope across the long axis
            lim = H if steep else W
            if span > lim - 8:
                continue
            a0 = rng.uniform(2.0, lim - span - 2.0) + rng.random() * 0.37
            b0 = rng.uniform(40.0, (W if steep else H) - 40.0 - abs(t) * span) + (abs(t) * span if t < 0 else 0.0)
            if steep:
                p0, p1 = (b0, a0), (b0 + t * span, a0 + span)
                n = (1.0, -t)
            else:
                p0, p1 = (a0, b0), (a0 + span, b0 + t * span)
                n = (-t, 1.0)
            ln = math.hypot(*n)
            n = (n[0] / ln, n[1] / ln)
            h = rng.uniform(2.5, 9.0)
            up = lambda p, s: (p[0] + n[0] * s, p[1] + n[1] * s)  # noqa: E731
            ca = (rng.randrange(80, 255), rng.randrange(40, 200), rng.randrange(40, 200), 255)
            cb = (rng.randrange(40, 200), rng.randrange(80, 255), rng.randrange(40, 200), 255)
            draw(quad(p0, p1, up(p1, h), up(p0, h)), g, ca)
            draw(quad(p1, p0, up(p0, -h), up(p1, -h)), g, cb)
            # a translucent draw across the pair, its own long edge nearly parallel
            q0, q1 = up(p0, rng.uniform(-1.5, 1.5)), up(p1, rng.uniform(-1.5, 1.5))
            draw(quad(q0, q1, up(q1, -2 * h), up(q0, -2 * h)), g, (250, 250, 250, 96))
    dl.n_groups = frames
    dl.groups = [[(ident, 1.0 if g == f else 0.0) for g in range(frames)] for f in range(frames)]
    pdl.write(dl, out)
    print(f"{out}: {frames} frames, {len(dl.nodes)} draws; spans {SPANS} and {SPANS_4K} px")


if __name__ == "__main__":
    a = sys.argv[1:]
    main(a[0], *(int(x) for x in a[1:3]))
