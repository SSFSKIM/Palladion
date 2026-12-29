"""Leaves on a tree, trees on a hillside. Each crown has twenty thousand leaves. Only the trees have rows in a frame."""

from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402


def leaf(row):
    # A fold down the middle, and a different colour and length on each leaf.
    corners = [(0, 0, 0), (.034, 0, .055), (.021, -.004, .11), (0, -.015, .144), (-.035, 0, .065), (0, .017, .066)]
    return P.Mesh(corners, [(0, 1, 5), (1, 2, 5), (2, 3, 5), (3, 4, 5), (4, 0, 5)],
                  color=P.interpolate_color("#a82c16", "#ffd146", row.chance), double_sided=True, roughness=.65)


def tree(count=20_000):
    trunk = P.Cylinder(.13, 3.4, color="#603522").shift(1.69 * P.OUT)
    arms, crowns = [], []
    for x, y, h, radius in [(.1, 0, 4.6, 1.26), (-.8, .4, 3.45, 1.1), (.7, .36, 3.7, .95), (.13, -.76, 3.2, .84)]:
        arms.append(P.Line3D((0, 0, 1.65), (x, y, h), thickness=.07, color="#603522"))
        crowns.append(P.Sphere((x, y, h), radius, color="#9b3d1b").stretch(1.24, 2))
    crown = P.Group(*crowns)
    leaves = P.Copies(leaf, P.Rows.on(crown, count, seed=11, size=lambda r: .8 + 1.2 * r.random("size")))
    return P.Group(trunk, *arms, crown, leaves)


def build():
    rng = np.random.default_rng(18)
    x, y = np.indices((20, 20)).reshape(2, -1)
    x, y = (x - 10) * 4.6, y * 4.7
    x += rng.uniform(-1.4, 1.4, len(x))
    y += rng.uniform(-1.2, 1.2, len(x))
    x[200], y[200] = 0., 0.
    rows = P.Rows(place=np.c_[x, y, .065*y], turn=rng.uniform(0, P.TAU, len(x)), size=rng.uniform(.72, 1.3, len(x)))
    s = P.Scene(fps=24, sky=P.ClearSky(elevation=23*P.DEGREES, azimuth=-2.4, haze=1.35, casts_shadows=True))
    s.add(P.Box(320, 300, .2, color="#87824f").shift(-.1 * P.OUT).rotate(.065, P.RIGHT, about_point=P.ORIGIN),
          P.Copies(tree(), rows), P.Haze(half_at=55, color="#d6e6eb"))
    s.camera.set(at=(1, -4.6, 2.65), look_at=(0, 0, 3.6), fov=48*P.DEGREES)
    s.play(s.camera.animate.set(at=(7, -17, 12), look_at=(0, 18, 3)), run_time=4)
    return s


if __name__ == "__main__":
    P.run(build())
