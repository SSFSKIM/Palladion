"""The arithmetic of 2D rigs, in numpy: a pose in, outlines out.

The reference the engine's own code is checked against, and usable by itself for studies. Lengths are scene
units, y up, angles radians, times seconds. Nothing here has memory but `Follower` and `LooseChain`, which are
stepped from the scene's first frame (a bake) and never per frame drawn.

A part bends along a `Spine`: each of its points has a place (s, d), s along the resting spine and d across it
(left of its direction positive), and `Spine.at` says where (s, d) lies in a pose. A plain limb is the band
between d = -r(s) and d = r(s) with round ends."""
from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

A = np.asarray


def left(v):
    """`v` turned a quarter turn to the left."""
    v = A(v, float)
    return np.stack([-v[..., 1], v[..., 0]], -1)


def unit(v, fallback=(1.0, 0.0)):
    v = A(v, float)
    n = np.hypot(v[..., 0], v[..., 1])[..., None]
    return np.where(n > 1e-12, v / np.where(n > 1e-12, n, 1), A(fallback, float))


def turn(v, a):
    v, c, s = A(v, float), np.cos(a), np.sin(a)
    return np.stack([c * v[..., 0] - s * v[..., 1], s * v[..., 0] + c * v[..., 1]], -1)


# -- joints from controls --------------------------------------------------------------------


def chain(root, angle, lengths, bends):
    """Joints of a chain: it leaves `root` at `angle`; `bends` are the turns at its inner joints."""
    out, a = [A(root, float)], angle
    for i, l in enumerate(lengths):
        a = a if i == 0 else a + bends[i - 1]
        out.append(out[-1] + l * A([math.cos(a), math.sin(a)]))
    return np.stack(out)


def two_bones(root, target, l1, l2, bend=1, soft=.06, stretch=0.0):
    """The joints (root, middle, end) that bring the end to `target`. `bend` is the side of the middle joint
    (+1 left of the line from root to target); between -1 and 1 the limb is seen turned about that line, so its
    bones are foreshortened as a drawing of it would be, and the side can change without a jump.

    `soft`: over this share of the full length before straight, the end falls behind the target by an
    exponential, so the middle joint never snaps straight. `stretch`: how much of what is then missing the bones
    make up by growing (1: the end always arrives)."""
    root, target = A(root, float), A(target, float)
    v, full = target - root, l1 + l2
    d = math.hypot(*v)
    way = unit(v)
    near = abs(l1 - l2)
    s = max(soft * full, 1e-9)
    r = d if d <= full - s else full - s * math.exp(-(d - (full - s)) / s)
    r = max(r, near + 1e-9 * full)
    k = 1 + stretch * max(d / r - 1, 0)
    l1, l2, r = l1 * k, l2 * k, r * k
    along = (l1 * l1 - l2 * l2 + r * r) / (2 * r)
    across = math.sqrt(max(l1 * l1 - along * along, 0))
    return np.stack([root, root + along * way + bend * across * left(way), root + r * way])


def curl(root, target, lengths, side=1, soft=.04):
    """A chain of any number of bones that reaches `target` with the same turn at each joint (a tail, a back, a
    tentacle): one unknown, found by bisection, with no iteration carried from frame to frame."""
    lengths = A(lengths, float)
    v = A(target, float) - A(root, float)
    full, d = lengths.sum(), math.hypot(*v)
    s = soft * full
    d = d if d <= full - s else full - s * math.exp(-(d - (full - s)) / s)
    n = len(lengths)

    def end(t):
        a = t * np.arange(n)
        return A([(lengths * np.cos(a)).sum(), (lengths * np.sin(a)).sum()])

    lo, hi = 0.0, 2 * math.pi / n
    for _ in range(50):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if math.hypot(*end(mid)) > d else (lo, mid)
    t = side * lo
    e = end(t)
    return chain(root, math.atan2(v[1], v[0]) - math.atan2(e[1], e[0]), lengths, [t] * (n - 1))


# -- a spine and what bends along it -----------------------------------------------------------

_FREE = .6  # the share of the radius of curvature a point may use before it is held back


def _hold(x):
    """The place across the spine, in radii of its curvature: as it is up to _FREE, then towards 1 and never past
    it, so that the inside of a bend is pressed together and never folds over."""
    x = A(x, float)
    return np.where(x <= _FREE, x, 1 - (1 - _FREE) * np.exp(-np.maximum(x - _FREE, 0) / (1 - _FREE)))


def _unhold(y):
    y = A(y, float)
    return np.where(y <= _FREE, y, _FREE - (1 - _FREE) * np.log(np.maximum(1 - np.maximum(y, _FREE), 1e-12) / (1 - _FREE)))


class Spine:
    """The curve through a chain's joints. `lengths` are the bones' resting lengths (those of `joints` when left
    out); a posed bone may be longer or shorter, and what bends along it is stretched with it. `round[i]` is how
    far, along the resting bones, the turn at inner joint i reaches to either side: at most half of the shorter
    bone, which makes a hose; about the limb's radius there makes an elbow.

    Along a turn the direction goes from one bone's to the other's by smoothstep, so the curve has continuous
    curvature, leaves each bone at the bone's own speed and is the straight line when the joint is straight."""

    def __init__(self, joints, lengths=None, round=.25):
        self.J = A(joints, float)
        d = np.diff(self.J, axis=0)
        self.l = np.hypot(*d.T)
        self.L = self.l.copy() if lengths is None else A(lengths, float)
        self.S = np.concatenate([[0], np.cumsum(self.L)])
        self.dir = unit(d)
        n = len(self.L)
        r = np.broadcast_to(A(round, float), (n - 1,))
        self.h = np.minimum(r, np.minimum(self.L[:-1], self.L[1:]) / 2) if n > 1 else np.zeros(0)
        self.k = self.l / self.L  # each bone's stretch

    @property
    def length(self):
        return self.S[-1]

    def frame(self, s):
        """At `s`: the point, the unit tangent, the speed (posed length by resting length) and the signed
        curvature (positive where the curve turns left)."""
        s = A(s, float)
        i = np.clip(np.searchsorted(self.S, s, "right") - 1, 0, len(self.L) - 1)
        d = self.dir[i]
        p = self.J[i] + ((s - self.S[i]) * self.k[i])[..., None] * d
        speed, kappa, t = self.k[i].copy(), np.zeros_like(s), d.copy()
        for j in range(1, len(self.L)):
            h = self.h[j - 1]
            if h <= 0:
                continue
            on = np.abs(s - self.S[j]) < h
            if not on.any():
                continue
            v = (s[on] - self.S[j] + h) / (2 * h)
            a, b = self.k[j - 1] * self.dir[j - 1], self.k[j] * self.dir[j]
            w, dw = v * v * (3 - 2 * v), 6 * v * (1 - v) / (2 * h)
            iw = v ** 3 - v ** 4 / 2
            p[on] = self.J[j] - h * a + 2 * h * ((v - iw)[:, None] * a + iw[:, None] * b)
            q = (1 - w)[:, None] * a + w[:, None] * b
            m = np.maximum(np.hypot(*q.T), 1e-9)
            speed[on], t[on] = m, q / m[:, None]
            kappa[on] = dw * (a[0] * b[1] - a[1] * b[0]) / m ** 3
        return p, t, speed, kappa

    def at(self, s, d):
        """Where the places (s, d) lie in this pose."""
        s, d = np.broadcast_arrays(A(s, float), A(d, float))
        p, t, _, kappa = self.frame(s)
        x = d * kappa
        d = np.where(x > _FREE, _hold(x) / np.where(x > _FREE, kappa, 1), d)
        return p + d[..., None] * left(t)

    def place(self, points):
        """(s, d) of points of the plane, by the nearest point of this (resting) spine; what lies past an end
        is measured along the end's tangent."""
        P = A(points, float).reshape(-1, 2)
        grid = np.linspace(-.5 * self.length, 1.5 * self.length, 2001)
        c = self.frame(grid)[0]
        s = grid[np.argmin(((P[:, None] - c[None]) ** 2).sum(-1), 1)]
        for _ in range(8):
            p, t, m, k = self.frame(s)
            e = P - p
            s = s + np.clip((e * t).sum(-1) / (m * np.maximum(1 - k * (e * left(t)).sum(-1), .2)), -.01 * self.length, .01 * self.length)
        p, t, _, k = self.frame(s)
        d = ((P - p) * left(t)).sum(-1)
        x = d * k
        d = np.where(x > _FREE, _unhold(np.minimum(x, 1 - 1e-9)) / np.where(x > _FREE, k, 1), d)
        return s, d

    def band(self, r, a=-1.0, b=1.0, s0=0.0, s1=None, n=96, caps=True, volume=.5):
        """The outline of the part of a limb between d = a r(s) and d = b r(s), as a closed polygon. `r` is a
        number or a function of s / length. The whole limb with round ends is `band(r)`; a shade, a stripe or a
        rim is a narrower one, `a` and `b` numbers or functions of (s / length). A bone drawn out by k is thinner by
        k ** -volume: 1 keeps the area drawn, .5 the volume of a round limb."""
        L = self.length
        s1 = L if s1 is None else s1
        near = [self.S[j] + self.h[j - 1] * np.linspace(-1, 1, 49) ** 3 for j in range(1, len(self.L))]  # most where it turns most
        s = np.unique(np.clip(np.concatenate([np.linspace(s0, s1, n), *near]), s0, s1))
        f = lambda g: np.broadcast_to(g(s / L) if callable(g) else float(g), s.shape)
        mid = (self.S[:-1] + self.S[1:]) / 2  # a bone's stretch, going smoothly over to its neighbour's
        R, lo, hi = f(r) * np.interp(s, mid, self.k) ** -volume, f(a), f(b)
        up, down = self.at(s, hi * R), self.at(s, lo * R)
        if not caps:
            return np.concatenate([down, up[::-1]])
        t = np.linspace(0, math.pi, 17)[1:-1]

        def cap(at, sign):
            p, tan, _, _ = self.frame(A([s[at]]))
            mid, half = (hi[at] + lo[at]) / 2 * R[at], (hi[at] - lo[at]) / 2 * R[at]
            return p + (mid - sign * half * np.cos(t))[:, None] * left(tan) + (sign * half * np.sin(t))[:, None] * tan

        return np.concatenate([down, cap(-1, 1), up[::-1], cap(0, -1)])


def profile(*widths, at=None):
    """A radius along a limb from its full widths at even places (or at `at`): smooth, never overshooting."""
    w = A(widths, float) / 2
    x = np.linspace(0, 1, len(w)) if at is None else A(at, float)
    return lambda u: hermite(x, w, np.clip(u, 0, 1))


def terminator(normal, light, edge=0.0):
    """Where the light ends across a round limb: q in [-1, 1] as a share of the radius, the lit side being
    q > result where `side` is +1 and q < result where it is -1. `normal`: the spine's left normals (n, 2);
    `light`: the unit direction to the light (x, y, z), z towards the viewer; `edge`: the cosine at which the
    shade starts. Returns (q, side)."""
    N, l = A(normal, float), A(light, float)
    a = N @ l[:2]
    b = np.broadcast_to(l[2], a.shape)
    m = np.maximum(np.hypot(a, b), 1e-9)
    side = np.where(a >= 0, 1.0, -1.0)
    # |a| sin(x) + b cos(x) = edge, x the place around the limb from the middle towards the lit side
    x = np.arcsin(np.clip(edge / m, -1, 1)) - np.arctan2(b, np.abs(a))
    return side * np.sin(np.clip(x, -math.pi / 2, math.pi / 2)), side


# -- drawings of one part ----------------------------------------------------------------------


class Marks:
    """A whole drawing bent by named marks: the smoothest map that takes the marks where they are put (a thin-plate
    spline). For marks at `rest` it is a constant matrix for the drawing's points, `weights(points)`, times the marks'
    places, so what is computed in a frame is one product. `loose` above 0 lets the drawing miss a mark a little and
    stay smoother. Good for a short way only: when a drawing starts to fold, it wants another drawing between."""

    def __init__(self, rest, loose=.002):
        self.rest = A(rest, float)
        n = len(self.rest)
        self.c, self.k = self.rest.mean(0), 1 / max(self.rest.std(), 1e-9)
        q = (self.rest - self.c) * self.k
        P = np.c_[np.ones(n), q]
        M = np.block([[self._u(q, q) + loose * np.eye(n), P], [P.T, np.zeros((3, 3))]])
        self.q, self.inv = q, np.linalg.inv(M)[:, :n]

    @staticmethod
    def _u(a, b):
        r = ((a[:, None] - b[None]) ** 2).sum(-1)
        return np.where(r > 0, r * np.log(np.maximum(r, 1e-300)), 0) / 2

    def weights(self, points):
        """One row a point, one column a mark; each row sums to 1."""
        z = (A(points, float).reshape(-1, 2) - self.c) * self.k
        return np.c_[self._u(z, self.q), np.ones(len(z)), z] @ self.inv


def bake(step, frames, warm=24):
    """What `step(frame)` gives for each frame, for things with memory: it is first run `warm` times at frame 0, so that
    nothing begins by dropping into place."""
    for _ in range(warm):
        step(0)
    return [step(f) for f in range(frames)]


def blend(weights, drawings):
    """Drawings with the same points, mixed. Correctives: weights that sum to 1 with the resting drawing's."""
    return np.tensordot(A(weights, float), A(drawings, float), 1)


def between(x, keys):
    """The weights of drawings that stand at `keys` along one slider, at `x`: smooth through each key."""
    keys = A(keys, float)
    return A([hermite(keys, np.eye(len(keys))[i], float(x)) for i in range(len(keys))])


def around(angle, keys):
    """The weights of drawings that stand at `keys` round a full turn, at `angle`: light shapes drawn for a few
    directions of the lamp, so that a lamp can circle a face and each shape is met exactly at its own direction."""
    keys = A(keys, float)
    order = np.argsort(keys % (2 * math.pi))
    k = (keys % (2 * math.pi))[order]
    n = len(k)
    long = np.concatenate([k - 2 * math.pi, k, k + 2 * math.pi])
    w = A([hermite(long, np.tile(np.eye(n)[i], 3), angle % (2 * math.pi)) for i in range(n)])
    out = np.zeros(n)
    out[order] = w
    return out


def globe(points, centre, radii, yaw, pitch=0.0, depth=None, lift=0.0):
    """Features drawn on the front of a head, turned: each is lifted onto an ellipsoid, turned with it and seen
    from the front, so it travels on an arc and is foreshortened. `lift` raises a nose or an ear off it, a share
    of the depth. Returns the points and how much each faces the viewer (0 or less: it is behind)."""
    c, (rx, ry) = A(centre, float), radii
    rz = rx if depth is None else depth
    P = A(points, float) - c
    u, v = P[..., 0] / rx, P[..., 1] / ry
    q = np.minimum(np.hypot(u, v), .999)
    k = np.where(np.hypot(u, v) > .999, .999 / np.maximum(np.hypot(u, v), 1e-9), 1)
    z = np.sqrt(1 - q * q)
    X, Y, Z = P[..., 0] * k * (1 + lift), P[..., 1] * k * (1 + lift), rz * z * (1 + lift)
    X, Z = X * math.cos(yaw) + Z * math.sin(yaw), Z * math.cos(yaw) - X * math.sin(yaw)
    Y, Z = Y * math.cos(pitch) + Z * math.sin(pitch), Z * math.cos(pitch) - Y * math.sin(pitch)
    return np.stack([X, Y], -1) + c, Z / rz


def on_globe(points, centre, radii, depth=None, lift=0.0):
    """A front drawing's points in space: (x, y, z) from the head's centre, z towards the viewer."""
    P, (rx, ry) = A(points, float) - A(centre, float), radii
    q = np.minimum(np.hypot(P[..., 0] / rx, P[..., 1] / ry), .999)
    z = (rx if depth is None else depth) * np.sqrt(1 - q * q)
    return np.concatenate([P, z[..., None]], -1) * (1 + lift)


def seen(space, yaw, pitch=0.0):
    """Points in space turned by yaw (positive: towards +x) and pitch (positive: up) as they are seen, with their
    depth as the third column."""
    X, Y, Z = np.moveaxis(A(space, float), -1, 0)
    X, Z = X * math.cos(yaw) + Z * math.sin(yaw), Z * math.cos(yaw) - X * math.sin(yaw)
    Y, Z = Y * math.cos(pitch) + Z * math.sin(pitch), Z * math.cos(pitch) - Y * math.sin(pitch)
    return np.stack([X, Y, Z], -1)


def turned(space, yaw, views, pitch=0.0):
    """A feature of a turning head: it travels as its points in space do, on arcs, and is exactly the drawing at each
    angle where there is one. `views` is {yaw: points}, from the head's centre; between two of them what the drawings
    add to the turned points is mixed. With no view it is the turned points alone."""
    at = seen(space, yaw, pitch)[..., :2]
    if not views:
        return at
    keys = sorted(views)
    more = np.stack([A(views[k], float) - seen(space, k)[..., :2] for k in keys])
    return at + blend(between(yaw, keys), more)


def corrected(d, s, angle, keys):
    """A limb's drawing corrected at a bend: `keys` is {angle: how far the points at (s, d) lie further out}, each an
    array like d. The corrections are drawn in the limb's own coordinates, so they stay on it however it moves."""
    ks = sorted(keys)
    return d + blend(between(angle, ks), np.stack([np.broadcast_to(A(keys[k], float), np.shape(d)) for k in ks]))


# -- motion ------------------------------------------------------------------------------------


def hermite(x, y, at):
    """The smooth curve through the points (x, y) that never passes beyond them: it stops at each extreme and at
    both ends, and goes through the others (Fritsch and Carlson's limited tangents)."""
    x, y, at = A(x, float), A(y, float), A(at, float)
    if len(x) == 1:
        return np.broadcast_to(y[0], at.shape) + 0.0
    h, m = np.diff(x), np.diff(y) / np.diff(x)
    t = np.zeros_like(y)
    for i in range(1, len(y) - 1):
        if m[i - 1] * m[i] > 0:
            w1, w2 = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
            t[i] = (w1 + w2) / (w1 / m[i - 1] + w2 / m[i])
    u = np.clip(at, x[0], x[-1])
    i = np.clip(np.searchsorted(x, u, "right") - 1, 0, len(h) - 1)
    v = (u - x[i]) / h[i]
    return (y[i] * (1 + 2 * v) * (1 - v) ** 2 + h[i] * t[i] * v * (1 - v) ** 2
            + y[i + 1] * v * v * (3 - 2 * v) + h[i] * t[i + 1] * v * v * (v - 1))


@dataclass
class Act:
    """Poses at times: `keys` is {seconds: {control: value}}. A control goes through the poses that name it.
    `late` is {control: seconds}: how far it trails, so that a hand comes after its elbow."""

    keys: dict
    late: dict

    def __call__(self, t):
        out = {}
        for c in {c for p in self.keys.values() for c in p}:
            ks = sorted((k, p[c]) for k, p in self.keys.items() if c in p)
            out[c] = float(hermite([k for k, _ in ks], [v for _, v in ks], t - self.late.get(c, 0)))
        return out


def on_twos(t, fps, held=2):
    """The instant a drawing held for `held` frames shows at `t`."""
    return math.floor(math.floor(t * fps + 1e-6) / held) * held / fps


class Exposures:
    """When a new drawing is shown: a list of (seconds, frames held), each in force from its time on. A figure may go
    from twos into a held pose and out of it on ones, and a face may have a list of its own. `Exposures(...)(t)` is the
    instant whose drawing shows at t. What is solved from frame to frame (springs) still runs on every frame, and a
    planted foot stays planted only if the body's place is taken at the same instant as its pose."""

    def __init__(self, changes, fps):
        self.fps, self.starts = fps, []
        spans = [(round(t * fps), n) for t, n in changes]
        for i, (f, n) in enumerate(spans):
            self.starts.append((f, n, spans[i + 1][0] if i + 1 < len(spans) else None))

    def __call__(self, t):
        f = math.floor(t * self.fps + 1e-6)
        for start, held, end in reversed(self.starts):
            if f >= start:
                return (start + (f - start) // held * held) / self.fps
        return t


def spring_step(x, v, u0, u1, dt, frequency, damping):
    """One step of m x'' = k (u - x) - c x', exact for a target that goes straight from u0 to u1: any step is
    stable, and halving it changes only how well the target is followed. `frequency` in Hz; `damping` 1 comes to
    rest without passing the target, .3 passes it a few times."""
    w, z = 2 * math.pi * frequency, damping
    m = (u1 - u0) / dt
    lag = 2 * z * m / w
    e, ev = x - (u0 - lag), v - m
    if z < 1:
        wd = w * math.sqrt(1 - z * z)
        c, s, g = math.cos(wd * dt), math.sin(wd * dt), math.exp(-z * w * dt)
        b = (ev + z * w * e) / wd
        e1, ev1 = g * (e * c + b * s), g * ((b * wd - z * w * e) * c - (e * wd + z * w * b) * s)
    elif z == 1:
        g, b = math.exp(-w * dt), ev + w * e
        e1, ev1 = g * (e + b * dt), g * (b - w * (e + b * dt))
    else:
        q = w * math.sqrt(z * z - 1)
        p1, p2 = -z * w + q, -z * w - q
        c2 = (ev - p1 * e) / (p2 - p1)
        c1 = e - c2
        g1, g2 = math.exp(p1 * dt), math.exp(p2 * dt)
        e1, ev1 = c1 * g1 + c2 * g2, c1 * p1 * g1 + c2 * p2 * g2
    return e1 + u1 - lag, ev1 + m


class Follower:
    """A value that follows another as a spring does. Call it once a frame, from the first."""

    def __init__(self, start, frequency=2.0, damping=.35):
        self.x = self.u = A(start, float)
        self.v = np.zeros_like(self.x)
        self.f, self.z = frequency, damping

    def __call__(self, target, dt):
        u = A(target, float)
        self.x, self.v = spring_step(self.x, self.v, self.u, u, dt, self.f, self.z)
        self.u = u
        return self.x


class LooseChain:
    """Joints that trail behind what they hang from: a tail, a robe's skirt, a sleeve, hair. Each joint springs
    towards where its bone would stand unbent on the one before it, and the bones keep their lengths. The end is
    slower than the root. `weight` pulls the rest pose towards hanging straight down, 0 to 1. Because each joint
    follows a place in the world, a chain that is carried along streams behind. No bone turns further than `limit`
    from its rest on the one before it: without that, a loose chain folds over itself when its root stops."""

    def __init__(self, lengths, bends=None, frequency=2.0, damping=.3, slower=.75, weight=0.0, limit=1.1):
        self.L = A(lengths, float)
        n = len(self.L)
        self.bends = np.zeros(n) if bends is None else A(bends, float)  # each bone's turn from the one before
        self.f = frequency * slower ** np.arange(n)
        self.z, self.w, self.limit = damping, weight, limit
        self.P = self.V = self.U = None

    def _rest(self, i, base, way):
        d = turn(way, self.bends[i])
        return base + self.L[i] * unit(d * (1 - self.w) + A([0.0, -1.0]) * self.w, d)

    def __call__(self, root, angle, dt, steps=4):
        root, way = A(root, float), A([math.cos(angle), math.sin(angle)])
        n = len(self.L)
        if self.P is None:
            P, b, w = [], root, way
            for i in range(n):
                p = self._rest(i, b, w)
                P.append(p)
                b, w = p, unit(p - b)
            self.P, self.U, self.V = np.stack(P), np.stack(P), np.zeros((n, 2))
            self.root, self.way = root, angle
            return np.concatenate([[root], self.P])
        r0, a0 = self.root, self.way
        for k in range(1, steps + 1):
            b, a = r0 + (root - r0) * k / steps, a0 + (angle - a0) * k / steps
            w = A([math.cos(a), math.sin(a)])
            for i in range(n):
                u = self._rest(i, b, w)
                x, v = spring_step(self.P[i], self.V[i], self.U[i], u, dt / steps, self.f[i], self.z)
                self.U[i] = u
                rest = unit(u - b)
                off = math.atan2(rest[0] * (x - b)[1] - rest[1] * (x - b)[0], rest @ (x - b))
                d = turn(rest, self.limit * math.tanh(off / self.limit))
                p = b + self.L[i] * d
                self.V[i] = v - d * ((v @ d) - 0) + d * ((p - self.P[i]) @ d) * steps / dt
                self.P[i] = p
                b, w = p, d
        self.root, self.way = root, angle
        return np.concatenate([[root], self.P])


# -- walking ------------------------------------------------------------------------------------


@dataclass
class Walk:
    """A walk of `distance` along the ground from standing to standing, as a function of `q`, the steps taken so far:
    0 at the start, `steps + 1` at the end (the last one closes the feet). Nothing here is a function of time, so any
    ease of q in time keeps the planted foot planted.

    A foot is given by its heel's and ball's ground line: `foot(side, q)` returns the ankle and the foot's pitch
    (positive: toes up). It lands on the heel, rolls flat, stands, rolls up over the ball and swings."""

    distance: float
    stride: float = .9         # the length of one step
    ankle: float = .12         # its height over the sole
    heel: float = .09          # from the ankle back to the heel, along the sole
    ball: float = .16          # and forward to the ball
    lift: float = .13          # the sole's height at the top of a swing
    toes_up: float = .38       # the pitch at contact
    toes_off: float = -.75     # and when the toes leave
    bounce: float = .035       # how far the hips sink after a contact, and rise as the legs pass
    lean: float = .07
    swing: float = .5          # the arms' swing, to either side
    double: float = .24        # the share of a step with both feet on the ground

    def __post_init__(self):
        self.steps = max(1, round(abs(self.distance) / self.stride))
        self.S = self.distance / self.steps
        self.end = self.steps + 1.0

    def body(self, q):
        """How far the body has come: at rest at both ends, midway between the feet at each contact."""
        n, q = self.steps, min(max(q, 0.0), self.end)
        if q < 1:
            return self.S * q * q / 2
        if q > n:
            return self.S * (n - (n + 1 - q) ** 2 / 2)
        return self.S * (q - .5)

    def _swing(self, side, q):
        """The swing in progress or next of the foot that takes steps side+1, side+3, ...: its number, its share
        done, and where it starts and ends."""
        q = min(max(q, 0.0), self.end)
        k = side + 1
        while k + 2 <= self.end and q >= k + .5:  # it has come down flat: its next one is ahead
            k += 2
        a, b = max(k - 2, 0), min(k, self.steps)
        return k, a * self.S, b * self.S

    def foot(self, side, q):
        k, x0, x1 = self._swing(side, q)
        roll, off, on = k - 1 - .25, k - 1 + self.double, float(k)  # the heel rises, the toes leave, the heel lands
        if k == 1:
            roll = 0.0
        far = abs(x1 - x0) / max(2 * abs(self.S), 1e-9)  # the first and last swings are shorter
        up, down = self.toes_up * (.35 + .65 * far), self.toes_off * (.35 + .65 * far)
        if k > self.steps:
            up = 0.0
        if q <= off:
            x = x0
            u = min(max((q - roll) / (off - roll), 0), 1)
            pitch = down * u * u * (3 - 2 * u)
            if k > 2 and q < k - 2 + .22:  # still coming down from its contact
                u = max(q - (k - 2), 0) / .22
                pitch = self.toes_up * (1 - u) ** 2 if k - 2 <= self.steps else 0.0
            height = 0.0
        elif q < on:
            u = (q - off) / (on - off)
            e = u * u * u * (10 - 15 * u + 6 * u * u)
            x = x0 + (x1 - x0) * e
            pitch = hermite([0, .35, .8, 1], [down, down * .35, up, up], u) + 0.0
            height = self.lift * (.4 + .6 * far) * float(hermite([0, .32, .75, 1], [0, 1, .35, 0], u))
        else:
            u = min((q - on) / .22, 1)
            x, height, pitch = x1, 0.0, up * (1 - u) ** 2
        # the sole turns about the heel while the toes are up, about the ball while the heel is
        way = 1.0 if self.S >= 0 else -1.0
        px = -self.heel if pitch > 0 else self.ball
        c, s = math.cos(pitch), math.sin(pitch)
        ax, ay = px + (-px) * c - self.ankle * s, (-px) * s + self.ankle * c
        return A([x + way * ax, height + ay]), way * float(pitch)

    def hips(self, q, leg, reach=.99, stand=.985, ease=.012):
        """The hips over the ground for legs of length `leg`: as high as both feet allow with neither leg quite
        straight, so the leg that lands is long and the hips rise over it as the other passes; then the bounce,
        lowest a fifth of a step after a contact. `stand` is the share of the leg used when standing."""
        x, full = self.body(q), reach * leg
        tops = [a[1] + math.sqrt(max(full * full - (a[0] - x) ** 2, 0)) for a, _ in (self.foot(0, q), self.foot(1, q))]
        tops.append(self.ankle + stand * leg)
        low = min(tops)
        low -= ease * math.log(sum(math.exp(-(t - low) / ease) for t in tops))  # the least of them, smoothly
        return low - self.bounce * self.amount(q) * (1 + math.cos(2 * math.pi * (q - .2))) / 2

    def amount(self, q):
        """How much of the walk's manner there is: none standing, all of it from the first contact on."""
        u = min(max(min(q, self.end - q), 0), 1)
        return u * u * (3 - 2 * u)

    def manner(self, q):
        """The body's lean, how far the shoulders are turned (the hips turn the other way), and the swing of the arm on
        either side (forward positive), each to be added to the standing pose."""
        m = self.amount(q)
        way = 1.0 if self.S >= 0 else -1.0
        turned = way * m * math.cos(math.pi * q)
        lean = -way * m * (self.lean + .025 * math.cos(2 * math.pi * (q - .1)))
        arm = self.swing * m * math.cos(math.pi * q)
        return lean, turned, (-arm, arm)
