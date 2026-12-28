"""What is not a man: the boat, its oars and lantern, the ice, the trees of the far bank."""

import sculpt as S  # first: it says how many threads numpy may take
import numpy as np
from sculpt import hexa, noise

HALF, BEAM = 6.2, 1.22       # half the boat's length, half its width


def gunwale(x):
    """How far out and how high the boat's edge is at `x`."""
    t = np.clip(np.abs(np.asarray(x, float))/HALF, 0, 1)
    return BEAM*(1 - t**3.1)**.8, .92 + .5*t**3.2


def hull(n=241, per=6):
    strakes = 8
    x = HALF*np.sin(np.linspace(-np.pi/2, np.pi/2, n))
    out, top = gunwale(x)
    t = np.linspace(0, 1, strakes*per + 1)
    keel = -.36 + .26*np.clip(np.abs(x)/HALF, 0, 1)**6
    lap = .016*(1 - (t*strakes) % 1)*(t > .001)
    lap[-1] = 0
    g = np.zeros((len(t), n, 3))
    for i, s in enumerate(t):
        y = out*np.sin(s*np.pi/2)**.55
        z = keel + (top - keel)*(1 - np.cos(s*np.pi/2))**.86
        rake = .34*np.sign(x)*np.clip(np.abs(x)/HALF, 0, 1)**9*(s - 1)
        g[i] = np.stack([x + rake, y + lap[i]*np.minimum(1, out*4), z], 1)
    left_v, left_f = S.sheet(g)
    grain = noise(left_v*np.array([.35, 1, 6]), .35, 4)
    c = hexa("#66564a")*(1 + .34*grain)[:, None]*(1 - .5*((np.repeat(t, n)*strakes) % 1 > .84))[:, None]
    wet = np.clip((.34 + .22*noise(left_v, .5, 4) - left_v[:, 2])/.12, 0, 1)[:, None]           # dark where the river has been, and ice on that
    rime = np.clip(1.1*noise(left_v*np.array([1, 1, .45]), .13, 4) + .34 - 3.2*np.abs(left_v[:, 2] - .05), 0, .42)[:, None]
    c = c*(1 - .45*wet)*(1 - rime) + hexa("#b9cbd8")*rime
    parts = []
    for s in (1, -1):
        v = left_v*np.array([1, s, 1])
        parts.append((v, left_f[:, ::s], c))
    inner = g*np.array([.985, 1, 1])
    inner[:, :, 1] = np.maximum(inner[:, :, 1] - .055, 0)
    v, f = S.sheet(inner)
    c = hexa("#5a4a3c")*(1 + .3*noise(v*np.array([.35, 1, 6]), .5, 3))[:, None]
    for s in (1, -1):
        parts.append((v*np.array([1, s, 1]), f[:, ::-s], c))
    # the rail that caps the sides, and the stems
    for s in (1, -1):
        y = np.maximum(out - .025, 0)*s
        rail = np.stack([np.stack([x, y + s*a, top + b], 1) for a, b in ((-.055, -.03), (-.05, .03), (.045, .03), (.055, -.03))], 0)
        v, f = S.sheet(np.concatenate([rail, rail[:1]]))
        if S.outward(v, f) < 0:
            f = f[:, ::-1]
        parts.append((v, f, hexa("#5a4836")))
    for s in (1, -1):
        z = np.linspace(-.14, 1.56, 22)
        px = s*(HALF + .01 - .34*(1 - np.clip(2/np.pi*np.arccos(1 - np.clip((z + .10)/1.52, 0, 1)**(1/.86)), 0, 1)))
        parts.append((*S.tube(np.stack([px, 0*z, z], 1), np.interp(z, [0, 1.4, 1.5, 1.56], [.046, .05, .044, .03]), 10), hexa("#4a3a2c")))
    # ribs, floor, seats, the deck he stands on
    wide = lambda x_, z: float(np.interp(z, *(lambda k: (g[:, k, 2], g[:, k, 1]))(int(np.argmin(np.abs(x - x_))))))
    for x_ in np.arange(-5, 5.1, .62):
        k = int(np.argmin(np.abs(x - x_)))
        for s in (1, -1):
            parts.append((*S.tube(g[4:-1:3, k]*np.array([1, s, 1]) - np.array([0, s*.07, 0]), .026, 6), hexa("#5a4836")))
    inside = lambda xs, z: np.array([wide(x_, z) for x_ in xs]) - .13
    for s in (1, -1):
        # snow that has gathered on the rail
        high_ = np.clip(.012 + .02*noise(np.stack([x*1.0, 0*x + 3*s, 0*x], 1), .55, 3), 0, .05)*np.clip((HALF - np.abs(x))*3, 0, 1)
        a = np.linspace(0, np.pi, 7)
        ridge = np.stack([np.stack([x, y_ + np.maximum(out - .025, 0)*s, top + .028 + z_], 1)
                          for y_, z_ in ((-.052*np.cos(t)*np.clip(high_/.012, 0, 1), high_*np.sin(t)**.7) for t in a)])
        v, f = S.sheet(ridge)
        n_ = S.normals(v, f)
        parts.append((v, f if n_[:, 2].mean() > 0 else f[:, ::-1], hexa("#dce5ee")))
    parts.append(slab(-5.0, 5.0, 2, .10, "#4a3b2c", inside))
    for x_ in SEATS:
        parts.append(slab(x_ - .15, x_ + .15, 2*wide(x_, .6) - .2, .68, "#5e4c38"))
    parts.append(slab(2.95, 5.75, 3, .54, "#5a4936", inside))
    parts.append(slab(4.2, 4.62, 3, .97, "#66543f", inside))
    parts.append(slab(-5.6, -4.2, 3, .54, "#5a4936", inside))
    for x_ in SEATS:                                                          # pins that hold the oars
        for s in (1, -1):
            o, h = gunwale(x_ - PIN)
            for d in (-.05, .05):
                parts.append((*S.tube([(x_ - PIN + d, s*(o - .02), h), (x_ - PIN + d, s*(o - .02), h + .15)], .014, 6), hexa("#4b3a28")))
    v, f, c = S.join(*parts)
    return S.snowed(v, f, c, much=.34, scale=.13, low=.7)


SEATS, PIN = (1.95, .75, -.45, -1.65), .58      # the benches, and how far astern of each its oars turn


def slab(x0, x1, width, z, colour, inside=None, thick=.045):
    k = 24
    xs = np.linspace(x0, x1, k)
    half = np.full(k, width/2)
    if inside:
        half = np.clip(inside(xs, z - thick), .02, width/2)
    ring = np.stack([np.stack([xs, a*half, np.full(k, z + b)], 1) for a, b in ((1, 0), (.5, 0), (0, 0), (-.5, 0), (-1, 0), (-1, -thick), (1, -thick), (1, 0))], 1)
    v, f = S.sheet(ring)
    if S.outward(v, f) < 0:
        f = f[:, ::-1]
    ends = []
    for i in (0, (k - 1)*8):
        ends += [[i, i + 5, i + 6], [i, i + 4, i + 5]]
    f = np.concatenate([f, ends, np.array(ends)[:, ::-1]])
    return v, f, hexa(colour)*(1 + .25*noise(v*np.array([.4, 3, 1]), .3, 2))[:, None]


INBOARD, OUTBOARD = .98, 3.1


def oar():
    """Along +y from its pin at the origin: the grip lies behind, the blade ahead."""
    y = np.array([-INBOARD, -INBOARD + .02, -INBOARD + .28, -INBOARD + .32, 0, 1.4, OUTBOARD - .95])
    loom = S.tube(np.stack([0*y, y, 0*y], 1), [.017, .019, .019, .034, .036, .031, .026], 9)
    s = np.linspace(0, 1, 14)
    half = .026 + .062*np.clip(s*3, 0, 1)**1.3*(1 - .15*s)
    half[-1] *= .75
    thick = .022*(1 - s) + .007
    a = np.arange(10)*2*np.pi/10
    ring = np.stack([np.stack([h*np.cos(a), np.full(10, OUTBOARD - 1 + e*1.0), t*np.sin(a)], 1) for h, t, e in zip(half, thick, s)])
    v, f = S.sheet(ring, closed=True)
    v = np.concatenate([v, [[0, OUTBOARD, 0]]])
    f = np.concatenate([f, np.stack([np.full(10, len(v) - 1), 130 + (np.arange(10) + 1) % 10, 130 + np.arange(10)], 1)])
    if S.outward(v, f) < 0:
        f = f[:, ::-1]
    return S.join((*loom, hexa("#6a5238")), (v, f, hexa("#5b4630")))


def floe(seed, r=1.0):
    """A plate of ice of about the radius 1: a rim of slush pushed up round it, old snow on it."""
    g = np.random.default_rng(seed)
    k = 108
    a = np.arange(k)*2*np.pi/k
    if seed % 4 == 0:                                                        # round, as grinding leaves them
        out = 1 + sum(g.normal(0, .05/m**.7)*np.cos(m*a + g.uniform(0, 7)) for m in range(2, 12))
    else:                                                                    # or broken off, with corners
        m = g.integers(5, 8)
        w = np.sort(g.uniform(0, 2*np.pi, m) + np.linspace(0, .01, m))
        w = np.linspace(0, 2*np.pi, m, endpoint=False) + g.uniform(-.45, .45, m)
        far = g.uniform(.74, 1.0, m)
        d = np.array([[np.cos(t - u)/v for u, v in zip(w, far)] for t in a])
        out = np.minimum(1/np.maximum(d.max(1), .5), 1.35)
        out = np.convolve(np.r_[out[-1:], out, out[:1]], [.2, .6, .2], "same")[1:-1]
        out *= 1 + sum(g.normal(0, .014/m_**.5)*np.cos(m_*a + g.uniform(0, 7)) for m_ in range(3, 16))
    rows = []
    rise = lambda s: .078 + .035*np.exp(-((s - .93)/.05)**2) + .02*np.exp(-(s/.6)**2)
    shape = [(s, rise(s)) for s in (.0, .05, .1, .16, .22, .28, .34, .4, .46, .52, .58, .64, .7, .75, .8, .84, .87, .9, .93, .96, .98, .992)] + [(1.0, .03), (1.005, .0), (.99, -.06), (.95, -.16), (.6, -.2), (0, -.2)]
    for s, z in shape:
        p = np.stack([s*out*np.cos(a), s*out*np.sin(a), np.full(k, z)], 1)
        if z > .02:
            p[:, 2] += .026*noise(p + seed, .22, 4)*(s > 0) + .02*noise(p + seed, .6, 2)
        p[:, 2] *= 1 if s else 1
        rows.append(p)
    rows[0][:] = rows[0].mean(0)
    v, f = S.sheet(np.array(rows), closed=True)
    n = S.normals(v, f)
    if n[len(a)*3:len(a)*5, 2].mean() < 0:
        f = f[:, ::-1]
        n = -n
    snow = np.clip((v[:, 2] - .03)/.03, 0, 1)*np.clip(n[:, 2]*1.5 - .3, 0, 1)*np.clip(1.0 + .8*noise(v + seed, .5, 3), .3, 1)
    ice = hexa("#7894a1")*(1 + .15*noise(v + seed, .1, 2))[:, None]
    c = ice*(1 - snow[:, None]) + hexa("#dde7ee")*snow[:, None]
    return v*r, f, np.clip(c, 0, 1)


def tree(seed, high=13.0):
    """A bare tree: a trunk that forks until it is twigs."""
    g = np.random.default_rng(seed)
    parts = []

    def grow(p, way, long, r, left):
        path, q, w = [p], p, way
        for _ in range(4):
            w = w + g.normal(0, .11, 3) + np.array([0, 0, .05])
            w = w/np.linalg.norm(w)
            q = q + w*long/4
            path.append(q)
        end = r*.62
        parts.append((*S.tube(np.array(path), np.linspace(r, end, 5), 6 if r > .03 else 3), hexa("#15161a")))
        if left == 0:
            return
        for _ in range(g.integers(2, 4)):
            d = w + g.normal(0, .55, 3)*np.array([1, 1, .6])
            grow(path[g.integers(2, 5)], d/np.linalg.norm(d), long*g.uniform(.6, .85), end*g.uniform(.6, .9), left - 1)
        grow(q, w, long*.8, end, left - 1)
    grow(np.zeros(3), np.array([g.normal(0, .05), g.normal(0, .05), 1.0]), .3*high, .02*high, 5)
    return S.join(*parts)


def lantern():
    """A tin lantern hung by its ring: the frame, the panes, the candle. Its middle at the origin, .3 high."""
    iron, parts = hexa("#1b1713"), []
    w = .062
    for sx in (1, -1):
        for sy in (1, -1):
            parts.append((*S.tube([(sx*w, sy*w, -.105), (sx*w, sy*w, .105)], .0052, 8), iron))
    for z in (-.105, .105, -.02):
        for a, b in (((1, 1), (-1, 1)), ((-1, 1), (-1, -1)), ((-1, -1), (1, -1)), ((1, -1), (1, 1))):
            parts.append((*S.tube([(a[0]*w, a[1]*w, z), (b[0]*w, b[1]*w, z)], .0052 if abs(z) > .05 else .0026, 6), iron))
    # base, roof and chimney are turned shapes
    turned = lambda prof, k=40: S.sheet(np.array([[(r*np.cos(a), r*np.sin(a), z) for a in np.arange(k)*2*np.pi/k] for r, z in prof]), closed=True)
    for prof in ([(0, -.128), (.088, -.128), (.094, -.122), (.094, -.112), (.088, -.105), (0, -.105)],
                 [(.0, .104), (.095, .104), (.101, .108), (.1, .113), (.082, .122), (.052, .155), (.034, .17), (.034, .196), (.044, .198), (.044, .204), (.022, .218), (.0, .222)]):
        v, f = turned(prof)
        if S.outward(v, f) < 0:
            f = f[:, ::-1]
        parts.append((v, f, iron))
    a = np.linspace(0, 2*np.pi, 25)
    parts.append((*S.tube(np.stack([.034*np.sin(a), 0*a, .252 - .034*np.cos(a)], 1), .0035, 8), iron))
    v, f, c = S.join(*parts)
    metal = S.snowed(v, f, c, much=.5, scale=.03, low=.5)
    v, f = turned([(0, -.105), (.017, -.105), (.0175, -.03), (.015, -.024), (.009, -.028), (0, -.03)], 20)
    wax = (v, f if S.outward(v, f) > 0 else f[:, ::-1], np.broadcast_to(hexa("#d9c9a2"), v.shape))
    s = np.linspace(0, np.pi, 16)
    v, f = turned([(.0085*np.sin(t)**.8*(1.25 - .5*(1 - np.cos(t))/2*1.3), -.024 + .05*(1 - np.cos(t))/2) for t in s], 16)
    flame = (v, f if S.outward(v, f) > 0 else f[:, ::-1], np.broadcast_to(hexa("#ffd58a"), v.shape))
    return metal, wax, flame


def flake(seed):
    """A flake as it falls in thick weather: a few crystals that caught on one another, about 1 across."""
    g = np.random.default_rng(seed)
    parts = []
    for _ in range(6):
        n = g.normal(size=3)
        n /= np.linalg.norm(n)
        a = np.cross(n, g.normal(size=3))
        a /= np.linalg.norm(a)
        b, r, at = np.cross(n, a), g.uniform(.45, .8), g.normal(0, .3, 3)
        t = np.arange(6)*np.pi/3
        rim = at + r*g.uniform(.6, 1.1, 6)[:, None]*(np.cos(t)[:, None]*a + np.sin(t)[:, None]*b)
        v = np.concatenate([[at + .3*n], rim, [at - .3*n]])
        i, j = np.arange(1, 7), np.roll(np.arange(1, 7), -1)
        parts.append((v, np.concatenate([np.stack([0*i, i, j], 1), np.stack([0*i + 7, j, i], 1)]), hexa("#eef3fa")))
    return S.join(*parts)
