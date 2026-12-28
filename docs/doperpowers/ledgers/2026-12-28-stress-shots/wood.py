"""A wood in the morning after rain. The camera glides low along a path; the sun stands behind the crowns, so that leaves glow and the ground is dappled;
a gust runs through all of it from front to back. What it asks of the engine: tens of thousands of thin leaves that let light through, all of them moving,
near ones a hand's breadth from the lens and far ones finer than a pixel. In metres; the path runs along +y. STILL=2.4 holds everything as it stands then.
MANY=.3 is a third of the plants. NO=ferns,grass,... leaves out what is named. CAM=still keeps the camera where it is.
"""
import math
import os

import numpy as np
import palladion as P
import plants as G
from palladion import expr as X

D = P.DEGREES
END, FPS = float(os.environ.get("END", "7")), 24
STILL = float(os.environ["STILL"]) if os.environ.get("STILL") else None
t = P.time() + float(os.environ.get("FROM", "0")) if STILL is None else STILL
MANY = float(os.environ.get("MANY", "1"))
NO = os.environ.get("NO", "").split(",")
CALM = "wind" in NO
THIN = "translucent" in dir(P.Mesh)

SUN = np.array((-.42, .78, .60))
SUN /= np.linalg.norm(SUN)
PLAIN = "PLAIN" in os.environ                                                   # a sky of one colour and a lamp for the sun: what `--light all` takes
scene = P.Scene(fps=FPS, sky="#8fb4e6" if PLAIN else P.ClearSky(elevation=math.asin(SUN[2]), azimuth=math.atan2(SUN[1], SUN[0]), haze=2.6))
view = scene.camera
rng = np.random.default_rng(11)


# ---------------------------------------------------------------- the ground: a trodden path between banks
def noise(x, y, size, seed, octaves=4):
    """Soft noise about 0, of numbers."""
    r, out, high = np.random.default_rng(seed), 0., 1.
    for _ in range(octaves):
        g = r.uniform(-1, 1, (64, 64))
        a, b = np.asarray(x) / size + 31.7, np.asarray(y) / size + 17.3
        i, j = np.floor(a).astype(int), np.floor(b).astype(int)
        u, v = a - i, b - j
        u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v)
        at = lambda p, q: g[p % 64, q % 64]
        out = out + high * ((at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - v) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * v)
        size, high = size / 2.1, high / 2
    return out


way = lambda y: .35 * np.sin(.30 * np.asarray(y) + .4) - .13 + .010 * np.clip(np.asarray(y) - 9, 0, None) ** 1.6       # where the path's middle runs
POOL = (.02, 2.35, .40, .62)                                                   # what the rain left in it: middle and half its size


def ground(x, y):
    off = np.abs(np.asarray(x) - way(y))
    bank = np.clip((off - .42) / 1.3, 0, 1)
    bank = bank * bank * (3 - 2 * bank)
    bowl = np.exp(-(((np.asarray(x) - POOL[0]) / POOL[2]) ** 2 + ((np.asarray(y) - POOL[1]) / POOL[3]) ** 2) ** 1.5 * .7)
    return .30 * bank + .10 * noise(x, y, 3.1, 1) * (.25 + bank) + .012 * noise(x, y, .30, 2, 3) * (1 - .6 * bowl) + .0045 * noise(x, y, .055, 6, 3) - .03 * (1 - bank) - .055 * bowl


spread = lambda *parts: np.concatenate([np.linspace(a, b, n, endpoint=False) for a, b, n in parts] + [[parts[-1][1]]])
gx, gy = np.meshgrid(spread((-60, -16, 20), (-16, -3.4, 60), (-3.4, -1.5, 80), (-1.5, 1.5, 270), (1.5, 3.4, 80), (3.4, 16, 60), (16, 60, 20)),
                     np.concatenate([spread((-3, -.9, 40), (-.9, 4.2, 400), (4.2, 9, 170))[:-1], np.geomspace(9, 110, 170)]), indexing="ij")
gz = ground(gx, gy)
LEVEL = float(ground(POOL[0], POOL[1])) + .036                                  # of the water in the pool
n0, n1 = gx.shape
c = (np.arange(n0 - 1)[:, None] * n1 + np.arange(n1 - 1)[None]).ravel()
soil = np.clip(1 - (np.abs(gx - way(gy)) - .34) / .35 + .5 * noise(gx, gy, .5, 3), 0, 1)[..., None]
moss = np.clip(.45 + .9 * noise(gx, gy, .9, 4), 0, 1)[..., None]
tone = (1 + .20 * noise(gx, gy, .11, 5, 3) + .22 * noise(gx, gy, .035, 7, 2))[..., None]
wet = np.clip(1 - (gz - LEVEL) / .022, 0, 1)[..., None] * (np.hypot((gx - POOL[0]) / POOL[2], (gy - POOL[1]) / POOL[3]) < 2.2)[..., None]
hue = (np.array((.27, .215, .155)) * soil + (1 - soil) * (np.array((.24, .30, .085)) * moss + (1 - moss) * np.array((.26, .19, .12)))) * tone * (1 - .55 * wet)
earth = P.Mesh(np.stack([gx, gy, gz], -1).reshape(-1, 3), np.concatenate([np.stack([c, c + n1, c + n1 + 1], 1), np.stack([c, c + n1 + 1, c + 1], 1)]), normals="smooth",
               vertex_colors=np.clip(hue, .01, 1).reshape(-1, 3), roughness=.66, specular=.5)
ring = np.linspace(0, 2 * math.pi, 48, endpoint=False)
pool = P.Mesh(np.r_[[[POOL[0], POOL[1], LEVEL]], np.c_[POOL[0] + 1.35 * POOL[2] * np.cos(ring), POOL[1] + 1.35 * POOL[3] * np.sin(ring), np.full(48, LEVEL)]],
              np.array([(0, 1 + k, 1 + (k + 1) % 48) for k in range(48)]), color="#2a2013", roughness=.03, specular=.5)

# ---------------------------------------------------------------- the wind: one field of place and time, which all that grows here reads
BLOWS = np.array((.28, .96))                                                   # its way: into the picture
SPEED, COMES = 4.6, 1.7                                                         # of the gust, in metres a second, and when it passes the lens


def wind(x, y):
    """How hard it blows there and now: a light air that comes and goes, and one gust that travels."""
    s = BLOWS[0] * x + BLOWS[1] * y
    late = t - s / SPEED
    air = .16 + .10 * X.sin(1.3 * late + .6 * x) + .06 * X.sin(2.9 * late - 1.1 * x + 1)
    gust = X.exp(-X.pow((late - COMES) / .75, 2)) + .45 * X.exp(-X.pow((late - COMES - 1.7) / .6, 2))
    return 0. * x if CALM else air + gust


def sways(x, y, own, often):
    """How far a stem leans there: with the wind, and about that at its own pace; `own` from 0 to 1 is its own number."""
    w = wind(x, y)
    return w * (1 + .38 * X.sin(6.2832 * (often * (1 + .3 * own) * t + 5 * own)))


def leaning(r, much, often):
    """The turn of a copy that stands upright and is turned round by its own number: it leans by the wind at its foot."""
    a = 0. if CALM else much * sways(r.x, r.y, r.own, often)
    z = (BLOWS[0] * a + r.lx, BLOWS[1] * a + r.ly, 1.)
    return P.turn(x=(X.cos(r.round), X.sin(r.round), 0.), z=z)


# ---------------------------------------------------------------- what grows
def leaf(front, back, vein, rough=.38, **more):
    look = dict(color=P.ImagePaint(G.blade_picture(front, vein, **more)), roughness=rough)
    return look | (dict(translucent=.48, translucent_color=back) if THIN else {})


@P.cached
def bark(n=1024):
    """A birch's: white paper, dark lenticels across it, black where it has torn."""
    r = np.random.default_rng(3)
    a = lambda kx, ky: (lambda z: z / z.std())(np.fft.irfft2(np.fft.rfft2(r.normal(0, 1, (n, n))) * np.exp(-((np.fft.fftfreq(n)[:, None] * ky) ** 2 + (np.fft.rfftfreq(n)[None] * kx) ** 2) * 20), (n, n)))
    paper, lines, torn = a(12, 4), a(16, 1.1), a(9, 4) + .5 * a(3, 2)
    c = np.array((.80, .77, .71)) * (1 + .07 * paper[..., None])
    c = c * (1 - .72 * np.clip((lines - 1.55) * 2.5, 0, 1)[..., None])
    c = c + (np.array((.07, .06, .055)) - c) * np.clip((torn - 1.35) * 3, 0, 1)[..., None]
    return np.clip(c * 255, 0, 255).astype(np.uint8)


LOOKS = dict(fern=leaf("#41692a", "#b9d25a", "#74934a", rough=.52) | dict(specular=.3), birch=leaf("#4b7630", "#c6d95e", "#8aa65c", spots=.25), grass=leaf("#557c35", "#c0d568", "#88a058", veins=5, parallel=True), sorrel=leaf("#4a7d33", "#b4d860", "#80a860", veins=4))
WOOD = dict(fern=dict(color="#5a5426", roughness=.6), birch=dict(color=P.ImagePaint(bark(), repeat=(1, 14)), roughness=.7), grass=dict(color="#5f8436"), sorrel=dict(color="#8c6a4a"), twig=dict(color="#5d5040", roughness=.8))


def plant(kind, look, seed, flutter=0., age=1.):
    """Its stems and its blades, as solids to add or to copy."""
    got, parts = G.grow(kind, seed, age), []
    if "stem" in got:
        p, f, uv, own = got["stem"]
        parts.append(P.Mesh(p, f, normals="smooth", uvs=uv * (1, 1 / 14), **WOOD[look]))
    if "blade" not in got:
        return P.Group(*parts)
    p, f, uv, own = got["blade"]
    parts.append(P.Mesh(p, f, normals="smooth", uvs=G.in_tiles(uv, own, seed), double_sided=True, **LOOKS[look]))
    return P.Group(*parts)


def strewn(n, box, keep, gap, seed):
    """Places by chance in box = (x0, x1, y0, y1), no two nearer than `gap`, where keep(x, y) from 0 to 1 is above a throw."""
    r, out, grid = np.random.default_rng(seed), [], {}
    x, y, z = r.uniform(box[0], box[1], 40 * n), r.uniform(box[2], box[3], 40 * n), r.uniform(0, 1, 40 * n)
    for a, b in np.stack([x, y], 1)[z < keep(x, y)]:
        i, j = int(a // gap), int(b // gap)
        if all((a - p) ** 2 + (b - q) ** 2 > gap * gap for u in (-1, 0, 1) for v in (-1, 0, 1) for p, q in grid.get((i + u, j + v), ())):
            grid.setdefault((i, j), []).append((a, b))
            out.append((a, b))
            if len(out) == n:
                break
    return np.array(out)


def field(things, xy, size, much, often, seed, slant=.08):
    r, n = np.random.default_rng(seed), len(xy)
    rows = P.Rows(x=xy[:, 0], y=xy[:, 1], place=np.c_[xy, ground(xy[:, 0], xy[:, 1]) - .01], own=r.uniform(0, 1, n), round=r.uniform(0, 2 * math.pi, n), lx=r.normal(0, slant, n), ly=r.normal(0, slant, n),
                  size=r.uniform(*size, n), which=r.integers(0, len(things), n), turn=lambda r: leaning(r, much, often))
    return P.Copies(things, rows)


off = lambda x, y: np.abs(x - way(y))
grown = {}
grown["ferns"] = lambda: field([plant(G.FERN_FAR, "fern", s) for s in range(4)], strewn(int(620 * MANY), (-9, 9, 1.2, 34), lambda x, y: np.clip((off(x, y) - .62) * 3, 0, 1) * np.clip(.55 + .9 * noise(x, y, 2.6, 8), .03, 1), .42, 1), (.55, 1.15), .16, 1.1, 1)
grown["grass"] = lambda: field([plant(G.GRASS, "grass", s) for s in range(5)], strewn(int(2600 * MANY), (-7, 7, -2, 22), lambda x, y: np.clip((off(x, y) - .36) * 4, 0, 1) * np.clip(.35 + 1.1 * noise(x, y, 1.2, 9), .02, 1), .09, 2), (.35, .95), .34, 1.7, 2, .14)
grown["birches"] = lambda: field([plant(G.BIRCH, "birch", s) for s in range(4)], strewn(int(float(os.environ.get("TREES", "48")) * MANY), (-15, 15, -3, 44), lambda x, y: np.clip((off(x, y) - 1.35) * 2, 0, 1), 1.55, 3), (.8, 1.2), .012, .28, 3, .035)
grown["far"] = lambda: field([plant(G.BIRCH, "birch", s) for s in range(4)], strewn(int(110 * MANY), (-48, 48, 44, 105), lambda x, y: np.clip((off(x, y) - 1.2) * 2, 0, 1), 2.6, 13), (.8, 1.3), .012, .28, 13, .035)
grown["sorrel"] = lambda: field([plant(G.SORREL, "sorrel", s) for s in range(5)], strewn(int(2400 * MANY), (-3.6, 3.6, -.6, 12), lambda x, y: np.clip((off(x, y) - .44) * 5, 0, 1) * np.clip(1.3 * noise(x, y, .8, 21), 0, 1), .07, 6), (.6, 1.25), .10, 2.1, 6, .06)
grown["saplings"] = lambda: field([plant(G.SAPLING, "birch", s) for s in range(20, 23)], strewn(int(34 * MANY), (-6, 6, 2.5, 26), lambda x, y: np.clip((off(x, y) - 1.0) * 2, 0, 1), 1.0, 4), (.6, 1.2), .07, .7, 4)


def lie(n, seed, size, slant, up=.004):
    """Rows of what lies on the ground, denser near the lens; z is its flat side up."""
    r = np.random.default_rng(seed)
    x, y = r.uniform(-4.5, 4.5, n), 26 * r.uniform(0, 1, n) ** 1.7 - 1.2
    dry = np.hypot((x - POOL[0]) / POOL[2], (y - POOL[1]) / POOL[3]) > .95
    trod = r.uniform(0, 1, n) < .35 + .65 * np.clip((np.abs(x - way(y)) - .12) / .35, 0, 1)
    x, y = x[dry & trod], y[dry & trod]
    n = len(x)
    lies = lambda r: P.turn(x=(X.cos(r.round), X.sin(r.round), 0.), z=(r.a, r.b, 1.))
    e = .02                                                                     # it lies as the ground does, and a little otherwise
    return P.Rows(place=np.c_[x, y, ground(x, y) + up], size=r.uniform(*size, n), turn=lies, round=r.uniform(0, 6.28, n), a=(ground(x - e, y) - ground(x + e, y)) / (2 * e) + r.normal(0, slant, n),
                  b=(ground(x, y - e) - ground(x, y + e)) / (2 * e) + r.normal(0, slant, n), which=r.integers(0, 12, n))


def litter():
    """Last year's leaves, dry and wet, no two curled alike."""
    r, out = np.random.default_rng(5), []
    s, g = np.linspace(0, 1, 15), np.linspace(-1, 1, 5)
    w = np.where(s < .14, .012, G.ovate((s - .14) / .86, .33)) * (1 + .09 * (np.arange(15) % 2))
    k, j = np.meshgrid(np.arange(14), np.arange(4), indexing="ij")
    c = (k * 5 + j).ravel()
    f = np.concatenate([np.stack([c, c + 5, c + 6], 1), np.stack([c, c + 6, c + 1], 1)])
    uv = np.stack([np.repeat(s, 5), np.tile((g + 1) / 2, 15)], 1)
    for i in range(12):
        long, wide, twist, cup = r.uniform(-.3, 1.1), r.uniform(-.5, 1.6), r.normal(0, .5), r.uniform(-.05, .10)
        a, b = g[None] * w[:, None] * .95, (s - .5)[:, None] * np.ones(5)
        h = long * .5 * b * b + wide * a * a + twist * a * b + cup * np.sin(5 * b + 9 * a + i) * .35
        p = np.stack([b, a, h - h.min() * .8], -1).reshape(-1, 3)
        front, vein = (("#94602c", "#64401e"), ("#6e4422", "#46290f"), ("#b08a42", "#76511f"), ("#523420", "#33200f"))[i % 4]
        out.append(P.Mesh(p, f, normals="smooth", uvs=uv * (1, .24), double_sided=True, color=P.ImagePaint(G.blade_picture(front, vein, seed=i, spots=.7)), roughness=.45 + .2 * (i % 3)))
    return P.Copies(out, lie(int(34000 * MANY), 5, (.030, .062), .22))


def pebble(seed, n=26):
    r = np.random.default_rng(seed)
    v, u = np.meshgrid(np.linspace(0, math.pi, n // 2 + 1), np.linspace(0, 2 * math.pi, n + 1), indexing="ij")
    p = np.stack([np.sin(v) * np.cos(u), np.sin(v) * np.sin(u), np.cos(v)], -1)
    d = r.normal(0, 1, (9, 3))
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    cut = np.min(r.uniform(.72, 1., 9) / np.maximum(p @ d.T, .05), -1)               # flats that the stream has rounded
    p = p * np.minimum(cut, 1.)[..., None] * r.uniform((.7, .5, .32), (1, .85, .55))
    a, w = (np.arange(n // 2)[:, None] * (n + 1) + np.arange(n)[None]).ravel(), n + 1
    grey = ("#7d766a", "#5f5a52", "#8f8573", "#6d6557")[seed % 4]
    return P.Mesh(p.reshape(-1, 3), np.concatenate([np.stack([a, a + w, a + w + 1], 1), np.stack([a, a + w + 1, a + 1], 1)]), normals="smooth", color=grey, roughness=.55)


def laid(kind, look, seed):
    """A plant on its side: along +x instead of up."""
    return P.Group(plant(kind, look, seed).rotate(90 * D, axis=(0, 1, 0), about_point=P.ORIGIN))


grown["pebbles"] = lambda: P.Copies([pebble(s) for s in range(12)], lie(int(900 * MANY), 15, (.006, .034), .3, .002))
grown["twigs"] = lambda: P.Copies([laid(G.TWIG, "twig", s) for s in range(12)], lie(int(420 * MANY), 25, (.35, 1.1), .05, .012))
grown["litter"] = litter


def near():
    """The ferns beside the lens, each frond bent along its length and its feathers astir."""
    out = []
    for k, (x, y, size, seed) in enumerate(((-.92, .15, .92, 41), (.95, .55, 1.0, 42), (-1.05, 1.35, 1.05, 43), (1.12, 1.75, .95, 44))):
        z = float(ground(x, y)) - .01
        fern = plant(G.FERN, "fern", seed).scale(size, about_point=P.ORIGIN).shift((x, y, z))

        def bend(a, b, c, x=x, y=y, z=z, k=k):
            far = X.sqrt((a - x) * (a - x) + (b - y) * (b - y) + (c - z) * (c - z) + 1e-6)              # along a frond, nearly
            lean = .30 * sways(a, b, .37 * k % 1, 1.0) * far * far
            stir = .003 * far * wind(a, b) * X.sin(19 * t + 90 * a + 75 * b + 60 * c)      # small and close together, or a frond ripples as a cloth does
            return a + BLOWS[0] * lean, b + BLOWS[1] * lean, c - .35 * lean + stir
        out.append(fern if CALM else fern.bent_by(bend))
    return P.Group(*out)


grown["near"] = near
stands = [make() for name, make in grown.items() if name not in NO]

# ---------------------------------------------------------------- the air and the camera
mist = [] if "mist" in NO else [P.Haze(half_at=float(os.environ.get("HAZE", "60")), floor=0, height=3.5, color="#dfe6c4")]
scene.add(*([P.Lamp(direction=tuple(SUN), color="#fff0d6", strength=1.6, angular_size=.53 * D)] if PLAIN else []), earth, *([] if "pool" in NO else [pool]), *stands, *mist)
goes = 0 if os.environ.get("CAM") == "still" else t / 7
if os.environ.get("EXPO"):
    view.exposure = float(os.environ["EXPO"])
view.set(at=(-.06 + .10 * goes, -1.55 + 1.0 * goes, .66 + .05 * goes), look_at=(.02, 6.0, .98), fov=42 * D)
scene.play(P.Wait(END if STILL is None else 1))
P.run(scene)
