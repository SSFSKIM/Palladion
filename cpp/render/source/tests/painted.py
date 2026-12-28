"""Painted layers, each of large washes and forms with soft edges, grain, shades and cast shadows, pan at their own rates: the kept
layers' film (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md, `painted`), for steps.py. LAYERS: how many of them; with
PUSH the camera goes in instead, and each grows at its own rate."""
import os

import numpy as np

import palladion as P

LAYERS, FORMS = int(os.environ.get("LAYERS", 12)), 6
rng = np.random.default_rng(5)
scene = P.Scene(fps=60)
plain = {"fill_opacity": 1, "stroke_width": 0}
back = ["#efe3cc", "#dfd6c4", "#c8d5cf", "#b9c9c9", "#a9bcbf", "#cdb79a", "#c9a27d", "#b98f6c", "#a67b5b", "#8f6650", "#6f5146", "#523f3d"]
fruit = ["#d8b345", "#d86a55", "#8a9a5b", "#e59a72", "#7d5a7a"]
moves = []
for k in range(LAYERS):
    down = 3.2 * k / max(LAYERS - 1, 1)
    parts = []
    if k == 0:
        parts.append(P.Rectangle(width=20, height=12, fill_color=back[0], **plain))
    wash = P.Rectangle(width=19, height=5.5, fill_color=back[k % 12], **plain).shift((1.2 + down * 1.35) * P.DOWN)
    parts.append(wash.set_edge([(P.UP, .15 + .08 * (k % 4)), (P.DOWN, .02)], grain=.7))
    for j in range(FORMS):
        x, s = -8 + 16 * (j + rng.random()) / FORMS, .35 + .06 * k + .3 * rng.random()
        at = np.array([x, 1.3 - 1.35 * down + .4 * rng.random(), 0])
        c = fruit[int(rng.integers(len(fruit)))]
        body = P.Union(P.Circle(1.2 * s).shift(.5 * s * P.DOWN), P.Circle(.75 * s).shift(.9 * s * P.UP), inner_radius=.8 * s, fill_color=c, **plain)
        dark = P.Difference(body, P.Circle(1.7 * s).shift(.7 * s * P.UR), fill_color="#4a2c35", fill_opacity=.6, stroke_width=0)
        dark.set_edge([(P.LEFT, .1 * s), (P.UR, 1.0 * s), (P.DOWN, .5 * s)], grain=.4)
        blush = P.Ellipse(width=1.1 * s, height=1.5 * s, fill_color="#fbe6c0", fill_opacity=.5, stroke_width=0).shift(.5 * s * P.UR)
        blush.set_edge(.8 * s, grain=.5)
        cast = P.Ellipse(width=4 * s, height=.6 * s, fill_color="#3d2a33", fill_opacity=.5, stroke_width=0).shift(1.65 * s * P.DOWN + .8 * s * P.RIGHT)
        cast.set_edge(.35 * s, grain=.3)
        for part in (cast, body, dark, blush):
            part.shift(at)
        parts += [cast, body, dark, blush]
    layer = P.Layer(*parts)
    scene.add(layer)
    move = layer.animate(run_time=10, rate_func=P.linear)
    moves.append(move.scale(1.25 + .07 * k, about_point=P.ORIGIN) if os.environ.get("PUSH") else move.shift(P.LEFT * (.15 + .11 * k)))
scene.play(*moves)

if __name__ == "__main__":
    P.run(scene)
