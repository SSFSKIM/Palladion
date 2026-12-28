"""Kingfisher blue. Each overlapping enamel scale follows the curve of the bangle.
Call build(flat=True) for the same cut stones on tangent planes."""

from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402
from palladion.core import Light  # noqa: E402


def ring(u, v):
    r = 2 + .58 * X.cos(v)
    return r * X.cos(u), r * X.sin(u), .58 * X.sin(v)


def scale(r, flat):
    # A rounded shield, the dark groove and the polished, raised lip all cut from one blank.
    count = 48
    a = np.arange(count)*P.TAU/count
    x, y = np.cos(a), np.sin(a)
    points, colours, faces = [], [], []
    for radius, z, colour in [(1, 0, "#352437"), (.982, .014, "#e7a660"), (.94, .021, "#fff3b6"),
                              (.91, .018, "#f3bd72"), (.88, .009, "#19373a"), (.82, .016, "#9fbab7"),
                              (.55, .035, "#fffeeb"), (.22, .047, "#ffffff")]:
        i = len(points) + np.arange(len(a))
        j = np.roll(i, -1)
        if len(points):
            faces.extend(np.r_[np.c_[i-count, j-count, j], np.c_[i-count, j, i]])
        points.extend(np.c_[.211 * radius * x * (1 - .09*y), .331 * radius * y, z + .05 * (1 + radius*y)])
        colours.extend([colour] * len(a))
    faces.extend(np.c_[i, j, np.full(len(i), len(points))])
    points.append((0, 0, .10))
    colours.append("#ffffff")
    stone = P.Mesh(points, faces, normals="smooth", double_sided=True, vertex_colors=colours, color=r.tint,
                   roughness=.35, metalness=.45, coat=.38)
    return stone if flat else stone.bent_by(r.on)


def lamp(at, size, light, color):
    panel = Light(kind="rectangle", size=size, color=color, casts_shadows=True)
    panel.translation = at
    return P.Mobject(panel.aim((0, -1, 0), illuminance=light))


def build(flat=False):
    scene = P.Scene(fps=24, look="soft", background="#081621")
    band = P.ParametricSurface(ring, u_range=(0, P.TAU), v_range=(0, P.TAU), resolution=(192, 96), color="#113542", metalness=.65)
    i, j = np.indices((32, 10)).reshape(2, -1)
    uv = np.c_[(i + .5*(j % 2)) * P.TAU/32, j * P.TAU/10]
    size = np.c_[1 + .29*np.cos(uv[:, 1]), np.ones(len(i)), np.ones(len(i))]
    palette = ["#1d506e", "#16918a", "#114565", "#35beb1", "#27849c", "#0b3852", "#367492"]
    colours = ["#ffc277" if (k + 2*m) % 16 == 8 else palette[(3*k + m) % len(palette)] for k, m in zip(i, j, strict=True)]
    rows = P.Rows.on(band, uv=uv, along="u", size=size, tint=colours, offset=.012)
    scene.add(band, P.Copies(lambda r: scale(r, flat), rows),
              lamp((-3, -4, 5), (4, 1.5), 7, "#fff1df"), lamp((1, 3, 3), (4, 2), 6, "#90d9ff"),
              lamp((4, -3, 1), (.7, 3), 4, "#ffcc94"), P.Mobject(Light(kind="fill", color="#697889")))
    scene.camera.set(look_at=(0, -.61, 0), distance=8.8, azimuth=-114*P.DEGREES, elevation=27*P.DEGREES,
                     fov=26*P.DEGREES, vignette=.55)
    scene.play(scene.camera.animate.set(look_at=(.05, -1.98, .21), distance=4.1, azimuth=-65*P.DEGREES,
                                       elevation=21*P.DEGREES), run_time=4)
    return scene


if __name__ == "__main__":
    P.run(build())
