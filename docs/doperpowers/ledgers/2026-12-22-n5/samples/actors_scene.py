"""Figures of flat shapes with limbs that swing, each between two of PLANES painted planes that pan: what the runs of draws between kept layers take."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import palladion as P
PLANES, ACTORS, SOFT = int(os.environ.get("PLANES", 7)), int(os.environ.get("ACTORS", 6)), int(os.environ.get("SOFT", 0))
rng = np.random.default_rng(7)
scene, moves, plain = P.Scene(fps=60), [], {"fill_opacity": 1, "stroke_width": 0}
back = ["#efe3cc", "#dfd6c4", "#c8d5cf", "#b9c9c9", "#a9bcbf", "#cdb79a", "#c9a27d", "#b98f6c", "#a67b5b", "#8f6650"]
lin = dict(run_time=10, rate_func=P.linear)
for k in range(PLANES):
    down = 3.4 * k / max(PLANES - 1, 1)
    parts = [P.Rectangle(width=20, height=12, fill_color=back[0], **plain)] if k == 0 else []
    parts.append(P.Rectangle(width=19, height=5.5, fill_color=back[k % 10], **plain).shift((1.2 + down * 1.35) * P.DOWN).set_edge([(P.UP, .2 + .08 * (k % 4)), (P.DOWN, .02)], grain=.7))
    for j in range(5):
        x, s = -8 + 16 * (j + rng.random()) / 5, .35 + .3 * rng.random()
        bush = P.Union(P.Circle(1.2 * s), P.Circle(.8 * s).shift(s * P.RIGHT), fill_color=back[(k + 3) % 10], **plain).shift(np.array([x, 1.2 - 1.35 * down, 0]))
        parts.append(bush.set_edge([(P.UP, .3 * s), (P.DOWN, .05 * s)], grain=.4))
    plane = P.Layer(*parts)
    scene.add(plane)
    moves.append(plane.animate(**lin).shift(P.LEFT * (.15 + .11 * k)))
    if k >= ACTORS: continue
    at, s = np.array([-5.5 + 11 * k / max(ACTORS - 1, 1), 1.0 - 1.1 * down, 0]), .55 + .05 * k
    body = P.Ellipse(width=.9 * s, height=1.7 * s, fill_color="#c2553f", **plain).shift(at)
    head = P.Circle(.42 * s, fill_color="#f1c9a5", **plain).shift(at + 1.2 * s * P.UP)
    limbs = [P.RoundedRectangle(width=.28 * s, height=1.3 * s, corner_radius=.13 * s, fill_color=c, **plain).shift(at + np.array([dx * s, dy * s, 0]))
             for dx, dy, c in [(-.45, .1, "#8c3a2c"), (.45, .1, "#8c3a2c"), (-.2, -1.2, "#2f3b52"), (.2, -1.2, "#2f3b52")]]
    figure = [*limbs, body, head]
    if SOFT:
        for f in (body, head): f.set_edge(.2 * s, grain=.3)
    scene.add(*figure)
    walk = P.RIGHT * (.8 + .1 * k)
    for n, f in enumerate(figure):
        swing = .9 * (-1) ** n if n < 4 else .12
        moves.append(f.animate(**lin).rotate(swing, about_point=f.get_center() + .5 * s * P.UP).shift(walk))
scene.play(*moves)
if __name__ == "__main__":
    P.run(scene)
