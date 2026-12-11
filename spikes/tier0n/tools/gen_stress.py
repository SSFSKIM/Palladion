"""S-<n>: a stress display list of n small visible paths (the 10^5-small-paths case of the spike brief).

A third are circles (four cubics, radius 1.5-6 units), a third small triangles, and a third squares of an
abutting grid whose shared edges are bit-identical (so conflation is exercised). Colours are random with
alpha in [0.5, 1]; nonzero fill. Eight groups translate and rotate slightly over the frames, so geometry
is static and only group transforms vary (the resident-scene shape). Seeded: the same n gives the same file.

  python3 gen_stress.py N OUT.pdl [FRAMES]
"""
import math
import random
import sys

import pdl

K = 0.5522847498  # cubic circle constant


def circle(cx, cy, r):
    v = [pdl.MOVE, pdl.CUBIC, pdl.CUBIC, pdl.CUBIC, pdl.CUBIC, pdl.CLOSE]
    k = K * r
    p = [(cx + r, cy),
         (cx + r, cy + k), (cx + k, cy + r), (cx, cy + r),
         (cx - k, cy + r), (cx - r, cy + k), (cx - r, cy),
         (cx - r, cy - k), (cx - k, cy - r), (cx, cy - r),
         (cx + k, cy - r), (cx + r, cy - k), (cx + r, cy)]
    return pdl.Path(v, p)


def main(n, out, frames=8):
    rng = random.Random(20261210 + n)
    W, H = 1920.0, 1080.0
    dl = pdl.DisplayList(width=W, height=H, fps=60.0, frame_count=frames, background=(16, 16, 24, 255))
    ngroups = 9  # group 0 is the identity
    def colour():
        a = rng.randint(128, 255)
        return (rng.randint(0, 255), rng.randint(0, 255), rng.randint(0, 255), a)
    third = n // 3
    # abutting grid: squares of side s on a lattice, shared corners bit-identical
    side = 4.0
    cols = int(math.ceil(math.sqrt(n - 2 * third) * 16 / 9))
    for i in range(n - 2 * third):
        gx, gy = i % cols, i // cols
        x0, y0 = 40.0 + gx * side, 40.0 + gy * side
        dl.paths.append(pdl.Path([pdl.MOVE, pdl.LINE, pdl.LINE, pdl.LINE, pdl.CLOSE],
                                 [(x0, y0), (x0 + side, y0), (x0 + side, y0 + side), (x0, y0 + side)]))
    for _ in range(third):
        dl.paths.append(circle(rng.uniform(0, W), rng.uniform(0, H), rng.uniform(1.5, 6.0)))
    for _ in range(third):
        x, y = rng.uniform(0, W), rng.uniform(0, H)
        dl.paths.append(pdl.Path([pdl.MOVE, pdl.LINE, pdl.LINE, pdl.CLOSE],
                                 [(x, y), (x + rng.uniform(2, 9), y + rng.uniform(-3, 3)), (x + rng.uniform(-3, 3), y + rng.uniform(2, 9))]))
    order = list(range(len(dl.paths)))
    grid = n - 2 * third
    rng.shuffle(order)
    for pi in order:
        dl.paints.append(pdl.Paint(0, colour()))
        g = 0 if pi < grid else 1 + (pi % (ngroups - 1))
        dl.nodes.append(pdl.Node(pdl.DRAW, path=pi, paint=len(dl.paints) - 1, group=g))
    dl.n_groups = ngroups
    dl.groups = []
    for f in range(frames):
        fr = [(pdl.IDENT, 1.0)]
        for g in range(1, ngroups):
            a = 0.002 * f * (g - 4.5)
            c, s = math.cos(a), math.sin(a)
            fr.append(((c, s, -s, c, 3.0 * f * (g % 3 - 1), 2.0 * f * (g % 2)), 1.0))
        dl.groups.append(fr)
    pdl.write(dl, out)
    print(f"{out}: {len(dl.paths)} paths, {len(dl.nodes)} draws, {frames} frames")


if __name__ == "__main__":
    main(int(sys.argv[1]), sys.argv[2], *(int(a) for a in sys.argv[3:4]))
