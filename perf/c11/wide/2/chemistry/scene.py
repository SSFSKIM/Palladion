"""Diana's tree: a bare tree twisted out of copper wire stands in clear silver nitrate. Silver leaves the water for the wire and
grows on it as leaves; copper leaves the wire for the water and turns it blue. Copper goes, silver comes: the displacement, in one shot.
"""

import math

import numpy as np
import palladion as P
from palladion import expr as X

WIRE = .024
D = P.DEGREES


# ---------------------------------------------------------------------------------------------------------------- the copper tree

def skeleton(seed):
    """Nodes a step apart that grow towards points strewn in the crown, as a tree does towards light; each node's parent."""
    rng = np.random.default_rng(seed)
    pts = []
    for c, r, n in (((-1.9, .1, 3.75), (1.9, 1.35, .85), 210), ((1.75, -.1, 4.15), (2.1, 1.4, .95), 240), ((.05, .1, 5.05), (1.7, 1.3, .8), 170),
                    ((3.1, -.35, 3.0), (1.1, .9, .5), 60), ((-3.1, .2, 2.75), (.9, .8, .4), 45)):
        u = rng.normal(size=(n, 3))
        u /= np.linalg.norm(u, axis=1)[:, None]
        pts.append(np.array(c) + np.array(r)*u*rng.uniform(.15, 1, (n, 1))**(1/2.4))
    pts, step = np.concatenate(pts), .1
    z = np.arange(0, 1.75, step)
    nodes = [np.array((.32*math.sin(1.9*h) - .1*h, .12*math.sin(2.3*h), h)) for h in z]
    parent, alive = [-1] + list(range(len(z) - 1)), np.ones(len(pts), bool)
    for _ in range(170):
        N, free = np.array(nodes), pts[alive]
        if not len(free):
            break
        d = np.linalg.norm(free[:, None] - N[None], axis=2)
        near, dist, pull = d.argmin(1), d.min(1), {}
        for k in np.unique(near):
            m = (near == k) & (dist < 2.6)
            if not m.any():
                continue
            v = free[m] - N[k]
            v = (v/np.linalg.norm(v, axis=1)[:, None]).sum(0)
            along = N[k] - N[parent[k]] if parent[k] >= 0 else np.array((0, 0, step))
            v = v/(np.linalg.norm(v) + 1e-9) + .55*along/step + rng.normal(0, .12, 3) + (0, 0, .04)
            pull[k] = v/np.linalg.norm(v)
        if not pull:
            break
        for k, v in pull.items():
            new = N[k] + step*v
            if np.linalg.norm(N - new, axis=1).min() > .45*step:
                nodes.append(new)
                parent.append(int(k))
        N, idx = np.array(nodes), np.flatnonzero(alive)
        alive[idx[np.linalg.norm(pts[idx][:, None] - N[None], axis=2).min(1) < .34]] = False
    return np.array(nodes), np.array(parent), len(z)


def branches(seed):
    """The skeleton without its stubs, and for the end of every twig the way of its wire up from the ground."""
    N, parent, trunk = skeleton(seed)
    kids = [[] for _ in N]
    for k, p in enumerate(parent):
        if p >= 0:
            kids[p].append(k)
    keep = np.ones(len(N), bool)
    for tip in [k for k in range(len(N)) if not kids[k]]:
        path, k = [], tip
        while parent[k] >= 0 and len([c for c in kids[k] if keep[c]]) < 2 and k >= trunk:
            path.append(k)
            k = parent[k]
        if len(path) < 4:
            keep[path] = False
    order, stack = [], [0]
    while stack:
        k = stack.pop()
        up = [c for c in kids[k] if keep[c]]
        if not up:
            order.append(k)
        stack.extend(sorted(up, key=lambda c: N[c][0]))
    paths = []
    for k in order:
        path = [k]
        while parent[path[-1]] >= 0:
            path.append(parent[path[-1]])
        paths.append(path[::-1])
    return N, paths


def unit(v):
    return v/np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def smoothed(a, sigma):
    r = int(3*sigma) + 1
    w = np.exp(-.5*(np.arange(-r, r + 1)/sigma)**2)
    b = np.concatenate([np.repeat(a[:1], r, 0), a, np.repeat(a[-1:], r, 0)])
    out = np.stack([np.convolve(b[:, i], w/w.sum(), "valid") for i in range(a.shape[1])], 1)
    out[0], out[-1] = a[0], a[-1]
    return out


def frames(line):
    """Two directions across a line at each of its points, carried along it without turning about it."""
    t = unit(np.gradient(line, axis=0))
    u = unit(np.cross(t[0], (0, 1, 0)))
    us = []
    for k in range(len(line)):
        u = unit(u - t[k]*u.dot(t[k]))
        us.append(u)
    us = np.array(us)
    return t, us, np.cross(t, us)


def disc(n):
    """`n` places side by side in a round bundle, from left to right, in wires' thicknesses."""
    k = np.arange(n)
    r, a = 1.02*np.sqrt(k + (.35 if n > 1 else 0)), k*2.399963
    p = np.stack([r*np.cos(a), r*np.sin(a)], 1)
    return p[np.argsort(p[:, 0])]


@P.cached
def wires(seed):
    """The middle line of each wire, twisted with those it shares a branch with, and out over the ground as a root."""
    rng = np.random.default_rng(seed + 100)
    N, paths = branches(seed)
    at = {}
    for w, path in enumerate(paths):
        for k in path:
            at.setdefault(k, []).append(w)
    places = {k: dict(zip(ws, disc(len(ws)))) for k, ws in at.items()}
    lines, ways = [], np.arange(8)*math.tau/8 + rng.uniform(-.3, .3, 8)
    for w, path in enumerate(paths):
        mid = smoothed(N[path], 1.6)
        off = smoothed(np.array([places[k][w] for k in path]), 2.6)
        t, u, v = frames(mid)
        far = np.arange(len(path))*.1
        flare = 1 + .55*np.exp(-far/.35)
        turn = 4.2*far
        x, y = off[:, 0]*np.cos(turn) - off[:, 1]*np.sin(turn), off[:, 0]*np.sin(turn) + off[:, 1]*np.cos(turn)
        line = mid + WIRE*1.03*flare[:, None]*(x[:, None]*u + y[:, None]*v)
        # the root: down to the ground and out over it, with others for a while, then its own way
        out = line[0, :2] - mid[0, :2]
        first = math.atan2(out[1], out[0])
        gap = (ways - first + math.pi) % math.tau - math.pi
        first += .7*gap[np.abs(gap).argmin()]
        long, steps = rng.uniform(.6, 1.2) + .9*rng.uniform()**3, 26
        turn, heading, spot, root = rng.normal(0, .5), first, line[0, :2].copy(), []
        for k in range(steps):
            root.append((*spot, WIRE + .30*math.exp(-k*long/steps/.13)))
            turn += rng.normal(0, .55) + (.30*np.sign(turn)*(k > 10))
            heading += turn*long/steps
            spot = spot + long/steps*np.array((math.cos(heading), math.sin(heading)))
        root = np.array(root[:0:-1])
        lines.append(smoothed(np.concatenate([root, line + (0, 0, .30)]), 1.0))
    return lines, N + (0, 0, .30), paths, {k: len(ws) for k, ws in at.items()}


def finer(line, times):
    """The line with `times` as many points, on a smooth curve through its own."""
    p = np.concatenate([2*line[:1] - line[1:2], line, 2*line[-1:] - line[-2:-1]])
    s = np.linspace(0, 1, times, endpoint=False)[:, None]
    parts = []
    for k in range(1, len(p) - 2):
        a, b, c, d = p[k - 1:k + 3]
        parts.append(.5*(2*b + (c - a)*s + (2*a - 5*b + 4*c - d)*s**2 + (3*b - a - 3*c + d)*s**3))
    return np.concatenate(parts + [line[-1:]])


def tubes(lines, hero):
    """The wires as one mesh, those that the camera begins at finer than the rest."""
    vs, fs, n = [], [], 0
    for line in lines:
        close = np.linalg.norm(line - hero, axis=1).min() < .8
        sides, times = (28, 9) if close else (14, 3)
        a = np.arange(sides)*math.tau/sides
        q = finer(line, times)
        _, u, v = frames(q)
        r = np.full(len(q), WIRE)
        tip = np.linspace(1, 0, times + 1)
        r[-len(tip):] = WIRE*np.sqrt(1 - (1 - tip)**2 + .01)
        r[:10] = WIRE*np.linspace(.12, 1, 10)**.6
        ring = q[:, None] + r[:, None, None]*(np.cos(a)[None, :, None]*u[:, None] + np.sin(a)[None, :, None]*v[:, None])
        vs.append(ring.reshape(-1, 3))
        i, j = np.meshgrid(np.arange(len(q) - 1), np.arange(sides), indexing="ij")
        i, j, k = i.ravel()*sides + n, j.ravel(), (j.ravel() + 1) % sides
        fs += [np.stack([i + j, i + k, i + sides + k], 1), np.stack([i + j, i + sides + k, i + sides + j], 1)]
        n += len(q)*sides
    return np.concatenate(vs), np.concatenate(fs)


# --------------------------------------------------------------------------------------------------------------------- the silver

def blade(a, b, wide, thick, flat=(0, 1, 0), belly=.35):
    """A crystal from `a` to `b`: four edges between two points, widest at `belly` of its length. Its broad side faces `flat`."""
    a, b, flat = np.array(a, float), np.array(b, float), np.array(flat, float)
    long = b - a
    side = unit(np.cross(flat, long))
    face = unit(np.cross(long, side))
    m = a + belly*long
    v = np.array([a, m + wide*side, m + thick*face, m - wide*side, m - thick*face, b])
    f = []
    for k in range(4):
        i, j = 1 + k, 1 + (k + 1) % 4
        f += [(0, j, i), (5, i, j)]
    return v, np.array(f)


def joined(parts):
    vs, fs, n = [], [], 0
    for v, f in parts:
        vs.append(v)
        fs.append(f + n)
        n += len(v)
    return np.concatenate(vs), np.concatenate(fs)


def feather(barbs, seed, broad=1, flat=1):
    """One side branch of a silver fern, 1 long up its z, flat in x and z, with barbs at sixty degrees; `broad` ones close up to a leaf."""
    rng = np.random.default_rng(seed)
    parts = [blade((0, 0, 0), (0, 0, 1), .034, .026, belly=.2)]
    for k in range(barbs):
        s = .10 + .80*(k + rng.uniform(-.2, .2))/barbs
        long = .40*(1 - s)**.75*min(1, 2.2*s + .45)*math.exp(rng.normal(0, .2))
        for way in (-1, 1):
            a = way*rng.uniform(52, 62)*D
            at, d = np.array((0, 0, s + .02*way)), np.array((math.sin(a), rng.uniform(-.10, .10), math.cos(a)))
            parts.append(blade(at, at + long*d, broad*(.024 + .02*long), flat*.017, belly=.42))
    return joined(parts)


class Table:
    """Columns that grow row by row."""
    def __init__(self):
        self.rows = []

    def add(self, place, ahead, face, wide, long, born, takes, kind):
        x = unit(np.cross(face, ahead))
        y = np.cross(ahead, x)
        self.rows.append((*place, *np.stack([x, y, ahead], 1).ravel(), wide, long, born, takes, kind))

    def arrays(self):
        t = np.array(self.rows)
        return dict(place=t[:, :3], turn=t[:, 3:12].reshape(-1, 3, 3), wide=t[:, 12], long=t[:, 13], born=t[:, 14], takes=t[:, 15],
                    which=t[:, 16].astype(int))


def fern(table, rng, root, ahead, face, long, born, takes, detail=11, kind=1):
    """A silver fern from `root` towards `ahead`, flat across `face`: a stem that bends a little and branches on both sides of it,
    each of which sets out as the tip has passed."""
    face = unit(face - ahead*face.dot(ahead))
    side = np.cross(face, ahead)
    bend, lean = rng.uniform(-.35, .35), rng.uniform(-.25, .25)
    point = lambda s: root + long*(s*ahead + .5*s*s*(bend*side + lean*face))
    way = lambda s: unit(ahead + s*(bend*side + lean*face))
    n = 8
    for k in range(n):                                                 # the stem
        s = k/n
        table.add(point(s), way(s + .1), face, min(.030*long, .011)*(1.2 - .85*s), 1.7*long/n, born + takes*s**1.25, takes/n*1.6, 0)
    for k in range(detail):
        for sign in (-1, 1):
            s = .07 + .86*(k + .5*(sign > 0) + rng.uniform(-.15, .15))/detail
            size = long*.56*(1 - s)**.8*min(1, 3.0*s + .35)*rng.uniform(.85, 1.1)*math.exp(rng.normal(0, .16))
            a = sign*rng.uniform(50, 61)*D
            d, f = way(s), unit(face - way(s)*face.dot(way(s)))
            b = math.cos(a)*d + math.sin(a)*np.cross(f, d) + rng.uniform(-.12, .12)*f
            table.add(point(s), unit(b), f, size, size, born + takes*(s**1.25 + .03), takes*(.45 + .5*size/long), kind + rng.integers(3))


def sprig(seed):
    """A few short crystals out of one point: what covers the wire between the ferns."""
    rng = np.random.default_rng(seed)
    parts = []
    for _ in range(4):
        d = unit(np.array((*rng.normal(0, .75, 2), 1)))
        parts.append(blade(-.1*d, d*rng.uniform(.6, 1), rng.uniform(.22, .34), rng.uniform(.16, .24), flat=unit(rng.normal(size=3)), belly=.4))
    return joined(parts)


@P.cached
def tree(seed):
    """The tree, the silver on it and the place where that begins. When a crystal is born goes by how far from there it stands."""
    lines, N, paths, count = wires(seed)
    tips = np.array([N[p[-1]] for p in paths])
    star = paths[int(np.argmax(tips[:, 0] - .8*tips[:, 1]))]
    hero = N[star[-4]]
    when = lambda at: .2 + 2.0*np.log1p(np.linalg.norm(at - hero, axis=-1)/.55)

    fine = lambda at: (11, 1) if np.linalg.norm(at - hero) < 1.3 else (9, 6)           # what is seen from afar has fewer and broader crystals

    rng = np.random.default_rng(11)
    table, done = Table(), set()

    # The first ferns stand as the camera wants them: `eye` is where it looks from by then, `right` is the right of its picture.
    line = smoothed(N[star], 1.6)
    way = frames(line)[0]
    eye, right, up = np.array((-.37, -.92, -.14)), np.array((.93, -.37, 0)), np.array((0, 0, 1.))
    for back, side, ahead, face, long, born, takes in (
            (3, 1, .28*right + up, eye + .25*right, .43, .12, 2.1), (0, 0, right + .42*up, eye + .5*up, .42, .5, 1.8), (4, -1, .9*right - up, eye - .3*right, .36, .8, 1.5),
            (6, 1, -.35*right + up, eye - .45*right, .36, 1.0, 1.4), (2, 1, right + .9*up - .8*eye, eye + right, .40, .9, 1.5), (7, -1, -.2*right - up + .3*eye, eye + .3*right, .24, 1.3, 1.3)):
        k = len(line) - 1 - back
        fern(table, rng, line[k] + .7*WIRE*side*up, unit(ahead), face, long, born, takes, detail=13)
    for w, path in enumerate(paths):
        mid = smoothed(N[path], 1.6)
        t, u, v = frames(mid)
        for j, k in enumerate(path):
            if k in done or j < 2:
                continue
            done.add(k)
            n = count[k]
            r = WIRE*1.03*math.sqrt(n) if n > 1 else WIRE*.8
            for _ in range(rng.poisson(1.25 if n == 1 else .95 if n <= 3 else .6 if n <= 8 else .3)):
                a = rng.uniform(0, math.tau)
                out = math.cos(a)*u[j] + math.sin(a)*v[j]
                at = mid[j] + r*.8*out + t[j]*rng.uniform(-.05, .05)
                if np.linalg.norm(at - hero) < .42:
                    continue
                ahead = unit(.8*out + rng.uniform(.35, .9)*t[j] + np.array((0, 0, .25)) + rng.normal(0, .15, 3))
                long = (rng.uniform(.24, .46) if n <= 3 else rng.uniform(.14, .3))*(1 if n < 12 else .7)
                fern(table, rng, at, ahead, rng.normal(size=3) + 1.2*np.cross(ahead, t[j]), long, when(at) + rng.uniform(0, .55), rng.uniform(1.3, 1.9), *fine(at))
            if j == len(path) - 1 and np.linalg.norm(mid[j] - hero) > .42:
                fern(table, rng, mid[j], unit(t[j] + rng.normal(0, .1, 3)), rng.normal(size=3), rng.uniform(.36, .5), when(mid[j]) + .1, 1.6, *fine(mid[j]))

        # the frost, on the outside of the wire where it lies in a bundle
        line = finer(lines[w][14:], 4)
        t, u, v = frames(line)
        core = np.repeat(mid, 4, axis=0)
        for j in range(len(line) - 12):
            near = np.linalg.norm(core - line[j], axis=1).argmin()
            away = line[j] - core[near]
            alone = np.linalg.norm(away) < .8*WIRE
            patch = .5 + .5*math.sin(9*line[j][0] + 4*math.sin(5*line[j][2]))*math.sin(11*line[j][2] + 7*line[j][1])
            for _ in range(rng.poisson((8 if alone else 4.2)*(.2 + 1.5*patch**2))):
                a = rng.uniform(0, math.tau)
                out = math.cos(a)*u[j] + math.sin(a)*v[j]
                if not alone and out.dot(unit(away)) < .1:
                    continue
                close = np.linalg.norm(line[j] - hero)
                if close < 1.6:                                        # near the camera it is young ferns
                    size = rng.uniform(.03, .085)
                    if rng.uniform() < .45:
                        table.add(line[j] + .8*WIRE*out, unit(out + rng.normal(0, .6, 3)), rng.normal(size=3), size, size, when(line[j]) + rng.uniform(.1, 1.8), rng.uniform(.8, 1.6),
                                  1 + rng.integers(3))
                    continue
                size = rng.uniform(.010, .028)*(.7 + .8*patch)*(.75 + .30*min(close, 4))
                at = line[j] + .9*WIRE*out + t[j]*rng.uniform(-.015, .015)
                table.add(at, unit(out + rng.normal(0, .3, 3)), rng.normal(size=3), size, size, when(at) + rng.uniform(-.1, 1.6) - .5*patch, rng.uniform(.4, .9),
                          4 + rng.integers(2))
    return tubes(lines, hero), table.arrays(), hero


# ------------------------------------------------------------------------------------------------------------------------ the shot

def plain(v):
    return tuple(float(c) for c in v)


def build():
    (points, faces), crystals, hero = tree(5)
    t, blue = X.time(), P.stops({.8: 0, 6.8: 1})

    # What the metal mirrors besides itself and the lamps: a bright band high up, a dim one from the ground, dark between them
    up = np.linspace(90, -90, 128)[:, None]
    band = .03 + 3.2*np.exp(-((up - 58)/13)**2) + .5*np.exp(-((up + 40)/14)**2)
    studio = P.SkyPicture(np.repeat(np.repeat(band, 256, 1)[..., None], 3, 2).astype(np.float32), seen=False, diffuse=0, most_suns=0, strength=P.stops({2: .10, 6: .28}),
                          color=P.interpolate_color("#fff6ec", "#cfe6ff", blue))
    s = P.Scene(fps=60, background="#15181c", sky=studio)
    near, wide, centre = 1.25, 15.6, np.array((.1, 0, 3.0))
    far = P.stops({-1: near, 1.2: 1.4, 5.9: wide, 11: 13.2}, ratio=True)
    share = (far - near)/(wide - near)
    round_ = P.stops({-2: -124, 12: -64})*D
    s.camera.set(distance=far, look_at=tuple(float(h) + share*float(c - h) for h, c in zip(hero, centre)), fov=30*D, exposure=1.2,
                 azimuth=round_, elevation=P.stops({0: -9, 2: -7, 6: 4.5})*D)

    # The copper and the silver
    copper = P.Mesh(points, faces, normals="smooth", color="#e08552", metalness=1, roughness=.3)
    metal = dict(color="#eaf1f8", metalness=1, roughness=.18)
    shapes = [P.Mesh(*blade((0, 0, 0), (0, 0, 1), .5, .4, belly=.3), **metal), *(P.Mesh(*feather(9, k), **metal) for k in range(3)),
              *(P.Mesh(*sprig(k), **(metal | dict(roughness=.33))) for k in range(2)), *(P.Mesh(*feather(5, k, broad=3.1, flat=.9), **(metal | dict(roughness=.33))) for k in range(3))]

    def grown(r):
        g = X.clip((t - r.born)/r.takes, 0, 1)
        g = 1 - (1 - g)**2
        return r.wide*X.sqrt(g + 1e-6), r.wide*X.sqrt(g + 1e-6), r.long*g + 1e-6

    silver = P.Copies(shapes, P.Rows(**crystals, size=grown, shown=lambda r: t > r.born))

    # What breaks off sinks, as it does in the glass
    rng, n = np.random.default_rng(3), 100
    axis = unit(rng.normal(size=(n, 3)))
    loose = P.Rows(x=rng.uniform(-4.2, 4.2, n), y=rng.uniform(-3, 2.4, n), z=rng.uniform(2.2, 6.6, n), late=rng.uniform(4.2, 7.4, n), fall=rng.uniform(.22, .5, n),
                   a=rng.uniform(0, 6.28, n), spin=rng.uniform(-2.6, 2.6, n), ax=axis[:, 0], ay=axis[:, 1], az=axis[:, 2], big=rng.uniform(.05, .125, n), which=rng.integers(0, 3, n),
                   place=lambda r: (r.x + .10*X.sin(r.a + 1.3*t), r.y + .10*X.sin(2*r.a + 1.1*t), r.z - r.fall*X.maximum(t - r.late, 0)),
                   turn=lambda r: P.turn(r.a + r.spin*t, (r.ax, r.ay, r.az)), size=lambda r: r.big*X.smoothstep(0, .7, t - r.late) + 1e-5,
                   shown=lambda r: t > r.late)
    flakes = P.Copies([P.Mesh(*feather(8, k, broad=2.1, flat=.8), color="#ffffff", metalness=1, roughness=.45) for k in range(3)], loose)

    # The water: clear, then blue from where the silver grows, and most of all on the ground
    look = round_ + P.PI + P.stops({0: .24, 6: -.04})
    behind = dict(heart=(X.cos(look), X.sin(look), P.stops({0: .40, 6: .05})), wide=P.stops({0: .40, 6: .27}),
                  near=P.interpolate_color("#93929a", "#6cc4f7", blue), far=P.interpolate_color("#0d0c0f", "#04235c", blue))
    back = P.Sphere(radius=28, material=P.ShaderMaterial("water.slang", "Backdrop", **behind), casts_shadows=False)
    floor = P.Cylinder(28, .1, color=P.interpolate_color("#1b1e23", "#0a2f66", blue), roughness=.10).move_to((0, 0, -.05))
    water = P.ShaderVolume("water.slang", "Solution", size=(56, 56, 16), detail=.5, deep="#0d57b8", light=.85, even=.02*blue, pool=.6*blue, high=.5, dim=.7, **behind)
    water.shift((0, 0, 8))
    mid = np.array((0, 0, 2.9))
    streams = P.ShaderVolume("water.slang", "Streams", size=(11, 6.4, 6.6), detail=.5, blue="#4aa4ff", light=.13, thick=P.stops({1.5: 0, 3.5: 3.6}), sunk=.7*t, fine=1.9,
                             reach=P.stops({.7: .2, 6.5: 9}, ratio=True), heart=plain(hero - mid), halves=(5.2, 3.1, 3.3)).shift(plain(mid))
    below = (.05, 0, .95)
    first = P.ShaderVolume("water.slang", "Streams", size=(1.7, 1.1, 2.4), detail=.5, blue="#55acff", light=.065, thick=P.stops({.5: 0, 1.4: 19, 3: 13, 4.4: 0}), sunk=.25*t,
                           fine=8, reach=P.stops({.4: .1, 2.2: 2.4}), heart=below, halves=(.85, .55, 1.2)).shift(plain(hero - below))

    # The light: a warm lamp from the left that wanders a little, a cool one behind, and a white cloth overhead for the silver to mirror
    key = P.Lamp(P.stops({0: (-6, -7, 8), 9: (-3, -10, 9)}), size=(4, 4), aim=(0, 0, 3.4), illuminance=12, strength=P.stops({3.5: 1, 7: 1.5}), color="#fffaf4")
    rim = P.Lamp((7, 8, 8), size=(3, 5), aim=(0, 0, 3.4), illuminance=12, color="#d8ebff", exclude=floor)
    front = P.Lamp(plain(hero + (-2.6, -2.2, -1.2)), size=(.5, 3.2), aim=plain(hero), illuminance=7, strength=P.stops({2: 1, 4.5: 0}), color="#ffe3c4")
    warm = P.Lamp((-6, -9, 1.6), size=(2, 2), aim=(0, 0, 1.6), illuminance=6, strength=P.stops({2.5: 0, 4.5: 1}), color="#ffab70", only=copper)
    cloth = P.Box(9, 9, .05, color=P.BLACK, emission="#eaf3ff", emission_strength=1.5, lights_others=.3).move_to((-2, -4, 13))
    s.add(back, floor, copper, silver, flakes, water, first, streams, key, rim, front, warm, cloth)
    s.camera.finish = "film"
    s.camera.add_effects(P.ShaderEffect("water.slang", "Lens", sharp=P.stops({1.5: (1.0, .5), 5: (0, .4)}), clear=P.stops({1.5: 2.2, 5: 4.2}), soft=P.stops({1.5: 7.5, 5: 9}),
                                        widest=P.stops({0: .20, 2.5: .17, 5: .05})))
    s.wait(8)
    return s


if __name__ == "__main__":
    P.run(build())
