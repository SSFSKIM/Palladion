"""Eight seconds in which nothing but the light moves: once a year, at noon, the sun shines down to the water of this well.

The camera stands still at its edge. The sun is a list of seconds and angles (`P.stops`): its light goes down the far wall, finds
the bucket, then the water, and the well that was dark is lit from below. Then one drop falls, and all that light trembles.
"""

import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import numpy as np  # noqa: E402
import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402
from palladion.core import Light  # noqa: E402

DEEP, SUN, SKY, MOSS = 2.8, "#ffdca8", "#7fa6e6", "#46513a"
rng = np.random.default_rng(7)


def course(top, high, inner, thick, count, shift=0):
    """One ring of stones, as columns of a table: its upper edge at `top`, `high` high, the well's side at `inner`."""
    a = (np.arange(count) + shift)*math.tau/count
    r = inner + thick/2 + rng.uniform(-.015, .015, count)
    wide = 2*(inner + .05)*math.tan(math.pi/count)
    return np.c_[r*np.cos(a), r*np.sin(a), np.full(count, top - high/2), a, np.full(count, thick), wide*rng.uniform(.95, .995, count),
                 np.full(count, .97*high), rng.uniform(0, 1, count)]


def stones(courses, light, dark):
    t = np.concatenate(courses)
    return P.Copies(lambda r: P.Box(bevel=.07, color=r.tint, roughness=.85),
                    P.Rows(place=t[:, :3], turn=t[:, 3], size=t[:, 4:7], share=t[:, 7], deep=t[:, 2]/-DEEP,
                           tint=lambda r: P.interpolate_color(P.interpolate_color(light, dark, r.share), MOSS, .75*X.clip(r.deep, 0, 1)**2)))


def bucket(z):
    """A wooden bucket on a rope, its bottom at `z`."""
    wood, iron = dict(color="#2f2115", roughness=.7), dict(color="#23262b", roughness=.45, metalness=.6)
    body = P.SolidOfRevolution(P.Polygon((0, 0, 0), (.2, 0, 0), (.25, .42, 0), (.225, .42, 0), (.18, .05, 0), (0, .05, 0)), axis=P.UP, **wood)
    return P.Group(body.rotate(P.PI/2, axis=P.RIGHT, about_point=P.ORIGIN),
                   *(P.Torus(r, .012, **iron).move_to((0, 0, h)) for r, h in ((.215, .1), (.245, .34))),
                   P.Curve3D(lambda a: (.24*X.cos(a), 0, .4 + .3*X.sin(a)), t_range=(0, math.pi), thickness=.02, color="#23262b"),
                   P.Line3D((0, 0, .7), (0, 0, 9), thickness=.013, color="#b59a6a", roughness=.9)).shift((0, 0, z))


def build():
    # THE SHOT: the light goes down the wall; at 3 s it is on the bucket, at 4 s on the water; it stands overhead; at 5.6 s a drop falls.
    sun_at = P.stops({-1: 66, 3.2: 33, 5: 4, 9: -13})*P.DEGREES       # how far the sun is from overhead, on our side of the well
    since = X.time() - 5.6                                            # the drop
    back = P.stops({3.3: 0, 5: 1})*(1 + .25*X.sin(19*since)*P.stops({5.6: 0, 5.8: 1, 8: .2}))      # what the water throws back up

    high = .19
    wall = stones([course(-k*high, high, 1, .3, 25, .5*(k % 2)) for k in range(int(DEEP/high) + 2)], "#cbb48c", "#6f5f49")
    kerb = stones([course(.24, .24, .95, .5, 13)], "#e0d0b0", "#b39d7b")
    earth = P.SolidOfRevolution(P.Rectangle(width=.2, height=DEEP + .4).move_to((1.16, -.5*DEEP - .2, 0)), axis=P.UP, color="#2b251d")
    earth.rotate(P.PI/2, axis=P.RIGHT, about_point=P.ORIGIN)          # behind the stones, or the sun comes in between them

    def water(u, v):
        a = math.tau*v
        ring = X.clip((.8*since - u)/.15 + 1, 0, 1)*X.clip(since/.1, 0, 1)*X.exp(-1.1*X.maximum(since - 1.25*u, 0))
        return 1.05*u*X.cos(a), 1.05*u*X.sin(a), .007*ring*X.sin(24*(u - .8*since))/X.sqrt(1 + 6*u) - DEEP

    pool = P.ParametricSurface(water, u_range=(0, 1), v_range=(0, 1), color="#0f2f30", lines=False, roughness=.16)

    s = P.Scene(fps=60, background="#0a0d12")
    s.camera.set(at=(0, -.72, .55), look_at=(0, .3, -1.7), fov=64*P.DEGREES)

    # The sun, a little of the sky's blue in all shade, and what the water throws back: a panel that lies on it and shines up.
    way = (.35*X.sin(sun_at), -X.sin(sun_at), X.cos(sun_at))
    sky = Light(kind="fill", color=SKY)
    sky.illuminance = .22
    sun = P.Lamp(direction=way, illuminance=14, color=SUN)
    glow = P.Lamp((0, 0, .05 - DEEP), size=(1.3, 1.3), aim=P.ORIGIN, illuminance=1.5*back, color="#ffe2b0")
    beam = P.LightCone(tuple(.3*c for c in way), tuple(-9*c for c in way), radius=1, lamp=1, color=SUN, strength=.13)
    s.add(wall, kerb, earth, pool, bucket(-1.7), beam, sun, P.Mobject(sky), glow)
    s.wait(8)
    return s


if __name__ == "__main__":
    P.run(build())
