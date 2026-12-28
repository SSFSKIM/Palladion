"""Plants, grown. One rule for all of them: a plant is axes that bear axes, and the last ones are blades.

An axis has a length, a way that it takes (up, towards its own tip, down by its weight, a little astray) and nodes. At each node stand one, two or
several axes of the next order: at an angle to it, turned about it by so many degrees from node to node (180 puts them in two rows, 137.5 in a
spiral), as long as an outline along the axis says. An axis has a stem, or a blade, or both. What a kind is, is said in numbers: `FERN`,
`BIRCH`, `CORN`, `GRASS` are settings and no code. `age` from 0 to 1 is how far it has grown; `seed` is which one of its kind.

`grow(kind, seed, age)` gives {"stem": sheet, "blade": sheet}, each (points, faces, uvs, own) in metres, its foot at the origin, up +z. After Weber & Penn
(1995) for the numbers of a tree and Prusinkiewicz & Lindenmayer (1990) for how leaves stand.
"""
import math
from dataclasses import dataclass, field, replace
from typing import Callable

import numpy as np

UP = np.array((0., 0., 1.))
R = math.pi / 180


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def across(v, t):
    """What of v stands square on t, one long."""
    return unit(v - (v * t).sum(-1, keepdims=True) * t)


@dataclass
class Order:
    """The axes of one order, as they stand on those of the order before."""
    length: float                                                   # of its parent's length; for the first order, metres
    count: int = 1                                                  # nodes on each parent
    each: int = 1                                                   # axes at a node, spread evenly round it
    at: tuple = (0., 1.)                                            # the part of the parent that bears them
    turn: float = 137.5                                             # degrees from node to node about the parent
    angle: tuple = (50., 50.)                                       # degrees off the parent, at the foot and at the tip of the part that bears
    outline: Callable = lambda s: np.ones_like(s)                   # how long, along that part
    faces: str = "tip"                                              # what the upper side looks to: the parent's "tip", its own upper "side", the "light"
    rise: float = 0.                                                # radians that it turns up (below 0: down) over its length, where it lies level
    curl: float = 0.                                                # radians that it bends towards its upper side
    furled: float = 0.                                              # radians of the coil at its tip
    astray: float = 0.                                              # radians it strays at random
    width: float = .01                                              # the stem's radius, of its length
    tip: float = .1                                                 # of that radius at its tip
    steps: int = 6                                                  # pieces it is drawn in
    sides: int = 5                                                  # of the stem; 0: no stem
    blade: Callable | None = None                                   # half its width along it, of its length
    fold: float = 0.                                                # radians that each half is folded up
    wave: float = 0.                                                # how far its edge waves, of its length
    vary: float = .12                                               # how one differs from the next, in length; angles by a third of that


@dataclass
class Kind:
    orders: tuple
    stands: float = 0.                                              # metres: how high the whole is at full age, for the author to know


def ovate(s, w=.36, tip=.9):
    return w * np.sin(math.pi * np.clip(s, 0, 1) ** .62) ** .9 * (1 - .15 * s)


def strap(s, w=.035):
    return w * np.minimum(1, s / .06 + .45) * (1 - s ** 3)


def blunt(s, w=.24):
    return w * np.minimum(1, .75 + 2 * s) * np.sqrt(np.clip(1 - s ** 4, 0, 1))


def toothed(teeth, w=.13):
    """A leaf cut into teeth: what a fern's feather is from afar."""
    return lambda s: w * (1 - s ** 2.2) * (.55 + .45 * np.abs(((s * teeth) % 1) * 2 - 1))


def heart(s, w=.52):
    """Widest near its tip, where it is all but straight across: a third of a clover's leaf."""
    return w * np.sin(math.pi * np.clip(s, 0, 1) ** 1.7 * .86) ** .8 + .02 * (1 - s)


lance = lambda s: np.clip(s / .16, .35, 1) ** .7 * (1 - np.clip((s - .16) / .84, 0, 1) ** 1.25) * .97 + .03    # a frond: short at its foot, longest low down, then ever shorter

GRASS = Kind((Order(.42, count=1, sides=0, blade=None),                 # nothing but a place for the tuft
              Order(1., count=26, at=(0, .004), turn=137.5, angle=(34, 6), faces="tip", rise=-1.5, astray=.25, sides=0, blade=lambda s: strap(s, .011), fold=.5, steps=7, vary=.35)), .4)
CORN = Kind((Order(2.2, astray=.05, width=.0065, tip=.5, steps=14, sides=8),
             Order(.40, count=13, at=(.06, .97), turn=180, angle=(38, 22), outline=lambda s: .45 + .75 * np.sin(math.pi * np.clip(s * .9 + .1, 0, 1)), faces="tip", rise=-2.4, astray=.12,
                   sides=0, blade=lambda s: strap(s, .052), fold=.35, wave=.012, steps=16, vary=.12)), 2.3)
FERN = Kind((Order(.001, sides=0),                                      # its crown
             Order(820., count=11, at=(0, 1), turn=137.5, angle=(62, 16), faces="tip", rise=-1.55, furled=0., astray=.10, width=.0036, tip=.18, steps=22, sides=6, vary=.16),
             Order(.27, count=27, each=2, at=(.20, .995), turn=0, angle=(78, 48), outline=lance, faces="side", rise=-.28, curl=-.12, width=.006, tip=.2, steps=9, sides=4, vary=.05),
             Order(.155, count=15, each=2, at=(.03, .985), turn=0, angle=(72, 52), outline=lambda s: 1 - .86 * s ** 1.15, faces="side", curl=-.45, sides=0, blade=blunt, fold=-.10, steps=5, vary=.06)), .8)
FERN_FAR = Kind(FERN.orders[:2] + (replace(FERN.orders[2], count=19, sides=0, blade=toothed(9), steps=18),), .8)
BIRCH = Kind((Order(11., astray=.11, width=.0088, tip=.12, steps=22, sides=12),
              Order(.32, count=58, at=(.20, .985), turn=137.5, angle=(62, 28), outline=lambda s: np.sin(math.pi * np.clip(.16 + .84 * s, 0, 1)) ** .7 * .9 + .1, rise=.35, astray=.55, width=.0085, tip=.15, steps=9, sides=5, vary=.22),
              Order(.34, count=22, at=(.14, 1.), turn=137.5, angle=(56, 30), outline=lambda s: 1 - .55 * s, rise=-1.3, astray=.6, width=.005, tip=.3, steps=6, sides=3, vary=.3),
              Order(.066, count=22, at=(.08, 1.), turn=180, angle=(62, 40), outline=lambda s: .75 + .5 * np.sin(math.pi * s), faces="light", rise=-.8, curl=-.15, astray=.8, sides=0, blade=lambda s: np.where(s < .2, .012, ovate((s - .2) / .8, .30)), fold=.16, steps=4, vary=.2)), 11.5)
SAPLING = Kind((replace(BIRCH.orders[0], length=2.4, width=.0045, steps=14, sides=7), replace(BIRCH.orders[1], length=.36, count=17, at=(.18, .98), steps=8, sides=4),
                replace(BIRCH.orders[2], count=8, length=.40), replace(BIRCH.orders[3], length=.22, count=12, steps=8)), 2.5)

SORREL = Kind((Order(.001, sides=0),                                    # a herb of the shade: threefold leaves, each on a stalk of its own
               Order(85., count=17, at=(0, 1), turn=137.5, angle=(74, 8), faces="tip", rise=.5, astray=.35, width=.007, tip=.7, steps=5, sides=3, vary=.25),
               Order(.24, count=1, each=3, at=(1., 1.), turn=0, angle=(86, 86), faces="light", curl=-.35, sides=0, blade=heart, fold=.28, steps=6, vary=.10)), .09)
TWIG = Kind((Order(.55, astray=.55, width=.0055, tip=.35, steps=12, sides=5),    # what the wind broke off, bare: to be laid on the ground
             Order(.42, count=5, at=(.25, .95), turn=170, angle=(50, 35), outline=lambda s: 1 - .5 * s, astray=.5, width=.007, tip=.4, steps=6, sides=4, vary=.35),
             Order(.35, count=4, at=(.3, .95), turn=170, angle=(50, 35), astray=.4, width=.012, tip=.5, steps=4, sides=3, vary=.4)), .55)


@dataclass
class Axes:
    p: np.ndarray                                                   # axes x (steps + 1) x 3: places,
    t: np.ndarray                                                   # the way there,
    n: np.ndarray                                                   # and its upper side
    long: np.ndarray
    wide: np.ndarray                                                # the stem's radius at its foot


def _along(a: Axes, who, s, what):
    x = s * (a.p.shape[1] - 1)
    k = np.minimum(x.astype(int), a.p.shape[1] - 2)
    f = (x - k)[:, None]
    return what[who, k] * (1 - f) + what[who, k + 1] * f


def _grown(o: Order, p, t, n, long, rng, age):
    """Axes from their feet p, first ways t and upper sides n."""
    m, K = len(p), o.steps
    P, T, N = (np.empty((m, K + 1, 3)) for _ in range(3))
    P[:, 0], T[:, 0], N[:, 0] = p, t, n
    drift = rng.normal(0, 1, (m, 3)) * o.astray / max(K, 1) ** .5
    for k in range(K):
        s = (k + .5) / K
        level = np.sqrt(np.clip(1 - t[:, 2:] ** 2, 0, 1))           # it turns by its weight where it lies level, and none where it hangs
        drift = .6 * drift + .8 * rng.normal(0, 1, (m, 3)) * o.astray / K ** .5
        turn = (o.rise / K * level * (.4 + 1.2 * s)) * across(UP + 1e-9, t) + (o.curl / K + o.furled / K * 3 * s * s) * n + drift
        half = unit(t + .5 * turn)
        t = unit(t + turn)
        n = across(n, t)
        P[:, k + 1], T[:, k + 1], N[:, k + 1] = P[:, k] + half * (long / K)[:, None], t, n
    return Axes(P, T, N, long, o.width * long)


def _born(o: Order, a: Axes, rng, age):
    """The axes of the next order on `a`."""
    m, n = len(a.p), max(1, round(o.count * (.35 + .65 * age)))
    i = np.tile(np.repeat(np.arange(n), o.each), m)
    j = np.tile(np.tile(np.arange(o.each), n), m)
    who = np.repeat(np.arange(m), n * o.each)
    s = (i + .5 + (.5 * o.vary * rng.normal(0, 1, len(i)) if n > 1 else 0)) / n
    s = np.clip(s, 0, 1)
    at = o.at[0] + (o.at[1] - o.at[0]) * s
    p, t, nn = _along(a, who, at, a.p), unit(_along(a, who, at, a.t)), _along(a, who, at, a.n)
    nn = across(nn, t)
    side = np.cross(t, nn)
    swing = o.vary / 3
    phi = R * (o.turn * i + 360 / o.each * j) + rng.normal(0, 1, len(i)) * swing * (1 if o.faces != "side" else .3) + (rng.uniform(0, 6.28, m)[who] if o.faces != "side" else 0)
    ang = R * (o.angle[0] + (o.angle[1] - o.angle[0]) * s) * (1 + rng.normal(0, 1, len(i)) * swing)
    out = np.cos(phi)[:, None] * side + np.sin(phi)[:, None] * nn
    way = unit(np.cos(ang)[:, None] * t + np.sin(ang)[:, None] * out)
    up = across({"tip": t, "side": nn, "light": np.broadcast_to(UP, t.shape) + .55 * rng.normal(0, 1, t.shape)}[o.faces], way)
    long = o.length * a.long[who] * o.outline(s) * np.exp(o.vary * rng.normal(0, 1, len(i)))
    keep = long > 1e-5
    return _grown(o, p[keep], way[keep], up[keep], long[keep], rng, age)


def _stems(o: Order, a: Axes):
    m, K, q = len(a.p), a.p.shape[1], o.sides
    s = np.linspace(0, 1, K)
    r = a.wide[:, None] * (1 - (1 - o.tip) * s)[None]
    b = np.cross(a.t, a.n)
    u = np.arange(q + 1) / q                                        # the seam's points twice, for the picture round it
    ring = np.cos(2 * math.pi * u)[None, None, :, None] * b[:, :, None] + np.sin(2 * math.pi * u)[None, None, :, None] * a.n[:, :, None]
    pts = a.p[:, :, None] + r[:, :, None, None] * ring
    uv = np.stack(np.broadcast_arrays(u[None, None, :], (a.long[:, None] * s)[:, :, None]), -1)
    k, j = np.meshgrid(np.arange(K - 1), np.arange(q), indexing="ij")
    c = (k * (q + 1) + j).ravel()
    f = np.concatenate([np.stack([c, c + q + 2, c + 1], 1), np.stack([c, c + q + 1, c + q + 2], 1)])    # their fronts outwards
    return _many(pts.reshape(m, -1, 3), f, uv.reshape(m, -1, 2))


def _blades(o: Order, a: Axes, rng):
    m, K = len(a.p), a.p.shape[1]
    s = np.linspace(0, 1, K)
    w = np.asarray(o.blade(s))[None, :, None] * a.long[:, None, None]
    b = np.cross(a.t, a.n)
    wave = o.wave * a.long[:, None, None] * np.sin(9 * s[None, :, None] + rng.uniform(0, 6.28, (m, 1, 1))) if o.wave else 0
    left, right = (a.p + g * w * math.cos(o.fold) * b + (w * math.sin(o.fold) + g * wave) * a.n for g in (-1, 1))
    pts = np.stack([left, a.p, right], 2)
    uv = np.broadcast_to(np.stack([np.repeat(s[:, None], 3, 1), np.repeat(np.array([[0., .5, 1.]]), K, 0)], -1), (m, K, 3, 2))
    k, j = np.meshgrid(np.arange(K - 1), np.arange(2), indexing="ij")
    c = (k * 3 + j).ravel()
    f = np.concatenate([np.stack([c, c + 1, c + 4], 1), np.stack([c, c + 4, c + 3], 1)])
    return _many(pts.reshape(m, -1, 3), f, uv.reshape(m, -1, 2))


def _many(pts, faces, uv):
    m, v = pts.shape[:2]
    return pts.reshape(-1, 3), (faces[None] + (np.arange(m) * v)[:, None, None]).reshape(-1, 3), uv.reshape(-1, 2), np.repeat(np.arange(m), v)


def grow(kind: Kind, seed=0, age=1.):
    rng = np.random.default_rng(seed)
    size = age ** .8
    o = kind.orders[0]
    turn = rng.uniform(0, 2 * math.pi)
    a = _grown(o, np.zeros((1, 3)), unit(UP[None] + .3 * o.astray * rng.normal(0, 1, (1, 3)) * (1, 1, 0)), np.array([[math.cos(turn), math.sin(turn), 0.]]), np.array([o.length * size]), rng, age)
    out = {"stem": [], "blade": []}
    for k, o in enumerate(kind.orders):
        if k:
            a = _born(o, a, rng, age)
        if o.sides:
            out["stem"].append(_stems(o, a))
        if o.blade is not None:
            out["blade"].append(_blades(o, a, rng))
    joined = {}
    for name, parts in out.items():
        if parts:
            at, ids = np.cumsum([0] + [len(p[0]) for p in parts]), np.cumsum([0] + [p[3].max() + 1 for p in parts])
            joined[name] = (np.concatenate([p[0] for p in parts]), np.concatenate([p[1] + at[i] for i, p in enumerate(parts)]), np.concatenate([p[2] for p in parts]),
                            np.concatenate([p[3] + ids[i] for i, p in enumerate(parts)]))
    return joined


# ---------------------------------------------------------------- what a leaf looks like, painted: along it u, across it v
def blade_picture(base, vein, veins=9, slant=.55, n=512, seed=0, spots=.0, parallel=False, tiles=4):
    """sRGB, `tiles` of them one above the other, no two alike in tone: a midrib, veins that leave it slanting, a finer net, the paler and darker flesh between them."""
    rng = np.random.default_rng(seed)
    base, vein = (np.array([int(c[i:i + 2], 16) for i in (1, 3, 5)]) / 255 for c in (base, vein))
    soft = lambda k, a: np.fft.irfft2(np.fft.rfft2(a) * np.exp(-(np.fft.fftfreq(a.shape[0])[:, None] ** 2 + np.fft.rfftfreq(a.shape[1])[None] ** 2) * k * k * 20), a.shape)
    out = []
    for _ in range(tiles):
        y, x = np.mgrid[0:n // 2, 0:n]
        u, v = (x + .5) / n, np.abs((y + .5) / (n // 2) * 2 - 1)
        line = lambda d, w: np.exp(-(d / w) ** 2)
        if parallel:
            rib = line(v, .04) + .35 * line(((v * veins) % 1) - .5, .16)
        else:
            q = u * veins - slant * v * veins / 4
            rib = line(v, .035 * (1.3 - u)) + .75 * line((q % 1) - .5, .07) * np.clip(1.15 - v, 0, 1) + .22 * line(((q * 5 + 3 * v) % 1) - .5, .22)
        a = rng.normal(0, 1, u.shape)
        flesh = soft(9, a); flesh /= flesh.std()
        tone = 1 + .055 * flesh + rng.normal(0, .07)
        warm = np.array([1 + rng.normal(0, .10), 1, 1 + rng.normal(0, .08)])
        c = base * tone[..., None] * warm
        c = c + (vein - c) * np.clip(rib, 0, 1)[..., None] * .8
        if spots:
            b = soft(5, rng.normal(0, 1, u.shape)); b /= b.std()
            c = c + (np.array((.32, .20, .09)) - c) * np.clip((b - 2.6 + spots) * 3, 0, 1)[..., None]
        out.append(c)
    return np.clip(np.concatenate(out) * 255, 0, 255).astype(np.uint8)


def in_tiles(uv, own, seed=0, tiles=4):
    """The places on such a picture, a tile for each blade."""
    pick = np.random.default_rng(seed).integers(0, tiles, own.max() + 1)[own]
    return np.stack([.004 + .992 * uv[:, 0], (pick + .01 + .98 * uv[:, 1]) / tiles], 1)


if __name__ == "__main__":
    import time
    for name, kind in dict(fern=FERN, fern_far=FERN_FAR, sorrel=SORREL, twig=TWIG, birch=BIRCH, sapling=SAPLING, corn=CORN, grass=GRASS).items():
        t0 = time.time()
        got = grow(kind, 1)
        print(name, f"{time.time() - t0:.2f} s", {k: (len(p), len(f), np.round(p.min(0), 2).tolist(), np.round(p.max(0), 2).tolist()) for k, (p, f, *_) in got.items()})
