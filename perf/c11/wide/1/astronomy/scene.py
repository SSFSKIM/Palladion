"""How astronauts will observe the Moon: through a window, over a shoulder, as the Earth goes down behind the far side."""
import math
from pathlib import Path

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light

import pose
from pose import AT, BOUNCE, CAMERA, CORNER, ELBOW, EYE, FOV, H, HEAD, LAMP, MOONLIGHT, NAPE, NECK, W, Rb, Rc, Rh

HERE = Path(__file__).parent if "__file__" in globals() else Path(".")
KEY = 7.0                         # the blue outside the window; look.slang puts the Moon and the Earth there
T = 8.0

scene = P.Scene(fps=60, fill_light=0)
scene.core.background = (0.0, 0.0, KEY)
cam = scene.camera
t = X.time()


def ease(a, b):
    """0 before a, 1 after b, softly."""
    s = X.minimum(X.maximum((t - a) / (b - a), 0.0), 1.0)
    return s * s * s * (s * (s * 6 - 15) + 10)


def part(name, R, at, **look):
    d = np.load(HERE / "art" / f"{name}.npz")
    if "material" not in look:
        look["vertex_colors"] = d["c"] / 255.0
    return P.Mesh(d["v"] * .01 @ R.T + at, d["f"], normals=(d["n"] / 127.0) @ R.T, key=name, **look)


cloth = P.ShaderMaterial("look.slang", "Cloth", dye="#30415f", rough=.82)


face = part("face", Rh, HEAD, roughness=.48)
hair = part("hair", Rh, HEAD, roughness=.95)
body = part("body", Rb, NECK, material=cloth)
upper = part("upper", Rc, CAMERA, material=cloth)
hands = part("hands", Rc, CAMERA, roughness=.5)
cuffs = part("cuffs", Rc, CAMERA, material=cloth)
camera = part("camera", Rc, CAMERA, roughness=.38)


def strands(name):
    d = np.load(HERE / "art" / f"{name}.npz")
    look = P.ShaderMaterial("look.slang", "Hair", shine="#b3937c", lamp="#86624a", root="#0b0705", bright=1.25)
    return P.Mesh(d["v"] * .01 @ Rh.T + HEAD, d["f"], normals=(d["n"] / 127.0) @ Rh.T, uvs=d["u"] / 65535.0, material=look,
                  double_sided=True, casts_shadows=False, key=name)


TIE = HEAD + Rh @ np.array([-.099, 0, .056])
strand, lashes = strands("strands"), strands("lashes")
tails = [strands(f"tail{i}") for i in range(3)]


def of_head(x, y, z):
    return tuple(HEAD + Rh @ np.array([x, y, z]) * .01)


eyes = [m for y in (-3.15, 3.15) for m in (
    P.Sphere(of_head(7.55, y, 1.65), .0128, color="#cfc8c2", roughness=.16),
    P.Sphere(of_head(8.10, y, 1.68), .0085, color="#20130c", roughness=.07))]
head = P.Group(face, hair, strand, lashes, *eyes, *tails)
shot = P.Group(hands, cuffs, camera)

# ---- the window --------------------------------------------------------------------------------------------------


def loop(grow, n=40):
    """The window's outline, `grow` further out, and the way out at each point."""
    a, b, r = W / 2 - CORNER, H / 2 - CORNER, CORNER + grow
    pts, out = [], []
    for k, (sx, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        for q in np.linspace(k * 90, (k + 1) * 90, n):
            c, s = math.cos(math.radians(q)), math.sin(math.radians(q))
            pts.append((sx * a + r * c, sz * b + r * s)); out.append((c, s))
    return np.array(pts), np.array(out)


def frame_mesh(profile, **look):
    """A profile of (outwards, y) carried round the window."""
    rows = [np.column_stack([p[:, 0], np.full(len(p), y), p[:, 1]]) for p, y in ((loop(o)[0], y) for o, y in profile)]
    n = len(rows[0]); v = np.vstack(rows) + AT; faces = []
    for i in range(len(rows) - 1):
        for j in range(n):
            a, b = i * n + j, i * n + (j + 1) % n
            faces += [(a, b, b + n), (a, b + n, a + n)]
    return P.Mesh(v, np.array(faces), normals="smooth", crease=32 * P.DEGREES, double_sided=True, **look)


def bead(o, y, r, k=5):
    return [(o + r - r * math.cos(a), y - r * math.sin(a)) for a in np.linspace(0, math.pi / 2, k)]


def painted(color, rough, wear=.5):
    return P.ShaderMaterial("look.slang", "Painted", paint=color, rough=rough, wear=wear)


rim = frame_mesh([(0, .10), (0, .052), *bead(.0, .052, .004), (.016, .048), (.016, .020), *bead(.016, .018, .004), (.030, .014)], material=painted("#9a9c9e", .42))
seal = frame_mesh([(.028, .018), (.028, .006), *bead(.028, .004, .005), (.040, -.001), (.041, .006)], color="#26282b", roughness=.6)
flange = frame_mesh([(.041, .010), (.041, -.008), *bead(.041, -.010, .003), (.092, -.013), (.0945, -.0115), (.095, .0)], material=painted("#b9b6ae", .5))
wall = frame_mesh([(.095, -.001), (.7, -.001)], material=painted("#8d8a82", .75))

bolts, turns = [], []
p, out = loop(.074)
along = np.r_[0, np.cumsum(np.linalg.norm(np.diff(np.vstack([p, p[:1]]), axis=0), axis=1))]
for s in np.linspace(0, along[-1], 40, endpoint=False):
    k = np.searchsorted(along, s, side="right") - 1
    u = (s - along[k]) / max(along[k + 1] - along[k], 1e-9)
    q = p[k] * (1 - u) + p[(k + 1) % len(p)] * u
    bolts.append((q[0] + AT[0], -.0155, q[1] + AT[2]))
spots = P.Rows(place=np.array(bolts))
bolts = P.Group(*(P.Copies(P.Cylinder(radius=r, height=h, direction=P.UP, color=c, roughness=q, metalness=m).shift((0, y, 0)), spots)
                  for r, h, y, c, q, m in ((.0088, .0016, .0012, "#8f8d88", .45, .6), (.0060, .0042, -.0008, "#b9b6b0", .32, .7),
                                           (.0030, .0004, -.0031, "#1c1c1d", .8, 0))))
hull = frame_mesh([(.004, .10), (.9, .10)], color="#101010", roughness=.9)     # outside it is shut, so that no light creeps in behind

# ---- light: the Moon through the window, and what little the cabin gives ----------------------------------------------
moonlight = Light(kind="directional", color=(1.0, .97, .93), angular_size=.36, casts_shadows=True, key="moonlight")
moonlight.translation = tuple(3 * MOONLIGHT)
moonlight.aim((0, 0, 0), illuminance=5.0)
lamp = Light(kind="rectangle", size=(.5, .3), color=(1.0, .89, .77), casts_shadows=True, key="lamp")
lamp.translation = tuple(LAMP)
lamp.aim((-.2, -.4, 0), illuminance=.42)
panel = Light(kind="rectangle", size=(.5, .3), color=(.55, .78, 1.0), casts_shadows=True, key="panel")
panel.translation = (1.3, -1.3, -.6)
panel.aim((.1, -.1, 0), illuminance=.16)

bounce = Light(kind="rectangle", size=(.45, .7), color=(.80, .89, 1.0), casts_shadows=True, key="bounce")
bounce.translation = tuple(BOUNCE)
bounce.aim(tuple(HEAD), illuminance=.40)

# ---- outside ------------------------------------------------------------------------------------------------------
go = t / T
limb = 50 * P.DEGREES
size = 3.95
down = -.93 + 1.37 * t / 7.0                 # how far the Earth has sunk below where its middle touches the horizon; at 7 s it is gone
moon_at = (.92 + .10 * go, -1.28 + .16 * go)
earth_at = tuple(m + (size - down * 1.0) * k for m, k in zip(moon_at, (math.cos(limb), math.sin(limb))))
near = ease(1.1, 2.9)                        # 0: she is sharp; 1: the Moon is
soft = P.ShaderEffect("look.slang", "Soft", radius=.007 + .040 * near, reach=.26)
outside = P.ShaderEffect("look.slang", "Outside", moon="art/moon_light.png", relief="art/moon_height.png", earth="art/earth.png",
                         moonAt=moon_at, moonSize=size, turn=(.09 * math.sin(limb) * (go - .5), -.09 * math.cos(limb) * (go - .5)), earthAt=earth_at, earthSize=.46,
                         radius=.075 * (1 - near), gain=1.08, earthGain=1.45)
glow = P.ShaderEffect("look.slang", "Glow", radius=1.2, amount=.04, tint="#ffffff")
finish = P.ShaderEffect("look.slang", "Finish", shut=1.0, dark=.45, grain=.024, frame=X.floor(t * 60 + .5))
cam.add_effects(soft, outside, glow, finish)

# ---- the shot -------------------------------------------------------------------------------------------------------
cam.set(look_at=(EYE[0] + .012 * go + .0013 * X.sin(t * 1.3), 0, EYE[2] + .0011 * X.sin(t * 1.7 + 1.0)), distance=1.36 - .045 * go, azimuth=-90 * P.DEGREES, elevation=0, fov=FOV)
# she takes the camera from her eye to look for herself
down_ = ease(1.5, 3.5)
shot.rotate(36 * P.DEGREES * down_, axis=Rc[:, 1], about_point=ELBOW)
shot.shift(tuple(down_ * v for v in Rh @ np.array([-.085, 0, -.035])))
for i, one in enumerate(tails):                     # her hair floats, and follows late
    one.rotate(P.DEGREES * (4.5 * X.sin(t * (.80 + .13 * i) + 1.1 * i) - 9 * ease(1.9 + .2 * i, 5.2 + .4 * i)), axis=Rh[:, 1], about_point=TIE)
    one.rotate(P.DEGREES * 4 * X.sin(t * (.62 + .1 * i) + 2.0 * i), axis=P.OUT, about_point=TIE)
head.rotate(-6 * P.DEGREES * ease(2.1, 4.4), axis=Rh[:, 1], about_point=NAPE)
head.rotate(-14 * P.DEGREES * ease(2.2, 4.8), axis=P.OUT, about_point=NAPE)
person = P.Group(body, upper, shot, head)        # nothing holds her down
person.shift((.0022 * X.sin(t * .9), 0, .0030 * X.sin(t * .75 + .6)))
scene.add(person, rim, seal, flange, wall, bolts, hull, *map(P.Mobject, (moonlight, lamp, panel, bounce)))
scene.wait(T)
P.run(scene)
