"""A whale and a bear on the wrong side of a barrier. She comes up from the dark under him; then both go over it.

`look.slang` beside this file is the light and the materials, `bear.py` the bear.
"""
import math

import bear as B
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Camera, Group, Light

FPS, CUT, END = 60, 4.6, 8.0
t = X.time()
scene = P.Scene(fps=FPS, look="vivid")
seconds = np.arange(0, int(END * FPS) + 1) / FPS
rng = np.random.default_rng(5)


# ---------------------------------------------------------------- motion: worked out a value a frame, and read as tables
def table(lo, hi, values):
    return X.SampledTable(lo, hi, values)


def smooth(points, at):
    """A smooth curve that never goes beyond its (x, y) points."""
    x, y = np.array(points, float).T
    d = np.diff(y) / np.diff(x)
    m = np.r_[0, np.where(d[:-1] * d[1:] > 0, 2 * d[:-1] * d[1:] / np.where(d[:-1] + d[1:] == 0, 1, d[:-1] + d[1:]), 0), 0]
    m[0], m[-1] = d[0], d[-1]
    at = np.clip(at, x[0], x[-1])
    k = np.clip(np.searchsorted(x, at, "right") - 1, 0, len(x) - 2)
    h = x[k + 1] - x[k]
    s = (at - x[k]) / h
    return y[k] * (1 + 2 * s) * (1 - s)**2 + h * m[k] * s * (1 - s)**2 + y[k + 1] * s * s * (3 - 2 * s) + h * m[k + 1] * s * s * (s - 1)


def keyed(*keys):
    """Rows, one a frame, through (second, value) or (second, (x, y, z)); it stands still before the first and after the last."""
    when = [k for k, _ in keys]
    rows = np.array([np.atleast_1d(v) for _, v in keys], float)
    got = []
    for c in rows.T:
        pts = [(when[0] - .3, c[0]), *zip(when, c), (when[-1] + .3, c[-1])]
        got.append(smooth(pts, seconds))
    out = np.stack(got, 1)
    k = np.array([1, 4, 6, 4, 1.]) / 16                       # and no corner at a key
    for _ in range(12):
        out = np.stack([np.convolve(np.pad(c, 2, "edge"), k, "valid") for c in out.T], 1)
    return out


def ease(a, b, x):
    s = np.clip((x - a) / (b - a), 0, 1)
    return s * s * s * (s * (6 * s - 15) + 10)


def follow(rows):
    got = tuple(X.sampled(table(0, END, rows[:, k]), t) for k in range(rows.shape[1]))
    return got if len(got) > 1 else got[0]


def qmul(a, b):
    return np.stack(B.times(a.T, b.T), 1)


def qrot(q, v):
    u = q[:, :3]
    v = np.broadcast_to(v, u.shape)
    w = 2 * np.cross(u, v)
    return v + q[:, 3:] * w + np.cross(u, w)


def angles(yaw=0., pitch=0., roll=0.):
    y, p, r = (np.broadcast_to(np.ravel(a), seconds.shape) for a in (yaw, pitch, roll))
    return np.stack(B.euler(y, p, r), 1)


def between(a, b, s):
    b = np.where((a * b).sum(1, keepdims=True) < 0, -b, b)
    q = a * (1 - s) + b * s
    return q / np.linalg.norm(q, axis=1)[:, None]


def aimed(eye, aim, roll=0.):
    f = aim - eye
    f /= np.linalg.norm(f, axis=1)[:, None]
    r = np.cross(f, (0, 0, 1.0))
    r /= np.linalg.norm(r, axis=1)[:, None]
    u = np.cross(r, f)
    a = np.broadcast_to(roll, seconds.shape)[:, None]
    r, u = np.cos(a) * r + np.sin(a) * u, np.cos(a) * u - np.sin(a) * r
    m = np.stack([r, u, -f], -1)
    w = np.sqrt(np.maximum(1e-9, 1 + m[:, 0, 0] + m[:, 1, 1] + m[:, 2, 2])) / 2
    q = np.stack([m[:, 2, 1] - m[:, 1, 2], m[:, 0, 2] - m[:, 2, 0], m[:, 1, 0] - m[:, 0, 1], 4 * w * w], 1) / (4 * w[:, None])
    for k in range(1, len(q)):
        if q[k] @ q[k - 1] < 0:
            q[k] = -q[k]
    return q


def reach(at, way, size, root, second, end, target, first, low, high):
    """A limb of two bones that puts its `end` on `target`, frame by frame: the turns (pitch, roll) of the first and the bend of the
    second. `root` is the joint on the body, `second` the next one from there, `end` the paw from that; `first` a guess. No joint
    goes beyond `low` and `high`."""
    inv = way * (-1, -1, -1, 1)
    goal = qrot(inv, target - at) / size - np.asarray(root)
    x = np.stack([np.broadcast_to(np.ravel(f), seconds.shape) for f in first], 1).astype(float)

    def tip(x):
        a = angles(0, x[:, 0], x[:, 1])
        return qrot(a, np.asarray(second) + qrot(angles(0, x[:, 2], 0), np.asarray(end)))
    guess = x
    for _ in range(40):
        e, got = tip(x) - goal, np.zeros((len(x), 3, 3))
        for k in range(3):
            d = np.zeros(3)
            d[k] = 1e-4
            got[:, :, k] = (tip(x + d) - tip(x - d)) / 2e-4
        tr = got.transpose(0, 2, 1)
        x = x - np.clip(np.linalg.solve(tr @ got + 1.5e-3 * np.eye(3), tr @ e[..., None] + 1.5e-3 * (x - guess)[..., None])[..., 0], -.3, .3)
        x = np.clip(x, low, high)
    for _ in range(3):                                               # and none of it in a jerk
        x = np.stack([np.convolve(np.pad(c, 2, "edge"), np.array([1, 4, 6, 4, 1.]) / 16, "valid") for c in x.T], 1)
    return x[:, :1], x[:, 1:2], x[:, 2:]


# ---------------------------------------------------------------- the whale: a formula of (u, v), so that she can bend
LONG, NECK = 14.0, .27
BACK = [(0, .003), (.012, .011), (.05, .021), (.1, .030), (.15, .043), (.175, .053), (.2, .056), (.25, .064), (.3, .071), (.4, .077), (.5, .074), (.6, .067), (.64, .074), (.675, .057), (.70, .049), (.8, .032), (.9, .021), (.965, .012), (1, .001)]
BELLY = [(0, .006), (.012, .022), (.05, .046), (.1, .070), (.16, .089), (.2, .097), (.25, .102), (.3, .103), (.4, .097), (.5, .082), (.6, .062), (.7, .044), (.8, .029), (.9, .02), (.965, .011), (1, .001)]
SIDE = [(0, .006), (.012, .024), (.05, .043), (.1, .058), (.16, .072), (.2, .080), (.25, .087), (.3, .091), (.4, .089), (.5, .077), (.6, .058), (.7, .038), (.8, .022), (.9, .012), (.965, .007), (1, .001)]
fine = np.linspace(0, 1, 700)
PROFILE = {k: smooth(p, fine) * LONG for k, p in dict(back=BACK, belly=BELLY, side=SIDE).items()}
back, belly, side = (table(0, 1, v) for v in PROFILE.values())
GAUSS = [(.046910077, .118463443), (.230765345, .239314335), (.5, .284444444), (.769234655, .239314335), (.953089923, .118463443)]


def spine(bend):
    """The middle line, turned by the angle bend(q) at q behind the neck: the place and the way at s."""
    def at(s):
        q = X.maximum(s - NECK, 0.)
        x = LONG * (X.maximum(NECK - s, 0.) - q * sum(w * X.cos(bend(q * g)) for g, w in GAUSS))
        return x, -LONG * q * sum(w * X.sin(bend(q * g)) for g, w in GAUSS), bend(q)
    return at


def lips(s):
    return 1.40 - 1.6 * s + 90 * s * s * s


def jaw(m, s, v):
    """The lower jaw stands out round the upper one."""
    a = m.abs(v) if m is np else X.where(v < 0, -v, v)
    step = m.clip((a - lips(s)) / .10 + .5, 0, 1)
    here = m.clip((.235 - s) / .05, 0, 1) * m.clip(s / .02, 0, 1)
    return 1 + here * (.15 * step * step * (3 - 2 * step) * m.clip((3.0 - a) / 1.2, 0, 1) - .04)


def on_whale(s, v):
    """A point of the unbent skin, in numbers."""
    up, dn, w = (np.interp(s, fine, PROFILE[k]) for k in PROFILE)
    k = jaw(np, s, v)
    c = np.cos(v)
    return np.stack([LONG * (NECK - s), w * np.sin(v) * k, np.where(c > 0, up, dn) * c * (1 + (k - 1) * .5)], -1)


def body(bend, hide):
    line = spine(bend)

    def place(u, v):
        x, z, a = line(u)
        c, k = X.cos(v), jaw(X, u, v)
        h = X.where(c > 0, X.sampled(back, u), X.sampled(belly, u)) * c * (1 + (k - 1) * .5)
        return x - X.sin(a) * h, X.sampled(side, u) * X.sin(v) * k, z + X.cos(a) * h
    return P.ParametricSurface(place, u_range=(0, 1), v_range=(-P.PI, P.PI), resolution=(300, 150), material=hide)


LEAD = [(0, 0), (.15, .08), (.35, .27), (.6, .60), (.8, .92), (1, 1.32)]
TRAIL = [(0, .92), (.06, 1.02), (.2, 1.22), (.4, 1.22), (.6, 1.2), (.8, 1.24), (.93, 1.34), (1, 1.36)]
CHORD = [(0, .20), (.07, .34), (.16, .47), (.27, .52), (.5, .46), (.75, .34), (.9, .22), (.97, .12), (1, .015)]
lead, trail, chord = (table(0, 1, smooth(p, np.linspace(0, 1, 300))) for p in (LEAD, TRAIL, CHORD))


def flukes(bend, pitch, flex, limb):
    x0, z0, a = spine(bend)(.985)
    a = a + pitch

    def place(u, v):
        r = X.sqrt(u * u + 1e-6)
        front, end = X.sampled(lead, r), X.sampled(trail, r)
        c = (front + (end - front) * (.5 - .5 * X.cos(v))) * 1.25 - .35
        h = .075 * (end - front + .02) * X.sin(v) * (1.25 + .5 * X.cos(v)) + flex * r * r
        return x0 - X.cos(a) * c - X.sin(a) * h, 2.35 * u, z0 - X.sin(a) * c + X.cos(a) * h
    return P.ParametricSurface(place, u_range=(-1, 1), v_range=(0, P.TAU), resolution=(120, 40), material=limb)


def fin(hand, lift, sweep, bend, limb):
    """An arm as long as a third of her: `lift` up from level and `sweep` back, in radians; its end lags by `bend`."""
    way = (-X.sin(sweep), hand * X.cos(sweep) * X.cos(lift), X.cos(sweep) * X.sin(lift))
    fore = (1 - way[0] * way[0], -way[0] * way[1], -way[0] * way[2])                       # ahead, square to the arm
    size = X.sqrt(sum(f * f for f in fore))
    fore = tuple(f / size for f in fore)
    face = tuple(hand * (way[(k + 1) % 3] * fore[(k + 2) % 3] - way[(k + 2) % 3] * fore[(k + 1) % 3]) for k in range(3))
    root = (LONG * (NECK - .285), hand * LONG * .044, -LONG * .028)

    def place(u, v):
        half = X.sampled(chord, u) * (1 + .07 * X.sin(u * 44) * (1 - u) * X.maximum(X.cos(v), 0.))
        c, h = half * X.cos(v) - 1.0 * u * u, half * .17 * X.sin(v) + bend * u * u
        return tuple(root[k] + 4.3 * u * way[k] + c * fore[k] + h * face[k] for k in range(3))
    return P.ParametricSurface(place, u_range=(0, 1), v_range=(0, P.TAU), resolution=(110, 36), material=limb)


KNOBS = [(s, v, r) for s, v, r in (
    *((s, 0., .085) for s in (.022, .042, .062, .082, .103, .124)),
    *((s, k * .62, .075) for k in (-1, 1) for s in (.02, .043, .067, .092, .118, .143)),
    *((s, k * 1.05, .07) for k in (-1, 1) for s in (.018, .046, .076, .107, .139, .168)),
    *((s, k * (lips(s) + .30), .075) for k in (-1, 1) for s in (.012, .032, .055, .082, .112, .145, .178)),
    *((s, k * v, .07) for k in (-1, 1) for s, v in ((.02, 2.3), (.035, 2.6), (.012, 2.9), (.045, 2.2))))]


def knobs():
    shapes = []
    for s, v, r in KNOBS:
        at, n = on_whale(np.array(s), np.array(v)), None
        a, b = on_whale(np.array(s + .004), np.array(v)) - at, on_whale(np.array(s), np.array(v + .02)) - at
        n = np.cross(a, b)
        n /= np.linalg.norm(n)
        n = n if n @ (at * (0, 1, 1)) > 0 else -n
        p, tri, m, uv = B.bead(at - n * r * .55, r * rng.uniform(.8, 1.2), 12)
        shapes.append((p, tri, m, uv * 0 + (s, v / (2 * math.pi) + .5)))
    return B.join(*shapes)


EYEBALL = tuple(float(k) for k in on_whale(np.array(.205), np.array(1.60))[[0, 2]])


def whale(bend, tail, flex, fins, hide, limb, knob, iris):
    p, tri, n, uv = knobs()
    eyes = B.join(*(B.bead(on_whale(np.array(.205), np.array(k * 1.60)) - (0, k * .035, 0), (.10, .085, .10), 24) for k in (-1, 1)))
    (lift_l, lift_r), sweep, lag = fins
    return [m.node for m in (body(bend, hide), flukes(bend, tail, flex, limb), fin(1, lift_l, sweep, lag, limb), fin(-1, lift_r, sweep, lag, limb),
                             P.Mesh(p, tri, normals=n, uvs=uv, material=knob), P.Mesh(*eyes[:2], normals=eyes[2], material=iris))]


# ================================================================ under water: 0 to CUT
GATE = 1.95                                                      # where the barrier hangs, across x; we are on the free side

eye = keyed((0, (4.75, -1.35, -2.75)), (1.2, (4.95, -1.5, -2.85)), (3.0, (7.4, -2.9, -3.7)), (4.6, (6.85, -3.35, -3.72)), (5, (6.8, -3.42, -3.72)))
aim = keyed((0, (1.0, .12, -2.10)), (1.2, (.9, -.02, -2.15)), (3.0, (-.2, -1.75, -2.75)), (4.6, (-.2, -1.45, -2.45)), (5, (-.2, -1.4, -2.4)))
lens = Camera(key="lens")
EYE = follow(eye)


def wet(kind, **more):
    return P.ShaderMaterial("look.slang", kind, eye=EYE, values={"t": t}, **more)


# her way in, along the net, and how she swims it
road = keyed((0, (-6.6, -20.5, -7.6)), (1.2, (-4.6, -14.2, -5.6)), (2.1, (-2.7, -8.6, -3.95)), (3.0, (-1.50, -4.95, -3.2)), (3.7, (-1.28, -4.32, -3.10)), (5.0, (-1.25, -4.25, -3.0)))
nose_up = keyed((0, .26), (1.2, .26), (2.4, .16), (3.3, .06), (4.0, .08), (4.6, .17), (5, .20))
veer = keyed((0, 1.30), (1.6, 1.30), (3.2, 1.22), (5, 1.20))
lean = keyed((0, .20), (1.8, .16), (3.3, -.06), (5, -.10))
whale_way = angles(veer, -nose_up, lean)
beat = follow(keyed((0, 0.), (1.6, 4.4), (3.0, 6.9), (5, 8.8)))
power = follow(keyed((0, .9), (1.8, .8), (3.2, .35), (5, .3)))


def swim(q):
    return q * (.14 - .05 * power) + .62 * power * q * q * X.sin(4.2 * q - beat)


she = Group(*whale(swim, .4 * power * X.sin(4.2 * .73 - beat - .9), .28 * power * X.sin(3.3 - beat - 1.6),
                   ((-.92 + .13 * X.sin(beat * .7),) * 2, .72 + .10 * X.sin(beat * .7 + 1), .35 + .30 * X.sin(beat * .7 - .9)),
                   wet("WetHide", part=0), wet("WetHide", part=1), wet("WetHide", part=2), wet("WetEye", middle=EYEBALL)))
she.translation, she.rotation = follow(road), follow(whale_way)

# the bear: at the net; then aware of her; nose to nose; then a look up, where the net ends
SWING = lambda tug: .07 * tug[:, 0] + .006 * np.sin(seconds * 1.3)  # noqa: E731  the net gives when he pulls
tug = (np.exp(-((seconds - .40) / .12)**2) + np.exp(-((seconds - 1.0) / .12)**2))[:, None]
start = np.exp(-((seconds - 1.95) / .16)**2)[:, None]            # he gives a start
sway = np.sin(seconds * 2.1)[:, None]
bear_at = keyed((0, (.74, .10, -2.37)), (1.5, (.74, .10, -2.40)), (2.0, (.55, .42, -2.45)), (2.8, (-.05, .85, -2.62)), (3.5, (-.24, .26, -2.90)), (4.0, (-.24, .26, -2.86)), (5, (-.23, .26, -2.68))) - tug * (.17, 0, .03) + .035 * sway * (0, 0, 1)
bear_way = angles(keyed((1.6, 0.), (2.7, -1.42), (5, -1.46)), keyed((0, -.62), (1.5, -.60), (2.7, -.20), (3.5, -.10), (5, -.18)) + .05 * tug - .12 * start, .06 * np.sin(seconds * 2.6)[:, None] + keyed((1.6, 0.), (2.1, -.25), (2.8, 0.)))

paddle = seconds[:, None] * 5.0
grip = keyed((0, 1.), (1.55, 1.), (2.05, 0.))
touch = keyed((2.75, 0.), (3.4, 1.), (5, 1.))
near = touch * (1 - keyed((3.85, 0.), (4.4, 1.)))               # his left paw, towards us, lets go again


def beats(amount, phase):
    return amount * np.sin(paddle + phase)


def mixed(at_net, afloat):
    return at_net * grip + afloat * (1 - grip)


def on_net(y, z):
    """A place on the net, as it hangs at each frame."""
    a = SWING(tug)
    x, z = GATE - .07, z + 0 * a
    return np.stack([GATE + (x - GATE) * np.cos(a) + z * np.sin(a), y + 0 * a, -(x - GATE) * np.sin(a) + z * np.cos(a)], 1)


ELBOW = (-2.6, -1.1, -2.0), (.4, 1.1, -.05)
ARM, PALM, KNEE, SOLE = (0, 0, -.41), (.10, 0, -.43), (.03, 0, -.41), (.07, 0, -.45)
net_l = reach(bear_at, bear_way, 1, (.55, .27, -.10), ARM, PALM, on_net(.40, -1.70), (-1.4, .1, -.5), *ELBOW)
net_r = reach(bear_at, bear_way, 1, (.55, -.27, -.10), ARM, PALM, on_net(-.22, -1.66), (-1.4, -.1, -.5), *ELBOW)
cheek_l, cheek_r = (road + qrot(whale_way, on_whale(np.array(.026), np.array(v))) for v in (-2.15, 1.3))      # his paws, either side of her snout
hug_l = reach(bear_at, bear_way, 1, (.55, .27, -.10), ARM, PALM, cheek_l, (-1.2, 0, -.3), *ELBOW)
hug_r = reach(bear_at, bear_way, 1, (.55, -.27, -.10), ARM, PALM, cheek_r, (-1.2, 0, -.3), *ELBOW)
notice, up = keyed((1.45, 0.), (1.95, 1.), (2.6, .12), (3.3, 0.)), keyed((3.75, 0.), (4.3, 1.))
see = keyed((1.75, 0.), (2.25, 1.), (2.9, .8), (3.5, 0.))              # his eyes go down to her
pose = {"head": (follow(-1.05 * notice + .62 * up), follow(.62 * grip + .12 * tug + .24 * touch - .1 * notice + .44 * see - .58 * up), follow(.12 * up - .1 * touch)),
        "arm.l": (0., follow(mixed(net_l[0], (-.62 + beats(.42, 0)) * (1 - near) + hug_l[0] * near)), follow(mixed(net_l[1], .18 * (1 - near) + hug_l[1] * near))),
        "arm.r": (0., follow(mixed(net_r[0], (-.62 + beats(.42, 2.6)) * (1 - touch) + hug_r[0] * touch)), follow(mixed(net_r[1], -.18 * (1 - touch) + hug_r[1] * touch))),
        "forearm.l": (0., follow(mixed(net_l[2], (-.55 + beats(.3, -.9)) * (1 - near) + hug_l[2] * near)), 0.),
        "forearm.r": (0., follow(mixed(net_r[2], (-.55 + beats(.3, 1.7)) * (1 - touch) + hug_r[2] * touch)), 0.),
        "thigh.l": (0., follow(.22 + beats(.42, .5)), .08), "thigh.r": (0., follow(.22 + beats(.42, 3.4)), -.08),
        "shin.l": (0., follow(.58 + beats(.32, -.5)), 0.), "shin.r": (0., follow(.58 + beats(.32, 2.4)), 0.)}
he = B.bear(wet("WetCoat"), wet("WetBead", shine=1), wet("WetBead", shine=0), pose)
he.translation, he.rotation = follow(bear_at), follow(bear_way)


# ---------------------------------------------------------------- the barrier: a net from the floats down into the dark, and its sign
def net():
    mesh, thick = .82, .021
    ys, zs = np.arange(-34.08, 14, mesh), np.arange(0, -17, -mesh)
    sag = lambda y, z: np.stack([GATE + .10 * np.sin(y * .9 + z * .5) + .07 * np.sin(y * 2.1 - z * 1.3), y + .05 * np.sin(z * 2.3 + y), z + .05 * np.sin(y * 3.1) - .05 * np.sin(np.pi * (y - .36) / mesh)**2], -1)  # noqa: E731
    runs = [sag(np.full(170, y), np.linspace(0, zs[-1], 170)) for y in ys] + [sag(np.linspace(ys[0], ys[-1], 560), np.full(560, z)) for z in zs]
    shapes = []
    a = np.arange(6) * 2 * np.pi / 6
    for line in runs:
        d = np.gradient(line, axis=0)
        d /= np.linalg.norm(d, axis=1)[:, None]
        u = np.cross(d, (1, 0, 0))
        u /= np.linalg.norm(u, axis=1)[:, None]
        w = np.cross(d, u)
        n = np.cos(a)[None, :, None] * u[:, None] + np.sin(a)[None, :, None] * w[:, None]
        i, j = np.meshgrid(np.arange(len(line) - 1), np.arange(6), indexing="ij")
        k, l = (i * 6 + j).ravel(), (i * 6 + (j + 1) % 6).ravel()
        shapes.append(((line[:, None] + thick * n).reshape(-1, 3), np.concatenate([np.stack([k, l, l + 6], 1), np.stack([k, l + 6, k + 6], 1)]), n.reshape(-1, 3)))
    knots = [B.bead(sag(np.array(y), np.array(z)), .042, 7)[:3] for y in ys[22:] for z in zs[:18]]
    return B.join(*shapes, *knots)


p, tri, n = net()
p = p - (GATE, 0, 0)
fence = P.Mesh(p, tri, normals=n, double_sided=True, material=wet("WetRope", colour="#b9a98a", weed=1))
floats = B.join(*(B.bead((GATE, y, .05), (.34, .5, .34), 20) for y in np.arange(-31.6, 26, 1.64)))
buoys = P.Mesh(*floats[:2], normals=floats[2], material=wet("WetRope", colour="#e2571e", weed=.25))


WHALE = [(.58, -.02), (.53, .08), (.38, .15), (.15, .17), (-.08, .13), (-.26, .07), (-.40, .08), (-.49, .16), (-.53, .28), (-.60, .28), (-.585, .12), (-.48, -.04), (-.30, -.14), (-.05, -.20), (.22, -.21), (.44, -.17), (.55, -.10)]
FLUKES = [(-.56, .24), (-.50, .33), (-.38, .38), (-.43, .29), (-.53, .20), (-.62, .20), (-.74, .27), (-.80, .36), (-.67, .33)]
BEAR = [(.60, .05), (.58, .10), (.47, .15), (.43, .23), (.37, .24), (.33, .18), (.24, .17), (.12, .22), (-.08, .19), (-.32, .21), (-.47, .14), (-.54, .03), (-.50, -.08), (-.53, -.31), (-.37, -.31), (-.34, -.17), (-.27, -.12), (-.25, -.31), (-.11, -.31),
        (-.12, -.10), (.04, -.08), (.05, -.31), (.19, -.31), (.19, -.11), (.25, -.10), (.30, -.31), (.44, -.31), (.38, -.10), (.39, -.01), (.47, .0), (.57, -.0)]


def drawn(outline, x, y, rounds=3):
    """How far (x, y) lies outside a closed outline with rounded corners."""
    p = np.array(outline)
    for _ in range(rounds):
        q = np.roll(p, -1, 0)
        p = np.stack([.75 * p + .25 * q, .25 * p + .75 * q], 1).reshape(-1, 2)
    far, inside = np.full(x.shape, 9.), np.zeros(x.shape, bool)
    for (ax, ay), (bx, by) in zip(p, np.roll(p, -1, 0)):
        dx, dy = bx - ax, by - ay
        k = np.clip(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0, 1)
        far = np.minimum(far, np.hypot(x - ax - k * dx, y - ay - k * dy))
        if ay != by:
            inside ^= ((ay > y) != (by > y)) & (x < ax + (y - ay) * dx / dy)
    return np.where(inside, -far, far)


@P.cached
def sign_picture(size=512):
    """A round sign, no bears, no whales, as distances: how far each place is from the animals, and from the ring and its bar."""
    x, y = np.meshgrid((np.arange(size) + .5) / size * 2 - 1, 1 - (np.arange(size) + .5) / size * 2)
    k, m, r = .80, .90, np.hypot(x, y)
    animals = np.minimum(drawn(BEAR, x / k, (y - .27) / k) * k, np.minimum(drawn(WHALE, (x - .04) / m, (y + .27) / m), drawn(FLUKES, (x - .04) / m, (y + .27) / m)) * m)
    animals = np.minimum(np.maximum(animals, .024 - np.hypot(x - .40, y + .24)), np.hypot(x, np.abs(y) - .87) - .035)
    red = np.minimum(np.maximum(r - .965, .775 - r), np.maximum(np.abs(x + y) / math.sqrt(2) - .075, r - .85))
    red = np.maximum(red, .035 - np.hypot(x, np.abs(y) - .87))
    return (np.clip(np.stack([animals, red, 0 * x], 2) * 4 + .5, 0, 1) * 255 + .5).astype(np.uint8)


def disc(at, radius, facing_x, sides=72):
    """A round plate: one square, and round it a ring, so that no seam runs through the picture."""
    a = np.arange(sides) * 2 * np.pi / sides + np.pi / 4
    ring = np.stack([np.cos(a), np.sin(a)], 1)
    inner = ring / np.abs(ring).max(1)[:, None] * .64
    q, k = np.vstack([ring, inner]), np.arange(sides)
    corners = sides + np.arange(4) * sides // 4
    tri = np.vstack([np.stack([k, (k + 1) % sides, (k + 1) % sides + sides], 1), np.stack([k, (k + 1) % sides + sides, k + sides], 1), corners[[0, 1, 2]][None], corners[[0, 2, 3]][None]])
    return np.stack([0 * q[:, 0], q[:, 0] * facing_x, q[:, 1]], 1) * radius + at, tri, np.stack([.5 + .5 * q[:, 0], .5 - .5 * q[:, 1]], 1)


SIGN = np.array(sign_picture())
p, tri, uv = disc(np.array([.10, -1.44, -1.62]), .50, 1)
sign = P.Mesh(p, tri, normals=np.tile([1., 0, 0], (len(p), 1)), uvs=uv, double_sided=True, material=wet("WetSign", face=SIGN))


hanging = Group(fence.node, sign.node)
hanging.translation, hanging.rotation = (GATE, 0, 0), follow(angles(0, SWING(tug), 0))

# ---------------------------------------------------------------- breath, and what drifts in the light
def pearl(color, roughness=.25):
    """One small ball of the engine's own material, for `Copies`, which take no shader; each has its own light. They are a few
    pixels large and there are 180,000 of them, so eight triangles shaded round are enough."""
    n = np.array([(1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)], float)
    p, tri = n * 1.2, np.array([(0, 2, 4), (2, 1, 4), (1, 3, 4), (3, 0, 4), (2, 0, 5), (1, 2, 5), (3, 1, 5), (0, 3, 5)])

    def made(r):
        ball = P.Mesh(p, tri, normals=n, color=color, roughness=roughness)
        ball.node.emission = r.glow
        return ball
    return made


def dimmed(at, frames, light):
    """What is left of `light` from `at` to the camera of those frames."""
    d = np.linalg.norm(at - eye[frames], axis=1)[:, None]
    return np.asarray(light) * np.exp(-d * (.17, .07, .06))


def breath(born, at, count, rise, size, spread, material):
    """A puff: `count` bubbles that come at `born` and rise, drawing apart as they go."""
    shapes = [B.bead(rng.normal(0, 1, 3) * spread, size * (.12 + .88 * rng.uniform()**3), 9) for _ in range(count)]
    p, tri, n, _ = B.join(*shapes)
    puff = Group(P.Mesh(p, tri, normals=n, material=material).node)
    age = X.maximum(t - born, 0.)
    grown = X.clip(age * 7, 0, 1) * (1 + .55 * age)
    puff.translation = (at[0] + .05 * X.sin(4.1 * age + born * 9), at[1] + .05 * X.sin(5 * age + born * 5), at[2] + rise * age)
    puff.scale, puff.visible = (grown, grown, grown), t > born
    return P.Mobject(puff)


nose = bear_at + qrot(bear_way, np.array([1.62, 0, .22]))
froth = wet("Bubble")
puffs = []
for second, count in ((.18, 16), (.85, 22), (1.92, 50), (2.15, 26), (3.0, 14), (3.95, 22)):
    for k in range(3):
        late = second + .05 * k + rng.uniform(0, .05)
        puffs.append(breath(late, nose[int(late * FPS)], count // 3 + 1, .75 + .28 * k + rng.uniform(-.08, .08), .034, (.05, .05, .06), froth))
for k in range(26):
    late = .15 + k * .17
    at = (road + qrot(whale_way, np.array([rng.uniform(-3, 3), rng.uniform(-.5, .5), .95])))[int(late * FPS)]
    puffs.append(breath(late, at, 7, rng.uniform(.7, 1.2), .038, (.22, .10, .10), froth))
mote_at = rng.uniform((-9, -11, -9), (7, 7, -.3), (1600, 3))
mote_at = mote_at[np.linalg.norm(mote_at[:, None] - eye[::30][None], axis=2).min(1) > 1.4]
N = len(mote_at)
motes = P.Rows(at=mote_at, glow=dimmed(mote_at, np.full(N, 120), (.05, .13, .13)), size=rng.uniform(.002, .0065, N), ph=rng.uniform(0, 6.28, N),
               place=lambda r: (r.at[0] + .12 * X.sin(.5 * t + r.ph), r.at[1] + .1 * X.sin(.4 * t + 2 * r.ph), r.at[2] - .06 * t))
drift = P.Copies(pearl("#4f8f8f", .9), motes)

p, tri, n, _ = B.bead((0, 0, 0), 260., 40)
deep = P.Mesh(p, tri[:, ::-1], normals=-n, double_sided=True, material=wet("Deep"))
top = P.Mesh([(-250, -250, 0), (250, -250, 0), (250, 250, 0), (-250, 250, 0)], [(0, 2, 1), (0, 3, 2)], double_sided=True, material=wet("Under"))

under_water = [deep, top, P.Mobject(she), P.Mobject(he), P.Mobject(hanging), buoys, *puffs, drift]


# ================================================================ over it: CUT to END, slowed down
FALL, PEAK = 3.0, 7.05                                           # what falls speeds up by this much, a second; when she is highest
late = seconds - CUT
flight = np.stack([-7.6 + 3.05 * late, 0 * late, 6.8 - .5 * FALL * (seconds - PEAK)**2], 1)
rise = keyed((CUT - .4, 1.34), (CUT + .4, 1.20), (6.1, .74), (PEAK, .12), (END, -.40))
over_way = angles(.10, -rise, keyed((CUT, .05), (5.4, -.10), (6.7, -.50), (END, -.42)))
arch = keyed((CUT - .4, .10), (5.6, .45), (6.7, 1.0), (7.3, .85), (END, .55))[:, 0]
whip = keyed((CUT - .4, 0.), (5.2, -.45), (6.0, .35), (6.9, -.10), (END, -.85))[:, 0]
arch_x, whip_x = follow(arch[:, None]), follow(whip[:, None])


def leap(q):
    return arch_x * q * 1.37 + whip_x * q * q * 1.9


def skin_at(frame, s, v):
    """Points of her skin in the world, frame by frame, in numbers: `frame`, `s` and `v` are arrays alike."""
    flat = on_whale(s, v)
    q = np.maximum(s - NECK, 0)
    phi = lambda q: arch[frame] * q * 1.37 + whip[frame] * q * q * 1.9  # noqa: E731
    x = LONG * (np.maximum(NECK - s, 0) - q * sum(w * np.cos(phi(q * g)) for g, w in GAUSS))
    z = -LONG * q * sum(w * np.sin(phi(q * g)) for g, w in GAUSS)
    p = np.stack([x - np.sin(phi(q)) * flat[:, 2], flat[:, 1], z + np.cos(phi(q)) * flat[:, 2]], 1)
    return flight[frame] + qrot(over_way[frame], p)


BIG = 1.2                                                        # he is drawn larger here, to be read from afar
# he holds on to her neck while she breaks through; then he is up on his hind legs, as on a board
stand = keyed((5.25, 0.), (6.15, 1.))
cling_at = flight + qrot(over_way, np.array([.55, 0, 1.30]))
cling_way = qmul(over_way, angles(0, .20, 0))
stand_way = angles(-1.12 + .10 * np.sin(seconds * 2.2)[:, None], keyed((CUT, -1.35), (6.6, -1.42), (END, -1.55)) + .045 * np.sin(seconds * 5.2)[:, None], .06 * np.sin(seconds * 3.1))
frames = np.arange(len(seconds))


def ridge(where):
    """The highest place of her back at `where` along her, whichever way she has rolled."""
    v = np.linspace(-1.3, 1.3, 131)
    p = np.stack([skin_at(frames, np.full(len(frames), where), np.full(len(frames), a)) for a in v])
    k = np.clip(p[..., 2].argmax(0), 1, len(v) - 2)
    a, b, c = (p[k + d, frames, 2] for d in (-1, 0, 1))
    top = v[k] + .5 * (a - c) / (a - 2 * b + c) * (v[1] - v[0])
    return skin_at(frames, np.full(len(frames), where), top)


foot_l, foot_r = ridge(.232), ridge(.286)                          # his left foot is ahead: he stands across her, facing us
hips = (foot_l + foot_r) / 2 + (0, 0, .71 * BIG) + (0, 0, .03) * np.sin(seconds * 6.4)[:, None]
stand_at = hips - BIG * qrot(stand_way, np.array([-.80, 0, -.10]))
saddle, mount = cling_at * (1 - stand) + stand_at * stand, between(cling_way, stand_way, stand)
eye2 = np.stack([.72 * flight[:, 0] + 1.9, -33 + 0 * late, keyed((CUT, 1.35), (5.2, 1.75), (6.05, 3.45), (6.9, 3.95), (END, 4.05))[:, 0]], 1)      # it goes over the fence as they do
aim2 = np.stack([.72 * flight[:, 0] + .9 - .75 * ease(5.2, 7.2, seconds), 0 * late, 4.0 + 1.75 * ease(4.6, 6.8, seconds)], 1)
jolt = np.exp(-np.maximum(late, 0) / .5) * (late > -.1) * .09
eye2 = eye2 + jolt[:, None] * np.stack([np.sin(seconds * 39), 0 * late, np.sin(seconds * 46 + 1)], 1)
aim2 = aim2 + 1.6 * jolt[:, None] * np.stack([np.sin(seconds * 43 + 2), 0 * late, np.sin(seconds * 51)], 1)
k = int(7.25 * FPS)
SUN = saddle[k] + (.20, 0, -.10) - eye2[k]
SUN = SUN / np.linalg.norm(SUN)
WIDE = .083

EYE2 = follow(eye2)
SECOND = t > CUT - .25 / FPS
turn1, turn2 = follow(aimed(eye, aim, .02 * np.sin(seconds * .9))), follow(aimed(eye2, aim2, -.015 + .02 * np.sin(seconds * 1.3)))
lens.translation = tuple(X.where(SECOND, a, b) for a, b in zip(EYE2, EYE))
lens.rotation = tuple(X.where(SECOND, a, b) for a, b in zip(turn2, turn1))
lens.vertical_fov = X.where(SECOND, 23.5 * P.DEGREES, 47 * P.DEGREES)


def dry(kind, **more):
    return P.ShaderMaterial("look.slang", kind, eye=EYE2, sun=tuple(float(c) for c in SUN), values={"t": t}, **more)


flex2 = follow(keyed((CUT, -.5), (5.6, .4), (6.6, -.25), (END, -.4)))
spread = follow(keyed((CUT, -1.25), (5.5, -1.0), (6.6, -.15), (END, .0))), follow(keyed((CUT, -1.25), (5.5, -1.35), (6.6, -1.22), (END, -1.05)))
she2 = Group(*whale(leap, .35 * whip_x + .25, flex2, (spread, follow(keyed((CUT, 1.15), (6.2, .62), (END, .38))), follow(keyed((CUT, .5), (6.2, .25), (END, -.35)))),
                    *(dry("DryHide", part=k, left=follow(foot_l * stand + (0, 0, 99) * (1 - stand)), right=follow(foot_r * stand + (0, 0, 99) * (1 - stand))) for k in range(3)), dry("DryBead", shine=1)))
she2.translation, she2.rotation = follow(flight), follow(over_way)

wave = seconds[:, None]
flail = np.sin(wave * 6.4) * .13


leg_l = reach(saddle, mount, BIG, (-.80, .24, -.10), KNEE, SOLE, foot_l + (0, 0, .02), (1.2, .3, .6), (.2, -.9, .05), (2.1, .9, 2.2))
leg_r = reach(saddle, mount, BIG, (-.80, -.24, -.10), KNEE, SOLE, foot_r + (0, 0, .02), (1.2, -.3, .6), (.2, -.9, .05), (2.1, .9, 2.2))


def whooping(clung, up):
    return follow(clung * (1 - stand) + up * stand)


# his face goes to where they fly, and a little to us
gaze = angles(-.52 + .22 * np.sin(wave * 2.3), -.22 - .10 * np.sin(wave * 4.6), .10 * np.sin(wave * 3.1))
undo = mount * (-1, -1, -1, 1)
nod = between(angles(0, -.25, 0), qmul(undo, gaze), stand)
for k in range(1, len(nod)):
    if nod[k] @ nod[k - 1] < 0:
        nod[k] = -nod[k]
whoop = {"head": follow(nod),
         "arm.l": (0., whooping(-.80, -1.62 + .4 * flail), whooping(.62, .78 + flail)), "arm.r": (0., whooping(-.72, -1.52 - .4 * flail), whooping(-.62, -.86 + flail)),
         "forearm.l": (0., whooping(-.35, -.12), whooping(-.3, .10 + flail)), "forearm.r": (0., whooping(-.35, -.12), whooping(.3, -.22 + flail)),
         "thigh.l": (0., whooping(.75, leg_l[0]), whooping(.75, leg_l[1])), "thigh.r": (0., whooping(.75, leg_r[0]), whooping(-.75, leg_r[1])),
         "shin.l": (0., whooping(.55, leg_l[2]), whooping(-.2, 0)), "shin.r": (0., whooping(.55, leg_r[2]), whooping(.2, 0))}
he2 = B.bear(dry("DryCoat"), dry("DryBead", shine=1), dry("DryBead", shine=0), whoop, laughing=True)
he2.scale = (BIG, BIG, BIG)
he2.translation, he2.rotation = follow(saddle), follow(mount)

heaven_p, heaven_t, heaven_n, _ = B.bead((0, 0, 0), 700., 48)
heaven = P.Mesh(heaven_p, heaven_t[:, ::-1], normals=-heaven_n, double_sided=True, material=dry("Heaven", wide=WIDE))


def swell(u, v):
    y = -31 + 640 * u * u * u + 6 * u
    x = (v - .5) * (40 + 1500 * u * u)
    calm = 1 / (1 + .0005 * (y + 31)**2)
    z = calm * (.17 * X.sin(.42 * x + .30 * y - .9 * t) + .13 * X.sin(-.35 * x + .62 * y - 1.1 * t + 1) + .075 * X.sin(1.1 * x + .55 * y - 1.5 * t + 2) + .05 * X.sin(-1.3 * x + 1.45 * y - 1.9 * t))
    return x, y, z


gone = skin_at(np.arange(len(seconds)), np.full(len(seconds), .5), np.zeros(len(seconds)))
sea = P.ParametricSurface(swell, resolution=(260, 260), material=dry("Sea", wide=WIDE, broken=(-6.6, 0.), foam=follow(keyed((CUT, .55), (5.3, 1.), (END, .85))), rider=follow(saddle),
                                                            **{name: follow((skin_at(frames, np.full(len(frames), a), np.zeros(len(frames))) + skin_at(frames, np.full(len(frames), a), np.full(len(frames), math.pi))) / 2) for name, a in (("chin", .06), ("chest", .30), ("waist", .62), ("tail", 1.))}))

# ---------------------------------------------------------------- the barrier seen from above the water: a fence on floats, straight to the sun
steel, orange = dry("Steel", colour="#4a5058"), dry("Steel", colour="#e8571c")


def bar(a, b, r, sides=8):
    a, b = np.asarray(a, float), np.asarray(b, float)
    d = (b - a) / np.linalg.norm(b - a)
    u = np.cross(d, (1, 0, 0) if abs(d[0]) < .9 else (0, 1, 0))
    u /= np.linalg.norm(u)
    w = np.cross(d, u)
    k = np.arange(sides) * 2 * np.pi / sides
    n = np.cos(k)[:, None] * u + np.sin(k)[:, None] * w
    i, j = np.arange(sides), (np.arange(sides) + 1) % sides
    return np.vstack([a + r * n, b + r * n]), np.vstack([np.stack([i, j, j + sides], 1), np.stack([i, j + sides, i + sides], 1)]), np.vstack([n, n])


rails, lamps, booms = [], [], []
for k, y in enumerate(np.arange(-40.8, 240, 3.4)):
    top_z = 2.35
    rails += [bar((0, y, -.5), (0, y, top_z), .055), bar((0, y, top_z), (-.42, y, top_z + .42), .035)]
    if y < 90:
        rails += [bar((0, y, z), (0, y + 3.4, z), .018, 5) for z in np.arange(.55, 2.4, .30)]
        rails += [bar((0, y + f, .40), (0, y + f, 2.35), .012, 4) for f in np.arange(.34, 3.3, .34)]
        rails += [bar((-.42 + g, y, top_z + .42 - g), (-.42 + g, y + 3.4, top_z + .42 - g), .012, 4) for g in (0, .2)]
    else:
        rails += [bar((0, y, z), (0, y + 3.4, z), .03, 4) for z in (.6, 1.5, 2.3)]
    booms.append(B.bead((0, y + 1.7, .10), (.36, 1.35, .33), 18)[:3])
rail = P.Mesh(*(lambda m: (m[0], m[1]))(B.join(*rails)), normals=B.join(*rails)[2], double_sided=True, material=steel)
boom = P.Mesh(*(lambda m: (m[0], m[1]))(B.join(*booms)), normals=B.join(*booms)[2], material=orange)
p, tri, uv = disc(np.array([0., 0, 0]), 1., 1)
post = np.array([6.9, -6., 0])
p = np.stack([-p[:, 0], 0 * p[:, 0], p[:, 2]], 1) + (0, 0, 0)
p = np.stack([disc(np.array([0., 0, 0]), 1., 1)[0][:, 1], 0 * p[:, 0] - .12, p[:, 2] + 1.95], 1) + post
notice2 = P.Mesh(p, tri, normals=np.tile([0., -1, 0], (len(p), 1)), uvs=uv, double_sided=True, material=dry("DrySign", face=SIGN))
buoy = B.join(bar(post + (0, 0, -.6), post + (0, 0, 1.5), .09, 10), B.bead(post + (0, 0, .02), (.95, .95, .5), 24)[:3])
float2 = P.Mesh(*buoy[:2], normals=buoy[2], double_sided=True, material=orange)

# ---------------------------------------------------------------- the water she brings up: drops with the sun behind them
def drops(at, speed, born, size, glow):
    """Each flies as it is thrown, a round drop: the shutter draws it out along its way."""
    rows = P.Rows(at=at, fast=speed, born=born, size=size, glow=glow,
                  place=lambda r: tuple(r.at[k] + r.fast[k] * (t - r.born) - (.5 * FALL * (t - r.born)**2 if k == 2 else 0) for k in range(3)),
                  shown=lambda r: X.logical_and(t > r.born, r.at[2] + r.fast[2] * (t - r.born) - .5 * FALL * (t - r.born)**2 > -.2))
    return P.Copies(pearl("#6b5a50", .3), rows)


def thrown(f, s, v, off=0.):
    """Where places on her are at frames `f`, and how fast."""
    f = np.clip(f, 1, len(seconds) - 2)
    return skin_at(f, s, v), (skin_at(f + 1, s, v) - skin_at(f - 1, s, v)) * FPS / 2


def strings():
    """Water runs off her in strings: what one place of her lets go, one drop after another."""
    got = []
    for k in range(210):
        kind = k % 9
        if kind < 4:                                                # off the tail's stock and the notch
            s, v = rng.uniform(.80, 1.0), rng.uniform(-math.pi, math.pi)
        elif kind < 8:                                              # along her belly, and off her chin
            s, v = rng.uniform(.03, .75), math.pi + rng.normal(0, .5)
        else:
            s, v = rng.uniform(.3, .9), rng.uniform(-math.pi, math.pi)
        n = rng.integers(70, 180)
        first = CUT + .15 + rng.uniform(0, 1.9)
        born = first + np.sort(rng.uniform(0, 1.5, n)**1.2)
        born = born[born < END]
        n = len(born)
        at, speed = thrown((born * FPS).astype(int), np.full(n, s), np.full(n, v))
        fade = np.exp(-(born - first) / 1.1)
        got.append((at + rng.normal(0, .018, (n, 3)), speed * .93 + rng.normal(0, .3, 3) + rng.normal(0, .07, (n, 3)), born, (.0045 + .010 * rng.uniform(size=n)**3) * (.5 + .5 * fade)))
    at, speed, born, size = (np.concatenate(c) for c in zip(*got))
    keep = at[:, 2] > .1
    return at[keep], speed[keep], born[keep], size[keep]


def burst(count, first, last, high, wide, big, ease_in=1.6):
    """White water where she breaks through, thrown up in plumes from round her."""
    born = first + (last - first) * rng.uniform(size=count)**ease_in
    plume = rng.integers(0, 90, count)
    a0, r0, u0 = rng.uniform(0, 2 * math.pi, 90), np.sqrt(rng.uniform(.3, 1, 90)), rng.uniform(.4, 1.25, 90)
    a, r = a0[plume] + rng.normal(0, .14, count), r0[plume] + rng.normal(0, .08, count)
    where = np.interp(born, [CUT - .75, 6.6, 7.1], [-7.8, -6.0, -7.6])
    at = np.stack([where + wide * r * np.cos(a), wide * .85 * r * np.sin(a), 0 * r], 1)
    up = high * u0[plume] * rng.beta(1.7, 1.7, count) * np.interp(born, [CUT, 5.6, 6.9], [1., .85, .45])
    out = .24 * high * r * rng.uniform(.6, 1.15, count) * (.3 + .7 * u0[plume])
    return at, np.stack([out * np.cos(a) + .35, out * np.sin(a), up], 1), born, .0045 + big * rng.uniform(size=count)**7


sprays = []
for at, speed, born, big in (strings(), burst(90000, CUT - .85, 6.6, 7.0, 1.35, .019), burst(66000, CUT - .6, 7.0, 3.4, 2.0, .016, 1.0)):
    m = len(at)
    warm = (.5 + .6 * rng.uniform(size=(m, 1))**2) * np.array([[1.9, 1.15, .66]])
    sprays.append(drops(at, speed, born, big, warm))


@P.cached
def cloud(seed, size=256):
    """A puff of spray as a picture: white, and as opaque as it is thick."""
    r = np.random.default_rng(seed)
    y, x = (np.mgrid[:size, :size] + .5) / size * 2 - 1
    thick = np.zeros((size, size))
    for n, w in ((4, .5), (8, .28), (16, .15), (32, .09), (64, .05)):
        g = r.uniform(size=(n + 1, n + 1))
        u, v = (x + 1) / 2 * n, (y + 1) / 2 * n
        i, j = np.minimum(u.astype(int), n - 1), np.minimum(v.astype(int), n - 1)
        u, v = u - i, v - j
        u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v)
        thick += w * ((g[j, i] * (1 - u) + g[j, i + 1] * u) * (1 - v) + (g[j + 1, i] * (1 - u) + g[j + 1, i + 1] * u) * v)
    round_ = np.clip(1 - np.hypot(x, y), 0, 1)
    a = np.clip((thick - .40) * 3.6, 0, 1) * round_**.8 * np.clip(round_ * 3, 0, 1)
    return (np.dstack([np.clip(.25 + 2.2 * (thick - .38), .12, 1)[..., None] * (1., .74, .56), a]) * 255 + .5).astype(np.uint8)


mists = []
CLOUDS = [np.array(cloud(k)) for k in range(4)]


def mist(born, at, speed, wide, thick, fade, picture):
    """A puff of the finest spray, a picture that faces us: it grows, falls back and thins out."""
    p = np.array([(-1, 0, -1), (1, 0, -1), (1, 0, 1), (-1, 0, 1)], float)
    puff = P.Mesh(p, [(0, 1, 2), (0, 2, 3)], normals=np.tile([0., -1, 0], (4, 1)), uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], double_sided=True, roughness=1., casts_shadows=False,
                  color=P.ImagePaint(picture))
    age = X.maximum(t - born, 0.)
    grown = wide * (.35 + 1.15 * (1 - X.exp(-1.3 * age)))
    n = puff.node
    n.translation = (at[0] + speed[0] * age, at[1], at[2] + speed[1] * age - .5 * FALL * .55 * age * age)
    n.scale, n.rotation = (grown, 1., grown * 1.1), B.turn((0, 1, 0), rng.uniform(0, 6.28) + rng.uniform(-.3, .3) * age)
    n.opacity = X.clip(age * 6, 0, 1) * X.exp(-fade * age) * X.clip((1.9 - age) * 1.2, 0, 1) * thick
    n.visible = X.logical_and(t > born, age < 1.9)                   # many layers of these are what a frame costs
    n.emission = (.66, .43, .28)
    mists.append(puff)


for k in range(13):                                                 # high, behind her
    born, a = CUT - .75 + 2.5 * (k / 13)**1.3, rng.uniform(0, math.pi)
    mist(born, (np.interp(born, [CUT, 6.6], [-7.4, -6.2]) + 1.3 * math.cos(a), 1.7 + math.sin(a), .1), (.4 + .6 * math.cos(a), rng.uniform(1.6, 5.4) * np.interp(born, [CUT, 6.4], [1., .55])),
         rng.uniform(1.6, 2.6), 1., .8, CLOUDS[k % 4])
for k in range(11):                                                 # low and thick, round where the water is broken
    born, front = CUT - .5 + 2.9 * k / 11, k % 3 == 0
    mist(born, (np.interp(born, [CUT, 6.6, 7.1], [-7.8, -6.2, -7.6]) + rng.normal(0, 1.2), -2.7 if front else rng.uniform(1.6, 2.4), -.15), (rng.normal(.2, .3), rng.uniform(.5, 1.7)),
         rng.uniform(1.1, 1.8), .8 if front else 1., 1., CLOUDS[k % 4])

# the one lamp of the engine's own, for the drops and bubbles that `Copies` draws: the sky, first of the water, then of the evening
hues = [((.30, .35), (.75, .32), (.80, .50)), ((.04, .9), (.14, .45), (.17, .25)), ((.0, .1), (.012, .07), (.02, .07))]
overhead = Light(kind="sky", **{name: tuple(X.where(t < CUT, a, b) for a, b in hue) for name, hue in zip(("color", "horizon", "ground"), hues)})
overhead.illuminance = 2.
in_air = [heaven, sea, P.Mobject(she2), P.Mobject(he2), rail, boom, notice2, float2, *sprays, *mists]

glow = P.ShaderEffect("look.slang", "Glow", radius=.9, amount=X.where(t < CUT, .30, .28), values={"floor": X.where(t < CUT, .35, .62)})
finish = P.ShaderEffect("look.slang", "Finish", lift=(X.where(t < CUT, .0, .012), X.where(t < CUT, .008, .004), X.where(t < CUT, .030, .020)),
                        gain=(X.where(t < CUT, 1.16, 1.04), 1.03, X.where(t < CUT, 1.03, .98)), contrast=X.where(t < CUT, .55, .35), sat=X.where(t < CUT, .92, 1.02),
                        vignette=.42, grain=.012, still=X.floor(t * 24), black=0, expose=X.where(t < CUT, 2.0, 1.12))
scene.camera.add_effects(glow, finish)
scene.add(P.Mobject(lens), P.Mobject(overhead), *under_water)
scene.wait(CUT)
scene.remove(*under_water)
scene.add(*in_air)
scene.wait(END - CUT)
if __name__ == "__main__":
    P.run(scene)
