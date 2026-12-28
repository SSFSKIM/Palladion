"""Twelve layers of eighteen forms, painted in one way (KIND), pan at their own rates: what each way costs a frame."""
import os
import numpy as np
import palladion as P

KIND = os.environ["KIND"]
rng = np.random.default_rng(5)
scene = P.Scene(fps=60)
plain = {"fill_opacity": 1, "stroke_width": 0}
fruit = ["#d8b345", "#d86a55", "#8a9a5b", "#e59a72", "#7d5a7a"]
scene.add(P.FullScreenRectangle(fill_color="#efe3cc", fill_opacity=1, stroke_width=0))
moves = []
for k in range(12):
    parts = []
    lamp = P.Lamp((3, 3, 2)) if KIND == "light" else None
    if lamp is not None:
        parts.append(lamp)
    for j in range(18):
        x, s = -8 + 16 * (j + rng.random()) / 18, .45 + .5 * rng.random()
        c = fruit[int(rng.integers(len(fruit)))]
        fill = P.RadialGradient("#ffe9c9", c, "#5a2445", focus=.32 * P.UL) if KIND == "gradient" else c
        body = P.Union(P.Circle(1.2 * s).shift(.5 * s * P.DOWN), P.Circle(.75 * s).shift(.9 * s * P.UP), inner_radius=.8 * s, fill_color=fill, **plain)
        body.shift(np.array([x, -3 + 6 * rng.random(), 0]))
        if KIND == "edge":
            body.set_edge(.6 * s)
        if KIND == "grain":
            body.set_edge(.6 * s, grain=.6)
        if KIND == "shadow":
            body.set_shadow()
        if KIND == "glow":
            body.set_glow()
        if KIND == "blur":
            body.set_blur(.15 * s)
        if KIND == "light":
            body.set_light(lamp)
        parts.append(body)
    layer = P.Layer(*parts)
    scene.add(layer)
    moves.append(layer.animate(run_time=5, rate_func=P.linear).shift(P.LEFT * (.15 + .11 * k)))
scene.play(*moves)
if __name__ == "__main__":
    P.run(scene)
