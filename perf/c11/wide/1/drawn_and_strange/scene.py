"""Big Buck Bunny and the dandelion clock: eight seconds for the film's trailer.

A big rabbit smells a dandelion clock as large as his head. One seed sits down on his nose, he sneezes, and
the whole clock comes back to him: it catches all over his fur, and the evening wind takes him along.

All of it is made here. The figure and the land are meshes of numpy, the acting is a table of keys gone
through on smooth cubics, and the seeds' ways are worked out before the first frame.
"""

import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Group, Light

LENGTH, FPS, FINE = 8.0, 60, 120
T = np.linspace(0, LENGTH, int(LENGTH * FINE) + 1)
SNEEZE, LIFT = 2.60, 5.05
now = X.time()
rng = np.random.default_rng(11)
D = math.pi / 180


# ------------------------------------------------------------------ numbers
def rgb(c):
    return np.array([int(c[i:i + 2], 16) for i in (1, 3, 5)]) / 255


def unit(v):
    v = np.asarray(v, float)
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def ease(a, b, x):
    s = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return s * s * (3 - 2 * s)


def keys(*pairs, at=T):
    """Through the keys (second, value) on cubics that never go beyond a key."""
    t, v = np.array(pairs, float).T
    h, d = np.diff(t), np.diff(v) / np.diff(t)
    m = np.zeros(len(t))
    for i in range(1, len(t) - 1):
        if d[i - 1] * d[i] > 0:
            a, b = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
            m[i] = (a + b) / (a / d[i - 1] + b / d[i])
    k = np.clip(np.searchsorted(t, at, side="right") - 1, 0, len(t) - 2)
    s = np.clip((at - t[k]) / h[k], 0, 1)
    return ((1 + 2 * s) * (1 - s) ** 2 * v[k] + s * (1 - s) ** 2 * h[k] * m[k]
            + s * s * (3 - 2 * s) * v[k + 1] + s * s * (s - 1) * h[k] * m[k + 1])


def spring(x, hz=2.6, damping=.35):
    """What comes after x as a mass on a spring does."""
    y, v, out, w, dt = x[0], 0., np.empty_like(x), 2 * math.pi * hz, 1 / FINE / 4
    for i, goal in enumerate(x):
        for _ in range(4):
            v += dt * (w * w * (goal - y) - 2 * damping * w * v)
            y += dt * v
        out[i] = y
    return out


def qaxis(axis, angle):
    angle = np.atleast_1d(np.asarray(angle, float))
    return np.concatenate([np.sin(angle / 2)[:, None] * unit(axis), np.cos(angle / 2)[:, None]], 1)


def qmul(a, b):
    ax, ay, az, aw = np.moveaxis(a, -1, 0)
    bx, by, bz, bw = np.moveaxis(b, -1, 0)
    return np.stack([aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
                     aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz], -1)


def qrot(q, v):
    u, w = q[..., :3], q[..., 3:]
    c = np.cross(u, v)
    return v + 2 * (w * c + np.cross(u, c))


def qto(d, start=(0, 0, 1.)):
    """The turn that brings `start` to each direction."""
    d, s = unit(d), np.broadcast_to(np.asarray(start, float), np.shape(d))
    q = np.concatenate([np.cross(s, d), 1 + (s * d).sum(-1, keepdims=True)], -1)
    q[q[..., 3] < 1e-6] = (1, 0, 0, 0)
    return unit(q)


def steady(q):
    """The same turns, without a change of sign from one moment to the next."""
    flip = np.cumprod(np.where((q[1:] * q[:-1]).sum(-1) < 0, -1, 1), 0)
    return np.concatenate([q[:1], q[1:] * flip[..., None]], 0)


def turn(yaw=0, pitch=0, roll=0):
    """Degrees through time: round z, then forwards about y, then to the side about x."""
    y, p, r = (np.broadcast_to(np.asarray(a, float) * D, T.shape) for a in (yaw, pitch, roll))
    return steady(qmul(qmul(qaxis((0, 0, 1), y), qaxis((0, 1, 0), p)), qaxis((1, 0, 0), r)))


def wave_noise(seed, hz):
    r = np.random.default_rng(seed)
    f, a = hz * r.uniform(.6, 1.5, 6), r.uniform(0, 6.28, 6)
    return sum(np.sin(2 * math.pi * f_ * T + a_) for f_, a_ in zip(f, a)) / 6 ** .5


def table(values):
    v = np.asarray(values, float)
    v = v[:, None] if v.ndim == 1 else v
    tab = X.SampledTable(0, LENGTH, v)
    out = tuple(X.sampled(tab, now, k) for k in range(v.shape[1]))
    return out if len(out) > 1 else out[0]


def told(values):
    """The same as a tracker, which the copies' formulas may read where they may not read a table."""
    v = P.ValueTracker(0)
    v.set_value(table(values))
    TOLD.append(v)
    return v.value


TOLD = []


# ------------------------------------------------------------------ groups that a table moves
def nodes(things):
    return [getattr(m, "node", m) for m in things]


def held(*things, place=None, turned=None, size=None):
    g = Group(*nodes(things))
    if place is not None:
        g.translation = table(place) if np.ndim(place) == 2 else tuple(map(float, place))
    if turned is not None:
        g.rotation = table(turned) if np.ndim(turned) == 2 else tuple(map(float, turned))
    if size is not None:
        g.scale = table(size) if np.ndim(size) == 2 else tuple(map(float, size))
    return g


# ------------------------------------------------------------------ shapes
def sheet(rows, cols, closed=True):
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(cols if closed else cols - 1), indexing="ij")
    a, b = i * cols + j, i * cols + (j + 1) % cols
    return np.stack([a, b, b + cols, a, b + cols, a + cols], -1).reshape(-1, 3)


def smin(a, b, k):
    h = np.clip(.5 + .5 * (b - a) / k, 0, 1)
    return b + (a - b) * h - k * h * (1 - h)


def ellipsoid(p, c, r):
    q = (p - np.asarray(c, float)) / np.asarray(r, float)
    n = np.linalg.norm(q, axis=-1)
    return n * (n - 1) / np.maximum(np.linalg.norm(q / np.asarray(r, float), axis=-1), 1e-9)


def limb(p, a, b, ra, rb):
    a, b = np.asarray(a, float), np.asarray(b, float)
    h = np.clip(((p - a) @ (b - a)) / ((b - a) @ (b - a)), 0, 1)
    return np.linalg.norm(p - a - h[..., None] * (b - a), axis=-1) - (ra + (rb - ra) * h)


def surface_of(f, centre, dirs, far=1.6):
    """Where the rays from the centre leave the form f < 0, and the way it faces there."""
    centre, dirs = np.asarray(centre, float), unit(dirs)
    r = np.linspace(far, .02, 90)
    inside = np.stack([f(centre + dirs * q) < 0 for q in r])
    k = np.maximum(inside.argmax(0), 1)
    hi, lo = r[k - 1], r[k]
    for _ in range(22):
        m = (hi + lo) / 2
        within = f(centre + dirs * m[:, None]) < 0
        lo, hi = np.where(within, m, lo), np.where(within, hi, m)
    p = centre + dirs * lo[:, None]
    e = 1e-3
    n = unit(np.stack([f(p + e * a) - f(p - e * a) for a in np.eye(3)], -1))
    return p, n


def shell(f, centre, nu=72, nv=96, pole="x"):
    a = np.linspace(1e-3, math.pi - 1e-3, nu)
    b = np.arange(nv) * 2 * math.pi / nv
    A, B = np.meshgrid(a, b, indexing="ij")
    d = np.stack([np.cos(A), np.sin(A) * np.cos(B), np.sin(A) * np.sin(B)], -1).reshape(-1, 3)
    if pole == "z":
        d = d[:, [1, 2, 0]]
    p, n = surface_of(f, centre, d)
    return p, sheet(nu, nv), n


def cap(radius, angle, n=40, rings=10):
    """A piece of a ball round +x, `angle` from its middle to its rim."""
    a = np.linspace(1e-3, angle, rings)
    b = np.arange(n) * 2 * math.pi / n
    A, B = np.meshgrid(a, b, indexing="ij")
    d = np.stack([np.cos(A), np.sin(A) * np.cos(B), np.sin(A) * np.sin(B)], -1).reshape(-1, 3)
    return radius * d, sheet(rings, n), d


def pipe(points, radius, sides=14):
    p = np.asarray(points, float)
    r = np.broadcast_to(np.asarray(radius, float), len(p))
    d = unit(np.gradient(p, axis=0))
    u = unit(np.cross(d[0], (0, 0, 1) if abs(d[0][2]) < .9 else (1, 0, 0)))
    a = np.arange(sides) * 2 * math.pi / sides
    out, nor = [], []
    for at, way, q in zip(p, d, r):
        u = unit(u - way * (u @ way))
        c = np.outer(np.cos(a), u) + np.outer(np.sin(a), np.cross(way, u))
        out.append(at + q * c)
        nor.append(c)
    return np.vstack(out), sheet(len(p), sides), np.vstack(nor)


def merged(*shapes):
    n = np.cumsum([0] + [len(s[0]) for s in shapes])
    return (np.vstack([s[0] for s in shapes]), np.vstack([s[1] + k for s, k in zip(shapes, n)]),
            np.vstack([s[2] for s in shapes]))


def facing_out(p, f, n):
    """The triangles, each counter-clockwise seen from the side its normals point to."""
    p, f = np.asarray(p, float), np.asarray(f)
    wrong = (np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]) * n[f].sum(1)).sum(1) < 0
    return np.where(wrong[:, None], f[:, ::-1], f)


def mesh(shape, color=None, colors=None, rough=.6, glow=None, shadow=True, **kw):
    p, f, n = shape
    f = facing_out(p, f, n)
    look = dict(vertex_colors=np.clip(colors, 0, 1)) if colors is not None else dict(color=color)
    m = P.Mesh(p, f, normals=n, roughness=rough, double_sided=True, casts_shadows=shadow, **look, **kw)
    if glow is not None:
        m.node.emission = tuple(float(g) for g in glow)
    return m


def ball(at, r, color, rough=.6, n=28, glow=None, shadow=True):
    r = np.broadcast_to(np.asarray(r, float), 3)
    p, f, d = cap(1, math.pi - 1e-3, n, n // 2 + 2)
    return mesh((np.asarray(at, float) + p * r, f, unit(d / r)), color, rough=rough, glow=glow, shadow=shadow)


# ------------------------------------------------------------------ colours
PLUM, PLUM_DARK, TIP, ROOT = rgb("#9a6a48"), rgb("#6d4733"), rgb("#d8ab7d"), rgb("#7b533b")
FACE, FACE_LIGHT, MASK, BLUSH = rgb("#c49570"), rgb("#fff1de"), rgb("#a8683f"), rgb("#ec8a72")
TEAL, NOSE = "#1f9c96", "#d9707c"

# ------------------------------------------------------------------ the acting, in keys
HEADING = -40 * D  # he looks to the right and a little towards us
FORWARD, LEFT = np.array([math.cos(HEADING), math.sin(HEADING), 0]), np.array([-math.sin(HEADING), math.cos(HEADING), 0])

body_pitch = keys((0, 15), (.45, 17), (.9, 14), (1.25, 8), (1.55, 5), (1.8, -7), (1.98, -3), (2.38, -17), (2.52, -19), (2.61, 23),
                  (2.68, 27), (2.90, -27), (3.08, -10), (3.3, -15), (3.6, -12), (4.6, -11), (4.95, -9), (5.4, 1), (6.1, 9), (7.0, 5), (8, 8))
tall = keys((0, 1), (.4, 1.01), (.9, 1), (1.5, 1), (1.8, 1.07), (1.98, 1.04), (2.38, 1.15), (2.52, 1.17), (2.61, .86), (2.68, .84),
            (2.82, 1.14), (2.98, .82), (3.12, 1.07), (3.28, .97), (3.45, 1), (5.0, 1), (5.2, 1.07), (5.6, 1.02), (8, 1.01))
swell = keys((0, 1), (1.5, 1), (1.8, 1.06), (1.98, 1.05), (2.38, 1.13), (2.52, 1.15), (2.62, 1.0), (3, 1.06), (3.3, 1), (8, 1))
head_pitch = keys((0, 3), (.18, -3), (.32, 5), (.46, -2), (.62, 4), (.95, 0), (1.2, 5), (1.45, 4), (1.8, -14), (1.98, -8), (2.38, -25),
                  (2.52, -29), (2.61, 3), (2.70, 13), (2.93, -20), (3.12, 10), (3.35, -2), (3.9, 0), (4.15, 4), (4.55, 6), (4.75, 0),
                  (5.05, 0), (5.3, 15), (5.65, 13), (6.05, 0), (6.6, -9), (7.3, -5), (8, -10))
head_yaw = keys((0, -5), (.85, -5), (1.18, -25), (1.5, -27), (1.8, -20), (2.52, -24), (2.61, -8), (2.75, -10), (3.1, -4), (3.85, -4), (4.12, -44), (4.45, -46),
                (4.66, -14), (5.05, -16), (5.3, -8), (5.9, -8), (6.5, -16), (8, -8))
head_roll = keys((0, 0), (.9, -4), (1.4, 6), (1.75, 0), (3.2, 0), (3.5, 9), (3.9, 6), (4.12, -8), (4.45, -10), (4.68, 9), (5.1, 7), (5.4, 0),
                 (6.5, -7), (7.3, 5), (8, -3))
mouth = keys((0, .02), (1.5, .02), (1.8, .5), (1.98, .3), (2.38, .85), (2.52, 1), (2.57, .55), (2.63, 1.25), (2.80, .7), (3.05, .15), (3.3, .03),
             (4.95, .03), (5.15, .6), (5.55, .5), (6.0, .12), (6.5, .62), (7.2, .5), (8, .72))
lid_r = keys((0, .06), (.30, .06), (.36, 1), (.42, 1), (.52, .04), (1.1, 0), (1.5, .02), (1.8, .5), (1.98, .3), (2.36, .9), (2.50, 1), (3.42, 1),
             (3.62, .25), (3.9, .08), (4.0, 1), (4.06, 1), (4.14, .02),
             (4.70, .03), (4.78, 1), (4.84, .9), (4.93, .08), (5.12, 0), (6.9, 0), (7.02, 1), (7.09, 1), (7.22, .03), (8, .04))
lid_l = keys((0, .06), (.30, .06), (.36, 1), (.42, 1), (.52, .04), (1.1, 0), (1.5, .02), (1.8, .5), (1.98, .3), (2.36, .9), (2.50, 1), (3.66, 1),
             (3.86, .15), (3.9, .08), (4.0, 1), (4.06, 1), (4.14, .02),
             (4.70, .03), (4.78, 1), (4.84, .9), (4.93, .08), (5.12, 0), (6.9, 0), (7.02, 1), (7.09, 1), (7.22, .03), (8, .04))
cross = keys((0, 0), (.62, 0), (1.12, 21), (1.55, 24), (1.85, 10), (2.3, 0), (8, 0))
look_yaw = keys((0, 0), (3.8, 0), (3.95, -24), (4.5, -26), (4.66, -14), (5.05, -14), (5.25, 0), (6, 0), (6.5, 8), (8, 4))
look_pitch = keys((0, 0), (.45, -4), (.62, -20), (.85, -14), (1.12, 13), (1.55, 14), (1.9, 0), (3.8, 0), (4, 10), (4.5, 13), (4.66, 0), (5.05, 0),
                  (5.25, 15), (5.65, 13), (6.1, -4), (8, -4))
brow = keys((0, .3), (.6, .8), (1.12, 1.1), (1.5, 1), (1.8, .2), (2.4, 1), (2.52, 1.1), (2.62, -.35), (3.2, -.25), (3.6, .5), (4.1, 1.1), (4.5, 1.3),
            (4.7, .4), (5.1, 1.3), (5.6, 1.3), (6.4, .7), (8, .9))
bristle = keys((0, .22), (1.5, .22), (1.8, .5), (1.98, .42), (2.38, .85), (2.52, 1), (2.62, 1.12), (2.8, .5), (3.1, .75), (3.5, .62), (4.8, .66), (5.4, .9), (8, .95))
arm_raise = keys((0, 58), (.9, 62), (1.4, 50), (1.8, 74), (1.98, 66), (2.38, 92), (2.52, 98), (2.62, -46), (2.72, -52), (2.95, 92), (3.2, 24), (3.6, 34),
                 (4.8, 32), (5.2, 66), (5.6, 50), (6.2, 34), (6.8, 18), (8, 24))
arm_out = keys((0, 8), (1.4, 12), (1.8, 26), (1.98, 20), (2.38, 44), (2.52, 50), (2.62, 74), (2.95, 78), (3.2, 46), (3.6, 34), (4.8, 32),
               (5.2, 84), (5.6, 92), (6.2, 88), (6.8, 100), (8, 96))
leg = keys((0, 0), (2.58, 0), (2.66, -12), (2.82, 46), (2.98, 72), (3.2, 80), (4.9, 80), (5.25, 40), (5.6, 8), (6.2, 14), (8, 20))
rise = keys((0, 0), (2.63, 0), (2.80, .24), (2.97, -.05), (3.10, .02), (3.25, -.04), (4.95, -.04), (5.25, .16), (5.7, .75), (6.4, 1.75), (7.2, 2.95), (8, 4.15))
back = keys((0, 0), (1.5, 0), (1.8, -.05), (2.38, -.13), (2.52, -.15), (2.62, .06), (2.70, .08), (2.97, -.26), (3.2, -.30), (5, -.30), (6, -.25), (8, -.2))
cheer = keys((0, .25), (1.0, .1), (1.6, 0), (6.0, 0), (6.7, 1), (8, 1))
puffed = np.clip(bristle * .72 - .10, 0, 1)  # how far his fur stands up
trembling = keys((0, 0), (2.2, 0), (2.5, 1), (2.56, 1), (2.6, 0), (8, 0)) * np.sin(2 * math.pi * 21 * T)
wind = keys((0, .25), (1.6, .3), (2.5, .1), (2.7, 1.3), (3.4, .5), (4.4, .3), (5.1, 1.5), (6, 1.0), (8, 1.1))
floating = ease(LIFT, LIFT + 1.1, T)
paddle = floating * keys((0, 1), (5.2, 1), (6.4, .5), (8, .25))

head_pitch = head_pitch + 1.6 * trembling + 1.2 * np.sin(2 * math.pi * .9 * T) * (T < 1.4) * 1.0
body_pitch = body_pitch + 1.0 * trembling
flail = paddle * np.sin(2 * math.pi * 2.3 * T)
flail2 = paddle * np.cos(2 * math.pi * 2.3 * T)

root = np.outer(back, FORWARD) + np.outer(rise, (0, 0, 1)) + np.outer(keys((0, 0), (5, 0), (6, .25), (8, 1.35)), (1, 0, 0)) + np.outer(
    keys((0, 0), (5, 0), (8, .7)), (0, 1, 0)) + floating[:, None] * .035 * np.stack([wave_noise(3, .5), wave_noise(4, .5), wave_noise(5, .6)], 1)
root_turn = turn(HEADING / D - 40 * ease(5.5, 7.6, T) + floating * (4 + 5 * np.sin(1.3 * (T - LIFT))), floating * 2.5 * np.sin(2.1 * (T - LIFT)), floating * 6 * np.sin(1.7 * (T - LIFT)))
body_size = np.stack([swell * tall ** -.45, swell * tall ** -.45, tall], 1)
HIP = np.array([0, 0, .16])
body_place, body_turn = np.tile(HIP, (len(T), 1)), turn(0, body_pitch, 0)
NECK = np.array([.10, 0, .93])
head_turn = turn(head_yaw, head_pitch, head_roll)


# ------------------------------------------------------------------ his body: forms, and what grows on them
def torso_form(p):
    return smin(ellipsoid(p, (-.03, 0, .50), (.60, .62, .60)), ellipsoid(p, (.02, 0, .86), (.42, .43, .40)), .25)


def head_form(p):
    skull = ellipsoid(p, (.10, 0, .30), (.47, .485, .455))
    cheeks = smin(ellipsoid(p, (.30, .22, .13), (.24, .22, .21)), ellipsoid(p, (.30, -.22, .13), (.24, .22, .21)), .08)
    muzzle = smin(limb(p, (.32, .075, .13), (.53, .070, .150), .19, .125), limb(p, (.32, -.075, .13), (.53, -.070, .150), .19, .125), .05)
    return smin(smin(skull, cheeks, .14), muzzle, .16)


def spiny_body(p):
    """How far inside his thick coat a point of the body lies, below 0 outside it."""
    d = unit(p - np.array([-.03, 0, .52]))
    return .20 - d[:, 0] - .25 * np.maximum(-d[:, 2] - .2, 0) * 3


def spiny_head(p):
    d = unit(p - np.array([.10, 0, .30]))
    ragged = .05 * np.sin(17 * d[:, 1] + 1) + .035 * np.sin(31 * d[:, 1])
    return np.maximum(d[:, 2] * .95 - .62 - .55 * np.maximum(d[:, 0], 0) + ragged, -d[:, 0] - .02 + .15 * d[:, 2] + ragged)


torso = shell(torso_form, (0, 0, .56), 80, 96, pole="z")
coat = ease(-.08, .06, spiny_body(torso[0]))[:, None]
UNDER = .88
belly = FACE_LIGHT * .97 + (FACE - FACE_LIGHT) * ease(.45, .1, torso[0][:, 2])[:, None]
torso_colors = belly * UNDER * (1 - coat) + PLUM_DARK * coat


def face_colors(p):
    d = p - np.array([.10, 0, .30])
    side = np.abs(p[:, 1])
    c = np.tile(FACE, (len(p), 1))
    light = np.maximum(ease(.42, .60, p[:, 0]) * ease(.33, .2, p[:, 2]), ease(.17, .04, p[:, 2]))[:, None]
    c = c + (FACE_LIGHT - c) * light
    mask = np.exp(-(((p[:, 0] - .42) / .20) ** 2 + ((side - .22) / .15) ** 2 + ((p[:, 2] - .42) / .19) ** 2) * 1.3)[:, None]
    c = c + (MASK - c) * .75 * np.clip(mask * 1.35, 0, 1)
    blush = np.exp(-(((side - .33) / .10) ** 2 + ((p[:, 2] - .13) / .09) ** 2) * 1.2)[:, None] * (d[:, :1] > .05)
    c = c + (BLUSH - c) * .6 * blush
    under = ease(-.03, .05, spiny_head(p))[:, None]
    return c * (1 - under) + PLUM_DARK * under


head = shell(head_form, (.14, 0, .28), 110, 120)
head_colors = face_colors(head[0])


def sown(f, centre, count, seed, jitter=.35):
    r = np.random.default_rng(seed)
    k = np.arange(count) + .5
    z, a = 1 - 2 * k / count, math.pi * (1 + 5 ** .5) * k
    d = np.stack([np.sqrt(1 - z * z) * np.cos(a), np.sqrt(1 - z * z) * np.sin(a), z], -1)
    d = unit(d + r.normal(0, jitter * 2 / count ** .5, d.shape))
    return surface_of(f, centre, d)


def spike(radius, length, stops, sides=5, bend=.0):
    """A lock or a hair along z from its root: `stops` are (share of the length, width, colour)."""
    a = np.arange(sides) * 2 * math.pi / sides
    p, n, c = [], [], []
    for s, w, col in stops:
        p.append(np.stack([radius * w * np.cos(a) - bend * length * s * s, radius * w * np.sin(a), np.full(sides, s * length)], -1))
        n.append(np.stack([np.cos(a), np.sin(a), np.full(sides, .15)], -1))
        c.append(np.tile(col, (sides, 1)))
    return (np.vstack(p), sheet(len(stops), sides), unit(np.vstack(n))), np.vstack(c)


def growing(points, normals, lay, much, size, shape, colors=None, tint=None, raised=None, rough=.55, glow=None, seed=0, shadow=True):
    """Locks or hairs: each lies between its normal and the way it is laid, and `raised` sets them up."""
    r = np.random.default_rng(seed)
    away = unit(normals + r.normal(0, .07, normals.shape))
    flat = unit(normals + much * np.asarray(lay, float) + r.normal(0, .09, normals.shape))
    q0, q1 = qto(flat), qto(away)
    q1 = np.where((q0 * q1).sum(1, keepdims=True) < 0, -q1, q1)
    more = dict(tint=tint) if tint is not None else {}
    if raised is None:
        rows = P.Rows(place=points, size=size, turn=q0, **more)
    else:
        up = told(raised)

        def between(row):
            q = [row.a[k] * (1 - up) + row.b[k] * up for k in range(4)]
            long = X.sqrt(sum(v * v for v in q))
            return tuple(v / long for v in q)

        rows = P.Rows(place=points, size=size, a=q0, b=q1, turn=between, **more)
    if tint is None:
        return P.Copies(mesh(shape, colors=colors, rough=rough, glow=glow, shadow=shadow), rows)
    p, f, n = shape
    f = facing_out(p, f, n)
    return P.Copies(lambda row: P.Mesh(p, f, normals=n, color=row.tint, roughness=rough, double_sided=True, casts_shadows=shadow), rows)


LOCK, LOCK_COLORS = spike(.0135, 1, [(0, .7, ROOT), (.3, 1, PLUM), (.65, .72, PLUM), (.88, .34, TIP), (1, .03, TIP)], sides=4, bend=.16)
bp, bn = sown(torso_form, (0, 0, .56), 11000, 1)
keep = (spiny_body(bp) > -.02) & (bp[:, 2] > .06)
bp, bn = bp[keep], bn[keep]
hp, hn = sown(head_form, (.14, 0, .28), 9000, 2)
keep = (spiny_head(hp) > -.02) & (hp[:, 2] > -.06)
hp, hn = hp[keep], hn[keep]
body_long = .185 * rng.uniform(.75, 1.15, len(bp)) * (.55 + .45 * ease(0, .35, spiny_body(bp)))
head_long = .150 * rng.uniform(.75, 1.15, len(hp)) * (.45 + .55 * ease(0, .35, spiny_head(hp)))
BODY_LAY, HEAD_LAY = (-.55, 0, -.75), (-1, 0, .05)
body_coat = growing(bp, bn, BODY_LAY, .95, np.c_[np.ones(len(bp)), np.ones(len(bp)), body_long], LOCK, LOCK_COLORS, raised=puffed, seed=3, rough=.85)
head_coat = growing(hp, hn, HEAD_LAY, .95, np.c_[np.ones(len(hp)), np.ones(len(hp)), head_long], LOCK, LOCK_COLORS, raised=puffed, seed=4, rough=.85)

line = np.linspace(-1, 1, 61)
a_ = 100 * D * line
smile_p, smile_n = surface_of(head_form, (.50, 0, .14), np.stack([np.cos(a_), .8 * np.sin(a_), -.40 + .46 * np.abs(line) ** 2.0 + .07 * np.exp(-(line / .09) ** 2)], -1))


MOUTH = np.array([.50, 0, .050])


def off_the_mouth(p):
    return (np.linalg.norm(p - MOUTH, axis=1) > .205) & (np.min(np.linalg.norm(p[:, None] - smile_p[None], axis=2), 1) > .030)


HAIR, _ = spike(.0044, 1, [(0, 1, PLUM), (.6, .7, PLUM), (1, .05, PLUM)], sides=3, bend=.12)
fp, fn_ = sown(head_form, (.14, 0, .28), 21000, 5)
keep = (spiny_head(fp) < .02) & (np.linalg.norm(fp - (.655, 0, .262), axis=1) > .085) & (fp[:, 2] > -.10) & ~((fp[:, 0] > .30) & (fp[:, 2] < .17))
EYE = np.array([.435, .185, .355])
for s in (-1, 1):
    keep &= np.linalg.norm(fp - EYE * (1, s, 1), axis=1) > .150
fp, fn_ = fp[keep], fn_[keep]
keep = off_the_mouth(fp)
fp, fn_ = fp[keep], fn_[keep]
hair_tint = np.clip(face_colors(fp) * rng.uniform(.9, 1.12, (len(fp), 1)), 0, 1)
face_fur = growing(fp, fn_, (-.9, 0, -.30), 2.4, np.c_[np.ones(len(fp)), np.ones(len(fp)), rng.uniform(.040, .066, len(fp))], HAIR, tint=hair_tint, seed=6, rough=.8, shadow=False)
gp, gn = sown(torso_form, (0, 0, .56), 19000, 7)
keep = (spiny_body(gp) < .04) & (gp[:, 2] < .84)
gp, gn = gp[keep], gn[keep]
g_coat = ease(-.08, .06, spiny_body(gp))[:, None]
g_tint = (FACE_LIGHT * .97 + (FACE - FACE_LIGHT) * ease(.45, .1, gp[:, 2])[:, None]) * (1 - g_coat) + ROOT * g_coat
belly_fur = growing(gp, gn, (-.25, 0, -1), 2.3, np.c_[np.full(len(gp), 1.15), np.full(len(gp), 1.15), rng.uniform(.055, .095, len(gp))], HAIR,
                    tint=np.clip(g_tint * rng.uniform(.98, 1.14, (len(gp), 1)), 0, 1), seed=8, rough=.8, shadow=False)

# ------------------------------------------------------------------ the face
R_EYE = .162
eyes = []
for s, lid in ((1, lid_l), (-1, lid_r)):
    r = R_EYE
    white = ball((0, 0, 0), r, "#fffaf2", .22)
    iris = mesh(cap(r * 1.012, 47 * D), "#8a4b1c", rough=.2)
    ring = mesh(cap(r * 1.007, 51 * D), "#3a1d12", rough=.2)
    pupil = mesh(cap(r * 1.020, 33 * D), "#120a0c", rough=.12)
    gaze = held(white, ring, iris, pupil, turned=turn(-s * cross + look_yaw - s * 13, look_pitch - 2, 0))
    shine = [ball((r * .86, -s * 0 - .052, .072), .027, "#ffffff", .3, 14, glow=(2.2, 2.1, 1.9)), ball((r * .97, .038, -.035), .011, "#ffffff", .3, 10, glow=(1.1, 1.0, .9))]
    half = cap(r * 1.075, 90 * D, 48, 14)
    rim = pipe([(0, r * 1.08 * math.cos(q), r * 1.08 * math.sin(q)) for q in np.linspace(0, 2 * math.pi, 49)], .012, 8)
    low = np.clip(lid, 0, 1)
    upper = held(mesh(half, colors=np.tile(FACE + (MASK - FACE) * .42, (len(half[0]), 1)), rough=.75), mesh(rim, "#2a1520", rough=.6), turned=turn(0, -(172 - 107 * low), 0))
    lower = held(mesh(half, colors=np.tile(FACE, (len(half[0]), 1)), rough=.75), turned=turn(0, 160 - 40 * low - 33 * cheer * (1 - low), 0))
    lashes = held(upper, lower, turned=qmul(qaxis((0, 0, 1), s * 16 * D), qaxis((1, 0, 0), -s * 13 * D))[0])
    eyes.append(held(gaze, held(*shine, size=np.clip(1.25 * (1 - low), .001, 1)[:, None] * np.array([[1., 1, 1]])), lashes, place=EYE * (1, s, 1)))
brows = []
for s in (1, -1):
    tuft = ball((0, 0, 0), (.035, .085, .026), "#5a3440", .8)
    brows.append(held(tuft, place=np.stack([np.full(len(T), .455), np.full(len(T), s * .205), .545 + .045 * brow], 1),
                      turned=turn(s * 18, 24, s * (-14 + 16 * brow))))

NOSE_AT = np.array([.655, 0, .262])
twitch = (np.maximum(keys((0, 1), (.9, 1), (1.1, 0), (1.3, 1), (1.5, 1.6), (2.5, 1.2), (2.7, 0), (4.6, 0), (8, 0)), 0) * np.sin(2 * math.pi * 6.5 * T))
nose = held(ball((0, 0, 0), (.050, .074, .048), NOSE, .35), ball((.034, -.022, .030), .011, "#ffffff", .3, 12, glow=(.8, .75, .7)),
            place=NOSE_AT + np.stack([0 * T, .008 * twitch, .012 * np.abs(twitch)], 1), size=1 + .05 * np.stack([twitch, -twitch, twitch], 1))


smile = mesh(pipe(smile_p + smile_n * .006, .0125 * (1 - .85 * np.abs(line) ** 4), 8), "#4a2024", rough=.7)
gape = np.clip(mouth, .001, 2)
FACE_HEX = "#fdecd6"
# The open mouth hangs from the line of his lips: from each place of that line his face is followed down and under the chin,
# as a cubic of the way gone, so that the mouth can open by any amount and still lie on it. The lower lip then drops, and a
# sheet of skin goes from it back to the chin: his jaw.
wide = np.clip(gape, 0, 1.3)
fall = []
for p0 in smile_p:
    c_ = np.array([.20, .55 * p0[1], p0[2]])
    out_, th = unit(p0 - c_), np.linspace(0, 80 * D, 30)
    p_, _ = surface_of(head_form, c_, np.outer(np.cos(th), out_) + np.outer(np.sin(th), (0, 0, -1.)))
    q_ = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(p_, axis=0), axis=1))])
    p_, q_ = p_[q_ < .30], q_[q_ < .30]
    fall.append(np.linalg.lstsq(np.stack([q_, q_ ** 2, q_ ** 3], 1), p_ - p_[0], rcond=None)[0])
lips = X.SampledTable(-1, 1, np.concatenate([smile_p, smile_n, np.array(fall).reshape(len(line), 9)], 1))
mouth_open = told(np.clip(wide, .002, 1.2))
mouth_half = told(.34 + .12 * wide + .18 * ease(5.9, 6.7, T))


def within_mouth(side, share, raised, narrow=1., behind=0.):
    """A place in the mouth: `side` from corner to corner, `share` from the upper lip to the lower one; `behind` goes from
    the lower lip on, back to the chin."""
    at_, round_ = side * mouth_half * narrow, X.sqrt(X.maximum(1 - (side * narrow) ** 2, 0))
    q_ = mouth_open * round_ * (.15 * share + .07 * behind)
    drop_ = mouth_open * round_ * share * share * (1 - behind * behind)
    v_ = [X.sampled(lips, at_, k_) for k_ in range(15)]
    p_ = [v_[k_] + v_[3 + k_] * raised + v_[6 + k_] * q_ + v_[9 + k_] * q_ * q_ + v_[12 + k_] * q_ * q_ * q_ for k_ in range(3)]
    return p_[0] - .012 * drop_, p_[1], p_[2] - .105 * drop_


still_ = dict(roughness=.8, casts_shadows=False)
jaw = [P.ParametricSurface(lambda u, v: within_mouth(2 * v - 1, u, .008), resolution=(14, 40), color="#4a1220", **still_),
       P.ParametricSurface(lambda u, v: within_mouth(2 * v - 1, 1 - .42 * u * X.sqrt(X.maximum(1 - (2 * v - 1) ** 2, 0)), .013, .72), resolution=(10, 30), color="#ec7c7a", **still_),
       P.ParametricSurface(lambda u, v: within_mouth(2 * v - 1, 1., .009, 1., u), resolution=(10, 40), color=FACE_HEX, **still_)]

ears = []
nod = head_pitch + body_pitch
late1, late2 = spring(nod, 2.4, .28) - nod, spring(nod, 1.6, .22) - nod
ear_set = keys((0, -30), (.62, -18), (1.15, -4), (1.5, -6), (1.8, 0), (1.98, -6), (2.38, 16), (2.52, 20), (2.7, -16), (3.2, -26), (3.9, -26), (4.2, -6), (4.6, -8), (5.1, -14), (5.5, 0), (6.2, 0), (7, 8), (8, 6))
EAR = 1.02


def ear(side):
    """A long ear that bends evenly from its root to its tip: the root's lean and how much it curls are both late after his head."""
    own_ = side * .5
    lean = table(D * np.clip(ear_set + .55 * late1 + 5 * floating * np.sin(3.1 * T + own_), -115, 70))
    curl = table(D * np.clip(keys((0, -26), (4.8, -26), (5.8, -14), (8, -12)) + .95 * late2 + floating * 14 * np.sin(3.1 * T - 1.1 + own_), -120, 95))

    def at(u, across, front):
        x_ = z_ = 0
        for g, w_ in ((.1127, 5 / 18), (.5, 8 / 18), (.8873, 5 / 18)):  # the way along the bend, by three points of it
            x_, z_ = x_ + w_ * X.sin(lean + curl * u * g), z_ + w_ * X.cos(lean + curl * u * g)
        q = lean + curl * u
        return (EAR * u * x_ + front * X.cos(q), across, EAR * u * z_ - front * X.sin(q))

    wide_ = lambda u: .020 + .150 * X.sin(math.pi * X.minimum(.10 + .90 * u, 1)) ** .75 * (1 - .22 * u)  # noqa: E731
    shell_ = P.ParametricSurface(lambda u, v: at(u, wide_(u) * X.cos(2 * math.pi * v), .040 * (1 - .5 * u) * X.sin(2 * math.pi * v)), resolution=(36, 28), color_by=lambda u, v: u,
                                 palette=["#9a6a48", "#9a6a48", "#8d5d3e", "#5a3626"], color_range=(0, 1), lines=False, roughness=.85)
    skin = P.ParametricSurface(lambda u, v: at(.05 + .87 * u, .70 * wide_(.05 + .87 * u) * (2 * v - 1), .040 * (1 - .5 * (.05 + .87 * u)) * X.sqrt(1 - .49 * (2 * v - 1) ** 2) + .007),
                               resolution=(30, 10), color="#eba58d", roughness=.8)
    return held(shell_, skin, place=(.02, side * .185, .66), turned=qmul(qaxis((0, 0, 1), side * 14 * D), qaxis((1, 0, 0), -side * 15 * D))[0])


ears = [ear(1), ear(-1)]
lip = smile_p[len(smile_p) // 2]
teeth = [held(P.Box(.030, .054, .092, bevel=.013, color="#fffdf4", roughness=.3), place=lip + np.array([-.010, q * .029, -.036]), turned=qaxis((0, 1, 0), 8 * D)[0]) for q in (-1, 1)]
tp, tn = sown(lambda p: np.linalg.norm(p, axis=-1) - .13, (0, 0, 0), 900, 41)
TUFT, TUFT_COLORS = spike(.013, 1, [(0, .8, FACE_LIGHT * .9), (.5, 1, FACE_LIGHT), (1, .04, FACE_LIGHT)], sides=4, bend=.1)
cotton = held(ball((0, 0, 0), .135, "#f3e2ca", .9), growing(tp, tn, (0, 0, .3), .5, np.c_[np.ones(len(tp)), np.ones(len(tp)), rng.uniform(.07, .12, len(tp))], TUFT, TUFT_COLORS, seed=42, rough=.9), place=(-.66, 0, .27))

seated = held(mesh(head, colors=head_colors, rough=.75), head_coat, face_fur, *eyes, *brows, nose, smile, *jaw, *teeth, *ears, place=NECK - np.array([0, 0, .0]), turned=head_turn)

# ------------------------------------------------------------------ arms, legs, neckerchief
arms = []
for s, wave_ in ((1, flail), (-1, flail2)):
    sleeve = mesh(pipe([(0, 0, .02), (.0, 0, -.10), (.015, 0, -.22), (.03, 0, -.33)], [.105, .098, .085, .078], 18), "#a87650", rough=.8)
    paw = [ball((.04, 0, -.37), (.088, .075, .085), "#fbe8d0", .7)] + [ball((.085, q * .045, -.425 + .012 * abs(q)), (.036, .028, .042), "#fbe8d0", .7, 16) for q in (-1, 0, 1)]
    q = qmul(qaxis((1, 0, 0), s * (arm_out + 7 * wave_) * D), qaxis((0, 1, 0), -(arm_raise + 22 * wave_) * D))
    arms.append(held(ball((0, 0, .015), .104, "#a87650", .8, 20), sleeve, *paw, place=(.22, s * .43, .80), turned=steady(q), size=(1.12, 1.12, 1.25)))
legs = []
for s, wave_ in ((1, flail2), (-1, -flail2)):
    shin = mesh(pipe([(0, 0, .06), (0, 0, -.08), (.01, 0, -.19)], [.13, .115, .09], 18), "#a87650", rough=.8)
    foot = [ball((.16, 0, -.235), (.285, .115, .076), "#b88560", .75)] + [ball((.395, q * .062, -.235 + .004), (.056, .040, .046), "#fbe8d0", .7, 16) for q in (-1, 0, 1)]
    pads = [ball((.20, 0, -.294), (.120, .066, .02), "#d9827a", .7, 16)]
    legs.append(held(shin, *foot, *pads, place=(.10, s * .27, .305), turned=turn(s * 12, -(leg + 24 * wave_), 0)))

a = np.linspace(2.2, 2.2 + 2 * math.pi + .25, 70)  # its ends lie over each other behind his neck
scarf = mesh(pipe(np.stack([.06 + .47 * np.cos(a), .49 * np.sin(a), .905 - .085 * np.cos(a) + .014 * np.sin(5 * a)], 1), .083 + .014 * np.sin(7 * a), 16), TEAL, rough=.85)
KNOT = np.array([.24, -.535, .865])
blow = table(np.clip(wind + 1.3 * floating + 2.2 * np.exp(-((T - 2.72) / .12) ** 2), 0, 3))


def tail(length, lean, phase):
    """A strip of cloth from the knot: it hangs in still air and streams in the wind."""
    def at(u, v):
        s = length * u
        lift = X.minimum(blow * .62, 1.35) + lean
        ripple = .06 * u * (.25 + blow) * X.sin(9 * u - 11 * now + phase)
        w = (.055 + .075 * u) * (v - .5) * 2
        return (-s * X.sin(lift) * .9 - .02 + w * .8 * X.cos(lift), -.045 - s * .34 - ripple, -s * X.cos(lift) * .92 + w * .8 * X.sin(lift) + ripple * .4)
    m = P.ParametricSurface(at, u_range=(0, 1), v_range=(0, 1), resolution=(28, 6), color=TEAL, roughness=.85)
    return m


kerchief = [scarf, held(ball((0, 0, 0), (.075, .07, .065), "#25aaa3", .8), tail(.52, .10, 0), tail(.42, .55, 2.1), place=KNOT)]

body = held(mesh(torso, colors=torso_colors, rough=.8), body_coat, belly_fur, cotton, *arms, *kerchief, seated, place=body_place, turned=body_turn, size=body_size)
bunny = held(body, *legs, place=root, turned=root_turn)


def in_world(points, on_head):
    """Where points of his body, or of his head, are at every moment: moments x points x 3; and the turn of what they are on."""
    p = np.asarray(points, float)[None]
    q = root_turn[:, None]
    q = qmul(q, body_turn[:, None])
    if on_head:
        p = NECK + qrot(np.broadcast_to(head_turn[:, None], (len(T), p.shape[1], 4)), np.broadcast_to(p, (len(T), p.shape[1], 3)))
        all_ = qmul(q, head_turn[:, None])
    else:
        all_ = q
    p = qrot(np.broadcast_to(body_turn[:, None], (len(T), p.shape[1], 4)), p * body_size[:, None]) + HIP
    return qrot(np.broadcast_to(root_turn[:, None], (len(T), p.shape[1], 4)), p) + root[:, None], all_


# ------------------------------------------------------------------ the land
def height(x, y):
    x, y = np.asarray(x, float), np.asarray(y, float)
    r = np.hypot(x * .8, y + 1)
    crest = -13 * ease(7, 46, r) * (.55 + .45 * ease(-20, 30, y))
    small = .10 * np.sin(.45 * x + 1.2) * np.cos(.38 * y) * ease(2.0, 7, np.hypot(x, y))
    roll = 2.6 * np.sin(.043 * x + .8) * np.sin(.036 * y + .4) * ease(30, 70, r)
    ridges = sum(h * np.exp(-((y - y0 - 14 * np.sin(x * k + f)) / w) ** 2) * (.62 + .38 * np.sin(x * k * 1.7 + 2 * f))
                 for y0, w, h, k, f in ((125, 28, 8, .021, .3), (225, 44, 17, .012, 1.9), (370, 70, 30, .0075, 4.0), (580, 90, 50, .0052, .6)))
    return crest + small + roll + ridges


SUN = unit([.40, .90, .122])
eye0 = (0., -5., 1.3)
yy = np.concatenate([np.linspace(-26, 24, 90), 24 + 700 * np.linspace(.004, 1, 170) ** 2.0])
xx = np.sinh(np.linspace(-4.2, 4.2, 230)) * 17
XX, YY = np.meshgrid(xx, yy, indexing="xy")
ZZ = height(XX, YY)
e = .05
nn = unit(np.stack([-(height(XX + e, YY) - height(XX - e, YY)) / (2 * e), -(height(XX, YY + e) - height(XX, YY - e)) / (2 * e), np.ones_like(XX)], -1))
LAND = P.ShaderMaterial("look.slang", "Land", eye=eye0, sun=tuple(SUN), dark="#2f5a26", bright="#7fa53a", dry="#d9b45a", haze="#8fb0cc", gold="#ffbe86", water="#ffd9a0", far=330., power=.62)
land_p, land_n = np.stack([XX, YY, ZZ], -1).reshape(-1, 3), nn.reshape(-1, 3)
land = P.Mesh(land_p, facing_out(land_p, sheet(len(yy), len(xx), closed=False), land_n), normals=land_n, material=LAND, double_sided=True)
SKY = P.ShaderMaterial("look.slang", "Sky", sun=tuple(SUN), high="#2f6fae", middle="#7fb6d6", low="#ffc79a", gold="#ffa552", rose="#ff9f8e", power=.62, drift=.012 * now)
dome_p, dome_f, dome_n = cap(860., 100 * D, 96, 48)
dome_p, dome_n = dome_p[:, [1, 0, 2]], -dome_n[:, [1, 0, 2]]  # round +y, seen from inside
sky = P.Mesh(dome_p, facing_out(dome_p, dome_f, dome_n), normals=dome_n, material=SKY, double_sided=True, casts_shadows=False)


def near_him(x, y):
    return np.hypot(x - .3, y + .1)


# grass, by the tuft
def tuft(seed, blades=8):
    r = np.random.default_rng(seed)
    ps, fs, ns, cs, n0 = [], [], [], [], 0
    low, mid, high = rgb("#25401a"), rgb("#4f7d28"), rgb("#a9c552")
    for _ in range(blades):
        a, lean, tall_, w = r.uniform(0, 6.28), r.uniform(.12, .55), r.uniform(.6, 1.05), r.uniform(.013, .021)
        out, side = np.array([math.cos(a), math.sin(a), 0]), np.array([-math.sin(a), math.cos(a), 0])
        at = r.uniform(-.09, .09, 3) * (1, 1, 0)
        for u in (0, .36, .70, 1):
            c = at + out * lean * u ** 1.8 * tall_ + np.array([0, 0, u * tall_ * (1 - .22 * lean * u)])
            ww = w * (1 - u ** 1.6) + .0008
            ps += [c - side * ww, c + side * ww]
            ns += [unit(out * -.6 + np.array([0, 0, .8]) - side * .35), unit(out * -.6 + np.array([0, 0, .8]) + side * .35)]
            col = low + (mid - low) * min(u * 2, 1) + (high - mid) * max(u * 2 - 1, 0)
            cs += [col, col]
        fs += [(n0 + q[0], n0 + q[1], n0 + q[2]) for k in range(3) for q in ((2 * k, 2 * k + 1, 2 * k + 3), (2 * k, 2 * k + 3, 2 * k + 2))]
        n0 += 8
    return (np.array(ps), np.array(fs), np.array(ns)), np.array(cs)


TUFTS = 17000
gx = rng.uniform(-11, 12, TUFTS * 2)
gy = -9.5 + 21 * rng.uniform(0, 1, TUFTS * 2) ** .95
gx, gy = gx[:TUFTS], gy[:TUFTS]
near_ = TUFTS // 3  # a third of it where the camera looks first
a_, q_ = rng.uniform(0, 6.28, near_), 4.4 * np.sqrt(rng.uniform(0, 1, near_))
gx[:near_], gy[:near_] = .4 + q_ * np.cos(a_), -.6 + q_ * np.sin(a_)
g_r = near_him(gx, gy)
g_long = rng.uniform(.30, .55, TUFTS) * (.42 + .58 * ease(1.1, 3.4, g_r))
burst_at = FORWARD * 1.70
bx, by = gx - burst_at[0], gy - burst_at[1]
b_r = np.hypot(bx, by)
yaw = rng.uniform(0, 6.28, TUFTS)
gust = told(wind)
since = now - SNEEZE


def swayed(row):
    ripple = gust * (.13 + .11 * X.sin(2.6 * now - .55 * row.x + .25 * row.y) + .05 * X.sin(6.1 * now - 1.7 * row.x + row.late))
    ring = X.where(since > 0, .85 * X.exp(-((row.far - 8.5 * since) / .9) ** 2) * X.exp(-row.far * .16), 0.)
    tx, ty = ripple + ring * row.ux, .25 * ripple + ring * row.uy
    a_, b_ = -ty / 2, tx / 2
    long = X.sqrt(1 + a_ * a_ + b_ * b_)
    return ((row.c * a_ + b_ * row.s) / long, (row.c * b_ - a_ * row.s) / long, row.s / long, row.c / long)


grass_rows = P.Rows(place=np.c_[gx, gy, height(gx, gy) - .015], size=np.c_[np.full(TUFTS, .75) * (.7 + g_long), np.full(TUFTS, .75) * (.7 + g_long), g_long], x=gx, y=gy, late=rng.uniform(0, 6.28, TUFTS), far=b_r,
                    ux=bx / b_r, uy=by / b_r, s=np.sin(yaw / 2), c=np.cos(yaw / 2), turn=swayed, which=rng.integers(0, 3, TUFTS))
grass = P.Copies([mesh(s_, colors=c_, rough=.85, glow=(.010, .018, .002)) for s_, c_ in (tuft(20 + k) for k in range(3))], grass_rows)


# ------------------------------------------------------------------ one seed of the clock: its fruit, its thread, its parachute
def seed_shape(threads, radius, thread=.0025, rise_=.10, beak=.33):
    parts = []
    for k in range(threads):
        a_ = 2 * math.pi * (k + .5 * (k % 2)) / threads
        lift = rise_ * (1.0 if k % 2 else .55)
        out = np.array([math.cos(a_), math.sin(a_), 0])
        pts = [np.array([0, 0, beak]) + out * radius * u + np.array([0, 0, lift * u ** .7]) for u in (0, .35, .7, 1)]
        parts.append(pipe(pts, thread * np.array([1.1, 1, .8, .35]), 3))
    parts.append(pipe([(0, 0, .02), (0, 0, beak * .5), (0, 0, beak)], thread * .9, 4))
    return merged(*parts)


FRUIT = pipe([(0, 0, -.045), (0, 0, -.03), (0, 0, 0), (0, 0, .03), (0, 0, .045)], [.001, .006, .0075, .0045, .0015], 6)
SILK = dict(color="#fffaf0", rough=.5, glow=(.27, .215, .15), shadow=False)
CLOCKS = 190
STEM = burst_at + np.array([.10, .02, 0])
stem_bend = np.stack([keys((0, 0), (.6, .02), (1.5, 0), (1.8, -.05), (1.98, -.03), (2.4, -.12), (2.55, -.13), (2.66, .55), (2.86, -.16), (3.06, .16), (3.3, -.05), (3.6, .02), (5, .04), (5.6, .2), (8, .16)) + .012 * wave_noise(9, .7), .010 * wave_noise(10, .6)], 1)
STEM_H = 1.40
sb = table(stem_bend)
bend_world = stem_bend[:, :1] * FORWARD + stem_bend[:, 1:] * LEFT
stem = P.ParametricSurface(lambda u, v: (STEM[0] + u * u * (sb[0] * float(FORWARD[0]) + sb[1] * float(LEFT[0])) + (.027 - .009 * u) * X.cos(2 * math.pi * v),
                                         STEM[1] + u * u * (sb[0] * float(FORWARD[1]) + sb[1] * float(LEFT[1])) + (.027 - .009 * u) * X.sin(2 * math.pi * v),
                                         u * STEM_H), resolution=(24, 14), color="#9db455", roughness=.5)
clock_at = STEM + np.array([0, 0, STEM_H]) + bend_world
clock_turn = steady(qto(np.stack([bend_world[:, 0] * 1.2, bend_world[:, 1] * 1.2, np.ones(len(T))], 1)))
knob = held(ball((0, 0, 0), .058, "#b7a26a", .8, 20), place=clock_at)
leaves = []
for k, (a_, long) in enumerate(((2.6, .62), (4.1, .55), (.3, .60), (5.3, .5), (1.4, .5))):
    u = np.linspace(0, 1, 26)
    w = .075 * np.sin(math.pi * u ** .8) * (1 + .45 * np.abs(np.sin(u * 17))) + .004
    out, side = np.array([math.cos(a_), math.sin(a_), 0]), np.array([-math.sin(a_), math.cos(a_), 0])
    mid = STEM + np.outer(long * u, out) + np.outer(.30 * np.sin(math.pi * u * .8), (0, 0, 1)) + np.array([0, 0, .02])
    p = np.stack([mid - side * w[:, None] + (0, 0, .03), mid, mid + side * w[:, None] + (0, 0, .03)], 1).reshape(-1, 3)
    leaves.append(P.Mesh(p, sheet(26, 3, closed=False), normals="smooth", crease=80 * D, double_sided=True, color="#5c8a2e", roughness=.6))

# ------------------------------------------------------------------ the ways of the seeds, worked out moment by moment
k = np.arange(CLOCKS) + .5
z_, a_ = 1 - 2 * k / CLOCKS * .97, math.pi * (1 + 5 ** .5) * k
seed_dir = np.stack([np.sqrt(1 - z_ * z_) * np.cos(a_), np.sqrt(1 - z_ * z_) * np.sin(a_), z_], -1)
MOMENTS = T[::2]
half = slice(None, None, 2)
TOUCH = int(np.argmax(seed_dir @ unit(-FORWARD * .8 + np.array([0, 0, .6]))))  # the one that goes first


def eddy(p, t, s=0.):
    """A slow swirl of the air."""
    x_, y_, h_ = p[..., 0], p[..., 1], p[..., 2]
    return np.stack([np.sin(1.7 * y_ + 1.1 * t + s) + .6 * np.cos(2.3 * h_ - .7 * t), np.sin(1.9 * h_ + .9 * t + 2 * s) * .8 + .5 * np.cos(1.5 * x_ + t),
                     .8 * np.sin(1.6 * x_ - .8 * t + s) + .4 * np.sin(2.9 * y_ + 1.3 * t)], -1)


def stuck():
    """The locks of fur that get a seed: spread over his coat, their tips and the way each points."""
    r = np.random.default_rng(31)
    out = []
    for pts, nor, lay, long, on_head, want in ((bp, bn, BODY_LAY, body_long, False, 560), (hp, hn, HEAD_LAY, head_long, True, 360)):
        order, picked = r.permutation(len(pts)), []
        gap = .092 if not on_head else .084
        for i in order:
            clear = not on_head or pts[i][2] < .50 or pts[i][0] < -.10  # none that would stand through his ears
            if clear and long[i] > .095 and all(np.linalg.norm(pts[i] - pts[j]) > gap * .72 for j in picked):
                picked.append(i)
            if len(picked) == want:
                break
        flat = unit(nor[picked] + .95 * np.asarray(lay, float))
        out.append((pts[picked], nor[picked], flat, long[picked], on_head))
    return out


def landing():
    """For every seed that stays on him: where it would sit at each moment, and which way it points."""
    places, ways = [], []
    up = puffed[half][:, None, None]
    for pts, nor, flat, long, on_head in stuck():
        way = unit(flat[None] * (1 - up) + unit(nor)[None] * up)
        root_w, q = in_world(pts, on_head)
        w = qrot(np.broadcast_to(q[half], way.shape[:2] + (4,)), way)
        places.append(root_w[half] + w * (long * .93)[None, :, None])
        ways.append(w)
    return np.concatenate(places, 1), np.concatenate(ways, 1)


def flights():
    r = np.random.default_rng(5)
    dt = MOMENTS[1] - MOMENTS[0]
    goal, goal_way = landing()
    stay = goal.shape[1]
    total = CLOCKS + stay
    origin = np.concatenate([np.arange(CLOCKS), r.integers(0, CLOCKS, stay)])
    p, w = np.zeros((len(MOMENTS), total, 3)), np.zeros((len(MOMENTS), total, 3))
    there = np.ones((len(MOMENTS), total), bool)
    at, q = clock_at[half], clock_turn[half]
    hold_way = qrot(q[:, None], seed_dir[origin][None])
    hold = at[:, None] + hold_way * .062
    leave = SNEEZE + .012 + .05 * r.uniform(0, 1, total) + .035 * (seed_dir[origin] @ FORWARD + 1)
    leave[TOUCH] = .50
    there[:, CLOCKS:] = MOMENTS[:, None] > leave[None, CLOCKS:]
    # what flies away: a push, the drag of the air, the swirl, the wind
    v = np.zeros((total, 3))
    gone = np.zeros(total, bool)
    x_ = hold[0].copy()
    push = (FORWARD * r.uniform(2.5, 11, total)[:, None] + seed_dir[origin] * r.uniform(1.2, 4.5, total)[:, None] + np.array([0, 0, 1.0]) * r.uniform(-.2, 2.2, total)[:, None]
            + r.normal(0, .8, (total, 3)))
    gale = wind[half]
    for i, t in enumerate(MOMENTS):
        new = (t >= leave) & ~gone
        v[new], gone = push[new], gone | new
        x_ = np.where(gone[:, None], x_, hold[i])
        air = eddy(x_, t) * .32 + np.array([.55, .18, .16]) * gale[i] + np.array([0, 0, .22]) * float(t > 3)
        v = np.where(gone[:, None], v + (air - v) * min(1, 3.1 * dt), v)
        x_ = x_ + v * dt * gone[:, None]
        x_[:, 2] = np.maximum(x_[:, 2], .12)
        p[i] = x_
        lean = unit(np.array([0, 0, 1.]) + .55 * (air - v) * -.35 + .35 * eddy(x_ * .6, t * 1.3, 1.))
        mix = np.clip((t - leave) / .35, 0, 1)[:, None]
        w[i] = np.where(gone[:, None], unit(hold_way[i] * (1 - mix) + lean * mix), hold_way[i])
    # the one on his nose
    tip, _ = in_world([NOSE_AT + np.array([.030, 0, .040])], True)
    tip = tip[half][:, 0]
    i0, i1 = np.searchsorted(MOMENTS, (.50, 1.14))
    start = hold[i0, TOUCH]
    for i in range(i0, len(MOMENTS)):
        t = MOMENTS[i]
        s = ease(.50, 1.14, t)
        if t < SNEEZE:
            p[i, TOUCH] = start * (1 - s) + tip[i] * s + np.array([0, 0, .34]) * math.sin(math.pi * min(s, 1)) ** 1 + LEFT * .10 * math.sin(2 * math.pi * s) * (1 - s)
            w[i, TOUCH] = unit(hold_way[i, TOUCH] * (1 - s) + np.array([.0, 0, 1]) * s + (.10 * math.sin(6 * t) * (1 - .5 * s)) * LEFT - .12 * s * FORWARD)
        else:
            rel = t - SNEEZE
            p[i, TOUCH] = tip[np.searchsorted(MOMENTS, SNEEZE)] + (FORWARD * 6 + np.array([0, 0, 3.2])) * (1 - math.exp(-3 * rel)) / 3 + np.array([.4, .1, .25]) * rel
            w[i, TOUCH] = unit(np.array([.3 * math.sin(3 * rel), .3 * math.cos(2 * rel), 1]))
    # what comes back round him and stays: from its free way over to its lock of fur, on a turn about him
    centre = root[half][:, None] + np.array([0, 0, .85])
    land_at = r.uniform(3.05, 4.05, stay) + .25 * (r.uniform(0, 1, stay) > .8)
    j = np.arange(CLOCKS, total)
    turns = r.uniform(.5, 1.15, stay) * 2 * math.pi
    for i, t in enumerate(MOMENTS):
        s = ease(0, 1, (t - leave[j] - .10) / (land_at - leave[j] - .10))
        free, aim_ = p[i, j] - centre[i], goal[i] - centre[i]
        c = free * (1 - s)[:, None] + aim_ * s[:, None]
        a_ = -(1 - s) * turns * ease(0, .35, s)
        ca, sa = np.cos(a_), np.sin(a_)
        c = np.stack([c[:, 0] * ca - c[:, 1] * sa, c[:, 0] * sa + c[:, 1] * ca, c[:, 2]], -1)
        bulge = 1 + .75 * np.sin(math.pi * s) ** 2 * (1 - s)
        flat_ = np.hypot(c[:, 0], c[:, 1])
        out = np.maximum(flat_ * bulge, (1.12 * np.sin(math.pi * np.clip(s, 0, 1)) ** .5) * (s < .92)) / np.maximum(flat_, 1e-6)
        soft_ = np.clip((1 - s) / .25, 0, 1)
        out = 1 + (out - 1) * soft_
        c[:, :2] *= out[:, None]
        c[:, 2] += .30 * np.sin(math.pi * s) * np.sin(turns * 3)
        p[i, j] = centre[i] + c
        quiver = .10 * np.stack([np.sin(9 * t + turns * 5), np.cos(8 * t + turns * 7), 0 * turns], -1) * (.35 + gale[i])
        near = ease(.55, 1, s)[:, None]
        w[i, j] = unit(w[i, j] * (1 - near) + (goal_way[i] + quiver) * near)
    p[:, :, 2] = np.maximum(p[:, :, 2], .05)
    return p, w, there


seed_p, seed_w, seed_there = flights()
twist = qaxis((0, 0, 1), rng.uniform(0, 6.28, seed_p.shape[1]))
seed_q = steady(qmul(qto(seed_w), twist[None]))
seed_size = np.where(np.arange(seed_p.shape[1]) < CLOCKS, 1.0, .92) * rng.uniform(.92, 1.08, seed_p.shape[1])
own = slice(0, CLOCKS)
his = slice(CLOCKS, None)
flying = P.Rows.from_samples(FPS, dict(place=seed_p[:, own], turn=seed_q[:, own]), there=seed_there[:, own], size=seed_size[own])
staying = P.Rows.from_samples(FPS, dict(place=seed_p[:, his], turn=seed_q[:, his]), there=seed_there[:, his], size=seed_size[his])
seeds = P.Copies(mesh(seed_shape(26, .125), **SILK), flying)
coat_of_seeds = P.Copies(mesh(seed_shape(18, .128, .0027, .085, .20), **SILK), staying)
fruits = P.Copies(mesh(FRUIT, "#7d5733", rough=.6, shadow=False), flying)

# ------------------------------------------------------------------ the other clocks on the hill, which go off as the sneeze reaches them
r = np.random.default_rng(8)
OTHERS = 90
ox, oy = np.empty(0), np.empty(0)
while len(ox) < OTHERS:
    x_, y_ = r.uniform(-10, 11), r.uniform(-1.5, 12)
    if near_him(x_, y_) > 2.4 and (y_ > .9 or abs(x_) > 3.4):
        ox, oy = np.append(ox, x_), np.append(oy, y_)
oh = r.uniform(.55, .95, OTHERS)
os_ = r.uniform(.34, .46, OTHERS)
oz = height(ox, oy)
reach_at = SNEEZE + .05 + np.hypot(ox - burst_at[0], oy - burst_at[1]) / 8.5
stalk = pipe([(0, 0, 0), (.01, 0, .5), (0, 0, 1)], [.011, .009, .007], 6)
stalks = P.Copies(mesh(stalk, "#93a94e", rough=.6), P.Rows(place=np.c_[ox, oy, oz], size=np.c_[np.ones(OTHERS), np.ones(OTHERS), oh]))
small = []
for q_ in range(54):
    zz, aa = 1 - 2 * (q_ + .5) / 54, math.pi * (1 + 5 ** .5) * q_
    d_ = np.array([math.sqrt(1 - zz * zz) * math.cos(aa), math.sqrt(1 - zz * zz) * math.sin(aa), zz])
    s_ = seed_shape(8, .12, .0036)
    qq = qto(d_[None])[0]
    small.append((qrot(np.broadcast_to(qq, (len(s_[0]), 4)), s_[0]) + d_ * .05, s_[1], qrot(np.broadcast_to(qq, (len(s_[2]), 4)), s_[2])))
whole = P.Copies(mesh(merged(*small), **SILK), P.Rows(place=np.c_[ox, oy, oz + oh], size=os_, go=reach_at, shown=lambda row: now < row.go))

LOOSE = 1500
src = r.integers(0, OTHERS, LOOSE)
ld = unit(r.normal(0, 1, (LOOSE, 3)))
lp = np.c_[ox, oy, oz + oh][src] + ld * .12
lo_v = np.c_[r.uniform(.25, .95, LOOSE), r.uniform(-.25, .35, LOOSE), r.uniform(.22, .85, LOOSE)]


def drifted(row):
    s = X.maximum(now - row.go, 0)
    kick = 1 - X.exp(-3 * s)
    return tuple(row.start[k_] + row.dir[k_] * .55 * kick + row.v[k_] * s * (.8 if k_ < 2 else 1) + row.sway * (X.sin(1.3 * s + row.ph + 2.1 * k_) - X.sin(row.ph + 2.1 * k_)) for k_ in range(3))


def leaning(row):
    h = .5 * row.tilt + .22 * X.sin(1.1 * now + row.ph)
    return (X.cos(row.ax) * X.sin(h), X.sin(row.ax) * X.sin(h), 0., X.cos(h))


loose_rows = P.Rows(start=lp, dir=ld, v=lo_v, go=reach_at[src] + r.uniform(0, .12, LOOSE), sway=r.uniform(.05, .22, LOOSE), ph=r.uniform(0, 6.28, LOOSE), size=r.uniform(.55, .85, LOOSE),
                    place=drifted, tilt=r.normal(0, .62, LOOSE), ax=r.uniform(0, 6.28, LOOSE), turn=leaning, shown=lambda row: now > row.go)
loose = P.Copies(mesh(seed_shape(10, .12, .0034), **SILK), loose_rows)

# flowers among the grass
FLOWERS = 420
fx, fy = r.uniform(-10, 11, FLOWERS), r.uniform(-7, 12, FLOWERS)
ok = near_him(fx, fy) > 1.7
fx, fy = fx[ok], fy[ok]
petals = []
for q_ in range(9):
    a_ = 2 * math.pi * q_ / 9
    petals.append(tuple(np.asarray(v_) for v_ in ((lambda c_: (c_[0] * (.055, .024, .008) + (.062, 0, .008), c_[1], unit(c_[2] / np.array((.055, .024, .008)))))(cap(1, math.pi - 1e-3, 8, 6)))))
    p_, f_, n_ = petals[-1]
    rot = np.array([[math.cos(a_), -math.sin(a_), 0], [math.sin(a_), math.cos(a_), 0], [0, 0, 1]])
    petals[-1] = (p_ @ rot.T, f_, n_ @ rot.T)
flower_h = r.uniform(.20, .42, len(fx))
tints = np.array([rgb("#fff3df"), rgb("#f2705a"), rgb("#7f8fe0")])[r.choice(3, len(fx), p=(.5, .28, .22))]
f_turn = qmul(qaxis((0, 0, 1), r.uniform(0, 6.28, len(fx))), qaxis((1, 0, 0), r.uniform(.2, .9, len(fx))))
fz = height(fx, fy)
PET = merged(*petals)
PET = (PET[0], facing_out(*PET), PET[2])
blooms = P.Copies(lambda row: P.Mesh(PET[0], PET[1], normals=PET[2], color=row.tint, roughness=.6, double_sided=True), P.Rows(place=np.c_[fx, fy, fz + flower_h], turn=f_turn, size=r.uniform(.8, 1.3, len(fx)), tint=tints))
hearts = P.Copies(ball((0, 0, .012), (.026, .026, .016), "#f2b632", .7, 10), P.Rows(place=np.c_[fx, fy, fz + flower_h], turn=f_turn, size=r.uniform(.8, 1.3, len(fx))))
f_stalks = P.Copies(mesh(stalk, "#5f8a35", rough=.6), P.Rows(place=np.c_[fx, fy, fz], size=np.c_[np.full(len(fx), .6), np.full(len(fx), .6), flower_h]))


# trees of the valley, each lost a little in the haze
def crown(seed):
    q_ = np.random.default_rng(seed)
    blobs = [((0, 0, .62), (.36, .36, .38))] + [((.24 * math.cos(b_), .24 * math.sin(b_), q_.uniform(.42, .72)), q_.uniform(.20, .28) * np.ones(3)) for b_ in np.linspace(0, 5.2, 6)]
    parts = []
    for c_, r_ in blobs:
        p_, f_, d_ = cap(1, math.pi - 1e-3, 10, 6)
        bump = 1 + .10 * np.sin(5 * d_[:, :1] * 3 + seed) * np.sin(4 * d_[:, 1:2] * 3) * np.sin(4 * d_[:, 2:] * 3 + 1)
        parts.append((np.array(c_) + p_ * bump * r_, f_, d_))
    parts.append(pipe([(0, 0, 0), (0, 0, .4)], [.045, .03], 6))
    return merged(*parts)


TREES = 2600
tx = r.normal(0, 1, TREES * 4) * 95 + 20
ty = 62 + 330 * r.uniform(0, 1, TREES * 4) ** 1.7
clump = np.sin(tx * .06 + 1) * np.cos(ty * .05 + 2) + .5 * np.sin(tx * .16) * np.sin(ty * .13 + 1) + r.normal(0, .25, len(tx))
stream = 18 * np.sin(.028 * ty) + 9 * np.sin(.061 * ty + 1) + 14
ok = (clump > .35) & (np.abs(tx - stream) > 7)
tx, ty = tx[ok][:TREES], ty[ok][:TREES]
tz = height(tx, ty)
far_ = np.sqrt(tx ** 2 + (ty + 5) ** 2 + tz ** 2)
t_fog = (1 - np.exp(-np.maximum(far_ - 14, 0) / 330))[:, None]
lin = lambda c_: np.where(np.asarray(c_) > .04045, ((np.asarray(c_) + .055) / 1.055) ** 2.4, np.asarray(c_) / 12.92)  # noqa: E731
toward = np.clip(np.stack([tx, ty + 5, tz], 1) / far_[:, None] @ SUN, 0, 1)[:, None] ** 5
t_air = (lin(rgb("#8fb0cc")) * (1 - .6 * toward) + lin(rgb("#ffbe86")) * .6 * toward) * t_fog * .62
t_tint = np.array([rgb("#3f6b2c"), rgb("#6f9236"), rgb("#c0803a")])[r.choice(3, len(tx), p=(.5, .35, .15))] * (1 - t_fog)


def tree_of(shape):
    shape = (shape[0], facing_out(*shape), shape[2])

    def make(row):
        m = P.Mesh(shape[0], shape[1], normals=shape[2], color=row.tint, roughness=.9, double_sided=True, casts_shadows=False)
        m.node.emission = tuple(row.air[k_] for k_ in range(3))
        return m
    return make


tree_rows = P.Rows(place=np.c_[tx, ty, tz - .1], size=r.uniform(2.4, 4.6, len(tx)), turn=r.uniform(0, 6.28, len(tx)), tint=t_tint, air=t_air)
trees = P.Copies(tree_of(crown(3)), tree_rows)

# motes in the light
MOTES = 110
m0 = np.c_[r.uniform(-5, 6, MOTES), r.uniform(-3.4, 5, MOTES), r.uniform(.2, 3.4, MOTES)]
motes = P.Copies(ball((0, 0, 0), .0036, "#ffdf9c", .5, 6, glow=(1.1, .72, .28), shadow=False),
                 P.Rows(start=m0, ph=r.uniform(0, 6.28, MOTES), size=r.uniform(.5, 1.5, MOTES),
                        place=lambda row: (row.start[0] + .16 * now + .18 * X.sin(.7 * now + row.ph), row.start[1] + .12 * X.cos(.6 * now + 2 * row.ph), row.start[2] + .10 * X.sin(.9 * now + 3 * row.ph) + .04 * now)))

# ------------------------------------------------------------------ light
sun = Light(kind="directional", casts_shadows=True, color="#ffb566", angular_size=.02)
sun.translation = tuple(SUN * 50)
sun.aim((0, 0, 0), illuminance=16)
dome = Light(kind="sky", color="#9fc0e6", horizon="#ffd2a0", ground="#8d8058", casts_shadows=False)
dome.illuminance = 1.05
soft_box = Light(kind="rectangle", size=(5, 4), color="#ffe2c4", casts_shadows=False)
soft_box.translation = (4.2, -7.5, 4.0)
soft_box.aim((0, 0, 1.0), illuminance=1.15)

# ------------------------------------------------------------------ the camera
shake = np.exp(-np.maximum(T - SNEEZE, 0) / .22) * (T > SNEEZE)
look = np.stack([keys((0, .66), (1.5, .60), (2.5, .50), (2.75, .72), (3.2, .22), (4.8, .10), (5.6, .30), (6.5, .95), (8, 2.1)),
                 keys((0, -.45), (5, -.3), (8, .6)),
                 keys((0, 1.00), (1.5, 1.04), (2.5, 1.10), (2.75, .98), (3.2, 1.00), (4.8, 1.02), (5.6, 1.55), (6.5, 2.55), (8, 4.05))], 1)
look = look + shake[:, None] * .05 * np.stack([wave_noise(21, 9), wave_noise(22, 9), wave_noise(23, 9)], 1)
far = keys((0, 5.5), (1.5, 5.0), (2.52, 4.45), (2.78, 5.5), (3.3, 5.1), (4.85, 4.75), (5.6, 6.0), (6.6, 9.0), (8, 12.4))
far = far + keys((0, .75), (2.5, .95), (2.80, 1.75), (3.2, .95), (4.85, .75), (5.6, .5), (6.6, -.6), (8, -1.6))  # room for his ears
look[:, 2] += keys((0, .24), (2.55, .24), (2.82, .40), (3.2, .26), (4.85, .26), (6, .16), (8, .16))
azimuth = keys((0, -92), (2.5, -90), (5, -95), (8, -112))
elevation = keys((0, 2.5), (2.5, 1.5), (4.8, 3), (6.2, 3), (8, 2.2))

az_, el_ = azimuth * D, elevation * D
to_eye = np.stack([np.cos(el_) * np.cos(az_), np.cos(el_) * np.sin(az_), np.sin(el_)], 1)
across = unit(np.cross(-to_eye, (0, 0, 1.)))
upward = np.cross(across, -to_eye)
deep = -(to_eye @ SUN) * math.tan(15 * D)
sun_x, sun_y = 4 * (across @ SUN) / deep, 4 * (upward @ SUN) / deep  # in the frame's units

scene = P.Scene(fps=FPS, background="#f3cf9f", fill_light=0)
camera = scene.camera
camera.set(fov=30 * P.DEGREES)
camera.look_at = table(look)
camera.distance = table(far)
camera.azimuth = table(azimuth * D)
camera.elevation = table(elevation * D)
camera.add_effects(P.ShaderEffect("look.slang", "Bloom", radius=1.1, amount=.46, values={"from": .72}),
                   P.ShaderEffect("look.slang", "Rays", amount=.30, sun_x=told(sun_x), sun_y=told(sun_y)),
                   P.ShaderEffect("look.slang", "Grade", corners=.26, shade="#565c8c", warmth=.55, punch=.55))

everything = [*TOLD, sky, land, trees, grass, f_stalks, blooms, hearts, stalks, whole, loose, stem, *leaves, knob, seeds, coat_of_seeds, fruits, motes, bunny, sun, dome, soft_box]
scene.add(*(m if isinstance(m, P.Mobject) else P.Mobject(m) for m in everything))
scene.wait(LENGTH)

if __name__ == "__main__":
    P.run(scene)
