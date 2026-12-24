"""Why cats land on their feet: a silent film in five shots.

The cat is a rig in numpy (a bent, twisting body, four legs, a head, a tail) whose numbers, one set a
frame, feed surfaces drawn flat, in ink and cel shade. Its turn is not keyed: the two halves turn as
bodies without angular momentum must, each in proportion to the other's moment of inertia.
"""

import math

import numpy as np

import palladion as P
from palladion import Mobject
from palladion import expr as X
from palladion.core import Camera, Group, Path, Surface

FPS = 60
TAU, DEG = 2 * math.pi, math.pi / 180

# ---------------------------------------------------------------- colours
INK = "#2a1631"
FUR, FUR_DARK, CREAM, PINK = "#f58f38", "#c2521f", "#fff0d6", "#ff9c94"
EYE, WHITE = "#d9ee6a", "#ffffff"


def rgb(c):
    return np.array([int(c[i:i + 2], 16) for i in (1, 3, 5)]) / 255


def linear(c):
    c = rgb(c) if isinstance(c, str) else np.asarray(c)
    return np.where(c > 0.04045, ((c + 0.055) / 1.055) ** 2.4, c / 12.92)


def mix(a, b, k):
    a, b = (rgb(c) if isinstance(c, str) else np.asarray(c) for c in (a, b))
    c = a + (b - a) * k
    return "#" + "".join(f"{int(round(255 * float(v))):02x}" for v in np.clip(c, 0, 1))


# ---------------------------------------------------------------- numbers over time
def smooth(x):
    x = np.clip(x, 0, 1)
    return x * x * x * (x * (6 * x - 15) + 10)


def keys(t, *points, ease=smooth):
    """A value that rests at each (time, value) and eases from one to the next."""
    t = np.asarray(t, float)
    first = np.asarray(points[0][1], float)
    out = np.zeros(t.shape + first.shape) + first
    for (t0, a), (t1, b) in zip(points, points[1:]):
        k = ease((t - t0) / max(t1 - t0, 1e-9))
        k = k.reshape(k.shape + (1,) * first.ndim)
        out = np.where(t.reshape(k.shape) >= t0, np.asarray(a, float) + (np.asarray(b, float) - np.asarray(a, float)) * k, out)
    return out


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def dot(a, b):
    return (a * b).sum(-1, keepdims=True)


def quaternions(f, l, u):
    """(x, y, z, w) of the rotations whose columns are f, l, u, without a change of sign between frames."""
    m = np.stack([f, l, u], -1)
    out = []
    for r in m:
        w = r[0, 0] + r[1, 1] + r[2, 2]
        q = np.array([[r[0, 0] - r[1, 1] - r[2, 2], 0, 0, 0],
                      [r[1, 0] + r[0, 1], r[1, 1] - r[0, 0] - r[2, 2], 0, 0],
                      [r[2, 0] + r[0, 2], r[2, 1] + r[1, 2], r[2, 2] - r[0, 0] - r[1, 1], 0],
                      [r[2, 1] - r[1, 2], r[0, 2] - r[2, 0], r[1, 0] - r[0, 1], w]])
        q = np.linalg.eigh(q + np.tril(q, -1).T)[1][:, -1]
        out.append(-q if out and q @ out[-1] < 0 else q)
    return np.array(out)


# ---------------------------------------------------------------- the rig: from a few controls to every point
LENGTH, THICK, WIDE = 1.95, .47, .43
FRONT, HIND = .84, .16                   # where the legs join the body, of its length
LEGS = {"fn": (FRONT, 1), "ff": (FRONT, -1), "hn": (HIND, 1), "hf": (HIND, -1)}      # n: the side of the camera when it stands


class Rig:
    """The controls of a cat over the frames `t`, each a number or one a frame (see `defaults`), and from them the
    channels its surfaces read."""

    defaults = dict(at=(0., 0., 0.), pitch=0., yaw=0., length=LENGTH, bend=.06, bend_to=0., front=0., hind=0., head=0.,
                    look=.75, nod=0., neck=(.40, .40), tail=(150., 60., 40.), tail_roll=0., blink=0., pupil=1.,
                    gaze=(0., 0.), tuck_front=0., tuck_hind=0., swing_front=0., swing_hind=0., splay=.10, dark=1., alarm=0., upright=0.)

    def __init__(self, t, paws=None, **controls):
        self.t = np.atleast_1d(np.asarray(t, float))
        n = len(self.t)
        c = {**self.defaults, **controls}
        full = {k: np.broadcast_to(np.asarray(v, float), (n,) + np.shape(self.defaults[k])).copy() if np.ndim(v) == np.ndim(self.defaults[k])
                else np.asarray(v, float) for k, v in c.items()}
        self.c = full
        col = lambda k: full[k][:, None]  # noqa: E731
        th, ga = col("pitch") * DEG, col("yaw") * DEG
        zero = np.zeros_like(th)
        A = np.hstack([np.cos(th) * np.cos(ga), np.cos(th) * np.sin(ga), np.sin(th)])
        Cm = np.hstack([np.sin(ga), -np.cos(ga), zero])
        Dn = np.cross(A, Cm)
        self.A, self.Cm, self.Dn = A, Cm, Dn
        self.ch = ch = {"C": full["at"], "A": A, "Cm": Cm, "Dn": Dn, "L": full["length"], "be": full["bend"], "chi": full["bend_to"] * DEG,
                        "pf": full["front"] * DEG, "ph": full["hind"] * DEG, "blink": full["blink"], "pupil": full["pupil"],
                        "gy": full["gaze"][:, 0], "gz": full["gaze"][:, 1]}
        # the legs
        for name, (s, side) in LEGS.items():
            isfront = name[0] == "f"
            tuck, swing = (col("tuck_front"), col("swing_front")) if isfront else (col("tuck_hind"), col("swing_hind"))
            root, down, out, along = self.at_body(s, .55 if isfront else .45, side * (.50 if isfront else .55))
            reach = .98 - .52 * tuck
            sweep = swing + (.10 if isfront else -.06) * (1 - tuck) + (.30 if isfront else -.10) * tuck
            paw = root + down * reach + along * sweep + out * side * full["splay"][:, None]
            fold = (-.26 if isfront else .34) + (-.38 if isfront else .52) * tuck
            grip, facing = np.zeros((n, 1)), ()
            if paws and name in paws:                  # a paw that holds on to a place in the world, as far as `grip`
                place, grip, *facing = paws[name]
                grip = np.broadcast_to(np.asarray(grip, float).reshape(-1, 1), (n, 1))
                paw = paw + (np.asarray(place, float) - paw) * grip
            span = np.linalg.norm(paw - root, axis=1, keepdims=True)
            short = np.clip(1.08 - span, 0, .9)        # what the leg has to fold away
            knee = (root + paw) / 2 + along * (fold * (1 - grip) + grip * np.sign(fold) * (.10 + 1.05 * short)) + down * .06
            M = unit(np.cross(paw - root, knee - root) * np.sign(fold))
            sole = unit(unit(paw - knee) * (1 - grip) + grip * (facing[0] if facing else np.array([0, 0, -1.])))
            ahead = unit(along - sole * dot(along, sole))
            ch.update({name + "0": root, name + "1": knee, name + "2": paw, name + "M": M, name + "q": quaternions(ahead, np.cross(-sole, ahead), -sole)})
            other = self.at_body(s, 0, -side * .5)[0]
            ch[name + "k"] = np.abs(full["dark"]) * smooth(np.sign(full["dark"]) * (root - other)[:, 1] / .5 + .5)
            m = unit(knee - root)
            n1 = unit(np.cross(M, m))
            ch[name + "s"] = np.unwrap(np.arctan2(-M[:, 2], -n1[:, 2]))      # where the leg's underside is, round it
        # the head
        top, down, out, along = self.at_body(1., 0, 0)
        hr = col("head") * DEG
        up = -(Dn * np.cos(hr) + Cm * np.sin(hr))
        neck = full["neck"]
        blend = unit(-down + 1.0 * up)
        blend = np.where(np.linalg.norm(-down + up, axis=1, keepdims=True) < .4, -down, blend)
        H = self.at_body(.86, 0, 0)[0] + along * neck[:, :1] + blend * neck[:, 1:]
        look = col("look")
        F = unit(along * np.cos(look) + np.array([0, -1., 0]) * np.sin(look))
        U = unit(up - F * dot(up, F))
        if full["upright"].any():                       # it sits up, and looks where its belly points
            F, U = down, along
        F, U = (F * np.cos(q := col("nod") * DEG) + U * np.sin(q)), U * np.cos(q) - F * np.sin(q)
        ch.update(H=H, Hq=quaternions(F, np.cross(U, F), U), HF=F, HU=U, HL=np.cross(U, F))
        # the tail: a cubic curve from the rump; its angle at the root, how far it turns, and its wave
        root, down, out, along = self.at_body(.05, -.55, 0)
        a0, a1, a2 = (full["tail"][:, i:i + 1] * DEG for i in range(3))
        tr = col("tail_roll") * DEG
        side = unit(-down * np.cos(tr) + out * np.sin(tr))
        d = lambda a: along * np.cos(a) + side * np.sin(a)  # noqa: E731
        p1 = root + d(a0) * .62
        p2 = p1 + d(a0 + a1) * .72
        p3 = p2 + d(a0 + a1 + a2) * .66
        ch.update(T0=root - d(a0) * .15, T1=p1, T2=p2, T3=p3)

    def frame(self, s):
        """At the share `s` of the body: its axis' point, the axis' direction and the plane across it."""
        c = self.ch
        k = 2 * s - 1
        L, be, chi = c["L"][:, None], c["be"][:, None], c["chi"][:, None]
        E1 = self.Dn * np.cos(chi) + self.Cm * np.sin(chi)
        E2 = self.Cm * np.cos(chi) - self.Dn * np.sin(chi)
        mid = c["C"] + self.A * (L * k / 2) + E1 * be * (k * k - 1 / 3)
        T = unit(self.A * L / 2 + E1 * 2 * be * k)
        return mid, T, unit(E1 * L / 2 - self.A * 2 * be * k), E2

    def at_body(self, s, deep, side):
        """The point at `s`, `deep` towards the belly and `side` to the side (in the body's radii), and the directions
        of the belly, of that side and of the head there."""
        mid, T, N, B = self.frame(s)
        c = self.ch
        a = (c["ph"] + (c["pf"] - c["ph"]) * twist(s) - c["chi"])[:, None]
        down, out = N * np.cos(a) + B * np.sin(a), B * np.cos(a) - N * np.sin(a)
        r = float(girth(math.acos(np.clip(1 - 2 * s, -1, 1))))
        return mid + down * deep * THICK * r + out * side * WIDE * r, down, out, T


def twist(s):
    """How much of the front half's turn the body has at `s`: the waist takes the twist."""
    k = np.minimum(np.maximum((s - .24) / .52, 0.), 1.)
    return k * k * (3 - 2 * k)


def girth(eta):
    """The body's radius by the angle from rump to chest, 0 to pi."""
    s = (1 - np.cos(eta)) / 2
    return np.maximum(np.sin(eta), 1e-6) ** .72 * (1.0 - .13 * np.exp(-((s - .52) / .17) ** 2) + .05 * np.exp(-((s - .84) / .12) ** 2))


# ---------------------------------------------------------------- the cat's surfaces
def surface(fn, colour, samples, u=(0, 1), v=(0, 1), opacity=None, sided=False, key=None):
    s = Surface(fn, u_range=u, v_range=v, samples=samples, double_sided=not sided, domain="display", key=key)
    s.base_color = tuple(colour) if not isinstance(colour, str) else tuple(linear(colour))
    if opacity is not None:
        s.opacity = opacity
    return s


def cross(a, b):
    return a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]


def normal(v):
    n = X.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + 1e-12)
    return tuple(c / n for c in v)


def ball_mesh(radii, at=(0, 0, 0), sides=28, grow=0., inward=False, turn=None):
    a = np.linspace(0, math.pi, sides // 2 + 1)
    b = np.arange(sides) * TAU / sides
    d = np.stack([np.outer(np.sin(a), np.cos(b)), np.outer(np.sin(a), np.sin(b)), np.repeat(np.cos(a)[:, None], sides, 1)], -1).reshape(-1, 3)
    p = d * (np.asarray(radii, float) + grow)
    if turn is not None:
        p = p @ np.asarray(turn).T
    i, j = np.meshgrid(np.arange(len(a) - 1), np.arange(sides), indexing="ij")
    q = i * sides + j, i * sides + (j + 1) % sides
    tri = np.concatenate([np.stack([q[0], q[0] + sides, q[1] + sides], -1).reshape(-1, 3), np.stack([q[0], q[1] + sides, q[1]], -1).reshape(-1, 3)])
    x = p[tri]
    tri = tri[np.linalg.norm(np.cross(x[:, 1] - x[:, 0], x[:, 2] - x[:, 0]), axis=1) > 1e-10]
    return p + np.asarray(at, float), tri[:, ::-1] if inward else tri


def ear_mesh(side, grow=0., inner=False, inward=False):
    """A pointed shell, its hollow to the front."""
    h, w, d = (.41, .22, .10) if not inner else (.34, .145, .06)
    rows, sides = 9, 20
    pts = []
    for z in np.linspace(0, 1, rows):
        r = (1 - z) ** .8
        for b in np.arange(sides) * TAU / sides:
            pts.append(((d * r + grow * (1 - .8 * z)) * math.cos(b), (w * r + grow * (1 - .8 * z)) * math.sin(b), h * z + (grow * 1.5 if z == 1 else 0)))
    p = np.array(pts)
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(sides), indexing="ij")
    a, b = i * sides + j, i * sides + (j + 1) % sides
    tri = np.concatenate([np.stack([a, b, b + sides], -1).reshape(-1, 3), np.stack([a, b + sides, a + sides], -1).reshape(-1, 3)])
    x = p[tri]
    tri = tri[np.linalg.norm(np.cross(x[:, 1] - x[:, 0], x[:, 2] - x[:, 0]), axis=1) > 1e-10]
    if inner:
        p += (.062, 0, .015)
    lean, turn = -side * 20 * DEG, side * 26 * DEG
    R = np.array([[math.cos(turn), -math.sin(turn), 0], [math.sin(turn), math.cos(turn), 0], [0, 0, 1]]) @ \
        np.array([[1, 0, 0], [0, math.cos(lean), -math.sin(lean)], [0, math.sin(lean), math.cos(lean)]])
    return p @ R.T + (.0, side * .31, .30), tri[:, ::-1] if inward else tri


def tube_mesh(points, radius, sides=8):
    p = np.asarray(points, float)
    d = unit(np.gradient(p, axis=0))
    u = unit(np.cross(d, (0.12, .3, 1.)))
    w = np.cross(d, u)
    b = np.arange(sides) * TAU / sides
    r = np.broadcast_to(np.asarray(radius, float), (len(p),))
    v = (p[:, None] + r[:, None, None] * (np.cos(b)[None, :, None] * u[:, None] + np.sin(b)[None, :, None] * w[:, None])).reshape(-1, 3)
    i, j = np.meshgrid(np.arange(len(p) - 1), np.arange(sides), indexing="ij")
    q, k = i * sides + j, i * sides + (j + 1) % sides
    return v, np.concatenate([np.stack([q, k, k + sides], -1).reshape(-1, 3), np.stack([q, k + sides, q + sides], -1).reshape(-1, 3)])


def mesh(shape, colour, *, sided=False, opacity=None):
    p, tri = shape
    s = Surface(positions=p, indices=tri, double_sided=not sided, domain="display")
    s.base_color = tuple(linear(colour)) if isinstance(colour, str) else tuple(colour)
    if opacity is not None:
        s.opacity = opacity
    return s


SKULL = np.array([.47, .54, .45])
LINE = .032                                # the ink line's width


def on_skull(lon, lat, grow=.01):
    """A point of the skull by its longitude from the nose and its height, in degrees."""
    a, b = lon * DEG, lat * DEG
    return (SKULL + grow) * np.array([math.cos(b) * math.cos(a), math.cos(b) * math.sin(a), math.sin(b)])


def marking(line, width):
    """A strip lying on the skull along a line of (longitude, latitude), widest in its middle."""
    line = np.array(line, float)
    k = np.linspace(0, 1, 12)
    lon, lat = (np.interp(k, np.linspace(0, 1, len(line)), line[:, i]) for i in (0, 1))
    d = unit(np.stack([np.gradient(lon), np.gradient(lat)], -1))
    w = width * np.sin(math.pi * np.clip(k * .9 + .1, 0, 1)) ** .7
    left, right = ([on_skull(a - s * e[1] * q, b + s * e[0] * q, .016) for a, b, e, q in zip(lon, lat, d, w)] for s in (1, -1))
    p = np.array(left + right)
    i = np.arange(len(k) - 1)
    return p, np.concatenate([np.stack([i, i + len(k), i + len(k) + 1], -1), np.stack([i, i + len(k) + 1, i + 1], -1)])


TABBY = dict(fur=FUR, stripe=FUR_DARK, pale=CREAM, pink=PINK, eye=EYE, nose="#e8636b", whisker="#fff7ea")
TOY = dict(fur="#8ea0cc", stripe="#6474ab", pale="#dbe3f6", pink="#b7c2e4", eye="#f3f5fc", nose="#6474ab", whisker="#dbe3f6")


def head_nodes(ch, tint, pal):
    """The head's parts in its own axes: x to the nose, z up."""
    FUR, FUR_DARK, CREAM, PINK, EYE = (pal[k] for k in ("fur", "stripe", "pale", "pink", "eye"))
    out = [mesh(ball_mesh(SKULL), tint(FUR)), mesh(ball_mesh(SKULL, grow=LINE, inward=True), INK, sided=True)]
    for s in (1, -1):
        out += [mesh(ear_mesh(s), tint(FUR)), mesh(ear_mesh(s, inner=True), PINK), mesh(ear_mesh(s, grow=LINE, inward=True), INK, sided=True)]
        out += [mesh(ball_mesh((.16, .175, .135), (.385, s * .115, -.165)), CREAM)]
        out += [mesh(marking([(s * 88, 2), (s * 62, -4), (s * 50, -9)], 4.), tint(FUR_DARK)), mesh(marking([(s * 96, -20), (s * 70, -24), (s * 56, -25)], 3.6), tint(FUR_DARK)),
                mesh(marking([(s * 17, 74), (s * 15, 52), (s * 9, 40)], 4.4), tint(FUR_DARK))]
        for dz, a in ((.05, 10), (0., -2), (-.05, -14)):
            k = np.linspace(0, 1, 7)[:, None]
            tip = np.array([.36, s * .82, -.13 + dz * 3.2])
            out.append(mesh(tube_mesh(np.array([.45, s * .2, -.18 + dz]) * (1 - k) + tip * k + np.array([0, 0, .06]) * (k * (1 - k) * 4), np.linspace(.011, .004, 7), 6), pal["whisker"]))
        # an eye: an amber disc in an ink rim, on the skull's face; it closes along its own height
        spot = on_skull(s * 27, 7, -.02)
        f = unit(spot / SKULL ** 2)
        l = unit(np.cross((0, 0, 1.), f))
        turn = np.stack([f, l, np.cross(f, l)], -1)
        q = quaternions(f[None], l[None], np.cross(f, l)[None])[0]
        eye = Group(mesh(ball_mesh((.03, .148, .165)), INK), mesh(ball_mesh((.05, .124, .141)), EYE))
        pupil = Group(mesh(ball_mesh((.052, .074, .108), sides=20), INK), mesh(ball_mesh((.020, .030, .034), (.044, -.035, .055), sides=14), WHITE),
                      mesh(ball_mesh((.014, .014, .016), (.046, .03, -.05), sides=10), WHITE))
        pupil.translation = (.012, ch["gy"], ch["gz"])
        pupil.scale = (1, ch["pupil"], .55 + .45 * ch["pupil"])
        eye.add(pupil)
        eye.translation, eye.rotation = tuple(spot), tuple(q)
        eye.scale = (1, 1, 1 - .9 * ch["blink"])
        out.append(eye)
    out += [mesh(marking([(0, 82), (0, 58), (0, 38)], 4.2), tint(FUR_DARK)),
            mesh(ball_mesh((.12, .12, .09), (.36, 0, -.27)), CREAM), mesh(ball_mesh((.055, .07, .045), (.515, 0, -.085), sides=16), pal["nose"]),
            ]
    for s in (1, -1):                       # the mouth
        k = np.linspace(0, 1, 9)
        y = s * .115 * k
        out.append(mesh(tube_mesh(np.stack([.545 - .05 * k ** 2, y, -.165 - .075 * np.sin(math.pi * k * .8)], -1), .0105, 6), INK))
    return out


def cat(rig, tint_hind=None, tint_front=None, shade=.20, name="cat", detail=1.0, pal=TABBY):
    """The nodes that draw a rig. With one frame it stands still and is all constants."""
    FUR, FUR_DARK, CREAM, PINK = (pal[k] for k in ("fur", "stripe", "pale", "pink"))
    n = len(rig.t)
    if n > 1:
        lo, hi = float(rig.t[0]), float(rig.t[-1])
        now = X.time()

    def channel(key):
        v = rig.ch[key]
        w = v.reshape(n, -1)
        if n == 1 or np.ptp(w, axis=0).max() < 1e-7:
            out = tuple(float(x) for x in w[0])
        else:
            table = X.SampledTable(lo, hi, w)
            out = tuple(P.ValueTracker(X.sampled(table, now, i)).value for i in range(w.shape[1]))
        return out if v.ndim > 1 else out[0]

    c = {k: channel(k) for k in rig.ch}
    plain = lambda colour: tuple(linear(colour))  # noqa: E731

    def tinted(to):
        """A colour of the fur on its way to another hue, by `to` = (hue, how far)."""
        if to is None:
            return plain
        hue, far = to
        return lambda colour: tuple(a + (b - a) * far for a, b in zip(linear(colour), linear(hue(colour))))
    hind, front = tinted(tint_hind), tinted(tint_front)
    q = lambda k: max(5, int(round(k * detail)))  # noqa: E731
    out = []

    # ---- the body
    C, A, Cm, Dn, L, be, chi, pf, ph = (c[k] for k in ("C", "A", "Cm", "Dn", "L", "be", "chi", "pf", "ph"))
    c1, s1 = X.cos(chi), X.sin(chi)
    E1, E2 = tuple(d * c1 + m * s1 for d, m in zip(Dn, Cm)), tuple(m * c1 - d * s1 for d, m in zip(Dn, Cm))

    def body(eta, theta, grow=0., world=False):
        """The point at `eta` from rump to chest and `theta` round from the belly (or from below, `world`)."""
        k = -X.cos(eta)
        s = (k + 1) / 2
        roll = ph + (pf - ph) * twist(s) - chi
        if world:
            theta = theta - roll - chi
        n2 = X.sqrt(L * L / 4 + 4 * be * be * k * k)
        N = tuple((e * L / 2 - a * 2 * be * k) / n2 for e, a in zip(E1, A))
        T = tuple((a * L / 2 + e * 2 * be * k) / n2 for e, a in zip(E1, A))
        r = girth(eta)
        a, b = (THICK * r + grow) * X.cos(theta), (WIDE * r + grow) * X.sin(theta)
        x, y = a * X.cos(roll) - b * X.sin(roll), a * X.sin(roll) + b * X.cos(roll)
        return tuple(C[i] + A[i] * L * k / 2 + E1[i] * be * (k * k - 1 / 3) + N[i] * x + E2[i] * y + T[i] * grow * k for i in range(3))

    half = math.pi / 2
    around = lambda g: (lambda u, v: body(math.pi * u, TAU * v, g))  # noqa: E731
    out += [surface(around(0), hind(FUR), (q(33), q(49)), u=(0, .5)), surface(around(0), front(FUR), (q(33), q(49)), u=(.5, 1)),
            surface(lambda u, v: body(math.pi * u, -TAU * v, LINE), INK, (q(57), q(41)), sided=True)]
    # the pale belly, as one leaf
    leaf = lambda lo, hi, w, g: (lambda u, v: body(math.pi * (lo + (hi - lo) * u), (v - .5) * w * X.sqrt(X.maximum(1 - (2 * u - 1) ** 4, 0.)), g))  # noqa: E731
    out.append(surface(leaf(.10, .93, 118 * DEG, .008), CREAM, (q(41), q(17))))
    # stripes over the back
    for at, wide, span in ((.20, .034, 190), (.31, .030, 215), (.415, .027, 200), (.52, .026, 215), (.625, .027, 200), (.73, .030, 190)):
        colour = (hind if at < .5 else front)(FUR_DARK)
        out.append(surface(lambda u, v, at=at, wide=wide, span=span: body(math.pi * (at + wide * (2 * u - 1) * (1 - (2 * v - 1) ** 2) * (1 + .5 * (1 - (2 * v - 1) ** 2))),
                                                                          math.pi + (v - .5) * span * DEG, .010), colour, (5, q(25))))
    if shade:
        out.append(surface(lambda u, v: body(math.pi * (.03 + .94 * u), (v - .5) * 150 * DEG * X.sqrt(X.maximum(1 - (2 * u - 1) ** 6, 0.)) + 8 * DEG, .017, world=True),
                           INK, (q(41), q(17)), opacity=shade))

    # ---- the legs
    for name_, (_, side) in LEGS.items():
        tint = front if name_[0] == "f" else hind
        p0, p1, p2, M, dark, under = (c[name_ + k] for k in "012Mks")
        big, small = (.205, .125) if name_[0] == "f" else (.29, .125)

        def leg(u, v, grow=0., p0=p0, p1=p1, p2=p2, M=M, big=big, small=small):
            w = 1 - u
            pt = tuple(a * w * w + 2 * b * u * w + d * u * u for a, b, d in zip(p0, p1, p2))
            T = normal(tuple((b - a) * w + (d - b) * u for a, b, d in zip(p0, p1, p2)))
            N1 = cross(M, T)
            r = (small + (big - small) * (w * w)) * X.sqrt(X.maximum(1 - X.maximum(1 - u / .2, 0.) ** 2, 1e-6)) + grow
            return tuple(o + r * (X.cos(v) * n1 + X.sin(v) * m) for o, n1, m in zip(pt, N1, M))
        dimmed = lambda col, dark=dark: tuple(a * (1 - k * dark) for a, k in zip(col, (.36, .48, .30)))  # noqa: E731
        out += [surface(lambda u, v, leg=leg: leg(u, -TAU * v), dimmed(tint(FUR)), (q(23), q(21)), u=(0, .70)),
                surface(lambda u, v, leg=leg: leg(u, TAU * v), dimmed(linear(CREAM)), (q(9), q(21)), u=(.70, 1)),
                surface(lambda u, v, leg=leg: leg(u, TAU * v, LINE), INK, (q(23), q(17)), sided=True)]
        if shade:
            out.append(surface(lambda u, v, leg=leg, under=under: leg(u, under + (v - .5) * 140 * DEG, .010), INK, (q(15), q(9)), u=(.12, 1), opacity=shade))
        paw = Group(mesh(ball_mesh((.185, .155, .115), (.045, 0, .015), 22), dimmed(linear(CREAM))),
                    mesh(ball_mesh((.185, .155, .115), (.045, 0, .015), 18, grow=LINE, inward=True), INK, sided=True),
                    *(mesh(tube_mesh([(.175 + .04 * (1 - j / 3) - .02, y, .10 - .045 * j) for j in range(4)], .009, 6), INK) for y in (-.045, .045)),
                    mesh(ball_mesh((.055, .062, .03), (.0, 0, -.088), 12), PINK),
                    *(mesh(ball_mesh((.027, .025, .022), (.105, y, -.082 + abs(y) * .1), 10), PINK) for y in (-.075, 0, .075)))
        paw.translation, paw.rotation = p2, c[name_ + "q"]
        out.append(paw)

    # ---- the tail
    T0, T1, T2, T3 = (c[f"T{i}"] for i in range(4))

    def tail(u, v, grow=0.):
        w = 1 - u
        pt = tuple(a * w ** 3 + 3 * b * w * w * u + 3 * d * w * u * u + e * u ** 3 for a, b, d, e in zip(T0, T1, T2, T3))
        T = normal(tuple((b - a) * w * w + 2 * (d - b) * w * u + (e - d) * u * u for a, b, d, e in zip(T0, T1, T2, T3)))
        N1 = normal(cross(T, tuple(m + .02 * a for m, a in zip(Cm, A))))
        N2 = cross(T, N1)
        r = (.105 - .012 * u) * X.sqrt(X.maximum(1 - u ** 14, 0.)) + grow
        return tuple(o + r * (X.cos(v) * a + X.sin(v) * b) + t * grow * u ** 14 for o, a, b, t in zip(pt, N1, N2, T))
    for lo, hi, colour in ((0, .34, FUR), (.34, .41, FUR_DARK), (.41, .52, FUR), (.52, .59, FUR_DARK), (.59, .70, FUR), (.70, .77, FUR_DARK), (.77, .86, FUR), (.86, 1, FUR_DARK)):
        out.append(surface(lambda u, v: tail(u, TAU * v), hind(colour), (q(5 + 28 * (hi - lo)), q(17)), u=(lo, hi)))
    out.append(surface(lambda u, v: tail(u, TAU * v, LINE), INK, (q(41), q(13)), sided=True))

    # ---- the head
    head = Group(*head_nodes(c, front, pal))
    head.translation, head.rotation = c["H"], c["Hq"]
    out.append(head)
    if shade:
        H, F, U, S = c["H"], c["HF"], c["HU"], c["HL"]

        def cap(u, v):
            a, b = 74 * DEG * u, TAU * v
            d = X.sin(a) * X.cos(b), X.sin(a) * X.sin(b), -X.cos(a)
            loc = [sum(p * m for p, m in zip(d, ax)) * (r + .009) for ax, r in zip((F, S, U), SKULL)]
            return tuple(H[i] + F[i] * loc[0] + S[i] * loc[1] + U[i] * loc[2] for i in range(3))
        out.append(surface(cap, INK, (q(13), q(33)), opacity=shade))
    return [Group(*out, key=name)]


# ---------------------------------------------------------------- the camera
def camera(eye, look, fov=30.):
    """A camera at `eye` (numbers or expressions) that looks along +y, turned a little by `look` = (yaw, pitch) degrees."""
    cam = Camera(key="camera")
    cam.vertical_fov = fov * DEG
    cam.translation = tuple(eye)
    a, b = look[0] * DEG / 2, (90 + look[1]) * DEG / 2
    cam.rotation = (X.cos(a) * X.sin(b), X.sin(a) * X.sin(b), X.sin(a) * X.cos(b), X.cos(a) * X.cos(b))
    return cam


# ---------------------------------------------------------------- drawing on cards that stand in the world

def polygon(points):
    p = [tuple(q) for q in points]
    return [0] + [1] * (len(p) - 1) + [4], p


def curve(points, closed=True, pull=1 / 6):
    """A smooth line through points."""
    p = np.asarray(points, float)
    n = len(p)
    at = (lambda i: p[i % n]) if closed else (lambda i: p[min(max(i, 0), n - 1)])
    verbs, out = [0], [tuple(p[0])]
    for i in range(n if closed else n - 1):
        a, b, c, d = at(i - 1), at(i), at(i + 1), at(i + 2)
        verbs.append(3)
        out += [tuple(b + (c - a) * pull), tuple(c - (d - b) * pull), tuple(c)]
    return (verbs + [4] if closed else verbs), out


def ellipse(x, y, rx, ry=None, angle=0.):
    ry = rx if ry is None else ry
    a = np.arange(8) * TAU / 8
    p = np.stack([rx * np.cos(a), ry * np.sin(a)], -1)
    c, s = math.cos(angle), math.sin(angle)
    return curve(p @ np.array([[c, s], [-s, c]]) + (x, y), pull=.18755)


def rect(x0, y0, x1, y1):
    return polygon([(x0, y0), (x1, y0), (x1, y1), (x0, y1)])


def flat(part, steps=8):
    """An outline as the corners of a polygon."""
    verbs, pts = part
    out, i = [], 0
    for v in verbs:
        if v in (0, 1):
            out.append(np.array(pts[i], float)); i += 1  # noqa: E702
        elif v == 3:
            a, (b, c, d) = out[-1], (np.array(q, float) for q in pts[i:i + 3])
            out += [a * (1 - k) ** 3 + 3 * b * k * (1 - k) ** 2 + 3 * c * k * k * (1 - k) + d * k ** 3 for k in np.linspace(0, 1, steps + 1)[1:]]
            i += 3
    p = np.array(out)
    keep = np.linalg.norm(p - np.roll(p, 1, 0), axis=1) > 1e-6
    return p[keep]


def grown(part, by):
    """The outline moved outwards: an ink line is this shape under the coloured one (a card takes fills only)."""
    p = flat(part)
    area = (p[:, 0] * np.roll(p[:, 1], -1) - p[:, 1] * np.roll(p[:, 0], -1)).sum()
    d = unit(np.roll(p, -1, 0) - p) * np.sign(area)
    n = np.stack([d[:, 1], -d[:, 0]], -1)
    m = n + np.roll(n, 1, 0)
    m = m / np.maximum((m * m).sum(-1, keepdims=True) / 2, .35)
    return polygon(p + m * by)


def draw(parts, fill, opacity=1.):
    """One path of one or more outlines."""
    parts = [parts] if isinstance(parts, tuple) else parts
    p = Path(np.array([v for q in parts for v in q[0]], np.uint8), np.array([x for q in parts for x in q[1]], float))
    p.fill_color, p.fill_opacity, p.stroke_opacity = tuple(rgb(fill)) if isinstance(fill, str) else tuple(fill), opacity, 0
    return p


def inked(part, fill, line=INK, width=.03):
    return [draw(grown(part, width), line), draw(part, fill)]


UPRIGHT = (math.sqrt(.5), 0., 0., math.sqrt(.5))


def card(depth, *nodes, at=(0., 0.), key=None):
    """2D drawing that stands upright in the world at `depth`, its y the world's height."""
    g = Group(*nodes, embedding="planar_in_world", domain="display", key=key)
    g.rotation, g.translation = UPRIGHT, (at[0], depth, at[1])
    return g


def turned(nodes, at=(0., 0.), angle=0., scale=1.):
    g = Group(*nodes)
    g.translation, g.angle, g.scale = (at[0], at[1], 0.), angle, scale if isinstance(scale, tuple) else (scale, scale, 1.)
    return g


def glow(x, y, radius, colour, strength, steps=16, core=0.):
    """A soft light that falls away to nothing: discs of a little opacity, one over another."""
    k = np.arange(steps) / steps
    level = strength * (np.arange(1, steps + 1) / steps) ** 2.2            # the light inside each disc, from the outermost
    alpha = 1 - (1 - level) / np.concatenate([[1.], 1 - level[:-1]])
    return [draw(ellipse(x, y, core + (radius - core) * (1 - q)), colour, float(a)) for q, a in zip(k, alpha)]


def gradient(stops, k):
    at, colours = zip(*stops)
    c = np.array([rgb(q) for q in colours])
    return tuple(np.interp(k, at, c[:, i]) for i in range(3))


def tracks(t, values):
    """Expressions that follow a table of values, one row a frame."""
    v = np.asarray(values, float)
    v = v.reshape(len(v), -1)
    table = X.SampledTable(float(t[0]), float(t[-1]), v)
    return tuple(P.ValueTracker(X.sampled(table, X.time(), i)).value for i in range(v.shape[1]))


# ---------------------------------------------------------------- the garden by moonlight
BRANCH = 9.0                               # its height over the grass; the fall from under it takes half a second
SKY = ((0, "#0f1440"), (.30, "#222766"), (.52, "#48408f"), (.68, "#8a5a9e"), (.80, "#d98294"), (1, "#f6b48a"))
MOON = "#ffeec4"


def ridge(x0, x1, base, height, n, seed, floor=-30):
    r = np.random.default_rng(seed)
    x = np.linspace(x0, x1, n)
    z = base + height * (np.sin(x * .061 + seed) * .5 + np.sin(x * .023 + 2 * seed) * .6 + r.uniform(-.18, .18, n))
    verbs, pts = curve(np.stack([x, z], -1), closed=False)
    return verbs + [1, 1, 4], pts + [(x1, floor), (x0, floor)]


def fir(x, z, h):
    w = h * .30
    return [polygon([(x - w * a, z + h * b), (x + w * a, z + h * b), (x, z + h * c)]) for a, b, c in ((1, 0, .5), (.78, .26, .74), (.52, .52, 1.))] + [rect(x - .06 * h, z - .2 * h, x + .06 * h, z + .1)]


def house(x, z, w, h, seed):
    """Its walls, its roof and its lit windows."""
    r = np.random.default_rng(seed)
    walls = [rect(x - w / 2, z - 3, x + w / 2, z + h), rect(x + w * .20, z + h, x + w * .32, z + h + w * .42)]
    roof = polygon([(x - w * .60, z + h - .05), (x + w * .60, z + h - .05), (x + w * .12, z + h + w * .45), (x - w * .12, z + h + w * .45)])
    panes, dark = [], []
    for i in range(2):
        for j in range(2):
            a, b = x + (i - .5) * w * .46, z + h * (.20 + .42 * j)
            for dx in (-1, 1):
                for dz in (0, 1):
                    (panes if r.random() < .8 or (i + j) % 2 == 0 else dark).append(rect(a + dx * w * .055 - w * .045, b + dz * h * .125, a + dx * w * .055 + w * .045, b + dz * h * .125 + h * .10))
    return walls, roof, panes, dark


def leaf(length, width):
    return curve([(0, 0), (length * .28, width * .5), (length * .68, width * .42), (length, 0), (length * .68, -width * .42), (length * .28, -width * .5)])


def leaves(depth, places, colour, vein, key, sway=.06, line=INK):
    """Leaves on a card, each (x, z, length, angle in degrees), stirring."""
    out = []
    for i, (x, z, size, a) in enumerate(places):
        shape, w = leaf(size, size * .52), size * .035
        g = turned([*inked(shape, colour if i % 3 else mix(colour, vein, .28), line, w * .9), draw(polygon([(0, -w * .6), (size * .84, 0), (0, w * .6)]), vein)], (x, z), a * DEG + sway * X.sin(1.3 * X.time() + 1.7 * i))
        out.append(g)
    return card(depth, *out, key=key)


def garden(ground=True, near=True, tree=True, low=True, moon=(3.0, 15.5)):
    """Everything that stands still or stirs behind and before the cat, far to near."""
    t = X.time()
    out = []
    # sky: bands too narrow to see
    bands, low, high = 90, -12., 48.
    k = np.linspace(0, 1, bands + 1)
    sky = [draw(rect(-70, low + (high - low) * a, 70, low + (high - low) * b + .12), gradient(SKY, 1 - (a + b) / 2)) for a, b in zip(k, k[1:])]
    out.append(card(92, *sky, key="sky"))
    r = np.random.default_rng(11)
    for g in range(4):
        stars = [ellipse(x, 12 + 36 * z ** .8, s) for x, z, s in zip(r.uniform(-58, 58, 34), r.uniform(0, 1, 34), r.uniform(.05, .17, 34))]
        p = draw(stars, "#fff4dc")
        p.fill_opacity = .62 + .34 * X.sin((1.1 + .35 * g) * t + 1.9 * g)
        out.append(card(90, p, key=f"stars{g}"))
    mx, mz = moon
    disc = [draw(ellipse(mx, mz, 9.6), MOON)]
    for x, z, s in ((-3.6, 3.0, 2.1), (2.2, 4.6, 1.2), (4.1, -.8, 1.7), (-1.2, -3.9, 2.4), (-5.6, -2.2, 1.0), (1.4, .7, .8), (4.0, -5.0, 1.0), (-.8, 6.8, .9)):
        disc += [draw(ellipse(mx + x, mz + z, s), "#f3d79f"), draw(ellipse(mx + x + s * .10, mz + z - s * .12, s * .84), "#f9e3b2")]
    out.append(card(86, *glow(mx, mz, 27, "#ffd9a8", .55, 34, core=9.4), *disc, key="moon"))
    for i, (x, z, w, a, v) in enumerate(((-26, 25, 13, .30, .22), (24, 8.5, 15, .34, -.16), (-14, 10.5, 12, .24, .14), (34, 30, 10, .22, .2))):
        puff = [ellipse(x - w * .30, z + .1, w * .30, w * .055), ellipse(x + w * .22, z, w * .36, w * .05), ellipse(x, z + w * .035, w * .26, w * .07)]
        c = card(78, draw(puff, "#d9b7d8", a), key=f"cloud{i}")
        c.translation = (v * t, 78, 0)
        out.append(c)
    # hills, one paler than the next
    out.append(card(66, draw(ridge(-60, 60, 3.4, 3.4, 26, 3), "#6a5aa3"), key="hills3"))
    out.append(card(54, draw(ridge(-54, 54, 1.0, 2.6, 26, 8), "#4d4a92"), key="hills2"))
    trees = [q for x, h in zip(r.uniform(-34, 34, 30), r.uniform(2.0, 3.8, 30)) for q in fir(x, .4 + .8 * math.sin(x * .2), h)]
    out.append(card(42, draw(ridge(-44, 44, .4, 1.2, 26, 5), "#37397e"), draw(trees, "#37397e"), key="hills1"))
    # the village
    walls, roofs, panes, dark, lit = [], [], [], [], []
    for i, (x, w, h) in enumerate(((-15.5, 4.0, 2.7), (-10.0, 3.4, 3.5), (-4.9, 4.2, 2.5), (3.6, 3.6, 2.6), (8.6, 4.4, 3.4), (14.6, 3.8, 2.7))):
        a, b, c, d = house(x, -.2, w, h, i + 2)
        walls += a; roofs.append(b); panes += c; dark += d  # noqa: E702
        lit += [(x + (k_ - .5) * w * .46, -.2 + h * (.25 + .42 * j)) for k_ in range(2) for j in range(2)]
    out.append(card(26, draw(walls, "#333372"), draw(roofs, "#272659"), draw(panes, "#ffc65c"), draw(dark, "#23224f"), key="village"))
    out.append(card(25.8, *[g for x, z in lit for g in glow(x, z, 1.5, "#ff9f5a", .15, 9)], key="village.light"))
    bush = [ellipse(x, -.3 + .1 * math.sin(3 * x), 1.5, 1.3 + .4 * math.sin(1.7 * x)) for x in np.arange(-18, 27, 1.55)]
    out.append(card(15, draw([(v, [(a, b + .13) for a, b in q]) for v, q in bush], "#3a4a94"), draw(bush, "#2a3575"), key="hedge"))
    if ground:
        g = Surface(positions=[(-60, -14, 0), (60, -14, 0), (60, 60, 0), (-60, 60, 0)], indices=[(0, 1, 2), (0, 2, 3)], double_sided=True, domain="display")
        g.base_color = tuple(linear("#1f3a63"))
        out.append(g)
        for x, y, a, b, c in ((-9, 20.5, 14, 2.2, "#25487a"), (11, 19.5, 13, 2.0, "#25487a"), (2, 9.5, 17, 2.6, "#23457a"), (-8, 5.2, 10, 1.3, "#265084"), (8.5, 4.2, 9, 1.2, "#265084"), (1.5, -.3, 12, 1.5, "#2a5b8c")):
            out.append(shadow(x, y, 0., a, b, c, 1., .01))
        for i, (y, c) in enumerate(((11, "#2a5082"), (7, "#27517d"), (3.4, "#2c5f88"))):
            x = np.sort(np.random.default_rng(i + 3).uniform(-16, 16, 120))
            blades = [polygon([(a - .07, -.02), (a + .07, -.02), (a + .10 * math.sin(9 * a), .28 + .20 * math.sin(5 * a) ** 2)]) for a in x]
            out.append(card(y, draw(blades, c), key=f"grass{i}"))
    if tree:
        out += tree_nodes(low)
    if near:
        out.append(leaves(-6.5, [(-6.1, BRANCH + 2.9, 1.5, -58), (-5.3, BRANCH + 3.1, 1.4, -95), (-6.0, BRANCH + 1.9, 1.2, -28), (-4.5, BRANCH + 3.2, 1.1, -70),
                                 (5.6, BRANCH + 3.0, 1.4, -128), (4.8, BRANCH + 3.2, 1.1, -100), (5.9, BRANCH + 2.2, 1.1, -160)], "#171a45", "#23275c", "leaves.near", .05, line="#171a45"))
    return out


def bark(u):
    """The branch's axis and radius by its length from the trunk, 0 to 1."""
    x = -8.8 + 14.0 * u
    return np.array([x, 0 * x, BRANCH + .10 * np.sin(1.1 * x) * np.exp(-((x - .5) / 9) ** 4)]), .27 - .17 * u ** 1.6 + .30 * np.exp(-((x + 8.8) / 1.0) ** 2)


def tube_nodes(points, radii, colour, line=LINE * 1.15, light=None, sides=20):
    p, r = np.asarray(points, float), np.asarray(radii, float)
    v, tri = tube_mesh(p, r, sides)
    hull, tri2 = tube_mesh(p, r + line, sides)
    out = [mesh((v, tri), colour), mesh((hull, tri2[:, ::-1]), INK, sided=True)]
    if light:
        d = unit(np.gradient(p, axis=0))
        side = unit(np.cross(d, (0, 0, 1.)) * np.sign(1.))
        up = np.cross(side, d)
        b = np.linspace(20, 88, 8) * DEG
        face = np.where((side @ np.array([0, -1., 0]))[:, None] > 0, 1., -1.) * side
        q = (p[:, None] + (r + .012)[:, None, None] * (np.cos(b)[None, :, None] * face[:, None] + np.sin(b)[None, :, None] * up[:, None])).reshape(-1, 3)
        i, j = np.meshgrid(np.arange(len(p) - 1), np.arange(7), indexing="ij")
        a = i * 8 + j
        out.append(mesh((q, np.concatenate([np.stack([a, a + 1, a + 9], -1).reshape(-1, 3), np.stack([a, a + 9, a + 8], -1).reshape(-1, 3)])), light))
    return out


def tree_nodes(low=True):
    u = np.linspace(0, 1, 60)
    axis, radius = bark(u)
    WOOD, LIGHT = "#6d4468", "#946086"
    out_end = [mesh(ball_mesh((.11, .102, .102), axis[:, -1], 14), WOOD), mesh(ball_mesh((.11, .102, .102), axis[:, -1], 14, grow=LINE * 1.15, inward=True), INK, sided=True)]
    z = np.linspace(-.6, 16, 40)
    trunk = np.stack([-8.7 + .25 * np.sin(z * .5), 0 * z + .3, z], -1)
    out = out_end + tube_nodes(axis.T, radius, WOOD, light=LIGHT) + tube_nodes(trunk, .95 + .5 * np.exp(-z / .9), WOOD)
    for z0, long, a, w in ((10.4, .9, 40, 5), (11.6, .7, 62, 4), (7.6, 1.0, 55, 5), (6.3, .8, 30, 5), (5.0, 1.1, 60, 4), (12.6, .8, 35, 4), (3.4, .9, 42, 5), (2.0, .8, 64, 4)):
        k, q = np.linspace(0, 1, 9), []
        for e in (-1, 1):
            zz, aa = z0 + long * k, (a + e * w * np.sin(math.pi * k) ** .8) * DEG
            rr = np.interp(zz, z, .95 + .5 * np.exp(-z / .9)) + .012
            q.append(np.stack([np.interp(zz, z, trunk[:, 0]) + rr * np.cos(aa), .3 - rr * np.sin(aa), zz], -1))
        i = np.arange(8)
        out.append(mesh((np.concatenate(q), np.concatenate([np.stack([i, i + 9, i + 10], -1), np.stack([i, i + 10, i + 1], -1)])), "#54324f"))
    for x, dx, dz, r in ((3.1, 1.1, .95, .07), (4.4, 1.3, -.55, .055), (-4.4, .8, 1.3, .08), (5.1, 1.1, .5, .05)):
        if dz < 0 and not low:
            continue
        base = bark((x + 8.8) / 14)[0]
        k = np.linspace(0, 1, 9)
        out += tube_nodes(np.stack([base[0] + dx * k, 0 * k + .02, base[2] + dz * k + .15 * np.sin(math.pi * k)], -1), r * (1 - .6 * k), WOOD, sides=10)
    LEAF, VEIN = "#2f7f86", "#59b3a4"
    out.append(leaves(-.12, [q for q in [(4.1, BRANCH + .92, .62, 62), (4.2, BRANCH + .95, .55, 5), (3.8, BRANCH + .75, .5, 118), (5.6, BRANCH - .42, .6, -40), (5.7, BRANCH - .35, .5, 8),
                             (5.25, BRANCH - .28, .5, -95), (6.1, BRANCH + .55, .62, 30), (6.15, BRANCH + .5, .55, -22), (5.7, BRANCH + .42, .5, 88), (-3.6, BRANCH + 1.4, .6, 70),
                             (-3.7, BRANCH + 1.35, .6, 15), (-3.95, BRANCH + 1.0, .5, 130), (-1.9, BRANCH - .2, .42, -70), (-5.9, BRANCH - .22, .5, -100), (-6.1, BRANCH - .2, .42, -60)] if low or q[0] < 4.5 or q[1] > BRANCH], LEAF, VEIN, "leaves"))
    return out


# ---------------------------------------------------------------- the turn: two halves, and no spin to begin with
G = 55.0                                    # the fall in this drawing's units: 9.8 m/s^2 where a cat's trunk is 35 cm long
STRETCHED = 9.0                             # a half with its legs out is this much harder to turn than with them in


def righting(p, lap=.05):
    """The controls of the turn by its progress, 0 to 1. Only the legs and the twist of the waist are chosen, each step
    starting `lap` before the last is over. How far each half turns follows: their angular momenta, (moment of inertia) x
    (turning speed), always add up to nothing."""
    fine = np.linspace(0, 1, 4001)
    tuck_f = keys(fine, (0, .25), (.13, 1.), (.46 - lap, 1.), (.56, .0))
    tuck_h = keys(fine, (0, .25), (.13, 0.), (.46 - lap, 0.), (.56, 1.), (.90 - lap, 1.), (.99, 0.))
    twist_ = keys(fine, (.13 - lap, 0.), (.46, 1.), (.56 - lap, 1.), (.90, 0.))
    I_f, I_h = (1 + (STRETCHED - 1) * (1 - q) for q in (tuck_f, tuck_h))
    d = np.diff(twist_, prepend=0.)
    front, hind = np.cumsum(d * I_h / (I_f + I_h)), np.cumsum(-d * I_f / (I_f + I_h))
    scale = 180 / front[-1]                 # as much twist as brings half a turn
    at = lambda v: np.interp(p, fine, v)  # noqa: E731
    return dict(front=180 - scale * at(front), hind=180 - scale * at(hind), tuck_front=at(tuck_f), tuck_hind=at(tuck_h),
                head=keys(p, (.06, 180.), (.38, 0.)), bend=keys(p, (0, .26), (.3, .34), (.62, .30), (.95, .10)), bend_to=keys(p, (.12, 180.), (.88, 0.)),
                length=LENGTH * keys(p, (0, 1.), (.5, .97), (.95, 1.06)))


def walk(x, stride=1.55, lift=.24, stance=.62):
    """Where the paws are, from the body's middle, when it has walked as far as `x`: (ahead, up) for each."""
    out = {}
    for name, o in (("hn", 0.), ("fn", .25), ("hf", .5), ("ff", .75)):
        u = np.mod(x / stride + o, 1.)
        a = stride * stance / 2
        k = np.clip((u - stance) / (1 - stance), 0, 1)
        out[name] = np.where(u < stance, a - stride * u, -a + 2 * a * smooth(k)), lift * np.sin(math.pi * k) ** 1.0
    return out


def moth(place, key="moth", rest=0., depth=-.55):
    """A pale moth at (x, z) over time, with a little light round it; it only fans its wings where `rest` is 1."""
    t = X.time()
    flap = (.25 + .75 * abs_(X.sin(21 * t))) * (1 - rest) + (.72 + .22 * X.sin(2.6 * t)) * rest
    wing = lambda s: turned([*inked(curve([(0, .02), (.12, .24), (.30, .28), (.30, .08), (.16, -.02)]), "#fff3cf", width=.018),  # noqa: E731
                             *inked(curve([(0, 0), (.18, -.02), (.22, -.17), (.09, -.2)]), "#ffd98f", width=.018),
                             draw(ellipse(.21, .18, .04), "#f2a65a")], scale=(s * flap, 1., 1.))
    light = glow(0, 0, 1.2, "#ffe9a8", .5, 15)
    for d in light if not isinstance(rest, float) else ():
        d.fill_opacity = d.fill_opacity * (1 - rest)
    g = card(depth, *light, turned([wing(1), wing(-1), draw(ellipse(0, .02, .035, .13), INK)], scale=1 - .18 * rest), key=key)
    g.translation = (place[0], depth, place[1])
    return g


def abs_(x):
    return X.sqrt(x * x + 1e-6)


def loose(t, slip, drop, tau):
    """Leaves the cat shakes off the branch: they come down slower than it does, and hang when time slows."""
    out = []
    for i, (x, y, late, size, lag) in enumerate(((-2.6, -.6, .3, .42, .60), (-1.5, .8, .7, .36, .50), (-.7, 1.2, .5, .46, .72), (1.9, .5, .9, .40, .58), (2.9, -.5, .4, .38, .66), (-3.6, .9, .6, .34, .45), (.2, 1.4, 1.1, .34, .52))):
        real = np.maximum(t - slip - late, 0)
        free = np.where(t < drop, real, np.maximum(drop - slip - late, 0) + tau * 2.2)
        k = 1 - np.exp(-free * 1.8)
        z = BRANCH - .1 - lag * free * k * (.75 + .1 * i % .3) - lag * .5 * G * tau ** 2 * .9
        side = x + .30 * np.sin(2.1 * free + i) * k
        a = (40 + 47 * i) * DEG + 1.1 * np.sin(2.1 * free + i + .8) * k + 1.4 * free
        sx, sz, sa, seen = tracks(t, np.stack([side, z, a, np.clip(real / .15, 0, 1)], -1))
        shape = leaf(size, size * .52)
        g = card(y, turned([*inked(shape, "#3b9091" if i % 2 else "#2f7f86", INK, .018), draw(polygon([(0, -.012), (size * .84, 0), (0, .012)]), "#59b3a4")], angle=sa, scale=seen))
        g.translation = (sx, y, sz)
        out.append(g)
    return out


# ---------------------------------------------------------------- shot 1: the branch
def branch():
    end = 18.0
    scene = P.Scene(fps=FPS, background="#0f1440")
    t = np.arange(0, int(end * FPS) + 1) / FPS
    on = 0 * t
    hold, slip, drop = 5.0, 7.7, 11.2
    x = keys(t, (-.6, -7.4), (4.4, .1), ease=lambda k: np.clip(k, 0, 1) - np.sin(TAU * np.clip(k, 0, 1)) / TAU * .55)
    # over the branch, and under it: the body goes round the wood, swings and comes to rest
    over = np.where(t < slip, 0, 180 * (1 - np.exp(-1.9 * np.maximum(t - slip, 0)) * (np.cos(3.9 * np.maximum(t - slip, 0)) + .49 * np.sin(3.9 * np.maximum(t - slip, 0)))))
    over = over + keys(t, (6.3, 0.), (7.5, 10.), (7.9, 0.))
    phi = -over * DEG
    belly = np.stack([on, -np.sin(phi), -np.cos(phi)], -1)
    tau = np.interp(t, *zip((drop, 0), (drop + .16, .10), (drop + .5, .165), (end, .27)))
    fallen = keys(t, (drop, 0.), (drop + .12, 1.))
    bark_z = np.interp(x, bark(np.linspace(0, 1, 200))[0][0], bark(np.linspace(0, 1, 200))[0][2])
    reach = keys(t, (5.7, 0.), (6.5, 1.), (7.45, 1.), (7.75, 0.))
    steps = walk(x)
    moving = keys(t, (3.6, 1.), (4.3, 0.))
    high = 1.40 - .05 * reach + .035 * np.sin(TAU * x / .775) * moving - .16 * keys(t, (4.6, 0.), (5.6, 1.), (6.2, 0.)) + .05 * keys(t, (slip, 0.), (slip + .8, 1.))
    centre = np.stack([x + .22 * reach, on, bark_z], -1) - belly * high[:, None]
    centre[:, 2] -= .5 * G * tau ** 2
    paws = {}
    for name, (s, side) in LEGS.items():
        ahead, up = steps[name]
        rest = (.62 if name[0] == "f" else -.66)
        px = x + rest + ahead * moving
        place = np.stack([px, on, bark_z], -1) - belly * (.34 + up * moving)[:, None]
        place = place + np.stack([on, np.cos(phi), -np.sin(phi)], -1) * (-side * .13)
        if name == "fn":
            swat = np.stack([x + 1.75 + .12 * np.sin(9 * t), on - .45, bark_z + 2.0 + .30 * np.sin(9 * t + 1)], -1)
            place = place + (swat - place) * reach[:, None]
        paws[name] = (place, 1 - fallen, belly)
    # the head follows the moth, then looks at us
    awake = keys(t, (4.0, 0.), (4.7, 1.), (slip, 1.), (slip + .7, 0.))
    under = smooth((over - 40) / 100)
    blink = sum(np.exp(-((t - b) / .075) ** 4) for b in (2.2, 5.2, 9.7, 10.05, 14.6))
    flail = fallen * np.exp(-np.maximum(t - drop, 0) * .15)
    rig = Rig(t, paws, at=centre, front=-over, hind=-over, head=-over, bend=.05 + .25 * under - .12 * keys(t, (6.0, 0.), (6.6, 1.), (slip, 0.)) * (1 - under),
              bend_to=-over, pitch=13 * reach + 0 * t, look=.72 - .1 * awake + .40 * under, nod=20 * awake - 10 * under,
              neck=np.stack([.44 + 0 * t, .40 + .10 * awake - .06 * under], -1),
              tail=np.stack([155 - 30 * under + 14 * np.sin(1.9 * t), 38 + 20 * np.sin(1.9 * t - .9), 45 * np.sin(1.9 * t - 1.7) + 20], -1),
              gaze=np.stack([-.03 * (1 - under), .035 * awake + 0 * t], -1), pupil=1 + .22 * np.maximum(awake, under), blink=np.clip(blink, 0, 1),
              tuck_front=.12 + .10 * flail * np.sin(5 * t), tuck_hind=.12 - .10 * flail * np.sin(5 * t), swing_front=fallen * (.10 + .10 * np.sin(2.3 * t)), swing_hind=-fallen * (.12 + .10 * np.sin(2.3 * t + 1)))
    # the moth goes ahead, hovers out of reach, and leaves
    mx = keys(t, (0, 1.2), (3.6, 2.6), (6.2, 2.35), (8.0, 3.6), (12, 5.4)) + .28 * np.sin(2.3 * t) + .10 * np.sin(5.9 * t)
    mz = BRANCH + keys(t, (0, 2.0), (3.6, 1.6), (6.2, 2.35), (8.0, 2.3), (12, 3.6)) + .20 * np.sin(3.1 * t + 1) + .09 * np.sin(7.3 * t)
    # the camera: a slow approach, then down with the cat
    ez = BRANCH + .55 + (centre[:, 2] - (BRANCH - 1.4)) * keys(t, (drop - .1, 0.), (drop + 1.5, 1.)) + keys(t, (slip, 0.), (slip + 1.8, -1.35), (drop - .1, -1.35), (drop + 1.8, -2.75))
    eye = np.stack([keys(t, (0, -.9), (6.4, .55), (slip + 1.6, .35), (drop + 1.8, .25)), keys(t, (0, -18.4), (6.0, -14.6), (slip, -14.6), (slip + 2.2, -12.2), (drop, -12.0), (drop + 2.2, -10.9), (end, -10.2)), ez], -1)
    scene.add(*map(Mobject, (*garden(moon=(2.2, 12.2)), *cat(rig), moth(tracks(t, np.stack([mx, mz], -1))), *loose(t, slip, drop, tau), camera(tracks(t, eye), (0, 0)))))
    ask = P.Text("Why do cats land on their feet?", font_size=46, weight=P.BOLD, color="#fff3dc").move_to((0, -3.2, 0))
    scene.play(P.Wait(end), P.FadeIn(ask, run_time=1.2).at(12.9))
    return scene


# ---------------------------------------------------------------- shot 2: two drops
def shadow(x, y, height, wide=1.5, deep=.42, colour=INK, strength=.30, z=.03):
    """What a body `height` over the ground leaves on it."""
    a = np.arange(40) * TAU / 40
    p = np.concatenate([[[0, 0, 0]], np.stack([np.cos(a), np.sin(a), 0 * a], -1)])
    i = np.arange(40)
    s = mesh((p, np.stack([0 * i, i + 1, (i + 1) % 40 + 1], -1)), colour, opacity=strength)
    k = 1 / (1 + .16 * height)
    s.translation, s.scale = (x, y, z), (wide * k, deep * k, 1)
    if not isinstance(height, float):
        s.opacity = strength * (.25 + .75 * k * k)
    return s


def puff(x, at, colour, size=1., n=7, depth=-.5):
    """Dust from under something that comes down at `at` seconds."""
    k = X.minimum(X.maximum((X.time() - at) / .75, 0.), 1.)
    out = X.where(X.time() < at, 0., 1 - (1 - k) ** 3)
    r = np.random.default_rng(int(at * 100))
    nodes = []
    for i in range(n):
        a = (i / (n - 1) * 2 - 1) * 1.0
        g = turned([draw(ellipse(0, 0, .20 * size * r.uniform(.7, 1.2)), colour)], (a * size * (.5 + 1.5 * out), .08 + (1 - abs(a)) * .5 * out * size * r.uniform(.6, 1.2) + .14 * out),
                   scale=X.where(X.time() < at, 0., X.sin(math.pi * X.minimum(.18 + .82 * k, 1.))))
        nodes.append(g)
    return card(depth, *nodes, at=(x, 0.))


def grip(x, z, opening, depth, spread=.62):
    """A crane's hand on its cable, its fingers opened by `opening`, 0 to 1."""
    STEEL, DARK = "#f4f1ff", "#8f88c8"
    finger = lambda s: turned([*inked(curve([(0, .10), (s * .30, .06), (s * spread, -.34), (s * (spread - .02), -.80), (s * (spread - .26), -1.02), (s * (spread - .19), -.76), (s * (spread - .18), -.42), (s * .16, -.10)]), STEEL, width=.03)],  # noqa: E731
                              (s * .16, 0.), s * .62 * opening)
    return card(depth, draw(rect(-.045, .3, .045, 6), INK), finger(-1), finger(1), *inked(curve([(-.36, .02), (-.30, .34), (.30, .34), (.36, .02), (.22, -.14), (-.22, -.14)]), DARK, width=.03), draw(ellipse(0, .12, .10), STEEL), at=(x, z))


def drops():
    end, open_, hit = 13.4, 2.4, 6.75
    scene = P.Scene(fps=FPS, background="#a6e3d8")
    t = np.arange(0, int(end * FPS) + 1) / FPS
    TOP, STAND, CAT, FAKE = 6.05, 1.30, -3.45, 3.35
    whole = math.sqrt(2 * (TOP - 1.22) / G)       # how long the fall is
    # slow motion: it lets go at full speed, slows, and picks up again just before the ground
    k = np.clip((t - open_) / (hit - open_), 0, 1)
    tau = whole * (.34 * smooth(k / .30) * .55 + (1 - .34 * .55) * np.where(k > .06, ((k - .06) / .94), 0) ** 1.05)
    tau = np.minimum(tau, whole)
    z = TOP - .5 * G * tau ** 2
    p = np.clip((tau / whole - .06) / .88, 0, 1)
    after = np.maximum(t - hit, 0)
    turn = righting(p, .07)
    land = keys(t, (hit - .25, 0.), (hit + .02, 1.))
    crouch = np.where(after > 0, -.52 * np.exp(-3.2 * after) * np.sin(np.minimum(after * 9.5, math.pi * 3)) * (after < math.pi * 3 / 9.5), 0)
    z_cat = np.maximum(z, 1.22) * (after <= 0) + (after > 0) * (STAND - .08 * np.exp(-6 * after) + crouch)
    x = np.full_like(t, CAT)
    curious, ask_us = keys(t, (8.0, 0.), (8.9, 1.)), keys(t, (10.8, 0.), (11.5, 1.))
    paws = {}
    for name, (s, side) in LEGS.items():
        rest = (.62 if name[0] == "f" else -.66)
        place = np.stack([x + rest, 0 * t - side * .17, 0 * t + .13], -1)
        paws[name] = (place, land)
    held = 1 - keys(t, (open_, 0.), (open_ + .5, 1.))
    sway = .05 * np.sin(2.0 * t) * held
    blink = np.clip(sum(np.exp(-((t - b) / .075) ** 4) for b in (1.0, 7.9, 9.9, 12.1, 12.4)), 0, 1)
    turn["tuck_front"] = turn["tuck_front"] * (1 - land)
    rig = Rig(t, paws, at=np.stack([x + sway + .42 * curious, 0 * t, z_cat], -1), **{**turn, "head": turn["head"] + 16 * ask_us}, look=.95 - .75 * curious + .80 * ask_us, nod=-8 * (1 - p) - 8 * curious * (1 - ask_us), blink=blink,
              neck=np.stack([.42 + .16 * curious, .42 - .06 * curious], -1), pupil=1 + .2 * np.where(t > open_, 1 - land, 0),
              tail=np.stack([150 - 40 * np.sin(math.pi * p) - 14 * curious + 8 * np.sin(2.2 * t), 40 + 60 * np.sin(math.pi * p) + 14 * np.sin(2.2 * t - .9), 30 + 30 * np.sin(2.2 * t - 1.8)], -1),
              tail_roll=-70 * np.sin(math.pi * p), pitch=-7 * np.sin(math.pi * np.clip((t - hit + .5) / .7, 0, 1)), splay=.10 + .05 * land)
    # the toy: the same cat, stiff, on its cart; nothing in it can move, so nothing turns
    toy = Rig([0.], front=0., hind=0., head=0., look=-1.12, tail=(130.5, 18., 10.), pupil=.62, dark=-.75)
    BOARD = -1.36
    cart = [mesh(BOX(2.55, 1.0, .16, (.0, 0, BOARD)), "#f3c14f"), mesh(BOX(2.55 + 2 * LINE, 1 + 2 * LINE, .16 + 2 * LINE, (0, 0, BOARD), inward=True), INK, sided=True)]
    spin = tracks(t, 1.6 * np.where(after > 0, 26 * (1 - np.exp(-after * .55)) / .55 * .28, 0))[0]
    for wx in (-.86, .86):
        for side in (-1, 1):
            w = Group(*DISC(.34, .10, "#ef6a5a"), mesh(DISC_FACE(.13, .062), "#ffe6b8"), mesh(DISC_FACE(.13, -.062), "#ffe6b8"),
                      *(mesh(BOX(.07, .012, .20, (.20 * math.sin(a), e * .056, .20 * math.cos(a)), about_y=a), "#ffe6b8") for a in (0, TAU / 3, 2 * TAU / 3) for e in (1, -1)))
            w.translation, w.rotation = (wx, side * .56, BOARD - .16), (0, X.sin(spin / 2), 0, X.cos(spin / 2))
            cart.append(w)
    ear = toy.ch["H"][0, 2] + (toy.ch["HU"][0, 2] * .70)
    REST = max(ear, toy.ch["T3"][0, 2] + .09) + .03         # it comes to lie on its ears and its tail
    bounce = np.where(after > 0, .42 * np.abs(np.sin(np.minimum(after * 7.5, TAU))) * np.exp(-3.0 * after), 0)
    z_toy = np.where(after > 0, REST + bounce, np.maximum(z, REST))
    rock = np.where(after > 0, 7 * np.exp(-2.0 * after) * np.sin(9 * after), 0)
    tz, tr, tx = tracks(t, np.stack([z_toy, rock * DEG / 2, FAKE - .05 * np.sin(2 * t) * held], -1))
    fake = Group(*cat(toy, pal=TOY, name="toy.cat", shade=0.), *cart, key="toy")
    fake.translation, fake.rotation = (tx, 0, tz), (X.cos(tr), 0, X.sin(tr), 0)      # half a turn about its length, and a rocking
    # the room
    WALL, FLOOR = (("#7fd0c8", 0.), ("#a6e3d8", .5), ("#cdf3e6", 1.)), "#58b3b4"
    room = [card(9, *[draw(rect(-16, -2 + 16 * i / 48, 16, -2 + 16 * (i + 1) / 48 + .02), gradient([(b, a) for a, b in WALL], 1 - i / 47)) for i in range(48)])]
    floor = Surface(positions=[(-30, -14, 0), (30, -14, 0), (30, 9, 0), (-30, 9, 0)], indices=[(0, 1, 2), (0, 2, 3)], double_sided=True, domain="display")
    floor.base_color = tuple(linear(FLOOR))
    room.append(floor)
    room.append(card(8.8, *[draw(ellipse(sx * 5.3, 4.2, r_), c) for sx in (-1, 1) for r_, c in ((4.4, "#b9ebdd"), (3.4, "#c8f1e3"), (2.4, "#d9f7ea"))], draw(rect(-16, -.1, 16, .34), "#3f9aa0")))
    marks = [rect(-.42 if i % 5 == 0 else -.24, .36 + i * .5 - .022, 0, .36 + i * .5 + .022) for i in range(1, 11)]
    room.append(card(2.6, *inked(polygon([(-1.0, .06), (1.0, .06), (.72, .34), (-.72, .34)]), "#e8d6ae", "#2f7d86", .05), *inked(rect(-.55, .30, .55, 5.92), "#fff6e0", "#2f7d86", .05), draw([(v, [(a + .53, b) for a, b in q]) for v, q in marks], "#2f7d86"), draw([(v, [(-a - .53, b) for a, b in q]) for v, q in marks], "#2f7d86")))
    opened = tracks(t, keys(t, (open_ - .12, 0.), (open_ + .1, 1.)))[0]
    lift = tracks(t, keys(t, (open_ + .7, 0.), (open_ + 2.6, 2.6)))[0]
    hands = []
    for x0, up, wide in ((CAT + .02, 1.72, .62), (FAKE, 2.35, .92)):
        g = grip(x0 + (tracks(t, sway)[0] if x0 < 0 else tracks(t, -sway)[0]), TOP + up, opened, -.75, wide)
        g.translation = (g.translation[0], -.75, TOP + up + lift)
        hands.append(g)
    rail = card(-.6, *inked(rect(-9, 8.05, 9, 8.5), "#8f88c8", width=.04))
    eye = np.stack([keys(t, (0, 0.), (8, 0.), (10, .15)), keys(t, (0, -17.6), (6, -16.6), (8, -16.6), (10.4, -13.8)), keys(t, (0, 4.05), (open_, 4.05), (hit, 3.75), (8., 3.75), (10.4, 2.9))], -1)
    zc, zt, xc = tracks(t, np.stack([z_cat - STAND + .1, z_toy - REST + .1, x + sway + .42 * curious], -1))
    scene.add(*map(Mobject, (*room, *cat(rig), fake, *hands, rail, shadow(xc, 0, zc), shadow(tx, 0, zt, 1.6, .5), puff(CAT, hit, "#eafaf3", .7), puff(FAKE, hit, "#eafaf3", 1.15),
                              camera(tracks(t, eye), (0, 0)))))
    DEEP = "#143f52"
    a_cat, a_toy = P.Text("a cat", font_size=38, weight=P.BOLD, color=DEEP).move_to((-3.05, -2.72, 0)), P.Text("a toy", font_size=38, weight=P.BOLD, color=DEEP).move_to((3.0, -2.78, 0))
    ask = P.Text("Nothing pushed them. So what turned the cat?", font_size=40, weight=P.BOLD, color=DEEP).move_to((0, 3.3, 0))
    scene.play(P.Wait(end), P.FadeIn(a_cat, a_toy, run_time=.6).at(.5), P.FadeOut(a_cat, a_toy, run_time=.5).at(5.2), P.FadeIn(ask, run_time=.8).at(9.0))
    return scene


# ---------------------------------------------------------------- shot 3: why it matters where the legs are
def stool():
    end, pull, pulled = 10.4, 3.7, 4.7
    scene = P.Scene(fps=FPS, background="#ffe2a6")
    t = np.arange(0, int(end * FPS) + 1) / FPS
    SEAT, SLOW = 1.62, 42.                                # the seat's height; degrees a second with the legs out

    def spin(out):
        """The legs and the turn when they go out again at `out`: the spin is the same all through, so the speed is it shared
        out over what there is to turn."""
        tuck = keys(t, (pull, 0.), (pulled, 1.), (out, 1.), (out + .9, 0.))
        speed = SLOW * STRETCHED / (1 + (STRETCHED - 1) * (1 - tuck))
        return tuck, speed, 34 + np.concatenate([[0.], np.cumsum((speed[1:] + speed[:-1]) / 2)]) / FPS
    # let them out at the moment that brings its face round to us at the end
    outs = np.arange(6.9, 7.9, .01)
    facing = lambda o: abs((np.interp(end - .7, t, spin(o)[2]) - 90 + 180) % 360 - 180)  # noqa: E731
    tuck, speed, angle = spin(min(outs, key=facing))
    z = SEAT + .95 + .02 * np.sin(2 * t)
    blink = np.clip(sum(np.exp(-((t - b) / .075) ** 4) for b in (1.0, 2.6, 9.3, 9.6)), 0, 1)
    rig = Rig(t, at=np.stack([0 * t, 0 * t, z], -1), pitch=90., front=angle, hind=angle, head=angle, bend_to=angle, bend=.05 + .07 * tuck, upright=1., neck=(.62, .02),
              tuck_front=tuck, tuck_hind=tuck, splay=.52 - .44 * tuck, blink=blink, pupil=1 + .15 * tuck, nod=-4.,
              tail=np.stack([104 + 6 * np.sin(1.8 * t) * (1 - tuck), -26 - 14 * tuck, -30 - 20 * tuck], -1))
    # the room and the stool, whose seat turns with the cat
    room = [card(9, *[draw(rect(-16, -2 + 16 * i / 48, 16, -2 + 16 * (i + 1) / 48 + .02), gradient(((0, "#ffcf80"), (.6, "#ffe2a6"), (1, "#fff1cf")), 1 - i / 47)) for i in range(48)])]
    floor = Surface(positions=[(-30, -14, 0), (30, -14, 0), (30, 9, 0), (-30, 9, 0)], indices=[(0, 1, 2), (0, 2, 3)], double_sided=True, domain="display")
    floor.base_color = tuple(linear("#c77f8e"))
    room += [floor, card(8.8, *[draw(ellipse(0, 4.3, r_), c) for r_, c in ((5.6, "#ffebbd"), (4.4, "#fff3d3"), (3.2, "#fffaea"))], draw(rect(-16, -.1, 16, .34), "#a75f76"))]
    column = lambda zs, rs: tube_nodes(np.stack([0 * np.array(zs), 0 * np.array(zs), zs], -1).astype(float), rs, "#2f8f96", sides=40)  # noqa: E731
    seat = [*column([SEAT - .30, SEAT - .16, SEAT - .02], [.93, .95, .95]), shadow(0, 0, 0., .95 + LINE * 1.15, .95 + LINE * 1.15, INK, 1., SEAT - .022), shadow(0, 0, 0., .93, .93, "#5cc4bf", 1., SEAT),
            shadow(0, 0, 0., .97, .97, INK, 1., SEAT - .335)]
    a = tracks(t, angle * DEG)[0]
    studs = []
    for i in range(6):
        b = a + i * TAU / 6
        stud = mesh(ball_mesh((.075, .075, .075), sides=12), "#ffe6b8")
        stud.translation = (.95 * X.cos(b), -.95 * X.sin(b), SEAT - .16)
        studs.append(stud)
    foot = [*column([.16, SEAT - .28], [.13, .13]), *column([.07, .14, .20], [.86, .80, .16]), shadow(0, 0, 0., .90, .90, INK, 1., .045), shadow(0, 0, 0., 1.5, .95, INK, .28)]
    # an arrow round its foot, as long as the turn is fast
    long = .75 + 4.0 * (speed - SLOW) / (SLOW * (STRETCHED - 1))
    a0, a1, seen = tracks(t, np.stack([math.pi / 2 - long / 2, math.pi / 2 + long / 2, keys(t, (.4, 0.), (1.0, 1.))], -1))
    arrow = sweep((0., 0., .80), (0., 0., 1.), (0., -1., 0.), (1., 0., 0.), 1.30, a0, a1, 1, seen, "#ffc83d")
    eye = np.stack([0 * t, keys(t, (0, -13.2), (3.4, -11.9), (end, -11.6)), keys(t, (0, 2.85), (end, 2.72))], -1)
    scene.add(*map(Mobject, (*room, *foot, *seat, *studs, *cat(rig), *arrow, camera(tracks(t, eye), (0, 0)))))
    DEEP = "#5b2347"
    slow, fast, why = (P.Text(w, font_size=40, weight=P.BOLD, color=DEEP).move_to((0, 3.3, 0)) for w in ("Legs out: it turns slowly.", "Legs in: it whips round.", "Short is easy to turn. Long is hard."))
    scene.play(P.Wait(end), P.FadeIn(slow, run_time=.5).at(.7), P.FadeOut(slow, run_time=.35).at(3.6), P.FadeIn(fast, run_time=.4).at(4.2), P.FadeOut(fast, run_time=.35).at(6.9),
               P.FadeIn(why, run_time=.5).at(7.5))
    return scene


# ---------------------------------------------------------------- shot 4: the trick, slowly
HALVES = dict(front=("#ffc83d", "#e08a12"), hind=("#35c9b8", "#138c86"))


def sweep(centre, axis, across, up, radius, a0, a1, way, thick, colour):
    """An arrow that lies round the body from the angle `a0` to `a1` (0 is down, 90 degrees is to the camera), `way` (1 or
    -1) the sign of that turn. While the turn is small the whole arrow is."""
    far = X.maximum(way * (a1 - a0), 1e-3)
    point = X.minimum(.48 * far, .50)                       # the head's share of the arc
    size = thick * X.minimum(.40 + .60 * far, 1.)
    neck = a1 - way * point

    def ring(a, r, v):
        e = tuple(X.cos(a) * u + X.sin(a) * w for u, w in zip(up, across))
        return tuple(c + (radius + r * X.cos(v)) * q + r * X.sin(v) * x for c, q, x in zip(centre, e, axis))
    rod = lambda u, v, g=0.: ring(a0 + (neck - a0) * u, size * (.085 + g), v)  # noqa: E731
    cone = lambda u, v, g=0.: ring(neck + way * (point + .9 * g) * u, size * (.24 + 1.5 * g) * (1 - u), v)  # noqa: E731
    disc = lambda u, v, g=0.: ring(neck - way * g * .8, size * (.24 + 1.5 * g) * u, v)  # noqa: E731
    out = []
    for fn, n, turn in ((rod, (65, 15), way), (cone, (7, 23), way), (disc, (3, 23), way)):
        out.append(surface(lambda u, v, fn=fn: fn(u, TAU * v), colour, n))
        out.append(surface(lambda u, v, fn=fn, turn=turn: fn(u, turn * TAU * v, LINE), INK, n, sided=True))
    return out


def dial(x, y, phi, tuck, colour, dark, spans, show, tail=False):
    """A half of the cat seen from its end: a round body, two legs as long as they are held out, and how far it has turned."""
    from palladion.core import ExprPath
    R = 1.22
    n = 40
    out = [draw(ellipse(0, 0, R + .10), "#1b1145", .55), draw([ellipse(0, 0, R + .10), ellipse(0, 0, R + .05)], "#8d7fd6", .9)]
    out[1].fill_rule = 1
    for a0, a1, seen in spans:
        pts = [(0., 0.)] + [(-R * X.sin(a), -R * X.cos(a)) for a in (a0 + (a1 - a0) * i / n for i in range(n + 1))]
        p = ExprPath([0] + [1] * (n + 1) + [4], pts)
        p.fill_color, p.fill_opacity, p.stroke_opacity = tuple(rgb(colour)), .55 * seen, 0
        out.append(p)
    long = .98 - .50 * tuck
    legs = []
    for s in (-1, 1):
        leg = Group(*(draw(q, c) for q, c in ((rect(-.125, -1, .125, 0), INK), (rect(-.09, -1, .09, 0), dark))))
        leg.scale = (1., long, 1.)
        paw = turned([draw(ellipse(0, 0, .175, .145), INK), draw(ellipse(0, 0, .14, .11), CREAM)], (0., -long))
        legs.append(turned([leg, paw], (s * .20, 0.), s * .10))
    body = [draw(ellipse(0, 0, .475), INK), draw(ellipse(0, 0, .435), colour), draw(curve([(-.30, -.20), (0, -.10), (.30, -.20), (.18, -.375), (0, -.42), (-.18, -.375)]), CREAM)]
    if tail:
        body += [draw(ellipse(0, .20, .13), INK), draw(ellipse(0, .20, .095), dark)]
    else:
        ears = [q for s in (-1, 1) for q in (draw(grown(polygon([(s * .10, .36), (s * .40, .20), (s * .36, .66)]), .035), INK), draw(polygon([(s * .10, .36), (s * .40, .20), (s * .36, .66)]), colour))]
        body = ears + body
    if not tail:
        body += [draw([ellipse(s * .17, .10, .062, .078) for s in (-1, 1)], INK), draw([ellipse(s * .17 - .02, .13, .022) for s in (-1, 1)], WHITE), draw(ellipse(0, -.085, .05, .036), "#e8636b")]
    out.append(turned([*legs, *body], angle=-phi))
    g = turned(out, (x, y))
    g.opacity = show
    return g


def trick():
    end = 24.2
    scene = P.Scene(fps=FPS, background="#2b1c66")
    t = np.arange(0, int(end * FPS) + 1) / FPS
    lin = lambda k: k + .35 * (smooth(k) - k)  # noqa: E731
    p = keys(t, (2.6, 0.), (4.3, .13), (5.6, .13), (9.6, .46), (11.2, .46), (13.0, .56), (13.6, .56), (17.6, .90), (18.2, .90), (19.6, 1.), ease=lambda k: lin(np.clip(k, 0, 1)))
    c = righting(p, 0.)
    x, z = -.35, 1.18 + .07 * np.sin(1.1 * t)
    hue = keys(t, (.9, 0.), (2.0, 1.), (19.8, 1.), (21.0, 0.))
    blink = np.clip(sum(np.exp(-((t - b) / .075) ** 4) for b in (1.6, 10.5, 21.6, 21.95)), 0, 1)
    wave = keys(t, (18.6, 0.), (20.2, 1.))
    quarter = keys(t, (1.6, 0.), (4.2, 1.), (18.6, 1.), (21.4, .35))
    rig = Rig(t, at=np.stack([x + .05 * np.sin(.8 * t) - .25 * quarter, 0 * t, z], -1), yaw=-40 * quarter, **c, look=.95 - .12 * np.sin(math.pi * np.clip(p / .5, 0, 1)), blink=blink, pupil=1.05,
              tail=np.stack([146 - 26 * np.sin(math.pi * p) + 9 * np.sin(1.7 * t), 34 + 40 * np.sin(math.pi * p) + 18 * np.sin(1.7 * t - .9), 40 * np.sin(1.7 * t - 1.8) + 14], -1),
              tail_roll=50 * np.sin(math.pi * p), swing_front=.05 * np.sin(1.9 * t) + .10 * wave, swing_hind=.05 * np.sin(1.7 * t + 1) - .10 * wave, neck=(.44, .44))
    far = tracks(t, hue)[0]
    to = lambda half: ((lambda q: {FUR: HALVES[half][0], FUR_DARK: HALVES[half][1]}.get(q, q)), far)  # noqa: E731
    # the arrows: each half's path in each of the two twists
    f, h = c["front"] * DEG, c["hind"] * DEG
    one, two = (t >= 5.6), (t >= 13.6)
    f0, h0 = f[np.searchsorted(t, 5.6)], h[np.searchsorted(t, 5.6)]
    f1, h1 = f[np.searchsorted(t, 13.3)], h[np.searchsorted(t, 13.3)]
    seen1, seen2 = keys(t, (5.5, 0.), (6.1, 1.), (11.0, 1.), (11.6, 0.)), keys(t, (13.5, 0.), (14.1, 1.), (18.3, 1.), (18.9, 0.))
    rings, spans = [], {}
    axes = tracks(t, rig.A), tracks(t, rig.Cm), tracks(t, rig.Dn)
    for name, s_, a, r0, r1, way in (("front", .63, f, f0, f1, -1), ("hind", .27, h, h0, h1, 1)):
        mid = rig.frame(s_)[0]
        *centre, wide = tracks(t, np.concatenate([mid, 1.14 + .46 * (1 - c["tuck_" + name][:, None])], -1))
        spans[name] = []
        for start, seen, sign, last in ((r0, seen1, way, 11.6), (r1, seen2, -way, 99.)):
            stop = np.where(seen > 0, a, start) if last == 99. else np.where(t < 12, a, a[np.searchsorted(t, 11.0)])
            a0, a1, th = tracks(t, np.stack([start + 0 * t, stop, seen], -1))
            rings += sweep(centre, *axes, wide, a0, a1, sign, th, mix(HALVES[name][0], WHITE, .25))
            spans[name].append((a0, a1, th))
    # the dark, with a light behind the cat, and the air going by
    sky = [draw(rect(-22, -13 + 26 * i / 70, 22, -13 + 26 * (i + 1) / 70 + .03), gradient(((0, "#1c1450"), (.55, "#38257d"), (1, "#6a3f9c")), i / 69)) for i in range(70)]
    back = [card(14, *sky), card(13.6, *glow(x * 1.6, 1.9, 7.5, "#a070e0", .55, 30))]
    r = np.random.default_rng(4)
    for i in range(46):
        depth = float(r.choice([12., 9., 6., 3.6]))
        near = (13 - depth) / 13
        long, wide, speed = r.uniform(.8, 2.6) * (.6 + near), .012 + .020 * near, 2.2 + 3.4 * near
        tall = (14 + depth) * .3 + 3
        streak = card(depth, draw(curve([(0, -long / 2), (wide, 0), (0, long / 2), (-wide, 0)]), mix("#4b3596", "#7058bb", near)))
        side = r.uniform(-1, 1) * (15 + depth) * .56
        streak.translation = (side, depth, 1. - tall + X.mod(speed * X.time() + r.uniform(0, 2 * tall), 2 * tall))
        back.append(streak)
    eye = np.stack([keys(t, (0, 0.), (end, 0.)), keys(t, (0, -10.4), (3.4, -11.0), (18.6, -11.0), (21.5, -10.2)), keys(t, (0, 1.2), (3.4, .95), (18.6, .95), (21.5, .85))], -1)
    show = tracks(t, keys(t, (2.2, 0.), (3.0, 1.), (18.6, 1.), (19.4, 0.)))[0]
    phi, tf, th_ = tracks(t, np.stack([f, c["tuck_front"], c["tuck_hind"]], -1))
    psi = tracks(t, h)[0]
    dials = [dial(-5.35, -1.75, psi, th_, HALVES["hind"][0], HALVES["hind"][1], spans["hind"], show, tail=True), dial(5.35, -1.75, phi, tf, HALVES["front"][0], HALVES["front"][1], spans["front"], show)]
    scene.add(*map(Mobject, (*back, *cat(rig, tint_hind=to("hind"), tint_front=to("front")), *rings, camera(tracks(t, eye), (0, 0)), *dials)))
    say = lambda text, y=-3.3, size=36, colour="#fff3dc": P.Text(text, font_size=size, weight=P.BOLD, color=colour).move_to((0, y, 0))  # noqa: E731
    back_, front_ = (P.Text(w, font_size=28, weight=P.BOLD, color=HALVES[k][0]).move_to((x_, -3.42, 0)) for w, k, x_ in (("back half", "hind", -5.35), ("front half", "front", 5.35)))
    a, a2, b, b2, d = map(say, ("Front legs in. Back legs out.", "The short half whips round.", "Now swap.", "And the back half follows.", "Half a turn, with nothing to push on."))
    scene.play(P.Wait(end), P.FadeIn(back_, front_, run_time=.7).at(2.3), P.FadeIn(a, run_time=.5).at(2.9), P.FadeOut(a, run_time=.4).at(5.3), P.FadeIn(a2, run_time=.5).at(5.9), P.FadeOut(a2, run_time=.4).at(10.4),
               P.FadeIn(b, run_time=.5).at(11.1), P.FadeOut(b, run_time=.4).at(13.2), P.FadeIn(b2, run_time=.5).at(13.8), P.FadeOut(b2, back_, front_, run_time=.6).at(18.3), P.FadeIn(d, run_time=.8).at(20.4))
    return scene


# ---------------------------------------------------------------- shot 5: the fall at its own speed, and the same fall laid out in time
def echoed():
    end, go = 17.5, 1.7
    scene = P.Scene(fps=FPS, background="#0f1440")
    t = np.arange(0, int(end * FPS) + 1) / FPS
    HOME, STAND, HANG = 4.55, 1.30, 1.37
    top = float(np.interp(HOME, *bark(np.linspace(0, 1, 200))[0][[0, 2]]))
    start = top - HANG
    whole = math.sqrt(2 * (start - 1.22) / G)
    hit = go + whole

    def falling(tau, x):
        p = np.clip((tau / whole - .03) / .90, 0, 1)
        turn = righting(p, .07)
        n = len(tau)
        return p, dict(at=np.stack([np.zeros(n) + x, np.zeros(n), start - .5 * G * tau ** 2], -1), **turn, look=.92 - .10 * np.sin(math.pi * p), nod=-8 * (1 - p), pupil=np.full(n, 1.15),
                       tail=np.stack([150 - 40 * np.sin(math.pi * p), 40 + 60 * np.sin(math.pi * p), 34 + 0 * p], -1), tail_roll=-70 * np.sin(math.pi * p))
    tau = np.clip(t - go, 0, whole)
    p, pose = falling(tau, HOME)
    after = np.maximum(t - hit, 0)
    crouch = np.where(after < math.pi * 3 / 9.5, -.60 * np.exp(-3.2 * after) * np.sin(after * 9.5), 0)
    pose["at"][:, 2] = np.where(after > 0, STAND - .08 * np.exp(-6 * after) + crouch, np.maximum(pose["at"][:, 2], 1.22))
    land, held = keys(t, (hit - .06, 0.), (hit + .02, 1.)), 1 - keys(t, (go, 0.), (go + .07, 1.))
    paws = {}
    for name, (s, side) in LEGS.items():
        rest = (.62 if name[0] == "f" else -.66)
        floor_ = np.stack([0 * t + HOME + rest, 0 * t - side * .17, 0 * t + .13], -1)
        wood = np.stack([0 * t + HOME + rest, 0 * t + side * .13, 0 * t + top - .30], -1)
        paws[name] = (np.where(t[:, None] < go + .2, wood, floor_), np.maximum(land, held), np.where(t[:, None] < go + .2, [[0, 0, 1.]], [[0, 0, -1.]]))
    pose["tuck_front"] = pose["tuck_front"] * (1 - land)
    proud, up = keys(t, (hit + .9, 0.), (hit + 1.7, 1.)), keys(t, (12.2, 0.), (13.0, 1.))
    blink = np.clip(sum(np.exp(-((t - b) / .075) ** 4) for b in (.9, 3.3, 6.4, 9.6, 14.6, 14.9)), 0, 1)
    pose.update(look=pose["look"] - .15 * up, nod=pose["nod"] + 9 * proud + 6 * up, blink=blink, neck=np.stack([.42 + 0 * t, .42 + .10 * proud], -1),
                tail=pose["tail"] + np.stack([-46 * proud + 10 * np.sin(1.8 * t), 16 * np.sin(1.8 * t - .9) - 20 * proud, 38 * np.sin(1.8 * t - 1.8) - 60 * proud], -1),
                gaze=np.stack([-.012 * up, .045 * up], -1), pitch=-7 * np.sin(math.pi * np.clip((t - hit + .12) / .35, 0, 1)), splay=.10 + .05 * land)
    rig = Rig(t, paws, **pose)
    # where it was at each tenth of a second, standing to its left
    FIRST, EVERY, SIZE, GONE = 4.0, .55, .62, 9.9
    echo, label = [], []
    look_from = np.array([.1, -20.4, 4.72])
    seen = lambda x, z: ((x - look_from[0]) * 4 / math.tan(15 * DEG) / -look_from[1], (z - look_from[2]) * 4 / math.tan(15 * DEG) / -look_from[1])  # noqa: E731
    moments = (0., .1, .2, .3, .4)
    for i, m in enumerate(moments):
        x = -6.15 + 2.2 * i
        _, still = falling(np.array([m]), 0.)
        height = float(still["at"][0, 2])
        still.update(at=np.zeros((1, 3)), tail=np.array([[140., -22., -20.]]))
        _, down, out, _ = Rig([0.], **still).at_body(.05, 0, 0)          # the tail stands up, but for the first, whose hangs
        still["tail_roll"] = math.atan2(out[0, 2], -down[0, 2]) / DEG + (180 if i == 0 else 0)
        c = Group(*cat(Rig([0.], **still), pal=ECHO[i], name=f"echo{i}", detail=.7, shade=.16), key=f"moment{i}")
        k = X.minimum(X.maximum((X.time() - FIRST - EVERY * i) / .55, 0.), 1.)
        away = X.minimum(X.maximum((X.time() - GONE - .08 * i) / .4, 0.), 1.)
        pop = SIZE * (1 + 2.4 * (k - 1) ** 3 + 1.4 * (k - 1) ** 2) * (1 - away * away) + 1e-3
        c.translation, c.scale = (x, .25 * (len(moments) - i), height), (pop, pop, pop)
        c.visible = X.logical_and(X.time() >= FIRST + EVERY * i, X.time() < GONE + .08 * i + .4)
        echo.append(c)
        a, b = seen(x - .1, height)
        label.append(P.Text(f"{m:.1f} s", font_size=24, weight=P.BOLD, color="#fff3dc").move_to((a, b - .92, 0)))
    label.append(P.Text("0.5 s", font_size=24, weight=P.BOLD, color="#fff3dc").move_to((5.55, -2.62, 0)))
    # the way down between them
    track = [draw(ellipse(-6.15 + 2.2 * q * 10, start - .5 * G * q * q, .045), "#ffe9b8") for q in np.arange(0, .4801, .02)]
    for j, d in enumerate(track):
        d.fill_opacity = X.where(X.time() < FIRST + EVERY * j * .02 * 10, 0., .85) * X.minimum(X.maximum((GONE + .5 - X.time()) / .5, 0.), 1.)
    # the moth comes back, and sits down on its nose
    nose = rig.ch["H"] + rig.ch["HF"] * .66 + rig.ch["HU"] * .02
    way = np.stack([keys(t, (10.6, 9.5), (13.4, 0.)) + .35 * np.sin(2.6 * t) * keys(t, (12.4, 1.), (13.4, 0.)), keys(t, (10.6, 3.4), (12.4, 1.0), (13.4, .0)) + .22 * np.sin(3.7 * t) * keys(t, (12.4, 1.), (13.4, 0.))], -1)
    fly = way + nose[:, [0, 2]] + (0., .10)
    m = moth(tracks(t, fly), rest=tracks(t, keys(t, (13.3, 0.), (13.7, 1.)))[0], depth=-1.0)
    close = lambda a, b: keys(t, (9.9, a), (13.2, b), (end, b + 0.))  # noqa: E731
    eye = np.stack([close(look_from[0], HOME + .30), close(look_from[1], -9.6) + keys(t, (13.2, 0.), (end, .5)), close(look_from[2], 1.95)], -1)
    jolt = np.where(after > 0, .10 * np.exp(-7 * after) * np.sin(38 * after), 0)
    eye[:, 2] += jolt
    zc = tracks(t, rig.ch["C"][:, 2] - STAND + .1)[0]
    scene.add(*map(Mobject, (*garden(low=False, near=False, moon=(-2.6, 20.5)), card(1.7, *track, key="track"), *echo, *cat(rig), m, shadow(HOME, 0, zc, strength=.42), puff(HOME, hit, "#7fa9c4", .8),
                              camera(tracks(t, eye), (0, 0)))))
    words = [P.Text(w, font_size=28, weight=P.BOLD, color="#fff3dc") for w in ("Half a second.", "Half a turn.", "Four feet.")]
    row = P.VGroup(*words).arrange(P.RIGHT, buff=.36).move_to((-1.45, -3.4, 0))
    scene.play(P.Wait(end), P.FadeIn(words[0], run_time=.5).at(2.9), *(P.FadeIn(q, run_time=.4).at(FIRST + EVERY * i + .15) for i, q in enumerate(label)),
               P.FadeIn(words[1], run_time=.5).at(7.2), P.FadeIn(words[2], run_time=.5).at(8.2), P.FadeOut(row, *label, run_time=.6).at(9.9))
    return scene


ECHO = [dict(TABBY, fur=mix("#9a86c9", FUR, k), stripe=mix("#7462ab", FUR_DARK, k), pale=mix("#d9cff0", CREAM, k), eye=mix("#d6cdf0", EYE, k), pink=mix("#c3a6da", PINK, k), nose=mix("#8f7cc0", "#e8636b", k), whisker=mix("#cfc4ea", "#fff7ea", k))
        for k in (.0, .14, .28, .42, .56)]


def BOX(x, y, z, at=(0, 0, 0), inward=False, about_y=0.):
    c = np.array([(a, b, d) for d in (-.5, .5) for b in (-.5, .5) for a in (-.5, .5)]) * (x, y, z)
    co, si = math.cos(about_y), math.sin(about_y)
    c = c @ np.array([[co, 0, -si], [0, 1, 0], [si, 0, co]])
    f = np.array([(0, 2, 3), (0, 3, 1), (4, 5, 7), (4, 7, 6), (0, 1, 5), (0, 5, 4), (2, 6, 7), (2, 7, 3), (0, 4, 6), (0, 6, 2), (1, 3, 7), (1, 7, 5)])
    return c + np.asarray(at, float), f[:, ::-1] if inward else f


def DISC_FACE(r, y, n=28):
    a = np.arange(n) * TAU / n
    i = np.arange(n)
    return np.concatenate([[[0, y, 0]], np.stack([r * np.cos(a), 0 * a + y, r * np.sin(a)], -1)]), np.stack([0 * i, i + 1, (i + 1) % n + 1], -1)


def DISC(r, thick, colour, n=32):
    """A wheel about the y axis, in its ink line."""
    out = []
    for grow, inward in ((0, False), (LINE, True)):
        a, i = np.arange(n) * TAU / n, np.arange(n)
        ring = [np.stack([(r + grow) * np.cos(a), 0 * a + y, (r + grow) * np.sin(a)], -1) for y in (-thick / 2 - grow, thick / 2 + grow)]
        p = np.concatenate([*ring, [[0, -thick / 2 - grow, 0], [0, thick / 2 + grow, 0]]])
        j = (i + 1) % n
        f = np.concatenate([np.stack([i, i + n, j + n], -1), np.stack([i, j + n, j], -1), np.stack([0 * i + 2 * n, i, j], -1), np.stack([0 * i + 2 * n + 1, j + n, i + n], -1)])
        out.append(mesh((p, f[:, ::-1] if inward else f), INK if inward else colour, sided=inward))
    return out


film = P.Film(branch, drops, stool, trick, echoed)

if __name__ == "__main__":
    P.run(film)
