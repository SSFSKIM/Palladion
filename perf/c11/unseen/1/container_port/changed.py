"""A container port, told by one yellow box: ship, crane, carrier, yard crane, train.

    palladion preview scene.py --at 20

One unbroken shot. From straight above, a ship's deck is a mosaic; a crane takes one tile out of it.
The camera follows that box ashore, onto a driverless carrier, over the stacks and onto a train, draws
back until the whole port is the mosaic, then goes out with the train, the port falling behind.

The lamps are two directional ones, a low sun and the sky, and a little ambient light. The library draws no
shadows, so they are made here. What moves drops soft layered shapes on what lies under it. What stands
still has its shadow and its occlusion worked out at every vertex and written into that vertex's normal:
with the sun and the sky at right angles, a unit normal can be chosen that takes any wanted share of each.
That is worked out when the script runs, in a minute or so.

Metres; x along the quay, y inland, z up; the quay is at z = 0 and its edge at y = 0.
"""

import math
from collections import defaultdict

import numpy as np

import palladion as P
from palladion import Mobject, Scene, Wait
from palladion import expr as X
from palladion.core import Camera, Group, Light, Surface, Tracker

TAU = 2 * math.pi
rng = np.random.default_rng(20)

# ================================================================ time: every motion is a table of frames
FPS, LENGTH = 60, 60.0
N = int(LENGTH * FPS) + 1
T = np.arange(N) / FPS
now = X.time()


def ease(u):
    u = np.clip(u, 0, 1)
    return u**3 * (10 - 15 * u + 6 * u * u)


def moves(start, *legs):
    """A value that goes from `start` through each leg (from, to, value); legs may overlap."""
    out, at = np.full(N, float(start)), start
    for t0, t1, v in legs:
        out += (v - at) * ease((T - t0) / (t1 - t0))
        at = v
    return out


def cruise(t0, t1, length, up, down):
    """Distance run between t0 and t1 at a steady pace, after `up` and before `down` seconds of easing."""
    v = ease((T - t0) / up) * ease((t1 - T) / down)
    s = np.concatenate([[0], np.cumsum((v[1:] + v[:-1]) / 2)])
    return length * s / s[-1]


def tab(*channels):
    table = X.SampledTable(0, LENGTH, np.column_stack([np.broadcast_to(c, N) for c in channels]))
    return tuple(X.sampled(table, now, k) for k in range(len(channels)))


def soften(y, seconds):
    k = np.exp(-0.5 * (np.arange(-4 * seconds * FPS, 4 * seconds * FPS + 1) / (seconds * FPS)) ** 2)
    pad = len(k) // 2
    return np.convolve(np.pad(y, pad, mode="edge"), k / k.sum(), "valid")


# ================================================================ lamps, all in one place
def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


SUN_FROM, SUN_HEIGHT = math.radians(-125), math.radians(38)
SUN = np.array([math.cos(SUN_HEIGHT) * math.cos(SUN_FROM), math.cos(SUN_HEIGHT) * math.sin(SUN_FROM), math.sin(SUN_HEIGHT)])
SKY = np.array([-math.sin(SUN_HEIGHT) * math.cos(SUN_FROM), -math.sin(SUN_HEIGHT) * math.sin(SUN_FROM), math.cos(SUN_HEIGHT)])
SIDE = np.cross(SUN, SKY)
FALL = -SUN[:2] / SUN[2]  # how far a shadow runs for each metre of height


def facing(back, up=(0.0, 0.0, 1.0)):
    """The rotation (x, y, z, w) that turns local +z to `back`; rows of directions give rows."""
    b = np.atleast_2d(np.asarray(back, float))
    b = b / np.linalg.norm(b, axis=1)[:, None]
    r = np.cross(up, b)
    r /= np.linalg.norm(r, axis=1)[:, None]
    u = np.cross(b, r)
    w = np.sqrt(np.maximum(0, 1 + r[:, 0] + u[:, 1] + b[:, 2])) / 2
    x = np.copysign(np.sqrt(np.maximum(0, 1 + r[:, 0] - u[:, 1] - b[:, 2])) / 2, u[:, 2] - b[:, 1])
    y = np.copysign(np.sqrt(np.maximum(0, 1 - r[:, 0] + u[:, 1] - b[:, 2])) / 2, b[:, 0] - r[:, 2])
    z = np.copysign(np.sqrt(np.maximum(0, 1 - r[:, 0] - u[:, 1] + b[:, 2])) / 2, r[:, 1] - u[:, 0])
    return np.column_stack([x, y, z, w])


sun = Light(kind="directional", key="sun")
sun.rotation = tuple(facing(SUN)[0])
sun.color, sun.illuminance = (1.0, 0.82, 0.58), 6.2
sky = Light(kind="directional", key="sky")
sky.rotation = tuple(facing(SKY)[0])
sky.color, sky.illuminance = (0.48, 0.70, 1.0), 1.45
ambient = Light(kind="environment", key="ambient")
ambient.color, ambient.illuminance = (0.52, 0.66, 1.0), 0.34
HAZE = np.array([3.6, 1.75, 0.72])  # the light of the far air, as emission

# ================================================================ paints
PAINT = {
    # the boxes: cool and quiet, so that one yellow can carry the story
    "navy": "#1c3d63", "teal": "#14807f", "petrol": "#2a6f95", "slate": "#8298a6", "mist": "#cfdbdc", "cream": "#f2e4cb",
    "rust": "#a8412c", "hero": "#ffab00", "white": "#fbf6ec",
    # the machines
    "machine": "#e23a16", "house": "#f4ead9", "dark": "#26303c", "steel": "#8d979f", "tyre": "#1d232b", "glass": "#2b4a5e", "rope": "#39414b",
    # the ground
    "quay": "#c3b7a8", "line": "#f7efdf", "rail": "#5d5b60", "ballast": "#a1968c", "grass": "#8fae6b", "leaf": "#4f8a63", "leaf2": "#6fa163",
    "roof": "#ece2d2", "road": "#8b888c", "wall": "#cfc4b6", "hill": "#7f9c98",
    # the ship
    "hull": "#15324f", "boot": "#b8371f", "deck": "#7c8890",
    "water": "#12657a", "joint": "#a59a8d", "plate": "#77868c",
}
RICH = {"hero": 1.18, "machine": 1.12, "boot": 1.1, "rust": 1.15, "teal": 1.15, "navy": 1.15, "petrol": 1.15, "water": 1.1}  # past what a screen shows by itself: the tone curve pales what is bright


def linear(colour):
    c = np.array([int(colour[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return np.where(c > 0.04045, ((c + 0.055) / 1.055) ** 2.4, c / 12.92)


def paint_of(name):
    c = linear(PAINT[name])
    grey = c @ (.2126, .7152, .0722)
    return grey + RICH.get(name, 1.0) * (c - grey)


# ================================================================ shapes: (points, triangles, normals)
def sheet(o, a, b, na=1, nb=1):
    """A flat grid from corner `o` along `a` and `b`; its front is the side a x b."""
    o, a, b = (np.asarray(v, float) for v in (o, a, b))
    s, t = np.meshgrid(np.linspace(0, 1, na + 1), np.linspace(0, 1, nb + 1), indexing="ij")
    p = (o + s[..., None] * a + t[..., None] * b).reshape(-1, 3)
    i, j = np.meshgrid(np.arange(na), np.arange(nb), indexing="ij")
    k = (i * (nb + 1) + j).ravel()
    q = np.stack([k, k + nb + 1, k + nb + 2, k, k + nb + 2, k + 1], 1).reshape(-1, 3)
    return p, q, np.tile(unit(np.cross(a, b)), (len(p), 1))


def join(shapes):
    p, q, n = zip(*shapes)
    first = np.cumsum([0] + [len(x) for x in p])
    return np.vstack(p), np.vstack([t + f for t, f in zip(q, first)]), np.vstack(n)


def shifted(shape, at, turn=0.0):
    p, q, n = shape
    if turn:
        c, s = math.cos(turn), math.sin(turn)
        r = np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]])
        p, n = p @ r, n @ r
    return p + np.asarray(at, float), q, n


# A kit is a list of (paint, shape, block): the block (centre, axes, half sizes) is what throws the shadow, or None.
def slab(paint, lo, hi, step=3.0, faces="xXyYzZ", cast=True):
    """An upright box from corner to corner. Small letters are the sides that look down their axis."""
    lo, hi = np.asarray(lo, float), np.asarray(hi, float)
    return oriented(paint, (lo + hi) / 2, np.eye(3), (hi - lo) / 2, step, faces, cast)


def oriented(paint, centre, axes, half, step=3.0, faces="xXyYzZ", cast=True):
    centre, axes, half = np.asarray(centre, float), np.asarray(axes, float), np.asarray(half, float)
    out = []
    for k in range(3):
        a, b = (k + 1) % 3, (k + 2) % 3
        for sign, name in ((-1, "xyz"[k]), (1, "XYZ"[k])):
            if name not in faces:
                continue
            u, v = (axes[a] * half[a] * 2, axes[b] * half[b] * 2) if sign > 0 else (axes[b] * half[b] * 2, axes[a] * half[a] * 2)
            o = centre + sign * axes[k] * half[k] - u / 2 - v / 2
            out.append(sheet(o, u, v, *(max(1, math.ceil(np.linalg.norm(w) / step)) for w in (u, v))))
    return [(paint, join(out), (centre, axes, half) if cast else None)]


def beam(paint, a, b, wide, high, step=.8, cast=True):
    """A straight member from `a` to `b`, `wide` across and `high` deep."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    d = unit(b - a)
    side = unit(np.cross((0, 0, 1), d)) if abs(d[2]) < 0.99 else np.array([0.0, 1.0, 0])
    return oriented(paint, (a + b) / 2, np.array([d, side, np.cross(d, side)]), (np.linalg.norm(b - a) / 2, wide / 2, high / 2), step, cast=cast)


def turned(paint, profile, at, axis="z", sides=20, crease=0.6, block=None):
    """(radius, height) pairs turned round an axis; faces that meet at less than `crease` are shaded round."""
    r, z = np.array(profile, float).T
    a = np.arange(sides + 1) * TAU / sides
    p, q, n = [], [], []
    for i in range(len(r) - 1):
        slope = unit((z[i + 1] - z[i], r[i] - r[i + 1])) if (r[i], z[i]) != (r[i + 1], z[i + 1]) else np.array([1.0, 0])
        ring = np.stack([np.cos(a), np.sin(a)], 1)
        f = sum(map(len, p))
        p += [np.column_stack([r[i] * ring, np.full(sides + 1, z[i])]), np.column_stack([r[i + 1] * ring, np.full(sides + 1, z[i + 1])])]
        n += [np.column_stack([slope[0] * ring, np.full(sides + 1, slope[1])])] * 2
        k = np.arange(sides)
        w = sides + 1
        q += [np.stack([f + k, f + k + 1, f + w + k + 1], 1), np.stack([f + k, f + w + k + 1, f + w + k], 1)]
    p, q, n = np.vstack(p), np.vstack(q), np.vstack(n)
    keep = np.linalg.norm(np.cross(p[q[:, 1]] - p[q[:, 0]], p[q[:, 2]] - p[q[:, 0]]), axis=1) > 1e-9
    if axis == "y":
        turn = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])
        p, n = p @ turn.T, n @ turn.T
    if axis == "x":
        turn = np.array([[0, 0, 1.0], [1, 0, 0], [0, 1, 0]])
        p, n = p @ turn.T, n @ turn.T
    return [(paint, (p + np.asarray(at, float), q[keep], n), block)]


def put(kit, at=(0, 0, 0), turn=0.0):
    c, s = math.cos(turn), math.sin(turn)
    r = np.array([[c, s, 0], [-s, c, 0], [0, 0, 1]])
    return [(paint, shape and shifted(shape, at, turn), block and (block[0] @ r + np.asarray(at, float), block[1] @ r, block[2])) for paint, shape, block in kit]


# ================================================================ the box
LONG, WIDE, TALL = 12.19, 2.44, 2.59


def pressed(ribs, x0, x1, deep):
    """The profile of pressed steel along x: (x0, depth, x1, depth) for each flat."""
    pitch = (x1 - x0) / ribs
    cut = np.array([0, .34, .5, .84, 1]) * pitch
    d = np.array([0, 0, deep, deep, 0])
    return [(x0 + i * pitch + cut[j], d[j], x0 + i * pitch + cut[j + 1], d[j + 1]) for i in range(ribs) for j in range(4)]


def box_faces(ribs, rows, lid_rows):
    """Each side of a box by itself, so that sides nobody sees are left out."""
    hx, hy, rail = LONG / 2, WIDE / 2, 0.14
    side, lid = [], []
    for sign, name in ((-1, "y"), (1, "Y")):
        part = []
        for a, da, b, db in pressed(ribs, -hx + rail, hx - rail, 0.085):
            a, da, b, db = (a, da, b, db) if sign < 0 else (b, db, a, da)
            part.append(sheet((a, sign * (hy - da), rail), (b - a, sign * (da - db), 0), (0, 0, TALL - 2 * rail), 1, rows))
        for z0, z1 in ((0, rail), (TALL - rail, TALL)):
            part.append(sheet((sign * hx, sign * hy, z0), (-sign * LONG, 0, 0), (0, 0, z1 - z0), 8, 1))
        for x in (-hx, hx - rail):
            part.append(sheet((x if sign < 0 else x + rail, sign * hy, rail), (rail if sign < 0 else -rail, 0, 0), (0, 0, TALL - 2 * rail), 1, rows))
        part.append(sheet((-hx, sign * hy - (.09 if sign > 0 else 0), rail), (LONG, 0, 0), (0, .09, 0), 8, 1))
        part.append(sheet((-hx, sign * hy + (0 if sign > 0 else .09), TALL - rail), (LONG, 0, 0), (0, -.09, 0), 8, 1))
        side.append((name, join(part)))
    for a, da, b, db in pressed(ribs, -hx + .3, hx - .3, 0.05):
        lid.append(sheet((a, -hy + .1, TALL - da), (b - a, 0, da - db), (0, WIDE - .2, 0), 1, lid_rows))
    lid += [sheet((-hx, y, TALL), (LONG, 0, 0), (0, .1, 0), 8, 1) for y in (-hy, hy - .1)]
    lid += [sheet((x, -hy + .1, TALL), (.3, 0, 0), (0, WIDE - .2, 0), 1, lid_rows) for x in (-hx, hx - .3)]
    lid += [sheet((-s * hx, s * (hy - .1), TALL - .06), (s * LONG, 0, 0), (0, 0, .06), 8, 1) for s in (-1, 1)]  # the ends of the pressing
    ends = [("X", join([sheet((hx, -hy, 0), (0, WIDE, 0), (0, 0, TALL), 4, rows)])),
            ("x", join([sheet((-hx, hy, 0), (0, -WIDE, 0), (0, 0, TALL), 4, rows)]))]
    return dict([*side, ("Z", join(lid)), *ends, ("z", sheet((-hx, hy, 0), (LONG, 0, 0), (0, -WIDE, 0)))])


FINE, PLAIN = box_faces(19, 4, 6), box_faces(10, 3, 2)


def flats(paint, *quads):
    return (paint, join([sheet(*q) for q in quads]), None)


def doors(paint):
    """The rods, the seam and the frame of the doors, on the +x end."""
    x, hy = LONG / 2, WIDE / 2
    rods = [((x + .03, y - .025, .16), (0, .05, 0), (0, 0, TALL - .32), 1, 3) for y in (-.92, -.42, .42, .92)]
    seam = [((x + .012, -.02, .1), (0, .04, 0), (0, 0, TALL - .2), 1, 3), ((x + .012, -hy + .1, .1), (0, WIDE - .2, 0), (0, 0, .035)),
            ((x + .012, -hy + .1, TALL - .135), (0, WIDE - .2, 0), (0, 0, .035)), ((x + .012, -hy + .1, .1), (0, .03, 0), (0, 0, TALL - .2), 1, 3),
            ((x + .012, hy - .13, .1), (0, .03, 0), (0, 0, TALL - .2), 1, 3)]
    grips = [((x + .05, y - .02, 1.02), (0, .34, 0), (0, 0, .06)) for y in (-.92, -.42, .12, .60)]
    return [flats("steel", *rods, *grips), flats("dark", *seam)]


def castings():
    """The eight corner fittings a crane holds a box by; those of the lid show."""
    x, y = LONG / 2, WIDE / 2
    return [flats("dark", *[((sx * x - (.2 if sx > 0 else 0), sy * y - (.18 if sy > 0 else 0), TALL + .012), (.2, 0, 0), (0, .18, 0)) for sx in (-1, 1) for sy in (-1, 1)])]


def marks(paint, side, code):
    """The painted number and a mark, as bars: near the right end of a side."""
    y, d = (-WIDE / 2 - .012, 1) if side == "y" else (WIDE / 2 + .012, -1)
    out, at = [], 5.55
    for k, w in enumerate(code):
        out.append(((d * (at - w), y, 1.98), (d * w, 0, 0), (0, 0, .2)))
        at -= w + .09
    out.append(((d * 4.75, y, 1.68), (d * .8, 0, 0), (0, 0, .16)))
    return flats(paint, *out)


def container(paint, faces="xXyYZz", fine=True):
    f = FINE if fine else PLAIN
    kit = [(paint, join([f[k] for k in faces]), None)] if faces else []
    if "X" in faces:
        kit += doors(paint)
    if "Z" in faces and fine:
        kit += castings()
    if fine:
        ink = "dark" if paint in ("cream", "mist", "slate") else "white"
        kit += [marks(ink, s, rng.uniform(.1, .34, 5)) for s in "yY" if s in faces]
    return kit


BOXES = ("navy", "teal", "petrol", "slate", "mist", "cream", "rust")
SHARE = np.array([.22, .20, .17, .13, .10, .09, .09])


def stack(heights, colours, at, dx, dy, fine):
    """Boxes in bays (first index) and rows, `heights` tiers each: only the sides that can be seen."""
    kit = []
    bays, rows = heights.shape
    h = lambda i, j: heights[i, j] if 0 <= i < bays and 0 <= j < rows else 0  # noqa: E731
    for i in range(bays):
        for j in range(rows):
            for t in range(heights[i, j]):
                faces = "".join(f for f, n in (("y", h(i, j - 1)), ("Y", h(i, j + 1))) if n <= t) + "xX" + ("Z" if t == heights[i, j] - 1 else "")
                faces = "".join(f for f in faces if f not in "xX" or h(i + (1 if f == "X" else -1), j) <= t or t >= h(i + (1 if f == "X" else -1), j) - 2)
                c = put(container(BOXES[colours[i, j, t]], faces, fine(i, j)), (at[0] + i * dx, at[1] + j * dy, at[2] + t * TALL))
                kit += [(p, s, None) for p, s, _ in c]
            if heights[i, j]:
                top = heights[i, j] * TALL
                kit.append((None, None, (np.array([at[0] + i * dx, at[1] + j * dy, at[2] + top / 2]), np.eye(3), np.array([LONG / 2, dy / 2 - .01, top / 2]))))
    return kit


# ================================================================ the machines
def bogies(paint, x, y, reach=3.6):
    kit = slab(paint, (x - reach, y - .45, 1.05), (x + reach, y + .45, 1.9))
    for w in np.linspace(-reach + .7, reach - .7, 4):
        kit += turned("dark", [(0, -.28), (.52, -.28), (.52, .28), (0, .28)], (x + w, y, .56), "y", 16)
    return kit


OUTREACH, BACKREACH, BOOM = -37.0, 35.0, 26.4


def ship_crane(raised=False):
    """The crane that reaches over a ship: its box runs between the legs, x from -8.5 to 8.5."""
    m, kit = "machine", []
    for x in (-8.5, 8.5):
        for y in (3, 23):
            kit += beam(m, (x, y, 1.9), (x, y, 26), 1.15, 1.35) + bogies(m, x, y)
        kit += beam(m, (x, 3, 13.2), (x, 23, 13.2), .9, 1.3) + beam(m, (x, 22.6, 13.8), (x, 3.4, 25.2), .5, .6) + beam(m, (x, 3, 25.6), (x, 23, 25.6), .8, 1.0)
    for y in (3, 23):
        kit += beam(m, (-8.5, y, 2.5), (8.5, y, 2.5), .8, 1.1) + beam(m, (-9.1, y, 25.4), (9.1, y, 25.4), 1.0, 1.4)
    kit += beam(m, (-8.5, 23, 13.2), (8.5, 23, 13.2), .8, 1.0)
    hinge = np.array([0, 1.2, BOOM + .8])
    reach = hinge[1] - OUTREACH
    tilt = math.radians(80 if raised else 0)
    out = lambda s, up=0.0: hinge + np.array([0, -math.cos(tilt) * s, math.sin(tilt) * s + up])  # noqa: E731
    for x in (-3.5, 3.5):
        e = np.array([x, 0, 0])
        kit += beam(m, hinge + e, np.array([x, BACKREACH, BOOM + .8]), .85, 1.6) + beam(m, out(0) + e, out(reach) + e, .85, 1.6)
        kit += beam(m, (2.43 * x, 3, 26), (.62 * x, 6, 43), .8, .9) + beam(m, (x, 23, 28), (.62 * x, 6.6, 43), .45, .5)
        for s in (16, 34):
            kit += beam("steel" if raised else m, (.62 * x, 6, 43), out(s, .8) + e, .22, .26, 6)
        kit += beam(m, (.62 * x, 6.6, 43), (x, 32, 28), .22, .26, 6)
        w = 1.386 * x  # the walkway outside each girder
        if not raised:
            kit += beam("steel", (w, 1, BOOM + 1.1), (w, OUTREACH + 1, BOOM + 1.1), .8, .1, cast=False) + beam("steel", (w + math.copysign(.4, x), 1, BOOM + 2.2), (w + math.copysign(.4, x), OUTREACH + 1, BOOM + 2.2), .07, .07, cast=False)
            for y in np.arange(0, OUTREACH, -3):
                kit += beam("steel", (w + math.copysign(.4, x), y, BOOM + 1.1), (w + math.copysign(.4, x), y, BOOM + 2.2), .06, .06, cast=False)
    for y in (BACKREACH - .4, 12):
        kit += beam(m, (-3.5, y, BOOM + 1.3), (3.5, y, BOOM + 1.3), .5, .6)
    for s in (reach - .4, 20):
        kit += beam(m, out(s, .5) - (3.5, 0, 0), out(s, .5) + (3.5, 0, 0), .5, .6)
    kit += beam(m, (-3.0, 6.2, 43), (3.0, 6.2, 43), .9, .9) + beam(m, (-4.2, 4.6, 34.6), (4.2, 4.6, 34.6), .5, .6)
    kit += slab("house", (-4.4, 24.6, BOOM + 1.7), (4.4, 32.6, BOOM + 5.4)) + slab(m, (-4.5, 24.5, BOOM + 5.4), (4.5, 32.7, BOOM + 5.7), cast=False)
    kit += slab("glass", (4.42, 26, BOOM + 3.2), (4.46, 31, BOOM + 4.4), cast=False) + slab("glass", (-3, 24.54, BOOM + 3.2), (3, 24.58, BOOM + 4.4), cast=False)
    z, lead = 1.9, 1
    while z < 24:  # the stair up a landside leg
        kit += beam("steel", (9.5, 23.6 - lead * 1.3, z), (9.5, 23.6 + lead * 1.3, z + 2.2), .5, .1, cast=False)
        kit += slab("steel", (9.0, 23.6 + lead * 1.3 - .4, z + 2.15), (9.8, 23.6 + lead * 1.3 + .4, z + 2.25), cast=False)
        z, lead = z + 2.2, -lead
    return kit


RAIL_A, RAIL_B, BEAM = 27.4, 73.6, 17.2


def yard_crane():
    """The crane that spans the stacks, from the carriers' lane to the railway."""
    m, kit = "machine", []
    for x in (-8, 8):
        for y in (RAIL_A, RAIL_B):
            kit += beam(m, (x, y, 1.9), (.92 * x, y, BEAM), 1.0, 1.1) + bogies(m, x, y, 2.8)
    for y in (RAIL_A, RAIL_B):
        kit += beam(m, (-8, y, 2.4), (8, y, 2.4), .7, .9) + beam(m, (-7.4, y, BEAM - .4), (7.4, y, BEAM - .4), .9, 1.0)
    for x in (-7.3, 7.3):
        kit += beam(m, (x, RAIL_A - 3, BEAM + .8), (x, RAIL_B + 3, BEAM + .8), .8, 1.5)
        w = x + math.copysign(.95, x)
        kit += beam("steel", (w, RAIL_A - 3, BEAM + .9), (w, RAIL_B + 3, BEAM + .9), .7, .1, cast=False) + beam("steel", (w + math.copysign(.35, x), RAIL_A - 3, BEAM + 2), (w + math.copysign(.35, x), RAIL_B + 3, BEAM + 2), .07, .07, cast=False)
        for y in np.arange(RAIL_A - 3, RAIL_B + 3, 3):
            kit += beam("steel", (w + math.copysign(.35, x), y, BEAM + .9), (w + math.copysign(.35, x), y, BEAM + 2), .06, .06, cast=False)
    for y in (RAIL_A - 2.8, RAIL_B + 2.8):
        kit += beam(m, (-7.3, y, BEAM + .8), (7.3, y, BEAM + .8), .5, 1.0)
    kit += slab("house", (8.9, RAIL_B - 4, BEAM - .6), (11.2, RAIL_B + 1, BEAM + 2.2)) + slab(m, (8.8, RAIL_B - 4.1, BEAM + 2.2), (11.3, RAIL_B + 1.1, BEAM + 2.4))
    return kit


def wide_trolley():
    """The yard crane's: two light bridges between girders that stand wide apart, and the winch between them."""
    kit = []
    for y in (-1.5, 1.5):
        kit += slab("machine", (-7.3, y - .22, 1.1), (7.3, y + .22, 1.75)) + slab("dark", (-7.6, y - .5, 1.55), (-7.0, y + .5, 2.0)) + slab("dark", (7.0, y - .5, 1.55), (7.6, y + .5, 2.0))
    kit += slab("house", (-1.7, -1.1, .9), (1.7, 1.1, 2.3)) + slab("dark", (-1.5, -.9, -.9), (1.5, .9, .9))
    kit += slab("house", (4.3, 1.75, -1.2), (6.3, 3.6, 1.1)) + slab("glass", (4.4, 1.7, -.9), (6.2, 3.0, .5)) + slab("glass", (4.25, 2.0, -.9), (6.35, 3.3, .5))
    return kit


def trolley():
    """What runs along the girders, its middle at the origin, with the driver's cabin hung on one side."""
    kit = slab("dark", (-3.3, -2.1, -1.0), (3.3, 2.1, -.3)) + slab("house", (-2.4, -1.5, -.3), (2.4, 1.5, 1.2)) + slab("machine", (-3.4, -2.2, -.3), (3.4, 2.2, -.12))
    kit += slab("house", (-2.7, 2.3, -3.5), (-.9, 4.3, -1.0)) + slab("glass", (-2.6, 2.2, -3.2), (-1.0, 3.6, -1.7)) + slab("glass", (-2.75, 2.5, -3.2), (-.85, 3.9, -1.7))
    return kit


def spreader():
    """The frame that takes hold of a box: its underside is z = 0."""
    kit = slab("machine", (-5.8, -.32, .12), (5.8, .32, .62)) + slab("dark", (-1.5, -.95, .62), (1.5, .95, 1.3)) + slab("steel", (-1.2, -.7, 1.3), (1.2, .7, 1.55))
    for x in (-5.95, 5.95):
        kit += slab("machine", (x - .2, -1.22, .06), (x + .2, 1.22, .5))
        for y in (-1.12, 1.12):
            kit += slab("dark", (x - .16, y - .12, -.04), (x + .16, y + .12, .62))
    return kit


def carrier():
    """A driverless flat truck, the same at both ends: its deck is at DECK."""
    kit = slab("house", (-7.3, -1.42, .72), (7.3, 1.42, 1.22)) + slab("dark", (-6.3, -1.2, 1.22), (6.3, 1.2, DECK)) + slab("dark", (-3.0, -1.25, .35), (3.0, 1.25, .72))
    for x in (-1, 1):
        a, b = sorted((x * 6.5, x * 7.42))
        kit += slab("machine", (a, -1.44, .5), (b, 1.44, 1.42)) + slab("dark", (x * 7.43 - .01, -.9, .72), (x * 7.43 + .01, .9, 1.0))
        for y in (-1.1, 1.1):
            kit += slab("lamp", (x * 7.44 - .02, y - .17, .98), (x * 7.44 + .02, y + .17, 1.18))
            kit += slab("machine", (x * 6.27 - .12, y * 1.19 - .06, 1.2), (x * 6.27 + .12, y * 1.19 + .06, 1.95))
    kit += slab("machine", (-6.5, -1.45, .93), (6.5, -1.43, 1.05)) + slab("machine", (-6.5, 1.43, .93), (6.5, 1.45, 1.05))
    return kit


DECK = 1.42


def wheel():
    kit = turned("tyre", [(0, -.27), (.46, -.27), (.58, -.2), (.58, .2), (.46, .27), (0, .27)], (0, 0, 0), "y", 24)
    for y in (-.281, .281):
        kit += turned("steel", [(.30, -.01), (.30, .01), (0, .012)] if y > 0 else [(0, -.012), (.30, -.01), (.30, .01)], (0, y, 0), "y", 18)
        for a in range(5):
            x, z = .19 * math.cos(a * TAU / 5), .19 * math.sin(a * TAU / 5)
            kit += slab("dark", (x - .035, y * 1.03 - .008, z - .035), (x + .035, y * 1.03 + .008, z + .035))
    return kit


WAGON, BED = 13.6, 1.18


def wagon():
    kit = slab("dark", (-6.55, -1.3, .86), (6.55, 1.3, BED)) + slab("rail", (-3.2, -.5, .45), (3.2, .5, .86)) + slab("dark", (-6.9, -.2, .7), (6.9, .2, .95))
    for x in (-4.9, 4.9):
        kit += slab("rail", (x - 1.35, -1.05, .42), (x + 1.35, 1.05, .8))
        for w in (-.9, .9):
            for y in (-.86, .86):
                kit += turned("tyre", [(0, -.08), (.46, -.08), (.46, .08), (0, .08)], (x + w, y, .46), "y", 14)
    return kit


def engine():
    """The locomotive, heading for +x."""
    kit = slab("dark", (-8.6, -1.4, .7), (8.8, 1.4, 1.3))
    for paint, lo, hi in (("machine", 1.3, 2.35), ("house", 2.35, 4.35)):
        mids = [z for z in (2.2, 3.6) if lo < z < hi]
        zs = [lo, *mids, hi]
        xs = np.interp(zs, (1.3, 2.2, 3.6, 4.35), (8.5, 8.7, 7.4, 6.3))
        part = [sheet((-8.4, 1.4, lo), (0, -2.8, 0), (0, 0, hi - lo))]
        for z0, z1, x0, x1 in zip(zs, zs[1:], xs, xs[1:]):
            part.append(sheet((x0, -1.4, z0), (0, 2.8, 0), (x1 - x0, 0, z1 - z0)))
            for y, d in ((-1.4, 1), (1.4, -1)):
                p = np.array([(-8.4, y, z0), (x0, y, z0), (x1, y, z1), (-8.4, y, z1)])
                q = np.array([(0, 1, 2), (0, 2, 3)]) if d > 0 else np.array([(0, 2, 1), (0, 3, 2)])
                part.append((p, q, np.tile((0.0, -d, 0.0), (4, 1))))
        if hi > 4:
            part.append(sheet((-8.4, -1.4, hi), (xs[-1] + 8.4, 0, 0), (0, 2.8, 0)))
        kit.append((paint, join(part), None))
    d = unit((1.4, 0, 1.3))
    kit.append(("glass", sheet((8.35, -1.1, 2.62), (0, 2.2, 0), (-1.0, 0, 1.07)), None))
    for y in (-1.42, 1.42):
        kit += slab("glass", (4.7, y - .01, 2.9), (6.6, y + .01, 3.75)) + slab("dark", (-7.6, y - .01, 2.75), (2.6, y + .01, 3.7))
        kit += slab("lamp", (8.66, y * .7 - .16, 1.75), (8.7, y * .7 + .16, 1.95))
    kit += slab("steel", (-6.4, -.9, 4.35), (3.6, .9, 4.62))
    for x in (-6, -4.4, 4.4, 6):
        for y in (-.86, .86):
            kit += turned("tyre", [(0, -.08), (.52, -.08), (.52, .08), (0, .08)], (x, y, .52), "y", 16)
    return kit


# ================================================================ where things stand
SHIP_Y, SHIP_HALF, HATCH = -17.5, 13.5, 1.5
BAY, ROW = 13.3, 2.5
bays = np.arange(-8, 4)  # bay k is at x = 13.3 k; two of them are the deckhouse
tiers = np.full((12, 10), 4)
tiers[[2, 3]] = 0  # the deckhouse stands at k = -6 and -5
tiers[0], tiers[1] = 3, 4
tiers[4:8, :] = 4
tiers[5, :3], tiers[7, 7:] = 3, 3
tiers[9:11] = 3
tiers[10, :2], tiers[10, 8:], tiers[10, 4:6] = 2, 2, 2
tiers[11] = [0, 0, 2, 2, 2, 2, 2, 2, 0, 0]
tiers[8] = 4
row_y = lambda j: SHIP_Y + ROW * (j - 4.5)  # noqa: E731
tint = rng.choice(len(BOXES), (12, 10, 6), p=SHARE)
for i in range(1, 12):  # some lots travel together
    same = rng.random((10, 6)) < .18
    tint[i][same] = tint[i - 1][same]

YARD, YROW, YARD_Y = 12.9, 2.62, 37.0
HERO_BAY = 4  # the bay whose crane takes the box over: x = 51.6
lots = np.arange(-8, 8)
piles = rng.choice([1, 2, 3, 4], (16, 8), p=[.08, .24, .36, .32])
piles[:, 6], piles[:, 7] = np.minimum(piles[:, 6], 3), np.minimum(piles[:, 7], 2)
piles[lots == HERO_BAY] = [4, 4, 4, 4, 4, 3, 2, 1]
piles[lots == HERO_BAY + 1] = [4, 4, 4, 4, 4, 3, 2, 2]
piles[lots == HERO_BAY - 1] = [3, 4, 4, 3, 4, 3, 2, 2]
piles[lots == -3] = [2, 2, 3, 2, 2, 2, 2, 1]  # as they are without the three boxes its crane moves
ytint = rng.choice(len(BOXES), (16, 8, 6), p=SHARE)

TRACKS = (64.6, 69.4)
HERO_ROW = 5


# ================================================================ cranes at work
def swayed(run, share=.42, period=3.6, damping=.30):
    """How far a load hangs behind its trolley, as a damped pendulum driven by the trolley's changes of speed."""
    push = np.gradient(np.gradient(run, T), T)
    w, s, v, out = TAU / period, 0.0, 0.0, np.zeros(N)
    for i in range(1, N):
        v += (-w * w * s - 2 * damping * w * v - share * push[i]) / FPS
        s += v / FPS
        out[i] = s
    return out


class Crane:
    """One crane's day: lifts as (start, from y, from top, to y, to top); it moves its hook and what hangs on it."""

    def __init__(self, x, girder, carry, idle, lifts, pace=1.0):
        self.x, self.girder = x, girder
        run, hook, self.holds = [], [], []
        first = idle
        for t0, y0, z0, y1, z1 in lifts:
            a = lambda s: t0 + s * pace  # noqa: E731, B023
            run += [(a(0), a(4.4), y0), (a(8.6), a(13.9), y1)]
            hook += [(a(2.6), a(6.0), z0), (a(6.55), a(10.3), carry + TALL), (a(11.9), a(16.3), z1), (a(16.9), a(20), carry + TALL + 1)]
            self.holds.append((a(6.3), a(16.6)))
        self.run, self.hook = moves(first, *run), moves(carry + TALL + 1, *hook)
        calm = np.ones(N)
        for (h0, h1) in self.holds:  # it hangs still while it takes hold and lets go
            calm *= 1 - ease((T - h0 + 1.1) / .8) * ease((h0 + 1.3 - T) / 1.0)
            calm *= 1 - ease((T - h1 + 1.3) / 1.0) * ease((h1 + .6 - T) / .4)
        self.y = self.run + swayed(self.run) * calm
        self.busy = np.zeros(N, bool)
        for h0, h1 in self.holds:
            self.busy |= (T >= h0) & (T < h1)

    def carried(self, k, before, after=None):
        """The path of the k-th box: `before` (x, y, z, turn) until it is held, on the hook, then where it was put, or `after`."""
        h0, h1 = self.holds[k]
        hung = np.column_stack([np.full(N, self.x), self.y, self.hook - TALL, np.zeros(N)])
        path = np.where((T < h0)[:, None], before, hung)
        end = np.array([self.x, self.run[-1], 0, 0]) if after is None else after
        if after is None:
            i = min(np.searchsorted(T, h1), N - 1)
            end = np.array([self.x, self.run[i], self.hook[i] - TALL, 0])
        return np.where((T >= h1)[:, None], end, path)


LANE, RETURN = 13.0, 31.2
top_of = lambda n: HATCH + n * TALL  # noqa: E731
hero_from = (0.0, row_y(HERO_ROW), top_of(3), 0.0)
sts = Crane(0.0, BOOM, 17.6, 14.0, [(1.0, hero_from[1], top_of(4), LANE, DECK + TALL), (20.6, row_y(7), top_of(4), LANE, DECK + TALL),
                                    (40.4, row_y(3), top_of(4), LANE, DECK + TALL)])
sts2 = Crane(-3 * BAY, BOOM, 17.6, 2.0, [(-9.5, row_y(6), top_of(4), 17.5, DECK + TALL), (10.5, row_y(4), top_of(4), 17.5, DECK + TALL),
                                         (30.5, row_y(2), top_of(4), 17.5, DECK + TALL)])
sts3 = Crane(-6 * BAY - 13.3, BOOM, 17.6, -10.0, [(-3.0, row_y(5), top_of(4), 9.5, DECK + TALL), (17.5, row_y(7), top_of(4), 9.5, DECK + TALL),
                                                  (37.5, row_y(2), top_of(4), 9.5, DECK + TALL)])
WAIT = YARD * HERO_BAY
row_of = lambda j: YARD_Y + YROW * j  # noqa: E731
rmg = Crane(WAIT, BEAM, 11.7, RETURN + 9, [(23.6, RETURN, DECK + TALL, TRACKS[0], BED + TALL)])

heap = lambda n: n * TALL + .02  # noqa: E731
rmg2 = Crane(-3 * YARD, BEAM, 11.7, row_of(6), [(-4.0, row_of(2), heap(4), row_of(1), heap(3)), (17.0, row_of(5), heap(3), row_of(4), heap(3)),
                                               (37.5, row_of(0), heap(3), row_of(3), heap(3))])

# ================================================================ carriers
R = (RETURN - LANE) / 2
BEND = 13.0  # where the way across to the yard starts


def way(s):
    """The way from under the ship crane to under the yard crane: straight, a bend left, a bend right, straight."""
    q = R * math.pi / 2
    x = np.where(s < BEND, s, 0)
    a = np.clip((s - BEND) / R, 0, math.pi / 2)
    b = np.clip((s - BEND - q) / R, 0, math.pi / 2)
    x = np.minimum(s, BEND) + R * np.sin(a) + R * (1 - np.cos(b)) + np.maximum(0, s - BEND - 2 * q)
    y = LANE + R * (1 - np.cos(a)) + R * np.sin(b)
    return x, y, a - b


REACH = BEND + R * math.pi + (WAIT - BEND - 2 * R)
LEAVE, ARRIVE = 18.1, 28.4
driven = cruise(LEAVE, ARRIVE, REACH, 2.4, 3.0)
x, y, a = way(driven)
agv = np.column_stack([x, y, np.zeros(N), a])

TRAIN_GOES = 41.6
v = ease((T - TRAIN_GOES) / 8.0)
train_run = np.concatenate([[0], np.cumsum((v[1:] + v[:-1]) / 2)]) / FPS * 8.0

h0, h1 = sts.holds[0]
hero = sts.carried(0, np.tile(hero_from, (N, 1)), np.column_stack([agv[:, 0], agv[:, 1], np.full(N, DECK), agv[:, 3]]))
g0, g1 = rmg.holds[0]
hero = np.where((T >= g0)[:, None], rmg.carried(0, hero, np.column_stack([WAIT + train_run, np.full(N, TRACKS[0]), np.full(N, BED), np.zeros(N)])), hero)

# ================================================================ what stands still
still = []
stood = lambda kit, *a: still.extend(put(kit, *a))  # noqa: E731
taken = [(0, HERO_ROW), (0, 7), (0, 3), (-3, 6), (-3, 4), (-3, 2), (-7, 5), (-7, 7), (-7, 2)]
cargo = tiers.copy()
for k, j in taken:
    cargo[k + 8, j] -= 1
still += stack(cargo, tint, (-8 * BAY, row_y(0), HATCH), BAY, ROW, fine=lambda i, j: i > 3)
still += stack(piles, ytint, (lots[0] * YARD, YARD_Y, .02), YARD, YROW, fine=lambda i, j: i > 5)
for x, raised in ((sts.x, 0), (sts2.x, 0), (sts3.x, 0), (-13 * BAY, 1), (-19 * BAY, 0), (-24 * BAY, 1)):
    stood(ship_crane(raised), (x, 0, 0))
stood(ship_crane(True), (8 * BAY, 0, 0))
for x in (rmg.x, rmg2.x):
    stood(yard_crane(), (x, 0, 0))
for x, y in ((8 * BAY - 1, 9.1), (8 * BAY + 2, 13.0), (8 * BAY - 2, 17.4)):  # carriers with nothing to do yet
    stood(carrier(), (x, y, 0))
    for i in (-5.35, -3.95, 3.95, 5.35):
        for j in (-1.1, 1.1):
            stood(wheel(), (x + i, y + j, .58))
for x, y, n in ((71.5, 11.5, 2), (86, 11.5, 1)):  # lids of the holds, laid on the quay
    for t in range(n):
        z = .25 + t * 1.15
        stood(slab("plate", (x - 6.2, y - 5.9, z), (x + 6.2, y + 5.9, z + .75), 1.5) + slab("dark", (x - 5.8, y - 5.5, z - .25), (x + 5.8, y + 5.5, z), cast=False)
              + [k for i in range(-1, 2) for k in slab("dark", (x + i * 3.1 - .06, y - 5.9, z + .75), (x + i * 3.1 + .06, y + 5.9, z + .77), 2, cast=False)]
              + [k for i in (-1, 1) for k in slab("line", (x - 6.2, y + i * 5.55 - .15, z + .75), (x + 6.2, y + i * 5.55 + .15, z + .78), 2, cast=False)])


def hull():
    """The ship's side, lofted: a flared bow that ends in a raked stem, a flat middle, a stern cut square."""
    levels = np.concatenate([np.linspace(-4.7, -2.9, 3), np.linspace(-2.9, 6.2, 12)])
    s = np.concatenate([np.linspace(0, .12, 6), np.linspace(.12, .78, 14)[1:], np.linspace(.78, 1, 34)[1:]])
    grid = np.zeros((len(s), len(levels), 3))
    for j, z in enumerate(levels):
        x = -121 + s * 178
        for _ in range(6):  # the side ends where the deck is, and the deck rises towards the bow
            top = 1.0 + 5.0 * ease((x - 45) / 8.0)
            c = np.clip((np.minimum(z, top) + 4.7) / 10.9, 0, 1)
            stem, stern = 57 + 10.5 * c**1.2, -121 - 1.5 * c
            x = stern + s * (stem - stern)
        begin = 24 + 14 * c
        w = np.clip((x - begin) / (stem - begin), 0, 1)
        half = SHIP_HALF * np.sqrt(np.maximum(0, 1 - w ** (1.55 + 1.1 * c)))
        w = np.clip((-96 - x) / 26, 0, 1)
        half = half * (1 - (.42 - .34 * c) * w * w * (3 - 2 * w))
        grid[:, j] = np.column_stack([x, half, np.minimum(z, top)])
    return s, levels, grid


def lofted(grid, mirror):
    """A smooth sheet through a grid of points, its normals from its neighbours."""
    g = grid * (1, mirror, 1)
    du, dv = np.gradient(g, axis=0), np.gradient(g, axis=1)
    n = np.cross(du, dv) * -mirror
    flat = np.linalg.norm(n, axis=-1) < 1e-9
    n[flat] = (0, mirror, 0)
    n /= np.linalg.norm(n, axis=-1)[..., None]
    a, b = grid.shape[:2]
    i, j = np.meshgrid(np.arange(a - 1), np.arange(b - 1), indexing="ij")
    k = (i * b + j).ravel()
    q = np.stack([k, k + b, k + b + 1, k, k + b + 1, k + 1], 1).reshape(-1, 3)
    if mirror > 0:
        q = q[:, ::-1]
    p = g.reshape(-1, 3)
    area = np.linalg.norm(np.cross(p[q[:, 1]] - p[q[:, 0]], p[q[:, 2]] - p[q[:, 0]]), axis=1)
    return p + (0, SHIP_Y, 0), q[area > 1e-7], n.reshape(-1, 3)


smooth = []  # what keeps its own normals: round, and in the sun or out of it by its shape alone
s, levels, grid = hull()
for m in (-1, 1):
    smooth += [("boot", lofted(grid[:, :3], m)), ("hull", lofted(grid[:, 2:], m))]
a = grid[0]
transom = [(np.vstack([a * (1, 1, 1), a * (1, -1, 1)]) + (0, SHIP_Y, 0))]
b = len(levels)
k = np.arange(b - 1)
smooth.append(("hull", (transom[0], np.vstack([np.stack([k, k + 1, k + b + 1], 1), np.stack([k, k + b + 1, k + b], 1)]), np.tile((-1.0, 0, 0), (2 * b, 1)))))
rim = grid[:, -1]
for x0, x1, z in ((-123, 46, 1.0), (46, 70, 4.9)):
    xs = np.linspace(max(x0, rim[0, 0]), min(x1, rim[-1, 0] - .15), 80)
    half = np.interp(xs, rim[:, 0], rim[:, 1]) - .12
    for x, x2, w, w2 in zip(xs, xs[1:], half, half[1:]):
        p = np.array([(x, SHIP_Y - w, z), (x2, SHIP_Y - w2, z), (x2, SHIP_Y + w2, z), (x, SHIP_Y + w, z)])
        still.append(("deck", (p, np.array([(0, 1, 2), (0, 2, 3)]), np.tile((0.0, 0, 1), (4, 1))), None))
stood(slab("house", (45.6, SHIP_Y - 9.6, 1.0), (46.0, SHIP_Y + 9.6, 4.9)))
for x in np.arange(-120, 66, 4.0):  # the hull, as blocks that throw its shadow
    w = float(np.interp(x + 2, rim[:, 0], rim[:, 1]))
    if w > .4:
        still.append((None, None, (np.array([x + 2, SHIP_Y, -1.6 if x < 46 else .4]), np.eye(3), np.array([2.0, w - .1, 2.5 if x < 46 else 4.5]))))
for k in range(-8, 5):  # the hatches, and the bridges the crew lash the boxes from
    x = k * BAY
    wide = 12.5 if k < 3 else 7.6
    if k not in (-6, -5) and k < 4:
        stood(slab("steel", (x - 6.2, SHIP_Y - wide, 1.0), (x + 6.2, SHIP_Y + wide, HATCH), 2.5, "xXyYZ"))
    if k in (-5, 4) or k == -8:
        continue
    high = 6.4 if k < 2 else 4.2
    x -= BAY / 2
    stood(slab("mist", (x - .33, SHIP_Y - wide - .3, high), (x + .33, SHIP_Y + wide + .3, high + .16)))
    for j in range(0, 11, 2):
        y = SHIP_Y + (wide + .1) * (j / 5 - 1)
        stood(slab("mist", (x - .12, y - .12, 1.0), (x + .12, y + .12, high)))
# the deckhouse
hx = -5.5 * BAY
stood(slab("house", (hx - 5.5, SHIP_Y - 11, 1), (hx + 5.5, SHIP_Y + 11, 17.4), 2.5) + slab("house", (hx - 3.5, SHIP_Y - 13.6, 17.4), (hx + 5.0, SHIP_Y + 13.6, 20.6), 2.5)
      + slab("glass", (hx + 5.0, SHIP_Y - 13.2, 18.5), (hx + 5.06, SHIP_Y + 13.2, 19.8), 2.5, cast=False) + slab("glass", (hx - 3.4, SHIP_Y - 13.66, 18.5), (hx + 4.8, SHIP_Y - 13.6, 19.8), 2.5, cast=False)
      + slab("machine", (hx - 3.8, SHIP_Y - 13.8, 20.6), (hx + 5.3, SHIP_Y + 13.8, 20.9), 2.5) + slab("house", (hx - 1.5, SHIP_Y - .6, 20.9), (hx - .3, SHIP_Y + .6, 28))
      + slab("house", (hx - 1.2, SHIP_Y - 3, 25), (hx - .8, SHIP_Y + 3, 25.4)) + slab("machine", (hx - 12, SHIP_Y - 4, 1), (hx - 6.5, SHIP_Y + 4, 21), 2.5)
      + slab("hull", (hx - 12.1, SHIP_Y - 4.1, 16), (hx - 6.4, SHIP_Y + 4.1, 19), 2.5, cast=False))
for f in range(5):
    z = 3.6 + 2.8 * f
    stood(slab("glass", (hx - 4.8, SHIP_Y - 11.05, z), (hx + 4.8, SHIP_Y - 11, z + .9), 2.5, "y", cast=False) + slab("glass", (hx + 5.5, SHIP_Y - 10, z), (hx + 5.55, SHIP_Y + 10, z + .9), 2.5, "X", cast=False))
for sign in (-1, 1):  # what the crew handles anchors and lines with
    stood(beam("house", (49.2, SHIP_Y, 5.4), (47.2, SHIP_Y + sign * 9.2, 5.4), .25, 1.0))
    stood(slab("machine", (52.6, SHIP_Y + sign * 3.4 - 1.5, 5.2), (54.0, SHIP_Y + sign * 3.4 + 1.5, 6.5)) + turned("dark", [(0, -2.1), (.8, -2.1), (.8, -1.6), (.5, -1.6), (.5, 1.6), (.8, 1.6), (.8, 2.1), (0, 2.1)], (56.0, SHIP_Y + sign * 3.4, 5.9), "y", 18))
    stood(slab("rail", (57.0, SHIP_Y + sign * 3.4 - .18, 4.9), (61.6, SHIP_Y + sign * 2.6 + .18, 5.1), cast=False))
    stood(slab("line", (47.5, SHIP_Y + sign * 6.2 - .1, 4.9), (60.0, SHIP_Y + sign * 6.2 + .1, 4.93), cast=False))
stood(slab("house", (55.0, SHIP_Y - .25, 4.9), (55.5, SHIP_Y + .25, 14)) + slab("house", (55.1, SHIP_Y - 1.6, 11.4), (55.4, SHIP_Y + 1.6, 11.7)))
for x, y in ((50.6, -7.6), (50.6, 7.6), (59.5, -4.4), (59.5, 4.4), (54.5, -8.0), (54.5, 8.0)):
    stood(turned("dark", [(0, 0), (.55, 0), (.55, .8), (.7, .8), (.7, 1.0), (0, 1.0)], (x, SHIP_Y + y, 4.9), sides=14))

# ---------------------------------------------------------------- the quay
stood(slab("wall", (-192, 0, -9), (192, 1.2, .0), 3, "y", cast=False))
for x in np.arange(-150, 200, 10):
    stood(slab("tyre", (x - .7, -.75, -3.4), (x + .7, .02, -.3), cast=False))
    stood(turned("rail", [(0, 0), (.38, 0), (.3, .5), (.5, .62), (.5, .8), (0, .85)], (x + 5, .95, 0), sides=14))
for a, b in (((47, SHIP_Y + 9.3, 5.4), (65, .95, .6)), ((52, SHIP_Y + 8, 5.4), (75, .95, .6)), ((-112, SHIP_Y + 12.5, 1.2), (-125, .95, .6)), ((-112, SHIP_Y + 12.5, 1.2), (-135, .95, .6))):
    line = np.linspace(a, b, 13) - np.outer(1 - np.linspace(-1, 1, 13) ** 2, (0, 0, 1.5))
    for p, q in zip(line, line[1:]):
        stood(beam("rope", p, q, .14, .14, cast=False))

marks_on_ground = []


def paint_line(paint, x0, y0, x1, y1, z=.03):
    marks_on_ground.append((paint, sheet((x0, y0, z), (x1 - x0, 0, 0), (0, y1 - y0, 0), max(1, int(abs(x1 - x0) / .6)), max(1, int(abs(y1 - y0) / .6)))))


for y in (3, 23, RAIL_A, RAIL_B):
    for d in (-.09, .09):
        paint_line("rail", -150, y + d * 1.6 - .06, 190, y + d * 1.6 + .06)
for y in TRACKS:
    paint_line("ballast", -190, y - 1.9, 330, y + 1.9, .02)
    for x in np.arange(-120, 170, 1.3):
        paint_line("road", x, y - 1.25, x + .34, y + 1.25, .035)
    for d in (-.86, .86):
        stood(slab("rail", (-190, y + d - .05, .03), (330, y + d + .05, .2), 6, "yYZ", cast=False))
for y in (6.9, 11.2, 15.3, 19.6):
    for x in np.arange(-148, 150, 7.0):
        paint_line("line", x, y - .09, x + 3.6, y + .09)
for x in np.arange(-180, 190, 12.9):
    paint_line("joint", x + 6.4, .3, x + 6.5, 34, .015)
for y in (9.05, 17.45, 26.2):
    paint_line("joint", -180, y, 190, y + .1, .015)
for x in (-70, -26, 26, 68, 118):  # which way the carriers go
    for y, d in ((13.2, 1), (31.2, 1)):
        marks_on_ground.append(("line", (np.array([(x, y - .62, .03), (x + 1.8, y, .03), (x, y + .62, .03)]), np.array([(0, 1, 2)]), np.tile((0.0, 0, 1), (3, 1)))))
        paint_line("line", x - 2.4, y - .13, x, y + .13)
paint_line("line", -150, 1.75, 190, 2.05)
paint_line("line", -150, 28.95, 13, 29.1)
paint_line("line", 32, 28.95, 150, 29.1)
paint_line("line", -150, 33.6, 150, 33.75)
for i in lots:
    x = i * YARD
    paint_line("line", x - 6.45, 34.4, x - 6.3, 57.4)
    for j in range(8):
        paint_line("line", x - 6.0, row_of(j) - 1.33, x + 6.0, row_of(j) - 1.27)

# ---------------------------------------------------------------- the land behind
paint_line("grass", -190, 78, 330, 84, .02)
paint_line("road", -190, 85.5, 330, 95, .02)
for x in np.arange(-190, 330, 9):
    paint_line("line", x, 90.1, x + 4, 90.4, .04)
paint_line("grass", -190, 96.5, 330, 101, .02)


def tree(x, y, h, paint):
    out = turned("wall", [(.16, 0), (.12, .35 * h)], (x, y, 0), sides=6)
    r = .30 * h
    ball = [(r * math.sin(u) * (1 + .12 * math.cos(u)), .62 * h - .40 * h * math.cos(u)) for u in np.linspace(0, math.pi, 7)]
    smooth.append((paint, turned(paint, [(max(p, 0), z) for p, z in ball], (x, y, 0), sides=10)[0][1]))
    out.append((None, None, (np.array([x, y, .6 * h]), np.eye(3), np.array([.8 * r, .8 * r, .36 * h]))))
    return out


for x in np.arange(-188, 230, 5.2):
    if rng.random() < .86:
        still += tree(x + rng.uniform(-1, 1), 81 + rng.uniform(-1, 1), rng.uniform(3.6, 6), rng.choice(["leaf", "leaf2"]))
    if rng.random() < .7:
        still += tree(x + rng.uniform(-1, 1), 98.8 + rng.uniform(-1, 1), rng.uniform(4, 6.5), rng.choice(["leaf", "leaf2"]))


def shed(x0, x1, y0, y1, h, spans=3):
    """A warehouse with a row of ridged roofs."""
    kit = slab("roof", (x0, y0, 0), (x1, y1, h), 3, "xXyY") + slab("machine", (x0 - .05, y0 - .06, h - 1.0), (x1 + .05, y0, h - .35), 6, "y", cast=False)
    w = (x1 - x0) / spans
    for k in range(spans):
        a, m, b = x0 + k * w, x0 + (k + .5) * w, x0 + (k + 1) * w
        for p, q, za, zb in ((a, m, h, h + 1.8), (m, b, h + 1.8, h)):
            s = sheet((p, y0 - .4, za), (q - p, 0, zb - za), (0, y1 - y0 + .8, 0), 2, 8)
            kit.append(("roof", s, None))
        kit.append(("roof", (np.array([(a, y0, h), (b, y0, h), (m, y0, h + 1.8)]), np.array([(0, 1, 2)]), np.tile((0.0, -1, 0), (3, 1))), None))
        kit.append((None, None, (np.array([m, (y0 + y1) / 2, h + .4]), np.eye(3), np.array([w / 2.4, (y1 - y0) / 2, .6]))))
        kit += slab("glass", (a + .28 * w, y0 - .05, .1), (a + .72 * w, y0, h - 1.6), 3, "y", cast=False)
    return kit


for x0, x1, y1, h, spans in ((-150, -108, 128, 8, 4), (-98, -62, 122, 7, 3), (-50, -6, 130, 9, 4), (6, 38, 121, 7, 3), (76, 122, 128, 8.5, 4), (132, 170, 122, 7, 3)):
    stood(shed(x0, x1, 104, y1, h, spans))
for x, y, r, h in ((46.5, 111, 5.2, 9), (59.5, 111, 5.2, 9), (53, 122.5, 5.2, 9), (66, 122.5, 5.2, 9)):
    prof = [(r, 0), (r, h), (r * .8, h + .9), (r * .4, h + 1.5), (0, h + 1.7)]
    smooth.append(("roof", turned("roof", prof, (x, y, 0), sides=40)[0][1]))
    smooth.append(("machine", turned("machine", [(r + .04, h * .62), (r + .04, h * .74)], (x, y, 0), sides=40)[0][1]))
    still.append((None, None, (np.array([x, y, h / 2]), np.eye(3), np.array([r * .88, r * .88, h / 2]))))
for x in (-116, -58, -6.45, 25.5, 90.3):  # masts of lamps
    y = 60.4
    stood(slab("steel", (x - .16, y - .16, 0), (x + .16, y + .16, 25), 3) + slab("house", (x - 1.3, y - .5, 25), (x + 1.3, y + .5, 25.5)))

# ================================================================ light, worked out at every vertex of what stands still
WORLD = np.array([(-190.0, -45.0, -6.0), (190.0, 135.0, 46.0)])


class Depth:
    """How near to a light the nearest thing is, over a grid laid across the light's direction."""

    def __init__(self, toward, step, blocks):
        d = self.d = unit(toward)
        self.u = unit(np.cross((0, 0, 1) if abs(d[2]) < .95 else (1, 0, 0), d))
        self.v, self.step = np.cross(d, self.u), step
        corners = np.array([(x, y, z) for x in WORLD[:, 0] for y in WORLD[:, 1] for z in WORLD[:, 2]])
        self.u0, self.v0 = (corners @ self.u).min(), (corners @ self.v).min()
        nu, nv = (int((corners @ a).max() - (corners @ a).min()) / step for a in (self.u, self.v))
        self.near = np.full((int(nu) + 3, int(nv) + 3), -1e6, np.float32)
        for c, axes, half in blocks:
            cu, cv = c @ self.u, c @ self.v
            ru, rv = (np.abs(axes @ a) @ half for a in (self.u, self.v))
            i0, i1 = (int(np.clip((cu + s * ru - self.u0) / step + (0 if s < 0 else 1), 0, len(self.near))) for s in (-1, 1))
            j0, j1 = (int(np.clip((cv + s * rv - self.v0) / step + (0 if s < 0 else 1), 0, self.near.shape[1])) for s in (-1, 1))
            if i1 <= i0 or j1 <= j0:
                continue
            uu = (self.u0 + (np.arange(i0, i1) + .5) * step)[:, None]
            vv = (self.v0 + (np.arange(j0, j1) + .5) * step)[None, :]
            enter, leave = np.float32(-1e9), np.float32(1e9)
            for a, h in zip(axes, half):
                o, slope = (a @ self.u) * uu + (a @ self.v) * vv - a @ c, a @ d
                if abs(slope) < 1e-6:
                    enter = np.where(np.abs(o) <= h, enter, 1e9)
                else:
                    p, q = (-h - o) / slope, (h - o) / slope
                    enter, leave = np.maximum(enter, np.minimum(p, q)), np.minimum(leave, np.maximum(p, q))
            here = self.near[i0:i1, j0:j1]
            np.maximum(here, np.where(enter <= leave, leave, -1e6), out=here, casting="unsafe")

    def reaches(self, p, bias):
        """The share of light that comes to each point: 0 or 1, and between over one step of the grid."""
        a, b, depth = (p @ self.u - self.u0) / self.step - .5, (p @ self.v - self.v0) / self.step - .5, p @ self.d + bias
        i, j = np.floor(a).astype(int), np.floor(b).astype(int)
        fa, fb = a - i, b - j
        out = np.zeros(len(p))
        for di, wa in ((0, 1 - fa), (1, fa)):
            for dj, wb in ((0, 1 - fb), (1, fb)):
                near = self.near[np.clip(i + di, 0, self.near.shape[0] - 1), np.clip(j + dj, 0, self.near.shape[1] - 1)]
                out += wa * wb * (near <= depth)
        return out


occluders = [b for *_, b in still if b is not None]
broad = [b for b in occluders if sorted(b[2])[1] > 1 or b[0][2] < 4]  # a girder overhead takes no light from the sky that would be missed
across = unit(np.cross(SUN, (0, 0, 1)))
over = np.cross(across, SUN)
SUNS = [Depth(SUN + .013 * math.sqrt((k + .5) / 24) * (math.cos(2.4 * k) * across + math.sin(2.4 * k) * over), .15, occluders) for k in range(24)]
DOME = []
for k in range(40):
    z = (k + .5) / 40
    q = math.sqrt(1 - z * z)
    DOME.append(Depth((q * math.cos(2.39996 * k), q * math.sin(2.39996 * k), z), .4, broad))


def light_at(p, n):
    """The shares of the sun and of the sky that reach points with these normals."""
    at = p + .13 * n
    open_sun = sum(m.reaches(at, .10) for m in SUNS) / len(SUNS)
    seen, whole = np.zeros(len(p)), np.zeros(len(p))
    for m in DOME:
        w = np.maximum(n @ m.d, 0)
        some = w > 0
        if some.any():
            seen[some] += w[some] * m.reaches(at[some], .3)
        whole += w
    return open_sun, np.where(whole > 1, seen / np.maximum(whole, 1e-9), .4)


def lit(p, n, light=None):
    """The normals to give these points so that the two lamps leave there what `light_at` found."""
    open_sun, open_sky = light_at(p, n) if light is None else light
    s = np.maximum(n @ SUN, 0) * np.maximum(open_sun * (.55 + .45 * open_sky), .025)  # never quite 0, where the lamp would step off
    f = np.maximum(n @ SKY, .13) * (.10 + .90 * open_sky**1.25)
    k = np.minimum(1, .995 / np.maximum(np.hypot(s, f), 1e-9))
    s, f = s * k, f * k
    c = np.sqrt(np.maximum(0, 1 - s * s - f * f)) * np.where(n @ SIDE < -1e-9, -1, 1)
    return s[:, None] * SUN + f[:, None] * SKY + c[:, None] * SIDE


def ground():
    """The quay as squares, small where a shadow ends and large where nothing changes."""
    x0, x1, y0, y1, size = -192.0, 192.0, 0.0, 134.4, 6.4
    gx, gy = np.meshgrid(np.arange(x0, x1, size), np.arange(y0, y1, size), indexing="ij")
    cells, up, done = np.column_stack([gx.ravel(), gy.ravel()]), np.array([0.0, 0, 1]), []
    five = np.array([(0, 0), (1, 0), (1, 1), (0, 1), (.5, .5), (.5, 0), (1, .5), (.5, 1), (0, .5)])
    while True:
        p = (cells[:, None] + size * five).reshape(-1, 2)
        p = np.column_stack([p, np.zeros(len(p))])
        a, b = (v.reshape(-1, 9) for v in light_at(p, np.tile(up, (len(p), 1))))
        rough = (np.ptp(a, axis=1) > .035) | (np.ptp(b, axis=1) > .05)
        if size > 1.7:
            rough |= (cells[:, 1] < 80) & (np.abs(cells[:, 0]) < 110)
        if size < .15:
            rough[:] = False
        elif size < .3:
            rough = (np.ptp(a, axis=1) > .2) & (cells[:, 0] > -25) & (cells[:, 0] < 70) & (cells[:, 1] < 62)
        elif size < .5:
            rough &= (cells[:, 0] > -30) & (cells[:, 0] < 75) & (cells[:, 1] < 62)
        elif size < 1:
            rough &= (cells[:, 0] > -110) & (cells[:, 0] < 125) & (cells[:, 1] < 80)
        done.append((cells[~rough], size, a[~rough][:, :4], b[~rough][:, :4]))
        cells = cells[rough]
        if not len(cells):
            break
        size /= 2
        cells = np.concatenate([cells + size * np.array(o) for o in ((0, 0), (1, 0), (0, 1), (1, 1))])
    pts, light, tri, n = [], [], [], 0
    for c, size, a, b in done:
        p = (c[:, None] + size * five[:4]).reshape(-1, 2)
        pts.append(np.column_stack([p, np.zeros(len(p))]))
        light.append(np.column_stack([a.ravel(), b.ravel()]))
        k = n + 4 * np.arange(len(c))[:, None]
        tri.append((k + np.array([0, 1, 2, 0, 2, 3])).reshape(-1, 3))
        n += len(p)
    pts, light = np.vstack(pts), np.vstack(light)
    return pts, np.vstack(tri), lit(pts, np.tile(up, (len(pts), 1)), light.T)


# ================================================================ nodes
nodes = []


def surface(shape, paint, key, haze=0.0, **more):
    p, q, n = shape
    s = Surface(positions=p, indices=q, normals=n, double_sided=True, key=key)
    if paint == "lamp":
        s.base_color, s.emission = (1, 1, 1), (9.0, 7.6, 5.2)
    else:
        s.base_color = tuple((1 - haze) * paint_of(paint))
        if haze:
            s.emission = tuple(haze**1.6 * HAZE)
    s.roughness = 1.0
    for k, v in more.items():
        setattr(s, k, v)
    return s


def far(x):
    """How much air lies in front of what stands at x, in steps."""
    return round(float(np.clip((-x - 60) / 700, 0, .4)) * 40) / 40


gathered = defaultdict(list)
for paint, shape, _ in still:
    if paint:
        gathered[paint, far(shape[0][:, 0].mean()) if np.ptp(shape[0][:, 0]) < 40 else 0.0].append(shape)
for paint, shape in marks_on_ground:
    gathered[paint, 0.0].append(shape)
for (paint, haze), shapes in gathered.items():
    p, q, n = join(shapes)
    nodes.append(surface((p, q, lit(p, n)), paint, f"still.{paint}.{haze}", haze))
gathered = defaultdict(list)
for paint, shape in smooth:
    gathered[paint].append(shape)
for paint, shapes in gathered.items():
    nodes.append(surface(join(shapes), paint, f"round.{paint}"))
nodes.append(surface(ground(), "quay", "quay"))
under = sheet((-192, 0, -.04), (384, 0, 0), (0, 134.4, 0))  # shows through the hairlines between squares of two sizes
nodes.append(surface((*under[:2], lit(under[0], under[2], (np.full(4, .4), np.full(4, .9)))), "quay", "under"))


def moving(kit, key, path=None, turn=None, **more):
    """A kit as one thing that moves: `path` is (x, y, z) or (x, y, z, turn about the vertical), a row a frame."""
    by = defaultdict(list)
    for paint, shape, _ in kit:
        by[paint].append(shape)
    g = Group(*(surface(join(s), paint, f"{key}.{paint}") for paint, s in by.items()), key=key)
    if path is not None:
        path = np.asarray(path)
        g.translation = tab(*path[:, :3].T)
        if path.shape[1] > 3 and np.ptp(path[:, 3]) > 0:
            s, c = tab(np.sin(path[:, 3] / 2), np.cos(path[:, 3] / 2))
            g.rotation = (0, 0, s, c)
    return g


# ---------------------------------------------------------------- shadows of what moves
SHADE, LID_SHADE = (0.112, 0.160, 0.215), (0.018, 0.045, 0.078)  # what the sky leaves on the quay, and on boxes, where the sun does not come


def shadow(key, x, y, turn, hx, hy, z0, z1, ground_z, within, shown=None, dark=.87, layers=4, slant=FALL, blur=(.10, .024), colour=SHADE):
    """The shadow of a box from height z0 to z1 on the level `ground_z`, inside (x0, y0, x1, y1): shapes one within
    another, each a little darkening, so that the edge is soft, and softer the higher the box."""
    t1, t2, t3, t4 = (Tracker(key=f"{key}.{k}") for k in "abcd")
    t4.value = tab(hx, hy)
    ends = [np.maximum(np.broadcast_to(z, N) - ground_z, 0) for z in (z0, z1)]
    here = np.ones(N, bool)  # whether it falls inside at all: outside, the shape is squeezed to a line on the edge
    for at_, half, lean, lo, hi in ((x, np.abs(np.cos(turn)) * hx + np.abs(np.sin(turn)) * hy, slant[0], within[0], within[2]),
                                    (y, np.abs(np.sin(turn)) * hx + np.abs(np.cos(turn)) * hy, slant[1], within[1], within[3])):
        here &= (at_ + half + np.maximum(lean * ends[0], lean * ends[1]) > lo) & (at_ - half + np.minimum(lean * ends[0], lean * ends[1]) < hi)
    shown = here * (1.0 if shown is None else shown)
    t1.value, t2.value = tab(x, y), tab(np.cos(turn), np.sin(turn))
    t3.value = tab(*ends)
    px, py, c, s, low, top, hx, hy = (t.read("value", k) for t in (t1, t2, t3, t4) for k in (0, 1))
    out = [t1, t2, t3, t4]
    for layer in range(layers):
        spread = 2 * (layer + .5) / layers - 1

        def shape(u, v):
            k = X.floor(4 * u + .01)  # round the box's four corners; each stands twice, for the shadow's near end and its far one
            a = (k + .002 + .996 * X.floor(8 * u - 2 * k + .01)) * TAU / 4
            ex, ey = X.cos(a), X.sin(a)
            r = spread * (blur[0] + blur[1] * low)
            lx, ly = X.where(ex > 0, hx + r, -hx - r), X.where(ey > 0, hy + r, -hy - r)
            h = X.where((ex * c - ey * s) * slant[0] + (ex * s + ey * c) * slant[1] > 0, top, low)
            qx, qy = lx * c - ly * s + slant[0] * h, lx * s + ly * c + slant[1] * h
            mx, my = slant[0] * (low + top) / 2, slant[1] * (low + top) / 2
            gx, gy = px + mx + v * (qx - mx), py + my + v * (qy - my)
            return (X.minimum(X.maximum(gx, within[0]), within[2]), X.minimum(X.maximum(gy, within[1]), within[3]), ground_z + .05 + .004 * layer)

        f = Surface(shape, samples=(9, 2), double_sided=True, key=f"{key}.{layer}")
        f.base_color, f.emission, f.roughness = (0, 0, 0), colour, 1.0
        a = 1 - (1 - dark) ** (1 / layers)
        f.opacity = tab(a * shown)[0]
        out.append(f)
    return out


QUAY = (-400, .02, 400, 200)


def hoist(crane, key, floors, runner=trolley):
    """The trolley, the ropes and the spreader of a crane, and the shadow that they and their load throw on `floors`."""
    out = [moving(runner(), f"{key}.trolley", np.column_stack([np.full(N, crane.x), crane.run, np.full(N, crane.girder)])),
           moving(spreader(), f"{key}.spreader", np.column_stack([np.full(N, crane.x), crane.y, crane.hook]))]
    top = crane.girder - 1.0
    drop = np.hypot(crane.y - crane.run, top - crane.hook - 1.5)
    lean = np.arctan2(crane.y - crane.run, top - crane.hook - 1.5)
    ropes = []
    for x in (-1.0, 1.0):
        for y in (-.55, .55):
            ropes += slab("rope", (x - .045, y - .045, -1), (x + .045, y + .045, 0), 9)
    g = moving(ropes, f"{key}.ropes", np.column_stack([np.full(N, crane.x), crane.run, np.full(N, top)]))
    s, c = tab(np.sin(lean / 2), np.cos(lean / 2))
    g.rotation = (s, 0, 0, c)
    g.scale = (1, 1, tab(drop)[0])
    out.append(g)
    for i, (z, within) in enumerate(floors):
        above = np.clip((crane.hook - z - .12) / .5, 0, 1)  # none from what is still in its slot
        out += shadow(f"{key}.shade{i}", np.full(N, crane.x), crane.y, np.zeros(N), LONG / 2, np.where(crane.busy, WIDE / 2, .85), crane.hook - np.where(crane.busy, TALL, 0), crane.hook + .6, z, within, above, layers=7, colour=LID_SHADE if z else SHADE)
    return out


def over_deck(k):
    """The lids of bay k and of the bay beyond it, and the quay: what a ship crane's load throws its shadow on."""
    lids = [(top_of(n), (i * BAY - 6.1, SHIP_Y - 12.4, i * BAY + 6.1, SHIP_Y + 12.4)) for i, n in ((k, 4), (k + 1, int(tiers[k + 9].min())))]
    return [(z, within) for z, within in lids if z > HATCH] + [(0, QUAY)]


nodes += hoist(sts, "sts", over_deck(0)) + hoist(sts2, "sts2", over_deck(-3)) + hoist(sts3, "sts3", over_deck(-7))
lid = lambda j0, j1, n: (n * TALL + .02, (WAIT - 6.1, row_of(j0) - 1.31, WAIT + YARD + 6.1, row_of(j1) + 1.31))  # noqa: E731
spot = lambda j, n: (heap(n), (rmg2.x - 6.1, row_of(j) - 1.31, rmg2.x + 6.1, row_of(j) + 1.31))  # noqa: E731
nodes += hoist(rmg2, "rmg2", [spot(j, n) for j, n in enumerate((2, 2, 3, 2, 2, 2, 2, 1))], wide_trolley)
for k, (paint, j) in enumerate((("teal", 2), ("cream", 5), ("petrol", 0))):
    nodes.append(moving(container(paint), f"shuffled{k}", rmg2.carried(k, np.tile((rmg2.x, row_of(j), heap(2 if j else 2) if j != 2 else heap(3), 0.0), (N, 1)))))
nodes += hoist(rmg, "rmg", [(0, (-400, 24, 400, YARD_Y - 1.3)), lid(0, 4, 4), lid(5, 5, 3), lid(6, 6, 2), (0, (-400, row_of(7) + 1.3, 400, 200))], wide_trolley)


def contact(key, path, hx, hy, top, shown=None):
    """The shadow and the closeness of something that stands on the ground."""
    x, y, _, a = np.asarray(path).T
    return shadow(key + ".sun", x, y, a, hx, hy, .3, top, 0, QUAY, shown) + shadow(key + ".near", x, y, a, hx - .1, hy - .1, 0, 0, 0, QUAY, shown, .55, 4, (0, 0), (.55, 0), (.028, .040, .054))


def rolling(key, path, along, loaded):
    """A carrier: its body, its wheels, which turn by the way it has gone, and its shadow with or without a box."""
    body = moving(carrier(), key, path)
    half = along / .58 / 2
    turn = tab(np.sin(half), np.cos(half))
    for i, x in enumerate((-5.35, -3.95, 3.95, 5.35)):
        for j, y in enumerate((-1.1, 1.1)):
            w = moving(wheel(), f"{key}.wheel{i}{j}")
            w.translation, w.rotation = (x, y, .58), (0, turn[0], 0, turn[1])
            body.add(w)
    top = np.where(loaded, DECK + TALL, DECK)
    return [body, *contact(key, path, 7.3, 1.42, top)]


nodes += rolling("agv", agv, driven, (T >= h1) & (T < g0))
yellow = container("hero")
nodes.append(moving(yellow, "hero", hero))


def shuttle(key, crane, k, lane):
    """A carrier that comes in from the left for a crane's k-th box and takes it away again."""
    h0, h1 = crane.holds[k]
    x = crane.x + moves(-110, (h1 - 10.5, h1 - 2.0, 0), (h1 + .8, h1 + 9.3, -110))
    path = np.column_stack([x, np.full(N, lane), np.zeros(N), np.zeros(N)])
    return path, rolling(key, path, x - crane.x, T >= h1)


def lift(key, crane, k, slot, lane, paint):
    path, things = shuttle(key + ".agv", crane, k, lane)
    before = np.tile((crane.x, row_y(slot), top_of(3), 0.0), (N, 1))
    on = path + (0, 0, DECK, 0)
    return things + [moving(container(paint), key, crane.carried(k, before, on))]


nodes += lift("next", sts, 1, 7, LANE, "teal") + lift("last", sts, 2, 3, LANE, "cream")
nodes += lift("b1", sts2, 0, 6, 17.5, "petrol") + lift("b2", sts2, 1, 4, 17.5, "mist") + lift("b3", sts2, 2, 2, 17.5, "navy")
nodes += lift("c1", sts3, 0, 5, 9.5, "cream") + lift("c2", sts3, 1, 7, 9.5, "rust") + lift("c3", sts3, 2, 2, 9.5, "teal")

# ---------------------------------------------------------------- the train
rake = []
for i in range(-9, 6):
    x = i * WAGON
    if i < 5:
        rake += put(wagon(), (x, 0, 0))
        if i != 0:
            rake += put(container(BOXES[rng.choice(len(BOXES), p=SHARE)]), (x, 0, BED))
rake += put(engine(), (4 * WAGON + 16.5, 0, 0))
track = np.column_stack([WAIT + train_run, np.full(N, TRACKS[0]), np.zeros(N), np.zeros(N)])
nodes.append(moving(rake, "train", track))
nodes += contact("front", track + ((WAGON - 6.1 + 4 * WAGON + 25) / 2, 0, 0, 0), (4 * WAGON + 25 - WAGON + 6.1) / 2, 1.25, 3.9)
nodes += contact("rear", track - ((WAGON - 6.1 + 9 * WAGON + 6.1) / 2, 0, 0, 0), (8 * WAGON + 12.2) / 2, 1.25, 3.9)
nodes += contact("slot", track, 6.1, 1.25, np.where(T >= g1, BED + TALL, BED))

# ---------------------------------------------------------------- water: a sheet with a swell, the ship's dark reflection, glints
SEA = -4.0
FAR_X, FAR_Y = (-190.0, 260.0), -170.0


def swell(u, v):
    x, y = FAR_X[0] + (FAR_X[1] - FAR_X[0]) * u, FAR_Y * v
    calm = X.minimum(1, X.maximum(0, (-y - 33) / 30)) + .12
    waves = ((.34, .42, 1.15, 0, .20), (-.31, .55, 1.0, 1.3, .17), (.71, .26, 1.45, 2.2, .10), (.55, -.62, 1.6, .4, .09), (-.16, .23, .6, 3.0, .16))
    return x, y, SEA + calm * sum(h * X.sin(a * x + b * y + w * now + c) for a, b, w, c, h in waves)


sea = Surface(swell, samples=(450, 170), double_sided=True, key="sea")
sea.base_color, sea.roughness = tuple(paint_of("water")), .5
nodes.append(sea)


def tinted(shape, key, colour, opacity, **more):
    s = Surface(shape, **more, double_sided=True, key=key) if callable(shape) else Surface(positions=shape[0], indices=shape[1], double_sided=True, key=key)
    s.base_color, s.emission, s.opacity, s.roughness = (0, 0, 0), colour, opacity, 1.0
    return s


def beside(u, v, reach, k):
    """The ship upside down in the water, as far out as `reach`: its edge shivers."""
    x = -122 + 179 * u
    w = X.maximum(0, (x - 25) / 32.2)
    half = SHIP_HALF * X.sqrt(X.maximum(0, 1 - X.exp(1.65 * X.log(X.maximum(w, 1e-6)))))
    edge = reach * (1 + .10 * X.sin(1.1 * x + 1.6 * now + k) + .08 * X.sin(2.3 * x - 1.9 * now + 2 * k)) * X.sqrt(X.maximum(0, 1 - w * w * w))
    return x, SHIP_Y - half - v * edge, SEA + .45 + .01 * k


for k, reach in enumerate((1.2, 3.2, 5.5, 8.0, 10.5)):
    nodes.append(tinted(lambda u, v, reach=reach, k=k: beside(u, v, reach, k), f"reflection{k}", (.004, .02, .05), .20, samples=(480, 3)))


def hull_of(points):
    p = sorted(map(tuple, points))
    half = []
    for q in (p, p[::-1]):
        h = []
        for c in q:
            while len(h) > 1 and (h[-1][0] - h[-2][0]) * (c[1] - h[-2][1]) - (h[-1][1] - h[-2][1]) * (c[0] - h[-2][0]) <= 0:
                h.pop()
            h.append(c)
        half += h[:-1]
    return np.array(half)


outline = np.vstack([np.column_stack([rim[:, 0], SHIP_Y + m * rim[:, 1]]) for m in (-1, 1)])
swept = hull_of(np.vstack([outline, outline + FALL * 9.0]))
centre = swept.mean(0)
for k in range(5):
    away = swept - centre
    p = np.vstack([centre, swept + (k - 2) * .35 * away / np.linalg.norm(away, axis=1)[:, None]])
    m = len(swept)
    nodes.append(tinted((np.column_stack([p, np.full(m + 1, SEA + .52 + .01 * k)]), np.array([(0, i + 1, (i + 1) % m + 1) for i in range(m)])), f"ship.shade{k}", (.004, .03, .06), .24))

for k in range(14):  # glints: they come and go in turn
    x, y = rng.uniform(-150, 240, 52), rng.uniform(-150, -36, 52)
    x[46:], y[46:] = rng.uniform(72, 200, 6), rng.uniform(-36, -6, 6)
    some = []
    for a, b in zip(x, y):
        w, h = rng.uniform(1.0, 3.4), rng.uniform(.10, .22)
        e = np.linspace(-1, 1, 9)
        up, down = np.column_stack([a + w * e, b + h * (1 - e * e) + .25 * e * h, np.zeros(9)]), np.column_stack([a + w * e, b - h * (1 - e * e) + .25 * e * h, np.zeros(9)])
        i = np.arange(8)
        some.append((np.vstack([down, up]), np.vstack([np.stack([i, i + 1, i + 10], 1), np.stack([i, i + 10, i + 9], 1)]), np.zeros((18, 3))))
    g = tinted(join(some), f"glint{k}", (.50, .95, 1.0), 0)
    beat = X.maximum(0, X.sin(1.25 * now + k * TAU / 14))
    g.opacity = .62 * beat * beat
    g.translation = (.22 * now, .10 * now, SEA + .75)
    nodes.append(g)

# ---------------------------------------------------------------- a tug and its wake
def tug():
    out = np.array([(-7, -2.6), (4, -2.7), (7, -1.6), (8.6, 0), (7, 1.6), (4, 2.7), (-7, 2.6)])
    kit = []
    for paint, z0, z1, k in (("hull", -.6, 1.5, 1.0), ("machine", 1.5, 2.0, 1.04)):
        part = []
        for a, b in zip(out, np.roll(out, -1, 0)):
            part.append(sheet((*(a * k), z0), (*((b - a) * k), 0), (0, 0, z1 - z0)))
        kit.append((paint, join(part), None))
    fan = np.array([(0, i, i + 1) for i in range(1, len(out) - 1)])
    kit.append(("deck", (np.column_stack([out, np.full(len(out), 1.7)]), fan, np.tile((0.0, 0, 1), (len(out), 1))), None))
    kit += slab("house", (-1.5, -1.8, 1.7), (4.4, 1.8, 4.0)) + slab("house", (.2, -1.4, 4.0), (3.4, 1.4, 6.2)) + slab("glass", (.15, -1.45, 4.8), (3.45, 1.45, 5.7)) + slab("machine", (0, -1.6, 6.2), (3.6, 1.6, 6.45))
    kit += turned("machine", [(.55, 1.7), (.55, 5.4), (0, 5.4)], (-2.6, 0, 0), sides=16) + slab("house", (1.2, -.08, 6.4), (1.4, .08, 9.4)) + slab("tyre", (-6, -.7, 1.7), (-4.4, .7, 2.6))
    return kit


run = -8 + 3.3 * (T - 57)
nodes.append(moving(tug(), "tug", np.column_stack([run, np.full(N, -56.0), SEA + .35 + .10 * np.sin(1.3 * T)])))
for k, (side, w) in enumerate([(-1, .9), (1, .9), (-1, .45), (1, .45), (0, 1.5), (0, .8)]):
    def foam(u, v, side=side, w=w, k=k):
        back_ = 6 - 58 * u * (1 if side else .7)
        spread = side * (2.4 + 13 * u + (.35 * X.sin(9 * u - 2.4 * now + k))) + (0 if side else .5 * X.sin(7 * u - 2 * now + k) * u)
        width = w * (.5 + 1.6 * u) * X.minimum(1, 12 * u) * (1 - u)
        return tug_x + back_, -56 + spread + width * (2 * v - 1), SEA + .80 + .012 * k
    if not k:
        t = Tracker(key="tug.x")
        t.value = tab(run, 0)
        tug_x = t.read("value", 0)
        nodes.append(t)
    nodes.append(tinted(foam, f"foam{k}", (.75, .95, .95), .42, samples=(60, 3)))

# ---------------------------------------------------------------- trucks on the road
for k in range(9):
    d = 1 if k % 2 else -1
    y = 87.9 if d > 0 else 92.7
    x = -150 + 38 * k + 11 * rng.random() + d * 7.5 * (T - 45)
    kit = slab("dark", (-7.6, -1.2, .7), (5.2, 1.2, 1.15)) + slab("white" if k % 3 else "machine", (5.5, -1.25, .6), (8.0, 1.25, 3.3)) + slab("glass", (7.2, -1.27, 1.9), (8.03, 1.27, 2.9))
    for w in (-6.2, -4.9, 4.6, 6.9):
        kit += slab("tyre", (w - .5, -1.22, 0), (w + .5, 1.22, .95))
    kit += put(container(BOXES[rng.choice(len(BOXES), p=SHARE)]), (-1.5, 0, 1.15))
    path = np.column_stack([x, np.full(N, y), np.zeros(N), np.full(N, 0.0 if d > 0 else math.pi)])
    nodes.append(moving(kit, f"truck{k}", path))
    nodes += shadow(f"truck{k}.sun", x, np.full(N, y), np.zeros(N), 7.7, 1.25, .3, 3.7, 0, QUAY, layers=3)

# ---------------------------------------------------------------- gulls
for k in range(8):
    start, y, z = rng.uniform(-20, 40), rng.uniform(-6, 34), rng.uniform(27, 40)
    speed, bend, beat = rng.uniform(5, 7), rng.uniform(-.3, .3), rng.uniform(6, 8)
    def wing(u, v, start=start, y=y, z=z, speed=speed, bend=bend, beat=beat, k=k):
        out = 2 * u - 1
        flap = X.sin(beat * now + k) * (.55 + .45 * X.sin(.7 * now + 2 * k))
        far_ = X.where(out > 0, out, -out)
        x = start - speed * (now - 17)
        chord = .34 * (1 - .75 * far_)
        return x + .35 * far_ + chord * (v - .5) * 2, y + bend * 3 * (now - 17) + 1.15 * out, z + 1.2 * X.sin(.5 * now + k) + .55 * flap * far_ - .25 * flap * far_ * far_ + .1 * far_
    g = Surface(wing, samples=(13, 3), double_sided=True, key=f"gull{k}")
    g.base_color, g.emission, g.roughness = (.9, .9, .9), (.25, .25, .27), 1.0
    nodes.append(g)

# ---------------------------------------------------------------- the air: a sky, far hills, and land and sea that pale into it
STOPS = [(-3, "#fad9b4"), (0, "#fad9b4"), (6, "#f8e3c9"), (16, "#dbe6dd"), (34, "#a3cdd9"), (60, "#74b0cc"), (90, "#5c9cc0")]
HORIZON = np.array([0xfa, 0xd9, 0xb4]) / 255


def sky_at(degrees):
    c = np.array([[int(h[i:i + 2], 16) for i in (1, 3, 5)] for _, h in STOPS]) / 255
    return np.array([np.interp(degrees, [d for d, _ in STOPS], c[:, k]) for k in range(3)])


def flat_colour(p, q, colour, key):
    """Something so far off that air, not lamps, gives it its colour."""
    s = Surface(positions=p, indices=q, double_sided=True, key=key, domain="display")
    c = np.clip(colour, 0, 1)
    s.base_color = tuple(np.where(c > 0.04045, ((c + 0.055) / 1.055) ** 2.4, c / 12.92))
    return s


def band(inner, outer):
    """A strip between two lines of points."""
    k, i = len(inner), np.arange(len(inner) - 1)
    return np.vstack([inner, outer]), np.vstack([np.stack([i, i + 1, i + k + 1], 1), np.stack([i, i + k + 1, i + k], 1)])


a = np.linspace(0, TAU, 73)
ring = np.column_stack([np.cos(a), np.sin(a)])
up = np.concatenate([np.linspace(-3, 40, 87), np.linspace(40, 90, 41)[1:]])
for k, (e0, e1) in enumerate(zip(up, up[1:])):
    lines = [np.column_stack([3800 * math.cos(math.radians(e)) * ring, np.full(73, 3800 * math.sin(math.radians(e)))]) for e in (e0, e1)]
    nodes.append(flat_colour(*band(*lines), sky_at((e0 + e1) / 2), f"sky{k}"))
pale = lambda c, r, reach=620, first=170: np.asarray(c) + (HORIZON - c) * (1 - math.exp(-max(0, r - first) / reach))  # noqa: E731
NEAR_SEA, NEAR_LAND = np.array([28, 118, 138]) / 255, np.array([164, 182, 146]) / 255
reach = np.concatenate([np.linspace(90, 700, 50), np.geomspace(700, 3790, 26)[1:]])
sea_side, land_side = np.linspace(math.pi, TAU, 61), np.linspace(0, math.pi, 61)
for k, (r0, r1) in enumerate(zip(reach, reach[1:])):
    for name, a, z, c in (("sea", sea_side, SEA - .9, NEAR_SEA), ("land", land_side, -.12, NEAR_LAND)):
        lines = [np.column_stack([r * np.cos(a), r * np.sin(a), np.full(61, z)]) for r in (r0, r1)]
        nodes.append(flat_colour(*band(*lines), pale(c, (r0 + r1) / 2), f"far.{name}{k}"))
a = np.linspace(math.radians(-4), math.radians(176), 361)
for k, (r, high, share) in enumerate(((2600, 190, .80), (1750, 120, .64), (1050, 62, .46))):
    h = sum(np.sin(a * f + p) / g for f, p, g in ((5 + k, k, 1.4), (11 + 2 * k, 2 + k, 2.2), (23, 1.3 * k, 4.5), (47, k, 9)))
    h = high * np.clip(.62 + .42 * h, .06, 2) * np.clip((math.radians(176) - a) / .5, 0, 1) ** .7 * np.clip((a - math.radians(-4)) / .4, 0, 1) ** .7
    foot = np.column_stack([r * np.cos(a), r * np.sin(a), np.full(361, -1.0)])
    nodes.append(flat_colour(*band(foot, foot + np.column_stack([0 * h, 0 * h, h])), np.array([.42, .54, .56]) + share * (HORIZON - np.array([.42, .54, .56])), f"hills{k}"))

# ---------------------------------------------------------------- the camera
KEYS = [  # time, target (x, y, z), how much of the box's own place is added to it, azimuth, elevation, distance, field of view
    (0, (15, -17.5, 12), 0, -90, 88, 64, 24),  # the deck from above
    (3.0, (5, -17.4, 12), 0, -88, 82, 64, 24),
    (7.2, (0, 0, 1), 1, -62, 38, 44, 26),  # the spreader takes hold
    (11, (0, 0, 1), 1, -66, 20, 46, 28),  # the box goes up
    (14.2, (0, 0, 0), 1, -62, 17, 46, 30),  # ashore, between the crane's legs
    (17.8, (0, 0, 1.5), 1, -27, 11, 37, 30),  # down on the carrier
    (21.5, (0, 0, 1.5), 1, -24, 12, 34, 30),  # it drives towards us
    (25, (0, 0, 1.5), 1, -60, 16, 38, 30),  # and past
    (28.6, (0, 3, 4.8), 1, -88, 14, 45, 30),  # under the yard crane
    (31, (0, 3, 3.0), 1, -90, 32, 50, 29),
    (33.5, (0, 2, 0), 1, -90, 54, 58, 28),  # over the stacks, from above again
    (38, (0, 1, 0), 1, -90, 60, 56, 28),
    (41.5, (0, 0, 0), 1, -88, 56, 54, 28),  # on the train
    (48.8, (-58, -44, 0), 1, -68, 41, 225, 27),  # back: the whole port, and the train on its way out of it
    (53.6, (-16, -6, 0), 1, -44, 25, 112, 28),
    (60, (-4, -1, 2.8), 1, -18, 10, 42, 30),  # beside the box again, the port behind it
]


def pchip(t, k, y):
    h, d = np.diff(k), np.diff(y) / np.diff(k)
    m = np.zeros(len(k))
    for i in range(1, len(k) - 1):
        if d[i - 1] * d[i] > 0:
            w1, w2 = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
            m[i] = (w1 + w2) / (w1 / d[i - 1] + w2 / d[i])
    i = np.clip(np.searchsorted(k, t, "right") - 1, 0, len(k) - 2)
    s = (t - k[i]) / h[i]
    return ((1 + 2 * s) * (1 - s) ** 2 * y[i] + s * (1 - s) ** 2 * h[i] * m[i] + s * s * (3 - 2 * s) * y[i + 1] + s * s * (s - 1) * h[i] * m[i + 1])


at = np.array([k[0] for k in KEYS], float)
col = lambda f: soften(pchip(T, at, np.array([f(k) for k in KEYS], float)), .7)  # noqa: E731
follow = col(lambda k: k[2])[:, None]
target = np.column_stack([col(lambda k, i=i: k[1][i]) for i in range(3)])
chased = np.column_stack([soften(hero[:, i], .55) for i in range(3)])
target = target + follow * chased
az, el, dist, fov = np.radians(col(lambda k: k[3])), np.radians(col(lambda k: k[4])), np.exp(col(lambda k: math.log(k[5]))), np.radians(col(lambda k: k[6]))
back = np.column_stack([np.cos(el) * np.cos(az), np.cos(el) * np.sin(az), np.sin(el)])
eye = target + dist[:, None] * back
quat = facing(back)
for i in range(1, N):
    if quat[i] @ quat[i - 1] < 0:
        quat[i] *= -1
camera = Camera(key="camera")
camera.near, camera.far = .5, 5000.0
camera.translation, camera.rotation, camera.vertical_fov = tab(*eye.T), tab(*quat.T), tab(fov)[0]

scene = Scene(fps=FPS, background="#f6d6b1")
scene.add(*(Mobject(n) for n in (*nodes, sun, sky, ambient, camera)))
scene.timeline = Wait(LENGTH, key="length")

if __name__ == "__main__":
    P.run(scene)
