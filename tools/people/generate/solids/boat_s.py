"""A clinker-built rowing boat by script alone, 3.6 m long: `boat(oars=True)` is a P.Group that floats with its waterline at z = 0, bow towards us
(-y). Its form is three curves over the length, the sheer, the keel and the half breadth, and one for how a rib bends; planks, ribs, rails and seats
are laid on it. By hand in one sitting, to set beside the generated one."""
import numpy as np

import palladion as P
from stuff import block, board, rod, wood, worn_paint

LONG, PLANKS, THICK, FLOOR = 3.6, 7, .012, .03
BLUE = [dict(color=P.ImagePaint(worn_paint("#27587a", seed=10 * k, worn=.5, wide=2048)), roughness=.6) for k in range(4)]
GREY = [dict(color=P.ImagePaint(wood(20 + k, ("#4d453b", "#857a6a", "#aba08f"), rings=6, worn=.5)), roughness=.8) for k in range(4)]
OLD = dict(color=P.ImagePaint(wood(31, ("#4b3522", "#86663f", "#ad8c60"), rings=6, worn=.45)), roughness=.7)
IRON = dict(color="#3b3430", metalness=.7, roughness=.55)


def sheer(t):
    """The upper edge, from the stern (0) to the bow (1)."""
    return .34 + .06 * (1 - t) ** 2 + .22 * t**2.6


def keel(t):
    return -.12 + .02 * (1 - t) ** 2 + .16 * np.clip((t - .72) / .28, 0, 1) ** 2.2


def broad(t):
    """Half the breadth at the sheer."""
    return .66 * np.clip(1 - ((t - .42) / .58) ** 2 * np.where(t > .42, 1, .32), 0, None) ** np.where(t > .42, .62, .9)


def skin(t, s, out=0.0):
    """A place on the hull's right side: t along, s from the keel (0) to the sheer (1), `out` of it by so many metres."""
    t, s = np.broadcast_arrays(np.asarray(t, float), np.asarray(s, float))
    full = 1.9 + 1.3 * np.clip(1 - ((t - .4) / .6) ** 2, 0, 1)  # amidships a rib is full, at the bow nearly straight
    a = s * np.pi / 2
    x = broad(t) * (1 - np.cos(a) ** full) ** (1 / (1 + .22 * full))
    z = keel(t) + (sheer(t) - keel(t)) * (1 - np.sin(np.pi / 2 - a) ** (.75 + .25 * full)) ** 1.05
    y = LONG * (.5 - t)
    p = np.stack([x, np.broadcast_to(y, x.shape), z], -1)
    if out is not None and np.any(np.asarray(out) != 0):
        e = 1e-3
        u = skin(np.clip(t, 0, .985), s) - skin(np.clip(t, 0, .985) + e, s)
        v = skin(t, np.minimum(s + e, 1)) - skin(t, np.minimum(s + e, 1) - 2 * e)
        n = np.cross(v, u)
        n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)
        n = np.where(n[..., :1] < 0, -n, n)
        p = p + n * np.asarray(out)[..., None]
    return p


def both(make, *a, **k):
    """A part of the right side and its mirror on the left."""
    return [make(*a, side=1, **k), make(*a, side=-1, **k)]


def plank(k, side):
    """Each plank laps over the one below: its lower edge stands out by a plank's thickness."""
    t = .004 + .996 * np.sin(np.linspace(0, np.pi / 2, 60)) ** 1.0
    s0, s1 = k / PLANKS - (.022 if k else 0), (k + 1) / PLANKS
    corners = [skin(t, np.full_like(t, s0), THICK * 1.9), skin(t, np.full_like(t, (s0 + s1) / 2), THICK * 1.35), skin(t, np.full_like(t, s1), THICK), skin(t, np.full_like(t, s1), 0), skin(t, np.full_like(t, (s0 + s1) / 2), THICK * .35), skin(t, np.full_like(t, s0), THICK * .9)]
    parts = []
    for quad, look in (((0, 1, 4, 5), BLUE), ((1, 2, 3, 4), BLUE)):
        parts.append(board(np.stack([corners[i] for i in quad], 1) * (side, 1, 1), t * .62 + .37 * k % .38, **look[(k + (side > 0)) % 4]))
    inner = [skin(t, np.full_like(t, s0 + .01), -.001), skin(t, np.full_like(t, s1), -.001), skin(t, np.full_like(t, s1), -.004), skin(t, np.full_like(t, s0 + .01), -.004)]
    parts.append(board(np.stack(inner, 1) * (side, 1, 1), t * .62 + .21 * k % .38, **GREY[k % 4]))
    return P.Group(*parts)


def rib(t, side):
    s = np.linspace(.03, .985, 22)
    one = lambda dt, out: skin(np.full_like(s, t + dt), s, np.full_like(s, out))  # noqa: E731
    return board(np.stack([one(-.006, -.004), one(.006, -.004), one(.006, -.026), one(-.006, -.026)], 1) * (side, 1, 1), s, **GREY[1])


def rail(side):
    t = np.sin(np.linspace(0, np.pi / 2, 60))
    top = skin(t, np.ones_like(t))
    out = np.stack([np.ones_like(t), 0 * t, 0 * t], -1)
    up = np.array([0, 0, 1.0])
    rows = [top - .03 * out + .014 * up, top + .034 * out + .014 * up, top + .034 * out - .02 * up, top - .03 * out - .02 * up]
    return board(np.stack(rows, 1) * (side, 1, 1), t, **OLD)


def seat(t, wide, high):
    """A plank from side to side, resting where the hull is as wide as it is there."""
    s = np.linspace(.2, 1, 200)
    ends = [skin(np.full_like(s, t + d), s) for d in (-wide / 2 / LONG, wide / 2 / LONG)]
    half = min(float(np.interp(high - .016, p[:, 2], p[:, 0])) for p in ends) - .004
    return block(2 * half, wide, .026, bevel=.005, **GREY[int(t * 10) % 4]).move_to((0, LONG * (.5 - t), high))


def rowlock(side, t=.47):
    p = skin(t, 1.0) + (0, 0, .014)
    p = p * (side, 1, 1)
    ring = P.Torus(.032, .006, **IRON).rotate(P.PI / 2, axis=P.UP).move_to(tuple(p + (0, 0, .062)))
    return P.Group(block(.05, .16, .018, bevel=.004, **OLD).move_to(tuple(p + (0, 0, .008))), rod(p, p + (0, 0, .035), .007, **IRON), ring)


def oar(a, b):
    """From its handle to its blade's end."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    d = b - a
    long = float(np.linalg.norm(d))
    d = d / long
    side = np.cross(d, (0, 0, 1.0))
    side /= np.linalg.norm(side)
    up = np.cross(side, d)
    s = np.array([long - .62, long - .5, long - .36, long - .12, long - .02, long])
    w, h = np.array([.018, .034, .058, .066, .062, .05]), np.array([.018, .014, .009, .007, .006, .005])
    c = a + s[:, None] * d
    rows = [c + w[:, None] * side + h[:, None] * up, c - w[:, None] * side + h[:, None] * up, c - w[:, None] * side - h[:, None] * up, c + w[:, None] * side - h[:, None] * up]
    at = lambda x: a + x * d  # noqa: E731
    return P.Group(rod(at(.14), at(long - .58), .02, **OLD), rod(a, at(.15), .015, **OLD), board(np.stack(rows, 1), (s - s[0]) / 3, **OLD), rod(at(.62), at(.82), .0235, color="#3a2417", roughness=.6))


def boat(oars=True):
    parts = [p for k in range(PLANKS) for p in both(plank, k)]
    parts += [p for t in np.linspace(.07, .9, 14) for p in both(rib, float(t))]
    parts += both(rail)
    # The keel and the stem are one curve along the middle, drawn up to a board on edge.
    t = np.linspace(0, .999, 70)
    low = np.stack([0 * t, LONG * (.5 - t), keel(t)], -1)
    stem = np.array([[0, LONG * (.5 - .999) - .012 * k / 9, keel(.999) + (sheer(1) + .06 - keel(.999)) * k / 9] for k in range(1, 10)])
    line = np.concatenate([low, stem])
    way = np.gradient(line, axis=0)
    way /= np.linalg.norm(way, axis=1, keepdims=True)
    out = np.stack([0 * way[:, 0], way[:, 2], -way[:, 1]], -1)
    out = np.where((out[:, 2:] > 0) & (np.abs(out[:, 2:]) > .5), -out, out)
    out[70:] = (0, -1, 0)
    w = np.array([.02, 0, 0])
    parts.append(board(np.stack([line - w - .01 * out, line + w - .01 * out, line + w + .05 * out, line - w + .05 * out], 1), np.linspace(0, 1, len(line)), **BLUE[3]))
    # The transom closes the stern.
    s = np.linspace(0, 1, 24)
    edge = skin(np.full_like(s, .004), s, np.full_like(s, THICK))[:, (0, 2)]
    flat = np.concatenate([edge, edge[::-1] * (-1, 1)])
    parts.extend(P.Extrusion([(*q, 0) for q in flat[np.r_[True, np.linalg.norm(np.diff(flat, axis=0), axis=1) > 1e-4]]], d, color=c, roughness=.65).rotate(P.PI / 2, axis=P.RIGHT, about_point=P.ORIGIN).shift((0, LONG * .5 + at, 0)) for d, c, at in ((.018, "#27587a", .0), (.012, "#7d7263", -.018)))
    parts += [seat(.13, .3, .2), seat(.4, .24, .19), seat(.66, .22, .22), seat(.86, .2, .3)]
    for k, x in enumerate((-.3, -.18, -.06, .06, .18, .3)):  # boards on the floor
        t = np.linspace(.04, .9, 200)
        s = np.linspace(0, 1, 160)[:, None]
        hull = skin(t[None], s)
        deep = np.array([np.interp(abs(x) + .06, hull[:, j, 0], hull[:, j, 2], right=9) for j in range(len(t))])  # how high the hull is under its outer edge
        on = t[deep < FLOOR - .012]
        if len(on) < 40:
            continue
        parts.append(block(.108, float(np.ptp(on)) * LONG, .012, bevel=.003, **GREY[k % 4]).move_to((x, LONG * (.5 - on.mean()), FLOOR)))
    parts += both(rowlock)
    if oars:
        parts += [oar((.24, 1.15, .235), (.30, -1.2, .30)), oar((-.2, 1.2, .235), (-.33, -1.15, .30))]
    return P.Group(*parts)
