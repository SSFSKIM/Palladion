"""The moment an antibody finds the cell it was made for: eight seconds for the trailer of "Breast Cancer Treatment".

We stand low among the growth receptors of a breast cancer cell, which burn with the signal to divide. An antibody comes
down out of the light and takes hold of two of them. Where it holds, the signal stops; and as we draw back, calm spreads
over the whole cell while hundreds more arrive.
"""
import math

import numpy as np

import kit as K
import palladion as P
from kit import R, TAU
from palladion import expr as X
from palladion.core import Light

LENGTH, FPS = 8.0, 60
TOUCH = 3.4                  # when the antibody takes hold
t = X.time()
T = np.linspace(0, LENGTH, 961)


def over(values):
    """Numbers worked out before, one for each of T, as a value of the scene's time."""
    values = np.asarray(values, float)
    table = X.SampledTable(0, LENGTH, values)
    return X.sampled(table, t) if values.ndim == 1 else tuple(X.sampled(table, t, k) for k in range(values.shape[1]))


def keys(*pairs, end=.35):
    """A smooth way through (time, value) pairs that never swings past one."""
    at, v = np.array([p[0] for p in pairs], float), np.array([p[1] for p in pairs], float)
    h, s = np.diff(at), np.diff(v) / np.diff(at)
    m = np.zeros(len(v))
    for i in range(1, len(v) - 1):
        if s[i - 1] * s[i] > 0:
            a, b = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
            m[i] = (a + b) / (a / s[i - 1] + b / s[i])
    m[0], m[-1] = s[0], s[-1] * end
    i = np.clip(np.searchsorted(at, T, "right") - 1, 0, len(h) - 1)
    u = (T - at[i]) / h[i]
    return ((1 + 2 * u) * (1 - u) ** 2 * v[i] + u * (1 - u) ** 2 * h[i] * m[i] + u * u * (3 - 2 * u) * v[i + 1] + u * u * (u - 1) * h[i] * m[i + 1])


def soften(v, seconds):
    """The same way with its bends rounded over so many seconds."""
    n = int(seconds / LENGTH * (len(T) - 1)) | 1
    w = np.hanning(n + 2)[1:-1]
    return np.convolve(np.pad(v, n // 2, mode="reflect", reflect_type="odd"), w / w.sum(), "valid")


def formula(values, degree=15):
    """Nearly the same numbers as a formula of the time, for what can't read a table."""
    c = np.polynomial.chebyshev.chebfit(2 * T / LENGTH - 1, values, degree)
    x, a, b = 2 * t / LENGTH - 1, 0.0, 0.0
    for k in c[:0:-1]:
        a, b = 2 * x * a - b + float(k), a
    return x * a - b + float(c[0])


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


# ------------------------------------------------------------------------------------------------ the camera
distance = np.exp(soften(keys((0, math.log(2.9)), (2, math.log(2.05)), (TOUCH, math.log(1.72)), (4.3, math.log(1.95)), (5.2, math.log(4.6)), (6.5, math.log(17)), (8, math.log(27)), end=.15), .5))
azimuth = np.radians(soften(keys((0, -122), (TOUCH, -103), (6, -99), (8, -97)), .5))
elevation = np.radians(soften(keys((0, 6.5), (TOUCH, 4.5), (4.6, 8), (6.4, 13), (8, 11)), .5))
drop = soften(keys((0, 0), (TOUCH, .0), (4.3, .05), (5.2, .8), (6.6, 4.2), (8, 5.6)), .5)
look = np.stack([soften(keys((0, 0), (4.3, 0), (6.6, -2.4), (8, -3.6)), .5), 0 * T, R + .46 - drop], 1)
back = np.stack([np.cos(elevation) * np.cos(azimuth), np.cos(elevation) * np.sin(azimuth), np.sin(elevation)], 1)
eye = look + distance[:, None] * back
FOV = 36 * P.DEGREES
ahead = -back
aside = unit(np.cross(ahead, (0, 0, 1)))
above = np.cross(aside, ahead)
LOOKS = (eye[::16], ahead[::16], aside[::16], above[::16], math.tan(FOV / 2) / 4)

scene = P.Scene(fps=FPS, background="#000000", look="film")
view = scene.camera
view.set(look_at=over(look), distance=over(distance), azimuth=over(azimuth), elevation=over(elevation), fov=FOV)

# ------------------------------------------------------------------------------------------------ light
SUN = unit([.12, .95, .25])                                              # where the light in the air is; the lamp stands higher
LAMP = unit([.22, .80, .60])
dawn = soften(keys((0, .22), (1.4, .50), (TOUCH, .95), (5, 1.05), (8, 1.1)), .3)
WAVE_T = np.array([TOUCH + .04, TOUCH + .5, 4.4, 5.3, 6.4, 7.6])          # how far calm has spread, along the receptors and the skin
WAVE = np.array([.02, .32, 1.0, 2.9, 9.0, 21.0])
wave = np.where(T < WAVE_T[0], 0, np.exp(soften(keys(*zip(np.r_[0, WAVE_T, 8], np.log(np.r_[.0199, WAVE, 24]))), .15)))
heat = keys((0, .7), (2, .9), (TOUCH, 1.1), (8, 1.1))
thick = .30 / distance * keys((0, .85), (TOUCH, .8), (6.5, .5), (8, .42))
DARK, MID, GLEAM = "#170b20", "#23708c", "#ffd3a6"
AIR = dict(eye=over(eye), sun=tuple(SUN), dark=DARK, mid=MID, gleam=GLEAM, dawn=over(dawn), thick=over(thick), clock=t)

sun = Light(kind="directional", color=(1.0, .84, .66), casts_shadows=True)
sun.translation = tuple(LAMP * 60)
sun.aim((0, 0, 0))
sun.illuminance = over(4.8 * dawn)
side = Light(kind="directional", color=(.80, .90, 1.0))
side.translation = (-44, 0, 17)
side.aim((0, 0, 0))
side.illuminance = over(keys((0, 1.0), (TOUCH, 2.3), (6, 1.7), (8, 1.6)))
fill = Light(kind="environment", color=(.70, .60, .95))
fill.illuminance = over(keys((0, .26), (TOUCH, .26), (6.5, .15), (8, .14)))
scene.add(*(P.Mobject(x) for x in (sun, side, fill)))

# ------------------------------------------------------------------------------------------------ what it is made of
SPREAD = dict(wave=over(wave), heat=over(heat))
KNOCK = keys((0, 0), (TOUCH - .05, 0), (TOUCH + .07, 1), (TOUCH + .45, .5), (TOUCH + 1.3, 0), (8, 0))      # the spark where they take hold
HANDS = np.array([[-.205, 0, .315], [.205, 0, .315]]) + (0, 0, R)
MEET = dict(left=tuple(HANDS[0]), right=tuple(HANDS[1]))
skin = P.ShaderMaterial("look.slang", "Skin", flesh="#7a0c2c", fold="#1c0418", ember="#ff3010", calm="#6f89cc", calmFold="#1d2350", **MEET, **AIR, **SPREAD)
receptor = P.ShaderMaterial("look.slang", "Protein", stem="#a81c40", head="#ff6248", deep="#5c1032", ember="#ff3c12", calmStem="#55649c", calmHead="#a3b1dc",
                            inner=0, spark=over(3.2 * KNOCK), **MEET, **AIR, **SPREAD)
ivory = P.ShaderMaterial("look.slang", "Protein", stem="#fbf3ea", head="#ff4f8c", deep="#6d3a5c", ember="#000000", calmStem="#fbf3ea", calmHead="#ff4f8c",
                         inner=1.0, wave=0, heat=0, spark=over(2.6 * KNOCK), **MEET, **AIR)
# How fine a receptor is made, by how near the camera ever comes to it: up to there, atoms a domain, their size, the net's step.
NEAR = ((1.6, 60, .0125, .0054), (3.6, 18, .021, .0125), (7, 9, .028, .020), (13, 4, .040, .038), (999, 2, .060, .062))
NEAR_BUD = ((1.6, 40, .012, .006), (4, 10, .024, .016), (999, 4, .032, .034))
ANTIBODY, RECEPTOR, STUB = K.antibody_domains(), K.receptor_domains(), K.stub_domains()


def mesh(shape, material, **more):
    p, f, n, uv = shape
    return P.Mesh(p, f, normals=n, uvs=uv, material=material, **more)


# ------------------------------------------------------------------------------------------------ the cell
PAIRS, SPAN, S = 2300, .215, .62       # receptors stand two and two, as far apart as an antibody's hands are; S is an antibody's size
SEEN = np.array([0, -.70, .72])        # nobody ever sees what lies far round from here
d, luck = K.feet(PAIRS, 5)
keep = (R * np.arccos(np.clip(d[:, 2], -1, 1)) > .42) & (d @ SEEN > -.40)
d, luck = np.vstack([[[0, 0, 1.0]], d[keep]]), np.vstack([[[.0, .5, .5, .5, .5, .5]], luck[keep]])
twist = np.where(np.arange(len(d)) == 0, 0, luck[:, 0] * TAU)
spot = R * d
near_eye = np.array([np.linalg.norm(spot + .2 * d - e, axis=1) for e in eye[::8]]).min(0)       # none in the camera's face
toward = np.zeros(len(d), bool)                                          # and none between it and the place it looks at
for e in eye[(T > 1.4) & (T < 4.7)][::8]:
    g = R * d[0] + (0, 0, .30) - e
    s_ = ((spot + .25 * d - e) @ g) / (g @ g)
    miss = spot + .25 * d - e - s_[:, None] * g
    toward |= (s_ > 0) & (s_ < .97) & (np.linalg.norm(miss * (1, 1, .55), axis=1) < .36 * np.maximum(s_, .4))
keep = (near_eye > .85) & ~toward & (K.ever_seen(spot, *LOOKS, 1.0, .2))
keep[0] = True
d, luck, twist, near_eye = d[keep], luck[keep], twist[keep], np.repeat(near_eye[keep], 2)
F = K.frame_about(d, twist)                                              # each pair's x points from one receptor to the other
hands = unit(np.stack([d + s * SPAN / R * F[:, :, 0] for s in (-1, 1)], 1).reshape(-1, 3))
root, out = K.skin_at(hands)
grow = unit(.75 * hands + .25 * out)
open_side = np.repeat(F[:, :, 0], 2, 0) * np.tile([-1.0, 1.0], len(d))[:, None]          # each turns its open side outwards
open_side = unit(open_side - grow * (open_side * grow).sum(1)[:, None])
stand = np.stack([open_side, np.cross(grow, open_side), grow], 2)
off = R * np.arccos(np.clip(hands[:, 2], -1, 1))
tags = np.floor(np.repeat(luck[:, 1], 2) * 7) + np.tile([0, 8], len(d))
tall = .92 + .16 * np.repeat(luck[:, 3], 2)

b, chance = K.feet(3600, 17)                                             # smaller proteins between them
free = (K.nearest(b, hands)[0] * R > .13) & (b @ SEEN > -.40) & (R * np.arccos(np.clip(b[:, 2], -1, 1)) > .3)
b, chance = b[free], chance[free]
bud, _ = K.skin_at(b)
near_bud = np.array([np.linalg.norm(bud - e, axis=1) for e in eye[::8]]).min(0)
close = (near_bud > .7) & K.ever_seen(bud, *LOOKS, .6, .1)
b, chance, bud, near_bud = b[close], chance[close], bud[close], near_bud[close]
bud_stand = K.frame_about(b, chance[:, 0] * TAU)
bud_off = R * np.arccos(np.clip(b[:, 2], -1, 1))

whole = K.cell_skin(640, 860, 128, hands, (tags * .618034) % 1)
scene.add(mesh(K.only(whole, K.ever_seen(whole[0], *LOOKS, .8)), skin, key="skin"))
near_eye[:2] = 1                                                          # the two that are taken hold of are the finest
start = 0
for i, (end, n, size, step) in enumerate(NEAR):
    on = (near_eye >= start) & (near_eye < end)
    scene.add(mesh(K.planted(K.protein(RECEPTOR, n, size, step, 3), root[on], stand[on], tall[on], tags[on]), receptor, key=f"receptors{i}"))
    start = end
start = 0
for i, (end, n, size, step) in enumerate(NEAR_BUD):
    on = (near_bud >= start) & (near_bud < end)
    scene.add(mesh(K.planted(K.protein(STUB, n, size, step, 9), bud[on], bud_stand[on], .7 + .8 * chance[on, 1], np.floor(chance[on, 2] * 7)), receptor, key=f"buds{i}"))
    start = end

# ------------------------------------------------------------------------------------------------ the antibody that comes first
REACH = .335 + .143                                                      # its hinge stands this far over the skin when it holds on
HOLD = root[:2].mean(0) + (0, 0, REACH)
gone = np.clip((TOUCH - T) / TOUCH, 0, 1)
settle = np.where(T > TOUCH, np.exp(-(T - TOUCH) * 5.5) * np.sin((T - TOUCH) * 17), 0)     # it gives a little when it takes hold
def seen_at(when, x, y, far):
    """The place that the camera sees at (x, y) of the frame at a moment, so far away."""
    i, k = int(np.searchsorted(T, when)), math.tan(FOV / 2) / 4
    return eye[i] + far * (ahead[i] + aside[i] * x * k + above[i] * y * k)


stops = [(0, seen_at(0, -1.0, 2.75, 7.6)), (1.1, seen_at(1.1, -.35, 2.35, 4.7)), (2.2, seen_at(2.2, .45, 1.8, 2.7)), (2.95, HOLD + (-.02, .16, .24)), (TOUCH, HOLD), (8, HOLD)]
way = np.stack([soften(keys(*((when, p[k]) for when, p in stops), end=0), .22) for k in range(3)], 1)
way[:, 2] -= .012 * settle
half = 2.3 * gone ** 1.35 / 2
tip = .95 * gone ** 1.25 * np.cos(2.2 * gone) / 2 + .012 * settle
yaw = (0 * T, 0 * T, np.sin(half), np.cos(half))
lean = (np.sin(tip) * .8, np.sin(tip) * .6, 0 * T, np.cos(tip))
turn = np.stack(K.times(yaw, lean), 1)
hero = mesh(K.alone(K.protein(ANTIBODY, 62, .021, .0065, 3)), ivory, key="hero")
hero.node.translation, hero.node.rotation, hero.node.scale = over(way), over(turn), (S, S, S)
scene.add(hero)


def carried(q, p):
    """The point `p` turned by the quaternions `q` (n x 4)."""
    u, w = q[:, :3], q[:, 3:]
    c = np.cross(u, np.broadcast_to(p, u.shape))
    return p + 2 * (w * c + np.cross(u, c))


# ------------------------------------------------------------------------------------------------ the many that follow
arc = R * np.arccos(np.clip(d[1:, 2], -1, 1))
due = np.interp(np.log(np.maximum(arc, .03)), np.log(WAVE), WAVE_T)      # when calm gets there: they bring it, so they are there just before
pick = (luck[1:, 4] < .80) & (d[1:] @ SEEN > -.25)
land_at = (root.reshape(-1, 2, 3).mean(1) + REACH * d)[1:][pick]
lands = (due - .30 * luck[1:, 5])[pick].clip(TOUCH + .35)
q_end = K.quaternion_of(F[1:][pick])
rng = np.random.default_rng(12)
m = len(lands)
come = 5.0 * unit(d[1:][pick] + .55 * SUN + rng.normal(0, .28, (m, 3))) * rng.uniform(.8, 1.5, (m, 1)) * np.clip(.35 + arc[pick] / 6, 0, 1)[:, None]
axis = unit(rng.normal(0, 1, (m, 3)))

drift = 700                                                              # and those that only drift by, out in the light
wide_at = np.c_[rng.uniform(-34, 34, drift), rng.uniform(1, 46, drift), rng.uniform(-6, 26, drift)]
wide_at = wide_at[(np.linalg.norm(wide_at, axis=1) > 13.0) & (np.min([np.linalg.norm(wide_at - (0, .28 * T[k], .3 * T[k]) - eye[k], axis=1) for k in range(0, len(T), 16)], 0) > 5)]
w = len(wide_at)


def path(k, when):
    """Where the many are at a moment, as `where_it_is` has it."""
    s = np.clip((lands - when) / 3.4, 0, 1.6)[:, None]
    return land_at + come * s ** 1.7 + .22 * np.sin(2.1 * s + 6 * axis) * s


in_view = np.zeros(m, bool)
for k in range(0, len(T), 16):
    in_view |= K.ever_seen(path(k, T[k]), eye[k:k + 1], ahead[k:k + 1], aside[k:k + 1], above[k:k + 1], LOOKS[4], .7)
clear_of = np.min([np.linalg.norm(path(k, T[k]) - eye[k], axis=1) / np.maximum(1.5, .30 * distance[k]) for k in range(0, len(T), 8)], 0)
line = np.zeros(m, bool)                                                 # nor between it and the first one
for k in range(0, int(4.8 / LENGTH * len(T)), 8):
    g = way[k] - eye[k]
    p = path(k, T[k]) - eye[k]
    s_ = p @ g / (g @ g)
    line |= (s_ > 0) & (s_ < 1.0) & (np.linalg.norm(p - s_[:, None] * g, axis=1) < .75)
free = (clear_of > 1) & ~line & in_view
land_at, come, axis, q_end, lands = (v[free] for v in (land_at, come, axis, q_end, lands))
how_far = arc[pick][free]

LIN = {k: [((int(c[i:i + 2], 16) / 255 + .055) / 1.055) ** 2.4 for i in (1, 3, 5)] for k, c in dict(dark=DARK, mid=MID, gleam=GLEAM).items()}


def hung(ray):
    """`air` of look.slang, for a direction of looking."""
    c = X.clip(.5 + .5 * sum(ray[k] * float(SUN[k]) for k in range(3)), 0, 1)
    c3, c11 = c * c * c * c, X.exp(11 * X.log(X.maximum(c, 1e-4)))
    low, dn = .35 + .65 * X.clip(.6 + ray[2], 0, 1), DAWN
    return [LIN["dark"][k] * low + dn * (LIN["mid"][k] * (.05 + .55 * c3 + .35 * c11) + LIN["gleam"][k] * (.07 * c11 + .85 * c11 ** 5)) for k in range(3)], c3


EYE = [formula(eye[:, k]) for k in range(3)]
THICK, DAWN = X.exp(formula(np.log(thick))), formula(dawn)


def far_one(shape, key):
    """What draws an antibody as a row of a table: its colours fade into the air as the shader's do."""
    p, f, n, uv = shape
    ivory3, rose3 = np.array([.93, .89, .84]), np.array([.88, .10, .34])
    k = np.clip((uv[:, 1:] - .25) / .5, 0, 1)
    tint = (ivory3 + (rose3 - ivory3) * k * k * (3 - 2 * k)) * (.45 + .55 * uv[:, :1])

    def made(r):
        away = [r.place[i] - EYE[i] for i in range(3)]
        far = X.sqrt(sum(a * a for a in away))
        ray = [a / far for a in away]
        clear = X.exp(-far * THICK)
        haze, behind = hung(ray)
        m = P.Mesh(p, f, normals=n, vertex_colors=tint, roughness=1 - .56 * clear, casts_shadows=key in ("near", "mid"))
        m.node.base_color = (clear, clear, clear)
        m.node.emission = tuple(haze[i] * (1 - clear) + clear * (.03 + .17 * behind * DAWN) * LIN["gleam"][i] for i in range(3))
        return m
    return made


def coming(r):
    """From 1, far out, to 0, where it holds on."""
    return X.clip((r.lands - t) / 3.4, 0, 1.6)


def where_it_is(r):
    s = coming(r)
    e = X.where(s > 0, X.exp(1.7 * X.log(X.maximum(s, 1e-6))), 0)
    return tuple(r.land[k] + r.come[k] * e + .22 * X.sin(2.1 * s + 6 * r.axis[k]) * s for k in range(3))


def how_it_turns(r):
    a = 1.5 * coming(r) * (.6 + .5 * r.axis[1])
    return K.times((r.q[0], r.q[1], r.q[2], r.q[3]), tuple(X.sin(a) * r.axis[k] for k in range(3)) + (X.cos(a),))


for name, on, (n, size, step) in (("near", how_far < 3.2, (40, .025, .0115)), ("mid", (how_far >= 3.2) & (how_far < 9), (20, .033, .018)), ("far", how_far >= 9, (6, .052, .040))):
    rows = P.Rows(land=land_at[on], come=come[on], axis=axis[on], q=q_end[on], lands=lands[on], place=where_it_is, turn=how_it_turns, size=float(S))
    scene.add(P.Copies(far_one(K.protein(ANTIBODY, n, size, step, 3), name), rows, key=f"antibodies.{name}"))
spin = unit(rng.normal(0, 1, (w, 3)))
drifting = P.Rows(at=wide_at, axis=spin, phase=rng.uniform(0, TAU, w),
                  place=lambda r: (r.at[0] + .25 * X.sin(.5 * t + r.phase), r.at[1] - .28 * t, r.at[2] - .30 * t + .2 * X.sin(.7 * t + 2 * r.phase)),
                  turn=lambda r: P.quaternion(r.phase + .5 * t, (r.axis[0], r.axis[1], r.axis[2])), size=float(S))
scene.add(P.Copies(far_one(K.protein(ANTIBODY, 5, .055, .050, 3), "drift"), drifting, key="antibodies.drift"))

# ------------------------------------------------------------------------------------------------ motes in the light, close by
g = 420
motes = P.Rows(at=np.c_[rng.uniform(-3.2, 3.2, g), rng.uniform(.4, 9, g), 10 + rng.uniform(.0, 3.4, g)], phase=rng.uniform(0, TAU, g), size=.003 + .011 * rng.uniform(0, 1, g) ** 3,
               place=lambda r: (r.at[0] + .06 * X.sin(.9 * t + r.phase), r.at[1] - .05 * t, r.at[2] - .03 * t + .05 * X.sin(.7 * t + 2 * r.phase)))


def mote(r):
    m = P.Sphere(radius=1, resolution=12, color="#000000", casts_shadows=False)
    m.node.emission = tuple(1.6 * DAWN * LIN["gleam"][k] for k in range(3))
    return m


scene.add(P.Copies(mote, motes, key="motes"))

# ------------------------------------------------------------------------------------------------ all round
own_air = {k: AIR[k] for k in ("eye", "sun", "dark", "mid", "gleam", "dawn", "clock")}
beyond = P.ShaderMaterial("look.slang", "Beyond", **own_air)
scene.add(P.ParametricSurface(lambda u, v: (420 * X.cos(u) * X.cos(v), 420 * X.sin(u) * X.cos(v), 420 * X.sin(v)), u_range=(0, TAU), v_range=(-1.57, 1.57),
                              resolution=(64, 32), material=beyond, casts_shadows=False, key="beyond"))
CELLS = (((-25, 21, -3), 8.5, 1), ((24, 27, -9), 10.5, 2), ((-4, 46, -12), 11, 3), ((-46, 52, 4), 11, 2), ((41, 58, 5), 12, 1), ((17, 88, 6), 12, 3), ((-24, 92, 14), 12, 1))
OTHER = dict(ember="#ff3010", **AIR)
tuft = K.protein(RECEPTOR, 2, .060, .062, 3)
OTHER["thick"] = over(thick * keys((0, .42), (TOUCH, .42), (6, 1), (8, 1)))                # those glow through more of the air
other = P.ShaderMaterial("look.slang", "Other", flesh="#7c1638", fold="#22051c", heat=.75, **OTHER)
other_receptor = P.ShaderMaterial("look.slang", "Other", flesh="#e8563f", fold="#7a1838", heat=.3, **OTHER)
for i, (at, r, seed) in enumerate(CELLS):
    (bp, bf, bn), feet_at, up = K.other_cell(seed)
    ball = P.Mesh(bp, bf, normals=bn, material=other, casts_shadows=False, key=f"cell{i}")
    tp, tf, tn, _ = K.planted(tuft, feet_at, K.frame_about(up, np.arange(len(up)) * 2.4), np.full(len(up), .1), np.zeros(len(up)))
    hair = P.Mesh(tp, tf, normals=tn, material=other_receptor, casts_shadows=False, key=f"cell{i}.receptors")
    for part in (ball, hair)[:2 if i < 3 else 1]:
        part.node.translation, part.node.scale = at, (r, r, r)
        part.node.rotation = (0, math.sin(.3 * i), 0, math.cos(.3 * i))
        scene.add(part)

# ------------------------------------------------------------------------------------------------ the lens, and the print
sharp = ((np.array([0, 0, R + .42]) - eye) * ahead).sum(1)
focus = np.where(T < 4.6, sharp, sharp + (np.maximum(np.linalg.norm(eye, axis=1) - R, .5) - sharp) * np.clip((T - 4.6) / 1.4, 0, 1) ** 2 * .6)
aperture = soften(keys((0, .125), (TOUCH, .115), (4.4, .10), (5.4, .06), (6.6, .044), (8, .042)), .3)
most, more = np.argsort(np.where(root[:, 1] < 1.2, off, off + 1.6))[:60], np.argsort(np.where(bud[:, 1] < .8, bud_off, bud_off + 1.6))[:24]


def rows(*columns):
    return [tuple(float(x) for x in r) for r in np.column_stack(columns)]


lobes = []
for middle, axes, _, *_ in ANTIBODY:
    if max(axes) > .055:
        lobes.append((*over(way + S * carried(turn, np.array(middle))), S * (sum(axes) / 3 + .026)))
lobes += [(*over(way + S * carried(turn, np.array(p))), S * .055) for p in ((0, 0, .05), (0, 0, 0))]
lens = P.ShaderEffect("look.slang", "Lens", eye=over(eye), ahead=over(ahead), aside=over(aside), above=over(above), wide=math.tan(FOV / 2), focus=over(focus),
                      open=over(aperture), feet=rows(root[most], tall[most]), sides=rows(stand[most][:, :, 0], np.zeros(60)), ups=rows(grow[most], np.zeros(60)),
                      knots=[(*map(float, c), (a[0] + a[1]) / 2 + .007) for c, a, *_ in RECEPTOR], buds=rows(bud[more] + .085 * b[more], np.full(24, .062)), lobes=lobes)
spill = P.ShaderEffect("look.slang", "Spill", radius=.9, amount=.55, values={"from": .45})
finish = P.ShaderEffect("look.slang", "Finish", shadow="#5f7f9a", sheen="#a08a70", corners=.5, grain=.035, moment=X.floor(t * 24), dim=over(.3 + .7 * K.smooth(T / .6)))
view.add_effects(lens, spill, finish)

scene.wait(LENGTH)
P.run(scene)
