"""What stands in the scene, as numpy alone: Boston's North End, HMS Somerset, the boat and the three in it.

A shape is (points n x 3, triangles m x 3, marks n x 2). The marks go to the shader as `uv`: the first is the
number that the engraver's lines count along (they lie where it is whole steps apart, in metres), the second is
how much lighter or darker the place is than its light says; BLACK is solid ink, and SOLID + k is paint without lines.
Metres; x to the right, y away, z up.
"""

import math

import numpy as np

TAU = 2 * math.pi
BLACK = -9.0
SPAR = 20.0  # ink, with light along one edge


# ------------------------------------------------------------------------------------------- putting shapes together
def join(*shapes):
    shapes = [s for s in shapes if len(s[0])]
    n = np.cumsum([0] + [len(s[0]) for s in shapes])
    return (np.vstack([s[0] for s in shapes]), np.vstack([s[1] + k for s, k in zip(shapes, n)]), np.vstack([s[2] for s in shapes]))


def turn_z(a):
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1.0]])


def moved(shape, at=(0, 0, 0), turn=None, scale=1.0):
    p, t, m = shape
    p = p * np.asarray(scale, float)
    if turn is not None:
        p = p @ np.asarray(turn).T
    return p + np.asarray(at, float), t, m


def marked(shape, bias):
    p, t, m = shape
    return p, t, np.column_stack([m[:, 0], np.full(len(p), float(bias))])


def poly(points, bias=0.0, along=(0, 0, 1), start=0.0):
    """A flat convex face; its lines are counted along a direction."""
    p = np.asarray(points, float)
    t = np.array([(0, i, i + 1) for i in range(1, len(p) - 1)])
    return p, t, np.column_stack([p @ np.asarray(along, float) + start, np.full(len(p), float(bias))])


def box(x0, x1, y0, y1, z0, z1, bias=0.0, top=None):
    c = lambda i, j, k: ((x0, x1)[i], (y0, y1)[j], (z0, z1)[k])  # noqa: E731
    sides = [[c(0, 0, 0), c(1, 0, 0), c(1, 0, 1), c(0, 0, 1)], [c(1, 1, 0), c(0, 1, 0), c(0, 1, 1), c(1, 1, 1)],
             [c(0, 1, 0), c(0, 0, 0), c(0, 0, 1), c(0, 1, 1)], [c(1, 0, 0), c(1, 1, 0), c(1, 1, 1), c(1, 0, 1)]]
    return join(*(poly(s, bias) for s in sides), poly([c(0, 0, 1), c(1, 0, 1), c(1, 1, 1), c(0, 1, 1)], bias if top is None else top, (0, 1, 0)))


def tube(line, radius, sides=8, bias=0.0, squash=1.0):
    """A round bar along points, its lines round it, counted along it. `radius` may be one a point."""
    p = np.asarray(line, float)
    r = np.broadcast_to(np.asarray(radius, float), (len(p),))
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    u = np.cross(d[0], (0, 0, 1) if abs(d[0][2]) < .9 else (1, 0, 0))
    a = np.arange(sides) * TAU / sides
    rings = []
    for at, along, rr in zip(p, d, r):
        u = u - along * (u @ along)
        u /= np.linalg.norm(u)
        rings.append(at + rr * (np.outer(np.cos(a), u) + squash * np.outer(np.sin(a), np.cross(along, u))))
    s = np.r_[0, np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]
    q = np.vstack([*rings, p[:1], p[-1:]])
    k, k1, n, last = np.arange(sides), (np.arange(sides) + 1) % sides, len(p) * sides, (len(p) - 1) * sides
    t = [np.stack([i * sides + k, i * sides + k1, (i + 1) * sides + k1], 1) for i in range(len(p) - 1)]
    t += [np.stack([i * sides + k, (i + 1) * sides + k1, (i + 1) * sides + k], 1) for i in range(len(p) - 1)]
    t += [np.stack([np.full(sides, n), k1, k], 1), np.stack([np.full(sides, n + 1), last + k, last + k1], 1)]
    return q, np.vstack(t), np.column_stack([np.r_[np.repeat(s, sides), s[0], s[-1]], np.full(len(q), float(bias))])


def bar(a, b, r0, r1=None, sides=8, bias=0.0):
    return tube([a, b], [r0, r0 if r1 is None else r1], sides, bias)


def sheet(points, count, bias=0.0, flip=False):
    """A grid of points (rows, columns, 3) as a skin; `count` what its lines count, the same shape as the grid."""
    p = np.asarray(points, float)
    r, c = p.shape[:2]
    i, j = np.meshgrid(np.arange(r - 1), np.arange(c - 1), indexing="ij")
    a = (i * c + j).ravel()
    t = np.vstack([np.stack([a, a + 1, a + c + 1], 1), np.stack([a, a + c + 1, a + c], 1)])
    b = np.broadcast_to(np.asarray(bias, float), (r, c))
    return p.reshape(-1, 3), t[:, ::-1] if flip else t, np.column_stack([np.broadcast_to(count, (r, c)).ravel(), b.ravel()])


def lathe(profile, sides=16, bias=0.0, start=0.0, turns=None):
    r, z = np.array(profile, float).T
    a = start + np.arange(sides + 1) * TAU / sides
    p = np.stack([np.outer(r, np.cos(a)), np.outer(r, np.sin(a)), np.repeat(z[:, None], sides + 1, 1)], -1)
    return sheet(p, z[:, None], bias)


# ------------------------------------------------------------------------------------------- the town
def arch(x, z, w, h, y, bias, n=9, along=(0, 0, 1)):
    """An arched opening in a wall that looks to -y, its foot at (x, z)."""
    a = np.linspace(0, math.pi, n)
    top = [(x + w / 2 * math.cos(q), y, z + h - w / 2 + w / 2 * math.sin(q)) for q in a]
    return poly([(x - w / 2, y, z), (x + w / 2, y, z), *top], bias, along)


def sash(x, z, w, h, y, arched=False, frame=.14, light=.30, bars=True):
    """A window in a wall that looks to -y: its frame, its dark panes, the bars between them."""
    face = (lambda ww, hh, zz, yy, b: arch(x, zz, ww, hh, yy, b)) if arched else (  # noqa: E731
        lambda ww, hh, zz, yy, b: poly([(x - ww / 2, yy, zz), (x + ww / 2, yy, zz), (x + ww / 2, yy, zz + hh), (x - ww / 2, yy, zz + hh)], b))
    made = [face(w + 2 * frame, h + 2 * frame, z - frame, y - .02, 10 + light), face(w, h, z, y - .04, BLACK)]
    if bars:
        made += [poly([(x - .03, y - .06, z), (x + .03, y - .06, z), (x + .03, y - .06, z + h), (x - .03, y - .06, z + h)], 10 + light * .7)]
        made += [poly([(x - w / 2, y - .06, z + h * q - .03), (x + w / 2, y - .06, z + h * q - .03), (x + w / 2, y - .06, z + h * q + .03),
                       (x - w / 2, y - .06, z + h * q + .03)], 10 + light * .7) for q in (.5,)]
    return join(*made)


def house(rng, w, d, h, rise, *, gable=False, floors=2, bays=4, chimneys=1, bias=0.0, windows=True):
    """A house about the origin, its front to -y. `gable`: the gable looks to the front."""
    o, e = .35, .25
    boards = (0, 0, 1) if rng.random() < .55 else (1, 0, 0)  # clapboards, or planks set upright
    made = [box(-w / 2, w / 2, -d / 2, d / 2, -4, h, bias), poly([(-w / 2, -d / 2 - .01, -4), (w / 2, -d / 2 - .01, -4), (w / 2, -d / 2 - .01, h), (-w / 2, -d / 2 - .01, h)], bias, boards)]
    if gable:
        run = w / 2
        n = math.hypot(run, rise)
        for y in (-d / 2, d / 2):
            made.append(poly([(-w / 2, y, h), (w / 2, y, h), (0, y, h + rise)], bias, boards))
        for s in (-1, 1):
            low = (s * (run + o), h - rise * o / run)
            made.append(poly([(low[0], -d / 2 - e, low[1]), (0, -d / 2 - e, h + rise), (0, d / 2 + e, h + rise), (low[0], d / 2 + e, low[1])], bias + .02, (0, 0, n / rise)))
            made.append(poly([(low[0], -d / 2 - e - .02, low[1]), (0, -d / 2 - e - .02, h + rise), (0, -d / 2 - e - .02, h + rise - .35), (low[0], -d / 2 - e - .02, low[1] - .35)], 10.22))
    else:
        run = d / 2
        n = math.hypot(run, rise)
        for x in (-w / 2, w / 2):
            made.append(poly([(x, -d / 2, h), (x, d / 2, h), (x, 0, h + rise)], bias))
        for s in (-1, 1):
            low = (s * (run + o), h - rise * o / run)
            made.append(poly([(-w / 2 - e, low[0], low[1]), (w / 2 + e, low[0], low[1]), (w / 2 + e, 0, h + rise), (-w / 2 - e, 0, h + rise)], bias + .02, (0, 0, n / rise)))
        made.append(box(-w / 2 - e, w / 2 + e, -d / 2 - o - .05, -d / 2 - o + .1, h - rise * o / run - .3, h - rise * o / run + .02, 10.25))
    for k in range(chimneys):
        x = (-.32, .32, 0)[k] * w if chimneys > 1 else rng.uniform(-.3, .3) * w
        y = rng.uniform(-.1, .25) * d
        top = h + rise + rng.uniform(.9, 1.6)
        made += [box(x - .55, x + .55, y - .4, y + .4, h, top, bias - .03), box(x - .65, x + .65, y - .5, y + .5, top - .3, top - .08, bias + .1)]
    if windows:
        for f in range(floors):
            z = h * (f + .28) / floors
            for b in range(bays):
                x = (b + .5) / bays * w - w / 2
                if f == 0 and b == bays // 2:
                    made.append(sash(x, .1, 1.1, h / floors * .72, -d / 2, frame=.16, light=.26, bars=False))
                else:
                    made.append(sash(x, z, .95, h / floors * .5, -d / 2, light=.24))
        if gable:
            made.append(sash(0, h + rise * .18, .8, rise * .34, -d / 2, light=.24))
    return join(*made)


CHURCH = np.array([42.0, 198.0, 5.0])  # the foot of the tower's middle
SCALE = np.array((1.30, 1.30, 1.06))  # an engraver makes a tower as broad as it is important
LANTERNS = np.array([(-1.40, -2.75, 36.6), (1.40, -2.75, 36.6)]) * SCALE + CHURCH
BACK = 26.0  # the town stands this much further off than `ground` has it


def church():
    """Christ Church, as in the old prints: a square tower of brick, three tiers of white-painted wood, a spire."""
    w, z1 = 8.4, 31.0
    h = w / 2
    made = [box(-h, h, -h, h, -6, z1, -.02)]
    for z in (9.4, 17.0, 24.4):  # courses of stone
        made.append(box(-h - .16, h + .16, -h - .16, h + .16, z, z + .42, 10.62))
    for z, t in ((z1 - .9, .3), (z1 - .5, .55), (z1 - .1, .8)):  # the cornice
        made.append(box(-h - t, h + t, -h - t, h + t, z, z + .42, 10.55 + .3 * t))
    for s in (-1, 1):  # corners
        for k in range(34):
            q = (.95, .65)[k % 2]
            made.append(box(*sorted((s * h, s * (h - q))), -h - .05, -h, -5 + k * 1.02, -5 + k * 1.02 + .8, 10.34))
    made.append(sash(0, 1.0, 2.6, 5.2, -h, True, .3, .3, False))
    for z in (11.4, 19.0):
        made.append(sash(0, z, 1.9, 4.2, -h, True, .26, .32))
    made.append(sash(0, 26.0, 1.5, 3.2, -h, True, .24, .3))

    # the first tier: the lantern chamber, open arches
    a, z2, z3 = 3.0, z1 + .5, 41.2
    for x in (-1, 1):
        for y in (-1, 1):
            made.append(box(*sorted((x * a, x * (a - .62))), *sorted((y * a, y * (a - .62))), z2, z3, 0))
    made += [box(-.42, .42, -a, -a + .6, z2, z3, 0), box(-.42, .42, a - .6, a, z2, z3, 0), box(-a, -a + .6, -.42, .42, z2, z3, 0), box(a - .6, a, -.42, .42, z2, z3, 0)]
    made += [box(-a, a, -a, a, z2, z2 + 2.6, 0), box(-a, a, -a, a, z3 - 1.7, z3, 0)]
    for s in (-1, 1):  # the heads of the arches
        x0, r, zz = s * 1.4, .98, z3 - 2.7
        q = np.linspace(0, math.pi, 13)
        for y, flip in ((-a, 0), (a, 1)):
            for u, v in zip(q, q[1:]):
                made.append(poly([(x0 + r * math.cos(u), y, zz + r * math.sin(u)), (x0 + r * math.cos(u), y, z3 - 1.6), (x0 + r * math.cos(v), y, z3 - 1.6), (x0 + r * math.cos(v), y, zz + r * math.sin(v))][::1 if flip else -1], 0))
            for u, v in zip(q, q[1:]):  # a light moulding round it
                made.append(poly([((r + k) * math.cos(c) + x0, y - .05, zz + (r + k) * math.sin(c)) for c, k in ((u, 0), (v, 0), (v, .2), (u, .2))], 10.36))
        made.append(poly([(x0 - .99, -a + .5, z2 + 2.6), (x0 + .99, -a + .5, z2 + 2.6), (x0 + .99, -a + .5, z3 - 1.6), (x0 - .99, -a + .5, z3 - 1.6)], BLACK))
    made.append(box(-a - .1, a + .1, -a - .1, a + .1, z2 + 2.45, z2 + 2.7, 10.4))
    for k in range(13):  # its rail and balusters, on the brick tower's edge
        x = (k / 12 * 2 - 1) * (h + .3)
        made.append(box(x - .09, x + .09, -h - .42, -h - .24, z1 + .3, z1 + 1.7, 10.34))
    made.append(box(-h - .5, h + .5, -h - .46, -h - .2, z1 + 1.6, z1 + 1.85, 10.42))
    for s in (-1, 1):  # urns on the corners
        made.append(moved(lathe([(.34, 0), (.34, .3), (.14, .5), (.42, 1.2), (.3, 1.7), (.1, 1.9), (.16, 2.2), (0, 2.6)], 12, .12), (s * (h + .3), -h - .3, z1 + .3)))
    for z, t in ((z3, .3), (z3 + .38, .62)):
        made.append(box(-a - t, a + t, -a - t, a + t, z, z + .42, 10.62 + .2 * t))

    # the second tier, eight-sided, and the third
    def tier(r, z0, z1, bias=0.0):
        return lathe([(r, z0), (r, z1)], 8, bias, TAU / 16)
    z4 = 45.8
    made += [tier(2.25, z3 + .7, z4)]
    for q in range(-1, 2):
        b = q * TAU / 8
        made.append(moved(sash(0, z3 + 1.4, .85, 2.7, -2.25 * math.cos(TAU / 16), True, .15, .34), turn=turn_z(b)))
    made += [lathe([(2.3, z4 - .1), (2.75, z4 + .2), (2.75, z4 + .5), (2.2, z4 + .6)], 8, 10.36, TAU / 16)]
    z5 = 48.6
    made += [tier(1.55, z4 + .5, z5), lathe([(1.6, z5 - .1), (1.95, z5 + .15), (1.95, z5 + .4), (1.5, z5 + .5)], 8, 10.36, TAU / 16)]
    for q in range(-1, 2):
        made.append(moved(poly([(-.3, -1.46, z4 + 1.0), (.3, -1.46, z4 + 1.0), (.3, -1.46, z5 - .7), (-.3, -1.46, z5 - .7)], BLACK), turn=turn_z(q * TAU / 8)))
    made += [lathe([(1.45, z5 + .4), (.92, z5 + 3.6), (.48, z5 + 7.6), (.1, z5 + 11.4)], 8, .02, TAU / 16)]
    top = z5 + 11.4
    made += [bar((0, 0, top - .3), (0, 0, top + 3.6), .07, .05, 6, BLACK), moved(lathe([(0, 0), (.42, .3), (.5, .6), (.42, .9), (0, 1.2)], 12, .2), (0, 0, top))]
    made += [poly([(-1.5, 0, top + 2.3), (.7, 0, top + 2.45), (1.3, 0, top + 2.75), (.7, 0, top + 3.05), (-1.5, 0, top + 3.2), (-1.0, 0, top + 2.75)], BLACK)]

    # the body of the church, behind and to the right
    body = house(np.random.default_rng(3), 17, 34, 14.5, 7.5, gable=True, chimneys=0, windows=False, bias=-.02)
    made.append(moved(body, (0, h + 17 - 2, 0)))
    for x in (-6.3, 6.3):
        made += [sash(x, 1.5, 1.5, 4.0, h - 2, True, .22, .28), sash(x, 8.2, 1.5, 4.2, h - 2, True, .22, .28)]
    return moved(join(*made), CHURCH, None, SCALE)


def chambers():
    """What is seen through the two arches when a lantern hangs there: for each a panel just before the dark."""
    made = []
    for s in (-1, 1):
        x0, y, r = s * 1.4, -2.49, .97
        q = np.linspace(0, math.pi, 13)
        made.append(moved(poly([(x0 - r, y, 34.1), (x0 + r, y, 34.1), *((x0 + r * math.cos(a), y, 38.5 + r * math.sin(a)) for a in q)], 0), CHURCH, None, SCALE))
    return made


def lantern():
    """A tin lantern about its flame: a roof, a floor and a ring to carry it by, black against the light."""
    return join(lathe([(0, .95), (.05, .82), (.36, .50), (.36, .44), (0, .44)], 12, BLACK), lathe([(0, -.44), (.34, -.44), (.34, -.36), (0, -.36)], 12, BLACK),
                tube([(.16 * math.cos(a), 0, 1.02 + .16 * math.sin(a)) for a in np.linspace(0, TAU, 13)], .02, 4, BLACK))


def ground(x, y):
    """The North End rises from its wharves to Copp's Hill."""
    y = np.asarray(y, float)
    return 1.4 + 9.5 * np.clip((y - 150) / 75, 0, 1) ** 1.2 * np.exp(-((np.asarray(x, float) - 38) / 70.0) ** 2) + 2.0 * np.clip((y - 150) / 60, 0, 1)


def town():
    """Near: the wharves and what stands on them. Then row over row up the hill. Returns the near rows and the far ones."""
    rng = np.random.default_rng(1775)
    near, far = [], []
    for y, x0, x1, tall in ((146, -92, 128, (5.4, 7.6)), (158, -110, 140, (6, 8.6)), (170, -120, 150, (6.2, 9.4)), (184, -130, 160, (6.5, 9.6)), (202, -140, 175, (6.5, 9.5)), (226, -150, 190, (6.5, 9.8))):
        x = x0 + rng.uniform(0, 5)
        while x < x1:
            w = rng.uniform(7.5, 13.5)
            d = rng.uniform(8, 11)
            h = rng.uniform(*tall)
            gable = rng.random() < .42
            rise = (w if gable else d) * rng.uniform(.38, .56)
            z = float(ground(x + w / 2, y))
            clear = abs(x + w / 2 - CHURCH[0]) > w / 2 + (5.5 if y > 160 else 0) and not (y > 172 and abs(x + w / 2 - CHURCH[0]) < 16)
            if y < 165 and abs(x + w / 2 - CHURCH[0]) < 13:  # low before the church, so that the tower stands on something
                h, rise = min(h, 5.0), min(rise, 2.6)
            if clear and rng.random() < (.86 if y < 150 else .94):
                turn = rng.uniform(-.24, .24)
                s = house(rng, w, d, h, rise, gable=gable, floors=2 if h < 8.2 else 3, bays=max(2, int(w / 2.6)), chimneys=rng.integers(1, 3), bias=rng.uniform(-.03, .05), windows=y < 215)
                (near if y < 165 else far).append(moved(s, (x + w / 2, y + rng.uniform(-2, 2), z), turn_z(turn)))
            x += w + rng.uniform(-.6, 3.2) * (1.6 if y < 150 else 1)
    # wharves, reaching into the water
    for x, w, out in ((-20, 13, 10), (6, 9, 8), (33, 16, 19), (62, 11, 10), (88, 14, 17), (116, 12, 9)):
        near.append(box(x - w / 2, x + w / 2, 140 - out, 142, .9, 1.65, .02, .06))
        near.append(box(x - w / 2 - .1, x + w / 2 + .1, 140 - out - .25, 140 - out, 1.25, 1.75, 10.3))
        for _ in range(4):  # barrels and bales
            q, r = rng.uniform(-w / 2 + 1, w / 2 - 1), rng.uniform(.4, .6)
            near.append(moved(lathe([(0, 0), (r * .8, 0), (r, .6), (r * .8, 1.2), (0, 1.2)], 10, .06), (x + q, 140 - out + rng.uniform(1.2, 4), 1.65)))
    near.append(box(-160, 210, 141, 260, -2, 1.3, -.05, -.05))
    x = np.linspace(-170, 220, 60)
    hill = np.array([[(q, y, float(ground(q, y)) - .4) for q in x] for y in (141, 150, 165, 180, 200, 230, 270)])
    near.append(sheet(hill, hill[..., 1] * .5, -.1))
    # two sloops at their moorings
    for x, y, s in ((68, 122, 1.0), (97, 128, .85)):
        near.append(moved(sloop(), (x, y, 0), turn_z(.3 if x > 80 else 2.9), s))
    # the other steeples, small and far, and the hills behind
    for x, y, s in ((-66, 300, .72), (96, 285, .62), (150, 330, .7)):
        z = 6
        far.append(moved(join(box(-3, 3, -3, 3, 0, 26, -.02), box(-3.3, 3.3, -3.3, 3.3, 25.4, 26.4, 10.25), box(-2, 2, -2, 2, 26, 33, 0), box(-2.3, 2.3, -2.3, 2.3, 32.6, 33.4, 10.25),
                              lathe([(1.7, 33.4), (.9, 39), (.08, 50)], 8, .02)), (x, y, z), turn_z(.2), s))
    return moved(join(*near), (0, BACK, 0)), moved(join(*far), (0, BACK, 0))


def sloop():
    n = 24
    u = np.linspace(-1, 1, n)
    v = np.linspace(0, 1, 7)
    half = 2.1 * (1 - np.abs(u) ** 2.6) ** .8 + .02
    p = np.stack([np.repeat((u * 7.5)[:, None], 7, 1), half[:, None] * (.55 + .45 * np.sqrt(v)), (1.3 + .7 * u * u)[:, None] * v - .2], -1)
    count = np.repeat(v[None] * 1.4, n, 0)
    hull = join(sheet(p, count, .0), sheet(p * (1, -1, 1), count, .0, True))
    return join(hull, bar((1.2, 0, .5), (1.0, 0, 15.5), .16, .08, 6, BLACK), bar((1.2, 0, 2.1), (-7.4, 0, 3.0), .12, .08, 6, BLACK), bar((1.1, 0, 10.5), (-4.4, 0, 13.4), .1, .06, 6, BLACK),
                bar((7, 0, 1.7), (11.5, 0, 2.9), .12, .06, 6, BLACK), tube([(1.2, 0, 2.5), (-3, 0, 2.75), (-7.2, 0, 3.3)], [.3, .36, .15], 8, .12),
                bar((1.0, 0, 15), (11.4, 0, 2.9), .025, None, 3, BLACK), bar((1.0, 0, 11), (7, 0, 1.7), .025, None, 3, BLACK),
                *(bar((1.1, 0, 11), (.6 - .5 * k, s * 2, 1.3), .025, None, 3, BLACK) for k in range(3) for s in (-1, 1)))


# ------------------------------------------------------------------------------------------- HMS Somerset
def hull_point(u, v):
    """The ship's side: u from the stern (-1) to the bow (1), v from under the water (0) to the rail (1). Port is +y."""
    u, v = np.asarray(u, float), np.asarray(v, float)
    rail = 7.4 + 1.1 * u * u + 2.5 * _step(-u, .28, .34) + 1.2 * _step(-u, .66, .72) + .9 * _step(u, .70, .76)
    z = -1.2 + (rail + 1.2) * v
    fore = np.clip((u - .35) / .65, 0, 1)
    aft = np.clip((-u - .45) / .55, 0, 1)
    wide = 6.5 * (1 - fore ** 2.4) * (1 - .34 * aft ** 1.8)
    low = 1 - .42 * aft * np.clip(1 - z / 4.5, 0, 1) ** 1.3 - .5 * fore * np.clip(1 - z / 7, 0, 1)
    tumble = 1 - .16 * np.clip((z - 2.6) / 7, 0, 1.4) ** 1.4
    x = 22 * u + 2.0 * fore ** 3 * np.clip(z / 8, 0, 1.2) - 1.3 * aft ** 4 * np.clip(z / 9, 0, 1.3)
    return np.stack(np.broadcast_arrays(x, np.maximum(wide * low * tumble, .06), z), -1)


def _step(x, a, b):
    t = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def deck_line(u, z):
    """The v at which the side is at height z over the water."""
    v = np.linspace(0, 1.05, 200)
    zz = hull_point(u, v)[:, 2]
    return float(np.interp(z, zz, v))


def ship():
    """Hull and spars (lit), and the rigging (ink)."""
    lit, ink = [], []
    u, v = np.linspace(-1, 1, 90), np.linspace(0, 1, 34)
    U, V = np.meshgrid(u, v, indexing="ij")
    p = hull_point(U, V)
    sheer = 1.0 * U * U  # planks and paint run with the sheer
    level = p[..., 2] - sheer
    paint = np.where((level > 2.9) & (level < 6.9), .16, 0) + np.where((level > 4.55) & (level < 5.05), -.22, 0) - np.where(level < 1.3, .10, 0)
    lit += [sheet(p, level, paint, True), sheet(p * (1, -1, 1), level, paint)]
    for z0, z1, out in ((2.35, 2.95, .12), (6.75, 7.1, .1)):  # wales and rails
        for s in (1, -1):
            q = np.stack([[hull_point(a, deck_line(a, zz + a * a)) + (0, out, 0) for zz in (z0, z1)] for a in np.linspace(-.99, .97, 70)])
            lit.append(sheet(q * (1, s, 1), (np.linspace(0, 44, 70)[:, None]), .16 if z0 > 5 else -.02, s > 0))
    for s in (1, -1):
        q = np.stack([[hull_point(a, 1) + (0, dy, dz) for dy, dz in ((.12, -.3), (.14, .06), (-.3, .06))] for a in np.linspace(-1, .98, 120)])
        lit.append(sheet(q * (1, s, 1), 0, 10.85, s > 0))

    def port(a, z, w, h, lid=True):
        """A gun port at u=a, height z above the sheer line, and its lid held up."""
        zz = z + a * a
        for s in (1, -1):
            c = [hull_point(a + dx * w / 44, deck_line(a, zz + dz * h)) * (1, s, 1) for dx, dz in ((-1, 0), (1, 0), (1, 1), (-1, 1))]
            out = np.array((0, s * .07, 0))
            lit.append(poly([q + out for q in c], BLACK))
            fr = [hull_point(a + dx * (w + .3) / 44, deck_line(a, zz + dz)) * (1, s, 1) + (0, s * .04, 0) for dx, dz in ((-1, -.15), (1, -.15), (1, h + .15), (-1, h + .15))]
            lit.append(poly(fr, 10.28))
            if lid:
                up = [c[3] + out, c[2] + out, c[2] + (0, s * .85, .42), c[3] + (0, s * .85, .42)]
                lit.append(poly(up, 10.30))
                ink.append(poly([q - (0, 0, .05) for q in up], BLACK))
                a0 = (c[0] + c[1]) / 2 + (0, 0, .42)
                ink.append(bar(a0, a0 + (0, s * 1.35, .03), .2, .15, 8, BLACK))
    for k in range(13):
        port(-.84 + k * .134, 3.25, .5, 1.05)
    for k in range(13):
        port(-.90 + k * .134, 5.45, .45, .95)
    for k in range(6):
        port(-.90 + k * .1, 8.0, .4, .8, False)

    # the stern: two rows of lights, a gallery, the taffrail, three lanterns
    def stern(y, z):
        """The point of the transom at y (-1 to 1 of its half width there) and height z."""
        q = hull_point(-1, deck_line(-1, z))
        return np.array((q[0] - .12 - .10 * (z - 4) + .5 * y * y, y * q[1], z))
    zs, ys = np.linspace(-.5, 12.4, 22), np.linspace(-1, 1, 13)
    lit.append(sheet(np.array([[stern(y, z) for y in ys] for z in zs]), zs[:, None], -.02, True))
    for z0, h in ((5.0, 1.5), (7.9, 1.6)):
        for k in range(7):
            y = (k - 3) / 3.7
            lit.append(poly([stern(y + dy, z0 + dz) - (.10, 0, 0) for dy, dz in ((-.115, -.12), (.115, -.12), (.115, h + .12), (-.115, h + .12))][::-1], 10.42))
            for cy in (-.047, .047):
                for cz in (0, .5):
                    lit.append(poly([stern(y + cy + dy, z0 + (cz + dz) * h) - (.16, 0, 0) for dy, dz in ((-.04, .03), (.04, .03), (.04, .47), (-.04, .47))][::-1], BLACK))
        for z, t in ((z0 - .55, .25), (z0 + h + .3, .3)):
            lit.append(sheet(np.array([[stern(y * 1.05, zz) - (o, 0, 0) for y in ys] for zz, o in ((z, .1), (z, .1 + t), (z + .22, .1 + t), (z + .22, .1))]), 0, 10.75, True))
    top = np.array([[stern(y, 12.3) + (0, 0, dz + .9 * (1 - y * y)) - (.1, 0, 0) for y in ys] for dz in (0, .35)])
    crown = np.array([stern(y, 11.0) - (.05, 0, 0) for y in ys])
    lit += [sheet(top, 0, 10.85, True), sheet(np.array([crown + (top[0] - crown) * q for q in np.linspace(0, 1, 5)]), np.linspace(0, 1.6, 5)[:, None], .06, True)]
    for y in (-.7, 0, .7):
        b = stern(y, 12.3) + (-.5, 0, .9 * (1 - y * y))
        lit.append(moved(lathe([(.1, 0), (.12, .5), (.42, .8), (.52, 1.6), (.3, 1.9), (.05, 2.3)], 8, SPAR), b))
    for s in (1, -1):  # quarter galleries
        q = [hull_point(-.95, deck_line(-.95, z)) * (1, s, 1) for z in (4.4, 5.2, 9.6, 10.8)]
        lit.append(tube(q, [.2, 1.15, 1.15, .2], 10, .12))
        for z in (5.5, 8.2):
            for dx in (-.55, .1):
                b = hull_point(-.95, deck_line(-.95, z)) * (1, s, 1) + (dx, s * 1.18, 0)
                lit.append(poly([b, b + (.5, 0, 0), b + (.5, 0, 1.3), b + (0, 0, 1.3)][::-s], BLACK))
    deck = np.array([[hull_point(a, .86) * (1, s, 1) for s in (-1, 1)] for a in np.linspace(-1, .97, 40)])
    ink.append(sheet(deck, 0, BLACK, True))

    # beakhead, figurehead, bowsprit
    bow = hull_point(.99, .75) * (1, 0, 1)
    lit += [tube([bow + (-1, 0, -4.5), bow + (1.6, 0, -2.4), bow + (4.0, 0, .2), bow + (4.9, 0, 1.6)], [.35, .45, .42, .3], 8, SPAR),
            tube([bow + (-.5, .8, -.4), bow + (2.4, .5, -.4), bow + (4.4, .2, .9)], .12, 6, 10.3), tube([bow + (-.5, -.8, -.4), bow + (2.4, -.5, -.4), bow + (4.4, -.2, .9)], .12, 6, 10.3)]
    foot, cap, end = bow + (-1, 0, 1.2), bow + (12.2, 0, 7.4), bow + (22.5, 0, 12.3)
    lit += [tube([foot, cap], [.46, .32], 10, SPAR), tube([cap - (3, 0, 1.2), end], [.2, .1], 8, SPAR)]
    ink += [bar(cap, cap - (0, 0, 3.6), .1, .05, 6, BLACK), bar(cap + (-2.8, -5.0, -1.4), cap + (-2.8, 5.0, -1.4), .14, None, 6, BLACK)]

    rope = lambda a, b, r=.034, sag=0.0: ink.append(  # noqa: E731
        bar(a, b, r * 1.75, None, 4, BLACK) if not sag else tube([np.asarray(a) + (np.asarray(b) - a) * q - (0, 0, 4 * sag * q * (1 - q)) for q in np.linspace(0, 1, 9)], r * 1.75, 4, BLACK))

    brace = -.42  # the yards are braced a little round
    tops = {}
    for name, x, k, base in (("fore", 14.2, .93, 8.6), ("main", -.8, 1.0, 7.4), ("mizzen", -13.6, .80, 10.6)):
        rake = {"fore": .01, "main": -.02, "mizzen": -.045}[name]
        at = lambda z, x=x, rake=rake: np.array((x + rake * z, 0, z))  # noqa: E731
        z1, z2, z3, z4 = 18.0 * k + 1.0, 30.0 * k + .6, 38.0 * k, 43.0 * k
        tops[name] = (at(z1), at(z2), at(z3), at(z4))
        lit += [tube([at(base - 3), at(z1 + 1.6)], [.50 * k, .38 * k], 10, SPAR), tube([at(z1 - 1.2) + (.45, 0, 0), at(z2 + .8) + (.3, 0, 0)], [.31 * k, .22 * k], 8, SPAR),
                tube([at(z2 - .8) + (.55, 0, 0), at(z4) + (.45, 0, 0)], [.19 * k, .09], 8, SPAR)]
        t = at(z1)
        lit += [box(t[0] - 1.5 * k, t[0] + 1.7 * k, -2.5 * k, 2.5 * k, z1 - .2, z1 + .15, BLACK, 10.7), box(t[0] - 1.4 * k, t[0] - 1.25 * k, -2.4 * k, 2.4 * k, z1 + .85, z1 + 1.05, BLACK)]
        ink += [bar(at(z2) + (0, -1.3 * k, 0), at(z2) + (0, 1.3 * k, 0), .1, None, 6, BLACK), moved(lathe([(0, 0), (.2, .12), (0, .3)], 8, BLACK), at(z4) + (.45, 0, 0))]
        yards = [(15.0 * k + .9, 12.6 * k, .27, .52), (27.0 * k + .5, 8.6 * k, .19, .4), (35.2 * k, 5.4 * k, .12, .24)]
        c, s = math.sin(brace), math.cos(brace)
        for i, (z, half, r, sail) in enumerate(yards):
            m = at(z) + (.62, 0, 0)
            q = np.linspace(-1, 1, 15)
            line = np.array([m + (c * half * a, s * half * a, 0) for a in q])
            lit.append(tube(line, r * (1 - .55 * np.abs(q) ** 1.5), 8, SPAR))
            if name != "mizzen" or i:  # the sail, rolled up along the yard and tied
                a = np.linspace(-.93, .93, 57)
                fat = sail * k * (1 - .62 * np.abs(a) ** 1.7) * (.80 + .20 * np.abs(np.cos(a * half * 1.55)))
                line = np.array([m + (.12, 0, r + .16) + (c * half * b, s * half * b, f * .3 - .10 * abs(math.sin(b * half * 1.5))) for b, f in zip(a, fat)])
                lit.append(tube(line, fat, 10, .30))
            for sgn in (-1, 1):
                tip = m + (sgn * c * half * .97, sgn * s * half * .97, 0)
                hang = at({0: z1, 1: z2, 2: z4}[i] + (1.2 if i < 2 else -.6))
                rope(tip, hang, .026)
                rope(tip, m + (sgn * c * half * .35, sgn * s * half * .35, -.55), .022, .25)  # foot-ropes
                back = {"fore": "main", "main": "mizzen", "mizzen": "main"}[name]
                to = {"fore": np.array((-.8, sgn * .5, 12.0 + 9 * i)), "main": np.array((-13.6, sgn * .5, 12.0 + 7 * i)), "mizzen": np.array((-.8, sgn * .5, 13.0 + 8 * i))}[name]
                del back
                rope(tip, to, .024, .5)
        n = 8 if name != "mizzen" else 6
        for sgn in (-1, 1):  # shrouds and ratlines
            feet = []
            for j in range(n):
                xx = x + .9 - 5.6 * k * (j + .3) / n
                y = hull_point(xx / 22, .97)[1] + .35
                feet.append(np.array((xx, sgn * y, hull_point(xx / 22, .97)[2] - .4)))
                rope(feet[-1], at(z1 - .5) + (0, sgn * .35, 0), .040)
            for q in np.arange(.05, .93, .052 / k):
                a, b = (f + (at(z1 - .5) + (0, sgn * .35, 0) - f) * q for f in (feet[0], feet[-1]))
                rope(a, b, .020)
            lit.append(box(x - 5.6 * k, x + 1.4, *sorted((sgn * (feet[0][1] * sgn - .5), sgn * (feet[0][1] * sgn + .15))), feet[0][2] - .25, feet[0][2] - .05, 10.24))
            f2 = [at(z1) + (.9 * k - .75 * k * j, sgn * 2.4 * k, .1) for j in range(5)]
            for f in f2:
                rope(f, at(z2 - .3) + (.2, sgn * .2, 0), .028)
            for q in np.arange(.06, .92, .075 / k):
                a, b = (f + (at(z2 - .3) + (.2, sgn * .2, 0) - f) * q for f in (f2[0], f2[-1]))
                rope(a, b, .017)
            for j, z in enumerate((z2, z3, z4 - .8)):  # backstays
                rope(at(z) + (.3, 0, 0), feet[-1] + (-1.2 - 1.1 * j, 0, -.1), .030)
    f, m, z = tops["fore"], tops["main"], tops["mizzen"]
    for a, b, r in ((f[0], cap - (3, 0, 1.4), .06), (f[1], cap, .042), (f[2], end - (5, 0, 2.4), .034), (f[3], end, .03), (m[0], np.array((12.6, 0, 9.0)), .06), (m[1], f[0] + (0, 0, 1), .042),
                    (m[2], f[1], .034), (m[3], f[2], .028), (z[0], np.array((-2.5, 0, 9.5)), .045), (z[1], m[0] + (0, 0, 1), .034), (z[2], m[1], .028), (end, bow + (3, 0, -1.6), .035), (cap, bow + (2, 0, -2.4), .045)):
        rope(a, b, r)
    # the mizzen's gaff and boom, the ensign's staff
    lit += [tube([(-14.6, 0, 13.4), (-24.5, 0, 14.6)], [.2, .12], 8, SPAR), tube([(-14.9, 0, 19.6), (-23.0, 0, 25.0)], [.17, .09], 8, SPAR),
            tube([(-14.8, 0, 13.9), (-19, 0, 14.6), (-23.6, 0, 15.0)], [.42, .4, .16], 8, .24)]
    rope((-23, 0, 25.0), z[1], .026)
    rope((-24.4, 0, 14.6), z[1], .026)
    ink.append(bar((-23.2, 0, 12), (-25.4, 0, 22.5), .1, .06, 6, BLACK))
    rope(bow + (.5, -1.2, -2.6), (47, -4, -1), .06, 1.2)  # the cable
    return join(*lit), join(*ink), m[3] + (.45, 0, 0)


# ------------------------------------------------------------------------------------------- the rowing boat
HALF, BEAM = 3.15, .86


def boat_side(u, v):
    """The boat's side: u from the stern (-1) to the bow (1), v from the keel (0) to the gunwale (1)."""
    u, v = np.asarray(u, float), np.asarray(v, float)
    top = .47 + .34 * np.clip(u, 0, 1) ** 2.2 + .16 * np.clip(-u, 0, 1) ** 2.4
    fore, aft = np.clip(u, 0, 1), np.clip(-u, 0, 1)
    wide = BEAM * (1 - fore ** 2.5) * (1 - .46 * aft ** 2.6) + .015
    keel = -.20 + .22 * fore ** 5 + .06 * aft ** 3
    z = keel + (top - keel) * v ** 1.25
    y = wide * np.sin(np.clip(v, 0, 1) * math.pi / 2) ** (.80 + .5 * fore)
    x = HALF * u + .26 * fore ** 4 * v - .16 * aft ** 4 * v
    return np.stack(np.broadcast_arrays(x, y, z), -1)


def rowboat():
    u, v = np.linspace(-1, 1, 72), np.linspace(0, 1, 22)
    U, V = np.meshgrid(u, v, indexing="ij")
    p = boat_side(U, V)
    strake = V * .84
    made = [sheet(p, strake, .02, True), sheet(p * (1, -1, 1), strake, .02)]
    inner = p * (.985, .95, 1) + (0, 0, .015)
    made += [marked(sheet(inner, strake, 0), -.10), marked(sheet(inner * (1, -1, 1), strake, 0, True), -.10)]
    end = boat_side(np.full(12, -1.0), np.linspace(0, 1, 12))
    made.append(sheet(np.stack([end, end * (1, -1, 1)], 1), np.linspace(0, .84, 12)[:, None], .05))
    for s in (1, -1):  # the gunwale, a light line, and a rubbing strake
        q = boat_side(u, 1.0) * (1, s, 1) + (0, 0, .015)
        made.append(tube(q, .030, 8, 10.95))
        q = boat_side(u[2:-1], .80) * (1, s, 1) + (0, s * .012, 0)
        made.append(tube(q, .012, 6, 10.5))
    made.append(tube([(HALF - .02, 0, -.1), (HALF + .2, 0, .4), (HALF + .27, 0, .93)], [.035, .040, .034], 8, 10.80))
    for x, w in ((-2.35, .34), (-1.25, .24), (.25, .24), (1.95, .30)):  # thwarts
        y = float(min(boat_side((x + q) / HALF, .55)[1] for q in (-w / 2, w / 2))) * .95
        made.append(box(x - w / 2, x + w / 2, -y, y, .25, .285, .15))
    for x in PINS:  # thole pins
        for s in (1, -1):
            q = boat_side(x / HALF, 1) * (1, s, 1)
            for d in (-.055, .055):
                made.append(bar(q + (d, 0, 0), q + (d, 0, .10), .013, None, 6, BLACK))
    return join(*made)


SEATS = (-1.25, .25)
PINS = tuple(s - .40 for s in SEATS)  # astern of the rower, who faces astern


def oar():
    """Along +x: the handle at -0.80, the pin at 0, the blade's end at 2.15. Its blade stands upright."""
    q = np.linspace(1.35, 2.15, 13)
    wide = np.interp(q, [1.35, 1.6, 2.08, 2.13, 2.15], [.021, .060, .078, .070, .05])
    blade = moved(tube(np.column_stack([q, np.zeros((13, 2))]), wide, 10, 10.80), scale=(1, .22, 1))
    return join(tube([(-.80, 0, 0), (-.62, 0, 0), (-.6, 0, 0), (0, 0, 0), (1.45, 0, 0)], [.017, .017, .026, .030, .021], 8, 10.62), blade)


# ------------------------------------------------------------------------------------------- people: rounded parts grown together
def capsule(p, a, b, r0, r1):
    a, b = np.asarray(a, float), np.asarray(b, float)
    d = b - a
    t = np.clip(((p - a) @ d) / (d @ d), 0, 1)
    return np.linalg.norm(p - a - t[..., None] * d, axis=-1) - (r0 + (r1 - r0) * t)


def ellipsoid(p, c, r):
    r = np.asarray(r, float)
    q = (p - np.asarray(c, float)) / r
    k = np.linalg.norm(q, axis=-1)
    return (k - 1) * r.min() * .5 + (k - 1) * k / np.maximum(np.linalg.norm(q / r, axis=-1), 1e-6) * .5


def melt(fields, k):
    f = fields[0]
    for g in fields[1:]:
        h = np.clip(.5 + .5 * (g - f) / k, 0, 1)
        f = g + (f - g) * h - k * h * (1 - h)
    return f


def skin(field, low, high, step=.016, along=(0, 0, 1), bias=0.0):
    """The surface where `field(points)` is 0, one point a cell of a grid (surface nets)."""
    axes = [np.arange(a, b + step, step) for a, b in zip(low, high)]
    f = field(np.stack(np.meshgrid(*axes, indexing="ij"), -1))
    corner = np.array([(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)])
    m = np.array(f.shape) - 1
    pick = lambda o: f[o[0]:m[0] + o[0], o[1]:m[1] + o[1], o[2]:m[2] + o[2]]  # noqa: E731
    total, hits = np.zeros((*m, 3)), np.zeros(tuple(m))
    for a in range(8):
        for axis in range(3):
            if corner[a][axis]:
                continue
            b = corner[a].copy()
            b[axis] = 1
            fa, fb = pick(corner[a]), pick(b)
            x = (fa < 0) != (fb < 0)
            t = np.where(x, fa / np.where(x, fa - fb, 1), 0)[..., None]
            total += np.where(x[..., None], corner[a] + t * (b - corner[a]), 0)
            hits += x
    cell = np.full(tuple(m), -1)
    inside = hits > 0
    cell[inside] = np.arange(inside.sum())
    p = np.asarray(low, float) + step * (np.argwhere(inside) + total[inside] / hits[inside][:, None])
    tris = []
    for axis in range(3):
        u, v = (axis + 1) % 3, (axis + 2) % 3
        at = np.argwhere((np.take(f, range(m[axis]), axis) < 0) != (np.take(f, range(1, m[axis] + 1), axis) < 0))
        at = at[(at[:, u] > 0) & (at[:, v] > 0) & (at[:, u] < m[u]) & (at[:, v] < m[v])]
        du, dv = np.eye(3, dtype=int)[u], np.eye(3, dtype=int)[v]
        q = np.stack([cell[tuple((at - s).T)] for s in (du + dv, dv, 0 * du, du)], 1)
        back = f[tuple(at.T)] >= 0
        q[back] = q[back][:, ::-1]
        tris += [q[:, [0, 1, 2]], q[:, [0, 2, 3]]]
    return p, np.vstack(tris), np.column_stack([p @ np.asarray(along, float), np.full(len(p), float(bias))])


UPPER, FORE = .31, .30  # an arm
HIP_Z, NECK = .37, .56  # the hips over the boat's bottom line, the neck over the hips
SHOULDER = np.array((0.0, .205, .475))


def torso(coat=True):
    """From the hips up, about the hips; faces +x."""
    def f(p):
        parts = [ellipsoid(p, (0, 0, .02), (.17, .19, .13)), capsule(p, (0, 0, .05), (.01, 0, .34), .135, .165), ellipsoid(p, (.005, 0, .40), (.135, .215, .13)),
                 capsule(p, (0, -.17, .47), (0, .17, .47), .072, .072), capsule(p, (.0, 0, .47), (.015, 0, .60), .062, .055)]
        body = melt(parts, .07)
        return melt([body, ellipsoid(p, (.02, 0, .535), (.09, .10, .035))], .02)  # the neckcloth
    return skin(f, (-.24, -.33, -.14), (.24, .33, .62), .014, (0, .80, .60), -.085)


def head(hat):
    """About the neck's top; faces +x."""
    def f(p):
        skull = melt([ellipsoid(p, (.0, 0, .115), (.098, .078, .115)), ellipsoid(p, (.035, 0, .055), (.062, .055, .07)), capsule(p, (.092, 0, .09), (.106, 0, .066), .010, .014)], .03)
        hair = melt([ellipsoid(p, (-.03, 0, .10), (.088, .086, .10)), capsule(p, (-.095, 0, .05), (-.115, 0, -.13), .022, .012)], .03)
        parts = [skull, hair, capsule(p, (0, 0, -.06), (0, 0, .05), .055, .055)]
        if hat == "cap":
            cap = np.maximum(ellipsoid(p, (-.012, 0, .15), (.112, .096, .115)), .135 - p[..., 2])
            return melt([melt(parts, .03), cap], .012)
        return melt(parts, .03)
    made = [skin(f, (-.17, -.13, -.18), (.15, .13, .30), .011, (.2, .7, .68), -.10)]
    if hat != "cap":
        made.append(moved(tricorne(1.12) if hat == "tricorne" else round_hat(), (-.005, 0, .165), np.array([[1, 0, -.10], [0, 1, 0], [.10, 0, 1]])))
    return join(*made)


def tricorne(size=1.0):
    a = np.linspace(0, TAU, 73)
    corner = (.5 + .5 * np.cos(3 * a)) ** 1.5
    q = np.linspace(0, 1, 7)[:, None]
    behind = (.5 - .5 * np.cos(a)) ** 2
    r = .090 + q * (.022 + .112 * corner)
    z = q ** 1.1 * ((.088 + .036 * behind) * (1 - corner) + .054 * corner)
    brim = np.stack([r * np.cos(a), r * np.sin(a) * .95, z], -1)
    c = np.linspace(0, math.pi / 2, 7)[:, None]
    crown = np.stack(np.broadcast_arrays(.092 * np.cos(c) ** .7 * np.cos(a), .084 * np.cos(c) ** .7 * np.sin(a), .105 * np.sin(c)), -1)
    edge = tube(brim[-1], .0060, 6, 10.55)
    return moved(join(sheet(brim, r, -.12), sheet(crown, crown[..., 2], -.12), edge), scale=size)


def round_hat():
    a = np.linspace(0, TAU, 49)
    r, z = np.array([(.17, .012), (.13, .0), (.094, .004), (.090, .05), (.084, .095), (.06, .112), (.0, .115)]).T
    p = np.stack([np.outer(r, np.cos(a)), np.outer(r, np.sin(a)) * .95, np.repeat(z[:, None], 49, 1)], -1)
    return join(sheet(p, z[:, None], -.10), tube(p[0], .0055, 6, 10.5))


def upper_arm():
    return skin(lambda p: capsule(p, (0, 0, 0), (UPPER, 0, 0), .070, .056), (-.10, -.10, -.10), (UPPER + .08, .10, .10), .013, (.12, .75, .65), .34)


def forearm():
    def f(p):
        return melt([capsule(p, (0, 0, 0), (FORE - .06, 0, 0), .050, .040), capsule(p, (FORE - .08, 0, 0), (FORE - .07, 0, 0), .052, .052), ellipsoid(p, (FORE + .01, 0, 0), (.055, .035, .045))], .012)
    return skin(f, (-.08, -.08, -.08), (FORE + .09, .08, .08), .011, (.12, .75, .65), .30)


def legs():
    """A rower's, about the hips: thighs forward, shins down to the stretcher."""
    def f(p):
        return melt([capsule(p, (0, s * .09, 0), (.42, s * .12, .10), .085, .062) for s in (-1, 1)] + [capsule(p, (.42, s * .12, .10), (.70, s * .11, -.22), .058, .045) for s in (-1, 1)], .03)
    return skin(f, (-.12, -.25, -.32), (.80, .25, .22), .02, (0, .8, .6), -.02)


# ------------------------------------------------------------------------------------------- a picture of what stands there, for the water to mirror
def silhouette(shapes, x0, x1, z0, z1, width, height, look=None):
    """How much of each cell of a picture the shapes cover, seen along y: rows from the top, 0 to 1."""
    s = 2
    w, h = width * s, height * s
    grid = np.zeros((h, w), bool)
    for p, t, _ in shapes:
        q = np.column_stack([(p[:, 0] - x0) / (x1 - x0) * w - .5, (z1 - p[:, 2]) / (z1 - z0) * h - .5]) if look is None else look(p, w, h)
        for a, b, c in q[t]:
            lo, hi = np.minimum(np.minimum(a, b), c), np.maximum(np.maximum(a, b), c)
            i0, i1, j0, j1 = max(int(math.ceil(lo[0])), 0), min(int(hi[0]), w - 1), max(int(math.ceil(lo[1])), 0), min(int(hi[1]), h - 1)
            if i1 < i0 or j1 < j0:
                n = max(int(np.abs(hi - lo).max()) + 1, 1)  # thinner than a cell: its longest side, as a line
                for u, v in ((a, b), (b, c)):
                    pts = np.round(u + (v - u) * np.linspace(0, 1, n + 1)[:, None]).astype(int)
                    ok = (pts >= 0).all(1) & (pts[:, 0] < w) & (pts[:, 1] < h)
                    grid[pts[ok, 1], pts[ok, 0]] = True
                continue
            x, y = np.meshgrid(np.arange(i0, i1 + 1), np.arange(j0, j1 + 1))
            e = [(v[0] - u[0]) * (y - u[1]) - (v[1] - u[1]) * (x - u[0]) for u, v in ((a, b), (b, c), (c, a))]
            grid[j0:j1 + 1, i0:i1 + 1] |= ((e[0] >= 0) & (e[1] >= 0) & (e[2] >= 0)) | ((e[0] <= 0) & (e[1] <= 0) & (e[2] <= 0))
    return grid.reshape(height, s, width, s).mean((1, 3))
