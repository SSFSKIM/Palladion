"""The bodies of fine things that the study draws: strands as points with a radius, their colours, the solid under them, lamps, sky, camera.
Lengths are metres. Colours are written in sRGB and handed on as light over Rec. 2020's primaries, as the engine has them."""
import os
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
DATA = Path(os.environ.get("FINE_DATA", Path.home() / "fine-things/data"))
TO2020 = np.array([[.627404, .329283, .043313], [.069097, .919540, .011362], [.016391, .088013, .895595]])


def shown(c):
    """light over Rec. 2020's primaries as an sRGB colour, 0 to 1"""
    c = np.clip(np.asarray(c, float) @ np.linalg.inv(TO2020).T, 0, 1)
    return np.where(c <= .0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - .055)


def linear(c):
    c = np.asarray(c, float)
    return np.where(c <= .04045, c / 12.92, ((np.maximum(c, 0) + .055) / 1.055) ** 2.4)


def light(c):
    """an sRGB colour, or many, as light"""
    if isinstance(c, str):
        c = [int(c[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    return linear(c) @ TO2020.T


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


def rect(at, to, size, colour, lux, casts=True):
    """A rectangular lamp aimed at a place, which it gives so many lux there."""
    at, to = np.array(at, float), np.array(to, float)
    z = unit(to - at)
    x = unit(np.cross(z, (0, 0, 1.)))
    y = np.cross(x, z)
    x, y = x * size[0] / 2, y * size[1] / 2
    # the form factor of the panel at the place, by summing over it
    u = (np.arange(64) + .5) / 32 - 1
    p = at + u[:, None, None] * x + u[None, :, None] * y
    d = p - to
    r2 = (d * d).sum(-1)
    w = unit(d)
    e = ((-(w @ z)) * (-(w @ z)) / r2).mean() * size[0] * size[1]
    c = light(colour)
    # `across`: x cross y shines towards +that way
    if np.dot(np.cross(x, y), to - at) < 0:
        y = -y
    return dict(kind=2, at=at, x=x, y=y, light=c / (c @ [.2627, .6780, .0593]) * lux / e, casts=casts, size=0, said=(at, to, tuple(size), colour, lux))


def sun(to, colour, lux, angle=.0093):
    c = light(colour)
    return dict(kind=1, at=unit(to), x=np.zeros(3), y=np.zeros(3), light=c / (c @ [.2627, .6780, .0593]) * lux, casts=True, size=2 * np.sin(angle / 4))


def camera(at, look, fov, up=(0, 0, 1.)):
    """`fov` in degrees, of the height"""
    ahead = unit(np.subtract(look, at))
    right = unit(np.cross(ahead, up))
    return dict(at=np.array(at, float), ahead=ahead, right=right, up=np.cross(right, ahead), tan=np.tan(np.radians(fov) / 2))


SKY0 = np.zeros((3, 3))


def body(name, p, r, root, tip, *, roughness=.3, tilt=.035, mesh=None, skin=(.5, .4, .35), lamps=(), sky=SKY0, cam=None, exposure=1.):
    n = len(p)
    root, tip = (np.broadcast_to(light(c), (n, 3)).astype(np.float32) for c in (root, tip))
    out = dict(name=name, p=p.astype(np.float32), r=np.broadcast_to(r, p.shape[:2]).astype(np.float32), root=root, tip=tip, roughness=roughness, tilt=tilt, skin=light(skin),
               lamps=list(lamps), sky=np.asarray(sky, float), cam=cam, exposure=exposure)
    out["v"], out["f"] = (np.zeros((0, 3), np.float32), np.zeros((0, 3), np.uint32)) if mesh is None else (mesh[0].astype(np.float32), mesh[1].astype(np.uint32))
    return out


# ---- the rabbit of study 17 ----------------------------------------------------------------------------------------
def rabbit(name="rabbit", colour=None, wide=.95, side=0., thick=1., window=7, edge=6, tall=1.):
    """Its coat by picture (198,723 strands of seven points). 1 is its height."""
    z = np.load(DATA / "rabbit-coat.npz")
    t = np.linspace(0, 1, 7)
    bend = .55
    line = np.stack([bend * t ** 2, 0 * t, t * (1 - .18 * bend * t)], 1)
    q, s = z["turn"].astype(float), z["size"].astype(float)
    x, y, zz, w = q.T
    R = np.stack([1 - 2 * (y * y + zz * zz), 2 * (x * y - w * zz), 2 * (x * zz + w * y), 2 * (x * y + w * zz), 1 - 2 * (x * x + zz * zz), 2 * (y * zz - w * x), 2 * (x * zz - w * y), 2 * (y * zz + w * x), 1 - 2 * (x * x + y * y)], 1).reshape(-1, 3, 3)
    p = z["place"][:, None] + s[:, None, None] * np.einsum("nij,kj->nki", R, line)
    r = s[:, None] * .016 * np.maximum(1 - t ** 1.6, .06)[None] * thick
    tint = z["tint"].astype(float)
    rng = np.random.default_rng(5)
    paler = rng.random(len(s)) < .3
    tip = np.where(paler[:, None], tint + .35 * (1 - tint), tint)
    if colour is not None:
        tint = tip = np.asarray(colour)
    at, W = np.array([0, 0, .70]), wide
    back = np.array([np.cos(np.radians(-90 + side)) * np.cos(np.radians(6)), np.sin(np.radians(-90 + side)) * np.cos(np.radians(6)), np.sin(np.radians(6))])
    eye = at + back * W / 2 / (np.tan(np.radians(7)) * 16 / 9)
    S = .95
    lamps = [rect(at + np.array([-1.5, -.7, .8]) * S, at, (1.2 * S, 1.5 * S), "#eef3ff", window), rect(at + np.array([1.1, 1.3, .9]) * S, at, (.7 * S, .7 * S), "#bcd0ff", edge),
             rect(at + np.array([1.2, -2.2, .5]) * S, at, (3 * S, 2 * S), "#dfe4f0", .7, casts=False)]
    fill = light("#181b22")
    return body(name, p, r, tint, tip, mesh=(z["points"], z["faces"]), skin=(.45, .36, .28) if colour is None else colour, lamps=lamps, sky=[fill] * 3, cam=camera(eye, at, 14))


def rabbit2(name="rabbit2", **k):
    """The same rabbit in study 17's second coat, as its maker writes it: 350,044 strands about .1 mm thick at a rabbit's 40 cm."""
    z, coat, thing = np.load(DATA / "rabbit2-strands.npz"), np.load(DATA / "rabbit2-coat.npz"), np.load(DATA / "rabbit2-thing.npz")
    o = rabbit(name)
    root, tip = (light(z[c]).astype(np.float32) for c in ("color", "tip_color"))
    o.update(p=z["points"].astype(np.float32), r=z["radius"].astype(np.float32), root=root, tip=tip, v=coat["points"].astype(np.float32), f=thing["faces"].astype(np.uint32), skin=root.mean(0) * .8)
    return o


# ---- a lock of hair -------------------------------------------------------------------------------------------------
def lock(name, colour, n=6000, points=24, wave=.006, long=.25, radius=.0125, thick=4e-5, roughness=.3, back=0.):
    """Hair hanging from a line, gathered in tufts, in the light of a window from the left and a lamp from behind."""
    rng = np.random.default_rng(3)
    t = np.linspace(0, 1, points)
    a = rng.random(n) * 2 * np.pi
    c = np.sqrt(rng.random(n)) * radius
    base = np.stack([c * np.cos(a), .5 * c * np.sin(a)], 1)
    tufts = 40
    centres = np.stack([rng.uniform(-1, 1, tufts) * radius, rng.uniform(-.5, .5, tufts) * radius], 1)
    of = ((base[:, None] - centres[None]) ** 2).sum(-1).argmin(1)
    own = np.random.default_rng(4).normal(size=(tufts, 4))
    pull = .75 * t[None, :, None] ** 1.5
    xy = base[:, None] * (1 + .5 * t[None, :, None]) * (1 - pull) + centres[of][:, None] * (1 + .8 * t[None, :, None]) * pull
    turn = 2 * np.pi * (2.2 * t[None] * (1 + .12 * own[of, 0:1]) + own[of, 1:2])
    amp = wave * t[None] ** .7
    xy = xy + np.stack([amp * np.sin(turn), .6 * amp * np.cos(turn + own[of, 2:3])], -1)
    stray = rng.normal(size=(n, 2)) * .0012
    xy = xy + stray[:, None] * (t[None, :, None] ** 2) * (1 + 4 * (rng.random(n) < .04)[:, None, None])
    size = long * (1 - .18 * rng.random(n) ** 2)
    z = -size[:, None] * t[None]
    p = np.concatenate([xy, z[..., None]], -1)
    r = thick * np.minimum(1, 4 * (1 - t) + .15)[None]
    at = np.array([0, 0, -.11])
    tone = np.clip(np.asarray(colour) * rng.normal(1, .06, (n, 1)), 0, 1)
    lamps = [rect(at + np.array([-.5, -.55, .35]), at, (.4, .5), "#fff4e6", 6), rect(at + np.array([.35, .6, .3]), at, (.25, .25), "#dfe8ff", 9 + back)]
    return body(name, p, np.broadcast_to(r, (n, points)), tone, tone, roughness=roughness, lamps=lamps, sky=[light((.30, .32, .36)) * .25, light((.25, .25, .27)) * .25, light((.15, .13, .12)) * .25],
                cam=camera(at + np.array([.05, -1.1, .05]), at, 13))


# ---- a head of hair ------------------------------------------------------------------------------------------------
def head(name, colour, n=100000, points=20, thick=4e-5, roughness=.3, long=.22, wide=1.):
    """Combed from a parting, falling to the shoulders over a head and a neck, in locks."""
    rng = np.random.default_rng(8)
    ax = np.array([.075, .095, .11])  # the skull's half axes, the face to -y
    d = unit(rng.normal(size=(3 * n, 3)))
    ok = (d[:, 2] > -.35 + .0 * d[:, 1]) & ~((d[:, 1] < -.45) & (d[:, 2] < .55)) & ~((np.abs(d[:, 0]) > .85) & (d[:, 1] < .1) & (d[:, 2] < .3))
    d = d[ok][:n]
    n = len(d)
    root = d * ax
    normal = unit(d / ax)
    # tufts: each strand goes with the nearest of 700 leaders
    m = 700
    lead = d[rng.choice(n, m, replace=False)]
    from scipy.spatial import cKDTree
    of = cKDTree(lead).query(d)[1]
    own = rng.normal(size=(m, 5))
    t = np.linspace(0, 1, points)
    p = np.zeros((n, points, 3))
    p[:, 0] = root
    side = np.sign(d[:, 0] + .02)
    way = normal.copy()
    size = long * (1 + .10 * own[of, 0]) * (1 - .15 * rng.random(n) ** 2)
    step = size / (points - 1)
    x = root.copy()
    noise = rng.normal(size=(n, 3))
    for k in range(1, points):
        # away from the parting and down, held off the head
        q = x / ax
        rr = np.linalg.norm(q, axis=1, keepdims=True)
        out = unit(q / ax)
        comb = np.stack([side * .9 * np.exp(-6 * t[k]), .35 * np.exp(-5 * t[k]) + 0 * side, -1.0 + 0 * side], 1)
        want = comb - out * np.minimum((comb * out).sum(1, keepdims=True), 0) * (rr < 1.35)
        way = unit(way * .45 + unit(want) * .55 + .035 * noise + .05 * own[of][:, 1:4])
        x = x + way * step[:, None]
        q = x / ax
        rr = np.linalg.norm(q, axis=1, keepdims=True)
        lift = 1.03 + .16 * rng.random() * 0 + .10 * (np.abs(noise[:, :1]) * .5 + .3)
        x = np.where(rr < lift, x * lift / rr, x)
        p[:, k] = x
    # locks: each strand drawn to its leader's line
    first = np.zeros(m, int)
    near = cKDTree(d).query(lead)[1]
    pull = (.65 * t ** 1.4)[None, :, None]
    p = p * (1 - pull) + p[near][of] * pull + (rng.normal(size=(n, 1, 3)) * .0016) * t[None, :, None]
    wave = 2 * np.pi * (3.2 * t[None] + own[of, 4:5])
    p[..., 0] += .0035 * t[None] * np.sin(wave)
    p[..., 1] += .0035 * t[None] * np.cos(wave)
    r = np.broadcast_to(thick * np.minimum(1, 5 * (1 - t) + .2)[None], (n, points))
    u, v = np.meshgrid(np.linspace(0, np.pi, 49), np.linspace(0, 2 * np.pi, 97), indexing="ij")
    ball = np.stack([np.sin(u) * np.cos(v), np.sin(u) * np.sin(v), np.cos(u)], -1).reshape(-1, 3)
    i = (np.arange(48)[:, None] * 97 + np.arange(96)[None]).ravel()
    faces = np.concatenate([np.stack([i, i + 97, i + 1], 1), np.stack([i + 1, i + 97, i + 98], 1)])
    skull = ball * ax * .995
    neck = np.where(True, ball * [.05, .05, .13] + [0, .015, -.14], 0)
    bust = ball * [.17, .10, .10] + [0, .03, -.31]
    mesh = np.concatenate([skull, neck, bust]), np.concatenate([faces, faces + len(ball), faces + 2 * len(ball)])
    at = np.array([0, 0, -.06])
    lamps = [rect(at + np.array([-.9, -.9, .55]), at, (.6, .8), "#fff3e4", 6), rect(at + np.array([.7, .9, .6]), at, (.4, .4), "#dbe6ff", 9)]
    tone = np.clip(np.asarray(colour) * rng.normal(1, .06, (n, 1)), 0, 1)
    eye = at + wide * np.array([-.75, -1.25, .15])
    return body(name, p, r, tone, tone, roughness=roughness, mesh=mesh, skin=(.72, .55, .47), lamps=lamps, sky=[light((.30, .32, .36)) * .3, light((.25, .25, .27)) * .3, light((.15, .13, .12)) * .3], cam=camera(eye, at, 16))


def ball(name="ball", colour=(.72, .56, .40), n=100000, points=7, tall=.16, thick=.0015):
    """A ball of radius 1 with fur all over it, which leans one way and that: ground with no end, and nothing bare."""
    rng = np.random.default_rng(7)
    k = np.arange(n) + .5
    z, a = 1 - 2 * k / n, 2.39996323 * k
    out = np.stack([np.sqrt(1 - z * z) * np.cos(a), np.sqrt(1 - z * z) * np.sin(a), z], 1)
    side = np.cross(out, rng.normal(size=(n, 3)))
    side *= (.7 * np.abs(rng.normal(size=n)) / np.linalg.norm(side, axis=1))[:, None]
    t = np.linspace(0, 1, points)[None, :, None]
    p = out[:, None] * (1 + tall * t) + side[:, None] * tall * t ** 2
    r = thick * np.maximum(1 - np.linspace(0, 1, points) ** 1.6, .06)
    m = 400  # the ball's faces, by turns and heights
    u, v = np.meshgrid(np.arange(2 * m), np.arange(m + 1), indexing="ij")
    at = np.stack([np.sin(np.pi * v / m) * np.cos(np.pi * u / m), np.sin(np.pi * v / m) * np.sin(np.pi * u / m), np.cos(np.pi * v / m)], -1).reshape(-1, 3)
    i = lambda x, y: (x % (2 * m)) * (m + 1) + y
    u, v = (w.reshape(-1) for w in np.meshgrid(np.arange(2 * m), np.arange(m), indexing="ij"))
    faces = np.concatenate([np.stack([i(u, v), i(u, v + 1), i(u + 1, v)], 1)[v > 0], np.stack([i(u + 1, v), i(u, v + 1), i(u + 1, v + 1)], 1)[v < m - 1]])
    return body(name, p, np.broadcast_to(r, (n, points)), colour, colour, mesh=(at * .9995, faces), skin=colour, sky=np.ones((3, 3)), cam=camera((0, -9, 0), (0, 0, 0), 16))


BLACK, WHITE, BLOND, BROWN = (.06, .045, .04), (.93, .92, .90), (.80, .62, .40), (.30, .17, .10)
ALL = dict(
    ball=ball, white_ball=lambda: ball("white_ball", (1., 1., 1.)),
    rabbit=rabbit, rabbit2=rabbit2, white_rabbit=lambda: rabbit("white_rabbit", colour=(.94, .93, .91)), black_rabbit=lambda: rabbit("black_rabbit", colour=(.07, .06, .055)),
    lock_black=lambda: lock("lock_black", BLACK), lock_white=lambda: lock("lock_white", WHITE), lock_blond=lambda: lock("lock_blond", BLOND),
    head_black=lambda: head("head_black", BLACK), head_white=lambda: head("head_white", WHITE), head_blond=lambda: head("head_blond", BLOND), head_brown=lambda: head("head_brown", BROWN))


def make(name):
    """a scene by its name; NAME.evenly: white and in an even light of 1 from everywhere, so that all of it is 1; NAME.K: lit by its lamp K alone;
    NAME.bare: with a strand in a thousand; NAME.sky: with no lamps; NAME.even: in an even light of 1"""
    name, *hows = name.split(".")
    z = ALL[name]()
    for how in hows:
        if how == "evenly":
            z["root"][:] = z["tip"][:] = 1
            z["skin"], z["lamps"], z["sky"], z["exposure"] = np.ones(3), [], np.ones((3, 3)), 1.
        elif how == "bare":
            for k in ("p", "r", "root", "tip"):
                z[k] = z[k][:max(len(z[k]) // 1000, 1)]
        elif how == "even":
            z["lamps"], z["sky"] = [], np.ones((3, 3))
        elif how == "sky":
            z["lamps"] = []
        else:
            z["lamps"], z["sky"] = [z["lamps"][int(how)]], SKY0
    z["name"] = ".".join([name, *hows])
    return z


def width(name, h):
    return (480 if name.startswith("lock") else 960) * h // 540


def expose(a):
    """by which a picture's light is shown: its upper fifth at a middle grey"""
    lit = a[..., :3][a[..., 3] > .5]
    return .35 / max(np.percentile(lit.mean(-1), 80), 1e-9)
