"""The clockmaker's tide dial. On the brass scale every fifth tick is long; on a turning wire, every twelfth bead is a moon."""

from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion.core import Light  # noqa: E402

D = P.DEGREES
GOLD = dict(color="#edba69", metalness=.86, roughness=.28)
BRONZE = dict(color="#a45b2a", metalness=.78, roughness=.33)
INK = dict(color="#112737", coat=.5, roughness=.38)
PEARL = dict(color="#fff0cf", roughness=.22, coat=.7)


def lamp(at, size, light, color):
    l = Light(kind="rectangle", size=size, color=color, casts_shadows=True)
    l.translation = at
    return P.Mobject(l.aim((0, 0, .2), illuminance=light))


def dial():
    yield P.Box(16, 16, .2, color="#193840", roughness=.83).shift(.1 * P.IN)
    for r, z, h, finish in [(2.27, .08, .16, BRONZE), (2.21, .16, .12, INK), (2.13, .21, .10, GOLD), (2.04, .25, .06, INK),
                            (1.70, .28, .06, BRONZE), (1.64, .31, .045, dict(color="#0b5362", coat=.6, roughness=.34))]:
        yield P.Cylinder(r, h, bevel=.016, **finish).shift(z * P.OUT)
    for r, z, w in [(2.24, .12, .024), (2.17, .19, .015), (2.05, .27, .016), (1.78, .28, .009), (1.69, .31, .019), (1.625, .333, .01)]:
        yield P.Torus(r, w, **GOLD).shift(z * P.OUT)

    # The edge of an inlaid ring, with the rivets just inside it.
    a = np.arange(240) * P.TAU / 240
    rim = np.c_[np.cos(a), np.sin(a), np.zeros(len(a))]
    i, j = np.arange(240), np.roll(np.arange(240), -1)
    plate = P.Mesh(np.r_[2.135 * rim, 2.07 * rim], np.r_[np.c_[i, j, j+240], np.c_[i, j+240, i+240]], **BRONZE)
    plate.shift(.266 * P.OUT)
    studs = P.Rows.along(plate, 96, edges=lambda e: len(e.normals) == 1 and np.linalg.norm(e.place[:2]) > 2.1, inset=.032)
    yield plate
    yield P.Copies(P.Sphere(radius=.021, **GOLD), studs)

    scale = P.Curve3D(lambda t: (1.98*P.expr.cos(t), 1.98*P.expr.sin(t), .282), (0, P.TAU), thickness=.008, **GOLD)
    yield scale
    ticks = P.Rows.along(scale, 120, size=lambda r: (1, P.expr.where(P.expr.cos(24*P.TAU*r.along) > .9, 2.6, 1), 1))
    yield P.Copies(P.Box(.017, .068, .014, bevel=.004, **GOLD).shift(.034 * P.UP), ticks)

    rng = np.random.default_rng(84)
    a, r = rng.uniform(0, P.TAU, 175), np.sqrt(rng.uniform(.2, 2.48, 175))
    stars = P.Rows(place=np.c_[r*np.cos(a), r*np.sin(a), np.full(len(r), .335)], size=rng.uniform(.4, 1.55, len(r)))
    yield P.Copies(P.Sphere(radius=.01, **PEARL), stars)


def sun():
    for i in range(24):
        h = .39 if i % 2 else .52
        yield P.Cone(.034, h, direction=P.RIGHT, **GOLD).move_to((.20 + .5*h, 0, .38)).rotate(i*15*D, about_point=P.ORIGIN)
    yield P.Cylinder(.335, .13, bevel=.03, **BRONZE).shift(.42*P.OUT)
    yield P.Torus(.30, .037, **GOLD).shift(.495*P.OUT)
    yield P.Sphere((0, 0, .50), .28, color="#eda343", metalness=.34, coat=.8, roughness=.2).stretch(.57, 2)


def build():
    s = P.Scene(fps=24, look="soft", background="#061722")
    s.add(*dial(), *sun(), lamp((-3, -2, 4), (3, 1), 6, "#ffd5a2"), lamp((2, 4, 5), (1, 4), 4, "#92d4ff"),
          lamp((4, -2, 2), (.6, 2.5), 2, "#ffdbab"), P.Mobject(Light(kind="fill", color="#536672")))
    for i, (a, b, tilt, speed) in enumerate([(1.53, 1.18, 15, .45), (1.06, .87, -37, -.67)]):
        wire = P.Curve3D(lambda t: (a*P.expr.cos(t), b*P.expr.sin(t), .55 + .075*P.expr.sin(2*t)), (0, P.TAU), thickness=.014, **GOLD)
        wire.rotate(tilt*D, about_point=P.ORIGIN)
        beads = P.Rows.along(wire, 48, size=lambda r: P.expr.where(P.expr.cos(4*P.TAU*r.along) > .99, 2.45, 1.))
        stones = P.Copies(P.Sphere(radius=.042, **PEARL) if i else P.Sphere(radius=.046, color="#cf3f28", roughness=.23, coat=.85), beads)
        wire.rotate(speed * P.time(), about_point=P.ORIGIN)
        s.add(wire, stones)

    view = s.camera
    view.set(look_at=(0, -.12, .18), distance=8.9, azimuth=-115*D, elevation=48*D, fov=26*D, exposure=-.3, vignette=.8)
    s.play(view.animate.set(look_at=(.4, -.58, .42), distance=4.5, azimuth=-64*D, elevation=27*D), run_time=4, rate_func=P.linear)
    return s


if __name__ == "__main__":
    P.run(build())
