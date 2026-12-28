"""The painted layers of painted_scene.py under what lies over a film's world: the shadow of a cloud that drifts, which multiplies, and shafts of light that sway, which screen."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import palladion as P
import painted_scene as W
scene, moves = W.scene, []
plain = {"fill_opacity": 1, "stroke_width": 0}
for k, (x, y, s) in enumerate([(-4, 1.5, 1.3), (3, -1, 1.7)]):
    cloud = P.Union(*(P.Circle(s * r).shift(np.array([x + s * a, y + s * b, 0])) for a, b, r in [(-1.4, 0, .9), (0, .3, 1.2), (1.3, -.1, 1.0), (.5, -.5, .8)]), fill_color="#7d86a8", **plain)
    cloud.set_edge(.9 * s, grain=.3).set_blend("multiply")
    scene.add(cloud)
    moves.append(cloud.animate(run_time=10, rate_func=P.linear).shift(P.RIGHT * (1.5 + k)))
for k in range(3):
    x = -5 + 3.6 * k
    shaft = P.Polygon([x, 4.6, 0], [x + .7, 4.6, 0], [x + 3.4, -4.6, 0], [x + 1.2, -4.6, 0], fill_color="#ffd9a0", fill_opacity=.35, stroke_width=0)
    shaft.set_edge(.45, grain=.2).set_blend("screen")
    scene.add(shaft)
    moves.append(shaft.animate(run_time=10, rate_func=P.linear).rotate(.08 * (-1) ** k, about_point=np.array([x, 6, 0])))
W.moves += moves
scene.play(*W.moves)
if __name__ == "__main__":
    P.run(scene)
