"""What a script says of a sea: WATER=ship|grow|wave|lake|shape|points"""
import os, sys, math
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "python"))
import palladion as P
from palladion.core import Light
from palladion.water import Sea
what = os.environ.get("WATER", "ship").split(",")[0]
def camera(eye, look, fov):
    d = [e - l for e, l in zip(eye, look)]
    dist = math.sqrt(sum(v * v for v in d))
    return P.Camera(look_at=look, distance=dist, azimuth=math.atan2(d[1], d[0]), elevation=math.asin(d[2] / dist), fov=fov * P.DEGREES)
def scene(eye, look, fov=36, sun=(.5, .7, .45), light=(4, 3.6, 3.1), sky="#6f8aa8", horizon="#b9c4cc", haze=9000):
    s = P.Scene(fps=24, background=horizon, camera=camera(eye, look, fov))
    lamp = Light(kind="directional", casts_shadows=True)
    lamp.color, lamp.translation = tuple(v / max(light) for v in light), tuple(100 * v for v in sun)
    lamp.aim((0, 0, 0), illuminance=max(light))
    up = Light(kind="sky", color=sky, horizon=horizon); up.illuminance = 2.2
    s.add(P.Mobject(lamp), P.Mobject(up), P.Haze(half_at=haze))
    return s
def ship():
    hull = P.Box(24, 6, 5, bevel=1, color="#8c2f2a").shift((0, 0, .5))
    house = P.Box(5, 4.5, 5, bevel=.3, color="#e9e6dc").shift((-6, 0, 5))
    mast = P.Box(.4, .4, 9, color="#444444").shift((4, 0, 7))
    return P.Group(hull, house, mast)
if what == "ship":
    s = scene((-30, -50, 9), (0, 0, 2)); sea = Sea(wind=13, fetch=1e5)
    boat = ship().always.float_on(sea)
    s.add(sea, boat, *(P.Sphere(radius=.5, color="#ffb000").shift((x, -22, 0)).always.float_on(sea) for x in (-14, -7, 0, 7)))
    s.wait(4)
elif what == "points":  # small balls whose middle lies on the water: half of each must be seen
    s = scene((0, -14, 5), (0, 0, 0)); sea = Sea(wind=7, fetch=2e4)
    s.add(sea, *(P.Sphere(radius=.15, color="#ff5020").always.move_to(sea.point_at((x, y))) for x in range(-4, 5, 2) for y in range(-6, 3, 2)))
    s.wait(3)
elif what == "grow":
    s = scene((0, 0, 6), (60, 60, 2)); sea = Sea(wind=3); s.add(sea)
    s.play(sea.animate(run_time=4).set(wind=20))
    s.wait(1)
elif what == "wave":
    s = scene((-70, -90, 6), (0, 0, 7), fov=44); sea = Sea(wind=16, fetch=6e4); sea.add_wave(18, at=(0, 0), when=2.5, way=(-.4, -1), length=170); s.add(sea, ship().shift((-40, -30, 0)).always.float_on(sea))
    s.wait(5)
elif what == "lake":
    s = scene((-16, -22, 7), (0, 0, 0)); sea = Sea(wind=4, size=(20, 30), depth=2, color="#0c3a30"); s.add(sea, P.Box(60, 60, 1, color="#6b7a4a").shift((0, 0, -1.2)))
    s.wait(2)
elif what == "shape":
    s = scene((0, -40, 9), (0, 0, 0)); X = P.expr
    sea = Sea(wind=5, fetch=5e3, swell=0, shape_by=lambda x, y: 2.5 * X.exp(-(x * x + y * y) / 60) * X.cos(X.sqrt(x * x + y * y + .1) * .9 - 3 * X.time())); s.add(sea)
    s.wait(2)
elif what == "lagoon":
    import numpy as np
    s = scene((-30, -60, 22), (10, 10, 0), fov=44, sun=(.3, .35, .8), light=(7, 6.7, 6.2), sky="#4a86c8", horizon="#b9d4e6")
    ground = lambda x, y: -7 * (1 - np.exp(-((x - 20) ** 2 + (y - 20) ** 2) / 900)) + 1.6 * np.exp(-((x - 20) ** 2 + (y - 20) ** 2) / 260) - .5 + .5 * np.sin(x * .23) * np.cos(y * .19 + x * .05)
    sea = Sea(wind=4, fetch=2e3, size=(300, 300), at=(20, 60), depth=6, ground=ground, ground_color="#e2d3a6")
    n = np.linspace(-1, 1, 160); gx, gy = np.meshgrid(20 + 26 * n, 20 + 26 * n); gz = ground(gx, gy); i = np.arange(159 * 160).reshape(159, 160)[:, :-1].ravel()
    land = P.Mesh(np.stack([gx, gy, gz], -1).reshape(-1, 3), np.concatenate([np.stack([i, i + 1, i + 161], 1), np.stack([i, i + 161, i + 160], 1)]), color="#e2d3a6")
    s.add(sea, land); s.wait(3)
elif what == "rain":
    s = scene((0, -7, 1.7), (0, 0, 0), sun=(.5, .7, .45), light=(.6, .6, .6), sky="#8b949c", horizon="#a9b0b4", haze=120)
    sea = Sea(wind=2.5, fetch=150, swell=0, rain=.8, color="#0c2422"); s.add(sea, P.Box(3, 1.4, 1, bevel=.2, color="#7a4a2a").shift((.5, 2, .2)).always.float_on(sea)); s.wait(3)
elif what == "river":
    s = scene((0, -30, 60), (0, 0, 0), fov=40, sun=(.5, .3, .6)); sea = Sea(wind=3, fetch=300, size=(30, 200), current=(0, 2.2), color="#1c2f22", depth=3)
    bank = lambda k: P.Box(60, 200, 3, bevel=.8, color="#5f7440").shift((k * 43, 0, .2)); s.add(sea, bank(1), bank(-1)); s.wait(3)
elif what == "alone":
    s = P.Scene(); sea = Sea(wind=9); s.add(sea); s.wait(1)
import atexit; atexit.register(lambda: print(sea.__dict__.get("report")))
P.run(s)
