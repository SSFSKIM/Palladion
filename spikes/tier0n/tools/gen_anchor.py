"""The deep-zoom precision fixture (design v3, 4.3 rule 5): a 1000x zoom about a point 1000 units out, a
"resident" triangle and a CPU-generated polyline (binary64 samples) sharing one straight edge across the frame.

Scene units, base scale 135 px a unit (1080p), zoom Z = 1000, view centre c = (1000, 0) (1000 is exact in
float32), device px = s (p - c) + (960, 540) with s = 135000. Four forms, each a PDL whose draws carry their
device transform as the local transform (scale 1, group 0: perf::pdl::frame composes it exactly), both draws at
alpha 0.5:
  V0a  today, both draws' points in scene coordinates as float32, the view as one float32 affine
  V0b  today, the triangle placed by its own float32 transform (local points small), the polyline as V0a
  V1   anchor form, one anchor a = c for the view: both draws regenerated about it from binary64,
       points float32(p - a), transform (s, 0, 0, s, 960, 540)
  V2   anchor form, the triangle about its own anchor o (its first vertex; its b computed in binary64), the
       polyline about the view anchor c
Writes <out>/Z-<form>.pdl and <out>/Z-truth.txt (the shared edge's device endpoints in binary64).
  python3 gen_anchor.py OUT_DIR
"""
import math
import os
import struct
import sys

import pdl

f32 = lambda v: struct.unpack('f', struct.pack('f', v))[0]
S = 135.0 * 1000.0
C = (1000.0, 0.0)
OFF = (960.0, 540.0)
# The shared edge P -> Q in scene units (binary64), crossing the frame; the triangle's third vertex R above it,
# the polyline's bulge below it.
P = (C[0] - 0.0062, C[1] - 0.0031)
Q = (C[0] + 0.0063, C[1] + 0.0029)
R = (C[0] + 0.0004, C[1] - 0.0040)


def dev64(p):
    return (S * (p[0] - C[0]) + OFF[0], S * (p[1] - C[1]) + OFF[1])


def bulge(n=200, h=0.0035):
    dx, dy = Q[0] - P[0], Q[1] - P[1]
    L = math.hypot(dx, dy)
    nx, ny = -dy / L, dx / L
    if nx * (R[0] - P[0]) + ny * (R[1] - P[1]) > 0:  # the side away from R
        nx, ny = -nx, -ny
    return [(P[0] + t * dx + nx * math.sin(math.pi * t) * h, P[1] + t * dy + ny * math.sin(math.pi * t) * h)
            for t in (i / n for i in range(1, n))]


def poly(points):
    return pdl.Path([pdl.MOVE] + [pdl.LINE] * (len(points) - 1) + [pdl.CLOSE], points)


def write(name, tri_pts, tri_m, line_pts, line_m, out):
    dl = pdl.DisplayList(width=1920.0, height=1080.0, fps=60.0, frame_count=1, background=(0, 0, 0, 255))
    dl.paths = [poly(tri_pts), poly(line_pts)]
    dl.paints = [pdl.Paint(0, (255, 255, 255, 128))]
    dl.nodes = [pdl.Node(pdl.DRAW, path=0, paint=0, local=tri_m, opacity=1.0),
                pdl.Node(pdl.DRAW, path=1, paint=0, local=line_m, opacity=1.0)]
    pdl.write(dl, os.path.join(out, f"Z-{name}.pdl"))


def main(out):
    os.makedirs(out, exist_ok=True)
    tri = [P, Q, R]
    line = [Q, P] + bulge()
    # Today's view affine in float32: x' = s x + e with e = 960 - s * 1000.
    view = (f32(S), 0.0, 0.0, f32(S), f32(OFF[0] - S * C[0]), f32(OFF[1] - S * C[1]))
    sc = lambda pts: [(f32(x), f32(y)) for x, y in pts]
    write("V0a", sc(tri), view, sc(line), view, out)
    # V0b: the triangle's points relative to its first vertex o, placed by view * translate(o) composed in float32
    o = (f32(P[0]), f32(P[1]))
    tri_local = [(f32(x - o[0]), f32(y - o[1])) for x, y in tri]
    a, d = view[0], view[3]
    e = f32(f32(a * o[0]) + view[4])  # Affine::operator*: a*o.e + c*o.f + e, in float32
    f = f32(f32(d * o[1]) + view[5])
    write("V0b", tri_local, (a, 0.0, 0.0, d, e, f), sc(line), view, out)
    # V1: one anchor a = c for the view; everything regenerated about it from binary64.
    rel = lambda pts, a: [(f32(x - a[0]), f32(y - a[1])) for x, y in pts]
    anch = lambda a: (f32(S), 0.0, 0.0, f32(S), f32(S * (a[0] - C[0]) + OFF[0]), f32(S * (a[1] - C[1]) + OFF[1]))
    write("V1", rel(tri, C), anch(C), rel(line, C), anch(C), out)
    # V2: the triangle about its own anchor (its first vertex, a float32 point), the polyline about c.
    o2 = (f32(P[0]), f32(P[1]))
    write("V2", rel(tri, o2), anch(o2), rel(line, C), anch(C), out)
    p0, q0 = dev64(P), dev64(Q)
    with open(os.path.join(out, "Z-truth.txt"), "w") as fh:
        fh.write(f"{p0[0]!r} {p0[1]!r} {q0[0]!r} {q0[1]!r}\n")
    print(f"{out}: Z-V0a, Z-V0b, Z-V1, Z-V2 and Z-truth.txt; shared edge from {p0} to {q0} px")


if __name__ == "__main__":
    main(sys.argv[1])
