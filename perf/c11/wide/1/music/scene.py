"""Brahms, Romanze op. 118 no. 5: a trill in the dark, and the chord it comes home to, seen inside the piano.

1 unit is 1 cm. x runs along the keyboard from bass to treble, y along the strings away from the player, z up. The strings lie
at z = 0 and the hammers strike them at y = 0.
"""

import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light, Surface

LENGTH, FPS = 8.0, 60
NOW = X.time()
LOOK = "look.slang"
rng = np.random.default_rng(118)

# ================================================================ the music
# (key from 0 = A0, second, how hard, how warm its light is). The voicing is mine, after the piece's F major.
TRILL, HOME = (51, 53), 4.05          # c'' and d''; when the chord comes
score = []
t, k, gap = 0.02, 0, 0.190
while t < 3.12:                       # the trill quickens and grows
    score.append((TRILL[k % 2], t, 0.42 + 0.50 * (t / 3.12) ** 1.5, 0.0))
    t, k, gap = t + gap, k + 1, max(0.098, gap * 0.955)
CHORDS = [(HOME, 0.052, (20, 27, 32, 36, 39, 44, 48, 51, 56), 1.0),
          (HOME + 1.02, 0.020, (24, 31, 41, 46, 49, 58), 0.80),
          (HOME + 1.80, 0.020, (22, 29, 43, 48, 51, 60), 0.86),
          (HOME + 2.58, 0.024, (27, 34, 39, 46, 55, 63), 0.92),
          (HOME + 3.30, 0.030, (20, 32, 36, 44, 48, 56), 1.0)]
for at, roll, keys, force in CHORDS:
    score += [(key, at + roll * i, force * (0.85 + 0.15 * (i == len(keys) - 1)), 1.0) for i, key in enumerate(keys)]
for i, key in enumerate((27, 32, 36, 41, 34, 31, 36, 43, 36, 32, 39, 46)):   # the left hand between the chords
    at = HOME + 0.56 + 0.255 * i
    if all(abs(at - c[0]) > 0.06 for c in CHORDS):
        score.append((key, at, 0.52, 1.0))
score.sort(key=lambda h: h[1])
SOUNDING = sorted({h[0] for h in score})
PEDAL = HOME - 0.42                   # every damper leaves the strings

# ================================================================ where each string runs
KEYS = np.arange(88)
SECTION = np.digitize(KEYS, (21, 37, 65))
STRIKE = (KEYS - 43.5) * 1.39 + np.array([-4.6, -1.0, 1.0, 3.0])[SECTION]
WHOLE = np.where(KEYS < 21, 166 + (20 - KEYS) * 1.9, 5.2 * 1.88 ** ((87 - KEYS) / 12))
SHARE = np.interp(KEYS, (0, 40, 87), (1 / 8.2, 1 / 8.6, 1 / 13))       # where along it a string is struck
FRONT = -SHARE * WHOLE
BRIDGE = FRONT + WHOLE
SLOPE = np.where(KEYS < 21, 0.155 + 0.05 * KEYS / 20, -(0.012 + 0.125 * np.clip((87 - KEYS) / 66, 0, 1) ** 1.6))
HEIGHT = np.where(KEYS < 21, 2.6, 0.0)
WAY = 0.52 * (WHOLE / 34.0) ** 0.45                                     # seconds from end to end, slowed so that it is seen


def on(key, y):
    """The middle of a key's strings at y."""
    return np.array([STRIKE[key] + SLOPE[key] * y, y, HEIGHT[key]])


def unisons(key):
    """How many strings a key has, how far apart, and how thick."""
    if key < 9:
        return 1, 0.0, 0.23 - 0.007 * key
    if key < 21:
        return 2, 0.50, 0.145 - 0.003 * (key - 9)
    return 3, 0.34, 0.058 - 0.0003 * (key - 21)


# ================================================================ the camera: what it looks at, how far off, from which side
def path(keys, width=0.34, n=240):
    """Rows of (second, values...) as smooth tables."""
    a = np.array(keys, float)
    t = np.arange(int(LENGTH * n) + 1) / n
    pad = int(1.5 * n)
    kernel = np.exp(-0.5 * (np.arange(-pad, pad + 1) / (width * n)) ** 2)
    out = []
    for column in a[:, 1:].T:
        v = np.interp(np.arange(-pad, len(t) + pad) / n, a[:, 0], column)
        lo, hi = (column[1] - column[0]) / (a[1, 0] - a[0, 0]), (column[-1] - column[-2]) / (a[-1, 0] - a[-2, 0])
        s = np.arange(-pad, len(t) + pad) / n
        v = np.where(s < a[0, 0], column[0] + lo * (s - a[0, 0]), np.where(s > a[-1, 0], column[-1] + hi * (s - a[-1, 0]), v))
        out.append(np.convolve(v, kernel / kernel.sum(), "valid"))
    return [X.sampled(X.SampledTable(0, LENGTH, list(map(float, v))), NOW) for v in out]


# second, look at x, y, z, distance, azimuth, elevation, view, focus, opening
VIEWS = [(0.0, 12.6, 0.5, -1.0, 17.0, 194, 29, 34, 16.5, 0.30),
         (3.1, 13.0, 0.8, -0.8, 14.8, 205, 32, 34, 14.4, 0.30),
         (3.6, 11.5, 3.0, 0.0, 19.0, 213, 31, 36, 18.0, 0.27),
         (4.2, 3.0, 20.0, 4.0, 45.0, 240, 24, 43, 43.0, 0.17),
         (4.9, -12.0, 48.0, 14.0, 92.0, 268, 12, 50, 86.0, 0.10),
         (5.8, -21.0, 60.0, 21.5, 112.0, 281, 7.0, 53, 104.0, 0.08),
         (8.0, -26.0, 63.0, 26.0, 125.0, 289, 5.0, 54, 114.0, 0.08)]
LX, LY, LZ, DIST, AZ, EL, FOV, FOCUS, OPEN = path(VIEWS)
az, el = AZ * P.DEGREES, EL * P.DEGREES
BACK = (X.cos(el) * X.cos(az), X.cos(el) * X.sin(az), X.sin(el))
RIGHT = (-X.sin(az), X.cos(az), 0.0)
UP = (-X.sin(el) * X.cos(az), -X.sin(el) * X.sin(az), X.cos(el))
EYE = tuple(a + DIST * b for a, b in zip((LX, LY, LZ), BACK))

RATE = 240
moments = np.arange(int(LENGTH * RATE) + 1) / RATE


def table(values):
    return X.sampled(X.SampledTable(0, LENGTH, list(map(float, values))), NOW)


def rises(low, high, start, end):
    s = np.clip((moments - start) / (end - start), 0, 1)
    return table(low + (high - low) * s * s * (3 - 2 * s))


WARMTH = rises(0.22, 1.0, HOME - 0.15, HOME + 1.1)     # the warm lamp, which comes up with the chord

# ================================================================ the light the strings give, as data for the shaders
HITS, NOTES = 112, 28
assert len(score) <= HITS and len(SOUNDING) <= NOTES, (len(score), len(SOUNDING))
hits = np.zeros((HITS, 4))
hits[:len(score)] = [(SOUNDING.index(key), at, force, warm) for key, at, force, warm in score]
line, tone = np.zeros((NOTES, 4)), np.zeros((NOTES, 4))
for i, key in enumerate(SOUNDING):
    line[i] = STRIKE[key], SLOPE[key], FRONT[key], BRIDGE[key]
    tone[i] = WAY[key], SHARE[key], HEIGHT[key], 1
struck = P.ShaderTexture(LOOK, "Struck", size=(1600, NOTES), hits=hits, tone=tone, seconds=LENGTH)
field = P.ShaderTexture(LOOK, "Field", size=(560, 980), line=line, tone=tone, struck=struck, now=NOW, seconds=LENGTH)
spill = P.ShaderTexture(LOOK, "Spill", size=(160, 280), field=field, wide=3.2, stride=1)
wide = P.ShaderTexture(LOOK, "Spill", size=(160, 280), field=spill, wide=15.0, stride=4)
grit = P.ShaderTexture(LOOK, "Grit", size=(256, 256), unused=0)


def smooth(points, n=8):
    """A closed line that runs smoothly through the points."""
    p = np.array(points, float)
    out = []
    for i in range(len(p)):
        a, b, c, d = (p[(i + j) % len(p)] for j in (-1, 0, 1, 2))
        s = np.linspace(0, 1, n, endpoint=False)[:, None]
        out.append(0.5 * (2 * b + (c - a) * s + (2 * a - 5 * b + 4 * c - d) * s**2 + (3 * b - a - 3 * c + d) * s**3))
    return np.vstack(out)


def ccw(p):
    p = np.asarray(p, float)
    x, y = p.T
    return p if (x * np.roll(y, -1) - np.roll(x, -1) * y).sum() > 0 else p[::-1]


# the outline of the case, and of the plate behind the bridge
CASE = smooth([(-77, -46), (-77, 20), (-77, 90), (-77, 168), (-72, 200), (-56, 220), (-34, 225), (-14, 215), (-1, 196), (7, 170),
               (14, 142), (23, 116), (34, 94), (46, 77), (59, 61), (70, 42), (76, 20), (77, -4), (77, -46)], 10)
wall = np.array([p for p in CASE[10:-10]])
inward = np.gradient(wall, axis=0)
inward = np.column_stack([-inward[:, 1], inward[:, 0]]) / np.linalg.norm(inward, axis=1)[:, None]
inward *= np.sign((inward * (np.array([-25, 70]) - wall)).sum(1))[:, None]
HITCH = BRIDGE + 5 + 0.05 * WHOLE
outer = [p for p in wall + 0.8 * inward if not (p[0] > 0 and p[1] < 16)]
outer = np.array(outer) if outer[0][0] > 0 else np.array(outer[::-1])                  # from the treble round the tail to the bass
inner = np.array([on(k, HITCH[k] - 2.2)[:2] for k in KEYS[21:]])
plate = ccw(np.vstack([outer, [(-76.2, -30), (-70.8, -30), (-70.8, 60), (-68.5, 100), (-65, 122), (-61, 140), (-59, 156)], inner, [(68, 9)]]))


seen = wall + 0.8 * inward
ROUND = [(-60, 198, 4.6), (-68, 178, 3.6)]                           # the holes in the plate: x, y, radius
for y, r in ((36, 4.0), (48, 4.6), (61, 5.0), (76, 5.2), (93, 5.0), (111, 4.6), (128, 4.0)):       # between the hitch pins and the case
    i = np.argmin(np.abs(seen[:, 1] - y) + 200 * (seen[:, 0] < 0))
    gap = min(np.linalg.norm(inner - seen[i], axis=1).min(), 40)
    ROUND.append((*(seen[i] + inward[i] * gap * 0.52), min(r, 0.33 * gap)))
BARS = (20, 36, 64)                                                  # the plate has a bar over the strings after each of these keys

CORNER, EXTENT = (-80.0, -45.0), (160.0, 280.0)


def within(outline, x, y):
    """Which points lie in a closed outline."""
    p = np.asarray(outline, float)
    got = np.zeros(x.shape, bool)
    for (x0, y0), (x1, y1) in zip(p, np.roll(p, -1, 0)):
        if y0 != y1:
            got ^= ((y0 > y) != (y1 > y)) & (x < (x1 - x0) * (y - y0) / (y1 - y0) + x0)
    return got


@P.cached
def seen_from_above():
    """The instrument's plan in its colours, 0.4 cm a pixel, for the lid to mirror."""
    x, y = np.meshgrid(CORNER[0] + 0.4 * (np.arange(400) + 0.5), CORNER[1] + 0.4 * (np.arange(700) + 0.5))
    out = np.zeros((700, 400, 3))
    case = within(CASE, x, y)
    out[case] = (84, 54, 26)
    out[case & (y < 9.5)] = (16, 14, 14)
    out[within(plate, x, y) | (case & (y < -8))] = (178, 134, 62)
    for hx, hy, r in ROUND:
        far = np.hypot(x - hx, y - hy)
        out[far < r + 0.5] = (230, 176, 90)
        out[far < r] = (34, 22, 12)
    for k in KEYS:
        d = np.abs(x - STRIKE[k] - SLOPE[k] * y)
        if k > 20:
            out[(d < 0.8) & (np.abs(y - BRIDGE[k]) < 1.6)] = (196, 160, 104)
    for k in KEYS[::-1]:
        d = np.abs(x - STRIKE[k] - SLOPE[k] * y)
        out[(d < (0.30 if k < 21 else 0.40)) & (y > FRONT[k]) & (y < BRIDGE[k])] = (150, 88, 54) if k < 21 else (118, 116, 122)
        if k < 68:
            out[(d < 0.52) & (y > 3) & (y < 8)] = (8, 8, 9)
    for left in BARS:
        k = left + 1
        d = np.abs(x - (STRIKE[left] + STRIKE[k]) / 2 - SLOPE[k] * y)
        out[(d < 1.0) & (y > FRONT[k] - 3) & (y < BRIDGE[k] + 13)] = (214, 164, 78)
    # the warm lamp stands on the right, near the keys
    out *= (0.42 + 0.72 * np.exp(-((x - 62) ** 2 + (y - 55) ** 2) / 95.0**2))[..., None]
    out = np.dstack([out.clip(0, 255), np.full(x.shape, 255)])
    return out.astype(np.uint8)


PLAN = seen_from_above()


def stuff(tint, vein=None, *, metal=0.0, rough=0.5, kind=0, shine=1.0):
    return P.ShaderMaterial(LOOK, "Stuff", tint=tint, vein=vein or tint, metal=metal, rough=rough, shine=shine, kind=kind, eye=EYE, warmth=WARMTH,
                            field=field, spill=spill, wide=wide, plan=PLAN, grit=grit, tiled=P.ShaderSampler(wrap="repeat"))


FELT = stuff("#f4e6cb", kind=1, rough=1.0, shine=1.5)
UNDERFELT = stuff("#7c1f2a", kind=1, rough=1.0)
MAPLE = stuff("#c0a068", "#8e6c3c", kind=2, rough=0.45)
SHANK = stuff("#d8ab72", "#a87642", kind=2, rough=0.5)
LACQUER = stuff("#060607", kind=4, rough=0.09)
LID = stuff("#050506", kind=6, rough=0.32)
RIM = stuff("#070708", kind=4, rough=0.30)
GOLD = stuff("#b98a3e", kind=3, metal=0.85, rough=0.38, shine=1.2)
BRASS = stuff("#d9ab55", metal=1.0, rough=0.24)
STEEL = stuff("#b9c0c9", metal=1.0, rough=0.22)
SPRUCE = stuff("#8c6f3c", "#573f1e", kind=5, rough=0.45)
VENEER = stuff("#432c1a", "#26170c", kind=2, rough=0.38)
ROD = stuff("#3a3d42", metal=0.7, rough=0.5)
DARK = stuff("#120d0a", rough=0.9)

scene = P.Scene(fps=FPS, background="#020203", look="film", fill_light=0)


# ================================================================ meshes
def prism(profile, width, bevel, steps=3):
    """A closed outline in (y, z), counter-clockwise seen from +x, drawn `width` along x about 0, its edges rounded."""
    p = np.array(profile, float)
    e = np.roll(p, -1, 0) - p
    n = np.stack([e[:, 1], -e[:, 0]], 1) / np.linalg.norm(e, axis=1)[:, None]
    m = n + np.roll(n, 1, 0)
    m /= np.maximum((m * m).sum(1, keepdims=True) / 2, 0.6)
    rings = []
    for side in (-1, 1):
        for a in np.linspace(0, math.pi / 2, steps + 1)[::1 if side < 0 else -1]:
            q = p - m * bevel * (1 - math.sin(a))
            rings.append(np.column_stack([np.full(len(p), side * (width / 2 - bevel * (1 - math.cos(a)))), q]))
    v, k = np.vstack(rings), len(p)
    i = np.arange(k)
    j = (i + 1) % k
    f = [np.stack([r * k + i, r * k + j, (r + 1) * k + j], 1) for r in range(len(rings) - 1)]
    f += [np.stack([r * k + i, (r + 1) * k + j, (r + 1) * k + i], 1) for r in range(len(rings) - 1)]
    c = np.vstack([v, [rings[0].mean(0), rings[-1].mean(0)]])
    f += [np.stack([np.full(k, len(v)), j, i], 1), np.stack([np.full(k, len(v) + 1), len(v) - k + i, len(v) - k + j], 1)]
    f = np.vstack(f)
    return c, f


def band(left, right, low, high, bevel=0.2, steps=3):
    """A strip between two lines of points (x, y), its top flat and its long edges rounded."""
    left, right = np.asarray(left, float), np.asarray(right, float)
    wide = np.linalg.norm(right - left, axis=1)[:, None]
    across = (right - left) / wide
    a = np.linspace(0, math.pi / 2, steps + 1)
    q = [(bevel * (1 - math.sin(t)), low + bevel * (1 - math.cos(t))) for t in a[::-1]]
    q += [(bevel * (1 - math.cos(t)), high - bevel * (1 - math.sin(t))) for t in a]
    ring = [np.column_stack([left + across * o, np.full(len(left), z)]) for o, z in q] + \
           [np.column_stack([right - across * o, np.full(len(left), z)]) for o, z in q[::-1]]
    v, m, k = np.stack(ring, 1).reshape(-1, 3), len(left), len(ring)
    i, j = np.arange(k), (np.arange(k) + 1) % k
    f = [np.stack([r * k + i, r * k + j, (r + 1) * k + j], 1) for r in range(m - 1)] + [np.stack([r * k + i, (r + 1) * k + j, (r + 1) * k + i], 1) for r in range(m - 1)]
    for r in (0, m - 1):
        f.append(np.array([(r * k, r * k + n, r * k + n + 1) for n in range(1, k - 1)]))
    return v, np.vstack(f)


def join(shapes):
    first = np.cumsum([0] + [len(v) for v, _ in shapes])
    return np.vstack([v for v, _ in shapes]), np.vstack([f + n for (_, f), n in zip(shapes, first)])


def rod(a, b, radius, sides=10, end=None):
    a, b = np.asarray(a, float), np.asarray(b, float)
    d = (b - a) / np.linalg.norm(b - a)
    u = np.cross(d, (0, 0, 1) if abs(d[2]) < 0.9 else (1, 0, 0))
    u /= np.linalg.norm(u)
    w = np.arange(sides) * math.tau / sides
    ring = np.outer(np.cos(w), u) + np.outer(np.sin(w), np.cross(d, u))
    i, j = np.arange(sides), (np.arange(sides) + 1) % sides
    return np.vstack([a + radius * ring, b + (end or radius) * ring]), np.vstack([np.stack([i, j, sides + j], 1), np.stack([i, sides + j, sides + i], 1)])


a = np.linspace(0, math.tau, 13)[:-1]
ball_points = np.vstack([[(math.cos(t) * math.cos(e), math.sin(t) * math.cos(e), math.sin(e)) for t in a] for e in np.linspace(-1.57, 1.57, 7)])
ball_faces = np.vstack([[(r * 12 + i, r * 12 + (i + 1) % 12, r * 12 + 12 + (i + 1) % 12), (r * 12 + i, r * 12 + 12 + (i + 1) % 12, r * 12 + 12 + i)] for r in range(6) for i in range(12)])


def mesh(shape, material, crease=40, shadows=True):
    m = P.Mesh(*shape, normals="smooth", crease=crease * P.DEGREES, material=material, double_sided=True, casts_shadows=shadows)
    scene.add(m)
    return m


# ================================================================ the hammers, by what is played
REST, CHECK = -20.5, -8.0


def swing(key):
    """A hammer's angle at each moment, in degrees; 0 is at the string."""
    out = np.full(len(moments), REST)
    mine = [h for h in score if h[0] == key]
    for i, (_, at, force, _) in enumerate(mine):
        after = mine[i + 1][1] if i + 1 < len(mine) else 99.0
        rise = min(0.085, 0.42 * (at - mine[i - 1][1])) if i else 0.085
        base = np.interp(at - rise, moments, out)
        s = np.clip((moments - (at - rise)) / rise, 0, 1)
        out = np.where(moments >= at - rise, base * (1 - s**1.7), out)
        held = after - at > 0.45
        low = CHECK if held else CHECK - 2.0
        s = np.clip((moments - at) / 0.060, 0, 1)
        out = np.where(moments > at, low * (1 - (1 - s) ** 2), out)
        off = at + (0.55 if held else 0.40)
        s = np.clip((moments - off) / 0.16, 0, 1)
        out = np.where(moments > off, low + (REST - low) * s * s * (3 - 2 * s), out)
    return out


PIVOT = np.array([-13.0, -5.74])


felt = smooth([(-0.62, 1.0), (-1.12, 1.9), (-1.22, 2.9), (-0.98, 4.1), (-0.52, 5.15), (0, 5.62), (0.52, 5.15), (0.98, 4.1), (1.22, 2.9), (1.12, 1.9), (0.62, 1.0)], 5)[::-1]
under = smooth([(-0.60, 0.7), (-0.74, 1.8), (-0.62, 3.0), (-0.24, 4.1), (0, 4.35), (0.24, 4.1), (0.62, 3.0), (0.74, 1.8), (0.60, 0.7)], 4)[::-1]
core = np.array([(-0.55, -1.0), (0.55, -1.0), (0.60, 1.7), (0.46, 2.9), (0.10, 3.95), (-0.10, 3.95), (-0.46, 2.9), (-0.60, 1.7)])


def moved(shape, at, turn=0.0, size=(1, 1, 1)):
    """A shape turned about the x axis through its origin, stretched and put somewhere."""
    v, f = shape
    v = v * size
    c, s = math.cos(turn), math.sin(turn)
    return np.column_stack([v[:, 0], c * v[:, 1] - s * v[:, 2], s * v[:, 1] + c * v[:, 2]]) + at, f


def many(shape, material, places, crease=40, shadows=True):
    """The shape at every place, as one mesh."""
    return mesh(join([moved(shape, at) for at in places]), material, crease, shadows)


AT = np.array([13.0, 0.0])
HAMMER = [(prism(ccw(felt) + AT, 1.02, 0.13), FELT, 50), (prism(ccw(under) + AT, 1.035, 0.03), UNDERFELT, 50),
          (prism(ccw(core) + AT, 1.06, 0.04), MAPLE, 25), (rod((0, 0, 0), (0, 12.6, 0), 0.30, 12), SHANK, 50)]
for shape, material, crease in HAMMER:
    mesh(join([moved(shape, (STRIKE[k], PIVOT[0], PIVOT[1] + HEIGHT[k]), REST * P.DEGREES) for k in KEYS if k not in SOUNDING]), material, crease)
    for k in SOUNDING:
        at = np.array([STRIKE[k], PIVOT[0], PIVOT[1] + HEIGHT[k]])
        mesh(moved(shape, at), material, crease).rotate(table(swing(k) * P.DEGREES), axis=P.RIGHT, about_point=at)

# ================================================================ the dampers
BANKS = [[k for k in range(a, b) if k not in TRILL] for a, b in ((0, 21), (21, 37), (37, 52), (52, 68))] + [[k] for k in TRILL]
SPAN = np.interp(KEYS, (0, 36, 67), (7.4, 5.0, 3.6))
DAMPER = [(prism(ccw([(0, 1.05), (5, 1.05), (5, 2.35), (4.7, 2.6), (0.3, 2.6), (0, 2.35)]), 1.0, 0.09), LACQUER, 25),
          (prism(ccw([(0.08, 0.07), (4.92, 0.07), (4.92, 0.88), (0.08, 0.88)]), 0.86, 0.10), FELT, 50),
          (prism(ccw([(0.03, 0.86), (4.97, 0.86), (4.97, 1.07), (0.03, 1.07)]), 0.95, 0.04), UNDERFELT, 50),
          (rod((0, 1, -12), (0, 1, 2.95), 0.075, 8), ROD, 60), (rod((-0.58, 1, 1.75), (-0.44, 1, 1.75), 0.13, 14), STEEL, 60)]
for j, bank in enumerate(BANKS):
    up = np.clip((moments - PEDAL - 0.012 * j) / 0.17, 0, 1)
    over = np.clip(moments - PEDAL - 0.012 * j - 0.17, 0, None)
    lift = 0.78 * up * up * (3 - 2 * up) * (1 + 0.10 * np.sin(34 * over) * np.exp(-11 * over))
    if bank[0] in TRILL:             # the fingers hold these two
        lift = np.maximum(lift, 0.62)
    lift = table(lift)
    for shape, material, crease in DAMPER:
        mesh(join([moved(shape, (STRIKE[k] + SLOPE[k] * 5, 3.0, HEIGHT[k]), size=(1, SPAN[k] / 5, 1)) for k in bank]), material, crease).shift((0, 0, lift))

# ================================================================ the strings
FURTHER = np.where(KEYS < 21, 0.00008, 0.00030)                        # a string grows towards its far end, or it would break up into dashes there
plain, wound = [], []
for key in KEYS:
    if key in SOUNDING:
        continue
    count, apart, radius = unisons(key)
    for i in range(count):
        aside = np.array([(i - (count - 1) / 2) * apart, 0, 0])
        (wound if key < 21 else plain).append(rod(on(key, FRONT[key]) + aside, on(key, BRIDGE[key]) + aside, radius, end=radius + FURTHER[key] * WHOLE[key]))
tails = []                               # from the agraffes over the felt to the pins, and from the bridge to the hitch pins
pins = []
for key in KEYS:
    count, apart, radius = unisons(key)
    for i in range(count):
        aside = np.array([(i - (count - 1) / 2) * apart, 0, 0])
        a, b = on(key, FRONT[key]) + aside, on(key, BRIDGE[key]) + aside
        pin = on(key, FRONT[key] - 8.0 - 2.7 * i - 1.3 * (key % 2)) + aside * 1.5 + (0, 0, 0.55)
        pins.append(pin)
        tails.append(rod(a, pin + (0.32, 0, 0), min(radius, 0.10)))
        tails.append(rod(b, on(key, BRIDGE[key] + 5 + 0.05 * WHOLE[key]) + aside * 0.6 - (0, 0, 0.6 if key > 20 else 0), min(radius, 0.10)))
COLD = dict(tint="#a3a9b3", eye=EYE, line=np.zeros(4), tone=np.zeros(4), row=-1, slope=-0.05, thick=0.075, wound=0.0, gain=0.0, now=0.0, seconds=LENGTH, struck=struck)
WIRE = P.ShaderMaterial(LOOK, "Wire", **COLD)
COPPER = P.ShaderMaterial(LOOK, "Wire", **{**COLD, "tint": "#8a5232", "wound": 0.13, "thick": 0.2})
mesh(join(plain), WIRE, 60, shadows=False)
mesh(join(wound), COPPER, 60)
mesh(join(tails), WIRE, 60, shadows=False)

# Those that are struck swing: the blow is a bend that runs to and fro between the ends, here as its first six overtones.
MODES = 6
for row, key in enumerate(SOUNDING):
    count, apart, radius = unisons(key)
    beta, way, reach = SHARE[key], WAY[key], WHOLE[key]
    bend = []
    for m in range(1, MODES + 1):
        q = np.zeros(len(moments))
        for _, at, force, _ in (h for h in score if h[0] == key):
            since = moments - at
            q += np.where(since > 0, force * np.sin(m * math.pi * beta) / m * np.sin(m * math.pi * np.clip(since, 0, None) / way)
                          * np.exp(-np.clip(since, 0, None) * (1.6 + 0.5 * m)), 0)
        bend.append(table(0.34 * q))
    wear = P.ShaderMaterial(LOOK, "Wire", **{**COLD, "line": line[row], "tone": tone[row], "row": row, "gain": 7.5, "slope": SLOPE[key], "now": NOW,
                                             **({"tint": "#8a5232", "wound": 0.13, "thick": 0.2} if key < 21 else {})})
    for i in range(count):
        aside = (i - (count - 1) / 2) * apart
        lean = 0.86 + 0.14 * i                      # three strings of a note never swing quite alike

        def string(u, v, key=key, aside=aside, bend=bend, radius=radius, lean=lean):
            y = FRONT[key] + u * WHOLE[key]
            off = sum(b * X.sin((m + 1) * math.pi * u) for m, b in enumerate(bend)) * lean
            r = radius + FURTHER[key] * WHOLE[key] * u
            return (STRIKE[key] + aside + SLOPE[key] * y + r * X.cos(math.tau * v) + 0.45 * off, y,
                    HEIGHT[key] + off + r * X.sin(math.tau * v))
        scene.add(P.ParametricSurface(string, resolution=(72, 9), material=wear, casts_shadows=False))

# ================================================================ iron, pins, bridges
edge = np.array([(-73, FRONT[0] + 0.9), *[(STRIKE[k], FRONT[k] + 0.9) for k in KEYS], (73, FRONT[87] + 0.9)])
mesh(band(edge, np.column_stack([edge[:, 0], np.full(len(edge), -44.0)]), -3.4, -1.15, 0.22), GOLD, 40)


def strut(left, low, high, width=1.7, ends=(3.0, 13.0)):
    """A bar of the plate over the strings between two keys, that comes down onto the plate at both ends."""
    k = left + 1
    x = (STRIKE[left] + STRIKE[k]) / 2
    ys = np.linspace(FRONT[k] - ends[0], BRIDGE[k] + ends[1], 60)
    far = np.minimum((ys - ys[0]) / 5.0, (ys[-1] - ys) / 9.0).clip(0, 1)
    rise = far * far * (3 - 2 * far)
    top, foot = -1.0 + (high + 1.0) * rise, -1.6 + (low + 1.6) * rise
    a = np.linspace(0, math.tau, 28, endpoint=False)
    sx, sz = np.sign(np.cos(a)) * np.abs(np.cos(a)) ** 0.42, np.sign(np.sin(a)) * np.abs(np.sin(a)) ** 0.42
    rings = [np.column_stack([x + SLOPE[k] * y + sx * (width / 2) * (1.0 - 0.14 * sz) * (1.35 - 0.35 * r), np.full(28, y), (t + f) / 2 + sz * (t - f) / 2])
             for y, t, f, r in zip(ys, top, foot, rise)]
    i, j = np.arange(28), (np.arange(28) + 1) % 28
    f = [np.stack([r * 28 + i, (r + 1) * 28 + j, r * 28 + j], 1) for r in range(59)] + [np.stack([r * 28 + i, (r + 1) * 28 + i, (r + 1) * 28 + j], 1) for r in range(59)]
    return np.vstack(rings), np.vstack(f)


mesh(join([strut(20, 3.5, 6.4), strut(36, 0.7, 3.9), strut(64, 0.7, 3.7, ends=(3.0, 24.0))]), GOLD, 50)

bass = np.array([on(k, BRIDGE[k]) for k in KEYS[:21]])
bends = np.vstack([bass[0] + (bass[0] - bass[1]) * 2, bass, bass[-1] + (bass[-1] - bass[-2]) * 2])
bway = np.gradient(bends, axis=0)
bside = np.column_stack([-bway[:, 1], bway[:, 0]]) / np.linalg.norm(bway[:, :2], axis=1)[:, None]


def ribbon(middle, side, left, right):
    return ccw(np.vstack([middle[:, :2] + side * left, (middle[:, :2] + side * right)[::-1]]))


def flat(points):
    return P.Polygon(*[(float(x), float(y), 0.0) for x, y in points], stroke_width=0, fill_opacity=1)


stretch = bends.copy()
stretch[0] += (bends[0] - bends[1]) * 2.2
stretch[-1] += (bends[-1] - bends[-2]) * 2.0
holes = [flat(ribbon(stretch, bside, 6.0, -5.0)).round_corners(2.5), *(P.Circle(r).move_to((x, y, 0)) for x, y, r in ROUND)]
rear = P.Extrusion(P.Difference(flat(plate), *holes), 1.9, bevel=0.35, material=GOLD)
scene.add(rear.shift((0, 0, -2.8)))
hitch = np.array([on(k, HITCH[k]) - (0, 0, 0.6 if k > 20 else 0) for k in KEYS])
many(rod((0, 0, -3.4), (0, 0, 0.45), 0.17, 8), STEEL, hitch, 60)

agraffes = np.array([on(k, FRONT[k]) for k in KEYS])
many(prism(ccw([(-0.22, -1.2), (0.22, -1.2), (0.22, 0.25), (0.12, 0.38), (-0.12, 0.38), (-0.22, 0.25)]), 1.12, 0.05), BRASS, agraffes, 25)
post = np.array(pins)
many(join([rod((0, 0, -1.9), (0, 0, 1.6), 0.34, 14)]), STEEL, post, 60)
many(prism(ccw([(-0.24, 1.5), (0.24, 1.5), (0.24, 2.5), (-0.24, 2.5)]), 0.48, 0.05), STEEL, post, 25)
many(join([rod((0, 0, z), (0, 0, z + 0.09), 0.44, 16) for z in np.arange(-0.25, 0.3, 0.115)]), STEEL, post, 60)

LONG = KEYS[21:]
across = np.array([on(k, BRIDGE[k]) for k in LONG])
ends = np.vstack([across[0] + (across[0] - across[1]) * 3, across, across[-1] + (across[-1] - across[-2]) * 3])
way = np.gradient(ends, axis=0)
side = np.column_stack([-way[:, 1], way[:, 0]]) / np.linalg.norm(way[:, :2], axis=1)[:, None]


mesh(band(ends[:, :2] + side * 1.6, ends[:, :2] - side * 1.6, -4.6, -0.10, 0.18), MAPLE, 40)
mesh(band(bends[:, :2] + bside * 1.7, bends[:, :2] - bside * 1.7, -4.6, 2.50, 0.18), MAPLE, 40)
nails = []
for key in KEYS:
    count, apart, radius = unisons(key)
    for i in range(count):
        for d in (-0.75, 0.75):
            nails.append(on(key, BRIDGE[key] + d) + ((i - (count - 1) / 2) * apart + 0.12 * np.sign(d), 0, 0.12))
many(rod((0, 0, -0.5), (0, 0, 0.12), 0.075, 8), STEEL, np.array(nails), 60)

# ================================================================ the case
BACKWALL = CASE[:-10]
mesh((np.array([(x, y, -5.0) for x, y in ((-80, 9.5), (80, 9.5), (80, 235), (-80, 235))]), np.array([(0, 1, 2), (0, 2, 3)])), SPRUCE)
mesh((np.array([(x, y, -13.0) for x, y in ((-90, -60), (90, -60), (90, 12), (-90, 12))]), np.array([(0, 1, 2), (0, 2, 3)])), DARK)
mesh((np.array([(-80, 9.5, -5.0), (80, 9.5, -5.0), (80, 9.5, -13.0), (-80, 9.5, -13.0)]), np.array([(0, 1, 2), (0, 2, 3)])), DARK)
walls = []
w = np.gradient(BACKWALL, axis=0)
out = np.column_stack([w[:, 1], -w[:, 0]]) / np.linalg.norm(w, axis=1)[:, None]
out *= np.sign((out * (BACKWALL - np.array([-10, 80]))).sum(1))[:, None]
sheet = [np.column_stack([BACKWALL + out * o, np.full(len(BACKWALL), z)]) for o, z in ((0, -6), (0, 14.6), (0.4, 15), (4.6, 15), (5, 14.6), (5, -30))]
n, i = len(BACKWALL), np.arange(len(BACKWALL) - 1)
walls = (np.vstack(sheet), np.vstack([np.stack([r * n + i, r * n + i + 1, (r + 1) * n + i + 1], 1) for r in range(5)] +
                                     [np.stack([r * n + i, (r + 1) * n + i + 1, (r + 1) * n + i], 1) for r in range(5)]))
mesh(walls, RIM, 40)
inside = [np.column_stack([BACKWALL - out * 0.15, np.full(len(BACKWALL), z)]) for z in (-6, 11.0, 11.2)]
inside[2][:, :2] += out * 0.2
mesh((np.vstack(inside), walls[1][walls[1].max(1) < 3 * n]), VENEER, 40)

# the lid, hinged on the left
OPENING = 38 * P.DEGREES
c, s = math.cos(OPENING), math.sin(OPENING)
lid = np.array([(-82, -20), *[(x, y) for x, y in BACKWALL if y > -20], (82, -20)])
lid = np.array([(x, max(y, -20)) for x, y in lid]) * (1.03, 1.0)
lid = P.Extrusion(flat(ccw(lid)), 2.2, bevel=0.7, material=LID)
scene.add(lid.rotate(-OPENING, axis=P.UP, about_point=(-84, 0, 0)).shift((0, 0, 16)))

# ================================================================ the hall: a few lights, far away
for i in range(15):
    a = rng.uniform(-0.35, 1.0)
    far = rng.uniform(560, 800)
    at = np.array([10 + far * math.sin(a), -40 + far * math.cos(a), 30 + far * rng.uniform(-0.03, 0.10)])
    glow = Surface(positions=ball_points * rng.uniform(2.6, 5.2) + at, indices=ball_faces, casts_shadows=False)
    glow.base_color = (0, 0, 0)
    glow.emission = tuple(rng.uniform(0.12, 1.0) ** 2 * np.array([1.0, 0.44, 0.12]))
    scene.core.add(glow)

# ================================================================ lamps
def panel(at, size, colour, lux, to=(10, 5, 0), shadows=True, over=None):
    """A lamp that gives `lux` at a point; `over`: what share of it at each moment."""
    lamp = Light(kind="rectangle", size=size, casts_shadows=shadows, color=colour)
    lamp.translation = at
    lamp.aim(to, illuminance=lux)
    if over is not None:
        lamp.power = float(lamp.base("power")) * over
    scene.core.add(lamp)
    return lamp


panel((95, 70, 75), (46, 46), (1.0, 0.70, 0.40), 5.0, over=WARMTH)
panel((30, 215, 85), (60, 30), (0.42, 0.60, 1.0), 1.5, to=(5, 30, 0), over=rises(1.0, 0.05, HOME - 0.2, HOME + 0.9))
panel((-30, -70, 70), (40, 40), (0.62, 0.74, 1.0), 0.35, to=(5, 10, 0), shadows=False)
panel((34, 7, -1.5), (6, 4), (0.80, 0.88, 1.0), 1.2, to=(12, 0, -3), shadows=False, over=rises(1.0, 0.0, HOME - 0.4, HOME + 0.3))
room = Light(kind="environment", color=(0.55, 0.66, 1.0), casts_shadows=False)
room.illuminance = 0.05
scene.core.add(room)

# ================================================================ what sees it
camera = scene.camera
camera.set(look_at=(LX, LY, LZ), distance=DIST, azimuth=az, elevation=el, fov=FOV * P.DEGREES)
SEEN = dict(eye=EYE, right=RIGHT, up=UP, back=BACK, tangent=X.tan(0.5 * FOV * P.DEGREES), focus=FOCUS, open=OPEN)
lens = P.ShaderEffect(LOOK, "Lens", dampers=(3.0, 8.0, 2.6, STRIKE[67] + 0.6), lid=(-84.0, 16.0, math.sin(OPENING), math.cos(OPENING)), **SEEN)
motes = P.ShaderTexture(LOOK, "Motes", size=(96, 1), now=NOW, **SEEN)
dust = P.ShaderEffect(LOOK, "Dust", motes=motes, amount=rises(0.35, 1.0, HOME, HOME + 1.2))
near_glow = P.ShaderEffect(LOOK, "Bloom", radius=0.18, amount=0.5, values={"from": 0.5})
wide_glow = P.ShaderEffect(LOOK, "Bloom", radius=1.3, amount=rises(0.8, 1.3, HOME, HOME + 0.6), values={"from": 0.45})
finish = P.ShaderEffect(LOOK, "Finish", corner=0.55, grain=0.035, beat=X.floor(NOW * 24), lift=rises(1.0, 1.6, HOME, HOME + 1.0))
camera.add_effects(lens, dust, near_glow, wide_glow, finish)

scene.wait(LENGTH)
P.run(scene)
