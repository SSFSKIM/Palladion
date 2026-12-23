"""Kirchhoff's rules: a circuit diagram stands up off the page, its height the voltage."""

import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Camera, Surface

# ================================================================ the circuit
E1, R1 = 10, 2                 # left branch: its battery (volts) and its resistor (ohms)
E2, R2 = 9, 3                  # right branch
R3 = 2                         # the middle, where both currents run
GUESS = (1, 2)                 # keeps the junction rule, breaks the loop rule
SOLVED = tuple(float(i) for i in np.linalg.solve([[R1 + R3, R3], [R3, R2 + R3]], [E1, E2]))

# ================================================================ colours
PAGE, GRID, SHADE = "#f4ead8", "#e8dac0", "#dccbae"
INK, INK_SIDE = "#262c48", "#151a30"
CORAL, TEAL, GOLD = "#f0603f", "#15929a", "#f3ae22"
LIGHT_ON = {CORAL: ("#ff7d58", "#c9432a"), TEAL: ("#29b0b3", "#0c6b78"), GOLD: ("#ffc545", "#d78a10")}   # a face in the light, one in the shade
CREAM = "#fffaf0"


def rgb(c):
    return np.array([int(c[i:i + 2], 16) / 255 for i in (1, 3, 5)])


def lin(c):
    c = rgb(c) if isinstance(c, str) else np.asarray(c, float)
    return tuple(float(v) for v in np.where(c > .04045, ((c + .055) / 1.055) ** 2.4, c / 12.92))


def clamp(x):
    return X.minimum(X.maximum(x, 0.), 1.)


def mix(a, b, t):
    return tuple(p + (q - p) * t for p, q in zip(a, b))


# ================================================================ what moves
i1, i2 = P.ValueTracker(GUESS[0]), P.ValueTracker(GUESS[1])
rise = P.ValueTracker(0)                              # 0: the diagram lies on the page; 1: it stands
pen = P.ValueTracker(0)                               # how far the diagram is drawn
pale = {c: P.ValueTracker(0) for c in (CORAL, TEAL, GOLD)}     # how far a branch steps back
theta, psi, dist = P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(13.6)
lx, ly, lz = P.ValueTracker(0), P.ValueTracker(.32), P.ValueTracker(0)

VOLT = .30                                            # how high a volt is
BASE = .05                                            # how thick the track is
FOV = math.radians(32)

scene = P.Scene(fps=60, background=PAGE)
world = []                                            # the 3D nodes


# ================================================================ camera
def make_camera():
    c = Camera(key="camera")
    c.vertical_fov = FOV
    s, k, sp, cp = X.sin(theta.value), X.cos(theta.value), X.sin(psi.value), X.cos(psi.value)
    d = dist.value
    c.translation = (lx.value + d * sp * s, ly.value - d * cp * s, lz.value + d * k)
    a, b = theta.value / 2, psi.value / 2
    c.rotation = (X.cos(b) * X.sin(a), X.sin(b) * X.sin(a), X.sin(b) * X.cos(a), X.cos(b) * X.cos(a))
    return c


def screen(p, dx=0., dy=0.):
    """Where a point of the world is in the frame, as the camera moves."""
    s, k, sp, cp = X.sin(theta.value), X.cos(theta.value), X.sin(psi.value), X.cos(psi.value)
    x, y, z = p[0] - lx.value, p[1] - ly.value, p[2] - lz.value
    right, up = x * cp + y * sp, -x * sp * k + y * cp * k + z * s
    near = x * sp * s - y * cp * s + z * k
    q = 4 / math.tan(FOV / 2) / (dist.value - near)
    return right * q + dx, up * q + dy, 0.


# ================================================================ paper: flat faces between four corners
count = 0
FINE = (9, 3)                                         # for a face whose corners are not in one plane


def face(a, b, c, d, color, key=None, opacity=None, grow=None, visible=None, samples=(2, 2)):
    """a b c d round the face; `grow`, a share for the side a-b and one for d-c, draws it from a-d towards b-c."""
    global count
    count += 1

    def at(u, v):
        p, q = (u * grow[0], u * grow[1]) if grow else (u, u)
        return tuple((1 - v) * (a[i] + (b[i] - a[i]) * p) + v * (d[i] + (c[i] - d[i]) * q) for i in range(3))
    s = Surface(at, samples=samples, double_sided=True, key=key or f"face{count}", domain="display")
    s.base_color = lin(color) if isinstance(color, str) else color
    if opacity is not None:
        s.opacity = opacity
    if visible is not None:
        s.visible = X.where(visible, 1., 0.)
    world.append(s)
    return s


def tint(branch, normal):
    """The branch's colour on an upright face, by how squarely the light from the front left meets it."""
    light = np.array([-.55, -.835])
    lit = abs(float(np.dot(normal, light)))
    if np.dot(normal, (.25, -1)) < 0:                 # the side the camera sees
        normal = -np.asarray(normal)
    lit = max(0., float(np.dot(normal, light)))
    a, b = (np.array(lin(c)) for c in LIGHT_ON[branch])
    full = b + (a - b) * lit
    return mix(tuple(full), lin("#e9dcc6"), pale[branch].value * .86)


def ink(branch, side=False):
    return mix(lin(INK_SIDE if side else INK), lin("#cfc0a6"), pale[branch].value * .9)


SUN = (.42, .30)                                      # how far a shadow reaches, for each unit of height


def mitred(points):
    """For each point of a folded line, how far its left edge is from it when the line is 2 wide."""
    seg = np.diff(points, axis=0)
    d = seg / np.linalg.norm(seg, axis=1)[:, None]
    n = np.column_stack([-d[:, 1], d[:, 0]])
    return n, np.vstack([n[:1], *([(p + q) / max(.35, 1 + p @ q)] for p, q in zip(n, n[1:])), n[-1:]])


def square(g, left, right):
    """The shares of a strip's two sides that are drawn when it is drawn up to `g`: its end stays square until it meets the corner."""
    d = (left[1] - left[0]) / np.linalg.norm(left[1] - left[0])
    s = [[float((p - left[0]) @ d) for p in side] for side in (left, right)]
    front = min(s[0][0], s[1][0]) + g * (max(s[0][1], s[1][1]) - min(s[0][0], s[1][0]))
    return [clamp((front - a) / (b - a)) for a, b in s]


def track(points, volts, branch, drawn, width=.20, wall=True):
    """A folded wall with a track along its top. `points` lie on the page, `volts` say how high each stands,
    `drawn` is the part of the pen's way that this run takes."""
    pts = np.array(points, float)
    seg = np.diff(pts, axis=0)
    length = np.linalg.norm(seg, axis=1)
    n, miter = mitred(pts)
    left, right = pts + miter * width / 2, pts - miter * width / 2
    run = np.concatenate([[0], np.cumsum(length)]) / length.sum()
    top = [BASE + VOLT * rise.value * v - .012 * pale[branch].value for v in volts]
    up = rise.value > .0005
    for k in range(len(seg)):
        p, q = pts[k], pts[k + 1]
        a, b = (drawn[0] + (drawn[1] - drawn[0]) * run[j] for j in (k, k + 1))
        g = clamp((pen.value - a) / (b - a))
        L, M = left[k:k + 2], right[k:k + 2]
        face((*L[0], top[k]), (*L[1], top[k + 1]), (*M[1], top[k + 1]), (*M[0], top[k]), ink(branch), grow=square(g, L, M), samples=FINE)
        for S in (L, M):
            face((*S[0], top[k]), (*S[1], top[k + 1]), (*S[1], top[k + 1] - BASE), (*S[0], top[k] - BASE), ink(branch, True), visible=up)
        if wall:
            face((*p, 0), (*q, 0), (*q, top[k + 1] - BASE), (*p, top[k] - BASE), tint(branch, n[k]), visible=up)
            cast = [(e[0] + SUN[0] * h, e[1] + SUN[1] * h, .004) for e, h in ((q, top[k + 1]), (p, top[k]))]
            face((*p, .004), (*q, .004), *cast, mix(lin(SHADE), lin(PAGE), pale[branch].value * .5), visible=up)
    return pts


def zigzag(a, b, teeth=6, reach=.34):
    """The resistor of a circuit diagram, between two points."""
    a, b = np.array(a, float), np.array(b, float)
    d = b - a
    n = np.array([-d[1], d[0]]) / np.linalg.norm(d)
    return [a, *(a + d * (k + .5) / teeth + n * reach * (-1) ** k for k in range(teeth)), b]


def fall(points, high, low):
    """Volts along a resistor: down evenly from one end to the other."""
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(np.array(points), axis=0), axis=1))])
    return [high + (low - high) * float(q) for q in s / s[-1]]


W, D = 4.6, 2.1                                       # half the diagram's width and depth
GAP = .15                                             # half the gap between a battery's plates
A, B = (0., D), (0., -D)

i3 = i1.value + i2.value
ends = {CORAL: E1 - R1 * i1.value, TEAL: E2 - R2 * i2.value, GOLD: R3 * i3}      # the voltage each branch reaches at the junction
now = dict(zip((CORAL, TEAL, GOLD), (E1 - R1 * SOLVED[0], E2 - R2 * SOLVED[1], R3 * sum(SOLVED))))     # and in the circuit solved
SIDE = {CORAL: (-1, E1), TEAL: (1, E2)}


def ways(volts):
    """Every run of track, in the direction of its current: points on the page and volts, `volts` at the junction."""
    out = {}
    for c, (side, E) in SIDE.items():
        z = zigzag((side * 3.45, D), (side * 1.05, D))
        out[c] = ([B, (side * W, -D), (side * W, -GAP)], [0, 0, 0]), \
                 ([(side * W, GAP), (side * W, D), *z, A], [E, E, *fall(z, E, volts[c]), volts[c]])
    z = zigzag((0, D - .95), (0, -D + .85))
    out[GOLD] = ([A, *z, B], [volts[GOLD], *fall(z, volts[GOLD], 0), 0]),
    return out


runs = ways(ends)
for c, (side, E) in SIDE.items():
    low, high = runs[c]
    track(*low, c, (0, .30), wall=False)
    track(*high, c, (.36, .78))
track(*runs[GOLD][0], GOLD, (.78, 1))


# ---------------------------------------------------------------- a thin line on the walls at every volt
def ruled(points, volts, branch, side, most):
    pts = np.array(points, float)
    pts = pts + mitred(pts)[1] * side * .012
    n = len(pts) - 1
    step = np.diff(pts, axis=0)
    tops = [VOLT * rise.value * v for v in volts]

    def along(u, start, steps):
        return start + sum(d * clamp(u * n - k) for k, d in enumerate(steps) if not (isinstance(d, float) and d == 0))
    for k in range(1, most + 1):
        def line(u, v, k=k):
            top = along(u, tops[0], [b - a for a, b in zip(tops, tops[1:])])
            z = X.minimum(VOLT * rise.value * k + (v - .5) * .022, top)
            return along(u, pts[0, 0], [float(q) for q in step[:, 0]]), along(u, pts[0, 1], [float(q) for q in step[:, 1]]), z
        s = Surface(line, samples=(6 * n + 1, 2), double_sided=True, key=f"volt{k}.{branch}.{side}", domain="display")
        s.base_color, s.opacity = lin("#ffffff"), .30 * (1 - .7 * pale[branch].value)
        s.visible = X.where(rise.value > .05, 1., 0.)
        world.append(s)


for c, (side, E) in SIDE.items():
    ruled(*runs[c][1], c, side, E - 1)
for side in (-1, 1):
    ruled(*runs[GOLD][0], GOLD, side, R3 * 4 - 1)


# ---------------------------------------------------------------- batteries: two plates, which part as the page stands up
def slab(x, y, wide, deep, z, branch, thick=.09):
    c = [(x - wide / 2, y - deep / 2), (x + wide / 2, y - deep / 2), (x + wide / 2, y + deep / 2), (x - wide / 2, y + deep / 2)]
    face(*((*p, z + thick) for p in c), ink(branch))
    for p, q in zip(c, c[1:] + c[:1]):
        face((*p, z), (*q, z), (*q, z + thick), (*p, z + thick), ink(branch, True), visible=rise.value > .0005)


for c, (side, E) in SIDE.items():
    x, top = side * W, VOLT * E * rise.value
    shown = clamp((pen.value - .30) / .05)
    slab(x, -GAP, .52 * shown, .13, 0, c)
    slab(x, GAP, .95 * shown, .07, top, c)
    glass = Surface(lambda u, v, x=x, top=top: (x + .44 * X.cos(P.TAU * u), .44 * X.sin(P.TAU * u), top * v), samples=(49, 2), double_sided=True,
                    key=f"glass{side}", domain="display")
    glass.base_color, glass.opacity = mix(lin(LIGHT_ON[c][0]), lin("#e9dcc6"), pale[c].value * .86), .34
    glass.visible = X.where(rise.value > .0005, 1., 0.)
    world.append(glass)
    for z, w in ((0.012, .03), (top, .035)):
        hoop = Surface(lambda u, v, x=x, z=z, w=w: (x + (.44 + w * (v - .5)) * X.cos(P.TAU * u), (.44 + w * (v - .5)) * X.sin(P.TAU * u), z),
                       samples=(49, 2), double_sided=True, key=f"hoop{side}.{w}", domain="display")
        hoop.base_color = mix(lin(LIGHT_ON[c][1]), lin("#cfc0a6"), pale[c].value * .9)
        hoop.opacity, hoop.visible = clamp(rise.value * 8), X.where(rise.value > .0005, 1., 0.)
        world.append(hoop)

# ---------------------------------------------------------------- the page's own lines
for k in range(-16, 17):
    for a, b in (((k, -14), (k, 22)), ((-16, k + 2), (16, k + 2))):
        n = (.011, 0) if a[0] == b[0] else (0, .011)
        face((a[0] - n[0], a[1] - n[1], .001), (b[0] - n[0], b[1] - n[1], .001), (b[0] + n[0], b[1] + n[1], .001), (a[0] + n[0], a[1] + n[1], .001), GRID)

# ================================================================ round things, shaded in two flat tones like the paper
def sphere(r, color, light, key, sides=20):
    """A ball in one colour, with a round cap in a lighter one where the light falls."""
    axis = np.array([-.42, -.50, .757])
    a = np.cross(axis, (0, 0, 1))
    a /= np.linalg.norm(a)
    b = np.cross(axis, a)
    axis, a, b = ([float(q) for q in w] for w in (axis, a, b))

    def body(u, v):
        return r * X.sin(P.PI * v) * X.cos(P.TAU * u), r * X.sin(P.PI * v) * X.sin(P.TAU * u), -r * X.cos(P.PI * v)

    def cap(u, v):
        s, c = 1.03 * r * X.sin(.86 * v), 1.03 * r * X.cos(.86 * v)
        return tuple(c * p + s * (X.cos(P.TAU * u) * q + X.sin(P.TAU * u) * w) for p, q, w in zip(axis, a, b))
    out = []
    for name, fn, samples, c in (("", body, (sides + 1, sides // 2 + 1), color), (".lit", cap, (sides + 1, 5), light)):
        q = Surface(fn, samples=samples, double_sided=True, key=key + name, domain="display")
        q.base_color = lin(c)
        out.append(q)
    return out


def put(nodes, at, size=1., shown=None):
    at = tuple(at)
    for s in nodes:
        s.translation, s.scale = at, (size, size, size)
        if shown is not None:
            s.visible = X.where(shown, 1., 0.)
    world.extend(nodes)


def cost(q, climb):
    return np.concatenate([[0], np.cumsum(np.sqrt(np.diff(q, axis=0) ** 2 @ (1, 1, climb ** 2)))])


# ---------------------------------------------------------------- the charges: as many a beat as the current has amperes
BEAT, SPEED, BEAD = .9, 2.0, .135
BEADS = {CORAL: ("#e8482a", "#ff8a66"), TEAL: ("#0d8f99", "#4fd0d0")}


def stream(volts, currents, up, name, shown):
    """Beads on both loops, a table of places for each: at the junction those of one loop come between the other's."""
    laid = ways(volts)
    for c, other in ((CORAL, TEAL), (TEAL, CORAL)):
        middle, (low, high) = laid[GOLD][0], laid[c]
        legs = [np.array([(x, y, VOLT * v * up) for (x, y), v in zip(*run)]) for run in (middle, low, high)]
        there, back = legs[0], np.vstack(legs[1:])
        down, home = cost(there, .5) / (SPEED * BEAT), cost(back, .5) / (SPEED * BEAT)
        beats = round(down[-1] + home[-1])
        home = down[-1] + home / home[-1] * (beats - down[-1])
        clock = np.linspace(0, beats, 900)
        t, q = np.concatenate([down, home[1:]]), np.vstack([there, back[1:]])
        table = X.SampledTable(0, beats, np.column_stack([np.interp(clock, t, q[:, i]) for i in range(3)]))
        n = round(beats * currents[c])
        for k in range(n):
            at = X.mod(X.time() / BEAT + k / currents[c] + (0 if currents[c] < currents[other] else .25), beats)
            put(sphere(BEAD, *BEADS[c], f"{name}{c}{k}"), (X.sampled(table, at, i) + (BASE + BEAD * .9 if i == 2 else 0) for i in range(3)),
                X.maximum(clamp(shown.value * 1.8 - .8 * k / n), .001), shown.value > .001)


guessed, flowing = P.ValueTracker(0), P.ValueTracker(0)
stream({c: 0 for c in (CORAL, TEAL, GOLD)}, dict(zip((CORAL, TEAL), GUESS)), 0, "guess", guessed)
stream(now, dict(zip((CORAL, TEAL), SOLVED)), 1, "flow", flowing)

# ---------------------------------------------------------------- the junction: a pole, and a ball where each branch ends on it
meet = P.ValueTracker(0)
high = VOLT * 9.4 * clamp(meet.value)
for dx, dy in ((.022, 0), (0, .022)):
    face((A[0] - dx, A[1] - dy, 0), (A[0] + dx, A[1] + dy, 0), (A[0] + dx, A[1] + dy, high), (A[0] - dx, A[1] - dy, high), INK, visible=meet.value > .001)
TONES = {CORAL: BEADS[CORAL], TEAL: BEADS[TEAL], GOLD: ("#e39a12", "#ffd467")}
for c in (CORAL, TEAL, GOLD):
    put(sphere(.20, *TONES[c], f"end{c}", 28), (A[0], A[1], BASE + VOLT * rise.value * ends[c]), X.maximum(clamp(meet.value * 2 - 1) * (1 - flowing.value), .001), X.logical_and(meet.value > .5, flowing.value < .99))


# ---------------------------------------------------------------- a walk round a loop
def ease(t, r=.10):
    """Off gently, on at one pace, and gently to a stop."""
    first, last = t * t / (2 * r * (1 - r)), 1 - (1 - t) * (1 - t) / (2 * r * (1 - r))
    if isinstance(t, X.Expr):
        return X.where(t < r, first, X.where(t < 1 - r, (t - r / 2) / (1 - r), last))
    return first if t < r else (t - r / 2) / (1 - r) if t < 1 - r else last


def when(p):
    """The share of the time at which a walk is the share `p` of its way."""
    lo, hi = 0., 1.
    for _ in range(40):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if ease(mid) < p else (lo, mid)
    return lo


class Walk:
    """Round one loop: a ball with its voltage over it, and the line it leaves on the track."""

    def __init__(self, name, legs):
        """`legs`: (what it is, points, volts), in the order they are walked."""
        self.go, self.shown, self.gone = P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(0)
        q, marks = [], []
        for what, points, volts in legs:
            new = [(x, y, v) for (x, y), v in zip(points, volts)]
            q += new if not q or np.linalg.norm(np.subtract(new[0], q[-1])) > 1e-9 else new[1:]
            marks.append((what, len(q) - 1))
        q = np.array(q)
        at = cost(q * (1, 1, VOLT), .9)
        at /= at[-1]
        grid = np.linspace(0, 1, 1600)
        table = X.SampledTable(0, 1, np.column_stack([np.interp(grid, at, q[:, i]) for i in range(3)]))
        x, y, v = (X.sampled(table, self.go.value, i) for i in range(3))
        self.volts, self.place = v, (x, y, BASE + VOLT * v + .2)
        self.marks = {what: when(at[k]) for what, k in marks if what}
        size, on = X.maximum(self.shown.value, .001), self.shown.value > .001
        put(sphere(.21, "#e9dfca", "#ffffff", f"walker.{name}", 32), self.place, size, on)
        shell = Surface(lambda u, w: (.255 * X.sin(P.PI * w) * X.cos(-P.TAU * u), .255 * X.sin(P.PI * w) * X.sin(-P.TAU * u), -.255 * X.cos(P.PI * w)),
                        samples=(33, 17), key=f"walker.{name}.edge", domain="display")
        shell.base_color = lin(INK)
        put([shell], self.place, size, on)
        flat = q[:, :2]
        w = mitred(flat)[1] * .042
        for k in range(len(q) - 1):
            g = clamp((self.go.value - float(at[k])) / float(at[k + 1] - at[k]))
            z0, z1 = (BASE + VOLT * q[j, 2] + .012 for j in (k, k + 1))
            (ax, ay), (bx, by) = flat[k], flat[k + 1]
            face((ax - w[k, 0], ay - w[k, 1], z0), (bx - w[k + 1, 0], by - w[k + 1, 1], z1), (bx + w[k + 1, 0], by + w[k + 1, 1], z1),
                 (ax + w[k, 0], ay + w[k, 1], z0), mix(lin(CREAM), lin(INK), self.gone.value), grow=square(g, flat[k:k + 2] - w[k:k + 2], flat[k:k + 2] + w[k:k + 2]),
                 visible=X.logical_and(self.go.value > float(at[k]), self.gone.value < .999), samples=FINE)


laid = ways(now)


def back(run):
    return run[0][::-1], run[1][::-1]


def lift(run_low, run_high):
    return [run_low[0][-1], run_high[0][0]], [run_low[1][-1], run_high[1][0]]


def cut(run, first, last):
    return run[0][first:last], run[1][first:last]


(l0, l1), (r0, r1), (m,) = laid[CORAL], laid[TEAL], laid[GOLD]
n = len(l1[0])
walks = {
    "left": Walk("left", [(None, *l0), ("lift1", *lift(l0, l1)), (None, *cut(l1, 0, 3)), ("drop1", *cut(l1, 2, n - 1)), (None, *cut(l1, n - 2, n)),
                          (None, *cut(m, 0, 2)), ("drop3", *cut(m, 1, len(m[0]) - 1)), (None, *cut(m, len(m[0]) - 2, len(m[0])))]),
    "right": Walk("right", [(None, *r0), ("lift2", *lift(r0, r1)), (None, *cut(r1, 0, 3)), ("drop2", *cut(r1, 2, n - 1)), (None, *cut(r1, n - 2, n)),
                            (None, *cut(m, 0, 2)), ("drop3", *cut(m, 1, len(m[0]) - 1)), (None, *cut(m, len(m[0]) - 2, len(m[0])))]),
    "outer": Walk("outer", [(None, *l0), ("lift1", *lift(l0, l1)), (None, *cut(l1, 0, 3)), ("drop1", *cut(l1, 2, n - 1)), (None, *cut(l1, n - 2, n)),
                            (None, *cut(back(r1), 0, 2)), ("climb2", *cut(back(r1), 1, n - 2)), (None, *cut(back(r1), n - 3, n)),
                            ("fall2", *back(lift(r0, r1))), (None, *back(r0))]),
}

# ---------------------------------------------------------------- which way each current goes, on the track beside the junction
arrows = P.ValueTracker(0)
for c, (x, y), (dx, dy) in ((CORAL, (-.62, D), (1, 0)), (TEAL, (.62, D), (-1, 0)), (GOLD, (0, D - .55), (0, -1))):
    z = BASE + VOLT * rise.value * ends[c] + .008
    a, b = .13 * arrows.value, .075 * arrows.value
    tip, one, two = (x + dx * a, y + dy * a, z), (x - dx * a - dy * b, y - dy * a + dx * b, z), (x - dx * a + dy * b, y - dy * a - dx * b, z)
    face(tip, one, two, tip, mix(lin(CREAM), lin("#cfc0a6"), pale[c].value), key=f"arrow{c}", visible=arrows.value > .01)

world += [make_camera()]
scene.add(*(P.Mobject(n) for n in world))

# ================================================================ words
FONT = "Noto Serif"
DEEP = {CORAL: "#d9482c", TEAL: "#0d8590", GOLD: "#c27a06"}      # the branch colours, for type and small cards


def printed(tex, x, y, branch, size=42):
    """Printed on the page, and tilting with it."""
    m = P.MathTex(tex, font_size=size, color=INK).move_to((x, y, 0))
    card = P.InWorld(m)
    card.node.translation, card.node.opacity = (0, 0, .008), 1 - .75 * pale[branch].value
    return card


def heading(kicker, text, color=INK):
    a = P.Text(kicker.upper(), font=FONT, weight=P.BOLD, font_size=15, color=color)
    b = P.Text(text, font=FONT, weight=P.MEDIUM, font_size=27, color=INK)
    a.move_to((-6.5 + a.width / 2, 3.62, 0))
    b.move_to((-6.5 + b.width / 2, 3.2, 0))
    return P.VGroup(a, b)


def tag(content, point, fill, dx=0., dy=0., width=None, height=.44):
    """A small coloured card that stays by a point of the world."""
    at = screen(point, dx, dy)
    plate = P.RoundedRectangle(corner_radius=.13, width=width or content.width + .32, height=height, stroke_width=0, fill_color=fill, fill_opacity=1)
    return P.VGroup(plate.move_to(at), content.move_to(at))


def tex(t, size=30, color=CREAM):
    return P.MathTex(t, font_size=size, color=color)


def number(value, places, unit, size=30, color=CREAM):
    return P.DecimalNumber(value, num_decimal_places=places, value_range=(0, 10), unit=rf"\mathrm{{{unit}}}", unit_buff_per_font_unit=.002,
                           font_size=size, color=color)


def on(x, y, volts, lift=0.):
    return x, y, BASE + VOLT * rise.value * volts + lift


# ================================================================ the score
R = math.radians


def look(t, th, az, d, x, y, z, ease=P.smooth):
    return [q.animate(run_time=t, rate_func=ease).set_value(float(v)) for q, v in zip((theta, psi, dist, lx, ly, lz), (R(th), R(az), d, x, y, z))]


def turn(t, az):
    return psi.animate(run_time=t, rate_func=P.ease_in_out_sine).set_value(R(az))


def section(length, *actions):
    """One part of the film: `length` seconds, and each action (or list of them) with the second it starts at."""
    whole = P.Wait(length)
    scene.play(whole, *(a.at(whole.start + t) for t, group in actions for a in (group if isinstance(group, (list, tuple)) else [group])))


title = None


def say(kicker, text, color=INK):
    """The next heading, in place of the last."""
    global title
    last, title = title, heading(kicker, text, color)
    return ([P.FadeOut(last, run_time=.3)] if last else []), P.FadeIn(title, shift=.12 * P.RIGHT, run_time=.5)


def head(t, *words):
    out, new = say(*words)
    return [(t, out), (t + (.28 if out else 0), new)]


def pop(m, t=.35):
    return P.FadeIn(m, scale=.6, run_time=t)


# ---------------------------------------------------------------- 1. the question
page = {"r1": printed(rf"{R1}\,\Omega", -2.25, 1.0, CORAL), "r2": printed(rf"{R2}\,\Omega", 2.25, 1.0, TEAL), "r3": printed(rf"{R3}\,\Omega", -.95, -.05, GOLD),
        "e1": printed(rf"{E1}\,\mathrm{{V}}", -3.55, 0, CORAL), "e2": printed(rf"{E2}\,\mathrm{{V}}", 3.55, 0, TEAL)}
names = {c: tex(t, 46, DEEP[c]).move_to(screen(on(x, y, 0), dx, dy))
         for c, t, x, y, dx, dy in ((CORAL, "I_1", -.62, D, 0, .5), (TEAL, "I_2", .62, D, 0, .5), (GOLD, "I_3", 0, D - .55, .5, 0))}
section(5.6, *head(.1, "The question", "How much current flows in each branch?", DEEP[CORAL]),
        (0, pen.animate(run_time=3, rate_func=P.ease_in_out_sine).set_value(1)),
        (1.0, [P.FadeIn(page[k], run_time=.5) for k in ("e1", "e2")]), (1.75, [P.FadeIn(page[k], run_time=.5) for k in ("r1", "r2")]),
        (2.6, P.FadeIn(page["r3"], run_time=.5)),
        (3.2, arrows.animate(run_time=.5).set_value(1)), *((3.3 + .25 * k, pop(m, .5)) for k, m in enumerate(names.values())))

# ---------------------------------------------------------------- 2. what flows in flows out
rule = P.MathTex("I_1", "+", "I_2", "=", "I_3", font_size=54, color=INK).move_to((-3.2, -2.05, 0))
sums = P.MathTex(f"{GUESS[0]}", "+", f"{GUESS[1]}", "=", f"{sum(GUESS)}", r"\ \mathrm{A}", font_size=54, color=INK).move_to((3.2, -2.05, 0))
for eq in (rule, sums):
    for k, c in ((0, CORAL), (2, TEAL), (4, GOLD)):
        eq[k].set_color(DEEP[c])
first = P.Text("a first guess", font=FONT, slant=P.ITALIC, font_size=20, color=INK).move_to((3.2, -1.5, 0))
section(7.0, *head(0, "Rule 1: junctions", "What flows in must flow out.", DEEP[TEAL]),
        (0, look(1.5, 0, 0, 10.8, 0, .55, 0)), (.5, guessed.animate(run_time=1.4, rate_func=P.linear).set_value(1)),
        (2.2, P.FadeIn(rule, shift=.1 * P.UP, run_time=.6)), (3.9, [P.FadeIn(sums, shift=.1 * P.UP, run_time=.6), P.FadeIn(first, run_time=.6)]),
        (6.5, [guessed.animate(run_time=.5, rate_func=P.linear).set_value(0), P.FadeOut(rule, sums, first, *names.values(), run_time=.5)]))

# ---------------------------------------------------------------- 3. the page stands up
mid = {CORAL: (-2.25, D, (E1 + ends[CORAL]) / 2), TEAL: (2.25, D, (E2 + ends[TEAL]) / 2), GOLD: (0, -.1, ends[GOLD] / 2)}
lifts = [tag(tex(f"+{E}" + r"\,\mathrm{V}"), on(side * W, 0, E * .55), DEEP[c], side * .98, 0) for c, (side, E) in SIDE.items()]
steps = [tag(tex(rf"-\,{r}\,\Omega\cdot I_{k}"), on(*mid[c]), DEEP[c], dx, dy)
         for c, r, k, dx, dy in ((CORAL, R1, 1, .1, .56), (TEAL, R2, 2, -.1, .56), (GOLD, R3, 3, 1.15, 0))]


def dial(c, x, name, value, slider=True):
    """A current, and how far its slider stands."""
    line = P.Readout(tex(name + "=", 38, DEEP[c]), " ", number(value, 1, "A", 38, DEEP[c])).move_to((x, -3.3, 0))
    if not slider:
        return P.VGroup(line)
    rail = P.Line((x - 1.1, -3.72, 0), (x + 1.1, -3.72, 0), color="#cdbb9a", stroke_width=6)
    return P.VGroup(line, rail, P.Line((x - 1.1, -3.72, 0), (x - 1.1 + 2.2 * value / 3, -3.72, 0), color=DEEP[c], stroke_width=6),
                    P.Dot((x - 1.1 + 2.2 * value / 3, -3.72, 0), radius=.12, color=DEEP[c]))


dials = P.VGroup(dial(CORAL, -4.7, "I_1", i1.value), dial(TEAL, 4.7, "I_2", i2.value), dial(GOLD, 0, "I_3 = I_1 + I_2", i3, False))
section(7.6, *head(0, "A new view", "Stand the circuit up: height is voltage.", DEEP[GOLD]),
        (.1, look(3, 57, -13, 16.6, 0, -.1, 1.15)), (.5, rise.animate(run_time=2.6).set_value(1)),
        (3.0, [pop(m) for m in lifts]), *head(4.1, "A new view", "Batteries lift. Resistors step down by I × R.", DEEP[GOLD]),
        *((4.5 + .3 * k, pop(m)) for k, m in enumerate(steps)), (5.4, P.FadeIn(dials, run_time=.6)), (3.3, turn(4.3, -9)),
        (7.2, P.FadeOut(*lifts, *steps, run_time=.4)))

# ---------------------------------------------------------------- 4. the currents that make it fit
found = E1 - R1 * SOLVED[0]
heights = {c: tag(number(ends[c], 1, "V"), on(*A, ends[c]), DEEP[c], dx, dy, 1.2) for c, dx, dy in ((CORAL, -.88, .55), (TEAL, 1.0, -.25), (GOLD, 1.0, .25))}
one = tag(tex(rf"{found:g}\,\mathrm{{V}}", 34), on(*A, found), INK, 0, .72)


def ripple(point, color, wide=1.3):
    """A ring that opens from a point and thins away."""
    q = P.ValueTracker(0)
    ring = P.Circle(radius=.2 + wide * q.value, stroke_color=color, stroke_width=9 * (1 - q.value) + .01, fill_opacity=0).move_to(screen(point))
    return [P.Add(ring), q.animate(run_time=.8, rate_func=P.ease_out_cubic).set_value(1)], P.FadeOut(ring, run_time=.01)


ring, gone = ripple(on(*A, found), DEEP[GOLD])
section(11.2, *head(0, "Test the guess", "One point can’t be at three voltages.", DEEP[CORAL]),
        (0, look(1.6, 60, -6, 14.4, 0, .3, 1.12)), (.7, meet.animate(run_time=.8).set_value(1)), *((1.4 + .2 * k, pop(m)) for k, m in enumerate(heights.values())),
        *head(3.4, "Tune the currents", "Turn them until the three ends meet.", DEEP[TEAL]),
        (4.1, i1.animate(run_time=1.7).set_value(SOLVED[0])), (6.2, i2.animate(run_time=1.7).set_value(SOLVED[1])),
        (7.9, [*ring, P.FadeOut(*heights.values(), run_time=.3), pop(one)]), (8.8, gone),
        *head(8.0, "Solved", "Only one set of currents fits.", DEEP[GOLD]),
        (8.3, flowing.animate(run_time=1.2, rate_func=P.linear).set_value(1)), (1.7, turn(9.0, 4)),
        (10.7, [flowing.animate(run_time=.5, rate_func=P.linear).set_value(0), meet.animate(run_time=.4).set_value(0), P.FadeOut(one, dials, run_time=.4), arrows.animate(run_time=.4).set_value(0)]))

# ---------------------------------------------------------------- 5. round every loop
LEFT, RIGHT, MIDDLE = (-W, 0, E1 * .55), (W, 0, E2 * .55), (0, -.1, now[GOLD] / 2)
HILL = {CORAL: (-2.25, D, (E1 + now[CORAL]) / 2), TEAL: (2.25, D, (E2 + now[TEAL]) / 2)}
fell = {CORAL: R1 * SOLVED[0], TEAL: R2 * SOLVED[1], GOLD: R3 * sum(SOLVED)}
terms = {"lift1": (E1, CORAL, LEFT, -.85, 0), "drop1": (-fell[CORAL], CORAL, HILL[CORAL], .1, .6), "drop3": (-fell[GOLD], GOLD, MIDDLE, .9, 0),
         "lift2": (E2, TEAL, RIGHT, .85, 0), "drop2": (-fell[TEAL], TEAL, HILL[TEAL], -.1, .6), "climb2": (fell[TEAL], TEAL, HILL[TEAL], -.1, .6),
         "fall2": (-E2, TEAL, RIGHT, .85, 0)}
ohms = {"drop1": (SOLVED[0], R1), "drop2": (SOLVED[1], R2), "climb2": (SOLVED[1], R2), "drop3": (sum(SOLVED), R3)}     # what makes a step: its current and resistance


def step_card(what):
    """A step up or down, and on a resistor the current and resistance it comes from."""
    v, c, point, dx, dy = terms[what]
    big = tex(f"{'+' if v > 0 else '-'}{abs(v):g}", 34)
    if what not in ohms:
        return tag(big, on(*point), DEEP[c], dx, dy, .78)
    i, ohm = ohms[what]
    why = tex(rf"{i:g}\,\mathrm{{A}}\times {ohm:g}\,\Omega", 26)
    dx, dy = (dx + .32, dy) if c == GOLD else (dx * 3, dy + .16)
    card = tag(why, on(*point), DEEP[c], dx, dy, why.width + .32, .84)
    why.move_to(screen(on(*point), dx, dy - .19))
    return P.VGroup(card, big.move_to(screen(on(*point), dx, dy + .17)))


def round_loop(name, camera, x, seconds, turning, grey, heading=()):
    """Turn to a loop, walk it, and write down every step up and down: they come to nothing."""
    w = walks[name]
    what = list(w.marks)
    values = [terms[k] for k in what]
    eq = P.MathTex(*((f"{v:g}" if k == 0 else rf"{{}}{'+' if v > 0 else '-'}{abs(v):g}") for k, (v, *_) in enumerate(values)), "{}=0", font_size=44, color=INK)
    eq.move_to((x, -3.4, 0))
    for part, (_, c, *_) in zip(eq, values):
        part.set_color(DEEP[c])
    tags = [step_card(k) for k in what]
    label = tag(number(w.volts, 0, "V"), w.place, INK, 0, .56, 1.0)
    t0 = 1.1
    times = [t0 + seconds * w.marks[k] for k in what]
    end = t0 + seconds
    ring, gone = ripple(on(*B, 0), INK, .8)
    section(end + 1.15, *heading, (0, look(1.3, *camera)), (0, [q.animate(run_time=.8).set_value(1. if c in grey else 0.) for c, q in pale.items()]),
            (.6, [w.shown.animate(run_time=.4).set_value(1), P.FadeIn(label, run_time=.4)]),
            (t0, w.go.animate(run_time=seconds, rate_func=ease).set_value(1)), (1.3, turn(seconds + .3, turning)),
            *((t, [pop(m), P.FadeIn(eq[k], run_time=.35)]) for k, (t, m) in enumerate(zip(times, tags))),
            (end - .05, ring), (end + .12, P.FadeIn(eq[len(what)], run_time=.3)), (end + .8, gone),
            (end + .75, [P.FadeOut(label, *tags, run_time=.35), w.shown.animate(run_time=.3).set_value(0), w.gone.animate(run_time=.4).set_value(1)]))


round_loop("left", (56, 13, 18.4, -.1, 0, 1.78), -4.7, 4.8, 19, (TEAL,), head(0, "Rule 2: loops", "Round any loop, the ups and downs cancel.", DEEP[CORAL]))
round_loop("right", (56, -13, 18.4, .1, 0, 1.78), 4.7, 4.2, -19, (CORAL,))
round_loop("outer", (55, -4, 17.4, 0, 0, 1.35), 0, 5.2, 4, (GOLD,))

# ---------------------------------------------------------------- 6. both rules at once
amps = [tag(number_, on(x, y, v), DEEP[c], dx, dy) for number_, x, y, v, c, dx, dy in (
    (tex(rf"{SOLVED[0]:g}\,\mathrm{{A}}", 34), -W, 1.1, E1, CORAL, -.75, .1), (tex(rf"{SOLVED[1]:g}\,\mathrm{{A}}", 34), W, 1.1, E2, TEAL, .75, .1),
    (tex(rf"{sum(SOLVED):g}\,\mathrm{{A}}", 34), 0, -.8, now[GOLD] * .2, GOLD, .98, 0))]
section(5.6, *head(0, "Kirchhoff’s rules", "In = out at every junction.  Up = down round every loop.", DEEP[TEAL]),
        (0, look(1.8, 57, -8, 16.4, 0, -.05, 1.0)), (0, pale[GOLD].animate(run_time=.8).set_value(0)),
        (.4, flowing.animate(run_time=1.4, rate_func=P.linear).set_value(1)), *((1.4 + .25 * k, pop(m)) for k, m in enumerate(amps)), (1.9, turn(3.7, -3)))

if __name__ == "__main__":
    P.run(scene)
