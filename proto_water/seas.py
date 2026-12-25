"""Seas to look at: WATER='north' or WATER='north,wind=20'."""
import os, sys, math
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))
import palladion as P
from palladion.core import Light
from palladion.water import Sea
name, *more = os.environ.get("WATER", "north").split(",", 1)
o = dict(wind=14, eye=(0, 0, 9), look=(60, 100, 2), fov=40, sun=(.35, .9, .30), sunlight=(4, 3.6, 3.1), sky="#6f8aa8", horizon="#b9c4cc", skylight=2.2, seconds=3, haze=9000, fps=24)
SEAS = dict(
    north={},
    gale=dict(wind=24, eye=(0, 0, 7), look=(60, 100, 6), sun=(.8, .5, .25), sky="#5c6b78", horizon="#98a3a8", sunlight=(4, 3.8, 3.4)),
    dawn=dict(wind=4, fetch=2e4, eye=(0, 0, 1.6), look=(20, 60, .4), sun=(.25, .95, .08), sunlight=(6, 3.2, 1.5), sky="#56648c", horizon="#f0b28a", skylight=1.5),
    air=dict(wind=11, eye=(0, 0, 1500), look=(1500, 2500, 0), sun=(.35, .8, .55), sky="#4c78b0", horizon="#b5cbe0", haze=30000),
    down=dict(wind=9, eye=(0, 0, 120), look=(6, 10, 0), sun=(.35, .8, .55)),
    foam=dict(wind=18, eye=(0, 0, 14), look=(12, 20, 0), sun=(.8, .1, .5), sunlight=(4, 3.8, 3.4)),
    storm=dict(wind=24, fetch=6e4, eye=(0, 0, 5), look=(-80, 60, 5), fov=32, sun=(-.8, -.2, .35), sky="#5c6b78", horizon="#aab4b8", sunlight=(4, 3.8, 3.4), haze=3000),
    low=dict(wind=5, eye=(0, 0, .1), look=(3, 6, .1), sun=(.35, .8, .35)),
)
o.update(SEAS[name])
if more: o.update(eval(f"dict({more[0]})"))
sun, light = o.pop("sun"), o.pop("sunlight")
eye, look = o.pop("eye"), o.pop("look")
d = [e - l for e, l in zip(eye, look)]
dist = math.sqrt(sum(v * v for v in d))
s = P.Scene(fps=o.pop("fps"), background=o["horizon"], camera=P.Camera(look_at=look, distance=dist, azimuth=math.atan2(d[1], d[0]), elevation=math.asin(d[2] / dist), fov=o.pop("fov") * P.DEGREES))
lamp = Light(kind="directional", casts_shadows=False)
lamp.color = tuple(v / max(light) for v in light)
lamp.translation = tuple(100 * v for v in sun)
lamp.aim((0, 0, 0), illuminance=max(light))
sky = Light(kind="sky", color=o.pop("sky"), horizon=o.pop("horizon"))
sky.illuminance = o.pop("skylight")
haze, seconds = o.pop("haze"), o.pop("seconds")
sea = Sea(**o)

s.add(P.Mobject(lamp), P.Mobject(sky), sea)
if haze: s.add(P.Haze(half_at=haze))
s.wait(seconds)
import atexit; atexit.register(lambda: print(sea.__dict__.get("report")))
P.run(s)
