"""A bicycle's three-speed hub gear, taken apart along its axle while it runs.

The wheel turns 3/4, 1 or 4/3 times for one turn of the sprocket. The middle gear (20 teeth) stands still on the axle; four
planets (20) roll round it inside a ring (60), so the ring always turns 4/3 as fast as the cage that carries the planets.
A clutch on the axle chooses which of the two the chain drives, and which of them holds the wheel:

    low      the chain turns the ring, the cage turns the wheel      3/4
    middle   the chain turns the ring, the ring turns the wheel      1
    high     the chain turns the cage, the ring turns the wheel      4/3

Everything turns by the tables under "time", which follow from the numbers of teeth. Orange is what the chain drives, blue
what drives the wheel. A unit is 25 mm.
"""

import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light, Surface

TAU = 2 * math.pi
rad = math.radians

# ================================================================ shapes: (points, normals, triangles)
# The axle lies along x, the chain's side at +x, the front of the bicycle at +y, up is +z. An angle is counted from
# the top towards the front, the way the wheel rolls.


def around(x, r, a):
    x, r, a = np.broadcast_arrays(x, r, a)
    return np.stack([x, r * np.sin(a), r * np.cos(a)], -1).astype(float)


def shape(points, normals, triangles):
    """Triangles turned to face the way their normals do; those of no area left out."""
    p, n, t = (np.asarray(v) for v in (points, normals, triangles))
    p, n, t = p.reshape(-1, 3).astype(float), n.reshape(-1, 3).astype(float), t.reshape(-1, 3)
    c = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    keep = np.linalg.norm(c, axis=1) > 1e-12
    t, c = t[keep], c[keep]
    back = (c * n[t].sum(1)).sum(1) < 0
    t = t.copy()
    t[back] = t[back][:, ::-1]
    return p, n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12), t


def join(*shapes):
    first = np.cumsum([0] + [len(s[0]) for s in shapes])
    return (np.vstack([s[0] for s in shapes]), np.vstack([s[1] for s in shapes]),
            np.vstack([s[2] + k for s, k in zip(shapes, first)]))


def moved(s, at=(0, 0, 0), turn=None):
    m = np.eye(3) if turn is None else np.asarray(turn, float)
    return s[0] @ m.T + np.asarray(at, float), s[1] @ m.T, s[2]


def turned(s, a):
    """Rolled forwards by `a` about the axle."""
    c, q = math.cos(a), math.sin(a)
    return moved(s, turn=[[1, 0, 0], [0, c, q], [0, -q, c]])


def round_corners(line, radius, steps=5, closed=True):
    """A line of points with its corners rounded; a point may bring a radius of its own as a third number."""
    out, n = [], len(line)
    for i, (x, y, *own) in enumerate(line):
        r = own[0] if own else radius
        p = np.array((x, y), float)
        if r <= 0 or (not closed and i in (0, n - 1)):
            out.append(p)
            continue
        a, b = np.array(line[i - 1][:2], float) - p, np.array(line[(i + 1) % n][:2], float) - p
        la, lb = np.linalg.norm(a), np.linalg.norm(b)
        a, b = a / la, b / lb
        half = math.acos(np.clip(a @ b, -1, 1)) / 2
        if half > rad(88):
            out.append(p)
            continue
        cut = min(r / math.tan(half), 0.48 * la, 0.48 * lb)
        r, mid = cut * math.tan(half), (a + b) / np.linalg.norm(a + b)
        centre = p + mid * r / math.sin(half)
        s, e = p + a * cut - centre, p + b * cut - centre
        whole = math.atan2(s[0] * e[1] - s[1] * e[0], s @ e)
        for q in np.linspace(0, whole, steps + 1):
            out.append(centre + (s[0] * math.cos(q) - s[1] * math.sin(q), s[0] * math.sin(q) + s[1] * math.cos(q)))
    return np.array(out)


def lathe(profile, sides=96, radius=0.0, crease=32, start=0.0, sweep=TAU, steps=5):
    """What the closed line `profile` of (x, distance from the axle) sweeps as it goes round."""
    q = round_corners(profile, radius, steps) if radius or any(len(p) > 2 for p in profile) else np.array(profile, float)
    q = q[np.linalg.norm(q - np.roll(q, 1, 0), axis=1) > 1e-9]
    nxt = np.roll(q, -1, 0)
    if (q[:, 0] * nxt[:, 1] - q[:, 1] * nxt[:, 0]).sum() < 0:
        q = q[::-1]
        nxt = np.roll(q, -1, 0)
    e = nxt - q
    n = np.stack([e[:, 1], -e[:, 0]], 1) / np.linalg.norm(e, axis=1)[:, None]
    before, after = np.roll(n, 1, 0), np.roll(n, -1, 0)
    lim = math.cos(rad(crease))
    n0 = np.where(((n * before).sum(1) > lim)[:, None], n + before, n)
    n1 = np.where(((n * after).sum(1) > lim)[:, None], n + after, n)
    a = start + np.linspace(0, sweep, sides + 1)
    pts, nrm, tri, at = [], [], [], 0
    for k in range(len(q)):
        if q[k][1] < 1e-9 and nxt[k][1] < 1e-9:
            continue
        for (x, r), (nx, nr) in ((q[k], n0[k]), (nxt[k], n1[k])):
            pts.append(around(x, r, a))
            nrm.append(around(nx, nr, a))
        i = np.arange(sides) + at
        j = i + sides + 1
        tri += [np.stack([i, i + 1, j + 1], 1), np.stack([i, j + 1, j], 1)]
        at += 2 * (sides + 1)
    return shape(np.vstack(pts), np.vstack(nrm), np.vstack(tri))


def rod(x0, x1, r, sides=32, edge=0.02, inner=0.0):
    return lathe([(x0, inner, 0), (x0, r, edge), (x1, r, edge), (x1, inner, 0)], sides, 1e-9, steps=3)


def walls(line, side, x0, x1, edge, sharp=32):
    """The rim (`side` 1) or the hole (-1) of a flat part between x0 and x1, its edges cut at 45 degrees: the shape, and
    the lines where its two flat faces begin. `line`: (radius, angle), going forwards."""
    p = np.stack([line[:, 0] * np.cos(line[:, 1]), line[:, 0] * np.sin(line[:, 1])], 1)  # up, forwards
    e = np.roll(p, -1, 0) - p
    n = side * np.stack([e[:, 1], -e[:, 0]], 1) / np.linalg.norm(e, axis=1)[:, None]
    b = np.roll(n, 1, 0)
    miter = n + b
    miter = miter / np.maximum((miter * miter).sum(1, keepdims=True) / 2, 0.5)
    soft = ((n * b).sum(1) > math.cos(rad(sharp)))[:, None]
    n0 = np.where(soft, n + b, n)
    n1 = np.where(np.roll(soft, -1, 0), n + np.roll(n, -1, 0), n)
    n0, n1 = (v / np.linalg.norm(v, axis=1)[:, None] for v in (n0, n1))
    q, mq, c = np.roll(p, -1, 0), np.roll(miter, -1, 0), math.sqrt(0.5)
    rows = [(1, x0, c, -c), (0, x0 + edge, c, -c), (0, x0 + edge, 1, 0), (0, x1 - edge, 1, 0), (0, x1 - edge, c, c), (1, x1, c, c)]
    pts, nrm, tri, at, m = [], [], [], 0, len(p)
    for lo, hi in zip(rows[::2], rows[1::2]):
        for cut, x, out, along in (lo, hi):
            for uv, mm, nn in ((p, miter, n0), (q, mq, n1)):
                w = uv - edge * cut * mm
                pts.append(np.stack([np.full(m, x), w[:, 1], w[:, 0]], 1))
                nrm.append(np.stack([np.full(m, along), out * nn[:, 1], out * nn[:, 0]], 1))
        i = np.arange(m) + at
        tri += [np.stack([i, i + m, i + 3 * m], 1), np.stack([i, i + 3 * m, i + 2 * m], 1)]
        at += 4 * m
    flat = p - edge * miter
    faces = [np.stack([np.full(m, x), flat[:, 1], flat[:, 0]], 1) for x in (x0, x1)]
    return shape(np.vstack(pts), np.vstack(nrm), np.vstack(tri)), faces


def flat(points, triangles, way):
    return shape(points, np.tile((way, 0.0, 0.0), (len(points), 1)), triangles)


def plate(line, hole, x0, x1, edge=0.012):
    """A flat part from x0 to x1 with the outline `line` of (radius, angle) and a hole: a radius, 0 for none, or a line with
    as many points."""
    line = np.asarray(line, float)
    m, k = len(line), np.arange(len(line))
    k1 = (k + 1) % m
    rim, faces = walls(line, 1, x0, x1, edge)
    parts = [rim]
    if isinstance(hole, (int, float)) and hole == 0:
        for f, x, way in zip(faces, (x0, x1), (-1, 1)):
            parts.append(flat(np.vstack([f, (x, 0, 0)]), np.stack([np.full(m, m), k, k1], 1), way))
        return join(*parts)
    if isinstance(hole, (int, float)):
        hole = np.stack([np.full(m, hole), line[:, 1]], 1)
    bore, inner = walls(np.asarray(hole, float), -1, x0, x1, edge)
    parts.append(bore)
    for f, g, way in zip(faces, inner, (-1, 1)):
        parts.append(flat(np.vstack([f, g]), np.vstack([np.stack([k, k1, m + k1], 1), np.stack([k, m + k1, m + k], 1)]), way))
    return join(*parts)


def sector(r0, r1, a0, a1, x0, x1, edge=0.015, n=9):
    """A piece of a tube's wall, from angle a0 to a1."""
    a = np.linspace(a0, a1, n)
    line = np.vstack([np.stack([np.full(n, r1), a], 1), np.stack([np.full(n, r0), a[::-1]], 1)])
    return wedge(line, x0, x1, edge)


def wedge(line, x0, x1, edge=.012):
    """A flat part whose outline goes out along one line and back, below it, along another of as many points."""
    body, faces = walls(line, 1, x0, x1, edge, sharp=20)
    k, o = np.arange(len(line) // 2 - 1), len(line) - 1
    tri = np.vstack([np.stack([k, k + 1, o - k - 1], 1), np.stack([k, o - k - 1, o - k], 1)])
    return join(body, *(flat(f, tri, way) for f, way in zip(faces, (-1, 1))))


def polar(points):
    p = np.asarray(points, float)
    return np.stack([np.hypot(p[:, 0], p[:, 1]), np.unwrap(np.arctan2(p[:, 1], p[:, 0]))], 1)


def tube(line, radius, sides=12):
    """A round rod along points, with flat ends; `radius` may be one for each point."""
    p = np.asarray(line, float)
    radius = np.broadcast_to(radius, len(p))
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    u = np.cross(d[0], (0, 0, 1) if abs(d[0][2]) < 0.9 else (0, 1, 0))
    a = np.linspace(0, TAU, sides + 1)
    pts, nrm = [], []
    widens = np.gradient(radius.astype(float), np.maximum(np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]), 1e-9 * np.arange(len(p))))
    for at, along, r, lean in zip(p, d, radius, widens):
        u = u - along * (u @ along)
        u /= np.linalg.norm(u)
        n = np.outer(np.cos(a), u) + np.outer(np.sin(a), np.cross(along, u))
        pts.append(at + r * n)
        nrm.append(n - lean * along)
    i, j = np.meshgrid(np.arange(len(p) - 1), np.arange(sides), indexing="ij")
    i = (i * (sides + 1) + j).ravel()
    w = sides + 1
    body = shape(np.vstack(pts), np.vstack(nrm), np.vstack([np.stack([i, i + 1, i + w + 1], 1), np.stack([i, i + w + 1, i + w], 1)]))
    k = np.arange(sides)
    ends = [shape(np.vstack([ring, at]), np.tile(way, (w + 1, 1)), np.stack([k, k + 1, np.full(sides, w)], 1))
            for ring, at, way in ((pts[0], p[0], -d[0]), (pts[-1], p[-1], d[-1]))]
    return join(body, *ends)


# ================================================================ the gears
SUN, PLANET, RING, PLANETS = 20, 20, 60, 4   # teeth: the wheel turns 3/4, 1 or 4/3 times for one turn of the sprocket
MODULE = 2 / RING                            # so the ring's pitch circle has the radius 1
CENTRES = MODULE * (SUN + PLANET) / 2


def gear(teeth, phase=0.0, inside=False):
    """An involute gear's outline, a tooth centred at `phase`; `inside`, the hole of a ring gear, whose gaps are there."""
    add, ded = (1.18, 0.92) if inside else (0.92, 1.18)
    pitch = MODULE * teeth / 2
    base = pitch * math.cos(rad(20))
    tip, root = pitch + add * MODULE, pitch - ded * MODULE
    involute = lambda r: (lambda a: math.tan(a) - a)(math.acos(min(1, base / r)))  # noqa: E731
    half = (math.pi / 2 + (0.06 if inside else -0.06)) / teeth + involute(pitch)
    flank = np.linspace(max(base, root), tip, 6)
    lean = np.array([half - involute(r) for r in flank])
    gap = math.pi / teeth
    r, a = [*flank, *flank[::-1], root], [*-lean, *lean[::-1], gap]
    if base > root:
        foot = lean[0] + 0.15 * (gap - lean[0])
        r, a = [root, *r[:-1], root, root], [-foot, *a[:-1], foot, gap]
    return np.array([(q, phase + TAU * k / teeth + b) for k in range(teeth) for q, b in zip(r, a)])


def planet_phase(a):
    into = a * SUN / TAU % 1
    return a + math.pi + (into - 0.5) * TAU / PLANET


STANDS = [TAU * k / PLANETS for k in range(PLANETS)]   # where the planets are as the film starts
RING_PHASE = STANDS[0] - (STANDS[0] - planet_phase(STANDS[0])) * PLANET / RING

# ================================================================ time
FPS, LENGTH = 60, 56.0
T = np.arange(int(LENGTH * FPS) + 1) / FPS
TURN = 4.2                                   # seconds for one turn of the sprocket

RING_OFF, RING_ON = 11.2, 11.2 + TURN        # the ring leaves the planets, and comes back: its claws pass between them
LOW, MIDDLE, HIGH = 18.4, 27.4, 36.6         # each gear is shown for one turn of the sprocket from here on
TO_MIDDLE = 25.1                             # the clutch goes to its second place
CLOSE = 42.6                                 # and everything back together


def table(values):
    """A value worked out for every frame."""
    return X.sampled(X.SampledTable(0, float(T[-1]), [float(v) for v in values]), X.time())


def ease(t0, t1, a=0.0, b=1.0):
    u = np.clip((T - t0) / (t1 - t0), 0, 1)
    return a + (b - a) * u**3 * (u * (6 * u - 15) + 10)


def between(t0, t1, up=.6, down=.6):
    """1 from t0 to t1, 0 before and after."""
    return ease(t0, t0 + up) - ease(t1 - down, t1)


def turned_so_far(speed):
    return np.concatenate([[0], np.cumsum((speed[1:] + speed[:-1]) / 2 / FPS)])


# The clutch pushes with its four arms: first the ring's claws, then, further in, the pins the planets turn on.
CLAW_HALF, ARM_HALF, PIN = rad(6.5), .085, .105
PUSH_CLAW, PUSH_PIN = CLAW_HALF + ARM_HALF / .92, (ARM_HALF + PIN) / CENTRES       # how far the pushed stands ahead
slip = TAU / 4 / TURN                                                              # planets' cage against the sprocket, a second
claws = TAU / 8 - slip * RING_OFF                                                  # so that they pass mid-way between two planets
arms = claws - PUSH_CLAW
CATCH = next(t for t in ((TAU / 4 * k - PUSH_PIN - arms) / slip for k in range(40)) if t > MIDDLE + TURN + 2)
TO_HIGH = CATCH - .55

pace = TAU / TURN * (1 + ease(CLOSE + 2.5, CLOSE + 7, 0, .9))
angle = turned_so_far(pace)                                                        # the sprocket, the clutch
cage_speed = pace * (.75 + .25 * ease(CATCH - .22, CATCH))
cage = turned_so_far(cage_speed)
ring = cage * (1 + SUN / RING)
wheel_speed = cage_speed * (1 + SUN / RING * ease(TO_MIDDLE, TO_MIDDLE + .7))        # the cage drives it, then the ring
wheel = turned_so_far(wheel_speed)

out_of_frame = ease(6.2, 9.4) - ease(CLOSE + .9, CLOSE + 4.0)                      # the bicycle's right side slides away, the left one fades
faded = ease(6.3, 7.5) - ease(CLOSE + 2.9, CLOSE + 4.1)
opened = ease(6.9, 10.2) - ease(CLOSE, CLOSE + 3.2)                                # the shell and the sprocket, apart
SHELL_AWAY, DRIVER_AWAY = 6.0, 1.8
shell_x = -SHELL_AWAY * opened
driver_x = DRIVER_AWAY * (ease(7.4, 10.4) - ease(CLOSE + .3, CLOSE + 3.4))
ring_x = -1.72 * (ease(RING_OFF - 1.0, RING_OFF + 1.0) - ease(RING_ON - 1.0, RING_ON + 1.0))
OUT, MID, IN = 1.15, .80, .45
clutch_x = OUT + ease(TO_MIDDLE - .45, TO_MIDDLE + .1, 0, MID - OUT) + ease(TO_HIGH - .1, TO_HIGH + .4, 0, IN - MID)

FWD = P.LEFT                                 # turning about this axis is rolling forwards


def spin(thing, a):
    return thing.rotate(table(a), axis=FWD, about_point=P.ORIGIN)


def along(thing, x):
    return thing.shift((table(x), 0., 0.))


# ================================================================ materials
CHROME = dict(color="#d3d8dc", metalness=1.0, roughness=.14)
STEEL = dict(color="#a4a9af", metalness=1.0, roughness=.30)
DARK = dict(color="#4a4f57", metalness=1.0, roughness=.36)
BRASS = dict(color="#e0ad4a", metalness=1.0, roughness=.27)
BLACK = dict(color="#23262b", metalness=.6, roughness=.4)
WAY_IN, WAY_OUT = "#e23a12", "#1a70d8"       # what the chain drives, and what drives the wheel
LINE_IN, LINE_OUT = "#ff3a0e", "#1a7cff"     # the same two, for the lines that count
WORDS_IN, WORDS_OUT = "#ff8a66", "#8cc4ff"   # and for the numbers
BLACK_OUT = "#020a08"
BACK, ENAMEL, IVORY = "#133f34", "#083a2c", "#eadfc6"


def solid(s, key, **look):
    return P.Mesh(s[0], s[2], normals=s[1], key=key, **look)


lit = ease(RING_ON + .8, RING_ON + 2.0) - ease(CLOSE - .2, CLOSE + 1.4)
driven = {"driver": lit, "clutch": np.interp(T - .25, T, lit),
          "ring": np.interp(T - .5, T, lit) * (1 - ease(TO_HIGH, TO_HIGH + .5)),
          "cage": lit * ease(CATCH - .1, CATCH + .5)}
drives = {"cage": np.interp(T - .8, T, lit) * (1 - ease(TO_MIDDLE - .1, TO_MIDDLE + .5)),
          "ring": lit * ease(CATCH + .1, CATCH + .8), "wheel": np.interp(T - 1.1, T, lit)}
caught = {"cage": drives["cage"], "ring": lit * ease(TO_MIDDLE, TO_MIDDLE + .5)}                    # by which of them the wheel is held


def tinted(look, part):
    """A material that takes the colour of the way in or of the way out."""
    color = look["color"]
    if part in driven:
        color = P.interpolate_color(color, WAY_IN, table(driven[part]))
    if part in drives:
        color = P.interpolate_color(color, WAY_OUT, table(drives[part]))
    return {**look, "color": color}


# ================================================================ the wheel and its shell
RIM = 12.3


def make_shell():
    waist = [(x, 1.31 + .05 * (x / 1.2)**2, 0) for x in np.linspace(-1.2, 1.2, 15)]
    body = lathe([(-1.80, .55, .02), (-1.80, .74, .04), (-1.56, .84, .05), (-1.47, 1.30, .12), (-1.47, 1.72, .045), (-1.33, 1.72, .045),
                  (-1.31, 1.42, .05), *waist, (1.31, 1.42, .05), (1.33, 1.72, .045), (1.47, 1.72, .045), (1.49, 1.45, .05), (1.74, 1.41, .04),
                  (1.74, 1.25, .02), (1.2, 1.23, 0), (-1.2, 1.23, 0), (-1.45, 1.0, .05), (-1.55, .55, .02)], 160, 1e-9)
    oiler = lathe([(1.28, 0), (1.28, .15), (1.345, .15, .02), (1.385, .10, .02), (1.385, 0)], 40, 1e-9)
    oiler = shape(oiler[0][:, [2, 1, 0]], oiler[1][:, [2, 1, 0]], oiler[2])               # it stands on the barrel's top
    teeth = 24
    line = np.array([(r, TAU * (k + f) / teeth) for k in range(teeth) for r, f in ((1.18, 0), (1.18, .12), (1.235, .3), (1.235, .96))])
    ratchet = plate(np.stack([np.full(len(line), 1.26), line[:, 1]], 1), line, 1.32, 1.62, .008)
    wires, heads, nipples = [], [], []
    for side in (-1, 1):
        for k in range(18):
            a = TAU * (k + (0 if side > 0 else .5)) / 18
            lead = 1 if k % 2 else -1
            hole, out = around(side * 1.40, 1.60, a), side * lead
            rim = around(side * .10, RIM, a - lead * rad(60))
            start = around(side * (1.40 + .11 * lead), 1.60, a)                    # every other spoke lies outside the flange
            way = rim - start
            way /= np.linalg.norm(way)
            bend = [start + (hole - start) * (1 - q) + way * .07 * q * q for q in (0, .35, .7, 1)]
            wires.append(tube([hole - (start - hole) * 1.15, *bend, start + way * .3, start + (rim - start) * .5, rim], .038, 10))
            nipples.append(tube([rim - way * .55, rim - way * .5, rim], [.05, .085, .085], 10))
            dome = lathe([(-.03, 0), (-.03, .062), (.012, .075), (.03, .05), (.036, 0)], 16, .008)
            if out > 0:
                dome = shape(dome[0] * (-1, 1, 1), dome[1] * (-1, 1, 1), dome[2])
            heads.append(moved(dome, hole - (start - hole) * 1.05))
    rim = lathe([(-.52, 12.75, .04), (-.50, 12.45, .10), (-.22, 12.22, .12), (.22, 12.22, .12), (.50, 12.45, .10), (.52, 12.75, .04), (.40, 12.75, .02),
                 (.36, 12.5, .05), (-.36, 12.5, .05), (-.40, 12.75, .02)], 360, 1e-9)
    a = np.linspace(0, TAU, 40, endpoint=False)
    tyre = lathe([(.66 * math.sin(b), 13.05 + .68 * math.cos(b), 0) for b in a], 360, 0)
    tread = lathe([(.68 * math.sin(b), 13.05 + .70 * math.cos(b), 0) for b in np.linspace(-.72, .72, 13)] + [(.3, 13.4, 0), (-.3, 13.4, 0)], 360, 0)
    valve = tube([(0, 0, 12.3), (0, 0, 11.6), (0, 0, 11.55), (0, 0, 11.1)], [.10, .10, .07, .07], 14)
    return P.Group(solid(body, "shell", **tinted(CHROME, "wheel")), solid(oiler, "oil cap", casts_shadows=False, **BRASS), solid(ratchet, "ratchet", **STEEL), solid(join(*wires), "spokes", **CHROME),
                   solid(join(*heads, *nipples), "spoke heads", **STEEL), solid(rim, "rim", **CHROME), solid(valve, "valve", **BRASS),
                   solid(tyre, "tyre", color="#d3c19a", roughness=.65), solid(tread, "tread", color="#c2b088", roughness=.8))


# ================================================================ the gears inside
def make_sun():
    g = gear(SUN)
    body = join(plate(g, .16, -.27, .27, .012), lathe([(.27, .15), (.27, .25, .02), (.40, .25, .02), (.40, .15)], 64, 1e-9),
                lathe([(-.40, .15), (-.40, .25, .02), (-.27, .25, .02), (-.27, .15)], 64, 1e-9))
    threads = []
    for x0, x1 in ((-3.55, -2.2), (2.2, 3.55)):
        n = int((x1 - x0) / .07)
        ridge = [(x0 + (x1 - x0) * (k + f) / n, r, 0) for k in range(n) for f, r in ((0, .150), (.5, .175))]
        threads.append(lathe([(x0 - .02, 0, 0), *ridge, (x1, .15, 0), (x1, 0, 0)], 48, 0, crease=5))
    axle = join(rod(-2.25, 2.25, .165, 48), *threads)
    return P.Group(solid(body, "sun", **DARK), solid(axle, "axle", **STEEL))


def make_planets():
    group = P.Group()
    for k, a in enumerate(STANDS):
        body = join(plate(gear(PLANET, planet_phase(a)), .13, -.25, .25, .012),
                    lathe([(.24, .11), (.24, .215, 0), (.275, .20, .01), (.275, .11)], 48, 1e-9))
        group.add(P.Group(spin(solid(body, f"planet{k}", **BRASS), cage)).shift(around(0, CENTRES, a)))  # 20 teeth on 20: a turn for a turn
    return group


def make_pawls(of, count, r, height, x0, x1):
    """The catches by which a part turns the wheel, through the teeth inside its shell: up while it does, else folded in."""
    q = np.linspace(0, height / r * 1.9 + .12, 12)
    line = np.vstack([np.stack([r + height * (q / q[-1])**.8, q], 1), np.stack([np.full(12, r - .06), q[::-1]], 1)])
    fold = table((1 - caught[of]) * math.atan(height / (r * q[-1])) * 1.15)
    return [solid(turned(wedge(line, x0, x1), a), f"{of} pawl{k}", **tinted(STEEL, of)).rotate(fold, axis=FWD, about_point=around(0, r - .03, a))
            for k, a in enumerate(TAU * np.arange(count) / count)]


def make_cage():
    parts = [lathe([(-.44, .20, .02), (-.44, .78, .03), (-.32, .78, .03), (-.32, .20, .02)], 128, 1e-9),
             lathe([(-1.42, .20, .02), (-1.42, .50, .03), (-1.36, .56, .03), (-1.04, .56, .02), (-1.04, .50, .02), (-.43, .50, 0), (-.43, .20, 0)], 96, 1e-9)]
    for a in STANDS:
        parts.append(moved(lathe([(-.34, 0), (-.34, PIN, 0), (.52, PIN, .03), (.56, .07, .02), (.56, 0)], 32, 1e-9), around(0, CENTRES, a)))
    return P.Group(solid(join(*parts), "cage", **tinted(STEEL, "cage")), *make_pawls("cage", 3, .55, .19, -1.32, -1.10))


def make_ring():
    teeth = gear(RING, RING_PHASE, inside=True)
    parts = [plate(np.stack([np.full(len(teeth), 1.155), teeth[:, 1]], 1), teeth, -.27, .27, .014),
             lathe([(-.17, 1.14, 0), (-.17, 1.175, .01), (-.11, 1.175, .01), (-.11, 1.14, 0)], 160, 1e-9),
             lathe([(.11, 1.14, 0), (.11, 1.175, .01), (.17, 1.175, .01), (.17, 1.14, 0)], 160, 1e-9)]
    for k in range(4):
        a = claws + k * TAU / 4
        parts += [sector(1.045, 1.145, a - rad(9.5), a + rad(9.5), .25, 1.36), sector(.80, 1.06, a - CLAW_HALF, a + CLAW_HALF, .64, 1.36, .025)]
    return P.Group(solid(join(*parts), "ring", **tinted(STEEL, "ring")), *make_pawls("ring", 4, 1.145, .085, -.08, .08))


# ================================================================ from the chain to the clutch
def make_clutch():
    pts = []
    for k in range(4):
        c, s = math.cos(arms + k * TAU / 4), math.sin(arms + k * TAU / 4)
        arm = round_corners([(.24, -.24, .07), (.34, -ARM_HALF, .08), (.96, -ARM_HALF, .035), (.96, ARM_HALF, .035), (.34, ARM_HALF, .08)], 0, 4, closed=False)
        pts += [(x * c - y * s, x * s + y * c) for x, y in arm]
    cross = plate(polar(pts), .18, -.10, .10, .02)
    collar = lathe([(-.15, .18), (-.15, .31, .02), (.15, .31, .02), (.15, .18)], 64, 1e-9)
    return P.Group(solid(join(cross, collar), "clutch", **tinted(STEEL, "clutch")))


def make_sleeve():
    """The splined shaft along which the driver turns the clutch, 1 long: it is drawn out as they part."""
    n = 8
    line = np.array([(r, TAU * (k + f) / n) for k in range(n) for r, f in (*((.235, f) for f in np.linspace(.02, .48, 6)), *((.285, f) for f in np.linspace(.53, .97, 6)))])
    return solid(plate(line, .18, 0, 1, .001), "sleeve", **tinted(STEEL, "clutch"))


TEETH, FRONT_TEETH, PITCH = 14, 44, .508
WHEEL, FRONT = (PITCH / (2 * math.sin(math.pi / n)) for n in (TEETH, FRONT_TEETH))     # the radii at which the chain's pins go round


def sprocket_line(teeth, radius):
    """The outline of a sprocket: a seat for each roller, and flanks up to a rounded tip."""
    r, pts = .16, []
    for k in range(teeth):
        a = TAU * (k + .5) / teeth                         # a seat's middle
        seat = [(radius - r * math.cos(q), r * math.sin(q)) for q in np.linspace(-rad(62), rad(62), 9)]
        tip = [(radius + .02, .172), (radius + .085, .198), (radius + .115, .224)]
        one = [(x, -y) for x, y in tip[::-1]] + seat + tip
        pts += [(x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)) for x, y in one]
    return polar(pts)


CHAIN_X = 2.09


def make_driver():
    cap = lathe([(1.50, .30), (1.50, 1.20, .03), (1.60, 1.20, .03), (1.68, .70, .06), (1.95, .64, .03), (2.30, .64, .03), (2.30, .30)], 128, 1e-9)
    inner = lathe([(1.18, .30), (1.18, .52, .03), (1.52, .52, 0), (1.52, .30)], 96, 1e-9)
    disc = plate(sprocket_line(TEETH, WHEEL), .60, CHAIN_X - .055, CHAIN_X + .055, .022)
    snap = lathe([(2.16, .62), (2.16, .71, .02), (2.22, .71, .02), (2.22, .62)], 96, 1e-9)
    return P.Group(solid(join(cap, inner, disc), "driver", **tinted(STEEL, "driver")), solid(snap, "snap ring", **DARK))


def make_cone():
    return solid(lathe([(2.28, .17), (2.28, .50, .04), (2.42, .46, .04), (2.42, .30, .02), (2.62, .30, .02), (2.62, .17)], 72, 1e-9), "cone", **DARK)


# ---------------------------------------------------------------- the chain: round the sprocket, forwards, round the chainwheel, and back
SLOPE = rad(-9.4)                                         # from the hub down to the cranks
STEP, FRONT_STEP = TAU / TEETH, TAU / FRONT_TEETH


def loop(centres):
    """The chain round two wheels so far apart: where it meets and leaves the sprocket, and how many links each stretch has."""
    widen = math.asin((FRONT - WHEEL) / centres)
    first, last = math.pi - (SLOPE - widen), TAU - (SLOPE + widen)
    return first, last, ((last - first) / STEP, centres * math.cos(widen) / PITCH, (first + TAU - last) / FRONT_STEP)


LINKS = 2 * round(sum(loop(17.2)[2][i] for i in (0, 1, 1, 2)) / 2)
near, far = 16.0, 18.5                                    # the distance at which that many links fit
for _ in range(60):
    CRANKS = (near + far) / 2
    n = loop(CRANKS)[2]
    near, far = (CRANKS, far) if n[0] + 2 * n[1] + n[2] < LINKS else (near, CRANKS)
FIRST, LAST, (ROUND, RUN, FRONT_ROUND) = loop(CRANKS)
BOTTOM = np.array((0, CRANKS * math.cos(SLOPE), CRANKS * math.sin(SLOPE)))


def on_chain(s):
    """Where the chain is `s` links on from where it meets the sprocket, and how far it has turned over."""
    times, s = np.floor(s / LINKS), s % LINKS
    ends = np.cumsum((ROUND, RUN, FRONT_ROUND))
    c = FIRST + np.clip(s, 0, ROUND) * STEP + np.clip(s - ends[1], 0, FRONT_ROUND) * FRONT_STEP
    front = (s > ends[0] + RUN / 2) & (s < ends[2] + RUN / 2)
    r = np.where(front, FRONT, WHEEL)
    d = PITCH * np.select([s < ends[0], s < ends[0] + RUN / 2, s < ends[1], s < ends[2], s < ends[2] + RUN / 2],
                          [0 * s, s - ends[0], s - ends[1], 0 * s, s - ends[2]], s - LINKS)
    y, z = r * np.sin(c) + d * np.cos(c), r * np.cos(c) - d * np.sin(c)
    return np.stack([y + front * BOTTOM[1], z + front * BOTTOM[2]], -1), c + TAU * times


CHAIN_PHASE = .5 - FIRST / STEP                           # so that the rollers lie in the seats of both wheels
FRONT_PHASE = LAST + (CHAIN_PHASE - ROUND - RUN - .5) * FRONT_STEP
front_turn = FRONT_PHASE + angle * TEETH / FRONT_TEETH


def make_chain():
    def link(half, r, x0, x1):
        """Two plates of a link, each the outline of an 8."""
        q = np.linspace(-rad(118), rad(118), 15)
        end = np.stack([half + r * np.cos(q), r * np.sin(q)], 1)
        line = round_corners([*((y, z, 0) for y, z in end), (0, .105, .3), *((-y, -z, 0) for y, z in end), (0, -.105, .3)], 0, 6)
        line = np.stack([line[:, 1], line[:, 0]], 1)[::-1]
        return join(plate(polar(line), 0, x0, x1, .012), plate(polar(line), 0, -x1, -x0, .012))

    pin = lambda y: moved(rod(-.20, .20, .055, 16, .012), (0, y, 0))  # noqa: E731
    roller = lambda y: moved(rod(-.075, .075, .152, 28, .012), (0, y, 0))  # noqa: E731
    inner = join(link(PITCH / 2, .165, .080, .112), roller(-PITCH / 2), roller(PITCH / 2))
    outer = join(link(PITCH / 2, .165, .116, .148), pin(-PITCH / 2), pin(PITCH / 2))
    n = np.arange(LINKS) + CHAIN_PHASE + angle[:, None] / STEP                           # each link's place, at every frame
    (p0, c0), (p1, c1) = on_chain(n), on_chain(n + 1)
    place = np.concatenate([np.zeros((*n.shape, 1)), (p0 + p1) / 2], -1)
    half = (c0 + c1) / 4
    turn = np.stack([-np.sin(half), 0 * half, 0 * half, np.cos(half)], -1)
    links = P.Rows.from_samples(FPS, dict(place=place, turn=turn), which=np.arange(LINKS) % 2)
    return P.Copies([solid(inner, "inner link", **BLACK), solid(outer, "outer link", **STEEL)], links).shift(CHAIN_X * P.RIGHT)


# ================================================================ the bicycle round it
def make_side(side):
    """The end of the frame on one side, with the nuts that hold the axle."""
    a = np.linspace(0, TAU, 160, endpoint=False)
    seat, chain = rad(27), rad(90) - SLOPE
    line = np.stack([.50 + .70 * np.exp(-((a - seat) / .22)**2) + .70 * np.exp(-((a - chain) / .22)**2), a], 1)
    end = plate(line, .17, 2.70, 2.86, .03)
    stays = []
    for at, inwards, reach in ((seat, 2.0, 24), (chain, 1.55, CRANKS)):
        q = np.concatenate([.009 * np.linspace(0, 1, 8)**2, np.linspace(.012, 1, 32)])
        p = np.outer(.80 + (reach - .80) * q, around(0, 1, at)) + np.outer(2.78 - inwards * (1 - (1 - q)**2), (1, 0, 0))
        tip = np.sqrt(np.clip(1 - (1 - q / .009)**2, .01, 1)) * (q < .009) + (q >= .009)
        stays.append(tube(p, tip * (.20 + .13 * np.minimum(1, q * 5)), 32))
    hexagon = round_corners([(.40 * math.cos(b), .40 * math.sin(b)) for b in np.arange(6) * TAU / 6 + .2], .03)
    nuts = join(lathe([(2.62, .16), (2.62, .36, .02), (2.70, .36, .02), (2.70, .16)], 48, 1e-9), rod(2.86, 2.92, .47, 64, .02, .16),
                plate(polar(hexagon), .12, 2.92, 3.22, .03), lathe([(3.2, .10), (3.2, .33, .05), (3.42, .27, .07), (3.52, .12, .03), (3.52, .10)], 64, 1e-9))
    parts = [solid(join(end, *stays), f"frame{side}", color=ENAMEL, roughness=.18), solid(nuts, f"nuts{side}", **CHROME)]
    if side < 0:
        parts = [solid(shape(s[0] * (-1, 1, 1), s[1] * (-1, 1, 1), s[2]), f"{n}{side}", **look) for s, n, look in (
            (join(end, *stays), "frame", dict(color=ENAMEL, roughness=.18, opacity=table(1 - faded))), (nuts, "nuts", dict(**CHROME, opacity=table(1 - faded))))]
    return P.Group(*parts)


def make_frame():
    """What the back wheel's stays come from: the tubes that meet at the cranks."""
    up, down = around(0, 1, rad(-17)), around(0, 1, rad(47))
    lug = lathe([(-1.42, .60, .02), (-1.42, .92, .05), (1.42, .92, .05), (1.42, .60, .02)], 96, 1e-9)
    tubes = [tube([(0, 0, 0), 20 * way, 40 * way], .62, 48) for way in (up, down)]
    return solid(moved(join(lug, *tubes), BOTTOM), "frame", color=ENAMEL, roughness=.18)


def make_cranks():
    a = TAU * np.arange(300) / 300
    spider = np.stack([.62 + 2.35 * np.exp(-(np.angle(np.exp(5j * a)) / 5 / .115)**4), a], 1)
    front = plate(sprocket_line(FRONT_TEETH, FRONT), 2.86, CHAIN_X - .055, CHAIN_X + .055, .022)
    spokes = plate(spider, .3, CHAIN_X + .06, CHAIN_X + .20, .03)
    q = np.linspace(-rad(87), rad(87), 14)
    arm = polar([*((6.8 + .42 * math.cos(b), .42 * math.sin(b)) for b in q), *((-.72 * math.cos(b), -.72 * math.sin(b)) for b in q)])
    bolts = [turned(moved(rod(CHAIN_X + .18, CHAIN_X + .27, .13, 24, .02), (0, 0, 2.93)), TAU * k / 5) for k in range(5)]
    parts = [front, spokes, *bolts]
    for side in (-1, 1):
        x = sorted((side * 2.45, side * 2.87))
        parts.append(turned(join(plate(arm, 0, *x, .07), lathe([(side * 1.4, 0), (side * 1.4, .42), (side * 2.95, .42, .06), (side * 2.95, 0)], 48, 1e-9)),
                            0 if side > 0 else math.pi))
    turning = spin(solid(join(*parts), "cranks", **STEEL), front_turn)
    pedals = []
    for side in (-1, 1):
        x0, x1 = sorted((side * 3.1, side * 6.4))
        body = join(rod(*sorted((side * 2.8, side * 6.5)), .2, 24), plate(polar(round_corners([(.36, 1.25), (-.36, 1.25), (-.36, -1.25), (.36, -1.25)], .16)), 0, x0, x1, .05))
        at = table(front_turn + (0 if side > 0 else math.pi))
        pedals.append(solid(body, f"pedal{side}", **BLACK).shift((0., 6.8 * X.sin(at), 6.8 * X.cos(at))))
    return P.Group(turning, *pedals).shift(BOTTOM)


# ================================================================ how far they turned: a line of light round each
def smooth(x):
    x = X.minimum(X.maximum(x, 0), 1)
    return x * x * (3 - 2 * x)


GEARS = {LOW: .75, MIDDLE: 1.0, HIGH: 4 / 3}
GLOW = .60                                                # how bright the lines are by themselves
STAY = 1.7                                                # how long the finished lines stand
shown = sum(between(t - .7, t + TURN + STAY + .6) for t in GEARS)
swept = sum(np.where((T >= t - .7) & (T < t + 8), np.clip((T - t) / TURN, 0, 1), 0) for t in GEARS)
geared = sum(np.where((T >= t - .7) & (T < t + 8), g, 0) for t, g in GEARS.items())
lifted = np.where((T >= HIGH - .7) & (T < HIGH + 8), .2, 0)


DIAL_IN, DIAL_OUT = (CHAIN_X + .32, 1.62), (1.95, 2.15)   # where they stand on the sprocket and on the shell, and how large they are


def make_dial(x, radius, color, turns, lift, key):
    """A thin ring with its quarters marked, and the line that runs round it from the top, by so many turns."""
    size, sweep = table(np.maximum(shown, 1e-3)), table(np.maximum(turns, 1e-3) * TAU)
    up = table(lift)

    def out(a):
        return radius + up * smooth((a - TAU + .9) / .8)

    def line(u, v):
        a, r = u * sweep, .05 * size
        far = out(a) + r * X.cos(v)
        return (x + r * X.sin(v), far * X.sin(a), far * X.cos(a))

    track = lathe([(x - .010, radius - .010), (x - .010, radius + .010), (x + .010, radius + .010), (x + .010, radius - .010)], 180)
    marks = [sector(radius - (.16 if k else .24), radius - .07, b - .012 / radius, b + .012 / radius, x - .01, x + .01, .002, 2) for k, b in enumerate(np.arange(4) * TAU / 4)]
    dial = solid(join(track, *marks), f"{key} dial", color=IVORY, roughness=.5, casts_shadows=False, opacity=table(np.clip(shown, 0, 1)))

    def ball(u, v):
        r = .11 * size
        return x + r * X.cos(u), out(sweep) * X.sin(sweep) + r * X.sin(u) * X.cos(v), out(sweep) * X.cos(sweep) + r * X.sin(u) * X.sin(v)

    parts = []
    for name, f, u_range, samples in (("line", line, (0, 1), (200, 15)), ("head", ball, (0, math.pi), (17, 33))):
        node = Surface(f, u_range=u_range, v_range=(0, TAU), samples=samples, double_sided=True, casts_shadows=False, key=f"{key} {name}")
        tone = np.array([int(color[i:i + 2], 16) / 255 for i in (1, 3, 5)])**2.2             # in linear light
        node.base_color, node.roughness, node.emission = tuple(.12 * tone), .5, tuple(GLOW * tone)
        parts.append(P.Mobject(node))
    return P.Group(dial, *parts)


# ================================================================ the scene
scene = P.Scene(fps=FPS, background=BACK)

wheel_part = along(spin(make_shell(), wheel), shell_x)
cage_part = spin(P.Group(make_cage(), make_planets()), cage)
ring_part = along(spin(make_ring(), ring), ring_x)
clutch_part = along(spin(make_clutch(), angle), clutch_x)
sleeve = along(spin(make_sleeve().stretch(table(1.6 + driver_x - clutch_x), 0, about_point=P.ORIGIN), angle), clutch_x)
driver_part = along(P.Group(spin(make_driver(), angle), make_cone(), make_chain()), driver_x)
right_side = along(P.Group(make_side(1), make_frame(), make_cranks()), 13 * out_of_frame)
left_side = along(make_side(-1), np.where(faded > .998, -400, -2.5 * faded))
sun_part = make_sun()
away = np.where(shown > .004, 0, -400)                    # out of sight between the gears
way_in = along(make_dial(*DIAL_IN, LINE_IN, swept, 0 * T, "in"), driver_x + away)
way_out = along(make_dial(*DIAL_OUT, LINE_OUT, swept * geared, lifted, "out"), shell_x + away)


def turned_round_z(line, a0, a1, n=64):
    """The sheet that a line of (distance from the middle, height) sweeps from angle a0 to a1 round the vertical."""
    b = np.linspace(a0, a1, n + 1)
    points = np.array([np.stack([r * np.cos(b), r * np.sin(b), np.full(n + 1, h)], 1) for r, h in line]).reshape(-1, 3)
    i, j = (v.ravel() for v in np.meshgrid(np.arange(len(line) - 1), np.arange(n), indexing="ij"))
    i = i * (n + 1) + j
    return points, np.vstack([np.stack([i, i + n + 1, i + n + 2], 1), np.stack([i, i + n + 2, i + 1], 1)])


FLOOR = -13.76
cove = [(0, FLOOR)] + [(28 + 16 * math.sin(q), FLOOR + 16 - 16 * math.cos(q)) for q in np.linspace(0, math.pi / 2, 24)] + [(44, 70)]
backdrop = P.Group(*(P.Mesh(*turned_round_z(line, rad(a0), rad(a1)), normals="smooth", crease=1.0, color=BACK, roughness=.75, double_sided=True, key=key)
                     for key, line, a0, a1 in (("wall", cove, 45, 250), ("floor", [(0, FLOOR), (28, FLOOR), (110, FLOOR)], -110, 45))))

LAMPS = {"key": ((3.5, -7.0, 7.5), (7.0, 2.0), 18, "#ffeedb", (0, 0, 0)),              # long boxes that lie along the axle: a line of
         "top": ((-1.0, 1.0, 9.0), (10.0, .8), 12, "#ffffff", (-1, 0, 0)),              # light on everything round
         "rim": ((-7.5, 5.5, 5.0), (3.0, 6.0), 18, "#cfe4ff", (-1, 0, 0)),              # cool, from behind
         "side": ((9.0, 2.5, 1.5), (1.4, 6.0), 7, "#ffd9b0", (0, 0, 0)),
         "low": ((-1.0, -9.0, -3.0), (9.0, 1.0), 5, "#bfe0ff", (0, 0, 0)),
         "cranks": ((13.0, 29.0, 1.0), (4.0, 7.0), 8, "#fff2e0", (2, 17, -2.8)),
         "wall": ((-15.0, 12.0, 15.0), (6.0, 6.0), 3.2, "#d8ffe6", (-26, 22, -2))}
for name, (at, size, lux, color, to) in LAMPS.items():
    lamp = Light(kind="rectangle", size=size, key=f"{name} lamp", casts_shadows=name in ("key", "top"))
    lamp.translation, lamp.color = at, color
    lamp.aim(to, illuminance=lux)
    if name == "cranks":                              # only while they are in the picture
        lamp.power = float(lamp.power) * table(1 - .97 * between(4.0, CLOSE + 6.5, 2.5, 3.0))
    scene.add(P.Mobject(lamp))
fill = Light(kind="fill", key="fill")
scene.add(P.Mobject(fill))

# ---------------------------------------------------------------- the camera: places on the way, passed without a stop
VIEWS = [  # second, azimuth, elevation, distance, and what it looks at
    (0.0, -24, 7, 44, (0, 5.4, .2)), (1.2, -25, 7.5, 42, (0, 5.4, .2)), (5.6, -36, 14, 13.5, (.3, .1, 0)), (6.8, -38, 15, 13.0, (.2, 0, 0)),
    (10.2, -46, 16, 15.0, (-.8, 0, -.1)), (12.8, -33, 14, 8.0, (-.1, 0, 0)), (15.4, -27, 12, 7.6, (0, 0, 0)), *(
        view for t, turned in ((LOW, 0), (MIDDLE, -2), (HIGH, 1)) for view in (     # back to count the turns, near to see the clutch go over
            (t - .4, -48 + turned, 15, 15.7, (-1.0, .15, -.05)), (t + TURN + 1.6, -50 + turned, 15, 15.4, (-1.0, .15, -.05)),
            (t + TURN + 3.0, -42 + turned, 17, 9.4, (.45, 0, 0))))][:-1] + [
    (46.2, -38, 14, 12.5, (.1, 0, 0)), (48.2, -35, 13, 13.5, (.1, 0, 0)), (54.0, -24, 7, 42, (0, 5.4, .2)), (56.0, -23, 7, 43, (0, 5.4, .2))]


def way(values, soft=1.1):
    v = np.interp(T, [k[0] for k in VIEWS], values)
    n = int(soft * FPS)
    kernel = np.hanning(2 * n + 1)[1:-1]
    return np.convolve(np.pad(v, n - 1, mode="edge"), kernel / kernel.sum(), mode="valid")


view = scene.camera
view.set(look_at=tuple(table(way([k[4][i] for k in VIEWS])) for i in range(3)), distance=X.exp(table(way([math.log(k[3]) for k in VIEWS]))),
         azimuth=table(way([rad(k[1]) for k in VIEWS])), elevation=table(way([rad(k[2]) for k in VIEWS])), fov=28 * P.DEGREES)

# ---------------------------------------------------------------- one turn in, and how much of one comes out
numbers = []
for t, turns in {LOW: "¾", MIDDLE: "1", HIGH: "1⅓"}.items():
    there = table(between(t + TURN - .15, t + TURN + STAY + .5, .5, .5))
    for words, (x, radius), moved_by, color in (("1", DIAL_IN, driver_x, WORDS_IN), (turns, DIAL_OUT, shell_x, WORDS_OUT)):
        words = P.Text(words, font_size=66, weight=700, color=color, shadow=P.Shadow(strength=.7)).set_opacity(there)
        numbers.append(view.label(words, at=(table(x + moved_by), 0., radius + .2), side=P.UP, buff=.12))

corners = P.Rectangle(width=1.42 * P.config.frame_width, height=1.42 * P.config.frame_height, stroke_width=0,        # its ellipse goes through the frame's corners
                      fill_opacity=1,
                      fill_color=P.RadialGradient({0: (BLACK_OUT, 0), .55: (BLACK_OUT, 0), 1: (BLACK_OUT, .6)}))

scene.add(backdrop, wheel_part, cage_part, ring_part, clutch_part, sleeve, driver_part, sun_part, right_side, left_side,
          way_in, way_out, corners, *numbers)
scene.wait(LENGTH)

if __name__ == "__main__":
    P.run(scene)
