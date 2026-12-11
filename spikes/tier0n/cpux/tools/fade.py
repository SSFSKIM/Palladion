"""A fade of one draw over frame F of a list: every frame keeps frame F's transforms and opacities, and one draw,
moved into a group of its own (its old group's matrix and opacity), fades out and back in: opacity factor 1 in
frames 0-3, 0.95 .. 0.55 .. 0.95 in frames 4-11, 1 in frames 12-15. Its alpha crosses 1 twice, at frames 4 and 12;
nothing else changes. `tier0n-cpux fade OUT.pdl` reports what each frame re-keys.

  python3 fade.py SRC.pdl F OUT.pdl [DRAW]

Without DRAW, the draw is the largest (by its box in the frame) of those with an opaque solid paint at alpha 1 that
is not the list's first draw, so content lies below it.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import pdl  # noqa: E402

FACTORS = [1, 1, 1, 1, 0.95, 0.85, 0.7, 0.55, 0.55, 0.7, 0.85, 0.95, 1, 1, 1, 1]


def mul(a, b):  # affine a after b, each (a, b, c, d, e, f): x' = a x + c y + e, y' = b x + d y + f
    return (a[0] * b[0] + a[2] * b[1], a[1] * b[0] + a[3] * b[1], a[0] * b[2] + a[2] * b[3], a[1] * b[2] + a[3] * b[3],
            a[0] * b[4] + a[2] * b[5] + a[4], a[1] * b[4] + a[3] * b[5] + a[5])


def box_area(dl, n, frame):
    m = mul(dl.groups[frame][n.group][0], n.local)
    pts = [(m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]) for x, y in dl.paths[n.path].points]
    if not pts:
        return 0.0
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    x0, x1 = max(0.0, min(xs)), min(dl.width, max(xs))
    y0, y1 = max(0.0, min(ys)), min(dl.height, max(ys))
    return max(0.0, x1 - x0) * max(0.0, y1 - y0)


def main(src, f, out, draw=None):
    dl = pdl.read(src)
    base = dl.groups[f]
    draws = [i for i, n in enumerate(dl.nodes) if n.type == pdl.DRAW]
    if draw is None:
        cand = [i for i in draws[1:] if dl.paints[dl.nodes[i].paint].kind == 0 and dl.paints[dl.nodes[i].paint].rgba[3] == 255
                and dl.nodes[i].opacity == 1.0 and base[dl.nodes[i].group][1] == 1.0]
        draw = max(cand, key=lambda i: box_area(dl, dl.nodes[i], f))
    n = dl.nodes[draw]
    g_old, g_new = n.group, dl.n_groups
    n.group = g_new
    dl.n_groups += 1
    m, op = base[g_old]
    dl.groups = [list(base) + [(m, op * k)] for k in FACTORS]
    dl.frame_count = len(FACTORS)
    pdl.write(dl, out)
    print(f"{out}: frame {f} of {src}; node {draw} (draw {draws.index(draw)}, box {box_area(dl, n, 0):.0f} px^2, "
          f"group {g_old} -> {g_new}) fades {FACTORS}")


if __name__ == "__main__":
    a = sys.argv[1:]
    main(a[0], int(a[1]), a[2], *(int(x) for x in a[3:4]))
