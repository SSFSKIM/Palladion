"""Surfaces given as formulas, with triangles by the picture or on a grid that is stated, seen by a camera that moves: the
surfaces of the trial (cpp/eval/testing/surfaces.cpp) and some bodies that touch.

    SHAPE=storm FORM=auto python3 scene.py --out DIR --build

SHAPE   storm, wind, ripple, crease, sphere, torus, sheet, bodies, waves_near
FORM    auto; stated: the grid that somebody would set by hand; or a number, that many times the stated grid each way
MOVE    flight; zoom: the camera goes in from afar to close by; still: at LATE, as a share of the way
N, FPS  frames in all, and to a second. LOOK=lit or value: coloured by height, with lines
"""
import math
import os

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light

E = os.environ.get
SHAPE, FORM, MOVE = E("SHAPE", "storm"), E("FORM", "auto"), E("MOVE", "flight")
N, FPS, LATE = int(E("N", "48")), int(E("FPS", "24")), float(E("LATE", "0"))
TAU = 2 * math.pi
shown = N / FPS  # seconds
scene = P.Scene(fps=FPS, background="#203040", camera=P.Camera(near=.02, far=4000.))
way = X.lift(LATE) if MOVE == "still" else X.time() / shown  # from 0 to 1


def grid(nu, nv):
    if FORM == "auto":
        return "auto"
    times = 1. if FORM == "stated" else float(FORM)
    return max(2, round(nu * times)), max(2, round(nv * times))


def eased(a, b):  # of a distance: the same share of it in the same time
    return a * X.exp(way * math.log(b / a)) if MOVE == "zoom" else a


def waves(k, amp, omega, phase, dx, dy):
    def f(u, v):
        x, y = (u - .5) * 160, v * 130 - 10
        t = X.time() if MOVE != "still" else X.lift(LATE * shown)
        r = [x, y, 0]
        for a, kk, o, p, cx, cy in zip(*(np.asarray(z).tolist() for z in (amp, k, omega, phase, dx, dy)), strict=True):
            q = kk * (cx * x + cy * y) - o * t + p
            s = X.sin(q)
            r = [r[0] - cx * a * s, r[1] - cy * a * s, r[2] + a * X.cos(q)]
        return tuple(r)
    return f


def sea(which):
    if which == "storm":  # perf/workloads/sea's
        rng = np.random.default_rng(5)
        length = 60 * .8 ** np.arange(24.)
        turn = rng.normal(0, .5, 24)
        amp = .11 * length / TAU
        phase = rng.uniform(0, 6.28, 24)
    else:  # the same slope in every octave of lengths from 150 m to 8 cm
        rng = np.random.default_rng(9)
        length = 150 * (.08 / 150) ** (np.arange(96) / 95)
        amp = math.sqrt(.08 / 96) * length / TAU
        turn = rng.normal(0, .6, 96)
        phase = rng.uniform(0, 6.28, 96)
    k = TAU / length
    return waves(k, amp, np.sqrt(9.81 * k), phase, np.cos(turn), np.sin(turn))


def add(f, res, u=(0, 1), v=(0, 1), **look):
    cells = grid(*res)
    if cells == "auto" or max(cells) <= 2000:
        scene.add(P.ParametricSurface(f, u_range=u, v_range=v, resolution=cells, **look))
        return
    pieces = [-(-n // 2000) for n in cells]  # no surface has more points than four million
    for i in range(pieces[0]):
        for j in range(pieces[1]):
            part = [(r[0] + (r[1] - r[0]) * k / n, r[0] + (r[1] - r[0]) * (k + 1) / n) for r, k, n in ((u, i, pieces[0]), (v, j, pieces[1]))]
            scene.add(P.ParametricSurface(f, u_range=part[0], v_range=part[1], resolution=tuple(-(-n // k) for n, k in zip(cells, pieces, strict=True)), **look))


def ball(c, r):
    return lambda u, v: (c[0] + r * X.sin(math.pi * v) * X.cos(TAU * u), c[1] + r * X.sin(math.pi * v) * X.sin(TAU * u), c[2] - r * X.cos(math.pi * v))


def ring(c, a, b):
    return lambda u, v: (c[0] + (a + b * X.cos(TAU * v)) * X.cos(TAU * u), c[1] + (a + b * X.cos(TAU * v)) * X.sin(TAU * u), c[2] + b * X.sin(TAU * v))


def bent(u, v):  # a sheet that rolls up into a tube
    h = way * way * (3 - 2 * way)
    k = X.maximum(3 * h, 1e-4)
    r = 1 / k + X.sin(v * 7 + u * 3) * (.12 * h)
    return X.sin(u * k) * r, v, 1 / k - X.cos(u * k) * r


value = dict(color_by="height", lines=True) if E("LOOK", "lit") == "value" else {}
fov = math.radians(38)
if SHAPE in ("storm", "wind", "waves_near"):
    add(sea("wind" if SHAPE == "wind" else "storm"), (1500, 1270), **(value or dict(color="#1d4d5c", roughness=.3)))
    go = 0 * way if MOVE == "zoom" else way
    scene.camera.set(look_at=(3 * go, 40 + 2.5 * go, .4 * go), distance=eased(9 if SHAPE == "waves_near" else 52, 6), elevation=math.radians(11), azimuth=math.radians(-90), fov=fov)
elif SHAPE == "ripple":
    add(lambda u, v: (u, v, 6 * X.sin(r := X.sqrt(u * u + v * v) + 1e-9) / r), (1000, 1000), (-200, 200), (-200, 200), **(value or dict(color="#3f7f6f", roughness=.35)))
    scene.camera.set(look_at=(4 * way, 3 * way, 0), distance=eased(48.4, 5), elevation=math.radians(19.3), azimuth=math.radians(-80), fov=fov)
elif SHAPE == "crease":
    add(lambda x, y: (x, y, .8 * X.sqrt((d := x * .8 + y * .6 - .3) * d + 1.6e-5) + .15 * X.sin(x * .7)), (1000, 1000), (-10, 10), (-10, 10), **(value or dict(color="#8c8c88", roughness=.5)))
    scene.camera.set(look_at=(.8 * way, .6 * way, .8), distance=eased(14.2, 1.5), elevation=math.radians(21.5), azimuth=math.radians(-81), fov=fov)
elif SHAPE == "sheet":
    add(bent, (400, 200), (-2, 2), (-2, 2), **(value or dict(color="#c8553d", roughness=.35)))
    scene.camera.set(look_at=(0, 0, .3), distance=eased(8.5, 2), elevation=math.radians(25.8), azimuth=math.radians(-67), fov=fov)
elif SHAPE in ("sphere", "torus"):
    if SHAPE == "sphere":
        add(ball((0, 0, 0), 1), (200, 100), **(value or dict(color="#c8553d", roughness=.35)))
    else:
        add(ring((0, 0, 0), 2, .7), (200, 100), **(value or dict(color="#3c8fd8", roughness=.3)))
    far = 3.86 if SHAPE == "sphere" else 8.06
    aim = (0, 0, 0) if MOVE != "zoom" else (0, 0, 1 if SHAPE == "sphere" else .7)
    scene.camera.set(look_at=aim, distance=eased(far * (6 if MOVE == "zoom" else 1), .4), elevation=math.radians(21.3 if SHAPE == "sphere" else 29.7),
                     azimuth=math.radians(-90) + .5 * way, fov=fov)
else:  # bodies that touch: spheres on a floor and on one another, a ring, a wavy cloth, a bowl
    add(lambda u, v: (12 * u - 6, 12 * v - 6, 0 * u), (2, 2), color="#8c8c88", roughness=.6)
    add(ball((-1.05, 0, .8), .8), (100, 50), color="#c8553d", roughness=.35)
    add(ball((.35, -.25, .62), .62), (100, 50), color="#e0b040", roughness=.2, metalness=.6)
    add(ring((1.75, .1, .2), .62, .2), (120, 48), color="#3c8fd8", roughness=.3)
    add(ball((1.75, .1, .62), .5), (100, 50), color="#7fb069", roughness=.5, lines=(12, 8))
    add(lambda u, v: (5 * u - 2.5, 1.9 + .25 * X.sin(TAU * (3 * u + .3 * v)), 2.2 * v + .06 * X.sin(TAU * 5 * u)), (200, 60), color="#9060a0", roughness=.4)
    add(lambda u, v: (-.35 + .5 * v * X.cos(TAU * u), -1.5 + .5 * v * X.sin(TAU * u), .03 + .35 * v * v + .015 * X.cos(TAU * 9 * u) * v), (160, 32), color="#d8d8d0", roughness=.25)
    scene.camera.set(look_at=(.1, 0, .55), distance=eased(7.2, 2.), elevation=math.radians(14), azimuth=X.lift(math.radians(-78)) + .3 * way, fov=math.radians(30))
sun = Light(kind="directional", color=(1., .92, .8), angular_size=math.radians(1), casts_shadows=True)
sun.translation = (3, -4, 5)
sun.aim((0, 0, 0))
sun.illuminance = 3.
sky = Light(kind="sky", color=(.4, .48, .56), horizon=(.45, .48, .5), ground=(.1, .1, .1), casts_shadows=True)
sky.illuminance = 1.
scene.add(P.Mobject(sun), P.Mobject(sky))
scene.wait(shown)
P.run(scene)
