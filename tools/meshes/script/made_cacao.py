"""A ripe cacao pod with a wedge cut away, its seeds in white pulp, by script alone: `thing()`, 1 long from the stalk (-x) to the tip."""
import numpy as np
from scipy.spatial import cKDTree

import palladion as P
from kit import Piece, away, bar, cast, clipped, drawn, egg, join, material, noise, normals, sheet, smooth

AXIS = .166                              # how high its middle lies
OPEN = np.radians(47)                    # which way the wedge is cut: up from the front
WALL = .040
LEFT, RIGHT = -.435, .478                # the body's ends


def round_at(x):
    """The pod's girth along it, without its furrows: blunt with a neck at the stalk, drawn out to the tip."""
    t = np.clip((np.asarray(x, float) - LEFT) / (RIGHT - LEFT), 0, 1)
    return np.interp(t, FLOW, GIRTH)


_t = np.linspace(0, 1, 400)
FLOW = _t
GIRTH = .160 * (np.sin(np.pi * _t**.86) ** .62) * (1 + .10 * np.exp(-((_t - .40) / .22)**2)) * (1 - .10 * smooth(.6, 1, _t))
GIRTH = np.maximum(GIRTH, .030 * smooth(.022, 0, _t) + .004)


def place(x, a, r):
    """From along, round (0 at the front, up from there) and out."""
    return np.stack([x, -r * np.cos(a), AXIS + r * np.sin(a)], -1)


def furrows(x, a):
    """Ten of them, one deep and one shallow by turns, that wander a little: 1 on a ridge's back, 0 in the furrow; and how deep it is."""
    t = (x - LEFT) / (RIGHT - LEFT)
    b = a + .10 * np.sin(5 * x + 1) + .06 * np.sin(13 * x) + .035 * noise(np.stack([x, np.cos(a), np.sin(a)], -1), (.10, .7, .7), 3, 2)
    k = b * 5 / np.pi
    lobe = np.abs(np.sin(np.pi * k))
    depth = np.where(np.round(k) % 2 == 0, .028, .017) * (.35 + .65 * smooth(0, .16, t) * smooth(1.02, .80, t))
    return 1 - (1 - lobe)**1.9, depth


# ---- the wedge ---------------------------------------------------------------------------------------------------------

def spread(u):
    return .74 * (1 - .20 * u)


def edge(way):
    """How far out the wedge's outline lies, by the way from its middle."""
    q = np.stack([np.cos(way), np.sin(way), 0 * way], -1)
    p = 2.5
    return (np.abs(np.cos(way))**p + np.abs(np.sin(way))**p)**(-1 / p) * (1 + .030 * noise(q, .5, 21, 3) + .010 * noise(q, .09, 22, 2))


def cut_level(x, a, size=1.0):
    """Above 0 outside the wedge."""
    u = (x - .135) / .285
    v = ((a - OPEN + np.pi) % (2 * np.pi) - np.pi) / spread(np.clip(u, -1.2, 1.2))
    return np.hypot(u, v) / (edge(np.arctan2(v, u)) * size) - 1


def outline(way, size=1.0):
    r = edge(way) * size
    u, v = r * np.cos(way), r * np.sin(way)
    return .135 + .285 * u, OPEN + v * spread(np.clip(u, -1.2, 1.2))


# ---- its parts ---------------------------------------------------------------------------------------------------------

def warts(seed=5, many=620):
    """Where the knobs and scabs sit: on the ridges for the most part. Places on the pod, sizes, and how dark each is."""
    rng = np.random.default_rng(seed)
    x, a = rng.uniform(LEFT + .03, RIGHT - .02, many * 3), rng.uniform(0, 2 * np.pi, many * 3)
    keep = rng.random(many * 3) < (.12 + .88 * furrows(x, a)[0]**2) * (round_at(x) / .17)
    x, a = x[keep][:many], a[keep][:many]
    size = np.clip(rng.lognormal(np.log(.0058), .42, len(x)), .0028, .017)
    return x, a, size, rng.random(len(x)), rng


def surface(x, a):
    """The skin's distance from the axis, and how red and how scabbed it is there."""
    ridge, depth = furrows(x, a)
    r0 = round_at(x)
    base = r0 - depth * (1 - ridge) * np.minimum(r0 / .10, 1) + .004 * ridge
    p = place(x, a, r0)
    knobs = noise(p, (.055, .038, .038), 31, 3)
    base = base + .0068 * smooth(.05, .8, knobs) * ridge + .0040 * noise(p, .10, 32, 2) + .0016 * noise(p, .018, 33, 3)
    wx, wa, size, dark, rng = warts()
    q = place(wx, wa, round_at(wx))
    red = .24 + .50 * noise(p, (.13, .09, .09), 34, 4) + .34 * smooth(.1, .8, knobs) + .20 * (1 - ridge)**2 - .10 * ridge
    scab = np.zeros(x.shape)
    flat = p.reshape(-1, 3)
    d, k = cKDTree(q).query(flat, k=3, distance_upper_bound=.045)
    d, k = d.reshape(*x.shape, 3), k.reshape(*x.shape, 3)
    size, dark = np.append(size, .01), np.append(dark, 0)
    wob = 1 + .28 * noise(p, .009, 35, 2)
    for c in range(3):
        s = d[..., c] / size[k[..., c]] * wob
        s = np.where(np.isfinite(s), s, 9)
        base = base + .42 * size[k[..., c]] * np.exp(-(s / 1.05)**2) * (1 - .30 * np.exp(-(s / .42)**2))
        red = red + .34 * np.exp(-(s / 1.9)**2)
        scab = np.maximum(scab, np.exp(-(s / .72)**4) * (dark[k[..., c]] > .30))
    # wider crusts, grey and brown
    crust = smooth(.60, .74, noise(p, (.060, .045, .045), 37, 5, .62))
    scab = np.maximum(scab, crust)
    base = base + crust * (.0012 + .0016 * noise(p, .007, 38, 2))
    t = (x - LEFT) / (RIGHT - LEFT)
    ends = np.maximum(smooth(.035, .008, t), smooth(.982, .997, t))
    return base, np.clip(red + .35 * smooth(.10, 0, t), 0, 1.1), np.maximum(scab, ends)


def grid(long, round_):
    t = np.linspace(0, 1, long)
    x = LEFT + (RIGHT - LEFT) * (.55 * t + .45 * (.5 - .5 * np.cos(np.pi * t)))      # closer at the ends
    return np.meshgrid(x, np.linspace(0, 2 * np.pi, round_, endpoint=False), indexing="ij")


@P.cached
def skin():
    x, a = grid(1300, 1100)
    r, red, scab = surface(x, a)
    way = cut_level(x, a)
    lip = np.exp(-np.maximum(way, 0) / .018)             # by the cut the skin has dried and curls out
    p = place(x, a, r + .0022 * lip)
    q = sheet(p, (False, True), np.stack([red + .15 * lip, np.maximum(scab, .42 * np.exp(-np.maximum(way, 0) / .006))], -1))
    if (q.n * (q.v - [0, 0, AXIS])).sum() < 0:
        q = Piece(q.v, q.f[:, ::-1], -q.n, q.uv)
    return clipped(q, way.ravel())


def inside_at(x, a):
    ridge, _ = furrows(x, a)
    return np.maximum(round_at(x) - WALL - .003 * (1 - ridge), .012)


@P.cached
def wall():
    """The cut itself, from the skin in to the hollow, a little hollowed and torn by the knife."""
    w = np.linspace(0, 2 * np.pi, 2200, endpoint=False)
    s = np.linspace(0, 1, 60)
    x0, a0 = outline(w)
    x1, a1 = outline(w, .845)
    r0, _, _ = surface(x0, a0)
    outer, inner = place(x0, a0, r0 + .0020), place(x1, a1, inside_at(x1, a1))
    p = outer[:, None] * (1 - s[None, :, None]) + inner[:, None] * s[None, :, None]
    q = sheet(p, (True, False))
    middle = place(np.array(.135), np.array(OPEN), .12)
    if (q.n * (middle - q.v)).sum() < 0:
        q = Piece(q.v, q.f[:, ::-1], -q.n, q.uv)
    across = np.broadcast_to(s, (len(w), len(s))).ravel()
    around = np.broadcast_to(w[:, None], (len(w), len(s))).ravel()
    mark = np.stack([np.cos(around), np.sin(around), across * .08], -1)
    h = .0032 * noise(mark, (.22, .22, .05), 41, 3) + .0007 * noise(q.v, .014, 42, 3) - .006 * np.sin(np.pi * across) + .004 * smooth(.80, .95, across) * noise(q.v, .02, 43, 2)
    q.v = q.v + q.n * (h * smooth(0, .06, across))[:, None]
    q.n = normals(q.v, q.f)
    brown = .75 * np.exp(-across / .035) * smooth(-.2, .5, noise(q.v, .03, 44, 3)) + .30 * smooth(.35, .85, noise(q.v, .04, 45, 3)) + .30 * smooth(.9, 1, across)
    q.uv = np.stack([across, np.clip(brown, 0, 1)], 1)
    return q


@P.cached
def hollow():
    x, a = grid(420, 420)
    r = inside_at(x, a) + .0025 * noise(place(x, a, round_at(x)), .035, 51, 3)
    q = sheet(place(x, a, r), (False, True), np.stack([np.full(x.shape, .9), .25 * smooth(.2, .8, noise(place(x, a, r), .05, 52, 3))], -1))
    if (q.n * (q.v - [0, 0, AXIS])).sum() > 0:           # seen from within
        q = Piece(q.v, q.f[:, ::-1], -q.n, q.uv)
    return clipped(q, cut_level(x, a, .850).ravel())


@P.cached
def seeds():
    """Rows of almonds round the middle string, each lying aslant, in a skin of pulp that runs from one to the next."""
    rng = np.random.default_rng(8)
    each = []
    for row, turn in enumerate(np.radians([-94, -47, 0, 47, 94])):
        for k in range(11):
            x = -.235 + .0605 * k + (.030 if row % 2 else 0) + rng.normal(0, .004)
            room = float(round_at(x)) - WALL
            if room < .062 or not -.25 < x < .42:
                continue
            a = OPEN + turn + rng.normal(0, .06)
            out = np.array([0, -np.cos(a), np.sin(a)])
            side = np.array([0, np.sin(a), np.cos(a)])
            lean = np.radians(52 + rng.normal(0, 9)) * (1 if row % 2 else -1)
            along = np.array([np.cos(lean), 0, 0]) + np.sin(lean) * side + out * rng.normal(0, .10)
            along /= np.linalg.norm(along)
            up = out - along * (out @ along)
            up /= np.linalg.norm(up)
            size = rng.normal(1.06, .05) * min(1, room / .105)
            each.append((np.array([x, 0, AXIS]) + out * (room - .031 * size - .006 + rng.normal(0, .003)), np.stack([along, np.cross(up, along), up]).astype(np.float32), size))

    def one(p, c, m, size):
        q = away(p, c) @ m.T / np.float32(size)
        t = np.clip(q[..., 0] / .050, -1, 1)
        q = np.stack([q[..., 0], q[..., 1] / (1 - .20 * t - .06 * t * t), q[..., 2] / (1 - .12 * t)], -1)     # broad at one end
        return egg(q, (0, 0, 0), (.0500, .0315, .0265)) * size * .9

    def shape(p):
        d = bar(p, (-.27, 0, AXIS), (.35, 0, AXIS), .040, .020)
        for c, m, size in each:
            near_ = np.abs(p[..., 0] - c[0]).min() < .075
            if near_:
                d = join(d, one(p, c, m, size), .0085)
        return d
    lift = lambda v, n: .0010 * noise(v, .030, 61, 2) + .0010 * smooth(.45, .9, noise(v, (.03, .012, .012), 62, 2))  # noqa: E731
    q = cast(shape, (-.31, -.150, AXIS - .150), (.45, .150, AXIS + .150), .0022, .016, bump=lift)
    thin = np.zeros(len(q.v))
    for k, (c, m, size) in enumerate(each):
        if rng.random() < .75:                            # here and there the seed's own colour shows through
            o = (q.v - c) @ m.T / size
            bare = np.exp(-(((o - [.012 * rng.normal(), .006 * rng.normal(), .024]) / [.024, .015, .030])**2).sum(1))
            thin = np.maximum(thin, bare * rng.uniform(.15, .60))
    q.uv = np.stack([q.uv[:, 0], thin], 1)
    print("seeds", len(each))
    return q


@P.cached
def stalk():
    def shape(p):
        a = np.arctan2(p[..., 1], p[..., 2] - AXIS)
        d = join(bar(p, (-.40, 0, AXIS), (-.462, .003, AXIS + .003), .026, .0175), bar(p, (-.462, .003, AXIS + .003), (-.510, .008, AXIS + .012), .0165, .0190), .006)
        d = join(d, egg(p, (-.452, .001, AXIS), (.010, .0275, .0275)), .006)
        d = d + .0013 * np.sin(a * 11 + 3 * np.sin(p[..., 0] * 40)) + .0006 * np.sin(a * 23 + 50 * p[..., 0])
        d = -join(-d, p[..., 0] + .497 + .12 * (p[..., 2] - AXIS), .003)
        return join(d, bar(p, (.462, 0, AXIS), (.487, .001, AXIS + .002), .0105, .0060))      # what the flower left at the tip
    q = cast(shape, (-.505, -.04, AXIS - .04), (-.40, .04, AXIS + .045), .0011, .005, bump=lambda v, n: .0030 * noise(v, (.05, .007, .007), 71, 4))
    tip = cast(shape, (.45, -.02, AXIS - .02), (.497, .02, AXIS + .02), .0009, .005, bump=lambda v, n: .0020 * noise(v, .010, 72, 3))
    return q + tip


def thing():
    pod, open_, room, pulp, stem = skin(), wall(), hollow(), seeds(), stalk()
    print("triangles", sum(len(q.f) for q in (pod, open_, room, pulp, stem)))
    flesh = material("Flesh", skin="#7a2a16", rind="#d98a35", cream="#fdf0cc", inner="#f1dda2", brown="#a87a45", through=.17, room=.35)
    low = pod.v[:, 2].min()
    it = P.Group(drawn(pod, material("Pod", yellow="#dc9a26", orange="#cc6a1c", red="#8a2419", scab="#38251a", room=.45)),
                 drawn(open_, flesh), drawn(room, flesh),
                 drawn(pulp, material("Pulp", white="#fff5dc", deep="#e0cb98", seed="#8d5560", through=.15, room=.55)),
                 drawn(stem, material("Bark", light="#8a6a4a", dark="#33241a")))
    return it.shift((0, 0, -low)).rotate(11 * P.DEGREES, axis=P.OUT, about_point=P.ORIGIN)
