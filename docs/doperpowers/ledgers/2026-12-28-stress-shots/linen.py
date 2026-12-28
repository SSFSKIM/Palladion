"""Washing on the line in a yard, the sun behind it: she comes to the sheet from the far side, a shadow that rises and grows sharp, and lays her hand on
it; the boy, whose face is lit by nothing but the cloth, lays his on hers. Six seconds, one set-up. What it asks of the engine: light through thin cloth,
shadows on it from behind, near and far ones, folds and hems that lie double. In metres. STILL=4.8 holds everything as it stands about then. PLAIN=1 leaves
out what the camera's finish adds.
"""
import math
import os

import numpy as np
import palladion as P
from palladion import expr as X

D = P.DEGREES
END, FPS = 6.0, 24
STILL = float(os.environ["STILL"]) if os.environ.get("STILL") else None
t = P.time() if STILL is None else STILL
LETS = float(os.environ.get("LETS", ".5"))                          # how much of what it scatters goes on through the linen

scene = P.Scene(fps=FPS, sky="#8fb0d8", background="#000000")
scene.sky.strength = .24
view = scene.camera


def person(name, at, turn, **more):
    return P.Figure(name, **more).rotate(turn * D, axis=P.OUT).shift((*at, 0))


# ---------------------------------------------------------------- the cloths on their line
LINE = 1.98
HX, HZ = .05, 1.03                                                  # where the two hands meet
MEET = 3.55
press = P.stops({2.75: 0, 3.15: 1, 7: 1}, time=t)


def cloth(x0, x1, foot, seed, off=0., hem=None, bulge=False, **look):
    """A cloth that hangs from x0 to x1 down to `foot`; `off` puts a second one that far behind it, `hem` = (u0, u1, v0, v1) is a part of it alone."""
    r = np.random.default_rng(seed)
    a, b, c = r.uniform(0, 6.28, 3)
    u0, u1, v0, v1 = hem or (0, 1, 0, 1)

    def place(u, v):
        u, v = u0 + (u1 - u0) * u, v0 + (v1 - v0) * v                # v from the line down
        x, fall = x0 + (x1 - x0) * u, v
        wind = .055 * fall * X.sin(1.15 * t + a) + .030 * fall * X.sin(2.3 * t + 3.1 * u + b)
        folds = .042 * (.30 + .70 * fall) * X.sin(13 * x + 1.6 * X.sin(2.6 * fall + a) + .8 * X.sin(.9 * t + c)) * (.7 + .3 * X.sin(5 * x + c)) + .014 * (1 - fall) * X.sin(37 * x + b)
        y = folds + wind
        z = LINE - .035 * X.sin(math.pi * (x + 2.1) / 4.2) - (LINE - foot) * fall - .008 * X.cos(17 * x)
        if bulge:
            near = X.exp(-((x - HX) * (x - HX) + (z - HZ) * (z - HZ)) / (.17 * .17))
            y = y + (-.022 - y) * near * press
        return x, y + off, z
    return P.ParametricSurface(place, u_range=(0, 1), v_range=(0, 1), lines=False, double_sided=True, **look)




def threads(n=1400, seed=4):
    """How much light the linen lets through from thread to thread: slubs along both, some thicker, as handwoven cloth has them."""
    r = np.random.default_rng(seed)

    def one():
        a = r.normal(0, 1, (n, n)).astype(np.float32)
        f = np.fft.rfft(a, axis=1)
        f *= np.exp(-(np.arange(f.shape[1]) / 16) ** 2)              # long along the thread
        a = np.fft.irfft(f, n, axis=1)
        a = .5 * a + .25 * (np.roll(a, 1, 0) + np.roll(a, -1, 0))
        return a / a.std()
    weave = 1 - .055 * (np.clip(one(), -1, 3) + np.clip(one().T, -1, 3))
    grey = np.clip(255 * weave / weave.max(), 0, 255).astype(np.uint8)
    return np.repeat(grey[..., None], 3, -1)


CLOTH = threads()
THIN = P.ImagePaint((CLOTH * min(1, 1.12 * LETS)).astype(np.uint8)) if not os.environ.get("EVEN") else LETS
LINEN = dict(color="#e6d9c0", roughness=.95, translucent=THIN)
main = (-1.02, .98, .30, 3)
sheet = [cloth(*main, bulge=True, resolution=(180, 110), **LINEN)]
for part in ((0, 1, 0, .035), (0, 1, .965, 1), (0, .016, 0, 1), (.984, 1, 0, 1)):        # its hems lie double
    sheet.append(cloth(*main, off=.0022, hem=part, bulge=True, resolution=(180, 6) if part[1] - part[0] > .5 else (4, 110), **LINEN))
red = [cloth(1.12, 1.86, .92, 7, resolution=(80, 60), color="#b4604c", roughness=.95, translucent=LETS)]
blue = [cloth(-1.98, -1.16, .72, 9, resolution=(80, 60), color="#3d6a8f", roughness=.95, translucent=LETS)]
line = P.Curve3D([(x, 0, LINE + .012 - .035 * math.sin(math.pi * (x + 2.1) / 4.2)) for x in np.linspace(-3.2, 3.2, 40)], thickness=.0035, color="#8d7a58", roughness=.9)
pegs = [P.Box(.014, .022, .085, bevel=.003, color="#a8814f", roughness=.8).move_to((x, 0, LINE - .012 - .035 * math.sin(math.pi * (x + 2.1) / 4.2)))
        for x in (-1.94, -1.20, -.99, -.33, .30, .95, 1.15, 1.82)]

# ---------------------------------------------------------------- the yard behind and before it
rng = np.random.default_rng(2)


def plaster(n=768, seed=8, base=(206, 184, 150), much=.045):
    """An old wall's colour: large stains, small ones, paler where it was mended."""
    r = np.random.default_rng(seed)
    k = np.hypot(*np.meshgrid(np.fft.fftfreq(n) * n, np.fft.rfftfreq(n) * n, indexing="ij"))
    f = np.fft.rfft2(r.normal(0, 1, (n, n))) / (2 + k) ** 1.35
    f[0, 0] = 0
    a = np.fft.irfft2(f, (n, n)); a /= a.std()
    return np.clip(np.array(base) * (1 + much * a[..., None] * np.array([.8, 1, 1.25])), 0, 255).astype(np.uint8)


ground = P.Box(40, 40, .2, color="#8c7a63", roughness=.95).move_to((0, 6, -.1))
flags = [P.Box(.66, .46, .05, bevel=.012, color=str(rng.choice(["#a08d73", "#93816a", "#a8967c", "#8a7862"])), roughness=.9).move_to((x + (.34 if j % 2 else 0) + rng.uniform(-.01, .01), y, -.012 + rng.uniform(-.006, .006)))
         for j, y in enumerate(np.arange(-3.4, 9, .48)) for x in np.arange(-4.9, 5.2, .68)]
FAR = 9.0                                                           # where the house stands
house = [P.Box(18, .4, 4.7, color=P.ImagePaint(plaster(), repeat=(4, 1)), roughness=.95).move_to((0, FAR + .2, 2.35)),
         P.Box(18, .10, .62, color=P.ImagePaint(plaster(seed=3, base=(150, 124, 104)), repeat=(8, 1)), roughness=.95).move_to((0, FAR - .04, .31)),
         P.Box(18.6, .9, .14, color="#8a5a41", roughness=.9).move_to((0, FAR - .05, 4.72))]
for x, z, w, h in ((-4.1, 2.25, .92, 1.35), (3.75, 2.25, .92, 1.35), (-1.6, 2.25, .92, 1.35)):
    house += [P.Box(w, .06, h, color="#1c2226", roughness=.25).move_to((x, FAR - .02, z)),
              P.Box(w + .22, .10, .09, color="#b7a385", roughness=.9).move_to((x, FAR - .05, z - h / 2 - .045)),
              P.Box(.04, .05, h, color="#d8ccb4", roughness=.7).move_to((x, FAR - .06, z))]
    for side in (-1, 1):
        house.append(P.Box(.46, .04, h + .04, bevel=.006, color="#4f7a72", roughness=.75).move_to((x + side * (w / 2 + .25), FAR - .05, z)))
        house += [P.Box(.38, .012, .012, color="#3d625b", roughness=.8).move_to((x + side * (w / 2 + .25), FAR - .075, z + k)) for k in np.linspace(-h / 2 + .08, h / 2 - .08, 14)]
posts = [P.Cylinder(radius=.045, height=2.35, color="#6b4d33", roughness=.8).move_to((x, 0, 1.17)) for x in (-3.2, 3.2)]
pot = P.SolidOfRevolution(P.Polygon((0, 0, 0), (.13, 0, 0), (.21, .16, 0), (.20, .30, 0), (.14, .38, 0), (.17, .43, 0), (.15, .43, 0), (.12, .38, 0), (0, .36, 0)), axis=P.UP, color="#a8553a", roughness=.8).rotate(90 * D, axis=P.RIGHT)
pot.shift(np.array((-1.55, 2.6, 0)) - np.array(pot.get_center()) + (0, 0, .235))
basket = P.SolidOfRevolution(P.Polygon((0, 0, 0), (.20, 0, 0), (.27, .24, 0), (.255, .24, 0), (.19, .02, 0), (0, .02, 0)), axis=P.UP, color="#b08a52", roughness=.9).rotate(90 * D, axis=P.RIGHT)
basket.shift(np.array((-.78, -.62, 0)) - np.array(basket.get_center()) + (0, 0, .14))


def branch(at, many, size, seed):
    """A twig's end with its leaves, as one mesh: it hangs out of the picture, and its shadow lies on the sheet."""
    r = np.random.default_rng(seed)
    pts, tri = [], []
    for _ in range(many):
        c = r.normal(0, 1, 3) * size
        way, up = r.normal(0, 1, 3) + (0, 0, -.6), r.normal(0, 1, 3)
        way /= np.linalg.norm(way)
        side = np.cross(way, up); side /= np.linalg.norm(side)
        long, wide = r.uniform(.055, .095), r.uniform(.016, .024)
        k = len(pts)
        pts += [c, *(c + way * long * s + e * side * wide * w for s, w in ((.25, .8), (.5, 1), (.75, .7)) for e in (-1, 1)), c + way * long]
        tri += [(k, k + 1, k + 2), (k + 1, k + 3, k + 2), (k + 2, k + 3, k + 4), (k + 3, k + 5, k + 4), (k + 4, k + 5, k + 6), (k + 5, k + 7, k + 6)]
    return P.Mesh(np.array(pts) + at, np.array(tri), color="#5f7d35", roughness=.6, double_sided=True, translucent=.35)


leaves = [branch(np.array(at), many, size, k).rotate((2.4 * X.sin(1.5 * t + k) + 1.1 * X.sin(3.7 * t + 2 * k)) * D, axis=P.OUT, about_point=(-1.2, at[1], 3.4))
          for k, (at, many, size) in enumerate((((-.42, 1.30, 2.72), 70, (.17, .10, .11)), ((-.14, 1.55, 2.92), 60, (.16, .10, .09)), ((-.72, 1.10, 2.50), 60, (.12, .08, .12))))]

# ---------------------------------------------------------------- the two
mum, boy = person("two-mother", (.10, 1.95), 0, eye_light=.6), person("two-boy", (.40, -.32), 258, eye_light=.9)
STAND, LOOKS = (-.30, .37), (.80, -.60)                             # where she stops, and to where she is turned: her shadow is seen from the side
HER_FACE = (-.36, 0, 1.31)                                          # where the shadow of her face lies on the cloth
palm = {"at": (HX, .034, HZ + .01), "palm": "forward", "fingers": "up", "with": "palm", "flat": .9}
MUM = {0: {"gaze": {"at": (HX, 0, HZ), "head": .5}},
       2.55: {"right hand": palm, "left hand": {"at": "left side", "relaxed": 1}},
       3.0: {"gaze": {"at": (1.0, 0, 1.22), "head": .8}},           # past him, and so her shadow is a face seen from the side that looks at him
       4.6: {"head": {"nod": .08}}}
BOY = {0: {"gaze": {"at": (-.9, -.5, .35), "head": .6}, "right hand": {"at": "right side", "relaxed": 1}, "left hand": {"at": "left side", "relaxed": 1}},
       1.2: {"gaze": {"at": (-.25, 0, 1.05), "head": .7}, "brows": {"up": .5}, "eyes": {"wide": .3}, "mouth": {"oh": .1}},
       2.9: {"gaze": {"at": (HX, 0, HZ), "head": .5}},
       MEET: {"right hand": {"at": (HX + .03, -.046, HZ + .02), "palm": "forward", "fingers": "up", "with": "palm", "flat": .9}},
       4.3: {"mouth": {"smile": .8}, "eyes": {"smile": .4}, "brows": {"up": .3}},
       4.7: {"gaze": {"at": HER_FACE, "head": .7}}}

# ---------------------------------------------------------------- the light: one sun behind it all, over the house, and a dim sky
SUN = (.30, 1, .68)
sun = P.Lamp(direction=SUN, color="#ffd9a8", illuminance=float(os.environ.get("SUN", 13)), angular_size=1.0 * D)
scene.add(ground, *flags, *house, *posts, pot, basket, line, *pegs, *sheet, *red, *blue, *leaves, mum, boy, sun)

go = P.stops({-1: 0, 7: 1}, time=t)
view.set(at=(-.50 + .14 * go, -3.35 + .42 * go, 1.16), look_at=(-.02, 0, 1.17), fov=27 * D)
if os.environ.get("PLAIN"):
    view.finish = None

if STILL is None:
    scene.play(P.Walk(mum, to=STAND, facing=LOOKS, run_time=2.7), P.Act(mum, MUM), P.Act(boy, BOY, blinks=(1.0, 3.2)), P.Wait(END))
else:
    far = min(1, STILL / 2.6)
    mum.rotate(far * math.atan2(LOOKS[0], -LOOKS[1]), axis=P.OUT, about_point=(.10, 1.95, 0)).shift((far * (STAND[0] - .10), far * (STAND[1] - 1.95), 0))
    for who, says in ((mum, MUM), (boy, BOY)):
        now = {}
        for at, pose in says.items():
            now |= pose if at <= STILL else {}
        who.alive.set_value(0)
        who.set_pose(now)
    scene.play(P.Wait(1))
P.run(scene)
