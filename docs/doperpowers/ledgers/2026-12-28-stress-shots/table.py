"""A kitchen table in the morning. The sun comes low through the window behind it; milk is poured into a glass, tea steams beside it. Six seconds, the camera
all but still. What it asks of the engine: a liquid that is poured, runs together and comes to rest; glass with milk in it, seen against the light; sunlight that
goes through glass and tea onto wood; a room lit by one window. In metres; the table's top is z = 0 and the glass stands near the origin.
NO=milk,steam,garden leaves out; STILL=1 is one frame's length, with the jug as it stands at AT seconds.
"""
import math
import os

import numpy as np
import palladion as P
import plants as G
from palladion import expr as X

D = P.DEGREES
NO = os.environ.get("NO", "").split(",")
FINE = float(os.environ.get("FINE", ".0022"))
scene = P.Scene(fps=24, sky=P.ClearSky(elevation=float(os.environ.get("SUN", "21")) * D, azimuth=126 * D, haze=2.2))
view = scene.camera
rng = np.random.default_rng(4)


# ---------------------------------------------------------------- pictures, made here
def soft(a, kx, ky):
    """Noise blurred kx by ky pixels, about 0, one strong."""
    z = np.fft.irfft2(np.fft.rfft2(a) * np.exp(-((np.fft.fftfreq(a.shape[0])[:, None] * ky) ** 2 + (np.fft.rfftfreq(a.shape[1])[None] * kx) ** 2) * 20), a.shape)
    return (z - z.mean()) / z.std()


@P.cached
def planks(w=4096, h=2304, boards=7):
    """Oak boards along x, oiled and used: the colour, and how rough."""
    r = np.random.default_rng(8)
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    v = y / h * boards
    k = np.minimum(v.astype(int), boards - 1)
    out, rough = np.empty((h, w, 3), np.float32), np.empty((h, w), np.float32)
    bend = soft(r.normal(0, 1, (h // 4, w // 4)), 160, 60).repeat(4, 0).repeat(4, 1)
    fibre, pores, stain = soft(r.normal(0, 1, (h, w)), 60, .5), soft(r.normal(0, 1, (h, w)), 26, .35), soft(r.normal(0, 1, (h, w)), 90, 60)
    for i in range(boards):
        m = k == i
        middle, wide = r.uniform(-.6, 1.6), r.uniform(9, 15)
        ring = wide * np.hypot((v - i - middle) * 1.0, .0) + .5 * bend + .35 * (x / w - r.uniform(0, 1)) * r.uniform(-4, 4) + 1.6 * np.exp(-((x / w - r.uniform(.1, .9)) / .10) ** 2) * (v - i)
        grain = .5 + .5 * np.sin(2 * math.pi * ring)
        c = np.array((.46, .29, .155)) * r.uniform(.86, 1.12) * np.array((1, r.uniform(.96, 1.03), r.uniform(.90, 1.06)))
        t = 1 - .30 * grain ** 3 + .045 * fibre - .17 * np.clip(pores - 1.1, 0, 1.4) + .05 * stain
        out[m] = (c * t[..., None])[m]
        rough[m] = (.40 + .10 * grain ** 3 + .05 * stain + .10 * np.clip(pores - 1.1, 0, 1))[m]
    gap = np.exp(-((v - np.round(v)) / .010) ** 2) * (np.round(v) > 0) * (np.round(v) < boards)
    out *= (1 - .85 * gap)[..., None]
    for _ in range(26):                                                       # knife marks and scratches
        a, b, t, l = r.uniform(0, w), r.uniform(0, h), r.normal(0, .5), r.uniform(60, 420)
        s = np.arange(0, l, .5)
        i, j = (b + s * math.sin(t)).astype(int) % h, (a + s * math.cos(t)).astype(int) % w
        out[i, j] *= r.uniform(.72, 1.18)
    return np.clip(out * 255, 0, 255).astype(np.uint8), np.clip(np.clip(rough + .3 * gap, .2, 1) * 255, 0, 255).astype(np.uint8)


# ---------------------------------------------------------------- forms, turned and bent
def turned(outline, n=96, pull=lambda phi, r, z: (r, z), **look):
    """A closed outline of (radius, height) about z; `pull` moves a ring's points as a potter's hand does."""
    o = np.array(outline, float)
    inner = o[(o[:, 0] > 1e-9)]
    phi = np.linspace(0, 2 * math.pi, n, endpoint=False)
    r, z = np.broadcast_to(inner[:, 0, None], (len(inner), n)), np.broadcast_to(inner[:, 1, None], (len(inner), n))
    r, z = pull(phi[None], r, z)
    p = np.stack([r * np.cos(phi), r * np.sin(phi), z], -1).reshape(-1, 3)
    m = len(inner)
    k, j = np.meshgrid(np.arange(m - 1), np.arange(n), indexing="ij")
    a, b = (k * n + j).ravel(), (k * n + (j + 1) % n).ravel()
    f = [np.stack([a, b, b + n], 1), np.stack([a, b + n, a + n], 1)]
    c = np.arange(n)
    p = np.r_[p, [[0, 0, o[0, 1]], [0, 0, o[-1, 1]]]]
    f += [np.stack([np.full(n, m * n), (c + 1) % n, c], 1), np.stack([np.full(n, m * n + 1), (m - 1) * n + c, (m - 1) * n + (c + 1) % n], 1)]
    return P.Mesh(p, np.concatenate(f), normals="smooth", crease=40 * D, **look)


def rounded(points, r=.0012, n=5):
    """The outline with its corners rounded."""
    o, out = np.array(points, float), [points[0]]
    for a, b, c in zip(o, o[1:], o[2:]):
        u, w = a - b, c - b
        k = min(r, np.linalg.norm(u) / 2.2, np.linalg.norm(w) / 2.2)
        u, w = b + k * u / np.linalg.norm(u), b + k * w / np.linalg.norm(w)
        out += [(1 - s) ** 2 * u + 2 * s * (1 - s) * b + s * s * w for s in np.linspace(0, 1, n)]
    return [tuple(q) for q in out] + [points[-1]]


def rod(path, radius, n=14, **look):
    """A round rod along points, its ends closed."""
    q = np.array(path, float)
    t = np.gradient(q, axis=0)
    t /= np.linalg.norm(t, axis=1, keepdims=True)
    side = np.cross(t, (0, 1, .001))
    side /= np.linalg.norm(side, axis=1, keepdims=True)
    up, phi = np.cross(side, t), np.linspace(0, 2 * math.pi, n, endpoint=False)
    r = np.broadcast_to(radius, len(q))[:, None, None]
    p = (q[:, None] + r * (np.cos(phi)[None, :, None] * side[:, None] + np.sin(phi)[None, :, None] * up[:, None])).reshape(-1, 3)
    k, j = np.meshgrid(np.arange(len(q) - 1), np.arange(n), indexing="ij")
    a, b = (k * n + j).ravel(), (k * n + (j + 1) % n).ravel()
    m, c = len(p), np.arange(n)
    f = np.concatenate([np.stack([a, a + n, b + n], 1), np.stack([a, b + n, b], 1), np.stack([np.full(n, m), c, (c + 1) % n], 1), np.stack([np.full(n, m + 1), m - n + (c + 1) % n, m - n + c], 1)])
    return P.Mesh(np.r_[p, q[:1], q[-1:]], f, normals="smooth", crease=50 * D, **look)


# ---------------------------------------------------------------- the room: one window behind the table, and a garden outside
wood, rough = planks()
table = P.Box(1.7, .96, .036, color=P.ImagePaint(wood), roughness=P.ImagePaint(np.repeat(rough[..., None], 3, 2)), specular=.45).move_to((0, .16, -.018))
FLOOR, CEIL, BACK = -.74, 1.86, 1.55
plaster = dict(color="#d8cdb9", roughness=.95)
X0, X1, Z0, Z1 = -1.42, .02, .13, 1.42                                       # the window's opening
slab = lambda a, b, **k: P.Box(*(np.abs(np.subtract(b, a))), **k).move_to(tuple(np.add(a, b) / 2))
walls = [slab((-2.6, BACK, FLOOR), (X0, BACK + .22, CEIL), **plaster), slab((X1, BACK, FLOOR), (2.4, BACK + .22, CEIL), **plaster),
         slab((X0, BACK, FLOOR), (X1, BACK + .22, Z0), **plaster), slab((X0, BACK, Z1), (X1, BACK + .22, CEIL), **plaster),
         slab((-2.7, -2.6, FLOOR), (-2.6, BACK + .22, CEIL), **plaster), slab((2.4, -2.6, FLOOR), (2.5, BACK + .22, CEIL), **plaster),
         slab((-2.7, -2.7, FLOOR), (2.5, -2.6, CEIL), color="#b9ad98", roughness=.95), slab((-2.7, -2.7, CEIL), (2.5, BACK + .22, CEIL + .1), color="#e6dfd0", roughness=.95),
         slab((-2.7, -2.7, FLOOR - .1), (2.5, BACK + .22, FLOOR), color="#7a5a3e", roughness=.7)]
paint = dict(color="#ece7db", roughness=.45)
sill = slab((X0 - .05, BACK - .05, Z0 - .03), (X1 + .05, BACK + .2, Z0), **paint)
bars = [slab((x - w / 2, BACK + .08, Z0), (x + w / 2, BACK + .12, Z1), **paint) for x, w in ((X0 + .03, .06), (X1 - .03, .06), ((X0 + X1) / 2, .07), (X0 * .75 + X1 * .25, .022), (X0 * .25 + X1 * .75, .022))]
bars += [slab((X0, BACK + .08, z - w / 2), (X1, BACK + .12, z + w / 2), **paint) for z, w in ((Z0 + .03, .06), (Z1 - .03, .06), (Z0 + .50, .022), (Z0 + .90, .022))]


def leaf(front, back, seed=0):
    return dict(color=P.ImagePaint(G.blade_picture(front, "#8aa65c", spots=.2, seed=seed)), roughness=.5, double_sided=True)


def plant(kind, seed, front="#4b7630", stem="#5a4a38"):
    got, parts = G.grow(kind, seed), []
    p, f, uv, own = got["stem"]
    parts.append(P.Mesh(p, f, normals="smooth", color=stem, roughness=.7))
    p, f, uv, own = got["blade"]
    parts.append(P.Mesh(p, f, normals="smooth", uvs=G.in_tiles(uv, own, seed), **leaf(front, None, seed)))
    return P.Group(*parts)


def garden():
    """Lawn and young birches outside, bright and far enough to be a ground for what stands in front."""
    lawn = slab((-26, BACK + .3, FLOOR - .5), (18, 60, FLOOR - .4), color="#5d7a35", roughness=.95)
    n = 60
    at = np.c_[rng.uniform(-16, 5, n), rng.uniform(7, 26, n), np.full(n, FLOOR - .4)]
    rows = P.Rows(place=at, size=rng.uniform(.9, 1.7, n), turn=rng.uniform(0, 6.28, n), which=rng.integers(0, 3, n))
    return P.Group(lawn, P.Copies([plant(G.SAPLING, s) for s in (20, 21, 22)], rows))


# ---------------------------------------------------------------- what stands on the table
GLASS, RIM = (.0, .0), np.array((.080, 0, .222))                             # where the glass stands; the jug's lip as it pours
tumbler = turned(rounded([(0, 0), (.030, 0), (.0355, .096), (.0335, .096), (.0283, .009), (0, .009)]), clear="glass").shift((*GLASS, 0))


def lip(phi, r, z):
    """The jug's spout, pulled out towards -x."""
    a = np.angle(np.exp(1j * (phi - math.pi)))
    s = np.clip((z - .098) / .052, 0, 1) ** 2
    return r + .019 * s * np.exp(-(a / .30) ** 2) - .003 * s * np.exp(-((np.abs(a) - .62) / .22) ** 2), z + .006 * s * np.exp(-(a / .34) ** 2)


body = [(0, 0), (.030, 0), (.034, .003), (.0475, .030), (.0500, .052), (.0440, .088), (.0380, .110), (.0385, .128), (.0420, .150)]
wall = [(max(r - .0042, 0), z) for r, z in reversed(body[2:])]
fine = lambda o, n: [tuple(q) for q in np.stack([np.interp(np.linspace(0, 1, n), np.linspace(0, 1, len(o)), [q[k] for q in o]) for k in (0, 1)], 1)]


def smooth(o, n):
    """A curve through the outline's points (Catmull and Rom)."""
    q = np.array(o, float)
    q = np.r_[[2 * q[0] - q[1]], q, [2 * q[-1] - q[-2]]]
    out = []
    for i in range(1, len(q) - 2):
        s = np.linspace(0, 1, n, endpoint=False)[:, None]
        out.append(.5 * (2 * q[i] + (q[i + 1] - q[i - 1]) * s + (2 * q[i - 1] - 5 * q[i] + 4 * q[i + 1] - q[i + 2]) * s ** 2 + (3 * q[i] - q[i - 1] - 3 * q[i + 1] + q[i + 2]) * s ** 3))
    return [tuple(v) for v in np.concatenate(out + [q[-2:-1]])]


outside, inside = smooth(body[1:], 6), smooth(wall, 6)
glaze = dict(color="#dfe6e6", roughness=.32, coat=1, coat_roughness=.06)
jug = turned([(0, 0)] + outside + inside + [(0, .008)], 128, lip, **glaze)
handle = rod([(.040 + .030 * math.sin(math.pi * s) + .004 * (1 - s), 0, .122 - .082 * s) for s in np.linspace(0, 1, 22)], np.linspace(.0062, .0050, 22), **glaze)
HOLD = RIM - np.array((-.061, 0, .156))                                      # where the jug's foot is when its lip is at RIM, upright

cup = turned(rounded([(0, 0), (.022, 0), (.024, .004), (.040, .030), (.0435, .058), (.0410, .058), (.0375, .031), (.021, .008), (0, .007)], .003), color="#e9e2d2", roughness=.35, coat=1, coat_roughness=.08)
grip = rod([(.041 + .020 * math.sin(math.pi * s), 0, .049 - .034 * s) for s in np.linspace(0, 1, 18)], .0034, color="#e9e2d2", roughness=.35, coat=1, coat_roughness=.08).rotate(-50 * D, axis=P.OUT, about_point=P.ORIGIN)
tea = turned([(0, .0065), (.0212, .0075), (.0379, .031), (.0412, .0485), (0, .0485)], clear=P.Clear(ior=1.333, tint="#c4631a", after=.03))
saucer = turned(rounded([(0, 0), (.030, 0), (.034, .003), (.068, .013), (.0675, .0155), (.033, .0055), (0, .0052)], .002), color="#e9e2d2", roughness=.35, coat=1, coat_roughness=.08)
CUP = (-.205, .150)
teacup = P.Group(cup, grip, tea).shift((*CUP, .005))
saucer.shift((*CUP, 0))


def loaf(n=90):
    """A round country loaf: flour on the crust, a cut that has opened."""
    v, u = np.meshgrid(np.linspace(0, math.pi, n + 1), np.linspace(0, 2 * math.pi, 2 * n + 1), indexing="ij")
    d = np.stack([np.sin(v) * np.cos(u), np.sin(v) * np.sin(u), np.cos(v)], -1)
    r = np.random.default_rng(6)
    waves = [(r.normal(0, 1, 3) * f, r.uniform(0, 6.28), 1 / f) for f in (2, 3, 5, 9, 14, 22, 40) for _ in range(6)]
    lump = sum(a * np.sin(d @ k + s) for k, s, a in waves) / 3
    cut = np.exp(-((d[..., 0] * .35 + d[..., 1] - .05 + .05 * np.sin(4 * d[..., 0])) / .085) ** 2) * (d[..., 2] > .1) * np.clip(1.25 - np.abs(d[..., 0]) * 1.15, 0, 1)
    p = d * (np.array((.125, .100, .072)) * (1 + .05 * lump - .07 * cut + .035 * np.exp(-((d[..., 0] * .35 + d[..., 1] - .20) / .07) ** 2) * (d[..., 2] > .1))[..., None])
    p[..., 2] = np.maximum(p[..., 2], -.040) + .040
    flour = np.clip(.5 + .9 * lump + 1.2 * (d[..., 2] - .55), 0, 1)[..., None] * (1 - cut[..., None])
    crust = np.array((.42, .20, .075)) * (1 + .25 * lump[..., None])
    c = crust + (np.array((.80, .70, .56)) - crust) * .62 * flour
    c = c + (np.array((.78, .56, .30)) - c) * np.clip(cut, 0, 1)[..., None] * .9
    c = c * np.clip(.55 + p[..., 2] / .03, 0, 1)[..., None]
    w = 2 * n + 1
    a = (np.arange(n)[:, None] * w + np.arange(w - 1)[None]).ravel()
    return P.Mesh(p.reshape(-1, 3), np.concatenate([np.stack([a, a + w, a + w + 1], 1), np.stack([a, a + w + 1, a + 1], 1)]), normals="smooth", crease=60 * D, vertex_colors=np.clip(c, 0, 1).reshape(-1, 3), roughness=.8)


board = slab((-.17, -.11, 0), (.17, .11, .018), color=P.ImagePaint(np.ascontiguousarray(wood[200:900, 300:1500])), roughness=.55).rotate(-12 * D, axis=P.OUT, about_point=P.ORIGIN).shift((.265, .385, 0))
bread = loaf().rotate(24 * D, axis=P.OUT, about_point=P.ORIGIN).shift((.275, .395, .018))


def crumbs(n=70):
    kinds = []
    for s in range(5):
        r = np.random.default_rng(s)
        kinds.append(P.Mesh(*(lambda v, f: (v * r.uniform(.6, 1.2, v.shape), f))(np.array([(1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)], float),
                    np.array([(0, 2, 4), (2, 1, 4), (1, 3, 4), (3, 0, 4), (2, 0, 5), (1, 2, 5), (3, 1, 5), (0, 3, 5)])), color=("#c79a5e", "#8a5228", "#d8b98a")[s % 3], roughness=.9))
    r = np.random.default_rng(2)
    a, d = r.uniform(0, 6.28, n), .10 + .11 * r.gamma(1.3, .6, n)
    x, y = .22 + d * np.cos(a), .27 + .8 * d * np.sin(a)
    s = .0007 + .0011 * r.gamma(1.2, .7, n)
    return P.Copies(kinds, P.Rows(place=np.c_[x, y, .6 * s], size=s, turn=r.uniform(0, 6.28, n), which=r.integers(0, 5, n)))


vase = turned(rounded([(0, 0), (.026, 0), (.030, .004), (.031, .060), (.019, .098), (.022, .120), (.0200, .120), (.0170, .098), (.0285, .059), (.0275, .008), (0, .008)], .003), clear="glass")
water = turned([(0, .0076), (.0278, .0084), (.0288, .058), (.0272, .066), (0, .066)], clear="water")
SPRIG = G.Kind((G.replace(G.SAPLING.orders[0], length=.34, width=.0042, astray=.35, steps=16), G.replace(G.SAPLING.orders[1], count=7, at=(.40, .98), length=.42), G.replace(G.SAPLING.orders[2], count=5, length=.42), G.replace(G.SAPLING.orders[3], length=.34, count=7)), .34)
VASE = (-.045, .455)
sprigs = P.Group(*(plant(SPRIG, s).rotate(a * D, axis=(math.cos(b), math.sin(b), 0), about_point=P.ORIGIN).shift((0, 0, .010)) for s, a, b in ((3, 9, .4), (5, 13, 2.6), (8, 11, 4.4))))
bunch = P.Group(vase, water, sprigs).shift((*VASE, 0))

egg = lambda color: turned([(0, -.0295)] + [(.0218 * math.sin(a) * (1 - .10 * math.cos(a)), -.0295 * math.cos(a)) for a in np.linspace(.06, math.pi - .06, 40)] + [(0, .0295)], 48, color=color, roughness=.5)
bowl = turned(smooth([(.001, 0), (.030, 0), (.034, .003), (.062, .026), (.078, .050)], 6) + smooth([(.0752, .050), (.059, .029), (.030, .0075), (.001, .0065)], 6), color="#46606d", roughness=.4, coat=1, coat_roughness=.1)
BOWL = (.335, .115)
eggs = P.Group(bowl, *(egg(c).rotate(t * D, axis=(math.cos(a), math.sin(a), 0), about_point=P.ORIGIN).shift((.027 * math.cos(b), .027 * math.sin(b), .036)) for c, t, a, b in (("#d9b08c", 80, .3, .2), ("#e6d3bb", 74, 2.2, 2.35), ("#c9986f", 83, 4.0, 4.4)))).shift((*BOWL, 0))

# ---------------------------------------------------------------- the pouring
jug = P.Group(jug, handle).shift(tuple(HOLD))
START = np.array((.10, .03, .11))                                            # it comes from there, from outside the picture
kinds = [] if "milk" in NO else [P.Liquid(jug, "milk", level=.74, touches=[tumbler, table], finest=FINE)]
STEAM = [] if "steam" in NO or not os.path.exists(os.path.join(os.path.dirname(os.path.abspath(__file__)), "steam.slang")) else [
    P.ShaderVolume("steam.slang", "Steam", size=2, thick=float(os.environ.get("THICK", "5")), going=P.time(), light="#fff1dc").scale((.05, .05, .11)).shift((*CUP, .062 + .11))]
scene.add(table, *walls, sill, *bars, *([] if "garden" in NO else [garden()]), tumbler, teacup, saucer, board, bread, crumbs(), bunch, eggs, jug, *kinds, *STEAM)
view.set(at=(.03, -.80, .205), look_at=(.012, .05, .098), fov=20 * D)
view.exposure = float(os.environ.get("EXPO", "0"))

tips = lambda a, at, **k: jug.animate(**k).rotate(a * D, axis=(0, -1, 0), about_point=tuple(at))
if os.environ.get("AT"):
    jug.rotate(float(os.environ["AT"]) * D, axis=(0, -1, 0), about_point=tuple(RIM))
    scene.play(P.Wait(float(os.environ.get("LONG", ".1"))))
else:
    jug.shift(tuple(START))
    scene.play(jug.animate(run_time=1.0).shift(tuple(-START)).rotate(22 * D, axis=(0, -1, 0), about_point=tuple(RIM)))
    scene.play(tips(16, RIM, run_time=.6))
    scene.play(tips(18, RIM, run_time=1.7, rate_func=P.linear))
    scene.play(P.Wait(.2))
    scene.play(tips(-40, RIM, run_time=.7))
    scene.play(jug.animate(run_time=.8).shift((.09, .02, .10)))
    scene.play(P.Wait(1.2))
P.run(scene)
