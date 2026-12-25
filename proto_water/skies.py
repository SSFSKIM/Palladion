"""Seas under a computed sky: WATER=noon|low|dusk|storm|air|flat|hill|default"""
import os, sys, math
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))
import palladion as P
D = P.DEGREES
what = os.environ.get("WATER", "noon").split(",")[0]
def look(eye, at=(0, 0, 0), fov=40):
    d = [e - l for e, l in zip(eye, at)]; r = math.sqrt(sum(v * v for v in d))
    return P.Camera(look_at=at, distance=r, azimuth=math.atan2(d[1], d[0]), elevation=math.asin(d[2] / r), fov=fov * D)
def boat(): return P.Group(P.Box(24, 6, 5, bevel=1, color="#8c2f2a").shift((0, 0, .5)), P.Box(5, 4.5, 5, bevel=.3, color="#e9e6dc").shift((-6, 0, 5)))
skies = dict(noon=dict(elevation=42 * D, clouds=.35), low=dict(elevation=9 * D, clouds=.5, from_camera=165 * D), dusk=dict(elevation=-2.5 * D, clouds=.45, from_camera=170 * D),
             storm=dict(elevation=16 * D, clouds=1, haze=3), air=dict(elevation=30 * D, clouds=.2, from_camera=150 * D), flat=dict(elevation=3 * D, clouds=.4, from_camera=180 * D),
             hill=dict(elevation=14 * D, clouds=.5), default={})
eyes = dict(noon=((-40, -60, 9), (0, 0, 3)), low=((0, -40, 5), (0, 0, 4)), dusk=((0, -40, 5), (0, 0, 5)), storm=((-60, -70, 7), (0, 0, 6)), air=((0, -1400, 700), (0, 0, 0)),
            flat=((0, -12, 1.6), (0, 0, 1.4)), hill=((0, -60, 12), (0, 0, 6)), default=((-40, -60, 9), (0, 0, 3)))
winds = dict(noon=9, low=7, dusk=5, storm=24, air=13, flat=2, default=9)
s = P.Scene(fps=24, sky=P.ClearSky(**skies[what]) if skies[what] else None, camera=look(*eyes[what]))
if what == "hill":
    X = P.expr
    s.add(P.ParametricSurface(lambda u, v: (u, v, 5 * X.sin(u * .06) * X.cos(v * .05) + 9 * X.exp(-((u - 20) ** 2 + (v - 40) ** 2) / 900)), u_range=(-200, 200), v_range=(-100, 300), resolution=200, color="#7d8a4e"),
          P.Sphere(radius=4, color="#d8d4cc").shift((-6, -5, 8)))
else:
    sea = P.Sea(wind=winds[what]); s.add(sea)
    if what != "air" and what != "flat": s.add(boat().always.float_on(sea))
s.wait(2)
P.run(s)
