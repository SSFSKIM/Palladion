"""The statue, in metres: she stands on z = 0, looks towards -y, and her right arm, the torch's, is at -x."""

import numpy as np
from scipy.interpolate import PchipInterpolator

from sdf import F, box, capsule, chain, clamp, ellipsoid, frame, length, openness, smax, smin, step, wob  # noqa: F401
from sdf import mesh as net

Z = np.array([-1., 0, 2, 5, 9, 13, 17, 20, 22.5, 25, 26.6, 27.6, 28.2])
WIDE = PchipInterpolator(Z, [5.7, 5.65, 5.5, 5.15, 4.95, 4.9, 4.75, 4.15, 3.95, 4.15, 3.6, 2.4, 1.2])
DEEP = PchipInterpolator(Z, [5.0, 4.95, 4.8, 4.45, 4.2, 4.15, 4.0, 3.5, 3.35, 3.2, 2.5, 1.8, 1.0])
ASIDE = PchipInterpolator(Z, [.1, .1, .1, .15, .2, .3, .35, .25, .1, .0, .0, .0, .0])
BACK = PchipInterpolator(Z, [.3, .3, .3, .25, .1, .0, .0, .1, .2, .25, .3, .3, .3])


def look(table, z):
    zs = np.linspace(-1, 28.2, 600)
    return np.interp(z, zs, table(zs)).astype(F)


def ridge(phase, sharp=.75):
    """Cloth across its folds, 0 to 1: round on top, narrow between."""
    phase = phase + .3 * np.sin(2 * phase)
    v = np.sin(phase)
    return (np.maximum(np.sqrt(v * v + F(.08)) - F(.2828), 0) * F(1.32)) ** F(sharp)


def soft(phase):
    return .5 + .5 * np.sin(phase)


def around(p):
    """How far round the body from the front, radians, towards her left; and the distance to the bare body."""
    x, y, z = p.T
    a, b = look(WIDE, z), look(DEEP, z)
    dx, dy = x - look(ASIDE, z), y - look(BACK, z)
    q = np.stack([dx / a, dy / b], -1)
    k0 = length(q)
    k1 = np.sqrt((dx / a**2) ** 2 + (dy / b**2) ** 2)
    return np.arctan2(dx / a, -dy / b), k0 * (k0 - 1) / np.maximum(k1, 1e-3)


def curve(xs, ys):
    f = PchipInterpolator(np.radians(xs), ys)
    t = np.linspace(-np.pi, np.pi, 720)
    v = f(t).astype(F)
    return lambda psi: np.interp(psi, t, v).astype(F)


HEM = curve([-180, -120, -80, -40, 0, 40, 80, 130, 180], [3.4, 5.0, 8.2, 7.6, 5.8, 4.0, 3.0, 2.8, 3.4])
TOP = curve([-180, -130, -95, -60, -20, 20, 50, 75, 100, 150, 180], [25.5, 23, 19.3, 18.2, 18.6, 19.9, 21.2, 24.0, 27.4, 27.4, 25.5])


def robe(p):
    """The gown and the cloak over it, without arms."""
    x, y, z = p.T
    psi, d = around(p)
    # what the body does to them
    d = smin(d, ellipsoid(p, (-1.9, -2.9, 10.5), (1.9, 1.9, 5.2)), 1.6)        # her right knee, bent
    d = smin(d, ellipsoid(p, (1.6, -2.3, 24.0), (1.65, 1.5, 1.6)), 1.3)
    d = smin(d, ellipsoid(p, (-1.6, -2.3, 24.0), (1.65, 1.5, 1.6)), 1.3)
    d = smin(d, capsule(p, (-3.7, .3, 25.6), (3.7, .3, 25.5), 1.75), 1.4)
    w1, w2 = wob(3, x, y, z, scale=5), wob(4, x, y, z, scale=2.2)

    # the gown: long pleats from the girdle to the ground, and from the shoulders to the girdle
    low = 19 * psi + 1.3 * w1 + .5 * w2 + .12 * (z - 10) * np.sin(3 * psi)
    amp = (.42 + .22 * step(9, 0, z)) * (1 + .5 * wob(5, psi * 6, z * .12))
    gown = amp * ridge(low) + .07 * soft(5 * low + 4 * w2)
    left = x > 0
    px = np.where(left, 2.7, -2.7)
    fan = np.arctan2((x - px) * np.where(left, -1, 1), np.maximum(28.0 - z, .3))
    high = 13 * fan + .7 * w1
    far = np.sqrt((x - px) ** 2 + (28.0 - z) ** 2)
    chest = (.27 * ridge(high) + .03 * soft(5 * high + 2 * w2)) * step(1.6, 3.6, far)
    t = step(20.8, 19.6, z)
    girdle = -.35 * np.exp(-((z - 20.4) / .8) ** 2)
    d_gown = d - (chest * (1 - t) + gown * t + girdle)

    # the cloak: folds that sweep down from her left forearm, long ones behind
    s = psi * 5.0
    u, v = 6.3 - s, 23.5 - z
    away = np.sqrt(u * u + v * v)
    sweep = np.arctan2(v, np.maximum(u, .02) + 1e-3)
    sw = 13.5 * (sweep + .045 * away * np.sin(1.25 * sweep + .4)) + .8 * w1 + .35 * w2
    front = (.34 + .05 * away) * (1 + .4 * wob(6, sweep * 5, away * .15)) * ridge(sw, .8) + .08 * soft(4.4 * sw + 3 * w2)
    hang = 15 * psi + 1.2 * w1 + .5 * w2
    behind = .55 * (1 + .4 * wob(7, psi * 4, z * .1)) * ridge(hang, .8) + .07 * soft(5 * hang + 4 * w2)
    b = np.maximum(step(np.radians(58), np.radians(85), psi), step(np.radians(-85), np.radians(-118), psi))
    folds = front * (1 - b) + behind * b
    hem = HEM(psi) + .5 * (folds - .4) + .25 * w2
    top = TOP(psi)
    cloak = d - .34 - folds
    cloak = smax(smax(cloak, (hem - z) * .9, .18), (z - top) * .8, .5)
    d_all = smin(d_gown, cloak, .12)

    # its upper edge, rolled, across the waist
    along = 7.5 * psi
    r = .62 + .16 * np.sin(1.1 * along + 1) * np.cos(.4 * along)
    a, c = d - .55, (z - top + .1) * .92
    twist = np.arctan2(c, a)
    roll = np.sqrt(a * a + c * c) - r - .12 * ridge(1.5 * twist + .9 * along + .8 * w2)
    ends = np.maximum(psi - np.radians(100), np.radians(-128) - psi) * 5
    d_all = smin(d_all, smax(roll, ends, .5), .22)
    return d_all


# where the arms go
SHOULDER, ELBOW, WRIST, FIST = (-3.7, .2, 26.0), (-5.95, -.4, 31.7), (-6.35, -.75, 36.9), (-6.55, -1.15, 38.55)
TORCH_X, TORCH_Y = -6.6, -1.35
LEFT = (3.9, .3, 25.6), (6.0, .9, 20.7), (6.15, -1.5, 19.7)
TABLET = np.array((6.05, -3.5, 22.6))
TABLET_AXES = frame((.86, .47, .18), (0, 0, 0.001), (-.20, .0, .98))
_n = np.cross(TABLET_AXES[2], TABLET_AXES[0])
TABLET_AXES = frame(TABLET_AXES[0], -_n, np.cross(TABLET_AXES[0], _n))     # across its face, out of it, up it


def sleeve(p):
    """Her right arm, raised: the sleeve has slid down to below the elbow."""
    a, b = np.asarray(SHOULDER, F), np.asarray(ELBOW, F)
    x, y, z = p.T
    ab = b - a
    long = float(np.linalg.norm(ab))
    e = ab / long
    t = (p - a) @ e
    q = p - a - t[:, None] * e
    ang = np.arctan2(q[:, 1], q[:, 0])
    w = wob(11, x, y, z, scale=3.2)
    s = clamp(t / long, -.4, 1.12)
    r = np.interp(s, [-.4, 0, .35, .7, 1.0, 1.12], [2.05, 2.0, 1.72, 1.48, 1.42, 1.32]).astype(F)
    sag = .75 * clamp(np.cos(ang - .1)) * step(-.1, .35, s) * step(1.2, .7, s)      # it hangs on the inner side
    ph = 1.7 * t + 1.6 * np.cos(ang - .1) + 2.2 * w
    fold = ((.36 + .16 * np.sin(1.3 * t + 1.5 * ang)) * ridge(ph, .85) + .13 * ridge(2.1 * ph + 2.5 * w + ang)) * step(1.2, .6, s) + .03 * soft(6 * ph + 3 * w)
    d = length(q) - r - sag - fold
    d = smax(d, t - long * 1.05 - .35 * np.sin(2 * ang), .15)
    return smax(d, -t - 2.2, 1.0)


def right_arm(p):
    d = chain(p, [SHOULDER, ELBOW, WRIST], [1.5, 1.22, .74], .8)
    m = (np.asarray(ELBOW) * .62 + np.asarray(WRIST) * .38)
    d = smin(d, ellipsoid(p, m + (.05, .1, 0), (1.22, 1.15, 2.1)), .7)     # the forearm's muscle
    palm = ellipsoid(p, (FIST[0] + .35, FIST[1] + .55, FIST[2] - .2), (.72, .62, 1.15))
    d = smin(d, palm, .5)
    c = np.array((TORCH_X, TORCH_Y, 0))
    for k in range(4):                                                      # four fingers round the handle
        z = 37.75 + .47 * k
        pts = [c + (.80 * np.cos(a), .80 * np.sin(a), z + .10 * np.sin(a)) for a in np.radians([35, -10, -60, -110, -160, -200])]
        f = chain(p, pts, [.30, .29, .28, .27, .25, .21], .12)
        d = smin(d, f, .10)
    thumb = chain(p, [(-5.95, -.9, 37.5), (-6.0, -1.75, 38.3), (-6.35, -2.2, 39.1)], [.36, .30, .23], .15)
    return smin(d, thumb, .12)


def torch(p):
    x, y, z = p.T
    q = np.stack([x - TORCH_X, y - TORCH_Y], -1)
    r = length(q)
    ang = np.arctan2(q[:, 1], q[:, 0])
    prof = np.interp(z, [36.55, 36.65, 36.9, 37.1, 37.3, 38.9, 40.2, 40.8, 41.1, 41.25, 41.5, 41.55, 41.9, 42.2, 42.5],
                     [.02, .26, .36, .28, .44, .50, .62, 1.15, 1.75, 1.85, 1.85, 1.15, 1.2, 1.3, 1.05]).astype(F)
    d = (r - prof - .035 * np.cos(14 * ang) * step(37.2, 37.6, z) * step(40.4, 39.8, z)) * .7
    d = np.maximum(d, np.maximum(36.55 - z, z - 42.5))
    return d


def flame(p):
    x, y, z = p.T
    h = clamp((z - 42.3) / 3.9, -.1, 1.2)
    cx = TORCH_X + .22 * np.sin(3.2 * h + .4) * h
    cy = TORCH_Y + .18 * np.sin(2.6 * h + 2) * h
    qx, qy = x - cx, y - cy
    r, ang = np.sqrt(qx * qx + qy * qy), np.arctan2(qy, qx)
    prof = np.interp(h, [-.1, 0, .12, .3, .5, .7, .85, .95, 1.0, 1.2], [.6, .85, 1.12, 1.25, 1.08, .74, .42, .17, .03, -.3]).astype(F)
    lick = ridge(2.5 * ang + 5.2 * h + .5 * np.sin(5 * h), .8)
    d = r - prof * (.80 + .30 * lick) - .05 * ridge(6 * ang + 9 * h) * prof
    return np.maximum(d * .75, 42.3 - z)


def left_arm(p):
    x, y, z = p.T
    w = wob(12, x, y, z, scale=2.0)
    d = chain(p, LEFT, [1.7, 1.5, 1.15], .9)
    ph = 2.0 * z + 1.1 * x + 1.2 * w
    d = d - .22 * ridge(ph) - .04 * soft(5 * ph + 2 * w)                     # the cloak over it
    fore = chain(p, [(6.15, -1.2, 19.7), (6.42, -2.85, 19.15)], [.88, .58], .3)
    d = smin(d, fore, .3)
    # what hangs from the forearm
    a, b = 1.75, 2.3
    qx, qy = x - 5.35, y + 1.0
    ang = np.arctan2(qx / a, -qy / b)
    k0 = np.sqrt((qx / a) ** 2 + (qy / b) ** 2)
    flare = 1 + .16 * step(18, 6, z)
    e = (k0 - flare) * 1.6
    ph = 6.5 * ang + .9 * wob(13, x, y, z * .5, scale=3) + .10 * z
    e = e - .40 * ridge(ph, .8) - .05 * soft(5 * ph + 2 * w)
    low = 6.2 + 1.7 * ang * .6 + .7 * ridge(ph)
    e = smax(smax(e, low - z, .15), z - 20.6, .9)
    return smin(d, e, .35)


_arc = lambda cx, cy, rx, ry, a, b: [(cx + rx * np.cos(t), cy + ry * np.sin(t)) for t in np.radians(np.linspace(a, b, 9))]  # noqa: E731
LETTERS = {"J": [[(.55, 1), (.55, .25), *_arc(.3, .25, .25, .25, 0, -160)]], "U": [[(0, 1), (0, .3), *_arc(.32, .3, .32, .3, 180, 360), (.64, 1)]],
           "L": [[(0, 1), (0, 0), (.5, 0)]], "Y": [[(0, 1), (.33, .5), (.66, 1)], [(.33, .5), (.33, 0)]], "I": [[(0, 1), (0, 0)]],
           "V": [[(0, 1), (.33, 0), (.66, 1)]], "M": [[(0, 0), (.08, 1), (.42, .15), (.76, 1), (.84, 0)]],
           "D": [[(0, 0), (0, 1), (.2, 1), *_arc(.2, .5, .45, .5, 90, -90), (0, 0)]], "C": [_arc(.4, .5, .4, .5, 50, 310)],
           "X": [[(0, 0), (.62, 1)], [(0, 1), (.62, 0)]]}


def words():
    """The strokes of JULY IV MDCCLXXVI on the tablet, each a segment (x0, z0, x1, z1) of its face."""
    out = []
    for line, z in (("JULY", 1.62), ("IV", .42), ("MDCC", -.78), ("LXXVI", -1.98)):
        size, gap = .82, .30
        wide = [max(x for s in LETTERS[c] for x, _ in s) * size for c in line]
        x = -(sum(wide) + gap * (len(line) - 1)) / 2
        for c, w in zip(line, wide):
            for s in LETTERS[c]:
                out += [(x + a[0] * size, z + a[1] * size, x + b[0] * size, z + b[1] * size) for a, b in zip(s, s[1:])]
            x += w + gap
    return np.array(out, F)


WORDS = words()


def tablet(p):
    q = (p - TABLET.astype(F)) @ TABLET_AXES.T
    d = box(q, (2.05, .31, 3.55), .10)
    inner = box(q - np.array((0, .31, 0), F), (1.76, .09, 3.24), .03)    # a border round its face
    d = smax(d, -inner, .04)
    near = np.flatnonzero((d < .3) & (q[:, 1] > 0))
    if len(near):
        x, z = q[near, 0], q[near, 2]
        ink = np.full(len(near), 9, F)
        for x0, z0, x1, z1 in WORDS:
            dx, dz = x1 - x0, z1 - z0
            t = clamp(((x - x0) * dx + (z - z0) * dz) / (dx * dx + dz * dz + 1e-9))
            ink = np.minimum(ink, np.sqrt((x - x0 - t * dx) ** 2 + (z - z0 - t * dz) ** 2))
        d[near] = smax(d[near], -np.maximum(ink - .062, .13 - q[near, 1]), .02)
    return d


def left_hand(p):
    """Her fingers come round the lower edge and lie on its face."""
    q = (p - TABLET.astype(F)) @ TABLET_AXES.T
    d = None
    for k, (up, r) in enumerate(((-2.80, .22), (-2.50, .24), (-2.42, .24), (-2.66, .23))):
        x = -.95 + .47 * k
        f = chain(q, [(x, -.42, -3.62), (x, .10, -3.86), (x + .02, .46, -3.42), (x + .05, .42, up)], [r + .05, r + .03, r, r - .06], .10)
        d = f if d is None else smin(d, f, .05)
    palm = ellipsoid(q, (-.25, -.62, -3.35), (1.02, .34, .62))
    return smin(d, palm, .25)


HEAD = np.array((.05, -.35, 31.2))
TO_HEAD = np.array((1, -1, 1), F)


def head(p):
    """Her head and neck. In its own axes x is to her left, y forward, z up."""
    q = (p - HEAD.astype(F)) * TO_HEAD
    x, y, z = q.T
    m = np.stack([np.sqrt(x * x + 1e-4), y, z], -1)
    ax = m[:, 0]
    skull = ellipsoid(q, (0, -.35, .75), (1.62, 1.95, 1.75))
    face = ellipsoid(q, (0, .33, -.60), (1.34, 1.42, 2.00))
    d = smin(skull, face, .7)
    d = smin(d, ellipsoid(m, (.70, .45, -1.50), (.60, .95, .68)), .6)          # the jaw
    d = smin(d, ellipsoid(q, (0, 1.38, -2.16), (.46, .40, .38)), .55)           # the chin
    d = smin(d, ellipsoid(m, (.78, .98, -.50), (.50, .56, .52)), .5)           # the cheeks
    # the eyes: a hollow under a straight brow, the ball, and lids over it
    d = smin(d, chain(m, [(.10, 1.68, .38), (.62, 1.58, .50), (1.08, 1.24, .38)], [.13, .13, .10], .1), .26)
    d = smax(d, -ellipsoid(m, (.60, 1.84, .0), (.50, .32, .30)), .16)
    c = np.array((.60, 1.21, -.03), F)
    e = m - c
    r = length(e)
    across = (ax - .60) / .47
    ball = r - .40
    upper = .205 - .22 * across * across                                       # where the lids end
    lower = -.165 + .13 * across * across
    lid = smax(r - .462, -(z + .02 - upper) * .8, .05)
    under = smax(r - .445, (z + .02 - lower) * .8, .03)
    eye = np.minimum(ball, np.minimum(lid, under))
    d = smin(d, np.maximum(eye, np.abs(across) * .47 - .49), .06)
    # the nose, straight from the brow
    d = smin(d, chain(q, [(0, 1.60, .45), (0, 1.80, -.05), (0, 2.02, -.60)], [.17, .15, .175], .15), .16)
    d = smin(d, ellipsoid(m, (.175, 1.80, -.66), (.125, .20, .125)), .09)
    d = smax(d, -ellipsoid(m, (.10, 1.90, -.80), (.065, .11, .06)), .04)
    # the mouth, shut, its corners a little down
    d = smin(d, ellipsoid(q, (0, 1.36, -1.30), (.62, .34, .44)), .35)
    zz = z + .10 * ax * ax
    lips = np.stack([x, y + .22 * ax * ax, zz], -1)
    d = smin(d, ellipsoid(lips, (0, 1.655, -1.155), (.50, .165, .105)), .07)
    d = smin(d, ellipsoid(lips, (0, 1.655, -1.365), (.40, .180, .125)), .08)
    d = smax(d, -ellipsoid(lips, (0, 1.90, -1.262), (.62, .17, .024)), .05)
    d = smax(d, -ellipsoid(q, (0, 1.88, -1.66), (.40, .20, .10)), .22)
    d = smax(d, -capsule(q, (0, 1.80, -.86), (0, 1.80, -1.04), .055), .08)
    # the neck
    neck = chain(q, [(0, -.35, -.9), (0, -.55, -3.0), (0, -.65, -4.6)], [1.20, 1.18, 1.75], .8)
    return smin(d, neck, .4)


def hair(p):
    """Parted in the middle, in waves over the ears to a knot behind, and locks on the neck."""
    q = (p - HEAD.astype(F)) * TO_HEAD
    x, y, z = q.T
    m = np.stack([np.sqrt(x * x + 1e-4), y, z], -1)
    ax = m[:, 0]
    d = ellipsoid(q, (0, -.42, .70), (1.96, 2.12, 1.95))
    d = smin(d, ellipsoid(m, (1.38, .05, -.35), (.52, 1.0, .95)), .5)
    d = smin(d, ellipsoid(q, (0, -2.0, -.55), (1.05, .95, .95)), .5)
    w = wob(21, ax, y, z, scale=1.3)
    out = np.arctan2(ax, 1.9 - z) * 1.0                                        # from the parting outwards and down
    strand = 13 * (z + .55 * ax * ax * .5 - .35 * y) + 1.6 * np.sin(4.2 * ax + 1.2 * y) + 1.2 * w
    wave = .10 * soft(3.6 * ax - 1.6 * y + 2.2 * z + 1.2 * w) + .02 * out
    parting = .16 * np.exp(-(ax / .13) ** 2) * step(-1.2, .4, y)
    d = d - wave - .065 * ridge(.5 * strand, .8) + parting
    # the face is free: an arch over the brow, down in front of the ears
    line = 1.30 - .42 * ax * ax - .9 * clamp(ax - .95, 0, 2)
    face = smax(.35 - .10 * ax - y, z - line, .3)
    d = smax(d, -face, .14)
    for k, (a, b) in enumerate((((1.40, -.30, -1.1), (1.55, .0, -3.5)), ((1.12, -.95, -1.3), (1.32, -.70, -3.9)))):
        t = clamp((a[2] - z) / (a[2] - b[2]))
        cx = a[0] + (b[0] - a[0]) * t + .09 * np.cos(9 * t + k)
        cy = a[1] + (b[1] - a[1]) * t + .09 * np.sin(9 * t + k)
        e = np.sqrt((ax - cx) ** 2 + (y - cy) ** 2) - .30 * (1 - .5 * t) - .06 * np.sin(20 * t + 2 * np.arctan2(y - cy, ax - cx))
        d = smin(d, np.maximum(e * .8, np.maximum(z - a[2] - .3, b[2] - z)), .12)
    return d


CROWN = HEAD + np.array((0, .30, 1.72))
_up = np.array((0, .24, .971))                                               # it sits back on her head
CROWN_AXES = frame((1, 0, 0), np.cross(_up, (1, 0, 0)) * -1, _up)            # to her left, forward, up


def crown_place(p):
    q = (p - CROWN.astype(F)) @ CROWN_AXES.T
    x, y, z = q.T
    return x, y, z, np.sqrt(x * x + (y / 1.06) ** 2), np.arctan2(x, y)


def crown(p):
    x, y, z, r, ang = crown_place(p)
    front = step(np.radians(150), np.radians(80), np.abs(ang))
    R = 2.14 + .20 * z
    high = .26 + .40 * front
    band = np.maximum(np.abs(r - R) - .17, np.abs(z) - high)
    lip = np.minimum(np.sqrt((r - R - .10) ** 2 + (z - high) ** 2) - .13, np.sqrt((r - R - .10) ** 2 + (z + high) ** 2) - .15)
    # the windows, five and twenty of them
    k = np.radians(165) / 25
    a = ang / k
    da = (a - np.round(a)) * k * R
    window = np.maximum(np.maximum(np.abs(da) - .080, np.abs(z - .06) - .30), np.where(np.abs(np.round(a)) > 12, 1, -1))
    window = np.maximum(window, R - .06 - r)
    band = smax(band, -window, .02)
    return smin(band, lip, .05) * .9


def in_a_window(p):
    x, y, z, r, ang = crown_place(p)
    k = np.radians(165) / 25
    a = ang / k
    da = (a - np.round(a)) * k * 2.14
    return (np.abs(da) < .085) & (np.abs(z - .06) < .30) & (np.abs(np.round(a)) < 13) & (r < 2.14 + .2 * z + .02) & (r > 2.14 + .2 * z - .14)


RAYS = np.radians([-81, -54, -27, 0, 27, 54, 81])


def rays():
    """The seven rays, each a long four-sided spike: points and triangles, flat."""
    points, faces = [], []
    t = np.radians(47)
    n = np.array((0, -np.sin(t), np.cos(t)))
    for a in RAYS:
        e = np.array((np.sin(a), np.cos(a) * np.cos(t), np.cos(a) * np.sin(t)))
        s = np.cross(n, e)
        base = np.array((np.sin(a) * 1.95, np.cos(a) * 2.05, .30))
        long = 3.35 if abs(a) < 1.2 else 3.1
        k = len(points)
        ring = [base + s * .27, base + n * .17, base - s * .27, base - n * .17]
        tip = [base + e * long + v for v in (s * .012, n * .012, -s * .012, -n * .012)]
        points += [CROWN + v @ CROWN_AXES for v in ring + tip]
        for j in range(4):
            m = (j + 1) % 4
            faces += [(k + j, k + j + 4, k + m + 4), (k + j, k + m + 4, k + m)]
        faces += [(k + 4, k + 7, k + 6), (k + 4, k + 6, k + 5)]
    points, faces = np.array(points), np.array(faces)
    c = points.reshape(-1, 8, 3).mean(1).repeat(8, 0).reshape(-1, 3)
    a, b, d = (points[faces[:, i]] for i in range(3))
    out = (np.cross(b - a, d - a) * (a - c[faces[:, 0]])).sum(1) < 0
    faces[out] = faces[out][:, ::-1]
    return points, faces


def fittings():
    """What is straight: the tablet, the border round its face, its letters, and the railing of the torch."""
    import iron

    def at(x, y, z):
        return TABLET + np.array((x, y, z)) @ TABLET_AXES

    w, h, front = 2.05, 3.55, .27
    face = TABLET_AXES[1]
    slab = iron.beams([(at(-w, 0, 0), at(w, 0, 0), 2 * front, 2 * h)], face)
    border = iron.beams([(at(-w, .02, s * (h - .13)), at(w, .02, s * (h - .13)), .66, .26) for s in (-1, 1)]
                        + [(at(s * (w - .13), .02, -h + .2), at(s * (w - .13), .02, h - .2), .66, .26) for s in (-1, 1)], face)
    def longer(x0, z0, x1, z1):                                                # so that strokes meet at their corners
        k = .025 / np.hypot(x1 - x0, z1 - z0)
        return at(x0 - k * (x1 - x0), front, z0 - k * (z1 - z0)), at(x1 + k * (x1 - x0), front, z1 + k * (z1 - z0)), .03, .14

    letters = iron.beams([longer(*w) for w in WORDS if np.hypot(w[2] - w[0], w[3] - w[1]) > 1e-3], face)
    t = np.arange(48) * 2 * np.pi / 48
    ring = lambda z, r: np.stack([TORCH_X + r * np.cos(t), TORCH_Y + r * np.sin(t), np.full(48, z)], -1)  # noqa: E731
    posts = [(a, b, .10, .10) for a, b in zip(ring(41.4, 1.78)[::3], ring(42.3, 1.78)[::3])]
    return slab, border, letters, iron.join([iron.strap(ring(42.3, 1.78), .15, closed=True), iron.beams(posts)])


def body(p):
    d = smin(robe(p), sleeve(p), .5)
    d = smin(d, left_arm(p), .25)
    return np.maximum(d, -p[:, 2])


def bust(p):
    d = smin(head(p), hair(p), .06)
    return np.minimum(d, crown(p))
