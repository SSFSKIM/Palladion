"""A reading room, from dusk to dawn.

A book is opened under the first lamp; the room fills, one lamp for each reader, while the moon
crosses the great window and the clock runs; then the readers leave, and the last book is closed
in the first light. Whoever reads is there while the lamp burns, and dissolves as in a film of one
picture a minute; the first place is ours.

The library has two kinds of lamp, a sun and an even sky, neither with shadows. The light of this
room is therefore worked out here, once, before the first frame: how much each point of the room
gets from the lamps on the tables, from what the tables throw back and from the sky in the window,
with what stands in between. A point carries its share as the direction of its normal. Three suns
stand along +x, +y and -x, and a normal (w, c, .) takes w from the first and c from the second:

    +x  the room by all its lamps, as bright as the number that burn
    +y  the room by the window, in the colour of the sky at that hour
    -x  what one lamp does close by, the same all night

What a single lamp adds, lies over the surfaces as a film that covers a hundredth and shines a
hundred times: it adds light and takes none away, so every lamp goes on and off by itself.
"""

import functools
import hashlib
import inspect
import math
import os
import tempfile
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Camera, Light, Surface

LENGTH = 56.0
t = X.time()
rng = np.random.default_rng(4)

# ================================================================ the room, in metres
HALF, FRONT, END = 6.6, -8.0, 20.0  # the shelves stand at x = +-HALF and y = END
GALLERY, SPRING = 3.3, 6.3  # the floor of the gallery, and where the vault begins
BAY = 3.5
SILL, WINDOW = 6.95, 5.2  # the half-round window: its centre's height, and its radius
TOP = 0.76  # a table's
TABLES = {0.0: (0.75, 2.0, 17.6), -3.3: (0.65, 1.0, 17.6), 3.3: (0.65, 1.0, 17.6)}  # x: half the width, from y, to y
BULB = 0.36  # over the table
STEP = 1.75
LAMPS = [(x, 2.86 + STEP * i) for x in TABLES for i in range(9)]
HERO = 0

# ================================================================ time
ON, OFF = 2.0, 49.9  # the first lamp, which is the last


def smooth(a, b, x):
    u = np.clip((x - a) / (b - a), 0, 1)
    return u * u * (3 - 2 * u)


def table_of(f, *keys):
    """A value over the scene's time, or several, from its keys (time, value...): eased between them."""
    k = np.array(keys, float)
    s = np.linspace(0, LENGTH, int(LENGTH * 10) + 1)
    i = np.clip(np.searchsorted(k[:, 0], s, "right") - 1, 0, len(k) - 2)
    u = smooth(0, 1, (s - k[i, 0]) / (k[i + 1, 0] - k[i, 0]))[:, None]
    tab = X.SampledTable(0, LENGTH, k[i, 1:] * (1 - u) + k[i + 1, 1:] * u)
    return tuple(X.sampled(tab, f, j) for j in range(tab.dims))


order_on = sorted(range(1, len(LAMPS)), key=lambda i: LAMPS[i][1] + rng.uniform(-3.2, 3.2))
order_off = sorted(range(1, len(LAMPS)), key=lambda i: -LAMPS[i][1] + rng.uniform(-3.5, 3.5))
burns = {HERO: [(ON, OFF)]}  # when each lamp burns
for n, i in enumerate(order_on):
    burns[i] = [8.2 + 12.4 * (n / 25) ** 0.8]
for n, i in enumerate(order_off):
    burns[i].append(31.0 + 13.0 * (n / 25) ** 0.9)
for i in range(1, len(LAMPS)):
    on, off = burns[i]
    burns[i] = [(on, off)]
    if on < 17 and off > 34 and rng.random() < 0.55:  # one reader leaves in the night, and another comes
        gap = rng.uniform(20.5, 27.5)
        burns[i] = [(on, gap), (gap + rng.uniform(1.6, 3.6), off)]


def between(a, b, rise, fall):
    """0, then 1 from time a to time b, going up in `rise` seconds and down in `fall`."""
    return X.minimum(X.maximum((t - a) / rise, 0), 1) - X.minimum(X.maximum((t - b) / fall, 0), 1)


def burning(i):
    return sum(between(on, off, 0.14, 0.22) for on, off in burns[i])


def eased(x):
    return x * x * (3 - 2 * x)


def pulled_out(i, wait):
    """How far the chairs at a lamp stand from the table: out a moment before it is lit, and in again after."""
    return sum(eased(between(on - 0.9 - wait, off + 0.5 + wait, 0.9, 1.0)) for on, off in burns[i])


# ================================================================ shapes: (points, triangles, normals, shade)
def sheet(o, u, v, cell=0.5, shade=1.0):
    """A flat piece from corner `o` along `u` and `v`, facing u x v, cut finely enough to carry its light."""
    o, u, v = (np.asarray(a, float) for a in (o, u, v))
    lu, lv = np.linalg.norm(u), np.linalg.norm(v)
    cu, cv = cell if isinstance(cell, tuple) else (cell, cell)
    m, n = max(1, math.ceil(lu / cu)), max(1, math.ceil(lv / cv))
    a, b = np.meshgrid(np.linspace(0, 1, m + 1), np.linspace(0, 1, n + 1), indexing="ij")
    p = o + a.reshape(-1, 1) * u + b.reshape(-1, 1) * v
    k = np.cross(u, v)
    return p, lattice(m + 1, n + 1), np.tile(k / np.linalg.norm(k), (len(p), 1)), np.full(len(p), float(shade))


def lattice(m, n):
    i, j = np.meshgrid(np.arange(m - 1), np.arange(n - 1), indexing="ij")
    a, b = i * n + j, (i + 1) * n + j
    return np.stack([a, b, b + 1, a, b + 1, a + 1], -1).reshape(-1, 3)


def join(shapes):
    p, tri, n, s = zip(*shapes)
    first = np.cumsum([0] + [len(q) for q in p])
    return np.vstack(p), np.vstack([a + f for a, f in zip(tri, first)]), np.vstack(n), np.concatenate(s)


def box(lo, hi, cell=0.5, sides="xXyYzZ", shade=1.0):
    (a, b, c), (d, e, f) = lo, hi
    dx, dy, dz = (d - a, 0, 0), (0, e - b, 0), (0, 0, f - c)
    face = {
        "x": ((a, b, c), dz, dy),
        "X": ((d, b, c), dy, dz),
        "y": ((a, b, c), dx, dz),
        "Y": ((a, e, c), dz, dx),
        "z": ((a, b, c), dy, dx),
        "Z": ((a, b, f), dx, dy),
    }
    return join([sheet(*face[s], cell, shade) for s in sides])


def grid(f, us, vs, shade=1.0):
    """The curved sheet f(u, v) over two lists of values; its normals from the sheet itself."""
    u, v = np.meshgrid(us, vs, indexing="ij")
    p = np.stack(np.broadcast_arrays(*f(u, v)), -1)
    n = np.cross(np.gradient(p, axis=0), np.gradient(p, axis=1))
    length = np.linalg.norm(n, axis=-1, keepdims=True)
    n = n / np.where(length > 0, length, 1)
    return p.reshape(-1, 3), lattice(len(us), len(vs)), n.reshape(-1, 3), np.full(p.size // 3, float(shade))


def lathe(profile, sides=20):
    """(radius, height) from the bottom up, turned round z."""
    r, z = np.array(profile, float).T
    k = np.arange(len(r))
    a = np.linspace(0, 2 * math.pi, sides + 1)
    return grid(lambda q, i: (np.interp(i, k, r) * np.cos(q), np.interp(i, k, r) * np.sin(q), np.interp(i, k, z)), a, k)


def moved(shape, at=(0, 0, 0), turn=0.0):
    p, tri, n, s = shape
    c, d = math.cos(turn), math.sin(turn)
    m = np.array([[c, d, 0], [-d, c, 0], [0, 0, 1]])
    return p @ m + np.asarray(at, float), tri, n @ m, s


def back(shape):
    """The other side of a sheet."""
    p, tri, n, s = shape
    return p, tri[:, ::-1], -n, s


def toward(shape, at):
    """The sheet turned to face the point `at`, or a direction if it is given as a function of the points."""
    p, _, n, _ = shape
    return shape if np.einsum("ij,ij->", n, (at(p) if callable(at) else np.asarray(at, float) - p)) >= 0 else back(shape)


def viewer(p):
    return np.tile((0.0, -1.0, 0.0), (len(p), 1))


# ================================================================ how light travels
blocks = []  # boxes that stand in the way, each (low corner, high corner)
near_blocks = []  # and those that only darken what is close to them


def blocked(p, q, boxes):
    """Whether a box stands between each of the points `p` and each of the points `q`."""
    out = np.zeros((len(p), len(q)), bool)
    d = q[None] - p[:, None]
    d = np.where(np.abs(d) < 1e-9, 1e-9, d)
    for lo, hi in boxes:
        a, b = (lo - p[:, None]) / d, (hi - p[:, None]) / d
        enter, leave = np.minimum(a, b).max(-1), np.maximum(a, b).min(-1)
        out |= (enter < leave) & (leave > 0.0) & (enter < 1.0)
    return out


def in_pieces(f, *arrays, size=6000):
    n = len(arrays[0])
    with ThreadPoolExecutor() as pool:
        parts = list(pool.map(lambda i: f(*(a[i : i + size] for a in arrays)), range(0, n, size)))
    return [np.concatenate(x) for x in zip(*parts)]


BULBS = np.array([(x, y, TOP + BULB) for x, y in LAMPS])
THROWN = np.array([(x + s * 0.32, y, TOP + 0.03) for x, y in LAMPS for s in (-1, 1)])  # the bright patches of the tables
_r = np.sqrt((np.arange(48) + 0.5) / 48) * WINDOW
_a = (np.arange(48) * 0.618034 % 1) * math.pi
PANES = np.column_stack([_r * np.cos(_a), np.full(48, END - 0.05), SILL + _r * np.sin(_a)])
_k = np.arange(40) + 0.5
_up, _turn = np.sqrt(1 - _k / 40), _k * 2.399963
ROUND = np.column_stack([np.sqrt(_k / 40) * np.cos(_turn), np.sqrt(_k / 40) * np.sin(_turn), _up])  # evenly about +z, by the cosine


def from_points(p, n, q, boxes, pattern):
    d = q[None] - p[:, None]
    r2 = np.maximum((d * d).sum(-1), 1e-4)
    d /= np.sqrt(r2)[..., None]
    e = np.maximum((d * n[:, None]).sum(-1), 0) * pattern(-d) / r2
    return np.where(blocked(p, q, boxes), 0, e).sum(1) if boxes else e.sum(1)


def shade_cut(d, wide=(0.17, 0.45)):
    """What a lamp gives in the direction `d`: all of it downwards, none past the rim of its shade."""
    return smooth(*wide, -d[..., 2])


def openness(p, n, reach=1.1):
    """How open a point is to the room: what is close to it takes its share of the even light."""
    up = np.where(np.abs(n[:, 2:3]) < 0.95, (0.0, 0, 1), (1.0, 0, 0))
    a = np.cross(up, n)
    a /= np.maximum(np.linalg.norm(a, axis=1, keepdims=True), 1e-9)
    b = np.cross(n, a)
    d = ROUND[None, :, :1] * a[:, None] + ROUND[None, :, 1:2] * b[:, None] + ROUND[None, :, 2:] * n[:, None]
    d = np.where(np.abs(d) < 1e-9, 1e-9, d)
    far = np.full(d.shape[:2], reach)
    for lo, hi in near_blocks:
        close = ((p > lo - reach) & (p < hi + reach)).all(1)
        if close.any():
            q, e = p[close, None], d[close]
            u, v = (lo - q) / e, (hi - q) / e
            enter, leave = np.minimum(u, v).max(-1), np.maximum(u, v).min(-1)
            hit = (enter < leave) & (leave > 0)
            far[close] = np.minimum(far[close], np.where(hit, np.maximum(enter, 0), reach))
    return (far / reach).mean(1)


def kept(f):
    """The light of the same points among the same things is worked out once, and kept from one run to the next."""
    rules = "".join(inspect.getsource(g) for g in (f, blocked, from_points, shade_cut, openness)).encode()

    @functools.wraps(f)
    def again(p, n, *more):
        among = [np.asarray(a, float).tobytes() for a in (p, n, blocks, near_blocks, BULBS, THROWN, PANES, *more)]
        file = Path(tempfile.gettempdir()) / "reading_room_light" / (hashlib.sha256(b"|".join((rules, *among))).hexdigest() + ".npy")
        if not file.exists():
            file.parent.mkdir(exist_ok=True)
            part = file.with_suffix(f".{os.getpid()}.npy")
            np.save(part, np.array(f(p, n, *more)))
            os.replace(part, file)
        return tuple(np.load(file))

    return again


@kept
def bake(p, n, direct=True):
    """The light of all the lamps, and of the window, at each point; without what comes straight from a lamp, where a film brings that."""

    def piece(p, n):
        q = p + 2e-3 * n
        open_ = 0.25 + 0.75 * openness(q, n)
        warm = 0.62 * from_points(q, n, THROWN, blocks, lambda d: np.maximum(d[..., 2], 0)) + open_ * (0.075 - 0.02 * n[:, 2])
        if direct:
            warm = warm + 0.55 * from_points(q, n, BULBS, blocks, shade_cut)
        sky = 5.0 / 48 * math.pi * WINDOW**2 / 2 / math.pi * from_points(q, n, PANES, blocks, lambda d: np.maximum(-d[..., 1], 0))
        return warm, sky + open_ * 0.045

    return in_pieces(piece, p, n)


# ================================================================ from light to surfaces
WARM = np.array([1.0, 0.70, 0.40])  # the colour of the lamps
FILM = 0.01  # how much of what lies under it a film of light covers
DIM = 60.0  # the suns are this much fainter and the colours stronger, so that no gloss shows, which would follow the false normals


def lin(colour):
    c = np.array([int(colour[i : i + 2], 16) for i in (1, 3, 5)]) / 255
    return np.where(c > 0.04045, ((c + 0.055) / 1.055) ** 2.4, c / 12.92)


def surface(key, p, tri, x, y, colour, opacity=None):
    """A Surface whose light at each point is (x, y): x > 0 of the room's lamps, x < 0 of the one close by, y of the window."""
    long = np.sqrt(np.maximum(x * x + y * y, 1e-18))
    k = np.minimum(1, 0.999 / long)
    x, y = x * k, y * k
    n = np.column_stack([x, y, np.sqrt(np.maximum(0, 1 - x * x - y * y))])
    face = np.cross(p[tri[:, 1]] - p[tri[:, 0]], p[tri[:, 2]] - p[tri[:, 0]])
    if np.einsum("ij,ij->", face, n[tri].sum(1)) < 0:
        n[:, 2] *= -1
    lacks = -np.einsum("ij,ij->", face, n[tri].sum(1))
    if lacks > 0:  # the library takes normals only if most of them agree with their triangles: one far behind the camera, for the rest
        s, m = math.sqrt(lacks * 1.1 / 3), len(p)
        p = np.vstack([p, [(0, -90, 0), (s, -90, 0), (0, -90 + s, 0)] if s < 60 else [(0, -90 - s, 0), (s, -90 - s, 0), (0, -90, 0)]])
        tri, n = np.vstack([tri, [(m, m + 1, m + 2)]]), np.vstack([n, [(0, 0, 1)] * 3])
    out = Surface(positions=p, indices=tri, normals=n, key=key)
    out.base_color, out.roughness = tuple(DIM * c for c in colour), 1.0
    if opacity is not None:
        out.opacity = opacity
    return out


nodes = []
still = defaultdict(list)  # what does not move, by its colour
COLOURS = {}  # as linear reflectance


def put(colour, *shapes, mirror=True):
    still[colour, mirror] += shapes


def film(key, shape, light, colour, level, visible=None, at=None, cover=FILM):
    """Light that is added to what lies under it: `light` (0 to 1) at each point, times colour, times a level that may change."""
    p, tri, n, _ = shape
    top = float(np.max(light))
    if top < 1e-6:
        return None
    s = surface(key, p, tri, -light / top * 0.999, np.zeros(len(p)), (0, 0, 0), cover)
    s.base_color = tuple(DIM * c * top / k / cover * level for c, k in zip(colour, NEAR))
    if visible is not None:
        s.visible = visible
    if at is not None:
        s.translation = tuple(at)
    nodes.append(s)
    return s


NEAR = WARM  # the colour of the sun at -x


# ================================================================ the shelves
BOOKS = {
    name: lin(c)
    for name, c in dict(
        oxblood="#7d2b2a",
        rust="#a8532c",
        ochre="#b98a3e",
        olive="#59633a",
        forest="#2f5a4a",
        petrol="#28566b",
        navy="#2c3a66",
        plum="#5a3450",
        cream="#cdbb95",
        umber="#5b3d2a",
    ).items()
}
SHARE = np.array([0.14, 0.10, 0.08, 0.10, 0.12, 0.11, 0.12, 0.07, 0.06, 0.10])
WOOD, WOOD_DARK, STONE, BRASS = lin("#7c5a44"), lin("#3a2a20"), lin("#b9a98f"), lin("#c79a4b")


def on_wall(which):
    """From (along the wall, out of it, height) to the room."""
    if which == "end":
        return lambda q: np.stack([q[..., 0], END - q[..., 1], q[..., 2]], -1), 1
    s = 1 if which == "right" else -1
    return lambda q: np.stack([s * (HALF - q[..., 1]), q[..., 0], q[..., 2]], -1), -s


def wall_box(which, lo, hi, cell=0.6, sides="xXYzZ", shade=1.0):
    f, hand = on_wall(which)
    p, tri, n, s = box(lo, hi, cell, sides, shade)
    zero = f(np.zeros((1, 3)))
    return f(p), tri[:, ::-1] if hand > 0 else tri, f(n) - zero, s


def shelf(which, a, b, low, high, rows):
    """A case of books from a to b along a wall."""
    pitch = (high - low) / rows
    f, hand = on_wall(which)
    zero = f(np.zeros((1, 3)))
    for r in range(rows + 1):
        z = low + r * pitch
        put("wood", wall_box(which, (a, -0.06, z - 0.016), (b, 0.05, z + 0.016), (0.6, 0.6), "YzZ"))
    for r in range(rows):
        z, x = low + r * pitch + 0.016, a + 0.02
        found = defaultdict(list)
        while x < b - 0.06:
            run, name = int(rng.choice((1, 1, 2, 3, 5, 8, 12))), rng.choice(list(BOOKS), p=SHARE)
            wide, tall, tone = rng.uniform(0.026, 0.058), rng.uniform(0.60, 0.90) * pitch, rng.uniform(0.65, 1.15)
            if rng.random() < 0.05:
                x += rng.uniform(0.05, 0.22)
            for _ in range(run):
                w, h, d = wide * rng.uniform(0.92, 1.08), tall * (1 if run > 3 else rng.uniform(0.9, 1.08)), rng.uniform(-0.03, 0.0)
                if x + w > b - 0.02:
                    break
                found[name].append((x, w - 0.003, h, d, tone * rng.uniform(0.9, 1.1)))
                x += w
        for name, rows_ in found.items():
            x0, w, h, d, tone = np.array(rows_).T
            m = len(x0)
            z0 = np.full(m, z)
            q = np.stack(
                [
                    np.stack(c, -1)
                    for c in (
                        (x0, d, z0),
                        (x0 + w, d, z0),
                        (x0 + w, d, z0 + h),
                        (x0, d, z0 + h),
                        (x0, d, z0 + h),
                        (x0 + w, d, z0 + h),
                        (x0 + w, d - 0.15, z0 + h),
                        (x0, d - 0.15, z0 + h),
                    )
                ],
                1,
            )
            tri = (np.array([(0, 2, 1), (0, 3, 2), (4, 6, 5), (4, 7, 6)])[None] + 8 * np.arange(m)[:, None, None]).reshape(-1, 3)
            n = np.tile(np.repeat([(0.0, 1, 0), (0, 0, 1)], 4, 0), (m, 1))
            dark = np.stack([tone * k for k in (0.75, 0.75, 0.62, 0.62, 0.6, 0.6, 0.15, 0.15)], 1).reshape(-1)
            put(name, (f(q.reshape(-1, 3)), tri[:, ::-1] if hand > 0 else tri, f(n) - zero, dark))


BAYS = np.arange(FRONT, END + 0.1, BAY)
put(
    "dark",
    *(
        wall_box(which, (a, -0.22, 0), (b, -0.2, SPRING), 1.0, "Y", 0.4)
        for which, a, b in (("left", FRONT, END + 0.2), ("right", FRONT, END + 0.2), ("end", -HALF, HALF))
    ),
)
for side in ("left", "right"):
    for a in BAYS[:-1]:
        for low, high, rows in ((0.28, 3.02, 7), (GALLERY + 0.12, 6.0, 6)):
            shelf(side, a + 0.19, a + BAY - 0.19, low, high, rows)
    put(
        "wood",
        wall_box(side, (FRONT, 0, 0), (END, 0.09, 0.27), 0.5, "YZ"),
        wall_box(side, (FRONT, -0.1, GALLERY), (END, 0.06, GALLERY + 0.11), 0.5, "YZ"),
        wall_box(side, (FRONT, -0.1, 3.03), (END, 0.08, 3.14), 0.5, "Yz"),
    )
    put(
        "stone",
        wall_box(side, (FRONT, -0.1, 6.0), (END, 0.10, 6.1), 0.5, "Yz"),
        wall_box(side, (FRONT, -0.1, 6.1), (END, 0.24, 6.2), 0.5, "Yz"),
        wall_box(side, (FRONT, -0.1, 6.2), (END, 0.34, SPRING + 0.02), 0.5, "YzZ"),
    )
    for y in BAYS:  # what parts the bays, and carries the ribs of the vault
        put(
            "wood",
            wall_box(side, (y - 0.19, -0.1, 0), (y + 0.19, 0.10, 3.03), (0.2, 0.3), "xXY"),
            wall_box(side, (y - 0.19, -0.1, GALLERY), (y + 0.19, 0.10, 5.75), (0.2, 0.3), "xXY"),
        )
        put("brass", wall_box(side, (y - 0.24, -0.1, 5.75), (y + 0.24, 0.17, 5.82), 0.3), wall_box(side, (y - 0.22, -0.1, 5.90), (y + 0.22, 0.15, 6.0), 0.3))
        put("wood", wall_box(side, (y - 0.17, -0.1, 5.82), (y + 0.17, 0.10, 5.90), 0.3))
        for k in range(6):  # a bracket under the gallery, in steps
            z, out = 3.14 - 0.12 * (k + 1), 1.02 * math.cos(math.pi / 2 * (k + 0.5) / 6) ** 0.8
            put("wood", wall_box(side, (y - 0.07, 0.05, z), (y + 0.07, 0.10 + out, z + 0.12), 0.4, "xXYz"))
    put("stone", wall_box(side, (FRONT, 0, 3.14), (END, 1.12, GALLERY), (0.35, 0.28), "YzZ"))
    lo, hi = on_wall(side)[0](np.array([[FRONT, 0, 3.14], [END, 1.12, GALLERY]]))
    blocks.append((np.minimum(lo, hi), np.maximum(lo, hi)))
# the end wall: its cases stand on both sides of the door, and of the clock over it
for s in (-1, 1):
    for low, high, rows in ((0.28, 3.02, 7), (GALLERY + 0.12, 6.0, 6)):
        lo, hi = sorted((s * 1.55, s * 3.85))
        shelf("end", lo, hi, low, high, rows)
        lo, hi = sorted((s * 4.2, s * 6.5))
        shelf("end", lo, hi, low, high, rows)
    for x in (1.37, 4.02):
        put(
            "wood",
            wall_box("end", (s * x - 0.18, -0.1, 0), (s * x + 0.18, 0.10, 3.03), 0.3, "xXY"),
            wall_box("end", (s * x - 0.18, -0.1, GALLERY), (s * x + 0.18, 0.10, 5.75), 0.3, "xXY"),
        )
        put(
            "brass",
            wall_box("end", (s * x - 0.23, -0.1, 5.75), (s * x + 0.23, 0.17, 5.82), 0.3),
            wall_box("end", (s * x - 0.21, -0.1, 5.90), (s * x + 0.21, 0.15, 6.0), 0.3),
        )
        put("wood", wall_box("end", (s * x - 0.16, -0.1, 5.82), (s * x + 0.16, 0.10, 5.90), 0.3))
    lo, hi = sorted((s * 1.19, s * HALF))
    put("wood", wall_box("end", (lo, 0, 0), (hi, 0.09, 0.27), 0.5, "YZ"))
put(
    "wood",
    wall_box("end", (-HALF, -0.1, GALLERY), (HALF, 0.06, GALLERY + 0.11), 0.5, "YZ"),
    wall_box("end", (-HALF, -0.1, 3.03), (HALF, 0.08, 3.14), 0.5, "Yz"),
    wall_box("end", (-1.2, -0.1, GALLERY + 0.1), (1.2, 0.0, 6.0), 0.3, "Y", 0.8),
)
put(
    "stone",
    wall_box("end", (-HALF, -0.1, 6.0), (HALF, 0.10, 6.1), 0.5, "Yz"),
    wall_box("end", (-HALF, -0.1, 6.1), (HALF, 0.24, 6.2), 0.5, "Yz"),
    wall_box("end", (-HALF, -0.1, 6.2), (HALF, 0.34, SPRING + 0.02), 0.5, "YzZ"),
    wall_box("end", (-HALF, 0, 3.14), (HALF, 0.9, GALLERY), 0.3, "YzZ"),
)
blocks.append((np.array([-HALF, END - 0.9, 3.14]), np.array([HALF, END, GALLERY])))
# the door
for s in (-1, 1):
    lo, hi = sorted((0.02 * s, 1.0 * s))
    put("wood", wall_box("end", (lo, -0.1, 0), (hi, -0.02, 2.45), 0.3, "Y", 0.7))
    for z0, z1 in ((0.25, 1.0), (1.15, 2.3)):
        put("wood", wall_box("end", (lo + 0.14, -0.05, z0), (hi - 0.14, 0.01, z1), 0.3, shade=0.9))
    put("brass", wall_box("end", (s * 0.09 - 0.02, 0, 1.0), (s * 0.09 + 0.02, 0.05, 1.25), 0.3))
    lo, hi = sorted((s * 1.0, s * 1.2))
    put("stone", wall_box("end", (lo, -0.1, 0), (hi, 0.12, 2.6), 0.3, "xXY"))
put("stone", wall_box("end", (-1.3, -0.1, 2.45), (1.3, 0.16, 2.7), 0.3), wall_box("end", (-1.4, -0.1, 2.7), (1.4, 0.22, 2.78), 0.3))
put("wood", wall_box("end", (-1.2, -0.1, 2.78), (1.2, 0.0, 3.03), 0.3, "Y"))

# ---------------------------------------------------------------- the rails of the gallery
for side in ("left", "right"):
    put(
        "brass",
        wall_box(side, (FRONT, 1.05, GALLERY + 0.86), (END - 0.85, 1.10, GALLERY + 0.91), (0.5, 0.1)),
        wall_box(side, (FRONT, 1.06, GALLERY + 0.10), (END - 0.85, 1.09, GALLERY + 0.13), (0.5, 0.1)),
    )
    for y in np.arange(FRONT, END - 0.8, 0.175):
        put("brass", wall_box(side, (y - 0.008, 1.067, GALLERY), (y + 0.008, 1.083, GALLERY + 0.86), 0.9, "xXY"))
put(
    "brass",
    wall_box("end", (-HALF + 1.05, 0.82, GALLERY + 0.86), (HALF - 1.05, 0.87, GALLERY + 0.91), (0.5, 0.1)),
    wall_box("end", (-HALF + 1.05, 0.83, GALLERY + 0.10), (HALF - 1.05, 0.86, GALLERY + 0.13), (0.5, 0.1)),
)
for x in np.arange(-HALF + 1.1, HALF - 1.05, 0.175):
    put("brass", wall_box("end", (x - 0.008, 0.837, GALLERY), (x + 0.008, 0.853, GALLERY + 0.86), 0.9, "xXY"))


# ================================================================ the vault, a painted night with gold stars
def vault(r, a, y):
    return r * np.cos(a), y, SPRING + r * np.sin(a)


def axis(p):  # from the vault towards the middle of the room
    return np.column_stack([-p[:, 0], 0 * p[:, 0], SPRING - p[:, 2]])


put("night", toward(grid(lambda y, a: vault(HALF, a, y), np.linspace(FRONT, END, 71), np.linspace(0, math.pi, 49)), axis))
RIBS = np.linspace(0, math.pi, 9)
for y in BAYS:
    a = np.linspace(0, math.pi, 65)
    put(
        "stone",
        toward(grid(lambda s, a: vault(HALF - 0.16, a, s), np.linspace(y - 0.17, y + 0.17, 2), a), axis),
        toward(grid(lambda r, a: vault(r, a, y - 0.17), np.linspace(HALF - 0.16, HALF, 2), a), viewer),
    )
    put("brass", toward(grid(lambda r, a: vault(r, a, y - 0.175), np.linspace(HALF - 0.10, HALF - 0.055, 2), a), viewer))
for a in RIBS[1:-1]:
    d = 0.075 / HALF
    y = np.linspace(FRONT, END, 57)
    side = 1 if a > math.pi / 2 else -1
    put("stone", toward(grid(lambda y, b: vault(HALF - 0.09, b, y), y, np.linspace(a - d, a + d, 2)), axis))
    for b in (a - d, a + d):
        away = lambda p, b=b, a=a: np.tile((-math.sin(b) * np.sign(b - a), 0, math.cos(b) * np.sign(b - a)), (len(p), 1))  # noqa: E731
        put("stone", toward(grid(lambda y, r: vault(r, b, y), y, np.linspace(HALF - 0.09, HALF, 2)), away))


def star(at, size, u, v, points=8, inner=0.38, turn=0.0):
    a = turn + np.arange(2 * points) * math.pi / points
    r = np.where(np.arange(2 * points) % 2, inner, 1) * size
    u, v = np.asarray(u, float), np.asarray(v, float)
    p = np.vstack([at, at + np.outer(r * np.cos(a), u) + np.outer(r * np.sin(a), v)])
    k = np.arange(2 * points)
    n = np.cross(u, v)
    return p, np.stack([np.zeros_like(k), 1 + k, 1 + (k + 1) % (2 * points)], 1), np.tile(n, (len(p), 1)), np.ones(len(p))


for y in BAYS[:-1]:
    for a0, a1 in zip(RIBS, RIBS[1:]):
        for i in range(4):
            for j in range(3):
                b, yy = a0 + (a1 - a0) * (j + 1) / 4, y + 0.16 + (BAY - 0.32) * (i + 0.5) / 4
                size = 0.115 if (i + j) % 2 else 0.06
                at = np.array(vault(HALF - 0.02, b, yy))
                put("gold", star(at, size, (-math.sin(b), 0, math.cos(b)), (0, 1, 0), 4 if size < 0.1 else 8, 0.32 if size < 0.1 else 0.42))

# ================================================================ the end wall over the shelves, and its window
arc = np.linspace(0, math.pi, 73)


def reach(a, off=0.0):
    """How far it is from the window's centre to the vault in the direction a."""
    dz = SILL - SPRING
    return -dz * np.sin(a) + np.sqrt((HALF - off) ** 2 - (dz * np.cos(a)) ** 2)


put(
    "plaster",
    toward(
        grid(
            lambda s, a: ((WINDOW + s * (reach(a) - WINDOW)) * np.cos(a), END + 0 * a, SILL + (WINDOW + s * (reach(a) - WINDOW)) * np.sin(a)),
            np.linspace(0, 1, 5),
            arc,
        ),
        viewer,
    ),
    sheet((-HALF, END, SPRING), (2 * HALF, 0, 0), (0, 0, SILL - SPRING), 0.4),
)


def hoop(r0, r1, y0, y1, a=arc):
    """A half ring of the window: its face to the room, and its two edges."""
    at = lambda r, a, y: (r * np.cos(a), y, SILL + r * np.sin(a))  # noqa: E731
    middle = lambda p: np.column_stack([-p[:, 0], 0 * p[:, 0], SILL - p[:, 2]])  # noqa: E731
    return join(
        [
            toward(grid(lambda r, a: at(r, a, y0), np.linspace(r0, r1, 2), a), viewer),
            toward(grid(lambda y, a: at(r0, a, y), np.linspace(y0, y1, 2), a), middle),
            toward(grid(lambda y, a: at(r1, a, y), np.linspace(y0, y1, 2), a), lambda p: -middle(p)),
        ]
    )


put(
    "stone",
    hoop(WINDOW - 0.12, WINDOW + 0.16, END - 0.16, END + 0.3),
    hoop(WINDOW + 0.16, WINDOW + 0.30, END - 0.09, END),
    box((-WINDOW - 0.3, END - 0.24, SILL - 0.16), (WINDOW + 0.3, END + 0.3, SILL), 0.4),
)
SPOKES, INNER = 8, 1.75
put("iron", hoop(INNER - 0.06, INNER + 0.06, END - 0.05, END + 0.06), hoop(3.46, 3.53, END - 0.02, END + 0.04))
for k in range(1, SPOKES):
    a = k * math.pi / SPOKES
    d = np.array([math.cos(a), 0, math.sin(a)])
    w = np.array([-math.sin(a), 0, math.cos(a)]) * 0.04
    o = np.array([0, END - 0.05, SILL])
    for r0, r1 in ((INNER, WINDOW),) if k % 2 else ((0.0, WINDOW),):
        put(
            "iron",
            sheet(o + d * r0 - w, d * (r1 - r0), 2 * w, 0.5),
            sheet(o + d * r0 + w, d * (r1 - r0), (0, 0.1, 0), 0.5),
            back(sheet(o + d * r0 - w, d * (r1 - r0), (0, 0.1, 0), 0.5)),
        )
put("iron", hoop(0.0, 0.32, END - 0.07, END + 0.04))

# ================================================================ the floor
TILE = 0.66
for i in range(math.floor(-HALF / TILE), math.ceil(HALF / TILE)):
    for j in range(math.ceil((END - FRONT) / TILE)):
        x0, x1 = max(-HALF, i * TILE), min(HALF, (i + 1) * TILE)
        y0, y1 = FRONT + j * TILE, min(END, FRONT + (j + 1) * TILE)
        if x1 - x0 > 0.01 and y1 - y0 > 0.01:
            put("floor", sheet((x0, y0, 0), (x1 - x0, 0, 0), (0, y1 - y0, 0), 0.17, (1.0 if (i + j) % 2 else 0.42) * rng.uniform(0.9, 1.1)), mirror=False)


# ================================================================ tables and chairs
def grain(p):
    """How dark the wood of a table is at a point: boards, and streaks along them."""
    x, y = p[:, 0], p[:, 1]
    plank = np.floor(x / 0.151 + 100)
    streak = np.sin(x * 211 + 1.3 * np.sin(y * 1.9 + plank)) * np.sin(x * 97 + plank * 5 + 0.8 * np.sin(y * 2.7))
    return 1 + 0.075 * np.sin(plank * 12.9898) + 0.07 * streak


def grained(shape):
    p, tri, n, s = shape
    return p, tri, n, s * grain(p)


def inlay(half, y0, y1, z, starts=True, stops=True, edge=0.055, wide=0.005):
    """A line of brass let into the top, along its edges; across it where the table starts and stops."""
    c, d = y0 + edge * starts, y1 - edge * stops
    return [sheet((x, c, z), (wide, 0, 0), (0, d - c, 0), (1, 0.05)) for x in (edge - half, half - edge - wide)] + [
        sheet((edge - half, y, z), (2 * (half - edge), 0, 0), (0, wide, 0), (0.05, 1)) for y, there in ((c, starts), (d - wide, stops)) if there
    ]


for x, (half, y0, y1) in TABLES.items():
    put(
        "table",
        box((x - half, y0, TOP - 0.045), (x + half, y1, TOP), (0.1, 0.12), "xXyYz"),
        moved(grained(sheet((-half, y0, TOP), (2 * half, 0, 0), (0, y1 - y0, 0), (0.0125, 0.1))), (x, 0, 0)),
    )
    put("inlay", *(moved(q, (x, 0, 0)) for q in inlay(half, y0, y1, TOP + 0.0008)), mirror=False)
    put("wood", box((x - half + 0.06, y0 + 0.06, TOP - 0.15), (x + half - 0.06, y1 - 0.06, TOP - 0.045), (0.2, 0.2), "xXyYz", 0.8))
    blocks.append((np.array([x - half, y0, TOP - 0.05]), np.array([x + half, y1, TOP])))
    near_blocks.append(blocks[-1])
    for y in np.linspace(y0 + 0.35, y1 - 0.35, 7):
        put(
            "wood",
            box((x - half + 0.16, y - 0.05, 0.10), (x + half - 0.16, y + 0.05, TOP - 0.15), 0.2, "xXyY", 0.8),
            box((x - half + 0.10, y - 0.09, 0), (x + half - 0.10, y + 0.09, 0.10), 0.2, "xXyYZ", 0.8),
        )
        near_blocks.append((np.array([x - half + 0.12, y - 0.06, 0]), np.array([x + half - 0.12, y + 0.06, TOP - 0.15])))


def chair():
    """A chair that faces +x, its seat's middle over the origin."""
    p = [box((-0.20, -0.21, 0.425), (0.21, 0.21, 0.46), 0.1)]
    for s in (-1, 1):
        p += [
            box((0.16, s * 0.18 - 0.018, 0), (0.196, s * 0.18 + 0.018, 0.425), 0.2, "xXyY"),
            box((-0.21, s * 0.19 - 0.018, 0), (-0.175, s * 0.19 + 0.018, 0.88), 0.15, "xXyYZ"),
            box((-0.18, s * 0.18 - 0.01, 0.16), (0.17, s * 0.18 + 0.01, 0.19), 0.3, "yYZz"),
        ]
    p += [box((-0.215, -0.20, 0.78), (-0.18, 0.20, 0.89), 0.1), box((-0.205, -0.18, 0.56), (-0.185, 0.18, 0.60), 0.1)]
    p += [box((-0.2, y - 0.012, 0.60), (-0.188, y + 0.012, 0.78), 0.2, "xXyY") for y in np.linspace(-0.13, 0.13, 5)]
    return join(p)


CHAIR = chair()
people = np.random.default_rng(23)  # who comes, apart from the room's own chances
sits = []  # for each seat: whether it is taken, how long its reader waits, how far it is from the table
seats = []  # (its lamp, where it stands while somebody reads, its turn, where it stands at any time)
for i, (x, y) in enumerate(LAMPS):
    if i == HERO:
        continue
    half = TABLES[x][0]
    empty = people.choice((-1, 0, 0, 0, 1))  # the side where nobody sits, if there is one
    for s in (-1, 1):
        out = half + rng.uniform(0.17, 0.30)
        wait = rng.uniform(0, 0.5)
        in_ = 0.21 * (1 - (pulled_out(i, wait) if s != empty else 0))  # pushed under the table while nobody sits there
        at = np.array([x + s * out, y + rng.uniform(-0.05, 0.05), 0])
        seats.append((i, at, (math.pi if s > 0 else 0) + rng.uniform(-0.12, 0.12), (at[0] - s * in_, at[1], 0.0)))
        sits.append((s != empty, wait, out - half))
sits_there = [there for there, *_ in sits]
for _, at, _, _ in seats:
    near_blocks += [(at + (-0.2, -0.2, 0.42), at + (0.2, 0.2, 0.46))]

# ================================================================ what lies on the tables, and the lamps
ON_TABLE = {"table", "inlay", "page", "cover", "ink", "glass", "milk", "brass lamp", "paper"}


def swell(s):
    """The height of an open book's page over its board, from the fold (0) to its edge (1)."""
    return 0.003 + 0.021 * (1 - np.exp(-s / 0.09)) * (1 - 0.60 * s)


def open_book(w=0.155, h=0.23, lines=None):
    """An open book, its fold along y, as (colour, shape)."""
    s, v = np.linspace(0, 1, 13) ** 1.5, np.linspace(-h / 2, h / 2, 5)
    out = []
    for k in (-1, 1):
        page = grid(lambda s, v: (k * s * w, v, 0.004 + swell(s)), s, v)
        out.append(("page", page if k > 0 else back(page)))
        edge = grid(lambda s, q: (k * s * w, np.full_like(s, -h / 2), 0.004 + q * swell(s)), s, np.linspace(0, 1, 2), 0.7)
        out.append(("page", edge if k > 0 else back(edge)))
        out.append(("page", sheet((k * w, -h / 2 if k > 0 else h / 2, 0.004), (0, k * h, 0), (0, 0, swell(1.0)), 0.1, 0.7)))
        if lines:
            for i in range(lines):
                y = h / 2 - 0.028 - i * (h - 0.05) / lines
                x0, x1 = 0.14, 0.92 if (i + k) % 7 else rng.uniform(0.4, 0.8)
                line = grid(lambda s, v: (k * s * w, v, 0.0052 + swell(s)), np.linspace(x0, x1, 5), np.array([y, y + 0.0042]))
                out.append(("ink", line if k > 0 else back(line)))
    out.append(("cover", box((-w - 0.006, -h / 2 - 0.006, 0), (w + 0.006, h / 2 + 0.006, 0.004), 0.1, "xXyYZ")))
    return out


def closed_book(w, h, thick, colour):
    c = 0.004
    return [
        (colour, box((-w / 2, -h / 2, 0), (w / 2, h / 2, c), 0.06, "xXyY")),
        (colour, box((-w / 2, -h / 2, thick - c), (w / 2, h / 2, thick), 0.06)),
        (colour, box((-w / 2, -h / 2, c), (-w / 2 + c, h / 2, thick - c), 0.06, "x")),
        ("page", box((-w / 2 + c, -h / 2 + 0.006, c), (w / 2 - 0.006, h / 2 - 0.006, thick - c), 0.06, "XyY", 0.8)),
    ]


def bands(w, h, thick):
    """Gold on the back of a book: two lines at each end, and its title."""
    x = -w / 2 - 0.0005
    return [
        ("leaf", sheet((x, y + d / 2, thick * a), (0, -d, 0), (0, 0, thick * (b - a)), 0.02))
        for y, d, a, b in (
            (-0.40 * h, 0.0022, 0.04, 0.96),
            (-0.37 * h, 0.0012, 0.04, 0.96),
            (0.40 * h, 0.0022, 0.04, 0.96),
            (0.37 * h, 0.0012, 0.04, 0.96),
            (0.02 * h, 0.30 * h, 0.40, 0.52),
            (0.02 * h, 0.18 * h, 0.62, 0.70),
        )
    ]


def placed(parts, at, turn=0.0):
    return [(c, moved(s, at, turn)) for c, s in parts]


RIM = 0.30  # the lower edge of a shade over the table
LONG, WIDE = 0.105, 0.072


def shade_shell(m=40, k=22, scale=1.0):
    """The green glass: a pill cut in half along its length, which is y; with the angle round it for each point."""
    q = np.linspace(0, math.pi, m)
    y = np.where(q < math.pi / 2, -LONG, LONG) - scale * WIDE * np.cos(q)
    r = scale * WIDE * np.sin(q)
    i = np.arange(m)
    f = np.linspace(-math.pi / 2, math.pi / 2, k)
    g = grid(lambda i, f: (1.12 * r[i.astype(int)] * np.sin(f), y[i.astype(int)], RIM + 1.02 * r[i.astype(int)] * np.cos(f)), i, f)
    inside = np.einsum("ij,ij->", g[2], g[0] - (0, 0, RIM)) < 0
    return back(g) if inside else g


STEM = [
    (0.0, 0.0),
    (0.078, 0.0),
    (0.078, 0.008),
    (0.066, 0.014),
    (0.030, 0.019),
    (0.011, 0.030),
    (0.0075, 0.050),
    (0.0075, 0.10),
    (0.012, 0.108),
    (0.012, 0.114),
    (0.0065, 0.122),
    (0.0065, RIM + WIDE + 0.006),
    (0.013, RIM + WIDE + 0.009),
    (0.010, RIM + WIDE + 0.024),
    (0.0, RIM + WIDE + 0.028),
]
_stem = lathe(STEM, 24)
LAMP = {
    "glass": shade_shell(),
    "milk": back(shade_shell(scale=0.955)),
    "brass lamp": _stem if np.einsum("ij,ij->", _stem[2], _stem[0] * (1, 1, 0)) > 0 else back(_stem),
}
_chain = [moved(lathe([(0.0, z), (0.0022, z + 0.0022), (0.0, z + 0.0044)], 6), (0.030, 0.045, 0)) for z in np.arange(RIM - 0.085, RIM + 0.02, 0.0056)] + [
    moved(lathe([(0.0, RIM - 0.108), (0.0055, RIM - 0.104), (0.0045, RIM - 0.088), (0.0, RIM - 0.085)], 10), (0.030, 0.045, 0))
]
CHAIN = join([q if np.einsum("ij,ij->", q[2], q[0] - q[0].mean(0)) > 0 else back(q) for q in _chain])
BULB_SHAPE = grid(
    lambda y, a: (
        0.013 * np.sin(a) * np.sqrt(np.maximum(0, 1 - (y / 0.07) ** 4)),
        y,
        RIM + 0.02 + 0.013 * np.cos(a) * np.sqrt(np.maximum(0, 1 - (y / 0.07) ** 4)),
    ),
    np.linspace(-0.07, 0.07, 9),
    np.linspace(0, 2 * math.pi, 13),
)


def desk(variant):
    """What two readers have about them, one on each side of the lamp: (colour, shape) and the boxes they fill."""
    r = np.random.default_rng(100 + variant)
    parts, stands, books = [], [(np.array([-0.05, -0.05, 0]), np.array([0.05, 0.05, 0.010]))], []
    for s in (-1, 1):
        y, turn = r.uniform(-0.10, 0.10), -s * math.pi / 2 + r.uniform(-0.12, 0.12)
        parts += placed(open_book(lines=17), (s * 0.40, y, 0), turn)
        books.append(((s * 0.40, y, 0), turn))
        stands.append((np.array([s * 0.40 - 0.11, y - 0.15, 0]), np.array([s * 0.40 + 0.11, y + 0.15, 0.014])))
        z, x, yy = 0.0, s * r.uniform(0.26, 0.42), s * r.choice((-1, 1)) * r.uniform(0.40, 0.62)
        for _ in range(int(r.integers(0, 5))):
            thick, colour = r.uniform(0.022, 0.045), str(r.choice(("oxblood", "forest", "navy", "ochre", "petrol", "rust")))
            parts += [
                (c + " book" if c not in ("page", "leaf") else c, q)
                for c, q in placed(closed_book(r.uniform(0.14, 0.18), r.uniform(0.20, 0.25), thick, colour), (x, yy, z), r.uniform(-0.3, 0.3) + math.pi / 2)
            ]
            z += thick
        if z:
            stands.append((np.array([x - 0.11, yy - 0.085, 0]), np.array([x + 0.11, yy + 0.085, z])))
        if r.random() < 0.7:
            for k in range(2):
                parts += placed(
                    [("paper", box((-0.105, -0.148, 0.0006 + k * 0.0009), (0.105, 0.148, 0.0015 + k * 0.0009), 0.06, "xXyYZ"))],
                    (s * 0.42, -s * r.uniform(0.30, 0.36) * np.sign(yy * s or 1), 0),
                    r.uniform(-0.35, 0.35) + math.pi / 2,
                )
    return parts, stands, books


DESKS = [desk(v) for v in range(5)]
which_desk = [int(rng.integers(5)) for _ in LAMPS]
for i, (x, y) in enumerate(LAMPS):
    for name, shape in LAMP.items():
        put(name, moved(shape, (x, y, TOP), math.pi / 2 if i == HERO else 0), mirror=False)
    if i != HERO:
        put("brass lamp", moved(CHAIN, (x, y, TOP)), mirror=False)
        for name, shape in DESKS[which_desk[i]][0]:
            put(name, moved(shape, (x, y, TOP)), mirror=False)
ON_TABLE |= {c for d, *_ in DESKS for c, _ in d}


# ================================================================ the first reader's place: a cup, a pencil, glasses, a few books
def torus(r, thin, sides=28, around=8):
    return grid(
        lambda a, b: ((r + thin * np.cos(b)) * np.cos(a), (r + thin * np.cos(b)) * np.sin(a), thin * np.sin(b)),
        np.linspace(0, 2 * math.pi, sides + 1),
        np.linspace(0, 2 * math.pi, around + 1),
    )


def solid_of(shape, middle):
    p, _, n, _ = shape
    return shape if np.einsum("ij,ij->", n, p - middle) > 0 else back(shape)


def rod(a, b, thin, sides=8):
    a, b = np.asarray(a, float), np.asarray(b, float)
    d = b - a
    u = np.cross(d, (0, 0, 1.0))
    u /= np.linalg.norm(u)
    v = np.cross(d, u) / np.linalg.norm(d)
    q = np.linspace(0, 2 * math.pi, sides + 1)
    p = np.stack([a + d * s + thin * (np.cos(c) * u + np.sin(c) * v) for s in (0, 1) for c in q])
    n = np.stack([np.cos(c) * u + np.sin(c) * v for s in (0, 1) for c in q])
    shape = (p, lattice(2, sides + 1), n, np.ones(len(p)))
    w = np.cross(p[shape[1][0, 1]] - p[shape[1][0, 0]], p[shape[1][0, 2]] - p[shape[1][0, 0]])
    return shape if w @ n[0] > 0 else (p, shape[1][:, ::-1], n, shape[3])


def turned(profile, sides=36):
    shape = lathe(profile, sides)
    (r0, z0), (r1, z1) = profile[:2]  # out of the profile, whose outside is walked from the bottom up
    n = shape[2][0] + shape[2][1]
    return shape if n[0] * (z1 - z0) - n[2] * (r1 - r0) >= 0 else back(shape)


BOOK_AT = np.array([0.0, -0.46, 0.0])  # from the lamp
hero_parts, hero_stands = [], [(np.array([-0.05, -0.05, 0]), np.array([0.05, 0.05, 0.010]))]
CUP = np.array([0.40, -0.30, 0])
hero_parts += placed(
    [
        ("china", turned([(0.030, 0.0), (0.058, 0.004), (0.074, 0.011), (0.075, 0.013), (0.058, 0.0075), (0.0, 0.0065)])),
        ("china", turned([(0.020, 0.006), (0.021, 0.010), (0.033, 0.022), (0.039, 0.040), (0.041, 0.062), (0.0395, 0.0625), (0.037, 0.040), (0.036, 0.034)])),
        ("tea", turned([(0.0384, 0.052), (0.032, 0.052), (0.024, 0.052), (0.016, 0.052), (0.008, 0.052), (0.0, 0.0521)])),
        ("band", turned([(0.0408, 0.0535), (0.0414, 0.0585)])),
        ("band", turned([(0.0700, 0.0105), (0.0742, 0.0125)])),
    ],
    CUP,
)
handle = grid(
    lambda a, b: (0.040 + (0.016 + 0.0032 * np.cos(b)) * np.sin(a), 0.0032 * np.sin(b), 0.038 - (0.016 + 0.0032 * np.cos(b)) * np.cos(a)),
    np.linspace(0, math.pi, 15),
    np.linspace(0, 2 * math.pi, 9),
)
hero_parts += placed([("china", solid_of(handle, (0.055, 0, 0.038)))], CUP, -0.6)
hero_stands.append((CUP + (-0.036, -0.036, 0.0), CUP + (0.036, 0.036, 0.062)))
z = 0.0
for w, h, thick, colour, turn in ((0.19, 0.27, 0.042, "forest", 0.06), (0.18, 0.25, 0.030, "ochre", -0.10), (0.16, 0.23, 0.036, "oxblood", 0.14)):
    hero_parts += [
        (c + " book" if c not in ("page", "leaf") else c, q)
        for c, q in placed(closed_book(w, h, thick, colour) + bands(w, h, thick), (-0.47, 0.02, z), turn + math.pi / 2)
    ]
    z += thick
hero_stands.append((np.array([-0.60, -0.075, 0]), np.array([-0.345, 0.115, z])))
hero_parts += placed(
    [
        ("paper", box((-0.105, -0.148, 0.0006), (0.105, 0.148, 0.0014), 0.05, "xXyYZ")),
        ("paper", moved(box((-0.105, -0.148, 0.0016), (0.105, 0.148, 0.0024), 0.05, "xXyYZ"), (0.02, 0.012, 0), 0.13)),
    ],
    (-0.42, -0.40, 0),
    0.22,
)
hero_parts += [
    ("ink", moved(sheet((-0.085 + 0.02, 0.115 - 0.013 * i, 0.0038), (0.15 if (i + 2) % 4 else 0.08, 0, 0), (0, 0.0022, 0), 0.05), (-0.42, -0.40, 0), 0.35))
    for i in range(9)
]
pencil = [
    ("ochre book", rod((-0.075, 0, 0.0045), (0.062, 0, 0.0045), 0.0036, 6)),
    ("page", rod((0.062, 0, 0.0045), (0.076, 0, 0.0045), 0.0024, 6)),
    ("ink", rod((0.076, 0, 0.0045), (0.081, 0, 0.0045), 0.0010, 6)),
    ("cover", rod((-0.086, 0, 0.0045), (-0.075, 0, 0.0045), 0.0038, 8)),
]
hero_parts += placed(pencil, (-0.36, -0.47, 0.0026), 1.05)
GLASSES = (0.355, -0.565, 0)
frame = []
for q in (-1, 1):
    ring_ = torus(0.0225, 0.0011, 30, 6)
    p, tri, n, sh = solid_of(ring_, (0, 0, 0))
    up_ = np.array([[1, 0, 0], [0, 0.17, 0.985], [0, -0.985, 0.17]])
    frame.append(("brass lamp", (p @ up_ + (q * 0.030, 0, 0.0232), tri, n @ up_, sh)))
    frame.append(("brass lamp", rod((q * 0.0535, 0, 0.026), (q * 0.050, 0.115, 0.004), 0.0011, 6)))
frame.append(("brass lamp", rod((-0.0085, 0, 0.028), (0.0085, 0, 0.028), 0.0012, 6)))
hero_parts += placed(frame, GLASSES, 0.5)
for name, shape in hero_parts:
    put(name, moved(shape, (*LAMPS[HERO], TOP)), mirror=False)
ON_TABLE |= {c for c, _ in hero_parts}
COLOURS |= {
    "china": lin("#e8e4da"),
    "tea": lin("#5a2c14"),
    "band": lin("#2f5d86"),
    "blue cloth": lin("#27466b"),
    "leaf": lin("#c9a04a"),
    "accent": lin("#b4652e"),
}

# ================================================================ bake what stands still
COLOURS |= {
    **{k: tuple(v) for k, v in BOOKS.items()},
    "wood": WOOD,
    "dark": WOOD_DARK,
    "stone": STONE,
    "brass": BRASS,
    "night": lin("#2b4a86"),
    "gold": lin("#ffcf70") * 1.6,
    "inlay": lin("#b98f4e"),
    "plaster": lin("#8f8a86"),
    "iron": lin("#1a1c22"),
    "floor": lin("#a88a6c"),
    "table": lin("#94694a"),
    "page": lin("#efe6d2"),
    "cover": lin("#5a2a2c"),
    "ink": lin("#2b2522"),
    "glass": lin("#1f5a3f"),
    "milk": lin("#e9e2cf"),
}
COLOURS |= {"brass lamp": BRASS, "paper": lin("#d9d3c4"), **{f"{c} book": COLOURS[c] for c in BOOKS}}
for (colour, mirror), shapes in still.items():
    p, tri, n, shade = join(shapes)
    warm, sky = bake(p, n, colour not in ON_TABLE)
    warm, sky = warm * shade, sky * shade
    nodes.append(surface(f"{colour}{'' if mirror else ' plain'}", p, tri, warm, sky, COLOURS[colour], 0.88 if colour == "floor" else None))
    if mirror:  # the same room, upside down under the polished floor
        nodes.append(surface(f"{colour} mirrored", p * (1, 1, -1), tri[:, ::-1], warm, sky, COLOURS[colour]))
all_chairs = [moved(CHAIR, at, turn) for _, at, turn, _ in seats]
light = [a.reshape(len(seats), -1) for a in bake(np.vstack([c[0] for c in all_chairs]), np.vstack([c[2] for c in all_chairs]), False)]
for k, ((i, at, turn, now), (p, tri, n, _), warm, sky) in enumerate(zip(seats, all_chairs, *light)):
    for name, z in (("", 1), (" mirrored", -1)):
        s = surface(f"chair{k}{name}", (p - at) * (1, 1, z), tri[:, ::z], warm, sky, lin("#57321d"))
        s.translation = now
        nodes.append(s)

# ================================================================ lamps
lamps_on = sum(burning(i) for i in range(len(LAMPS))) / len(LAMPS)
SUNS = []
ROOM = 2.4  # how bright the room is with every lamp on
for key, turn, colour, lux in (
    ("lamps", (0, math.sqrt(0.5), 0, math.sqrt(0.5)), tuple(WARM), math.pi * ROOM * lamps_on),
    ("window", (-math.sqrt(0.5), 0, 0, math.sqrt(0.5)), None, math.pi),
    ("near", (0, -math.sqrt(0.5), 0, math.sqrt(0.5)), tuple(NEAR), math.pi),
):
    s = Light(kind="directional", key=key)
    s.rotation, s.illuminance = turn, lux / DIM
    s.color = colour or table_of(
        t, (0, 1.10, 1.50, 2.80), (9.5, 0.80, 1.12, 2.15), (17, 0.12, 0.20, 0.48), (41, 0.12, 0.20, 0.48), (47.5, 0.70, 0.66, 0.95), (54, 6.6, 4.9, 4.0)
    )
    SUNS.append(s)

# ---------------------------------------------------------------- what each lamp does when it burns
GLASS_LIT = np.array([0.10, 0.95, 0.34])
BULB_LINE = np.array([(0, v, RIM + 0.02) for v in np.linspace(-0.08, 0.08, 5)])
ACROSS = BULB_LINE[:, [1, 0, 2]]  # the first lamp stands across its table


@kept
def one_lamp(p, n, boxes, line):
    thrown_back = 0.30 * np.exp(-(p[:, 0] ** 2 + p[:, 1] ** 2) / 0.55**2) * (0.55 - 0.45 * n[:, 2])  # by the table, into what is turned from the lamp
    return (0.08 * in_pieces(lambda p, n: (from_points(p + 1e-3 * n, n, line, boxes, shade_cut),), p, n)[0] + thrown_back,)


def near_light(p, n, boxes, line=BULB_LINE):
    """What one lamp gives to a point of its table, in the lamp's own coordinates."""
    return one_lamp(p, n, boxes, line)[0]


def films_of(name, parts, stands, half, y0=-1.7, y1=1.7, line=BULB_LINE, cell=(0.0226, 0.045)):
    """The films of one desk: its table's top, and all that stands on it, by colour. Each is (name, shape, light, colour)."""
    by = defaultdict(list)
    for c, s in parts:
        by[c].append(s)
    by["table"].append(grained(sheet((-half, y0, 0), (2 * half, 0, 0), (0, y1 - y0, 0), cell)))
    if parts:
        by["inlay"] += inlay(half, y0, y1, 0.0010, y0 > -1.7, y1 < 1.7)
    out = []
    for c, shapes in by.items():
        p, tri, n, shade = join(shapes)
        lift = 0.0012 if c == "table" else 0.0006
        out.append((c, (p + lift * n, tri, n, shade), near_light(p, n, stands, line) * shade, COLOURS[c] * WARM))
    return out


def shade_films(chain=True):
    """The films of a lamp itself: its glass, what is under it, its brass, and the glow round it."""
    p, tri, n, s = LAMP["glass"]
    round_ = np.arctan2(p[:, 0] / 1.12, (p[:, 2] - RIM) / 1.02 + 1e-6)
    rim = np.abs(np.sin(round_))
    out = [("glass", (p + 0.0006 * n, tri, n, s), (0.16 + 0.5 * rim**3 + 0.34 * np.exp(-((p[:, 1] / 0.07) ** 2))), GLASS_LIT * 0.85)]
    q, tri, n, s = LAMP["milk"]
    out.append(("milk", (q + 0.0006 * n, tri, n, s), 0.55 + 0.45 * np.exp(-((q[:, 1] / 0.09) ** 2)), WARM * 4.0))
    out.append(("bulb", BULB_SHAPE, np.ones(len(BULB_SHAPE[0])), np.array([1, 0.85, 0.6]) * 14))
    p, tri, n, s = join([LAMP["brass lamp"], CHAIN]) if chain else LAMP["brass lamp"]
    away = np.arctan2(n[:, 0], -n[:, 1])
    glint = np.exp(-(((away - 0.7) / 0.22) ** 2)) + 0.7 * np.exp(-(((away + 0.9) / 0.3) ** 2))
    gloss = LAMP["glass"]
    out.append(
        (
            "gloss",
            (gloss[0] + 0.0012 * gloss[2], *gloss[1:]),
            sum(np.exp(-(((round_ - q) / 0.045) ** 2)) for q in (-0.62, 0.62)) * np.clip(1.25 - (LAMP["glass"][0][:, 1] / 0.115) ** 6, 0, 1),
            np.array([0.75, 1.0, 0.85]) * 0.55,
        )
    )
    out.append(
        (
            "brass",
            (p + 0.0004 * n, tri, n, s),
            0.16 + 0.5 * np.maximum(-n[:, 2], 0) + 0.25 * np.maximum(n[:, 2], 0) + glint * (np.abs(n[:, 2]) < 0.7) * 0.9,
            COLOURS["brass"] * WARM * 1.6,
        )
    )
    a, r = np.linspace(0, 2 * math.pi, 33), np.linspace(0, 1, 13)
    halo = grid(lambda r, a: (0.55 * r * np.cos(a), -0.13 + 0 * r, RIM + 0.02 + 0.55 * r * np.sin(a)), r, a)
    halo = halo if halo[2][40, 1] < 0 else back(halo)
    k = np.clip((halo[0][:, 0] ** 2 + (halo[0][:, 2] - RIM - 0.02) ** 2) / 0.55**2, 0, 1)
    out.append(("halo", halo, (1 - k) ** 2 / (1 + 14 * k), np.array([1, 0.78, 0.42]) * 0.16))
    return out


made, SHADE_FILMS = {}, shade_films()
for i, (x, y) in enumerate(LAMPS):
    if i == HERO:
        continue
    half, y0, y1 = TABLES[x]
    ends = (max(-1.7, y0 - y), min(1.7, y1 - y))
    kind = (which_desk[i], half, ends)
    if kind not in made:
        made[kind] = films_of(i, *DESKS[which_desk[i]][:2], half, *ends)
    for name, shape, light, colour in made[kind] + SHADE_FILMS:
        film(f"lamp{i}.{name}", shape, light, colour, burning(i), None, (x, y, TOP))
# their readers turn a page now and then
FLIP, HOLD = 12, 3  # in so many poses, each for so many frames


def flying(k):
    """A leaf of an open book on its way over, in pose k: both its sides."""
    s = np.linspace(0, 1, 9)
    q = math.pi * smooth(0, 1, np.clip((k + 0.5) / FLIP * 1.4 - 0.4 * (1 - s[1:]), 0, 1))
    c = np.vstack([(0, 0.022), np.cumsum(np.column_stack([np.cos(q), np.sin(q)]) * 0.15 / 8, 0) + (0, 0.022)])
    leaf = grid(lambda i, v: (np.interp(i, np.arange(9), c[:, 0]), v, np.interp(i, np.arange(9), c[:, 1])), np.arange(9.0), np.linspace(-0.112, 0.112, 4))
    return [leaf, back(leaf)]


leaves = {(v, b, k): join([moved(q, *book) for q in flying(k)]) for v, (_, _, books) in enumerate(DESKS) for b, book in enumerate(books) for k in range(FLIP)}
leaves = {key: (q, near_light(q[0], q[2], DESKS[key[0]][1])) for key, q in leaves.items()}
for i, (x, y) in enumerate(LAMPS):
    if i == HERO or y > 13.5:
        continue
    for b in (0, 1):
        every, first = int(rng.integers(170, 330)) / 60, int(rng.integers(0, 170)) / 60
        since = X.mod(t + first, every) * 60 / HOLD
        if not sits_there[2 * (i - 1) + b]:
            continue
        for k in range(FLIP):
            (p, tri, n, shade), near = leaves[which_desk[i], b, k]
            s = surface(f"leaf {i}.{b}.{k}", p, tri, -near / 4, 0 * near + 0.02, COLOURS["page"] * 4)
            s.translation = (x, y, TOP)
            s.visible = X.where(X.logical_and(X.logical_and(since >= k - 0.01, since < k + 0.99), burning(i) > 0.9), 1, 0)
            nodes.append(s)
for k, (i, at, turn, now) in enumerate(seats):
    p, tri, n, shade = moved(CHAIR, at - (*LAMPS[i], TOP), turn)
    film(
        f"chair{k} lit",
        (p + 0.001 * n + (*LAMPS[i], TOP) - at, tri, n, shade),
        near_light(p, n, [(np.array([-0.6, -9, -0.05]), np.array([0.6, 9, 0]))]),
        lin("#57321d") * WARM,
        burning(i),
        None,
        now,
    )

# ================================================================ the readers
SKIN = [lin(c) for c in ("#e3b08f", "#c98d68", "#9a6243", "#6b4230", "#efc4a6")]
HAIR = [lin(c) for c in ("#2a1c16", "#4a2d1c", "#8a5a30", "#17141a", "#b9b2a8", "#7a3418")]
CLOTH = [lin(c) for c in ("#8c3b34", "#c49a4a", "#4f7a63", "#35507e", "#d6c8ae", "#7a4a6a", "#3f7f8c", "#8a8f98", "#b5653c")]
TROUSERS = [lin(c) for c in ("#46506c", "#6a5648", "#6d7484", "#4c5058")]


def skin_over(p, axis_):
    """The sheet through rings of points `p` (along, round, xyz), its outside away from the points of its axis."""
    m, k = p.shape[:2]
    shape = grid(lambda a, b: (p[..., 0], p[..., 1], p[..., 2]), np.arange(m), np.arange(k))
    return toward(shape, lambda q: q - np.repeat(axis_, k, 0))


def limb(points, radii, sides=12, steps=16):
    """A round limb along a bent line, its joints rounded and its ends closed."""
    q, r = np.asarray(points, float), np.asarray(radii, float)
    along = np.linspace(0, len(q) - 1, steps)
    c, w = (np.column_stack([np.interp(along, np.arange(len(q)), a) for a in b.reshape(len(q), -1).T]) for b in (q, r))
    for _ in range(2):
        c[1:-1] = (c[:-2] + 2 * c[1:-1] + c[2:]) / 4
    d = np.gradient(c, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    u = np.cross(d, (0.0, 1.0, 0.0))
    u /= np.linalg.norm(u, axis=1)[:, None]
    v = np.cross(d, u)
    c, u, v, w = np.vstack([c[:1], c, c[-1:]]), np.vstack([u[:1], u, u[-1:]]), np.vstack([v[:1], v, v[-1:]]), np.vstack([[[0]], w, [[0]]])
    a = np.linspace(0, 2 * math.pi, sides + 1)[None, :, None]
    return skin_over(c[:, None] + w[:, None] * (np.cos(a) * u[:, None] + np.sin(a) * v[:, None]), c)


def egg(middle, axes, frame=np.eye(3), shaped=None, m=16, k=20):
    """A ball stretched along three axes, the rows of `frame`; `shaped` gives a factor for each direction (forward, side, up)."""
    a, b = np.meshgrid(np.linspace(-math.pi / 2, math.pi / 2, m), np.linspace(0, 2 * math.pi, k + 1), indexing="ij")
    way = np.stack([np.cos(a) * np.cos(b), np.cos(a) * np.sin(b), np.sin(a)], -1)
    size = 1.0 if shaped is None else shaped(way)[..., None]
    return skin_over(np.asarray(middle) + (way * size * np.asarray(axes)) @ frame, np.tile(np.asarray(middle, float), (m, 1)))


def reader(r, edge):
    """Somebody who sits facing +x, the table's edge at x = edge: what stays, and the head, by what it is made of; and the neck they join at."""
    lean, nod, style = r.uniform(0.12, 0.34), r.uniform(0.30, 0.60), int(r.integers(5))
    s = np.linspace(0, 1, 24)
    bend = lean * (0.4 + 1.1 * s)
    spine_ = np.array([-0.06, 0, 0.49]) + 0.56 * np.column_stack([np.cumsum(np.sin(bend)), 0 * s, np.cumsum(np.cos(bend))]) / len(s)
    build = r.uniform(0.92, 1.08)
    deep = np.interp(s, (0, 0.05, 0.25, 0.55, 0.80, 0.90, 1), (0, 0.105, 0.108, 0.115, 0.100, 0.076, 0.047)) * build
    wide = np.interp(s, (0, 0.05, 0.25, 0.55, 0.78, 0.86, 0.94, 1), (0, 0.155, 0.145, 0.170, 0.186, 0.165, 0.095, 0.052)) * build
    a = np.linspace(0, 2 * math.pi, 29)
    rings = spine_[:, None] + (deep[:, None] * np.cos(a))[..., None] * np.column_stack([np.cos(bend), 0 * s, -np.sin(bend)])[:, None]
    rings[..., 1] += wide[:, None] * np.sin(a)
    neck = spine_[-1]
    body = {"cloth": [skin_over(rings, spine_)], "trousers": [], "skin": []}
    tip = bend[-1] + nod  # how far the head is bowed over the book
    frame = np.array([(math.cos(tip), 0, -math.sin(tip)), (0, 1, 0), (math.sin(tip), 0, math.cos(tip))])
    middle = neck + np.array([0.055 * math.sin(bend[-1]), 0, 0.055]) + 0.095 * frame[2] + 0.012 * frame[0]
    head = {"skin": [limb([neck - (0, 0, 0.03), middle - 0.05 * frame[2]], (0.047, 0.043), 12, 6),
                     egg(middle, (0.094, 0.075, 0.115), frame, lambda w: 1 - 0.16 * smooth(0.0, -1.0, w[..., 2]) * (w[..., 0] < 2)),
                     egg(middle + 0.096 * frame[0] - 0.012 * frame[2], (0.019, 0.011, 0.021), frame, None, 7, 8)]}
    head["skin"] += [egg(middle + (0, q * 0.074, 0) - 0.012 * frame[2], (0.017, 0.009, 0.026), frame, None, 7, 8) for q in (-1, 1)]

    def covered(w):  # hair stands out over the skull, and lies under the skin where the face and the nape are
        face = smooth(0.10, 0.34, w[..., 0]) * smooth(0.66, 0.44, w[..., 2])
        return 1.10 - 0.36 * (1 - (1 - face) * (1 - smooth(-0.24, -0.50, w[..., 2])))

    head["hair"] = [egg(middle, (0.096, 0.078, 0.117), frame, covered, 26, 34)]
    if style in (1, 2):  # long hair, down the back
        head["hair"].append(egg(middle - 0.060 * frame[0] - 0.085 * frame[2], (0.052, 0.080, 0.135), frame, None, 12, 16))
    elif style == 3:  # a bun
        head["hair"].append(egg(middle - 0.108 * frame[0] + 0.045 * frame[2], (0.040, 0.042, 0.040), frame, None, 10, 12))
    rests = int(r.choice((-1, 0, 0, 1)))  # the side where the chin is in the hand
    for q in (-1, 1):
        shoulder = spine_[18] + (0, q * 0.150 * build, -0.012)
        if q == rests:
            elbow, hand = np.array([edge + 0.07, q * 0.15, TOP + 0.045]), middle + 0.045 * frame[0] - 0.112 * frame[2] + (0, q * 0.040, 0)
        else:
            hand = np.array([edge + r.uniform(0.10, 0.17), q * r.uniform(0.09, 0.16), TOP + 0.030])
            d = hand - shoulder
            if np.linalg.norm(d) > 0.50:
                hand = shoulder + d * 0.50 / np.linalg.norm(d)
                hand[2] = TOP + 0.030
                d = hand - shoulder
            pole = np.array([-0.35, 0.85 * q, -0.30])
            pole -= d * (pole @ d) / (d @ d)
            elbow = (shoulder + hand) / 2 + pole / np.linalg.norm(pole) * math.sqrt(max(0.0009, 0.27**2 - d @ d / 4))
        wrist = hand - 0.035 * (hand - elbow) / np.linalg.norm(hand - elbow)
        body["cloth"].append(limb([shoulder, elbow, wrist], (0.056, 0.043, 0.030), 12, 17))
        body["skin"].append(egg(hand, (0.043, 0.030, 0.018) if q != rests else (0.026, 0.024, 0.040), np.eye(3), None, 9, 12))
        body["trousers"].append(limb([(0.0, q * 0.085, 0.520), (0.40, q * 0.105, 0.525), (0.36, q * 0.105, 0.08)], (0.080, 0.056, 0.042), 12, 17))
        body["trousers"].append(egg((0.405, q * 0.105, 0.040), (0.120, 0.045, 0.040), np.eye(3), None, 8, 12))
    return body, head, neck


BOOK_GLOW = np.array([(x, y, 0.02) for x, y in ((0.18, -0.22), (0.18, 0.22), (0.42, -0.10), (0.42, 0.10))])  # what a lit table and page throw up into a face
SLAB = [(np.array([-0.75, -9, -0.05]), np.array([0.75, 9, 0]))]
for k, ((i, at, turn, _), (there, wait, edge)) in enumerate(zip(seats, sits)):
    if not there:
        continue
    lamp = np.array([*LAMPS[i], TOP])
    side = np.sign(at[0] - lamp[0])
    for visit, (on, off) in enumerate(burns[i]):
        body, head, neck = reader(people, edge)
        hue = {"cloth": CLOTH[people.integers(len(CLOTH))], "trousers": TROUSERS[people.integers(len(TROUSERS))], "skin": SKIN[people.integers(len(SKIN))], "hair": HAIR[people.integers(len(HAIR))]}
        here = eased(between(on - wait - 0.35, off + wait + 0.05, 0.45, 0.45))  # on the chair once it stands out, and gone before it goes in
        seen = X.where(here > 0, 1, 0)
        beat, start = people.uniform(1.4, 2.3), people.uniform(0, 6)
        shift = 0.012 * X.sin(0.6 * beat * t + start)  # nobody sits quite still
        look = math.radians(6) * X.sin(beat * t + start) + math.radians(5) * X.sin(0.43 * beat * t + 2 * start)
        for part, pivot, stuff in (("body", np.zeros(3), body), ("head", neck, head)):
            pivot = moved((pivot[None], None, pivot[None], None), at, turn)[0][0]
            place = (pivot[0] - side * shift, pivot[1], pivot[2])
            for name, shapes in stuff.items():
                p, tri, n, _ = moved(join(shapes), at, turn)
                warm, sky = bake(p, n, False)
                near = near_light(p - lamp, n, SLAB) + 0.13 * from_points(p - lamp, n, BOOK_GLOW * (side, 1, 1), SLAB, lambda d: np.maximum(d[..., 2], 0))
                key = f"reader {k}.{visit} {part} {name}"
                made_ = [surface(key, p - pivot, tri, warm, sky, hue[name]), surface(key + " mirrored", (p - pivot) * (1, 1, -1), tri[:, ::-1], warm, sky, hue[name])]
                for s, z in zip(made_, (1, -1)):
                    s.translation, s.opacity, s.visible = (place[0], place[1], z * place[2]), here, seen
                nodes += made_
                made_.append(film(key + " lit", (p - pivot + 0.0008 * n, tri, n, None), near, hue[name] * WARM, burning(i) * here, seen, place))
                if part == "head":
                    for s in made_:
                        s.rotation = (0, 0, X.sin(look / 2), X.cos(look / 2))


# ================================================================ the book, which is read from its first page to its last
PW, PH, THICK, BOARD = 0.168, 0.245, 0.030, 0.0035
at_book = np.array([*LAMPS[HERO], TOP]) + BOOK_AT


def words(rows, top, left=0.13, right=0.90, size=0.0036, seed=0, gap=0.0098, last=0.5):
    """Lines of print, as (s0, v0, s1, v1) on the page."""
    r, out = np.random.default_rng(seed), []
    for i in range(rows):
        x, end = left + (0.035 if i == 0 else 0), right if i < rows - 1 else left + (right - left) * last
        while x < end - 0.02:
            w = min(r.choice((0.025, 0.04, 0.055, 0.07, 0.09, 0.11)), end - x)
            out.append((x, top - i * gap, x + w, top - i * gap + size))
            x += w + 0.016
    return [("ink", np.array([(a, b), (c, b), (c, d), (a, d)]), [(0, 1, 2), (0, 2, 3)]) for a, b, c, d in out]


def stroke(points, wide, colour="ink", close=False):
    """A pen's line through points of the page, in metres from its fold and its middle."""
    q = np.asarray(points, float)
    if len(q) < 6:  # a straight line bends with its page
        q = np.column_stack([np.interp(np.linspace(0, len(q) - 1, 17), np.arange(len(q)), c) for c in q.T])
    d = np.gradient(q, axis=0) if not close else np.roll(q, -1, 0) - np.roll(q, 1, 0)
    e = np.column_stack([-d[:, 1], d[:, 0]]) / np.linalg.norm(d, axis=1)[:, None] * wide / 2
    m = len(q)
    k = np.arange(m if close else m - 1)
    k1 = (k + 1) % m
    return colour, np.vstack([q - e, q + e]) / (PW, 1), np.vstack([np.stack([k, k1, m + k1], 1), np.stack([k, m + k1, m + k], 1)])


def disc(x, y, r, colour="ink", a0=0.0, a1=2 * math.pi, m=28, rings=4):
    a, q = np.linspace(a0, a1, m + 1), np.linspace(0, r, rings + 1)
    return colour, np.column_stack([(x + np.outer(q, np.cos(a))).reshape(-1), (y + np.outer(q, np.sin(a))).reshape(-1)]) / (PW, 1), lattice(rings + 1, m + 1)


def slab(x0, y0, x1, y1, colour):
    a, b = np.meshgrid(np.linspace(x0, x1, 8), (y0, y1), indexing="ij")
    return colour, np.column_stack([a.reshape(-1), b.reshape(-1)]) / (PW, 1), lattice(8, 2)


def circle(x, y, r, wide, colour="ink", a0=0.0, a1=2 * math.pi, m=48):
    a = np.linspace(a0, a1, m, endpoint=a1 - a0 < 6.28)
    return stroke(np.column_stack([x + r * np.cos(a), y + r * np.sin(a)]), wide, colour, a1 - a0 > 6.28)


def phase(x, y, r, k):
    """The moon on day k of 8, its dark part inked."""
    f = math.cos(2 * math.pi * k / 8)  # +1 new, -1 full
    a = np.linspace(-math.pi / 2, math.pi / 2, 17)
    s = 1 if k <= 4 else -1  # which side is dark: first the left, then the right
    outer, inner = np.column_stack([-s * r * np.cos(a), r * np.sin(a)]), np.column_stack([s * f * r * np.cos(a), r * np.sin(a)])
    m, i = len(a), np.arange(len(a) - 1)
    tri = np.vstack([np.stack([i, i + 1, m + i + 1], 1), np.stack([i, m + i + 1, m + i], 1)])
    return [disc(x, y, r, "accent"), ("ink", (np.vstack([outer, inner]) + (x, y)) / (PW, 1), tri), circle(x, y, r, 0.0009)]


def rays(x, y, r0, r1, m, a0, a1, wide, colour):
    return [
        stroke([(x + q * np.cos(a), y + q * np.sin(a)) for q in np.linspace(r0, r1 * (1 if i % 2 else 0.8), 4)], wide, colour)
        for i, a in enumerate(np.linspace(a0, a1, m))
    ]


mid = PW * 0.515
PAGES = {
    "blank": [],
    "moon": [
        disc(mid, 0.0, 0.036, "page"),
        *rays(mid, 0.0, 0.043, 0.062, 28, 0, 2 * math.pi * 27 / 28, 0.0011, "page"),
        *(
            disc(mid + x, z, r, "lining")
            for x, z, r in ((-0.012, 0.012, 0.008), (0.010, 0.008, 0.0055), (-0.004, -0.015, 0.0065), (0.015, -0.010, 0.004), (-0.018, -0.006, 0.0045))
        ),
        circle(mid, 0.0, 0.068, 0.0011, "page"),
        circle(mid, 0.0, 0.0705, 0.0006, "page"),
    ],
    "title": [
        stroke([(mid - 0.045, 0.062), (mid, 0.062), (mid + 0.045, 0.062)], 0.0075),
        stroke([(mid - 0.055, 0.045), (mid, 0.045), (mid + 0.055, 0.045)], 0.0075),
        stroke([(mid - 0.02, 0.026), (mid, 0.026), (mid + 0.02, 0.026)], 0.0030),
        circle(mid, -0.030, 0.021, 0.0010, "accent", 0, math.pi),
        circle(mid, -0.030, 0.012, 0.0008, "accent", 0, math.pi),
        *rays(mid, -0.030, 0.012, 0.026, 9, 0, math.pi, 0.0008, "accent"),
        stroke([(mid - 0.024, -0.030), (mid, -0.030), (mid + 0.024, -0.030)], 0.0010, "accent"),
        stroke([(mid - 0.025, -0.092), (mid, -0.092), (mid + 0.025, -0.092)], 0.0028),
    ],
    "text a": [stroke([(0.028, 0.096), (0.050, 0.096), (0.078, 0.096)], 0.0050), *words(9, 0.076, seed=5), *words(8, -0.020, seed=6)],
    "phases": [
        *(
            piece
            for k in range(9)
            for piece in phase(
                mid + 0.056 * math.cos(math.pi * (1 - k / 8)),
                -0.005 + 0.066 * math.sin(math.pi * (1 - k / 8)),
                0.0088 + 0.0032 * math.sin(math.pi * k / 8),
                k % 8 if k < 8 else 0,
            )
        ),
        circle(mid, -0.005, 0.040, 0.0006, "ink", 0, math.pi),
        stroke([(mid - 0.066, -0.022), (mid, -0.022), (mid + 0.066, -0.022)], 0.0010),
        disc(mid, -0.005, 0.0065, "ink", 0, math.pi),
        *words(6, -0.045, seed=8),
    ],
    "sky": [
        *(
            disc(0.030 + 0.108 * x, -0.03 + 0.13 * y, r, "ink")
            for x, y, r in (
                (0.05, 0.30, 0.0026),
                (0.27, 0.47, 0.0022),
                (0.44, 0.55, 0.0024),
                (0.62, 0.52, 0.0022),
                (0.70, 0.20, 0.0025),
                (0.97, 0.24, 0.0024),
                (1.0, 0.60, 0.0030),
                (0.2, 0.85, 0.0012),
                (0.45, 0.95, 0.0014),
                (0.8, 0.9, 0.0012),
                (0.35, 0.12, 0.0012),
                (0.12, 0.62, 0.0010),
            )
        ),
        *(
            stroke(
                [(0.030 + 0.108 * a, -0.03 + 0.13 * b), (0.030 + 0.108 * (a + c) / 2, -0.03 + 0.13 * (b + d) / 2), (0.030 + 0.108 * c, -0.03 + 0.13 * d)],
                0.0006,
                "accent",
            )
            for (a, b), (c, d) in (
                ((0.05, 0.30), (0.27, 0.47)),
                ((0.27, 0.47), (0.44, 0.55)),
                ((0.44, 0.55), (0.62, 0.52)),
                ((0.62, 0.52), (0.70, 0.20)),
                ((0.70, 0.20), (0.97, 0.24)),
                ((0.97, 0.24), (1.0, 0.60)),
                ((1.0, 0.60), (0.62, 0.52)),
            )
        ),
        *words(5, -0.058, seed=9),
    ],
    "text b": [slab(0.022, 0.0750, 0.040, 0.0981, "accent"), *words(3, 0.0945, 0.27, seed=11, last=1.0), *words(16, 0.065, seed=12)],
    "text c": [*words(12, 0.098, seed=14), *words(8, -0.030, seed=15, last=0.35)],
    "sunrise": [
        disc(mid, 0.004, 0.024, "accent", 0, math.pi),
        circle(mid, 0.004, 0.024, 0.0011, "ink", 0, math.pi),
        *rays(mid, 0.004, 0.031, 0.060, 15, 0, math.pi, 0.0010, "ink"),
        stroke([(mid - 0.066, 0.002), (mid, 0.002), (mid + 0.066, 0.002)], 0.0013),
        *(stroke([(mid - w, 0.002 - d), (mid, 0.002 - d), (mid + w, 0.002 - d)], 0.0008) for w, d in ((0.050, 0.007), (0.034, 0.0135), (0.018, 0.020))),
        *words(3, -0.060, 0.2, 0.83, seed=17, last=0.45),
    ],
}
S = np.concatenate([np.linspace(0, 0.12, 7)[:-1], np.linspace(0.12, 1, 17)])


def lying(side, thick):
    """The top page of a block of pages `thick` high that lies open: its section, from the fold outwards."""
    x = side * PW * S * (1 - 0.02 * np.sin(math.pi * S))
    return np.column_stack(
        [x, BOARD + 0.0008 + thick * (1 - np.exp(-S / 0.055)) + 0.0065 * np.sin(math.pi * np.minimum(1, S * 1.02)) ** 1.3 * (0.35 + 0.65 * thick / THICK)]
    )


def turning(right, left, tau):
    """A sheet on its way from the one section to the other, its free edge ahead."""
    u = smooth(0, 1, np.clip(tau * 1.45 - 0.45 * (1 - S), 0, 1))[1:]
    a, b = (np.unwrap(np.arctan2(*np.diff(c, axis=0).T[::-1])) for c in (right, left))
    b = np.where(b < 0, b + 2 * math.pi, b)
    q = a + (b - a) * u
    step = np.linalg.norm(np.diff(right, axis=0), axis=1)
    p = np.vstack([(0, 0), np.cumsum(np.column_stack([step * np.cos(q), step * np.sin(q)]), 0)])
    return p + right[0] * (1 - tau) + left[0] * tau + (0, 0.0014)  # clear of the print under it


def page_side(section, up, content):
    """One side of a sheet with its print; `up`: the side whose fold is on the left, a right-hand page."""
    v = np.linspace(-PH / 2, PH / 2, 9)
    x, z = section.T
    paper = grid(lambda i, v: (np.interp(i, np.arange(len(S)), x), v, np.interp(i, np.arange(len(S)), z)), np.arange(len(S), dtype=float), v, 1.0)
    d = np.gradient(section, axis=0)
    n2 = np.column_stack([-d[:, 1], d[:, 0]]) / np.linalg.norm(d, axis=1)[:, None] * (1 if up else -1)
    flip = np.einsum("ij,ij->", paper[2][:, [0, 2]], np.repeat(n2, len(v), 0)) < 0
    out = [("page", back(paper) if flip else paper)]
    for colour, q, tri in content:
        s, y = q.T
        at, nn = np.column_stack([np.interp(s, S, x), np.interp(s, S, z)]), np.column_stack([np.interp(s, S, n2[:, 0]), np.interp(s, S, n2[:, 1])])
        at = at + nn * (0.00045 if colour == "accent" else 0.0007)  # ink lies over colour
        p, n = np.column_stack([at[:, 0], y, at[:, 1]]), np.column_stack([nn[:, 0], 0 * y, nn[:, 1]])
        tri = np.asarray(tri)
        face = np.cross(p[tri[:, 1]] - p[tri[:, 0]], p[tri[:, 2]] - p[tri[:, 0]])
        tri = np.where((np.einsum("ij,ij->i", face, n[tri[:, 0]]) < 0)[:, None], tri[:, ::-1], tri)
        out.append((colour, (p, tri, n, np.ones(len(p)))))
    return out


def mirrored(content):
    """The print of a left-hand page: its lines run towards the fold."""
    return [(c, np.column_stack([1.03 - np.asarray(q)[:, 0], np.asarray(q)[:, 1]]), t) for c, q, t in content]


def block(side, thick):
    """The cut edges of the pages that lie on one side, with a hint of the sheets."""
    if thick < 0.0008:
        return []
    c = lying(side, thick)
    out = []
    for y, face in ((-PH / 2, viewer), (PH / 2, lambda p: -viewer(p))):
        e = grid(
            lambda i, q: (np.interp(i, np.arange(len(S)), c[:, 0]), y + 0 * i, BOARD + q * (np.interp(i, np.arange(len(S)), c[:, 1]) - BOARD)),
            np.arange(len(S), dtype=float),
            np.linspace(0, 1, 8),
        )
        e = (*e[:3], np.tile([0.62, 0.86, 0.66, 0.84, 0.70, 0.86, 0.70, 0.9], len(S)))
        out.append(("page", toward(e, face)))
    e = grid(lambda y, q: (c[-1, 0] + 0 * y, y, BOARD + q * (c[-1, 1] - BOARD)), np.linspace(-PH / 2, PH / 2, 9), np.linspace(0, 1, 8))
    out.append(("page", toward((*e[:3], np.tile([0.62, 0.86, 0.66, 0.84, 0.70, 0.86, 0.70, 0.9], 9)), lambda p: np.tile((side, 0, 0), (len(p), 1)))))
    return out


BW, BH = PW + 0.007, PH + 0.012


def board(angle, hinge, front):
    """A cover board at `angle` from the right (0) over the top to the left (pi), its hinge at (x, z). `front`: with the emblem on its outer side."""
    c, s_ = math.cos(angle), math.sin(angle)
    turn = lambda p: np.column_stack([hinge[0] + p[:, 0] * c - p[:, 2] * s_, p[:, 1], hinge[1] + p[:, 0] * s_ + p[:, 2] * c])  # noqa: E731
    spin = lambda n: np.column_stack([n[:, 0] * c - n[:, 2] * s_, n[:, 1], n[:, 0] * s_ + n[:, 2] * c])  # noqa: E731
    out_side, inner = "Z", "z"  # as it lies on the closed book, its outside is up
    parts = [
        ("blue cloth", box((0, -BH / 2, 0), (BW, BH / 2, BOARD), (0.03, 0.03), "xXyY" + (out_side if front else inner))),
        ("lining", box((0.002, -PH / 2, 0), (BW - 0.006, PH / 2, BOARD), (0.03, 0.03), inner if front else out_side)),
    ]
    if front:
        x, r, lift = BW * 0.52, 0.046, BOARD + 0.0005
        gold = [
            circle(x, -0.022, r, 0.0016, "leaf", 0, math.pi),
            circle(x, -0.022, r + 0.006, 0.0008, "leaf", 0, math.pi),
            circle(x, -0.022, 0.015, 0.0013, "leaf", 0, math.pi),
            stroke([(x - r - 0.008, -0.022), (x, -0.022), (x + r + 0.008, -0.022)], 0.0016, "leaf"),
            *[
                stroke([(x + q * math.cos(a), -0.022 + q * math.sin(a)) for q in np.linspace(0.015, r, 4)], 0.0011, "leaf")
                for a in np.arange(1, 8) * math.pi / 8
            ],
            *[
                stroke(np.array(e) / 1.0, 0.0011, "leaf")
                for e in (
                    [(0.016, -PH / 2 + 0.008), (x, -PH / 2 + 0.008), (BW - 0.010, -PH / 2 + 0.008)],
                    [(0.016, PH / 2 - 0.008), (x, PH / 2 - 0.008), (BW - 0.010, PH / 2 - 0.008)],
                    [(0.016, -PH / 2 + 0.008), (0.016, 0), (0.016, PH / 2 - 0.008)],
                    [(BW - 0.010, -PH / 2 + 0.008), (BW - 0.010, 0), (BW - 0.010, PH / 2 - 0.008)],
                )
            ],
        ]
        for up, prints in ((True, gold), (False, mirrored(PAGES["moon"]))):  # the emblem outside, the frontispiece inside
            for colour, q, tri in prints:
                p = np.column_stack([q[:, 0] * PW, q[:, 1], np.full(len(q), lift if up else -0.0008 if colour == "lining" else -0.0005)])
                face = np.cross(p[tri[:, 1]] - p[tri[:, 0]], p[tri[:, 2]] - p[tri[:, 0]])
                tri = np.where((face[:, 2:] < 0) == up, np.asarray(tri)[:, ::-1], tri)
                parts.append((colour, (p, tri, np.tile((0.0, 0, 1.0 if up else -1.0), (len(p), 1)), np.ones(len(p)))))
    return [(c_, (turn(q[0]), q[1], spin(q[2]), q[3])) for c_, q in parts]


def spine(z0, z1, x):
    return [("blue cloth", box((x - 0.004, -BH / 2, z0), (x, BH / 2, z1), 0.03, "xyYZ"))]


COLOURS["lining"] = lin("#a9583a")


def closed(front):
    """The book shut: its spine at x = 0, and the pages to the right of it (before) or to the left (after)."""
    side = 1 if front else -1
    lo, hi = sorted((0, side * PW))
    q = box((lo, -PH / 2, BOARD), (hi, PH / 2, BOARD + THICK), (0.03, 0.0042), "XyYx")
    pages = ("page", (q[0], q[1], q[2], 0.72 + 0.18 * (np.round((q[0][:, 2] - BOARD) / 0.0042).astype(int) % 2)))
    if front:
        return (
            board(0, (0, BOARD + THICK), True)
            + [pages, ("blue cloth", box((0, -BH / 2, 0), (BW, BH / 2, BOARD), 0.03, "xXyY"))]
            + spine(0, 2 * BOARD + THICK, 0)
        )
    p = [(c, moved(s, (0, 0, 0))) for c, s in board(math.pi, (0, 2 * BOARD + THICK), False)]
    return p + [
        pages,
        ("blue cloth", box((-BW, -BH / 2, 0), (0, BH / 2, BOARD), 0.03, "xXyY")),
        ("blue cloth", box((0, -BH / 2, 0), (0.004, BH / 2, 2 * BOARD + THICK), 0.03, "XyYZ")),
    ]


def show(name, parts, start, end, burning_=True, shift=0.0):
    """The book as it is from one moment to another. Between two moves the first lamp's light is a film, which can go on and off;
    in a move, whose every frame is a mesh of its own, it is in the mesh."""
    by = defaultdict(list)
    for c, s in parts:
        by[c].append(s)
    seen = X.where(X.logical_and(t >= start - 1e-6, t < end - 1e-6), 1, 0)
    for c, shapes in by.items():
        p, tri, n, shade = join(shapes)
        q = p + BOOK_AT + (shift, 0, 0)
        near = near_light(q, n, hero_stands, ACROSS) * shade
        warm, sky = 0.05 * shade, sky_on_page(q, n) * shade
        if burning_:
            most = 4.0
            s = surface(f"{name} {c}", p, tri, -near / most, sky / most, COLOURS[c] * most)
        else:
            s = surface(f"{name} {c}", p, tri, warm, sky, COLOURS[c])
            film(f"{name} {c} lit", (p + 0.0002 * n, tri, n, shade), near, COLOURS[c] * WARM, burning(HERO), seen, tuple(at_book + (shift, 0, 0)))
        s.translation, s.visible = tuple(at_book + (shift, 0, 0)), seen
        nodes.append(s)


def sky_on_page(q, n):
    """The window's light at the first place: it changes little from point to point, and so is taken by the slope alone."""
    d = np.array([0.0, END - LAMPS[HERO][1], SILL + 2 - TOP])
    d /= np.linalg.norm(d)
    return 0.04 + 0.36 * np.maximum(n @ d, 0) + 0.05 * np.maximum(n[:, 2], 0)


OPEN, TURNS, LAST, CLOSE = (3.0, 4.5), (6.0, 8.6), 45.0, (46.9, 48.3)
PAGE_TIME = 1.1
MIDNIGHT = 27.0  # by then its pages have gone over to the left


def leaf_left(name, thick):
    return page_side(lying(-1, thick), False, mirrored(PAGES[name])) + block(-1, thick)


def leaf_right(name, thick):
    return page_side(lying(1, thick), True, PAGES[name]) + block(1, thick)


# what lies on the left and on the right, from one page to the next; most of the pages turn while nobody looks
most, few = THICK - 0.0012, 0.0012
under = [("blue cloth", box((-BW, -BH / 2, 0), (BW, BH / 2, BOARD), (0.03, 0.03), "xXyY"))]
floor_l, floor_r = board(math.pi, (0, BOARD), True), [("blue cloth", box((0, -BH / 2, 0), (BW, BH / 2, BOARD), 0.03, "xXyY"))]
last_board = [("lining", box((0.002, -PH / 2, 0), (BW - 0.006, PH / 2, BOARD), (0.03, 0.03), "Z")), *floor_r]
READ = [  # from, left, right
    (OPEN[1], floor_l, leaf_right("title", most) + floor_r),
    (TURNS[0], floor_l, leaf_right("phases", most) + floor_r),
    (TURNS[0] + PAGE_TIME, leaf_left("text a", few) + under, leaf_right("phases", most)),
    (TURNS[1], leaf_left("text a", few) + under, leaf_right("text b", most)),
    (TURNS[1] + PAGE_TIME, leaf_left("sky", few) + under, leaf_right("text b", most)),
    (MIDNIGHT, leaf_left("text c", most) + under, leaf_right("sunrise", few)),
    (LAST, leaf_left("text c", most) + under, last_board),
    (LAST + PAGE_TIME, leaf_left("blank", most) + under, last_board),
]
show("shut", closed(True), 0, OPEN[0], False, -PW / 2)
for k, (start, left, right) in enumerate(READ):
    show(f"read{k}", left + right, start, READ[k + 1][0] if k + 1 < len(READ) else CLOSE[0], False)
for name, start, front, behind, tl, tr in (
    ("first", TURNS[0], "title", "text a", few, most),
    ("second", TURNS[1], "phases", "sky", few, most),
    ("last", LAST, "sunrise", "blank", most, few),
):
    for f in range(round(start * 60), round((start + PAGE_TIME) * 60)):
        tau = (f / 60 - start) / PAGE_TIME
        section = turning(lying(1, tr), lying(-1, tl), 0.35 * tau + 0.65 * smooth(0, 1, tau))
        show(f"{name} page {f}", page_side(section, True, PAGES[front]) + page_side(section, False, mirrored(PAGES[behind])), f / 60, (f + 1) / 60)
for (start, end), first in ((OPEN, True), (CLOSE, False)):  # a cover goes over: the front one from right to left, and in the end the back one
    side = 1 if first else -1
    for f in range(round(start * 60), round(end * 60)):
        u = smooth(start, end, f / 60)
        flat_page = np.column_stack([side * PW * S, np.full(len(S), BOARD + THICK + 0.0002)])
        height = (BOARD + THICK) * (1 - smooth(0.15, 1.0, u)) if first else (2 * BOARD + THICK) * smooth(0.0, 0.85, u)
        shut_ = 1 - u if first else u
        section = flat_page * shut_ + lying(side, most) * (1 - shut_)
        lo, hi = sorted((0, side * BW))
        parts = (
            board(math.pi * u, (0.0, height + (BOARD if first else 0) * u), first)
            + page_side(section, first, PAGES["title"] if first else [])
            + block(side, most)
        )
        parts += [
            ("blue cloth", box((lo, -BH / 2, 0), (hi, BH / 2, BOARD), 0.03, "xXyY")),
            ("blue cloth", box((-0.004 if first else 0, -BH / 2, 0), (0 if first else 0.004, BH / 2, max(height, BOARD) + BOARD * first), 0.03, "xXyYZ")),
        ]
        show(f"cover {f}", parts, f / 60, (f + 1) / 60, True, -side * PW / 2 * shut_)
show("shut again", closed(False), CLOSE[1], LENGTH + 1, False, PW / 2)

# the light of the first lamp on its table; under the book it is worked out for a dozen of its poses, each fading into the next
lamp_at = (*LAMPS[HERO], TOP)
UNDER = (-0.52, 0.52, TABLES[0.0][1] - LAMPS[HERO][1], -0.21)  # that part of the table: x and y from the lamp


def standing(angle, front, shift):
    """The book as boxes: the pages, and a board at `angle`."""
    u = angle / math.pi
    lo, hi = (0, PW) if front else (-PW, 0)
    out = [((lo, -PH / 2, 0), (hi, PH / 2, BOARD + THICK * 0.93))]
    hinge = (BOARD + THICK) * (1 - smooth(0.15, 1.0, u)) if front else (2 * BOARD + THICK) * smooth(0.0, 0.85, u)
    for k in range(40):
        a, b = np.array([math.cos(angle), math.sin(angle)]) * BW * k / 40, np.array([math.cos(angle), math.sin(angle)]) * BW * (k + 1) / 40
        out.append(((min(a[0], b[0]) - 0.001, -BH / 2, hinge + min(a[1], b[1])), (max(a[0], b[0]) + 0.001, BH / 2, hinge + max(a[1], b[1]) + 0.003)))
    return [(np.array(lo) + BOOK_AT + (shift, 0, 0), np.array(hi) + BOOK_AT + (shift, 0, 0)) for lo, hi in out]


POSES = 20
whole = films_of("first", hero_parts, hero_stands, 0.75, TABLES[0.0][1] - LAMPS[HERO][1], 1.7, ACROSS, (0.015, 0.015))
for c, shape, light, colour in whole:
    if c != "table":
        film(f"first {c}", shape, light, colour, burning(HERO), None, lamp_at)
x0, x1, y0, y1 = UNDER
around = [
    sheet((a, c, 0.0012), (b - a, 0, 0), (0, d - c, 0), (0.0130, 0.0135))
    for a, b, c, d in ((-0.75, x0, y0, y1), (x1, 0.75, y0, y1), (-0.75, x0, y1, 1.7), (x0, x1, y1, 1.7), (x1, 0.75, y1, 1.7))
]
p, tri, n, shade = grained(join(around))
film("first table", (p, tri, n, shade), near_light(p, n, hero_stands, ACROSS) * shade, COLOURS["table"] * WARM, burning(HERO), None, lamp_at)
p, tri, n, shade = grained(sheet((x0, y0, 0.0012), (x1 - x0, 0, 0), (0, y1 - y0, 0), (0.0080, 0.0080)))
for name, (a, b), front, shift in (("opens", OPEN, True, lambda u: -PW / 2 * (1 - u)), ("closes", CLOSE, False, lambda u: PW / 2 * u)):
    for k in range(POSES + 1):
        v = k / POSES  # the share of the move's time
        u = float(smooth(0, 1, v))
        step = (b - a) / POSES
        come = (t - (a + step * (k - 1))) / step if k else X.const(1.0) if front else (t - MIDNIGHT) / 0.02
        go = ((a + step * (k + 1)) - t) / step if k < POSES else ((MIDNIGHT + 0.02 - t) / 0.02 if front else X.const(1.0))
        level = X.minimum(X.maximum(X.minimum(come, go), 0), 1)
        film(
            f"under the book as it {name} {k}",
            (p, tri, n, shade),
            near_light(p, n, hero_stands + standing(math.pi * u, front, shift(u)), ACROSS) * shade,
            COLOURS["table"] * WARM,
            burning(HERO) * level,
            X.where(level > 0, 1, 0),
            lamp_at,
        )
# somebody pulls its chain, which lights it, and in the end puts it out
p, tri, n, shade = moved(CHAIN, (0, 0, 0), math.pi / 2)
pulled = (*lamp_at[:2], lamp_at[2] - 0.022 * sum(eased(between(at - 0.22, at + 0.04, 0.20, 0.28)) for at in (ON, OFF)))
s = surface("chain", p, tri, 0.02 + 0 * shade, sky_on_page(p, n), COLOURS["brass"])
s.translation = pulled
nodes.append(s)
film("chain lit", (p + 0.0003 * n, tri, n, shade), 0.35 + 0.65 * np.maximum(-n[:, 1], 0), COLOURS["brass"] * WARM * 1.6, burning(HERO), None, pulled)
# while it is dark, the window shines along the top of its glass
p, tri, n, shade = moved(LAMP["glass"], (0, 0, 0), math.pi / 2)
over = np.arctan2(p[:, 1] / 1.12, np.maximum(p[:, 2] - RIM, 1e-6) / 1.02)
s = surface(
    "window on the glass",
    p + 0.0016 * n,
    tri,
    0 * shade,
    0.99 * np.exp(-(((over + 0.16) / 0.10) ** 2)) * np.clip(1.2 - (p[:, 0] / 0.125) ** 4, 0, 1),
    np.array([1.0, 1.0, 1.0]) * 0.10 / FILM,
    FILM,
)
s.translation = lamp_at
nodes.append(s)
# steam from the cup, in puffs that rise, widen and fade
a, r = np.linspace(0, 2 * math.pi, 25), np.linspace(0, 1, 9)
puff = toward(grid(lambda r, a: (r * np.cos(a), 0 * r, 1.7 * r * np.sin(a)), r, a), viewer)
thin = np.maximum(0, 1 - np.hypot(puff[0][:, 0], puff[0][:, 2] / 1.7) ** 2) ** 2
for k in range(14):
    age = X.mod(t / 3.6 + k / 14, 1.0)
    s = film(
        f"steam{k}",
        puff,
        thin,
        np.array([1.0, 0.80, 0.58]) * 0.042,
        burning(HERO) * X.sin(math.pi * age) * (1 - age),
        None,
        tuple(np.array(lamp_at) + CUP)
        + np.array([1, 0, 0]) * (0.010 * X.sin(7 * age + 0.9 * t + k) * age + 0.006 * math.sin(2.4 * k))
        + np.array([0, 0, 1]) * (0.055 + 0.17 * age),
    )
    s.scale = (0.008 + 0.022 * age,) * 3
for name, shape, light, colour in shade_films(False):
    film(f"first {name}", shape if name == "halo" else moved(shape, (0, 0, 0), math.pi / 2), light, colour, burning(HERO), None, lamp_at)

# ================================================================ the sky
FAR = 130.0
zenith = table_of(
    t, (0, 0.11, 0.16, 0.42), (9, 0.045, 0.075, 0.24), (16, 0.006, 0.013, 0.042), (41, 0.006, 0.013, 0.042), (47.5, 0.07, 0.12, 0.30), (54, 0.22, 0.36, 0.70)
)
low = table_of(
    t, (0, 0.75, 0.36, 0.30), (9, 0.30, 0.17, 0.24), (16, 0.022, 0.040, 0.090), (41, 0.022, 0.040, 0.090), (47.5, 0.34, 0.22, 0.28), (54, 1.0, 0.62, 0.48)
)
s = Surface(positions=[(-150, FAR, -30), (150, FAR, -30), (150, FAR, 150), (-150, FAR, 150)], indices=[(0, 1, 2), (0, 2, 3)], key="sky")
s.base_color, s.emission = (0, 0, 0), zenith
nodes.append(s)
g = sheet((-150, FAR - 1, -30), (300, 0, 0), (0, 0, 180), (100, 3))
film("horizon", g, np.exp(-np.maximum(g[0][:, 2] - 12, 0) / 14), low, 1.0)

night = table_of(t, (0, 0), (7, 0), (15, 1), (41, 1), (47, 0), (54, 0))[0]
dusk = table_of(t, (0, 1), (10, 0), (54, 0))[0]
dawn = table_of(t, (0, 0), (40, 0), (54, 1))[0]


def blot(at, wide, high, colour, level, key, power=2.0, y=FAR - 2, moves=None):
    """A soft patch of light in the sky."""
    a, r = np.linspace(0, 2 * math.pi, 49), np.linspace(0, 1, 17)
    g = grid(lambda r, a: (at[0] + wide * r * np.cos(a), y + 0 * r, at[1] + high * r * np.sin(a)), r, a)
    g = g if g[2][60, 1] < 0 else back(g)
    q = np.hypot((g[0][:, 0] - at[0]) / wide, (g[0][:, 2] - at[1]) / high)
    film(key, g, np.maximum(0, 1 - q * q) ** power, colour, level, None, moves)


blot((46, 10), 85, 42, (1.5, 0.55, 0.16), dusk, "after the sun")
blot((-46, 10), 95, 50, (1.9, 0.85, 0.36), dawn, "before the sun")
for k in range(3):  # the stars, in three lots that do not twinkle together
    points = []
    for _ in range(130):
        x, z = rng.uniform(-70, 70), 14 + 70 * rng.random() ** 1.3
        r = rng.uniform(0.07, 0.13) * (2.0 if rng.random() < 0.08 else 1)
        points.append(sheet((x - r, FAR - 3, z), (r, 0, -r), (r, 0, r), 9))
    p, tri, n, _ = join(points)
    s = Surface(positions=p, indices=tri, key=f"stars{k}")
    s.base_color, s.emission, s.opacity = (
        (0, 0, 0),
        tuple(c * night * (0.75 + 0.25 * X.sin(t * (2.1 + 0.7 * k) + 2 * k)) / 0.02 for c in (0.75, 0.85, 1.0)),
        0.02,
    )
    nodes.append(s)

# the moon, small in the great window: up on the left, over the middle at midnight, down on the right
RISE, SET = 10.5, 43.5
way = (t - RISE) / (SET - RISE)
moon_at = (-23 + 46 * way, FAR - 6, 20 + 11.5 * X.sin(math.pi * X.minimum(X.maximum(way, 0), 1)))
up = X.where(X.logical_and(t > RISE - 1, t < SET + 1), 1, 0)
a = np.linspace(0, 2 * math.pi, 65)
s = Surface(
    positions=np.vstack([(0, 0, 0), np.column_stack([2.7 * np.cos(a), 0 * a, 2.7 * np.sin(a)])]), indices=[(0, i, i + 1) for i in range(1, 65)], key="moon"
)
s.base_color, s.emission, s.translation, s.visible = (0, 0, 0), (4.6, 4.3, 3.6), moon_at, up
nodes.append(s)
seas = []
for x, z, r in (
    (-0.9, 0.9, 0.75),
    (0.1, 1.3, 0.5),
    (0.85, 0.75, 0.55),
    (-1.35, -0.1, 0.6),
    (-0.6, -0.1, 0.45),
    (1.2, 0.0, 0.42),
    (-0.7, -1.2, 0.35),
    (0.5, 0.2, 0.4),
):
    b = np.linspace(0, 2 * math.pi, 25)
    q = np.vstack([(x, -0.1, z), np.column_stack([x + r * np.cos(b), 0 * b - 0.1, z + r * 0.85 * np.sin(b)])])
    seas.append((q, np.array([(0, i, i + 1) for i in range(1, 25)]), q * 0, q[:, 0]))
p, tri, *_ = join(seas)
s = Surface(positions=p, indices=tri, key="seas of the moon")
s.base_color, s.emission, s.opacity, s.translation, s.visible = (0, 0, 0), (1.5, 1.5, 1.5), 0.4, moon_at, up
nodes.append(s)
for wide, colour, power in ((9, (0.55, 0.62, 0.75), 3), (34, (0.05, 0.075, 0.13), 2)):
    blot((0, 0), wide, wide, colour, up, f"glow of the moon {wide}", power, 1.0, moon_at)

# the town, whose windows go out in the night
roofs, lit = [], defaultdict(list)
for layer, (y, dark) in enumerate(((112, 1.0), (92, 0.45))):
    x = -48.0
    while x < 48:
        w, h = rng.uniform(4, 9), (16.0 if layer == 0 else 13.2) + rng.uniform(0, 3.6)
        roofs.append(sheet((x, y, -5), (w, 0, 0), (0, 0, h + 5), 90, dark))
        kind = rng.integers(3)
        if kind:
            q = np.array([(x - 0.2, y, h), (x + w + 0.2, y, h), (x + w / 2, y, h + (0.30 if kind == 1 else 0.55) * w)])
            roofs.append((q, np.array([(0, 1, 2)]), q * 0, np.full(3, dark)))
        cx = x + rng.uniform(0.2, 0.8) * w
        roofs.append(sheet((cx, y, h), (0.7, 0, 0), (0, 0, 2.6), 90, dark))
        for zz in np.arange(h - 1.4, 7, -1.7):
            for xx in np.arange(x + 0.8, x + w - 0.9, 1.35):
                if rng.random() < 0.30:
                    lit[int(rng.integers(6))].append(sheet((xx, y - 0.1, zz - 0.5), (0.5, 0, 0), (0, 0, 0.75), 9))
        x += w + rng.uniform(-0.6, 0.5)
q = np.array([(12, 100, 0), (15.4, 100, 0), (15.4, 100, 21), (12, 100, 21), (11.7, 100, 21), (15.7, 100, 21), (13.7, 100, 31)], float)
roofs.append((q, np.array([(0, 1, 2), (0, 2, 3), (4, 5, 6)]), q * 0, np.full(7, 0.7)))
p, tri, _, shade = join(roofs)
haze = table_of(t, (0, 0.055, 0.040, 0.060), (9, 0.024, 0.022, 0.040), (16, 0.0045, 0.008, 0.020), (42, 0.0045, 0.008, 0.020), (54, 0.16, 0.13, 0.16))
s = Surface(positions=p, indices=tri, key="town")
s.base_color, s.emission = (0, 0, 0), haze
nodes.append(s)
for k, shapes in lit.items():
    p, tri, *_ = join(shapes)
    s = Surface(positions=p, indices=tri, key=f"windows{k}")
    s.base_color, s.emission = (
        (0, 0, 0),
        tuple(
            c
            * table_of(
                t,
                (0, 0.25),
                (3 + k, 0.25),
                (5 + k, 1),
                (20 + 2.6 * k, 1),
                (20.4 + 2.6 * k, 0.02),
                (45, 0.02),
                (46 + k, 0.5 if k % 2 else 0.02),
                (54, 0.4 if k % 2 else 0.02),
            )[0]
            for c in (1.1, 0.62, 0.22)
        ),
    )
    nodes.append(s)

# ================================================================ moonlight in the room: the window's shape, on whatever the moon finds
LEAN, FALL = 0.48 * (1 - 2 * way), 1.12  # for each metre down: how far to the side, and how far into the room
moonlit = table_of(t, (0, 0), (13, 0), (18, 1), (36, 1), (41.5, 0), (54, 0))[0]
MOONLIGHT = np.array([0.30, 0.46, 0.85])
panes = [(0.36, INNER - 0.08, k * math.pi / 4 + 0.05, (k + 1) * math.pi / 4 - 0.05) for k in range(4)] + [
    (r0, r1, k * math.pi / 8 + d, (k + 1) * math.pi / 8 - d) for k in range(8) for r0, r1, d in ((INNER + 0.08, 3.45, 0.018), (3.54, WINDOW - 0.14, 0.011))
]


def patch(key, pane, floor, x0, x1, level, soft, colour, lean, fall, seen):
    """One pane's light on a level at height `floor`, between x0 and x1."""
    r0, r1, a0, a1 = pane

    def f(u, v):
        r, a = r0 + soft + (r1 - r0 - 2 * soft) * u, a0 + soft / 3 + (a1 - a0 - 2 * soft / 3) * v
        x, down = r * X.cos(a), SILL + r * X.sin(a) - floor
        return X.minimum(X.maximum(x + down * lean, x0), x1), END - down * fall, floor + 0.004

    s = Surface(f, samples=(9, 7), double_sided=True, key=key)
    s.base_color, s.emission, s.opacity = (0, 0, 0), tuple(c * level / FILM for c in colour), FILM
    s.visible = seen
    nodes.append(s)


sunlit = table_of(t, (0, 0), (47.5, 0), (53.2, 1), (54, 1))[0]
SUNLIGHT, SUN_LEAN, SUN_FALL = np.array([1.0, 0.60, 0.26]), 0.40, 1.02
SKY_LIGHTS = (
    ("moon", MOONLIGHT, moonlit, (0.042, 0.058, 0.0058), LEAN, FALL, X.where(moonlit > 0, 1, 0)),
    ("sun", SUNLIGHT, sunlit, (0.21, 0.27, 0.0270), SUN_LEAN, SUN_FALL, X.where(sunlit > 0, 1, 0)),
)
for name, colour, level, (on_floor, on_table, _), lean, fall, seen in SKY_LIGHTS:
    for k, pane in enumerate(panes):
        for j, soft in enumerate((-0.045, 0.045)):
            patch(f"{name} on floor {k}.{j}", pane, 0.0, -HALF, HALF, level * on_floor, soft, colour, lean, fall, seen)
            for x, (half, *_) in TABLES.items():
                patch(f"{name} on table {x} {k}.{j}", pane, TOP, x - half, x + half, level * on_table, soft, colour, lean, fall, seen)
# and in the dusty air on its way: slices through the light, each what falls through the window between one height and the next
SLICES, DEEPEST = 14, 11.0
THIN = DEEPEST / SLICES


def through(x, z, soft, bar=0.0):
    """The window seen from its middle: 1 in a pane, 0 outside and behind its bars, with a soft edge; the bars `bar` wider on each side."""
    r, a = np.hypot(x, z), np.arctan2(z, x)
    out = np.zeros_like(r)
    for r0, r1, a0, a1 in panes:
        side = soft / np.maximum(r, 0.3)
        a0, a1 = a0 + bar / np.maximum(r, 0.5), a1 - bar / np.maximum(r, 0.5)
        out = np.maximum(
            out,
            smooth(r0 - 0.2 * soft, r0 + soft, r)
            * smooth(r1 + 0.2 * soft, r1 - soft, r)
            * smooth(a0 - 0.2 * side, a0 + side, a)
            * smooth(a1 + 0.2 * side, a1 - side, a),
        )
    return out


beam = toward(grid(lambda x, z: (x, 0 * x, z), np.linspace(-WINDOW - 0.6, WINDOW + 0.6, 146), np.linspace(-THIN - 0.1, WINDOW, 77)), viewer)
for name, colour, level, (*_, in_air), lean, fall, seen in SKY_LIGHTS:
    x, z = beam[0][:, 0], beam[0][:, 2]
    still_lean, soft, bar = (0.40, 0.12, 0.13) if name == "sun" else (0.0, 0.30, 0.0)  # the moon's goes from side to side
    light = np.mean([through(x - u * THIN * still_lean, z + u * THIN, soft, bar) for u in np.linspace(0, 1, 9)], 0)
    for k in range(SLICES):
        down = THIN * (k + 0.2)
        ends = smooth(0.5, 2.6, SILL - down + z) * smooth(
            HALF - 0.2, HALF - 2.2, np.abs(x + down * still_lean)
        )  # it fades before the floor and the shelves, where a slice would show
        film(
            f"{name} in the air {k}",
            beam,
            light * ends,
            colour,
            level * in_air * (1 - 0.5 * k / SLICES),
            seen,
            (down * lean, END - down * fall, SILL - down),
            0.001,
        )

# ================================================================ the clock over the door
DIAL = (0.0, END - 0.03, 4.98)
turn_of = np.linspace(0, LENGTH, 541)
speed = smooth(3.0, 12.0, turn_of) * (1 - smooth(42.0, 52.0, turn_of)) + 0.004
hours = np.concatenate([[0], np.cumsum((speed[1:] + speed[:-1]) / 2)])
HOUR = 17.1 + 13.9 * X.sampled(X.SampledTable(0, LENGTH, hours / hours[-1]), t)


def ring(r0, r1, y=0.0, sides=72):
    a = np.linspace(0, 2 * math.pi, sides + 1)
    g = grid(lambda r, a: (r * np.cos(a), y + 0 * r, r * np.sin(a)), np.array([r0, r1]), a)
    return g if g[2][0, 1] + g[2][-1, 1] < 0 else back(g)


def flat(key, shape, emission, at=DIAL, visible=None):
    s = Surface(positions=shape[0], indices=shape[1], double_sided=True, key=key)
    s.base_color, s.emission, s.translation = (0, 0, 0), emission, at
    nodes.append(s)
    return s


glow = 0.45 + 0.55 * lamps_on
flat("dial", ring(0.0, 0.70), tuple(c * glow for c in (0.78, 0.60, 0.34)))
flat("rim", ring(0.70, 0.80, -0.03), tuple(c * glow for c in (0.20, 0.115, 0.035)))
flat("rim edge", ring(0.695, 0.715, -0.035), tuple(c * glow for c in (0.42, 0.26, 0.09)))
marks = []
for k in range(12):
    a, long, wide = k * math.pi / 6, 0.15 if k % 3 == 0 else 0.09, 0.024 if k % 3 == 0 else 0.014
    d, e = np.array([math.sin(a), 0, math.cos(a)]), np.array([math.cos(a), 0, -math.sin(a)])
    marks.append(sheet(d * (0.64 - long) - e * wide + (0, -0.01, 0), 2 * e * wide, d * long, 9))
flat("marks", join(marks), (0.012, 0.009, 0.008))
for name, long, tail, wide, y, angle in (("hour", 0.40, 0.09, 0.034, -0.015, HOUR * math.pi / 6), ("minute", 0.60, 0.12, 0.020, -0.02, HOUR * 2 * math.pi)):
    p = np.array([(-wide, y, -tail), (wide, y, -tail), (wide * 0.55, y, long), (-wide * 0.55, y, long)])
    flat(f"{name} hand", (p, np.array([(0, 1, 2), (0, 2, 3)])), (0.010, 0.007, 0.006)).rotation = (0, X.sin(angle / 2), 0, X.cos(angle / 2))
flat("pin", ring(0, 0.04, -0.025, 24), (0.010, 0.007, 0.006))

# ================================================================ the camera
KEYS = np.array(
    [  # time; the eye; the point it looks at; the height of its view in degrees
        (0.0, 0.10, 1.46, 1.55, 0.0, 2.60, 0.86, 38),
        (6.0, 0.02, 1.38, 1.58, 0.0, 2.62, 0.88, 38),
        (8.6, 0.0, 1.05, 1.70, 0.0, 2.9, 0.95, 39),
        (19.5, 0.0, -6.1, 4.70, 0.0, 14.0, 3.90, 46),
        (31.0, 0.0, -4.9, 4.85, 0.0, 14.0, 4.25, 46),
        (43.4, 0.0, 1.30, 1.58, 0.0, 2.62, 0.88, 39),
        (48.2, 0.0, 1.36, 1.55, 0.0, 2.62, 0.88, 39),
        (53.6, 0.0, -0.15, 1.70, 0.0, 12.0, 2.14, 53),
        (60.0, 0.0, -0.15, 1.70, 0.0, 12.0, 2.14, 53),
    ]
)
s_ = np.linspace(-3, LENGTH + 3, int((LENGTH + 6) * 60) + 1)
i = np.clip(np.searchsorted(KEYS[:, 0], s_, "right") - 1, 0, len(KEYS) - 2)
u = smooth(0, 1, (s_ - KEYS[i, 0]) / (KEYS[i + 1, 0] - KEYS[i, 0]))[:, None]
look = KEYS[:, 4:7] - KEYS[:, 1:4]
stands = np.column_stack([KEYS[:, 1:4], np.arctan2(look[:, 0], look[:, 1]), np.arctan2(look[:, 2], np.hypot(look[:, 0], look[:, 1])), np.radians(KEYS[:, 7])])
path = stands[i] * (1 - u) + stands[i + 1] * u
w = np.hanning(103)[1:-1]
path = np.column_stack([np.convolve(c, w / w.sum(), "same") for c in path.T])[180:-180]
x, y, z, yaw, tilt, view = (X.sampled(X.SampledTable(0, LENGTH, path), t, k) for k in range(6))
eye = Camera(key="camera")
eye.translation, eye.vertical_fov, eye.near = (x, y, z), view, 0.05
half, up_ = -yaw / 2, (math.pi / 2 + tilt) / 2
eye.rotation = (X.cos(half) * X.sin(up_), X.sin(half) * X.sin(up_), X.sin(half) * X.cos(up_), X.cos(half) * X.cos(up_))

scene = P.Scene(fps=60, background="#000000")
scene.add(*(P.Mobject(n) for n in (*nodes, *SUNS, eye)))
scene.timeline = P.Wait(LENGTH, key="length")

if __name__ == "__main__":
    P.run(scene)
