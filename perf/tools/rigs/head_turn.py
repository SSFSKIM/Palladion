"""A head that turns through three drawings (front, three-quarter, side), its features on arcs: a sheet and a clip.

    python3 head_turn.py OUT_DIR [--plain]      (--plain: the drawings mixed straight, as sliders do)"""
import argparse
import math
import subprocess
from pathlib import Path

import numpy as np

import rigmath as R
import walk_clip as C
from head_shapes import FACE, HAIR, V

A = np.asarray
GLOBE = dict(centre=(0, 0), radii=(.40, .50))


def head(d, yaw, at, plain, blink=1.0):
    T = lambda p: A(p, float) + at
    mix = lambda views: R.blend(R.between(yaw, V), [views[v] for v in V])
    d.fill(R.Spine([at + A([-.05 - .1 * math.sin(yaw), -.32]), at + A([-.05 - .12 * math.sin(yaw), -.75])], round=0).band(.13), C.INK, grow=.02)
    d.fill(R.Spine([at + A([-.05 - .1 * math.sin(yaw), -.32]), at + A([-.05 - .12 * math.sin(yaw), -.75])], round=0).band(.13), C.BLUSH)
    face = C.smooth(T(mix(FACE)), 1)
    d.fill(face, C.INK, grow=.02), d.fill(face, C.SKIN)
    d.c.save(), d.path(face), d.c.close_path(), d.c.clip()
    th = np.linspace(0, 2 * math.pi, 28, endpoint=False)

    def feature(p, drawn=None, lift=0.0):
        """`drawn`: where its middle stands in the two other drawings and how wide it is there."""
        p = A(p, float)
        sp, m = R.on_globe(p, **GLOBE, lift=lift), p.mean(0)
        views = {V[0]: R.seen(sp, 0)[:, :2]} | {v: (p - m) * [w, 1] + [x, y] for v, (x, y, w) in zip(V[1:], drawn or ())}
        if plain:  # a slider between drawings: the points go straight from one to the next
            return R.blend(R.between(yaw, V), [views.get(v, R.seen(sp, v)[:, :2]) for v in V]), 1.0
        return R.turned(sp, yaw, views), float(R.seen(sp, yaw)[:, 2].mean())

    for x in (-.155, .155):
        near = x < 0
        E = [(.045, -.035, .9), (.185, -.03, .55)] if near else [(.268, -.035, .55), (.335, -.03, .1)]
        up = lambda dx, y: [(e + dx * w, y, w) for e, _, w in E]
        eye, z = feature(np.stack([x + .058 * np.cos(th), -.035 + .078 * blink * np.sin(th)], -1), E)
        if near or yaw < 1.05:
            d.fill(T(eye), C.INK)
            glint, _ = feature(np.stack([x + .02 + .017 * np.cos(th), -.005 + .02 * np.sin(th)], -1), up(.02, -.002))
            if blink > .5:
                d.fill(T(glint), "#ffffff")
        brow, z = feature(A([(x - .075, .105), (x - .01, .14), (x + .07, .115)]) if x > 0 else A([(x - .07, .115), (x + .01, .14), (x + .075, .105)]), up(0, .122))
        if near or yaw < 1.05:
            d.line(T(brow), C.HAIR, .024)
        cheek, z = feature(np.stack([x * 1.5 + .06 * np.cos(th), -.185 + .035 * np.sin(th)], -1), [(-.03, -.185, .95), (.115, -.19, .75)] if near else [(.315, -.185, .3), (.34, -.19, .1)])
        if near or yaw < 1.05:
            d.fill(T(cheek), C.BLUSH, .8)
    mouth, _ = feature(A([(-.085, -.27), (0, -.305), (.085, -.27)]), [(.175, -.285, .8), (.255, -.275, .55)])
    d.line(T(mouth), C.INK, .02)
    d.c.restore()
    if yaw < 1.0:  # the nose is a mark until the outline has it
        nose, _ = feature(A([(-.012, -.10), (.022, -.145), (-.012, -.16)]), [(.205, -.135, 1), (.36, -.13, 1)], lift=.10)
        d.line(T(nose), "#c9705c", .02)
    hair = C.smooth(T(mix(HAIR)), .9, {4, 12})
    d.fill(hair, C.INK, grow=.02), d.fill(hair, C.HAIR)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out", type=Path), ap.add_argument("--plain", action="store_true")
    a = ap.parse_args()
    from PIL import Image
    d = C.Draw()
    d.c.identity_matrix(), d.c.set_source_rgb(*C.rgb("#f6dcb8")), d.c.paint()
    k = 340
    import cairo
    for row, plain in enumerate((False, True)):
        for i, deg in enumerate(range(0, 91, 15)):
            d.c.set_matrix(cairo.Matrix(k, 0, 0, -k, 210 + i * 355, 330 + row * 700))
            head(d, math.radians(min(deg, 88)), A([0.0, 0.0]), plain)
    d.s.flush()
    Image.fromarray(np.ndarray((C.H * C.SS, C.W * C.SS, 4), np.uint8, bytes(d.s.get_data()))[::1, ::1, 2::-1]).save(a.out / "head.png")


if __name__ == "__main__":
    main()
