"""Why a saddle is not a peak: one land with two summits and the pass between them, without a word.

A level plate stands flat on a summit: every way out leads down, the land stays under it, and a marble
set there rolls away. It slides down the ridge, leaning with the slope, and comes level again on the pass. The ground is as flat there,
but half the ways lead down and half lead up. Cut along the ridge, the pass is the lowest point, and a
marble comes to rest in it; cut across, it is the highest, and the marble rolls away. Last the plate
spreads over the whole land: a level that closes into a ring round a summit crosses itself at a pass.

The land is a formula carved by gullies. The library lights it with three lamps and a sky; the shadows
that they would cast and the darkness in the hollows are worked out here, once, and are part of the
land's colours: a mesh for every pair of a height band and a depth of shade. Whatever moves is worked
out here too, frame by frame, and played from tables.
"""

import math

import numpy as np

import palladion
from palladion import Mobject, Scene, Wait
from palladion import expr as X
from palladion.core import Camera, Group, Light, Surface, Tracker

TAU = 2 * math.pi
FPS, LENGTH = 60, 60.0

# ---------------------------------------------------------------- colours
NIGHT = "#0a0d20"
DOWN, UP, LEVEL = "#ff7a30", "#2fe3e8", "#ffe7b0"             # the ways that sink, the ways that climb, the plate
HEIGHTS = [(-1.9, "#1a2766"), (-1.2, "#2a347a"), (-.6, "#4a4696"), (-.05, "#7c5fae"), (.4, "#bd7fae"),
           (.85, "#f0a29a"), (1.3, "#ffc99c"), (1.75, "#fff1da")]


def linear(colour):
    c = np.array([int(colour[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return np.where(c > .04045, ((c + .055) / 1.055)**2.4, c / 12.92)


def tint(z):
    """The land's colour at a height."""
    stops = np.array([linear(c)**(1 / 2.2) for _, c in HEIGHTS])
    return np.stack([np.interp(z, [h for h, _ in HEIGHTS], stops[:, k]) for k in range(3)], -1)**2.2


# ---------------------------------------------------------------- the land, on a square grid
R, BASE = 4.0, -2.15                                            # the block's radius, and where it stands
N, HALF = 760, 1.06 * R
AXIS = np.linspace(-HALF, HALF, N)
STEP = AXIS[1] - AXIS[0]
GX, GY = np.meshgrid(AXIS, AXIS, indexing="ij")
TALL, WIDE, DEEP = (3.02, 3.45), (1.60, 1.66), (1.30, 1.36)      # the two mountains: height, half width along the ridge, across


def ridge(x, west, east):
    return sum(t * np.exp(-((x - m) / w)**2) for t, w, m in zip(TALL, WIDE, (west, east)))


along = np.linspace(-1, 1, 200001)
WEST, EAST = np.array((-2.02, 2.06)) - along[np.argmin(ridge(along, -2.02, 2.06))]   # so that the pass is at 0


def bump(x, y, r, power=2):
    return np.exp(-(((GX - x)**2 + (GY - y)**2) / r**2)**power)


def carve(px, py, dx, dy, cells=np.random.default_rng(5).random((64, 64, 2)) / 2):
    """Waves across the direction (dx, dy), of a phase of their own in every cell, blended: gullies. And their slope."""
    ix, iy = np.floor(px).astype(int), np.floor(py).astype(int)
    value, gx, gy, total = (np.zeros_like(px) for _ in range(4))
    for i in range(-2, 2):
        for j in range(-2, 2):
            h = cells[(ix - i) % 64, (iy - j) % 64]
            qx, qy = px - ix + i - h[..., 0], py - iy + j - h[..., 1]
            weight = np.exp(-2 * (qx * qx + qy * qy))
            phase = TAU * (qx * dx + qy * dy)
            s = -np.sin(phase) * weight
            value += np.cos(phase) * weight
            gx += s * (qx + dx)
            gy += s * (qy + dy)
            total += weight
    return value / total, gx / total, gy / total


def make_land():
    h = sum(t * np.exp(-((GX - m) / w)**2 - (GY / d)**2) for t, w, d, m in zip(TALL, WIDE, DEEP, (WEST, EAST)))
    hills = ((.55, -2.7, 3.1, 1.1), (.80, 2.9, -3.0, 1.15), (.50, 2.0, 3.5, 1.0), (.62, -2.2, -3.4, 1.1), (.35, -.2, 4.2, 1.2))
    h += (1 - bump(0, 0, 1.7)) * sum(t * bump(x, y, r, 1) for t, x, y, r in hills)
    h -= float(ridge(0., WEST, EAST))
    hx, hy = np.gradient(h, STEP)
    steep = np.clip(1.1 * np.hypot(hx, hy), .2, 1)
    smooth = (1 - bump(0, 0, 1.05)) * (1 - bump(WEST, 0, .55)) * (1 - bump(EAST, 0, .55))     # where a slope is read, none
    smooth *= (1 - .8 * np.exp(-(GY / .28)**2)) * (1 - .8 * np.exp(-(GX / .28)**2))
    cut, cx, cy = (np.zeros_like(h) for _ in range(3))
    size, fine = 1.0, .95
    for share in (.42, .46, .40, .3):
        value, gx, gy = carve(GX * fine + 11.3, GY * fine + 7.7, .62 * hy + .5 * cy, -.62 * hx - .5 * cx)
        cut, cx, cy = cut + size * value, cx + .5 * size * fine * gx, cy + .5 * size * fine * gy
        size, fine = size * share, fine * 2
    return h + .215 * cut * smooth * steep


def sample(field, x, y):
    """A grid's value between its points."""
    u, v = (np.clip((np.asarray(c, float) + HALF) / STEP, 0, N - 1.001) for c in (x, y))
    i, j = u.astype(int), v.astype(int)
    a, b = u - i, v - j
    if field.ndim == 3:
        a, b = a[..., None], b[..., None]
    return (field[i, j] * (1 - a) + field[i + 1, j] * a) * (1 - b) + (field[i, j + 1] * (1 - a) + field[i + 1, j + 1] * a) * b


LAND = make_land()
SX, SY = np.gradient(LAND, STEP)
NORMAL = np.stack([-SX, -SY, np.ones_like(SX)], -1) / np.sqrt(1 + SX**2 + SY**2)[..., None]


def height(x, y):
    return sample(LAND, x, y)


def normal(x, y):
    n = sample(NORMAL, x, y)
    return n / np.linalg.norm(n, axis=-1)[..., None]


fine = np.linspace(-.3, .3, 1201)
WEST, EAST = (float(x + fine[np.argmax(height(x + fine, 0 * fine))]) for x in (WEST, EAST))      # the summits as carved


# ---------------------------------------------------------------- lamps: a low sun behind the pass, a cool fill, a thin rim
def unit(v):
    return np.asarray(v, float) / np.linalg.norm(v)


SUN, SUN_COLOUR, SUN_LUX = unit((-.58, .62, .54)), np.array((1., .78, .56)), 5.0
FILL, FILL_COLOUR, FILL_LUX = unit((-.5, -.75, .55)), np.array((.62, .58, 1.)), .75
RIM, RIM_COLOUR, RIM_LUX = unit((.9, .1, .25)), np.array((.75, .45, 1.)), .7
SKY_COLOUR, SKY_LUX = np.array((.60, .60, 1.)), .55
EYE = np.array((.3, .55, .15))                                   # how bright a colour looks


def shine(back, up=(0, 0, 1)):
    """The rotation (x, y, z, w) that turns local +z to `back`: a camera looks, and a lamp shines, the other way."""
    b = unit(back)
    r = unit(np.cross(up, b))
    u = np.cross(b, r)
    return (math.copysign(math.sqrt(max(0., 1 + r[0] - u[1] - b[2])) / 2, u[2] - b[1]),
            math.copysign(math.sqrt(max(0., 1 - r[0] + u[1] - b[2])) / 2, b[0] - r[2]),
            math.copysign(math.sqrt(max(0., 1 - r[0] - u[1] + b[2])) / 2, r[1] - u[0]),
            math.sqrt(max(0., 1 + r[0] + u[1] + b[2])) / 2)


def above_ground(x, y, soft=0.):
    """The land's height, and the floor's round it, with an edge as soft as this."""
    r = np.hypot(x, y)
    return BASE + (height(x, y) - BASE) * (np.clip((R + soft - r) / (2 * soft), 0, 1) if soft else r < R)


def sunlight(x, y, z, steps, edge=0.):
    """The share of the sun that reaches a point, from 0 in a shadow to 1: a wide sun, so a soft edge that widens."""
    flat = np.linalg.norm(SUN[:2])
    clear = np.ones_like(x)
    for s in steps:
        over = z + SUN[2] / flat * s - above_ground(x + SUN[0] / flat * s, y + SUN[1] / flat * s, edge * min(1.2 + s, 6 * s))
        clear = np.minimum(clear, np.clip(.5 + over / (.15 * s + .01 + edge), 0, 1))
    return clear * clear * (3 - 2 * clear)


def openness(x, y, z, ways=14):
    """The share of the sky that a point sees."""
    seen = np.zeros_like(x)
    for a in np.arange(ways) * TAU / ways:
        most = np.zeros_like(x)
        for s in np.geomspace(.04, 2.4, 11):
            rise = above_ground(x + math.cos(a) * s, y + math.sin(a) * s) - z
            most = np.maximum(most, rise / np.hypot(rise, s))
        seen += 1 - most
    return (seen / ways)**1.25


def doubled(coarse):
    k = np.linspace(0, len(coarse) - 1, N)
    i = np.minimum(k.astype(int), len(coarse) - 2)
    a = (k - i)[:, None]
    rows = coarse[i] * (1 - a) + coarse[i + 1] * a
    return rows[:, i] * (1 - a.T) + rows[:, i + 1] * a.T


HALVED = GX[::2, ::2], GY[::2, ::2], LAND[::2, ::2]
SUNNY, OPEN = doubled(sunlight(*HALVED, np.concatenate([np.geomspace(.03, .55, 22), np.linspace(.6, 7.5, 100)]))), doubled(openness(*HALVED))

# ---------------------------------------------------------------- meshes
GAP = .125                                                       # between two level lines
SHADES, HUES = 30, .3                                             # steps of shade, and how far apart two hues of it are
random = np.random.default_rng(3)


def dress(node, colour, rough=.8, metal=0.):
    node.base_color = tuple(np.clip(np.asarray(colour, float), 0, 1).tolist())
    if node.domain != node.DOMAINS["display"]:
        node.roughness, node.metalness = rough, metal
    return node


def mesh(points, triangles, colour, key, *, normals=None, smooth=None, flat=False, **look):
    """A Surface of the points that the triangles use. `flat`: an unlit colour."""
    used, triangles = np.unique(triangles, return_inverse=True)
    shading = {} if flat else dict(normals=normals[used]) if normals is not None else dict(smooth=smooth)
    node = Surface(positions=np.asarray(points)[used], indices=triangles.reshape(-1, 3), **shading, double_sided=True, key=key,
                   domain="display" if flat else "inherit")
    return dress(node, linear(colour) if isinstance(colour, str) else colour, **look)


def quarter(sx, sy, n):
    """A quarter of the round block, its straight sides on the axes."""
    s = np.linspace(0, 1, n + 1)
    a, b = np.meshgrid(s * (.62 + .38 * s), s * (.62 + .38 * s), indexing="ij")       # finer near the pass
    x, y = R * a * np.sqrt(1 - b * b / 2) * sx, R * b * np.sqrt(1 - a * a / 2) * sy
    k = (np.arange(n)[:, None] * (n + 1) + np.arange(n)).ravel()
    t = np.stack([k, k + n + 1, k + n + 2, k, k + n + 2, k + 1], 1).reshape(-1, 3)
    return np.stack([x, y, height(x, y)], -1).reshape(-1, 3), t if sx * sy > 0 else t[:, ::-1]


def along_levels(p, t, value, gap):
    """Cuts every triangle where `value` passes a multiple of `gap`. The points, the triangles, the band of each, and the
    two ends of each cut with its level."""
    band = np.floor(value / gap + 1e-9).astype(int)
    b = band[t]
    whole = b.min(1) == b.max(1)
    top, r = b.max(1)[~whole], t[~whole]
    above = b[~whole] >= top[:, None]
    lone = above.sum(1) == 1                                     # the corner that is alone on its side comes first
    first = np.where(lone, above.argmax(1), (~above).argmax(1))
    r = np.take_along_axis(r, (first[:, None] + np.arange(3)) % 3, 1)

    def cross(i, j):
        s = np.clip((top * gap - value[i]) / (value[j] - value[i]), 0, 1)[:, None]
        return p[i] + (p[j] - p[i]) * s

    m1, m2 = cross(r[:, 0], r[:, 1]), cross(r[:, 0], r[:, 2])
    i1 = len(p) + np.arange(len(r))
    i2 = i1 + len(r)
    inside, outside = np.where(lone, top, top - 1), np.where(lone, top - 1, top)
    return (np.vstack([p, m1, m2]),
            np.vstack([t[whole], np.stack([r[:, 0], i1, i2], 1), np.stack([i1, r[:, 1], r[:, 2]], 1), np.stack([i1, r[:, 2], i2], 1)]),
            np.concatenate([b.min(1)[whole], inside, outside, outside]), (m1, m2, top))


def groups_of(code):
    order = np.argsort(code, kind="stable")
    return np.split(order, np.flatnonzero(np.diff(code[order])) + 1)


def ribbon(m1, m2, half, lift=.002):
    """The pieces of a level line as a flat strip on the land, as wide to either side as `half`."""
    p = np.stack([m1, m2], 1)
    n = normal(p[..., 0], p[..., 1])
    side = np.stack([n[..., 0] * n[..., 2], n[..., 1] * n[..., 2], -n[..., 0]**2 - n[..., 1]**2], -1)
    side /= np.maximum(np.linalg.norm(side, axis=-1), 1e-6)[..., None]
    a, b = p + lift * n - half * side, p + lift * n + half * side
    k = 4 * np.arange(len(p))
    return (np.stack([a[:, 0], b[:, 0], b[:, 1], a[:, 1]], 1).reshape(-1, 3),
            np.vstack([np.stack([k, k + 1, k + 2], 1), np.stack([k, k + 2, k + 3], 1)]))


def tube(p, radius, sides=10):
    """A round tube along points: its points ring by ring."""
    p = np.asarray(p, float)
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    u = np.cross(d, (0, 0, 1))
    if np.linalg.norm(u, axis=1).min() < 1e-3:
        u = np.cross(d, (1, 0, 0))
    u /= np.linalg.norm(u, axis=1)[:, None]
    a = np.arange(sides) * TAU / sides
    ring = np.cos(a)[None, :, None] * u[:, None] + np.sin(a)[None, :, None] * np.cross(u, d)[:, None]
    return (p[:, None] + radius * ring).reshape(-1, 3)


def rings(rows, sides):
    """The triangles that join the rings of a tube, row by row."""
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(sides), indexing="ij")
    a, b = i * sides + j, i * sides + (j + 1) % sides
    return np.stack([a, b, b + sides, a, b + sides, a + sides], -1).reshape(rows - 1, -1, 3)


# ---------------------------------------------------------------- time: tables of a value for every frame
T = np.arange(int(LENGTH * FPS) + 1) / FPS
NOW = X.time()


def ease(t, start, end):
    """0 before `start`, 1 after `end`, and between them a move that starts and stops softly."""
    s = np.clip((np.asarray(t, float) - start) / (end - start), 0, 1)
    return s**3 * (10 - 15 * s + 6 * s * s)


def between(t, start, end, fade=.6):
    return ease(t, start, start + fade) * (1 - ease(t, end - fade, end))


def play(values):
    """The value of a table at this moment; a tuple of them for a table of vectors."""
    values = np.asarray(values, float)
    table = X.SampledTable(0, LENGTH, values)
    return X.sampled(table, NOW) if values.ndim == 1 else tuple(X.sampled(table, NOW, k) for k in range(values.shape[1]))


# The shot, in seconds
OPEN_END = 5.0                                 # the land
LAND_ON, FAN_1, FAN_1_END = 7.0, 9.6, 17.2     # the plate comes down on the summit; the ways out of it
TRY = 14.7                                     # the marble comes down there, and takes one of them
SLIDE, REST = 17.6, 22.4                       # down the ridge to the pass
FAN_2, FAN_2_END = 23.8, 31.6                  # the ways out of the pass
CUT_1, CLOSE_1 = 32.4, 41.6                    # along the ridge
CUT_2, CLOSE_2 = 43.0, 50.0                    # across it
SPREAD = 50.6                                  # the level over the whole land

# ---------------------------------------------------------------- the land's nodes, by quarter
shown = []                                                       # what goes on the scene
quarters = {}
crossing = []                                                    # the pieces of the level line through the pass


def shade_of(n, sun, sky):
    """How much darker a place is than the lamps alone would leave it, in red, green and blue: a shadow has the sky's blue."""
    warm = np.clip(n @ SUN, 0, None)[:, None] * SUN_COLOUR * SUN_LUX
    cool = SKY_COLOUR * SKY_LUX + sum(np.clip(n @ way, 0, None)[:, None] * c * lux for way, c, lux in ((FILL, FILL_COLOUR, FILL_LUX), (RIM, RIM_COLOUR, RIM_LUX)))
    return (warm * sun[:, None] + cool * sky[:, None] * np.array((.88, .97, 1.2))**(1 - sun[:, None])) / (warm + cool)


def wave(level):
    """How brightly the line of a level shines: once as the land appears, from the valleys up, and again at the end."""
    z = level * GAP
    rise = -1.9 + 4.3 * np.clip(T / 4.4, 0, 1)**1.2
    late = -2.0 + 4.4 * ease(T, SPREAD + 3.0, SPREAD + 7.0)
    return (np.exp(-((z - rise) / .16)**2) * between(T, -.3, 5.0, .5)
            + .8 * np.exp(-((z - late) / .16)**2) * between(T, SPREAD + 2.8, LENGTH + 1, .5))


DAWN = ease(T, .2, 3.7)                                          # the sun comes up over the lines of the land
WAVES = {}
for turn_, (sx, sy) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
    name = f"{'E' if sx > 0 else 'W'}{'N' if sy > 0 else 'S'}"
    p, t = quarter(sx, sy, 320)
    p, t, band, (m1, m2, level) = along_levels(p, t, p[:, 2], GAP)
    n = normal(p[:, 0], p[:, 1])
    c, cn = p[t].mean(1), n[t].mean(1)
    dark = shade_of(cn, sample(SUNNY, c[:, 0], c[:, 1]), sample(OPEN, c[:, 0], c[:, 1]))
    blue = np.log2(dark[:, 2] / dark[:, 0])
    hue = np.clip(np.floor(blue / HUES + random.random(len(dark))), 0, 9).astype(int)
    shade = np.clip(np.floor((np.sqrt(dark @ EYE) - .2) / .8 * (SHADES - 1) + random.random(len(dark))), 0, SHADES - 1).astype(int)
    nodes = []
    for pick in groups_of(((band + 64) * 100 + shade) * 10 + hue):
        b, s, h = band[pick[0]], shade[pick[0]], hue[pick[0]]
        nodes.append(mesh(p, t[pick], tint((b + .5) * GAP) * dark[pick].mean(0), f"land.{name}.{b}.{s}.{h}", normals=n, rough=1.))
    for pick in groups_of(level):
        b = int(level[pick[0]])
        node = mesh(*ribbon(m1[pick], m2[pick], .0095 if b % 4 == 0 else .005), tint(b * GAP) * 1.35 + .015, f"level.{name}.{b}", flat=True)
        glow = WAVES.setdefault(b, play(wave(b)))
        plain, hot = [float(c) for c in node.base("base_color")], linear("#fff3d6").tolist()
        node.base_color = tuple(a + (z - a) * glow for a, z in zip(plain, hot))
        node.opacity = (.12 + .38 * play(DAWN)) * (1 - glow) + glow
        nodes.append(node)
        if b == 0:
            crossing.append((m1[pick], m2[pick]))
    a = np.linspace(0, TAU / 4, 241) + turn_ * TAU / 4
    rim = np.stack([R * np.cos(a), R * np.sin(a)], -1)
    quarters[name] = nodes, rim, height(rim[:, 0], rim[:, 1])


def layers(line, top, key, colour, bottom=BASE, normals=None):
    """An upright sheet from `bottom` to the land's edge `top` over a line on the ground, in the land's height bands."""
    out = []
    k = np.arange(len(line) - 1)
    for b in range(math.floor(bottom / GAP), math.floor(top.max() / GAP) + 1):
        low, high = max(b * GAP, bottom), (b + 1) * GAP
        z0, z1 = np.minimum(low, top), np.minimum(high, top)
        keep = (z1[:-1] > z0[:-1]) | (z1[1:] > z0[1:])
        if keep.any():
            p = np.vstack([np.column_stack([line, z0]), np.column_stack([line, z1])])
            t = np.vstack([np.stack([k, k + 1, k + 1 + len(line)], 1)[keep], np.stack([k, k + 1 + len(line), k + len(line)], 1)[keep]])
            out.append(mesh(p, t, colour((b + .5) * GAP, b), f"{key}.{b}", normals=normals, flat=normals is None))
    return out


def edge_colour(z, b):
    deep = np.clip((z - BASE) / 2.2, 0, 1)
    return (linear("#1b1a42") * (1 - deep) + linear("#585199") * deep) * (.55 + .45 * deep) * (1. if b % 4 else 1.5)


def face_colour(z, b):
    deep = np.clip((z - BASE) / 2.3, 0, 1)
    return (tint(z) * (.10 + .34 * deep) + linear("#141a3c") * .6) * (1. if b % 2 else 1.12)


SINK = BASE - 2.4                                                # far enough that no summit stays above the floor
front = SINK * (ease(T, CUT_1, CUT_1 + 2.6) - ease(T, CLOSE_1, CLOSE_1 + 2.4))
east = SINK * (ease(T, CUT_2, CUT_2 + 2.6) - ease(T, CLOSE_2, CLOSE_2 + 2.4))
FALLS = {"WN": 0 * T, "EN": east, "WS": front, "ES": np.minimum(front, east)}
for name, (nodes, rim, top) in quarters.items():
    out = np.column_stack([rim / R, 0 * top])
    g = Group(*nodes, *layers(rim, top, f"edge.{name}", edge_colour, normals=np.vstack([out, out])), key=f"quarter.{name}")
    if FALLS[name].any():
        g.translation = (0, 0, play(FALLS[name]))
    shown.append(g)
xs = np.linspace(-R, R, 1201)
for name, at, falls, cut in (("W", xs[:601], 0 * T, front), ("E", xs[600:], east, front), ("N", xs[600:], 0 * T, east), ("S", xs[:601], front, east)):
    line = np.column_stack([at, 0 * at] if name in "WE" else [0 * at, at])                      # half of a cut, which goes with its land
    face = Group(*layers(line, height(*line.T) - .002, f"face.{name}", face_colour), key=f"face.{name}")
    face.translation, face.visible = (0, 0, play(falls)), play((cut < -1e-4).astype(float))
    shown.append(face)


# ---------------------------------------------------------------- the floor
def floor():
    r = np.concatenate([np.linspace(0, R, 5), np.linspace(R * 1.002, 11, 210), np.geomspace(11.1, 60, 30)])
    a = np.arange(560) * TAU / 560
    x, y = np.outer(r, np.cos(a)), np.outer(r, np.sin(a))
    p = np.stack([x, y, np.full_like(x, BASE)], -1).reshape(-1, 3)
    t = rings(len(r), len(a)).reshape(-1, 3)
    near = np.clip(r - R, 0, None)[:, None]
    pool = np.exp(-(near / 5.2)**1.5) * (1 - .55 * np.exp(-near / .35))       # a pool of light round the block, dark where it stands
    light = pool * (.35 + .65 * sunlight(x, y, np.full_like(x, BASE + .002), np.linspace(.03, 9.5, 170), .1))
    light[r <= R] = 0
    steps = 60
    p, t, band, _ = along_levels(p, t, light.reshape(-1) * .999, 1 / steps)
    out, day = [], play(.10 + .90 * DAWN)
    for pick in groups_of(band):
        node = mesh(p, t[pick], NIGHT, f"floor.{band[pick[0]]}", flat=True)
        strong = (linear("#3a3a7c") - linear(NIGHT)) * ((band[pick[0]] + .5) / steps)**1.3
        node.base_color = tuple(a + b * day for a, b in zip(linear(NIGHT).tolist(), strong.tolist()))
        out.append(node)
    return out


shown += floor()

# ---------------------------------------------------------------- lines that are drawn on: cut across into slices that appear in turn
GLOW = ((.020, .15), (.032, .11), (.047, .08), (.066, .055), (.090, .035))     # half as wide as this, a strip of light as strong


def beside(p, half):
    """The points of a strip that lies on the land under a line, round at the line's far end."""
    d = np.gradient(p[:, :2], axis=0)
    d = np.stack([-d[:, 1], d[:, 0]], -1) / np.linalg.norm(d, axis=1)[:, None]
    left = np.linalg.norm(p[-1] - p, axis=1)
    wide = half * np.sqrt(np.clip(1 - np.clip(1 - left / half, 0, 1)**2, 1e-4, 1))
    across = np.linspace(-1, 1, 5)[None, :, None] * wide[:, None, None]
    q = (p[:, None, :2] + across * d[:, None]).reshape(-1, 2)
    return np.column_stack([q, height(q[:, 0], q[:, 1])]) + .006 * normal(q[:, 0], q[:, 1])


def ways(paths, slices, colour, key, drawn, there, radius=.012):
    """Tubes along `paths` (each the same number of points) and their light on the land, drawn from their first points on as
    `drawn` goes from 0 to 1."""
    out, rows = [], len(paths[0])
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(4), indexing="ij")
    a = i * 5 + j
    strip = np.stack([a, a + 1, a + 6, a, a + 6, a + 5], -1).reshape(rows - 1, -1, 3)
    for part, (half, opacity) in enumerate(((0, 1.), *GLOW)):
        sides, joined, cuts = (5, strip, slices // 3) if part else (10, rings(rows, 10), slices)
        per = (rows - 1) // cuts
        points = np.vstack([beside(p, half) if part else tube(p, radius, sides) for p in paths])
        for k in range(cuts):
            t = np.vstack([joined[k * per:(k + 1) * per].reshape(-1, 3) + i * rows * sides for i in range(len(paths))])
            node = mesh(points, t, colour, f"{key}.{part}.{k}", flat=True)
            on = np.clip(drawn * (cuts + 1) - k - 1, 0, 1) * there       # a slice comes once the head has passed it
            node.opacity = play(opacity * on)
            node.visible = play((on > 1e-3).astype(float))
            out.append(node)
    return out


def path(x0, y0, x1, y1, points, lift=.012):
    s = np.linspace(0, 1, points)
    x, y = x0 + (x1 - x0) * s, y0 + (y1 - y0) * s
    return np.stack([x, y, height(x, y)], -1) + lift * normal(x, y)


def ball(radius, sides=28):
    a = np.linspace(-math.pi / 2, math.pi / 2, sides // 2 + 1)
    b = np.arange(sides) * TAU / sides
    p = np.stack([np.outer(np.cos(a), np.cos(b)), np.outer(np.cos(a), np.sin(b)), np.outer(np.sin(a), np.ones(sides))], -1).reshape(-1, 3)
    t = rings(len(a), sides).reshape(-1, 3)
    q = p[t]
    return radius * p, t[np.linalg.norm(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), axis=1) > 1e-9], p


def fan(x0, start, end, reach, key, measured):
    """Twelve ways out of (x0, 0), coloured by where they lead; a bead at the head of each; and how far each ends from the level,
    until `measured`."""
    out, z0 = [], float(height(x0, 0))
    go, there = ease(T, start, start + 2.6), 1 - ease(T, end - .7, end)
    stand = ease(T, start + 2.3, start + 3.3) * (1 - ease(T, measured - .7, measured))
    ends = [(x0 + reach * math.cos(a), reach * math.sin(a)) for a in np.arange(12) * TAU / 12]
    for sign, colour in ((-1, DOWN), (1, UP)):
        mine = [i for i, (x, y) in enumerate(ends) if (height(x, y) - z0) * sign > 0]
        if not mine:
            continue
        out += ways([path(x0, 0, *ends[i], 97) for i in mine], 24, colour, f"{key}.{colour}", go, there)
        posts = []
        for i in mine:
            (x, y), far = ends[i], float(height(*ends[i])) - z0
            p, t, n = ball(.034, 20)
            bead = mesh(p, t, colour, f"{key}.bead.{i}", flat=True)
            bx, by = x0 + (x - x0) * go, y * go
            bead.translation = play(np.stack([bx, by, height(bx, by)], -1) + .024 * normal(bx, by))
            big = ease(T, start, start + .4) * there
            bead.scale = play(np.repeat(np.maximum(big, 1e-3)[:, None], 3, 1))
            bead.visible = play((big > 1e-3).astype(float))
            out.append(bead)
            posts.append(tube(np.column_stack([np.full(9, x), np.full(9, y), np.linspace(0, far, 9)]), .005, 8))
        t = np.vstack([rings(9, 8).reshape(-1, 3) + 72 * i for i in range(len(posts))])
        post = mesh(np.vstack(posts), t, colour, f"{key}.posts.{colour}", flat=True)
        post.translation, post.scale = (0, 0, z0), (1, 1, play(np.maximum(stand, 1e-3)))
        post.visible = play((stand > 1e-3).astype(float))
        out.append(post)
    return out


REACH = 1.0
shown += fan(float(WEST), FAN_1, FAN_1_END, REACH, "summit", TRY - .3) + fan(0., FAN_2, FAN_2_END, REACH, "pass", FAN_2_END - .5)

# The two ways through the pass, whole: from summit to summit, and from valley to valley
always = np.ones_like(T)
go = ease(T, CUT_1 - 1.0, CUT_1 + 1.6)
shown += ways([path(0, 0, WEST, 0, 217)], 36, UP, "ridge.W", go, 1 - .45 * between(T, CUT_2 + .6, CLOSE_2 + 2, 1.5), .015)
shown.append(Group(*ways([path(0, 0, EAST, 0, 217)], 36, UP, "ridge.E", go, always, .015), key="ridge.E"))
shown[-1].translation = (0, 0, play(east))
for x, falls in ((WEST, 0 * T), (EAST, east)):
    p, t, n = ball(.034, 20)
    bead = mesh(p, t, UP, f"ridge.bead.{x:.2f}", flat=True)
    bead.translation = play(np.stack([0 * T + x, 0 * T, height(x, 0) + .024 + falls], -1))
    big = ease(T, CUT_1 + 1.1, CUT_1 + 1.7)
    bead.scale, bead.visible = play(np.repeat(np.maximum(big, 1e-3)[:, None], 3, 1)), play((big > 1e-3).astype(float))
    shown.append(bead)
go = ease(T, CUT_2 - .4, CUT_2 + 2.2)
shown += ways([path(0, 0, 0, 3.97, 217)], 36, DOWN, "across.N", go, always, .015)
shown.append(Group(*ways([path(0, 0, 0, -3.97, 217)], 36, DOWN, "across.S", go, always, .015), key="across.S"))
shown[-1].translation = (0, 0, play(front))


def skirt(line, top, colour, key, there, toward, soft):
    """The light of a way on the cut under it, in strips that lie edge to edge, each fainter than the one above."""
    k, ends = np.arange(len(line) - 1), np.minimum(np.linalg.norm(line - line[0], axis=1), np.linalg.norm(line - line[-1], axis=1))
    out, steps, narrow = [], 32, 1 - soft * (1 - np.clip(ends / .9, 0, 1))**2
    deep = .95 * np.linspace(0, 1, steps + 1)**1.6
    for i in range(steps):
        z0, z1 = (np.maximum(top - d * narrow, BASE) for d in (deep[i + 1], deep[i]))
        p = np.vstack([np.column_stack([line, z0]), np.column_stack([line, z1])]) + .003 * np.array(toward)
        t = np.vstack([np.stack([k, k + 1, k + 1 + len(line)], 1), np.stack([k, k + 1 + len(line), k + len(line)], 1)])
        node = mesh(p, t, colour, f"{key}.{i}", flat=True)
        node.opacity, node.visible = play(.42 * (1 - (i + .5) / steps)**2.2 * there), play((there > 1e-3).astype(float))
        out.append(node)
    return out


xs = np.linspace(WEST, EAST, 401)
shown += skirt(np.column_stack([xs, 0 * xs]), height(xs, 0 * xs), UP, "skirt.ridge", between(T, CUT_1 + .8, CUT_2, 1.2), (0, -1, 0), 1)
xs = np.linspace(-3.99, 3.99, 601)
shown += skirt(np.column_stack([0 * xs, xs]), height(0 * xs, xs), DOWN, "skirt.across", between(T, CUT_2 + 1, CLOSE_2 + 2, 1.2), (1, 0, 0), 0)

# ---------------------------------------------------------------- the plate: level where the land is
at = WEST * (1 - ease(T, SLIDE, REST))
slope = sample(SX, at, 0 * at)
lean = np.arctan(slope)
drop = 1.5 * (1 - ease(T, LAND_ON - 1.6, LAND_ON))**1.5
size = .34 * ease(T, LAND_ON - 1.7, LAND_ON - .6)
size += (REACH - .34) * ease(T, FAN_1 - 1.2, FAN_1) - (REACH - .18) * ease(T, TRY - .9, TRY) + .16 * ease(T, FAN_1_END - .2, FAN_1_END + .6)
size += (REACH - .34) * ease(T, FAN_2 - 1.1, FAN_2 + .1) - (REACH - .22) * ease(T, CUT_2 + 2.5, CUT_2 + 3.6)
size += (4.6 - .22) * ease(T, SPREAD, SPREAD + 4.2)
radius = Tracker(key="plate.radius")
radius.value = (play(np.maximum(size, .001)), 0.)
wide = radius.read("value", 0)
glass = Surface(lambda u, v: (wide * u * X.cos(TAU * v), wide * u * X.sin(TAU * v), 0 * u), samples=(2, 129), double_sided=True, key="plate.glass", domain="display")
dress(glass, linear("#a9c0ff"))
spread = ease(T, SPREAD, SPREAD + 4.2)
gone = ease(T, SPREAD + 4.4, SPREAD + 6.4)
glass.opacity = play((.30 + .06 * spread) * (1 - gone))
flatness = np.exp(-(slope / .16)**2)
rim_colour = linear("#98a4e0") + (linear(LEVEL) - linear("#98a4e0")) * flatness[:, None]
plate = [glass]
for part, (w, opacity) in enumerate(((1, 1.), *((1.6 * 1.21**i, .085 * (1 - i / 10)**1.3) for i in range(10)))):
    q = .009 * w
    hoop = Surface(lambda u, v, q=q: ((wide + q * X.cos(TAU * v)) * X.cos(TAU * u), (wide + q * X.cos(TAU * v)) * X.sin(TAU * u), q * X.sin(TAU * v)),
                   samples=(161, 9), double_sided=True, key=f"plate.rim.{part}", domain="display")
    hoop.base_color = play(rim_colour)
    hoop.opacity = play(opacity * (flatness if part else 1) * (1 - gone))
    plate.append(hoop)
pin_up = .42 * (ease(T, LAND_ON - 1.4, LAND_ON - .4) - ease(T, FAN_1 - .8, FAN_1) + ease(T, FAN_1_END, FAN_1_END + .7) - ease(T, FAN_2 - .8, FAN_2))
pin = mesh(tube(np.column_stack([np.zeros(9), np.zeros(9), np.linspace(0, 1, 9)]), .011, 10), rings(9, 10).reshape(-1, 3), "#ffffff", "plate.pin", flat=True)
pin.scale, pin.base_color = (1, 1, play(np.maximum(pin_up, 1e-3))), play(rim_colour)
pin.visible = play((pin_up > 2e-3).astype(float))
plate.append(pin)
board = Group(*plate, key="plate")
board.translation = play(np.stack([at - np.sin(lean) * .02, 0 * at, height(at, 0 * at) + .02 * np.cos(lean) + drop], -1))
board.rotation = play(np.stack([0 * lean, -np.sin(lean / 2), 0 * lean, np.cos(lean / 2)], -1))
board.visible = play(((size > .002) & (gone < .999)).astype(float))
shown += [board, radius]

p, t, n = ball(.03, 20)
point = mesh(p, t, LEVEL, "point", flat=True)                    # the place where it touches
point.base_color = play(rim_colour)
point.translation = play(np.stack([at, 0 * at, height(at, 0 * at) + .024 + drop], -1))
point.scale = play(np.repeat(np.maximum(ease(T, LAND_ON - 1.6, LAND_ON - .8), .001)[:, None], 3, 1))
point.visible = play((T > LAND_ON - 1.6).astype(float))
shown.append(point)

# where the plate and the land meet: the level line through the pass, lit out to the plate's edge
m1, m2 = (np.vstack([c[i] for c in crossing]) for i in (0, 1))
far = np.hypot(*((m1 + m2) / 2)[:, :2].T)
SLICE = .1
for part, (w, opacity) in enumerate(((1, 1.), (2, .15), (3.2, .11), (4.7, .08), (6.6, .055), (9, .035))):
    for pick in groups_of(np.floor(far / SLICE).astype(int)):
        k = math.floor(far[pick[0]] / SLICE)
        node = mesh(*ribbon(m1[pick], m2[pick], .009 * w, .003 + .0007 * (6 - part)), LEVEL, f"crossing.{part}.{k}", flat=True)
        lit = np.clip((size - k * SLICE) / SLICE, 0, 1) * ease(T, REST, REST + .5)
        node.opacity = play(opacity * lit)
        node.visible = play((lit > 1e-3).astype(float))
        shown.append(node)

# ---------------------------------------------------------------- the marble: into the pass along the ridge, and out of it across
BALL = .125


def roll(profile, start, frames, drag, pull=9.5, sub=20):
    """Where a ball on z = profile(s) is, for every frame, from `start` (a place and a speed)."""
    s, v = start
    out, dt, e = [s], 1 / FPS / sub, 1e-3
    for _ in range(frames * sub):
        a, b, c = profile(s - e), profile(s), profile(s + e)
        first, second = (c - a) / (2 * e), (c - 2 * b + a) / e**2
        v += dt * (-(pull + second * v * v) * first / (1 + first * first) - drag * v)
        s += dt * v
        out.append(s)
    return np.array(out[::sub])


def fitted(x, z, degree):
    """A smooth curve through a profile, for the ball to roll on."""
    f = np.polynomial.Polynomial.fit(x, z, degree).convert()
    c = f.coef[::-1].tolist()

    def at_(s):
        total = 0.
        for k in c:
            total = total * s + k
        return total
    return at_


u, v = np.linspace(-1.7, 1.7, 400), np.linspace(-R, R, 800)
in_ = roll(fitted(u, height(u, 0 * u), 12), (-1.22, 0.), int(6.4 * FPS), .75)
out_ = roll(fitted(v, height(0 * v, v), 14), (0., .012), int(4 * FPS), .15)
RELEASE, NUDGE = CUT_1 + 2.7, CUT_2 + 3.2
seconds = lambda t0: np.clip(((T - t0) * FPS).round().astype(int), 0, None)  # noqa: E731


def carried(x, y, lands):
    """The middle of a marble over (x, y) of the land, dropped onto it at `lands`. Over the block's edge it falls, and bounces
    off over the floor."""
    centre = np.stack([x, y, height(x, y)], -1) + (BALL + .012) * normal(x, y)
    centre[:, 2] += 4.9 * np.clip(lands - T, 0, .5)**2
    over = np.flatnonzero(np.hypot(x, y) > R - .03)
    if len(over):
        speed = (centre[over[0] - 1] - centre[over[0] - 3]) * FPS / 2
        for i in range(over[0], len(T)):
            speed = speed * (1 - .25 / FPS) - np.array((0, 0, 9.8 / FPS))
            centre[i] = centre[i - 1] + speed / FPS
            if centre[i, 2] < BASE + BALL:
                centre[i, 2], speed[2] = BASE + BALL, -.45 * speed[2]
    return centre


mx = in_[np.minimum(seconds(RELEASE), len(in_) - 1)] * (1 - ease(T, RELEASE + 5.4, RELEASE + 6.4))
my = out_[np.minimum(seconds(NUDGE), len(out_) - 1)]
v = np.linspace(-3.4, 3.4, 700)
off = roll(fitted(v, height(0 * v + WEST, v), 16), (0., -.03), int(3 * FPS), .15)       # from the summit, towards the camera
sy = off[np.minimum(seconds(TRY + .3), len(off) - 1)]
arc_x = np.concatenate([[0], np.cumsum(np.diff(mx) * np.sqrt(1 + sample(SX, mx, 0 * mx)[1:]**2))])
arc_y = np.concatenate([[0], np.cumsum(np.diff(my) * np.sqrt(1 + sample(SY, 0 * my, my)[1:]**2))])
arc_s = np.concatenate([[0], np.cumsum(np.diff(sy) * np.sqrt(1 + sample(SY, 0 * sy + WEST, sy)[1:]**2))])
half_x, half_y, half_s = arc_x / BALL / 2, -arc_y / BALL / 2, -arc_s / BALL / 2


def turns(a, b):
    ax, ay, az, aw = a.T
    bx, by, bz, bw = b.T
    return np.stack([aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
                     aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz], -1)


p, t, n = ball(BALL, 48)
stripe = np.abs(p[t].mean(1)[:, 2]) < .26 * BALL                 # round its waist
lean_ = np.column_stack([unit(np.cross((.3, 1, 0), (.9, .3, .5))), np.cross(unit((.9, .3, .5)), unit(np.cross((.3, 1, 0), (.9, .3, .5)))), unit((.9, .3, .5))])
p, n = p @ lean_.T, n @ lean_.T


def marble(key, centre, turned, lands, gone):
    m = Group(mesh(p, t[~stripe], "#fff4e0", f"{key}.white", normals=n, rough=.3), mesh(p, t[stripe], "#e0304a", f"{key}.stripe", normals=n, rough=.3), key=key)
    for half, own in zip(m.children, (.42, .30)):
        half.emission = tuple(own * c for c in half.base("base_color"))  # it is in the land's shade, and must be seen
    grow = ease(T, lands - .5, lands - .2)
    m.translation, m.rotation, m.scale = play(centre), play(turned), play(np.repeat(np.maximum(grow, .001)[:, None], 3, 1))
    m.visible = play(((grow > .002) & (T < gone)).astype(float))
    return m


along_x, along_y, along_s = (np.stack([np.sin(h) * i, np.sin(h) * j, 0 * T, np.cos(h)], -1) for h, i, j in ((half_x, 0, 1), (half_y, 1, 0), (half_s, 1, 0)))
shown.append(marble("marble.summit", carried(0 * T + WEST, sy, TRY), along_s, TRY, SLIDE + .4))
shown.append(marble("marble", carried(mx, my, RELEASE), turns(along_y, along_x), RELEASE, CLOSE_2 + 1))

# ---------------------------------------------------------------- the camera
HIGH = float(height(WEST, 0))
STAND = [  # seconds, what it looks at, degrees round it and above it, how far
    (0.0, (0, 0, -.30), -152, 27, 16.6), (OPEN_END, (-.3, 0, -.15), -141, 25, 14.6), (FAN_1 - .8, (WEST, 0, HIGH - .22), -134, 21, 7.0),
    (FAN_1_END, (WEST + .05, 0, HIGH - .28), -116, 23, 6.7), ((SLIDE + REST) / 2, (-.9, 0, .55), -112, 22, 6.7), (REST + .8, (0, 0, .08), -111, 26, 7.0),
    (FAN_2_END - .6, (0, 0, .02), -96, 27, 6.8), (CUT_1 + 2.6, (.05, 0, -.12), -90, 9, 11.2), (CLOSE_1, (.04, 0, .05), -88, 9, 9.7),
    (CUT_2 + 2.6, (0, 0, -.25), -2, 14, 11.2), (CLOSE_2, (0, 0, -.12), 3, 13, 9.9), (SPREAD + 4.4, (0, .05, -.4), 66, 41, 16.4), (LENGTH, (0, .50, -.5), 90, 57, 15.9)]


def camera_path():
    k = np.array([s[0] for s in STAND])
    v = np.array([(*s[1], s[2], s[3], math.log(s[4])) for s in STAND], float)
    d = np.diff(v, axis=0) / np.diff(k)[:, None]
    m = np.zeros_like(v)                                         # the speed at each stand: none where it turns back
    m[1:-1] = np.where(d[1:] * d[:-1] > 0, 2 * d[1:] * d[:-1] / np.where(d[1:] + d[:-1] == 0, 1, d[1:] + d[:-1]), 0)
    m[0], m[-1] = d[0], d[-1] * .2
    t = np.concatenate([np.full(90, 0.), T, np.full(90, LENGTH)])
    i = np.clip(np.searchsorted(k, t, side="right") - 1, 0, len(k) - 2)
    w = (k[i + 1] - k[i])[:, None]
    s = ((t - k[i]) / w[:, 0])[:, None]
    p = (2 * s**3 - 3 * s**2 + 1) * v[i] + (s**3 - 2 * s**2 + s) * w * m[i] + (3 * s**2 - 2 * s**3) * v[i + 1] + (s**3 - s**2) * w * m[i + 1]
    soft = np.exp(-(np.arange(-60, 61) / 26)**2)
    return np.stack([np.convolve(p[:, c], soft / soft.sum(), "same") for c in range(6)], -1)[90:-90]


way = camera_path()
az, el, dist = np.radians(way[:, 3]), np.radians(way[:, 4]), np.exp(way[:, 5])
back = np.stack([np.cos(el) * np.cos(az), np.cos(el) * np.sin(az), np.sin(el)], -1)
turn = np.array([shine(b) for b in back])
turn[1:] *= np.cumprod(np.where((turn[1:] * turn[:-1]).sum(1) < 0, -1., 1.))[:, None]   # the nearer of the two signs
camera = Camera(key="camera")
camera.vertical_fov = math.radians(29)
camera.near, camera.far = 1., 120.
camera.translation, camera.rotation = play(way[:, :3] + dist[:, None] * back), play(turn)

lamps = []
for key, direction, colour, lux in (("sun", SUN, SUN_COLOUR, SUN_LUX), ("fill", FILL, FILL_COLOUR, FILL_LUX), ("rim", RIM, RIM_COLOUR, RIM_LUX)):
    lamp = Light(kind="directional", key=key)
    lamp.rotation, lamp.color, lamp.illuminance = shine(direction), tuple(colour.tolist()), lux * play(.03 + .97 * DAWN)
    lamps.append(lamp)
sky = Light(kind="environment", key="sky")
sky.color, sky.illuminance = tuple(SKY_COLOUR.tolist()), SKY_LUX * play(.10 + .90 * DAWN)

scene = Scene(fps=FPS, background=NIGHT)
scene.add(*(Mobject(node) for node in (*shown, camera, *lamps, sky)))
scene.timeline = Wait(LENGTH, key="length")

if __name__ == "__main__":
    palladion.run(scene)
