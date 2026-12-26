"""A reading room at night: one lamp, then the whole room; the moon crosses the great window while the readers leave,
lamp by lamp, until the moon has the last page to itself.

Units are metres. y runs down the room to the window, x to the right, z up. All that moves follows the clock (`t`), by
the times that stand first. Beside it: `room.slang`, the materials and the air, and `art/`, the pages of the book, which
`pages.py` draws.
"""

import math

import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

# ================================================================ the score, in seconds
LENGTH = 52.0
LAMPS_ON = (2.2, 9.6, 10.35, 11.1, 11.85, 12.6)       # from the near end of the table to the far one
LAMPS_OFF = (45.2, 32.6, 23.4, 29.6, 20.6, 26.6)
MOON = [(0, -8.0, 8.6), (11, -7.6, 8.8), (24, 0.0, 10.0), (37, 6.8, 9.2), (52, 7.9, 8.9)]     # moment, degrees to the right, degrees up

# ================================================================ the room
HALF, SHELF = 4.9, 4.6                  # half the width: to the wall, and to the front of the shelves
BACK, WALL = -9.25, 16.75                # where the room ends behind us, and where the window's wall stands
LAMP_Y0, BAY = 1.15, 2.4                 # the first lamp, and the way to the next: also the length of a bay of shelves
TABLE, TABLE_END, TABLE_HALF = .76, 14.35, .85
GALLERY, SPRING = 3.3, 6.5               # the gallery's floor, and where the vault starts
WIDE, SILL = 3.2, 1.9                    # the window: half its width, and its foot
RIM = TABLE + .33                        # the lower edge of a lamp's shade

t = X.time()
rng = np.random.default_rng(11)
scene = P.Scene(fps=60, background="#02040a", fill_light=0)
add = scene.add


def ease(a, b, x=t):
    return X.smoothstep(x, over=(a, b))


def track(keys, moment=t, rate=60):
    """A value that passes the keys (moment, number...) smoothly, at rest at both ends: a cubic with even slopes."""
    k = np.array(keys, float)
    at, v = k[:, 0], k[:, 1:]
    slope = np.zeros_like(v)
    for i in range(1, len(k) - 1):
        a, b = (v[i] - v[i - 1]) / (at[i] - at[i - 1]), (v[i + 1] - v[i]) / (at[i + 1] - at[i])
        ha, hb = at[i] - at[i - 1], at[i + 1] - at[i]
        turns = a * b <= 0
        slope[i] = np.where(turns, 0, 3 * (ha + hb) / ((2 * hb + ha) / np.where(turns, 1, a) + (hb + 2 * ha) / np.where(turns, 1, b)))
    s = np.arange(int(LENGTH * rate) + 1) / rate
    i = np.clip(np.searchsorted(at, s, side="right") - 1, 0, len(k) - 2)
    h = at[i + 1] - at[i]
    u = np.clip((s - at[i]) / h, 0, 1)[:, None]
    h = h[:, None]
    return (v[i] * (1 + 2 * u) * (1 - u) ** 2 + slope[i] * h * u * (1 - u) ** 2 + v[i + 1] * u * u * (3 - 2 * u) - slope[i + 1] * h * u * u * (1 - u))


def played(values):
    """Samples at 60 a second as expressions of the clock, one for each column."""
    table = X.SampledTable(0, (len(values) - 1) / 60, values)
    return tuple(X.sampled(table, t, k) for k in range(values.shape[1]))


# ---------------------------------------------------------------- how bright each lamp is
def lamp_state(on, off):
    warm = .55 * ease(on, on + .05) - .42 * ease(on + .10, on + .15) + .55 * ease(on + .24, on + .30) + .32 * ease(on + .30, on + 1.1)
    return warm * (1 - .93 * ease(off, off + .07) - .07 * ease(off + .07, off + .55))


lamp = [lamp_state(a, b) for a, b in zip(LAMPS_ON, LAMPS_OFF)]
lamp_y = [LAMP_Y0 + BAY * k for k in range(6)]
lit = sum(lamp[1:], lamp[0])
alone = 1 - ease(LAMPS_ON[0], LAMPS_ON[0] + .5) + ease(LAMPS_OFF[0] + .2, LAMPS_OFF[0] + 3.0)      # the eye without a lamp: the room comes back
NIGHT = .016

# ---------------------------------------------------------------- the moon's way
_m = np.radians(track(MOON))
_moon = np.column_stack([np.sin(_m[:, 0]) * np.cos(_m[:, 1]), np.cos(_m[:, 0]) * np.cos(_m[:, 1]), np.sin(_m[:, 1])])
moon_way = played(_moon)
stars_gone = played(_m)
drift, = played(track([(0, 0), (13, .3), (36, 2.4), (52, 2.8)]))

# ================================================================ materials
made_of = lambda name, **fields: P.ShaderMaterial("room.slang", name, values=fields)  # noqa: E731
effect = lambda name, **fields: P.ShaderEffect("room.slang", name, values=fields)  # noqa: E731
wood = lambda dark, light, along, gloss, board=0.: made_of("Wood", dark=dark, light=light, along=along, gloss=gloss, fine=1., board=board)  # noqa: E731
TOP = wood("#3a190b", "#8a4a22", (0, 1, 0), .39, board=.34)
SIDE = wood("#1f0e07", "#4e2a15", (0, 0, 1), .42)
BOARD = wood("#241108", "#573018", (0, 1, 0), .72)
PLASTER = made_of("Plaster", paint="#1c2f55", worn="#2a4470")
STONE = made_of("Plaster", paint="#8d8371", worn="#a89c86")
BRASS = dict(color="#d9a441", metalness=1.0, roughness=.24)
IRON = dict(color="#16181c", metalness=.7, roughness=.45)


def block(x0, x1, y0, y1, z0, z1, **look):
    return P.Box(abs(x1 - x0), y1 - y0, z1 - z0, **look).move_to(((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))


def lathe(profile, sides=40):
    r, z = np.array(profile, float).T
    a = np.arange(sides) * math.tau / sides
    p = np.stack([np.outer(r, np.cos(a)), np.outer(r, np.sin(a)), np.repeat(z[:, None], sides, 1)], -1).reshape(-1, 3)
    i, j = np.meshgrid(np.arange(len(r) - 1), np.arange(sides), indexing="ij")
    a, b = i * sides + j, i * sides + (j + 1) % sides
    return p, np.stack([a, b, b + sides, a, b + sides, a + sides], -1).reshape(-1, 3)


# ================================================================ floor, walls, vault
add(P.Box(2 * HALF, WALL - BACK, .1, material=made_of("Parquet", dark="#2b140a", light="#6d3f1f", column=.62, plank=.13, gloss=.34))
    .move_to((0, (WALL + BACK) / 2, -.05)))
VAULT = 4.9
add(P.ParametricSurface(lambda u, v: (-VAULT * X.cos(u), v, SPRING + VAULT * X.sin(u)), u_range=(0, math.pi), v_range=(BACK, WALL), resolution=(96, 2), material=PLASTER))
for s in (-1, 1):
    add(block(s * HALF, s * (HALF + .1), BACK, WALL, 0, SPRING, material=SIDE))
add(block(-HALF, HALF, BACK - .1, BACK, 0, SPRING + VAULT, color="#120b08"))


def arch(wide, foot, spring, n=48):
    a = np.linspace(0, math.pi, n)
    return P.Polygon(*[(wide * math.cos(q), spring + wide * math.sin(q), 0) for q in a], (-wide, foot, 0), (wide, foot, 0))


def upright(shape, depth, front, **look):
    """A shape drawn in x and height, `depth` thick, its nearer face at y = `front`."""
    return P.Extrusion(shape, depth, **look).rotate(P.PI / 2, axis=P.RIGHT, about_point=P.ORIGIN).shift((0, front + depth, 0))


wall_shape = P.Polygon(*[(5.1 * math.cos(q), SPRING + 5.1 * math.sin(q), 0) for q in np.linspace(0, math.pi, 64)], (-5.1, -.1, 0), (5.1, -.1, 0))
add(upright(P.Difference(wall_shape, arch(WIDE, SILL, SPRING)), .5, WALL, material=STONE))
add(upright(P.Difference(arch(WIDE + .34, SILL - .1, SPRING), arch(WIDE, SILL, SPRING)), .1, WALL - .1, color="#b9ab90", roughness=.7))
# the window's bars: three lights and a fan over them
bars = [P.Difference(arch(WIDE + .02, SILL - .02, SPRING), arch(WIDE - .1, SILL + .1, SPRING))]
bar = lambda x0, x1, z0, z1: P.Polygon((x0, z0, 0), (x1, z0, 0), (x1, z1, 0), (x0, z1, 0))  # noqa: E731
third = WIDE / 3
bars += [bar(x - .075, x + .075, SILL, SPRING) for x in (-third, third)]
bars += [bar(x - .025, x + .025, SILL, SPRING) for x in (-2 * third, 0, 2 * third)]
bars += [bar(-WIDE, WIDE, SPRING - .08, SPRING + .08)] + [bar(-WIDE, WIDE, z - .025, z + .025) for z in np.linspace(SILL, SPRING, 5)[1:-1]]
ring = lambda r, w: P.Difference(arch(r + w, SPRING - .01, SPRING), arch(r - w, SPRING - .02, SPRING))  # noqa: E731
bars += [ring(1.15, .05), ring(2.25, .03)]
for q in np.linspace(0, math.pi, 9)[1:-1]:
    c, s_, w = math.cos(q), math.sin(q), .03
    bars.append(P.Polygon(*[(r * c + side * w * s_, SPRING + r * s_ - side * w * c, 0) for r, side in ((1.15, -1), (1.15, 1), (WIDE, 1), (WIDE, -1))]))
add(upright(P.Union(*bars), .035, WALL + .16, color="#0c0a09", roughness=1.0))
add(block(-WIDE - .45, WIDE + .45, WALL - .28, WALL + .2, SILL - .2, SILL - .06, color="#b9ab90", roughness=.6))

# ribs of the vault, one over each pilaster, and the cornice they stand on
pilasters = [LAMP_Y0 + BAY * (k - .5) for k in range(-3, 7)]
a = np.linspace(0, math.pi, 72)
rib = P.Polygon(*[(4.95 * math.cos(q), 4.95 * math.sin(q), 0) for q in a], *[(4.72 * math.cos(q), 4.72 * math.sin(q), 0) for q in a[::-1]])
rib = P.Extrusion(rib, .24, color="#a88c55", roughness=.55).rotate(P.PI / 2, axis=P.RIGHT, about_point=P.ORIGIN).shift((0, .12, 0))
add(P.Copies(rib, P.Rows(place=[(0, y, SPRING) for y in pilasters])))
for s in (-1, 1):
    add(block(s * 4.42, s * HALF, BACK, WALL, SPRING - .26, SPRING, material=BOARD), block(s * 4.34, s * HALF, BACK, WALL, SPRING - .06, SPRING + .02, color="#a88c55", roughness=.5))


# the night painted on the vault: gilded stars, some of them in their figures
FIGURES = {"plough": ((3.2, 1.05), 1.0, [(0, 0), (.62, .12), (1.05, .02), (1.55, -.10), (1.72, -.52), (2.45, -.45), (2.42, .02)], [(0, 1), (1, 2), (2, 3), (3, 4), (4, 5), (5, 6), (6, 3)]),
           "queen": ((9.4, 1.18), 1.0, [(0, 0), (.45, .42), (.86, .05), (1.32, .36), (1.70, -.12)], [(0, 1), (1, 2), (2, 3), (3, 4)]),
           "swan": ((5.6, 1.86), 1.1, [(0, 0), (.62, .03), (1.22, .06), (1.95, .10), (.42, .62), (.55, -.62), (.20, 1.05)], [(0, 1), (1, 2), (2, 3), (4, 1), (1, 5), (4, 6)]),
           "hunter": ((10.2, 1.98), 1.0, [(0, .42), (.12, -.30), (.85, .10), (.90, -.02), (.95, -.14), (1.62, .36), (1.70, -.34)], [(0, 1), (0, 2), (1, 4), (2, 3), (3, 4), (2, 5), (4, 6), (5, 6)]),
           "lyre": ((3.9, 2.35), 1.0, [(0, 0), (.25, .16), (.30, -.10), (.78, .20), (.84, -.08)], [(0, 1), (0, 2), (1, 2), (1, 3), (2, 4), (3, 4)])}
on_vault = lambda angle, y, off=.02: np.stack(np.broadcast_arrays((VAULT - off) * np.cos(angle), y, SPRING + (VAULT - off) * np.sin(angle)), -1)  # noqa: E731
star_a, star_y, star_r = list(rng.uniform(.22, math.pi - .22, 420)), list(rng.uniform(BACK, WALL - .3, 420)), list(.034 + .062 * rng.random(420) ** 3)
for (y, middle), k, points, lines in FIGURES.values():
    spots = [(middle + k * across / VAULT, y + k * run) for run, across in points]
    for angle, run in spots:
        star_a.append(angle), star_y.append(run), star_r.append(.135)
    for i, j in lines:
        (a0, y0), (a1, y1) = spots[i], spots[j]
        add(P.Curve3D(on_vault(np.linspace(a0, a1, 9), np.linspace(y0, y1, 9)), thickness=.010, color="#e0b768", metalness=.2, roughness=.45, casts_shadows=False))
star_a = np.array(star_a)
star = P.Extrusion(P.Star(8, outer_radius=1, inner_radius=.42), .18, color="#ffd884", metalness=.25, roughness=.45, casts_shadows=False)
add(P.Copies(star, P.Rows(place=on_vault(star_a, np.array(star_y)), turn=P.quaternion(np.arctan2(-np.cos(star_a), -np.sin(star_a)), P.UP), size=np.array(star_r))))

# ================================================================ shelves in two tiers, the gallery between them
TIERS = ((.12, GALLERY - .28, 7), (GALLERY + .14, SPRING - .32, 6))       # from, to, how many shelves
for s in (-1, 1):
    for y in pilasters:
        for low, high, _ in TIERS:
            add(block(s * 4.50, s * HALF, y - .11, y + .11, low - .12, high + .1, material=SIDE))
    for low, high, count in TIERS:
        for z in np.linspace(low, high, count + 1):
            add(block(s * (SHELF - .02), s * HALF, BACK, WALL, z - .035, z, material=BOARD))
    add(block(s * 3.55, s * HALF, BACK, WALL, GALLERY - .16, GALLERY, material=BOARD), block(s * 3.50, s * 3.62, BACK, WALL, GALLERY - .22, GALLERY + .02, material=BOARD))
    add(P.Line3D((s * 3.56, BACK, GALLERY + .98), (s * 3.56, WALL, GALLERY + .98), thickness=.026, **BRASS),
        P.Line3D((s * 3.56, BACK, GALLERY + .16), (s * 3.56, WALL, GALLERY + .16), thickness=.012, **IRON))
    n = int((WALL - BACK) / .2)
    add(P.Copies(P.Cylinder(radius=.014, height=.96, color="#1a1613", roughness=.8), P.Rows(place=[(s * 3.56, BACK + .2 * k + .1, GALLERY + .5) for k in range(n)])))
    add(P.Copies(P.Sphere(radius=.05, **BRASS), P.Rows(place=[(s * 3.56, y, GALLERY + 1.03) for y in pilasters])))

# a ladder that rolls along them
for y in (8.05, 8.50):
    add(P.Line3D((3.86, y, .05), (4.47, y, 2.98), thickness=.022, color="#7a4a24", roughness=.4), P.Cylinder(radius=.045, height=.03, direction=P.UP, **BRASS).move_to((3.86, y, .045)))
for q in np.linspace(.09, .95, 9):
    add(P.Line3D((3.86 + .61 * q, 8.05, .05 + 2.93 * q), (3.86 + .61 * q, 8.50, .05 + 2.93 * q), thickness=.014, color="#7a4a24", roughness=.4))
add(P.Line3D((4.45, BACK, 2.93), (4.45, WALL, 2.93), thickness=.012, **BRASS))

# the books on them: a dozen shelves of books for each tier, in runs as sets stand, and each shelf of the room is one of them
LEATHER = ["#6b2a1d", "#7d3b22", "#4a2616", "#8a5a2e", "#23364f", "#1d4138", "#5b1f2a", "#a5854f", "#39424f", "#6e6a58", "#2d2438", "#c2ab80"]
LEATHER = np.array([[int(c[i:i + 2], 16) / 255 for i in (1, 3, 5)] for c in LEATHER])
KINDS, SPAN = 12, BAY - .25


def standing(n=6):
    """A book as a mesh of size 1: its spine, round, at x = 0; a face its own points, but round over the spine."""
    q = np.linspace(0, math.pi, n)
    line = np.column_stack([.13 * (1 - np.sin(q)), -.5 * np.cos(q)])
    turn = np.column_stack([-np.sin(q), -.55 * np.cos(q)])
    p, m, f = [], [], []
    for z in (0, 1):
        p += [(x, y, z) for x, y in line]
        m += [(x, y, 0) for x, y in turn / np.linalg.norm(turn, axis=1)[:, None]]
    f += [q for i in range(n - 1) for q in ((i, i + n + 1, i + 1), (i, i + n, i + n + 1))]
    for side, faces in ((-1, ((0, 1, 2), (0, 2, 3))), (1, ((0, 2, 1), (0, 3, 2)))):
        k = len(p)
        p += [(.13, side * .5, 0), (1, side * .5, 0), (1, side * .5, 1), (.13, side * .5, 1)]
        m += [(0, side, 0)] * 4
        f += [tuple(k + c for c in face) for face in faces]
    k = len(p)
    p += [(x, y, 1) for x, y in line] + [(1, .5, 1), (1, -.5, 1)]
    m += [(0, 0, 1)] * (n + 2)
    f += [(k, k + c + 1, k + c) for c in range(1, n + 1)]
    return np.array(p), np.array(m), np.array(f)


BOOK, BOOK_WAYS, BOOK_FACES = standing()


def many(at, size):
    """That book, many times over, as one mesh."""
    at, size = np.array(at)[:, None], np.array(size)[:, None]
    m = BOOK_WAYS / size
    n = len(at)
    faces = BOOK_FACES[None] + len(BOOK) * np.arange(n)[:, None, None]
    return (at + BOOK * size).reshape(-1, 3), faces.reshape(-1, 3), (m / np.linalg.norm(m, axis=2)[..., None]).reshape(-1, 3)


def shelf_of_books(room):
    """Books along y from 0 to SPAN, their spines near x = 0, and the gold on them."""
    at, size, tint, gold_at, gold_size, y = [], [], [], [], [], .004
    while y < SPAN:
        run = int(rng.integers(2, 10)) if rng.random() < .5 else 1
        color, w0 = LEATHER[rng.integers(len(LEATHER))] * rng.uniform(.6, 1.05), rng.uniform(.020, .056)
        h0, d0, marks = room * rng.uniform(.62, .95), rng.uniform(.17, .24), rng.random() < .6
        for _ in range(run):
            w = w0 * rng.uniform(.92, 1.08)
            if y + w > SPAN:
                y = SPAN
                break
            front = rng.uniform(0, .02)
            at.append((front, y + w / 2, 0)), size.append((d0, w * .96, h0)), tint.append(np.clip(color * rng.uniform(.93, 1.05), 0, 1))
            if marks:
                for share, high in ((.10, .0045), (.78, .024), (.86, .0045)):
                    gold_at.append((front - .0013, y + w / 2, share * h0)), gold_size.append((.05, w * .975, high))
            y += w
        if rng.random() < .16:
            y += rng.uniform(.03, .2)
    p, f, m = many(at, size)
    gp, gf, gm = many(gold_at, gold_size)
    return (P.Mesh(p, f, normals=m, vertex_colors=np.repeat(np.array(tint), len(BOOK), 0), roughness=.52, casts_shadows=False),
            P.Mesh(gp, gf, normals=gm, color="#d8a94a", metalness=.9, roughness=.36, casts_shadows=False))


for low, high, count in TIERS:
    levels = np.linspace(low, high, count + 1)
    kinds = [shelf_of_books(levels[1] - levels[0] - .035) for _ in range(KINDS)]
    spots = [(s, y, z) for s in (-1, 1) for y in pilasters for z in levels[:-1]]
    order = [int(k) for k in rng.integers(0, KINDS, len(spots))]
    for i in range(1, len(order)):                               # never the same twice running
        order[i] = (order[i] + 5) % KINDS if order[i] == order[i - 1] else order[i]
    stand = P.Rows(place=[(s * (SHELF + .03), y + .125 if s > 0 else y + BAY - .125, z) for s, y, z in spots], turn=[0 if s > 0 else math.pi for s, _, _ in spots], which=order)
    for part in range(2):
        add(P.Copies([kind[part] for kind in kinds], stand))

# ================================================================ the table
add(block(-TABLE_HALF, TABLE_HALF, 0, TABLE_END, TABLE - .055, TABLE, bevel=.008, material=TOP))
add(block(-TABLE_HALF + .12, TABLE_HALF - .12, .12, TABLE_END - .12, TABLE - .15, TABLE - .055, material=BOARD))
for k in range(7):
    y = .28 + (TABLE_END - .56) * k / 6
    for s in (-1, 1):
        add(block(s * .54, s * .66, y - .06, y + .06, 0, TABLE - .1, material=SIDE))

# ================================================================ chairs
SEAT = dict(color="#4a2513", roughness=.42)
chair = P.Group(
    block(-.22, .22, -.22, .22, .43, .465, bevel=.01, color="#1f4a3a", roughness=.5), block(-.23, .23, -.23, .23, .395, .435, **SEAT),
    *(block(x - .02, x + .02, y - .02, y + .02, 0, .40, **SEAT) for x in (-.2, .2) for y in (-.2, .2)),
    *(block(-.225, -.19, y - .018, y + .018, .40, .98, **SEAT) for y in (-.2, .2)),
    block(-.232, -.186, -.225, .225, .88, .985, bevel=.012, **SEAT), block(-.225, -.195, -.2, .2, .60, .635, **SEAT),
    *(block(-.218, -.2, y - .022, y + .022, .62, .89, **SEAT) for y in (-.11, 0, .11)))
SEATS = [(k, s) for k in range(6) for s in (-1, 1)]
leave = np.array([LAMPS_OFF[k] - (1.0 if s < 0 else 2.7) - .3 * (k % 3) for k, s in SEATS])            # when each reader gets up
leave[0:2] = (31.6, 34.4)
rows = P.Rows(y=[lamp_y[k] + rng.uniform(-.1, .1) for k, _ in SEATS], side=[s for _, s in SEATS], leave=leave, askew=rng.uniform(-.28, .28, 12), back=rng.uniform(.0, .14, 12),
              place=lambda r: (r.side * (1.02 + (.42 + r.back) * (1 - X.smoothstep(t, over=(r.leave, r.leave + .9)))), r.y, 0),
              turn=lambda r: math.pi / 2 * (1 + r.side) + r.askew * (1 - X.smoothstep(t, over=(r.leave, r.leave + .9))))
add(P.Copies(chair, rows), chair.copy().rotate(97 * P.DEGREES, axis=P.OUT, about_point=P.ORIGIN).shift((.10, -.66, 0)))

# ================================================================ the book that is being read, at the head of the table
PAGE_W, PAGE_H, BOOK_Y, GUTTER = .21, .30, .52, TABLE + .009
TURNS = ((4.7, 1.7), (17.4, .8), (20.9, .8), (24.2, .8), (27.4, .8), (30.4, .8), (40.0, 1.9))       # when a page is turned, and how long it takes


def lean(s):
    """How steeply an open page rises, `s` from the fold."""
    return 1.12 * X.exp(-s / .021) - .055


def leaf(turned, right_level, left_level, back=False):
    """A page as a surface: `turned` 0 on the right, 1 on the left; the outer edge goes first."""
    steps = 16

    def place(u, v):
        far = PAGE_W * ((1 - u) if back else u)
        gone = lambda s: X.smoothstep(1.55 * turned - .55 * (1 - s / PAGE_W), over=(0, 1))  # noqa: E731
        way = lambda k: (lambda s: lean(s) + (math.pi - 2 * lean(s)) * gone(s))(far * (k + .5) / steps)  # noqa: E731
        x, z = X.summation(steps, lambda k: X.cos(way(k))), X.summation(steps, lambda k: X.sin(way(k)))
        level = right_level + (left_level - right_level) * X.smoothstep(turned, over=(.5, .72)) + (-.00012 if back else .00012) * (1 - 2 * turned)
        return x * far / steps, BOOK_Y + (v - .5) * PAGE_H, GUTTER + level + z * far / steps

    return place


page = lambda name: P.ImagePaint(f"art/{name}.jpg")  # noqa: E731
SHEETS = [("113", "114"), ("115", "118"), *[("119", "118")] * 4, ("119", "126")]
THIN = .0004
flat = dict(u_range=(0, 1), v_range=(0, 1), resolution=(44, 2), roughness=.95, double_sided=False)
add(P.ParametricSurface(leaf(0., 0, 0), color=page("127"), **flat), P.ParametricSurface(leaf(1., 0, 0, back=True), color=page("112"), **flat))
for k, ((front, behind), (when, takes)) in enumerate(zip(SHEETS, TURNS)):
    turned = X.clip((t - when) / takes, 0, 1)
    turned = turned * turned * (3 - 2 * turned)
    levels = (THIN * (len(SHEETS) - k), THIN * (k + 1))
    add(P.ParametricSurface(leaf(turned, *levels), color=page(front), **flat), P.ParametricSurface(leaf(turned, *levels, back=True), color=page(behind), casts_shadows=False, **flat))


def page_block(width, high, foot, fold, n=22):
    """The pages below: half an open book as a bar along y, under the curve that `lean` draws; and that curve."""
    s = np.linspace(0, width, n)
    way = 1.12 * np.exp(-s / .021) - .055
    x = np.concatenate([[0], np.cumsum(np.cos((way[1:] + way[:-1]) / 2) * np.diff(s))])
    z = fold + np.concatenate([[0], np.cumsum(np.sin((way[1:] + way[:-1]) / 2) * np.diff(s))])
    ring = [*zip(x, z - .0016), (x[-1] + .003, foot), (0, foot)]
    m = len(ring)
    p = [(a, e * high / 2, b) for e in (-1, 1) for a, b in ring]
    f = [q for i in range(m) for q in ((i, (i + 1) % m + m, (i + 1) % m), (i, i + m, (i + 1) % m + m))]
    middle = [((x[-1]) / 2, e * high / 2, foot + .001) for e in (-1, 1)]
    f += [(2 * m, i, (i + 1) % m) for i in range(m)] + [(2 * m + 1, m + (i + 1) % m, m + i) for i in range(m)]
    return np.array(p + middle), np.array(f), x, z


p, f, *_ = page_block(PAGE_W - .001, PAGE_H - .002, TABLE + .0042, GUTTER)
EDGES = made_of("Leaves", paper="#e6d8b8", gap="#6d5a40", sheet=.0011)
LEATHERS = dict(color="#4d1512", roughness=.42)
for s in (-1, 1):
    add(P.Mesh(p * (s, 1, 1) + (0, BOOK_Y, 0), f[:, ::s], normals="smooth", crease=35 * P.DEGREES, double_sided=True, material=EDGES),
        block(s * .004, s * .222, BOOK_Y - .157, BOOK_Y + .157, TABLE + .0002, TABLE + .0042, bevel=.0015, **LEATHERS))
add(block(-.006, .006, BOOK_Y - .157, BOOK_Y + .157, TABLE + .0002, TABLE + .0036, **LEATHERS))
ribbon = [(.014, BOOK_Y - .140, TABLE + .013), (.016, BOOK_Y - .152, TABLE + .013), (.022, BOOK_Y - .163, TABLE + .004), (.034, BOOK_Y - .19, TABLE + .002), (.03, BOOK_Y - .22, TABLE + .002)]
add(P.Curve3D(np.array(ribbon), thickness=.0016, color="#8c1f22", roughness=.6))

# spectacles, taken off; a pencil
GLASSES = P.Group(*(P.Torus(.0225, .0011, color="#c79a4b", metalness=1, roughness=.25).move_to((x, 0, 0)) for x in (-.031, .031)),
                  *(P.Cylinder(radius=.0222, height=.0012, color="#eef6f8", opacity=.10, roughness=.04).move_to((x, 0, 0)) for x in (-.031, .031)),
                  P.Curve3D(np.array([(-.009, 0, .001), (-.004, .004, .002), (.004, .004, .002), (.009, 0, .001)]), thickness=.0010, color="#c79a4b", metalness=1, roughness=.25),
                  *(P.Curve3D(np.array([(e * .0535, 0, 0), (e * .055, 0, -.012), (e * .052, .002, -.075), (e * .049, -.004, -.108), (e * .047, -.020, -.128)]), thickness=.0010, color="#c79a4b", metalness=1, roughness=.25)
                    for e in (-1, 1)))
add(GLASSES.rotate(82 * P.DEGREES, axis=P.RIGHT, about_point=P.ORIGIN).rotate(24 * P.DEGREES, axis=P.OUT, about_point=P.ORIGIN).shift((-.345, .40, TABLE + .0245)))
tip, end = np.array([.300, .39, TABLE + .0042]), np.array([.372, .545, TABLE + .0042])
way = (end - tip) / np.linalg.norm(end - tip)
add(P.Cylinder(radius=.0038, height=.15, direction=way, color="#b8862b", roughness=.5).move_to(tip + way * .095),
    P.Cone(base_radius=.0038, height=.020, direction=-way, color="#d8b98a", roughness=.7).move_to(tip + way * .010),
    P.Cone(base_radius=.00125, height=.0066, direction=-way, color="#17181b", roughness=.4).move_to(tip + way * .0030),
    P.Cylinder(radius=.0040, height=.009, direction=way, **BRASS).move_to(tip + way * .1745), P.Cylinder(radius=.0037, height=.009, direction=way, color="#a8564c", roughness=.8).move_to(tip + way * .183))

# ================================================================ what the others read: a book open before each chair, that is closed as its reader leaves
OTHER_W, OTHER_H, THICK = .155, .23, .016
q, g, cx, cz = page_block(OTHER_W, OTHER_H, -THICK + .003, -.010)
COVERS = ["#23364f", "#5b1f2a", "#1d4138", "#6b4a1e", "#39424f", "#4a2616"]


def half(side, e, color):
    """Half of an open book, its spine along x through the origin and its reader at x of `side`; `e` 1 is towards +y."""
    def lay(p):                                     # drawn with the spine along y and the reader below it, then turned
        p = np.asarray(p, float)
        return np.stack([-side * p[..., 1], side * p[..., 0], p[..., 2]], -1)
    mirror = e * side
    n = len(cx)
    across = np.linspace(-1, 1, 25)
    top = np.array([(mirror * a, v * OTHER_H / 2, b + .0004) for v in across for a, b in zip(cx, cz)])
    uv = np.array([((a / cx[-1]) if mirror > 0 else 1 - a / cx[-1], (v + 1) / 2) for v in across for a in cx])
    tri = np.array([r for k in range(len(across) - 1) for i in range(k * n, k * n + n - 1) for r in ((i, i + 1, i + n + 1), (i, i + n + 1, i + n))])[:, ::int(mirror)]
    x0, x1 = sorted((0, mirror * (cx[-1] + .008)))
    corners = lay([(a, b, c) for a in (x0, x1) for b in (-OTHER_H / 2 - .005, OTHER_H / 2 + .005) for c in (-THICK, -THICK + .003)])
    low, high = corners.min(0), corners.max(0)
    return P.Group(P.Mesh(lay(top), tri, normals="smooth", uvs=uv, color=page("119" if mirror > 0 else "118"), roughness=.8, double_sided=True),
                   P.Mesh(lay(q * (mirror, 1, 1)), g[:, ::int(mirror)], normals="smooth", crease=35 * P.DEGREES, double_sided=True, color="#cfc0a0", roughness=.85),
                   P.Box(*(high - low), color=color, roughness=.45).move_to((low + high) / 2))


for i, (k, side) in enumerate(SEATS):
    at = (side * rng.uniform(.50, .56), lamp_y[k] + rng.uniform(-.05, .07), TABLE + THICK)
    color = COVERS[rng.integers(len(COVERS))]
    closing = math.pi * ease(leave[i] - 1.0, leave[i] - .1)
    add(half(side, 1, color).shift(at), half(side, -1, color).rotate(-closing, axis=P.RIGHT, about_point=P.ORIGIN).shift(at))

# books brought to the table and not opened yet
for x, y, count in ((-.44, 1.78, 3), (.38, 1.62, 2), (.44, 2.86, 4), (-.36, 4.32, 3), (.42, 5.05, 2), (-.44, 6.62, 4), (.40, 7.15, 3), (-.38, 9.05, 2), (.42, 11.85, 3), (-.4, 12.0, 3)):
    z = TABLE
    for _ in range(count):
        w, d, h = rng.uniform(.13, .17), rng.uniform(.20, .25), rng.uniform(.018, .042)
        angle = rng.uniform(-.35, .35)
        color = P.interpolate_color(COVERS[rng.integers(len(COVERS))], "#000000", rng.uniform(0, .3))
        pile = P.Group(P.Box(w - .008, d - .010, h - .006, color="#d9caa6", roughness=.85).shift((.003, 0, 0)), P.Box(w, d, .003, color=color, roughness=.45).shift((0, 0, h / 2 - .0015)),
                       P.Box(w, d, .003, color=color, roughness=.45).shift((0, 0, .0015 - h / 2)), P.Box(.004, d, h, bevel=.0015, color=color, roughness=.45).shift((-w / 2, 0, 0)))
        add(pile.rotate(angle, axis=P.OUT, about_point=P.ORIGIN).shift((x + rng.uniform(-.012, .012), y, z + h / 2 + .0002)))
        z += h + .0004

# ================================================================ lamps
base = lathe([(0, 0), (.095, 0), (.098, .008), (.088, .02), (.05, .028), (.022, .04), (.012, .07), (.010, .20), (.016, .22), (.010, .24), (.009, .43), (.018, .435), (.02, .45), (.012, .465), (.007, .485), (0, .49)])


def shade_mesh(half, taper, deep, high, n=18):
    """A trough of glass, open below: an arch drawn along x, its ends leaning in."""
    a = np.linspace(0, math.pi, n)
    ends_ = np.array([[(s * (half - taper * math.sin(q)), -deep * math.cos(q), high * math.sin(q)) for q in a] for s in (-1, 1)])
    p = [*ends_[0], *ends_[1], *ends_[0], (-half, 0, 0), *ends_[1], (half, 0, 0)]
    f = [q for i in range(n - 1) for q in ((i, i + n, i + n + 1), (i, i + n + 1, i + 1))]
    c0, c1 = 2 * n, 3 * n + 1
    f += [(c0 + i, c0 + i + 1, c0 + n) for i in range(n - 1)] + [(c1 + i, c1 + n, c1 + i + 1) for i in range(n - 1)]
    return p, f


for k, (y, on) in enumerate(zip(lamp_y, lamp)):
    glass = made_of("Shade", glass="#0b5a34", glowing="#1fae5c", glow=.9 * on, rim=RIM, height=.105, middle=0)
    opal = made_of("Glowing", body="#e9e2d0", light="#ffdca6", glow=5 * on)
    at = (0, y, RIM)
    add(P.Mesh(*base, normals="smooth", crease=40 * P.DEGREES, double_sided=True, **BRASS).shift((0, y, TABLE)),
        P.Mesh(*shade_mesh(.235, .05, .105, .105), normals="smooth", crease=40 * P.DEGREES, double_sided=True, material=glass).shift(at),
        P.Mesh(*shade_mesh(.229, .05, .099, .099), normals="smooth", crease=40 * P.DEGREES, double_sided=True, material=opal).shift(at),
        P.Line3D((.13, y - .06, RIM + .01), (.13, y - .06, RIM - .11), thickness=.0016, **BRASS), P.Sphere(radius=.007, **BRASS).move_to((.13, y - .06, RIM - .115)))
    panel = Light(kind="rectangle", size=(.40, .15), casts_shadows=True, color=(1.0, .66, .33), key=f"lamp{k}")
    panel.translation, panel.power = (0, y, RIM + .004), (70 if k == 0 else 105) * on
    add(P.Mobject(panel))

# ---------------------------------------------------------------- what the table sends back up, the moon, and the faint rest
bounce = Light(kind="rectangle", size=(1.5, 13.6), casts_shadows=True, color=(1.0, .56, .27), key="bounce")
bounce.translation, bounce.rotation, bounce.power = (0, 7.2, RIM + .13), (1.0, 0.0, 0.0, 0.0), 105 * lit
moon = Light(kind="directional", casts_shadows=True, color=(.50, .66, 1.0), key="moon")
mx, my, mz = moon_way
long = X.sqrt(2 * (1 + mz))
moon.rotation, moon.illuminance = (-my / long, mx / long, 0, (1 + mz) / long), 2.7 * (1 + .6 * alone)
rest = Light(kind="environment", casts_shadows=False, key="rest")
share = lit / 6
rest.color, rest.illuminance = tuple(cool * NIGHT * (1 + 3.6 * alone) + warm * share for cool, warm in zip((.35, .55, 1.0), (.16, .092, .050))), 1.0
add(P.Mobject(bounce), P.Mobject(moon), P.Mobject(rest))

# ================================================================ the night outside
add(P.Mesh([(-420, 300, -160), (420, 300, -160), (420, 300, 320), (-420, 300, 320)], [(0, 1, 2), (0, 2, 3)], double_sided=True, casts_shadows=False,
           material=made_of("Sky", zenith="#050d24", horizon="#1c335c", moonlight="#dfe9ff", moon=moon_way, size=.030, bright=1.0, drift=drift, gone=stars_gone)))

# ================================================================ the camera: one take
#        moment  eye                 degrees up, right   angle of view
TAKE = [(0.0,    .12,  .130, 1.30,    -51.2, -4.7,        30),
        (4.4,    .10,  .100, 1.33,    -51.4, -4.9,        31),
        (7.4,    .04,  .000, 1.39,    -47.6, -2.6,        35),
        (9.4,    .01, -.480, 1.62,    -29.0, -0.7,        39.5),
        (11.6,   .03, -1.75, 2.02,    -8.5,  -0.3,        44),
        (16.6,   .40, -6.40, 2.75,     2.0,  -1.6,        47),
        (31.0,  -.40, -6.30, 4.75,    -7.6,   1.6,        47),
        (37.5,  -.10, -3.00, 2.65,    -4.6,   0.6,        46),
        (43.2,   .00, -.84, 1.37,     -7.4,   0.0,        46),
        (52.0,   .00, -.72, 1.32,     -6.9,   0.0,        46)]
shot = track(TAKE)
soft = np.exp(-.5 * (np.arange(-90, 91) / 28) ** 2)                 # a hand's weight on it: no change of pace is sudden
shot = np.column_stack([np.convolve(np.pad(c, 90, mode="edge"), soft / soft.sum(), mode="valid") for c in shot.T])
eye, (rise, aside), fov = shot[:, :3], np.radians(shot[:, 3:5]).T, np.radians(shot[:, 5])
look = eye + np.column_stack([np.sin(aside) * np.cos(rise), np.cos(aside) * np.cos(rise), np.sin(rise)])
back = eye - look
distance = np.linalg.norm(back, axis=1)
ahead = -back / distance[:, None]
right = np.cross(ahead, (0, 0, 1))
right /= np.linalg.norm(right, axis=1)[:, None]
up = np.cross(right, ahead)
view = scene.camera
lx, ly, lz, far, azimuth, elevation, angle = played(np.column_stack([look, distance, np.unwrap(np.arctan2(back[:, 1], back[:, 0])), np.arcsin(back[:, 2] / distance), fov]))
view.set(look_at=(lx, ly, lz), distance=far, azimuth=azimuth, elevation=elevation, fov=angle)

air = effect("Air", eye=played(eye), right=played(right), up=played(up), ahead=played(ahead), open=played(np.tan(fov / 2)[:, None])[0], moon=moon_way,
                     moonlight="#8fb4ff", lamplight="#ff9c46", beams=.0021 * (1 + .55 * (1 - share)), halos=.0011 * (.22 + .78 * ease(8, 13) - .45 * ease(35, 43)), first=tuple(lamp[:3]), second=tuple(lamp[3:]), start=LAMP_Y0, step=BAY, level=RIM,
                     wall=WALL, wide=WIDE, sill=SILL, spring=SPRING, drift=.25 * t)
view.add_effects(air, effect("Spill", radius=.7, amount=.07), effect("Print", edge=.35, grain=.022, moment=X.floor(24 * t), show=ease(.1, 1.3) * (1 - ease(LENGTH - 1.3, LENGTH - .1))))

scene.wait(LENGTH)
if __name__ == "__main__":
    P.run(scene)
