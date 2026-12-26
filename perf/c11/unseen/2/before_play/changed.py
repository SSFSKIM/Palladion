"""A small theatre, before the play.

A lamp burns alone on the empty stage. A stagehand puts it out and wheels it off, the house lights run back along the
galleries, the curtain closes, the audience comes in; then the house goes dark and the curtain opens on the first picture.

Metres and seconds. x runs to the right as the audience sees it, y towards the back of the stage, z up from the boards; the
curtain hangs at y = 0.35. What it is made of is in look.slang.
"""

import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light

TAU = 2 * math.pi
rng = np.random.default_rng(11)

# ---------------------------------------------------------------- the evening: each beat from the one before it
ENTER = 4.4                       # the stagehand comes out of the wings
REACH = ENTER + 4.0               # and is at the lamp
OUT = REACH + .9                  # it goes out
WAKE = OUT + .5                   # the house lights start at the stage and run back
CLOSE = WAKE + 3.0                # the curtain closes
SHUT = CLOSE + 3.8
DOORS = SHUT - .9                 # the audience comes in
SEATED = DOORS + 13.2
DIM = SEATED + .7                 # the house goes dark, from the back to the stage
FOOT = DIM + 1.1                  # the footlights come up on the curtain
OPEN = DIM + 4.8                  # it opens
MOONRISE = OPEN + 1.4
PIERROT = OPEN + 5.6              # somebody comes on with a lantern
MARK = PIERROT + 5.0              # and stands where the lamp stood
LENGTH = MARK + 7.5               # time to come close to him

# ---------------------------------------------------------------- colours
RED, SHEEN, GOLD, BRASS = "#8e1420", "#ff5a4c", "#d9a441", "#c08a35"
CREAM, TEAL, TEAL_FIGURE, NIGHT = "#efe2c4", "#123f43", "#1d5a5a", "#16244f"
WARM, MOONLIGHT, WHITE_HOT = (1.0, .66, .34), (.30, .50, 1.0), (1.0, .80, .52)      # of light, linear

# ---------------------------------------------------------------- the room
HALF, BEND, FRONT = 5.3, -9.4, -.6             # the gallery fronts: half their distance, where the horseshoe bends, where it starts
DEEP = 1.3                                     # from a gallery's front to the wall behind it
TIERS = (2.5, 5.3)                             # the galleries' floors
CEILING, DOME = 9.0, (0., -6.4, 4.6)           # its height; the dome's middle and radius
PITCH = 2.16                                   # from lamp to lamp along a gallery
LAMP_RISE, LAMP_OUT = .50, .30                 # a lamp above its gallery's floor and in front of the gallery's front
WAY = 2 * (FRONT - BEND) + math.pi * HALF      # along the horseshoe, from the stage round to the stage
OPENING = 4.2                                  # half the width of the stage's opening
MIDDLE = (0., 3.6)                             # the rows are arcs about this point

now = X.time()


def ramp(start, end):
    """From 0 to 1 between two moments, easing in and out."""
    return X.smoothstep(now, over=(start, end))


came, gone = (now - WAKE) * 2.7, (now - DIM) * 5.0      # how far the house lights have come on, and gone out again
house = (.34 * ramp(WAKE, WAKE + 1.5) + .66 * ramp(WAKE + 1.6, WAKE + 5.2)) * (1 - ramp(DIM, DIM + 3.6))
ghost = 1 - ramp(OUT, OUT + .22)
ember = X.exp(-X.maximum(now - OUT, 0) / .30)          # its wire goes on glowing a moment
foot = ramp(FOOT, FOOT + 1.8) * (1 - .82 * ramp(OPEN + .8, OPEN + 4.5))
opening = 1 - ramp(CLOSE, SHUT) + ramp(OPEN, OPEN + 4.6)
night = ramp(OPEN - .4, OPEN + 3)
moonrise = ramp(MOONRISE, MOONRISE + 6.5)


def floor(y):
    """The house's floor, which rises towards the back."""
    return -1.05 + .13 * np.maximum(0, -np.asarray(y, float) - 2.6)


# ---------------------------------------------------------------- the camera: one take, round the lamp, back over the house, down among the heads
#        at    looks at          from  round   up  angle
VIEWS = ((0, (0, 1.40, 1.40), 3.30, 60, 3.0, 42),
         (REACH - 4.2, (0, 1.40, 1.40), 2.95, 27, 5.0, 43),
         (REACH - .5, (0, 1.40, 1.35), 3.15, -30, 6.0, 44),
         (WAKE, (0, 1.25, 1.55), 4.4, -70, 4.0, 45),
         (CLOSE, (0, .3, 2.7), 8.6, -92, -4.0, 50),
         (DOORS + .1, (0, -.6, 4.3), 12.6, -94, -11.0, 53),
         (DOORS + 4.6, (0, -1.2, 2.6), 12.4, -97, 9.0, 49),
         (DOORS + 9.5, (0, -1.6, 1.5), 12.2, -86, 15.0, 46),
         (SEATED + .4, (0, -1.0, 1.9), 12.3, -82, 13.0, 46),
         (OPEN - .4, (0, -.1, 2.5), 11.9, -89, -2.5, 44),
         (OPEN + 6, (0, .4, 2.42), 10.8, -90, -3.8, 43),
         (MARK + .4, (0, 1.0, 2.12), 8.0, -90, -3.0, 41),
         (LENGTH, (0, 1.4, 1.72), 3.8, -90, -1.5, 39))      # down the aisle to the clown, the moon over him


def through(moments, values, at):
    """A curve through `values` that comes to rest at both ends and passes the others without a jolt."""
    t, v = np.asarray(moments, float), np.asarray(values, float)
    h, n = np.diff(t), len(t)
    a, b = np.eye(n), np.zeros(n)
    for i in range(1, n - 1):
        a[i, i - 1:i + 2] = 1 / h[i - 1], 2 * (1 / h[i - 1] + 1 / h[i]), 1 / h[i]
        b[i] = 3 * ((v[i] - v[i - 1]) / h[i - 1] ** 2 + (v[i + 1] - v[i]) / h[i] ** 2)
    slope = np.linalg.solve(a, b)
    i = np.clip(np.searchsorted(t, at, side="right") - 1, 0, n - 2)
    u = (at - t[i]) / h[i]
    return ((1 + 2 * u) * (1 - u) ** 2 * v[i] + u * (1 - u) ** 2 * h[i] * slope[i]
            + u * u * (3 - 2 * u) * v[i + 1] + u * u * (u - 1) * h[i] * slope[i + 1])


clock = np.linspace(0, LENGTH, int(LENGTH * 60) + 1)
when = [v[0] for v in VIEWS]


def along(values):
    return X.sampled(X.SampledTable(0, LENGTH, through(when, values, clock)), now)


scene = P.Scene(fps=60, background="#000000", fill_light=0)
camera = scene.camera
look = tuple(along([v[1][k] for v in VIEWS]) for k in range(3))
distance = along([v[2] for v in VIEWS])
azimuth, elevation, fov = (along([math.radians(v[k]) for v in VIEWS]) for k in (3, 4, 5))
camera.set(look_at=look, distance=distance, azimuth=azimuth, elevation=elevation, fov=fov)
eye = (look[0] + distance * X.cos(elevation) * X.cos(azimuth), look[1] + distance * X.cos(elevation) * X.sin(azimuth),
       look[2] + distance * X.sin(elevation))

# ---------------------------------------------------------------- lamps: all of them, in one place


def panel(key, at, size, lumens, color, *, to=None, way=None, two_sided=False, shadows=True):
    """A bright rectangle `at` a place, shining `to` another, or a `way` where it moves."""
    lamp = Light(kind="rectangle", size=size, key=key, two_sided=two_sided, casts_shadows=shadows)
    lamp.translation = (0, 0, 0) if to is None else at
    lamp.aim(way if to is None else to)
    lamp.translation, lamp.color, lamp.power = at, color, lumens
    scene.add(P.Mobject(lamp))


MOON_LOW, MOON_HIGH, MOON_Y, MOON_R = .2, 3.55, 8.0, .92
moon_z = MOON_LOW + (MOON_HIGH - MOON_LOW) * moonrise
moon_light = night * ramp(MOONRISE - .3, MOONRISE + 3)

LAMP = (0., 1.4, 1.62)                         # the bulb of the lamp on the stage
WINGS = (-6.0, 3.0)                            # where it is wheeled off to
pushed = ramp(OUT + 1.2, OUT + 4.6)
lamp_at = (LAMP[0] + (WINGS[0] - LAMP[0]) * pushed, LAMP[1] + (WINGS[1] - LAMP[1]) * pushed, LAMP[2])
flicker = 1 + .025 * X.sin(now * 23.) * X.sin(now * 3.1)
for name, way in (("bulb-y", (0, -1, 0)), ("bulb-x", (1, 0, 0)), ("bulb-z", (0, 0, -1))):     # it shines every way: three small panels
    panel(name, LAMP, (.05, .05), 46 * ghost * flicker, WHITE_HOT, way=way, two_sided=True)
panel("spill", (LAMP[0], LAMP[1] - .3, 2.5), (.9, .5), 150 * ghost * flicker, WHITE_HOT, to=(0, -9, .6))     # and what of it reaches the house

lift = 1.5 * ramp(DIM, DIM + 5)                # the chandelier goes up out of the way
CHANDELIER = (0., -5.3, 6.45)
over = CHANDELIER[:2]
panel("chandelier", (*over, CHANDELIER[2] - .35), (1.7, 1.7), 450 * house, WARM, to=(*over, 0))
panel("dome", (*over, CHANDELIER[2] + .7), (1.5, 1.5), 330 * house, WARM, to=(*over, 12), shadows=False)
panel("left", (-4.3, -4.6, 6.9), (.8, .8), 400 * house, WARM, to=(.8, .2, 2.4))       # onto the curtain from the sides, so that its folds show
panel("right", (4.3, -4.6, 6.9), (.8, .8), 90 * house, WARM, to=(-.8, .2, 2.4))
for side in (-1, 1):
    panel(f"gallery{side}", (side * 4.7, -5.6, 3.6), (7.0, .5), 170 * house, WARM, to=(0, -5.0, .4), two_sided=True, shadows=False)
panel("footlights", (0, -1.0, .10), (7.0, .07), 210 * foot, (1.0, .62, .30), to=(0, .35, 3.0))
panel("curtain", (0, -.05, 2.6), (7.0, 4.0), 110 * foot * (1 - ramp(OPEN, OPEN + 3)), (1.0, .16, .10), to=(0, -8, .6), shadows=False)     # what it throws back
panel("sky", (0, 3.4, 6.6), (6.5, 1.0), 420 * night, MOONLIGHT, to=(0, 5.6, .6))
panel("moon", (0, 7.75, moon_z), (1.7, 1.7), 250 * moon_light, (.62, .78, 1.0), way=(0, -13.75, -2.6))

fill = Light(kind="fill", key="fill")          # what the walls and the seats send back
fill.color = tuple(a * house + b * (1 - house) for a, b in zip((1.0, .66, .42), (.42, .55, 1.0)))
fill.illuminance = .010 + .045 * ramp(OUT, WAKE) * (1 - house) * (1 - ramp(WAKE, DOORS)) + .20 * house + .018 * foot + .012 * night
scene.add(P.Mobject(fill))

# ---------------------------------------------------------------- materials
LAMPS = dict(pitch=PITCH, whole=WAY, came=came, gone=gone)


def made(kind, **values):
    return P.ShaderMaterial("look.slang", kind, **values)


velvet = made("Velvet", cloth=RED, sheen=SHEEN, gold=GOLD, eye=eye, hem=.24, folds=(.24, .50))
plush = dict(color="#8a1a26", roughness=.72)     # copies wear no shader yet, so the seats' cloth is plain
black_cloth = made("Velvet", cloth="#0d0d12", sheen="#3a3a4a", gold=GOLD, eye=eye, hem=-100, folds=(98, 99))
gilt = dict(color=GOLD, metalness=.62, roughness=.34)
brass = dict(color=BRASS, metalness=.8, roughness=.28)
walnut = dict(color="#4a2818", roughness=.62)


# ---------------------------------------------------------------- shapes that follow a line
def horseshoe(off=0., straight=6, bend=72):
    """How far along the gallery fronts, the place `off` metres outside them, for a run of steps from the stage round to the stage."""
    s = np.concatenate([np.linspace(0, FRONT - BEND, straight + 1)[:-1],
                        (FRONT - BEND) + np.linspace(0, math.pi * HALF, bend + 1)[:-1],
                        WAY - (FRONT - BEND) + np.linspace(0, FRONT - BEND, straight + 1)])
    a = np.clip((s - (FRONT - BEND)) / HALF, 0, math.pi)
    y = np.where(a <= 0, FRONT - s, np.where(a >= math.pi, FRONT - (WAY - s), BEND))
    out = np.stack([np.cos(a), -np.sin(a)], 1)
    return s, np.stack([(HALF + off) * out[:, 0], y + (HALF + off) * out[:, 1]], 1), out


def swept(profile, base=0., crease=40, **look):
    """A profile of (distance outside the gallery fronts, height) carried round the horseshoe. uv: metres along, height above `base`."""
    s, line, out = horseshoe()
    a, z = np.array(profile, float).T
    points = np.concatenate([np.column_stack([line + d * out, np.full(len(s), base + h)]) for d, h in zip(a, z)])
    uv = np.concatenate([np.column_stack([s, np.full(len(s), h)]) for h in z])
    return P.Mesh(points, sheet(len(a), len(s)), uvs=uv, normals="smooth", crease=crease * P.DEGREES, double_sided=True, **look)


def sheet(rows, columns):
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(columns - 1), indexing="ij")
    a = (i * columns + j).ravel()
    return np.concatenate([np.stack([a, a + 1, a + columns + 1], 1), np.stack([a, a + columns + 1, a + columns], 1)])


def framed(line, profile, **look):
    """A profile of (distance outside a line in the x-z plane, distance in front of it) carried along the line."""
    p = np.asarray(line, float)
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    out = np.stack([-d[:, 1], d[:, 0]], 1)
    points = np.concatenate([np.stack([p[:, 0] + o * out[:, 0], np.full(len(p), FRONT - f), p[:, 1] + o * out[:, 1]], 1) for o, f in profile])
    return P.Mesh(points, sheet(len(profile), len(p)), normals="smooth", crease=35 * P.DEGREES, double_sided=True, **look)


def lathe(profile, sides=32, stretch=(1, 1, 1), at=(0, 0, 0)):
    """(radius, height) pairs turned round z, as points and faces."""
    r, z = np.array(profile, float).T
    a = np.arange(sides + 1) * TAU / sides
    p = np.stack([np.outer(r, np.cos(a)), np.outer(r, np.sin(a)), np.repeat(z[:, None], sides + 1, 1)], -1).reshape(-1, 3)
    return p * stretch + at, sheet(len(r), sides + 1)


def ball(radius, at=(0, 0, 0), stretch=(1, 1, 1), sides=20):
    a = np.linspace(-math.pi / 2, math.pi / 2, sides // 2 + 1)
    return lathe(np.column_stack([radius * np.cos(a), radius * np.sin(a)]), sides, stretch, at)


def tube(line, radius, sides=10):
    p = np.asarray(line, float)
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    u = np.cross(d[0], (0, 0, 1) if abs(d[0][2]) < .9 else (1, 0, 0))
    a, rings = np.arange(sides + 1) * TAU / sides, []
    for q, t in zip(p, d):
        u = u - t * (u @ t)
        u /= np.linalg.norm(u)
        rings.append(q + radius * (np.outer(np.cos(a), u) + np.outer(np.sin(a), np.cross(t, u))))
    return np.concatenate(rings), sheet(len(p), sides + 1)


def join(*shapes):
    first = np.cumsum([0] + [len(p) for p, _ in shapes])
    return np.concatenate([p for p, _ in shapes]), np.concatenate([f + n for (_, f), n in zip(shapes, first)])


def mesh(shape, crease=50, **look):
    return P.Mesh(*shape, normals="smooth", crease=crease * P.DEGREES, double_sided=True, **look)


def glowing(thing, light):
    thing.node.emission = light
    return thing


def standing(shape, depth, y, **look):
    """A flat shape cut from board, upright, its face `y` towards the back."""
    return P.Extrusion(shape, depth, **look).rotate(P.PI / 2, axis=P.RIGHT, about_point=P.ORIGIN).shift((0, y + depth, 0))


# ---------------------------------------------------------------- the house: galleries, walls, ceiling
RAIL = .80                                     # a gallery's front, from its floor to the top of its rail
fronts = made("Gallery", plaster="#d9c69c", gold=GOLD, lamp=P.interpolate_color("#ffb45e", "#ffcc88", .3), power=.20, **LAMPS)
rims = made("Gilt", gold=GOLD, lamp="#ffb45e", power=.42, line=LAMP_RISE, rough=.32, **LAMPS)
silk = made("Silk", ground=TEAL, figure=TEAL_FIGURE, lamp="#ffb45e", power=.42, lines=(1.7, TIERS[0] + 1.6, TIERS[1] + 1.6), **LAMPS)
belly = [(-.10 * math.sin(math.pi * (h - .02) / .62) - .03, h) for h in np.linspace(.02, .64, 13)]
for z in TIERS:
    scene.add(swept(belly, z, material=fronts),
              swept([(.10, -.16), (-.02, -.16), (-.07, -.12), (-.07, -.07), (-.03, -.03), (-.05, 0), (-.02, .025)], z, material=rims),
              swept([(-.02, .635), (-.07, .66), (-.10, .70), (-.10, .75), (-.06, .79), (0, RAIL), (.08, .79), (.12, .75), (.12, .68)], z, material=rims),
              swept([(DEEP, -.13), (.05, -.13)], z, color="#6b5238", roughness=.6),
              swept([(.05, 0), (DEEP, 0)], z, color="#3b2018", roughness=.8))
scene.add(swept([(DEEP, -1.6), (DEEP, CEILING + .1)], material=silk))

s_line, line, _ = horseshoe(.02, 160, 420)
posts = np.array([k * PITCH for k in range(int(WAY / PITCH) + 1)])
post_at = np.stack([np.interp(posts, s_line, line[:, k]) for k in (0, 1)], 1)
half_turn = np.clip((posts - (FRONT - BEND)) / HALF, 0, math.pi)          # which way each looks: outwards is this far round
column = [(.075, 0), (.075, .06), (.05, .10), (.042, .18), (.036, .5), (.034, 1.4), (.036, 1.62), (.055, 1.70), (.060, 1.78), (.09, 1.86), (.09, 1.95)]
stands = []
for low, high in ((None, TIERS[0] - .16), (TIERS[0] + RAIL - .02, TIERS[1] - .16), (TIERS[1] + RAIL - .02, CEILING)):
    for (x, y), a in zip(post_at, half_turn):
        foot_at = float(floor(y)) if low is None else low
        stands.append((x + .10 * math.cos(a), y - .10 * math.sin(a), foot_at, 1, 1, (high - foot_at) / 1.95))
stands = np.array(stands)
scene.add(P.Copies(mesh(lathe(column, 20), **gilt), P.Rows(place=stands[:, :3], size=stands[:, 3:])))

globes = np.array([(x - LAMP_OUT * math.cos(a), y + LAMP_OUT * math.sin(a), z + LAMP_RISE, min(s, WAY - s), a)
                   for z in TIERS for (x, y), a, s in zip(post_at, half_turn, posts)])


def lit(far):
    """How far a gallery's lamp is lit, `far` metres from the stage along the gallery: the sum in look.slang."""
    return X.smoothstep((came - far) / 1.6) * (1 - X.smoothstep((gone - (WAY / 2 - far)) / 3))


def light(color, share):
    return tuple(c * share for c in color)


bracket = join(tube([(.30, 0, -.10), (.20, 0, -.15), (.08, 0, -.15), (.0, 0, -.115)], .011), lathe([(.0, -.13), (.03, -.125), (.052, -.09), (.055, -.075)], 20),
               lathe([(0, 0), (.05, .004), (.05, .02), (0, .024)], 20, at=(.28, 0, -.115)))
rows = P.Rows(place=globes[:, :3], far=globes[:, 3], turn=-globes[:, 4])
scene.add(P.Copies(mesh(bracket, **brass), rows),
          P.Copies(lambda r: glowing(P.Sphere(radius=.078, color="#fff1d6", roughness=.4, casts_shadows=False), light((3.2, 1.75, .70), lit(r.far))), rows))

heaven = made("Heaven", plaster="#cdb98f", night=NIGHT, gold=GOLD, middle=DOME[:2], radius=DOME[2], glow=.10 * house)
rise = [(DOME[2] * math.sin(a), CEILING + 1.25 * math.cos(a)) for a in np.linspace(0, math.pi / 2, 25)] + [(DOME[2] * 1.02, CEILING), (17, CEILING)]
sky, faces = lathe(rise, 96, at=(DOME[0], DOME[1], 0))
sky[:, 1] = np.minimum(sky[:, 1], FRONT + .3)   # it ends at the wall about the stage
scene.add(mesh((sky, faces), material=heaven),
          P.Torus(DOME[2] + .06, .09, **gilt).shift((DOME[0], DOME[1], CEILING - .02)))

ys = np.linspace(-1.2, -17, 30)
scene.add(P.Mesh(np.array([(x, y, float(floor(y))) for x in (-7, 7) for y in ys]), sheet(2, len(ys)), double_sided=True, normals="smooth",
                 material=made("Aisle", pile="#5d1019", border=GOLD, pale="#6b4326", deep="#3c2212", half=.62)))

# ---------------------------------------------------------------- the stage: its arch, its boards, its footlights
arch = [(OPENING, z) for z in np.linspace(0, 4.5, 12)[:-1]]
arch += [(OPENING * math.cos(a), 4.5 + 1.35 * math.sin(a)) for a in np.linspace(0, math.pi, 73)]
arch += [(-OPENING, z) for z in np.linspace(4.5, 0, 12)[1:]]
wall = P.Difference(P.Polygon((-6.7, -1.6, 0), (6.7, -1.6, 0), (6.7, CEILING + .2, 0), (-6.7, CEILING + .2, 0)),
                    P.Polygon((OPENING, -1.7, 0), *((x, z, 0) for x, z in arch), (-OPENING, -1.7, 0)))
wall_silk = made("Damask", ground=TEAL, figure=TEAL_FIGURE)
scene.add(standing(wall, .55, FRONT + .005, material=wall_silk),
          framed(arch, [(.02, -.62), (.02, -.22)], color="#171210", roughness=.8),
          framed(arch, [(.02, -.22), (.02, .05), (.05, .12), (.10, .12), (.13, .07)], **gilt),
          framed(arch, [(.13, .07), (.17, .04), (.30, .04), (.34, .07)], color=CREAM, roughness=.55),
          framed(arch, [(.34, .07), (.36, .15), (.42, .20), (.49, .18), (.53, .10), (.55, 0)], **gilt))
path = np.array(arch)
length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
direction = np.gradient(path, axis=0)
direction /= np.linalg.norm(direction, axis=1)[:, None]
beads = np.arange(.06, length[-1], .118)
bx, bz = (np.interp(beads, length, path[:, k] + .235 * n) for k, n in ((0, -direction[:, 1]), (1, direction[:, 0])))
scene.add(P.Copies(P.Sphere(radius=.042, resolution=20, **gilt), P.Rows(place=np.stack([bx, np.full(len(bx), FRONT - .05), bz], 1))))


def crescent(wide, high, bow, y):
    """A mouth: a sickle lying on its back, or on its face where `bow` is negative."""
    xs = np.linspace(-1, 1, 25)
    low, up = [(wide * x, y + bow * x * x - high * (1 - x * x)) for x in xs], [(wide * x, y + bow * x * x) for x in xs[::-1]]
    return P.Polygon(*((x, z, 0) for x, z in low + up[1:-1]))


def mask(glad):
    """A player's mask, .8 m high, with holes for its eyes and its mouth."""
    a = np.linspace(0, TAU, 60, endpoint=False)
    face = P.Polygon(*((.30 * math.cos(q) * (1 + .13 * math.sin(q)), .40 * math.sin(q), 0) for q in a))
    eyes = [crescent(.075, .055, -.05 if glad else .03, .085).rotate((-.12 if glad else -.42) * s).shift((s * .125, .0, 0)) for s in (-1, 1)]
    mouth = crescent(.17, .13, .10, -.17) if glad else crescent(.13, -.10, -.09, -.17)
    return P.Difference(face, *eyes, mouth).round_corners(.03)


for side, glad in ((-1, True), (1, False)):    # over the arch, the glad one and the sad one
    scene.add(P.Extrusion(mask(glad), .10, bevel=.014, **gilt).rotate(-side * .28).rotate(P.PI / 2, axis=P.RIGHT, about_point=P.ORIGIN)
              .shift((side * .36, FRONT - .10 + .03 * side, 7.18)))
a = np.linspace(0, TAU, 73)
oval = [(1.05 * math.cos(q), 7.2 + .66 * math.sin(q)) for q in a[::-1]]
scene.add(standing(P.Ellipse(2.1, 1.32).shift((0, 7.2, 0)), .05, FRONT - .05, color="#5d1019", roughness=.7),
          framed(oval, [(-.04, 0), (-.03, .10), (.03, .14), (.08, .10), (.10, 0)], **gilt))
for side in (-1, 1):                           # laurels from the medallion along the arch, and a pilaster beside it
    leaves = []
    for k in range(17):
        q = .30 + .054 * k
        x, z, lean = side * (OPENING + 1.02) * math.sin(q * 1.02), 4.62 + 2.02 * math.cos(q * 1.02), -side * q * .72
        for s in (-1, 1):
            leaves.append(P.Ellipse(.25 - .006 * k, .085).rotate(lean + s * .55).shift((x + .03 * s * math.sin(lean), z + .07 * s, 0)))
    scene.add(P.Copies([P.Extrusion(leaf, .035, bevel=.012, **gilt) for leaf in leaves],
                       P.Rows(place=np.tile((0., FRONT - .001, 0.), (len(leaves), 1)), turn=np.tile(np.array([math.sin(P.PI / 4), 0, 0, math.cos(P.PI / 4)]), (len(leaves), 1)),
                              which=np.arange(len(leaves)))),
              P.Box(.34, .10, 5.3, bevel=.02, color=CREAM, roughness=.55).shift((side * 5.02, FRONT - .05, 2.05)),
              P.Box(.12, .05, 4.6, bevel=.02, **gilt).shift((side * 5.02, FRONT - .11, 2.05)),
              P.Box(.46, .18, .16, bevel=.04, **gilt).shift((side * 5.02, FRONT - .09, 4.78)),
              P.Box(.40, .14, .10, bevel=.03, **gilt).shift((side * 5.02, FRONT - .07, 4.62)))
crown = [(.0, -.62), (-.05, -.60), (-.05, -.52), (-.02, -.50), (-.02, -.30), (-.10, -.27), (-.14, -.20), (-.12, -.13), (-.22, -.10), (-.26, -.03), (-.26, .02)]
scene.add(swept([(DEEP + d, h) for d, h in crown], CEILING, **gilt),
          P.Mesh(np.array([(x, FRONT + d, CEILING + h) for d, h in crown for x in (-6.7, 6.7)]), sheet(len(crown), 2), normals="smooth", crease=40 * P.DEGREES, double_sided=True, **gilt))

apron = [(x, -1.55 + .55 * (x / 5.2) ** 2) for x in np.linspace(-5.2, 5.2, 41)]
boards = made("Boards", pale="#a9713f", deep="#6b3f20", board=.145, shine=.40)
top = np.array([(x, y, 0.) for x, y in apron] + [(x, y_far, 0.) for y_far in (3., 11.) for x in np.linspace(-9, 9, 41)])
scene.add(P.Mesh(top, sheet(3, 41), material=boards, double_sided=True),
          P.Mesh(np.array([(x, y, z) for z in (0, -1.6) for x, y in apron]), sheet(2, 41), normals="smooth", color="#43241a", roughness=.45, double_sided=True),
          mesh(tube([(x, y, -.035) for x, y in apron], .045), **gilt))
panels = P.Difference(P.RoundedRectangle(corner_radius=.05, width=.92, height=.62), P.RoundedRectangle(corner_radius=.03, width=.82, height=.52))
panel_x = np.linspace(-4.44, 4.44, 9)
scene.add(P.Copies(P.Extrusion(panels, .035, bevel=.012, **gilt).rotate(P.PI / 2, axis=P.RIGHT, about_point=P.ORIGIN),
                   P.Rows(place=np.array([(x, -1.545 + .55 * (x / 5.2) ** 2, -.52) for x in panel_x]), turn=np.arctan(1.1 * panel_x / 5.2 ** 2))))
hood = lathe([(.135 * math.cos(a), .135 * math.sin(a)) for a in np.linspace(0, math.pi / 2, 9)], 28)
hood = (hood[0], hood[1][(hood[0][hood[1]][:, :, 1] <= 1e-6).all(1)])                    # half a dome, open towards the stage
shells = np.array([(x, -1.32 + .55 * (x / 5.2) ** 2, .012) for x in np.linspace(-3.72, 3.72, 13)])
scene.add(P.Copies(mesh(hood, **brass), P.Rows(place=shells)),
          P.Copies(glowing(P.Sphere(radius=.032, color="#fff1d6", casts_shadows=False), light((2.6, 1.4, .55), foot)),
                   P.Rows(place=shells + (0, .055, .05))))

# ---------------------------------------------------------------- the curtain
TOP = 6.1


def half_curtain(side):
    def cloth(u, v):
        drawn = X.ago(opening, (1 - v) * .42)                     # the hem comes after the rail
        moving = X.ago(opening, (1 - v) * .42) - X.ago(opening, (1 - v) * .42 + .25)
        inner = -.10 + (3.62 + .10) * drawn
        x = inner + (4.75 - inner) * u
        folds = TAU * (12.5 * u + .10 * X.sin(5 * u + 2.6 * v + side))
        deep = (.085 + .085 * drawn) * (1.12 - .35 * v)
        y = .35 + deep * X.sin(folds) + .03 * X.sin(2.3 * folds + 1.7 * v) + .55 * moving * X.sin(3 * v + 5 * u)
        return side * (x + .030 * X.sin(2 * folds)), y - .03 * side, .012 + TOP * v

    return P.ParametricSurface(cloth, resolution=(260, 30), material=velvet)


def swag(u, v):
    """The pelmet: five swags under the arch, v from its rail down."""
    p = 5 * u
    in_one = X.sin(P.PI * (p - X.floor(p)))
    drop = .55 + .52 * in_one
    fold = X.sin(TAU * (3.2 * v + .25)) * in_one * .018 + .035 * X.sin(TAU * 40 * u) * (1 - in_one)
    x = 4.6 * (2 * u - 1)
    return x, .02 - .10 * in_one * X.sin(P.PI * v) + fold, 5.95 - .30 * (x / 4.2) * (x / 4.2) - drop * v


pelmet = made("Velvet", cloth=RED, sheen=SHEEN, gold=GOLD, eye=eye, hem=-100, folds=(98, 99))
scene.add(half_curtain(-1), half_curtain(1), P.ParametricSurface(swag, resolution=(300, 24), material=pelmet),
          mesh(tube([(4.6 * (2 * u - 1), -.02 - .02 * math.sin(math.pi * (5 * u % 1)),
                      5.95 - .30 * (4.6 * (2 * u - 1) / 4.2) ** 2 - (.55 + .52 * math.sin(math.pi * (5 * u % 1)))) for u in np.linspace(0, 1, 201)], .035), **gilt))

# ---------------------------------------------------------------- the play's first picture: painted board, and a moon on two ropes


def flat(points, y, low, high, between, stroke=(2, 3), own=.0, sawn=1.):
    """A piece of scenery sawn from board after `points`, painted from `low` at its foot to `high` at its top."""
    return standing(P.Polygon(*((x, z, 0) for x, z in points)), .05, y,
                    material=made("Painted", low=low, high=high, between=between, stroke=stroke, own=own, sawn=sawn))


def ridge(y, height, waves, low, high, own):
    xs = np.linspace(-6.4, 6.4, 90)
    zs = height + sum(a * np.sin(f * xs + p) for a, f, p in waves)
    return flat([(-6.4, 0), (6.4, 0), *zip(xs[::-1], zs[::-1])], y, low, high, (0, height + .5), own=own * night, sawn=.1)       # its sawn edge, a hair wide from the house, would break into dots


cloth = made("Backcloth", low="#3c8f97", middle="#1d4a86", high="#0b1440", bright=.012 + .75 * night, moon=(.0, moon_z, moon_light))
moon = made("Moon", pale="#fff2cf", sea="#c9b78c", middle=(0., MOON_Y, moon_z), radius=MOON_R, bright=.02 + 1.5 * moon_light)
scene.add(P.Mesh(np.array([(-9, 8.8, -.1), (9, 8.8, -.1), (9, 8.8, 13), (-9, 8.8, 13)]), np.array([(0, 1, 2), (0, 2, 3)]), material=cloth, double_sided=True),
          P.Cylinder(MOON_R, .06, direction=P.UP, material=moon, casts_shadows=False).shift((0, MOON_Y, moon_z)),
          *(P.Line3D((x, MOON_Y, moon_z + .7), (x, MOON_Y, 12), thickness=.008, color="#8f8672") for x in (-.5, .5)),
          ridge(7.4, 1.45, ((.32, .55, .6), (.12, 1.4, 2)), "#2d6f86", "#3f8fa0", .22),
          ridge(6.6, .95, ((.30, .75, 2.4), (.08, 2.1, 0)), "#1d4f6d", "#2c6f86", .14),
          ridge(5.7, .52, ((.20, .9, 4.4), (.05, 2.7, 1)), "#123650", "#1c506a", .08))


def pine(x, y, height, wide, color, tip):
    """A pine cut from board."""
    side = []
    for k in range(6):
        a, b = k / 6, (k + 1) / 6
        side += [(wide * (1 - a) ** .85 * .5, .14 + .86 * a), (wide * (1 - b) ** .85 * .5 * .62, .14 + .86 * (b - .02))]
    side = [(.05 * wide, 0), (.05 * wide, .14), *side[:-1], (0, 1)]
    outline = [(x + a, height * b) for a, b in side] + [(x - a, height * b) for a, b in side[::-1][1:]]
    return flat(outline, y, color, tip, (0, height), stroke=(5, 2), own=.05 * night)


for x, y, height, wide in ((-3.9, 2.9, 4.9, 2.2), (4.05, 2.7, 4.4, 2.1), (-3.2, 4.2, 3.9, 1.8), (3.25, 4.0, 4.3, 1.8), (-4.3, 5.0, 4.4, 1.9), (4.4, 5.1, 4.2, 1.9),
                           (-2.55, 5.3, 2.5, 1.2), (2.65, 5.35, 2.1, 1.1)):
    scene.add(pine(x, y, height, wide, "#0f3a45", "#2a7476"))
house_x, house_z = 1.75, 1.02                  # a house on the middle hill, with one window lit
scene.add(flat([(house_x - .32, .6), (house_x + .32, .6), (house_x + .32, house_z + .42), (house_x, house_z + .78), (house_x - .32, house_z + .42)], 6.5,
               "#15304a", "#1f4a66", (.6, 1.8), own=.05 * night),
          glowing(P.Box(.13, .03, .18, color="#ffc56a").shift((house_x + .02, 6.47, house_z + .30)), light((2.2, 1.2, .42), night)))

hung = np.array([(-3.3, 7.9, 4.6), (-2.3, 7.7, 5.2), (-1.5, 7.9, 3.9), (1.45, 7.8, 5.1), (2.2, 7.9, 4.2), (3.2, 7.7, 4.9), (-2.75, 7.8, 3.5), (2.95, 7.9, 3.45), (-.75, 7.8, 5.35), (.8, 7.9, 5.5)])
stars = P.Rows(place=lambda r: (r.home[0], r.home[1], r.home[2] + 1.6 * (1 - X.smoothstep(now, over=(OPEN + 1.2 + .22 * r.number, OPEN + 4.0 + .22 * r.number)))),
               home=hung, size=rng.uniform(.75, 1.25, len(hung)))
scene.add(P.Copies(lambda r: glowing(P.Extrusion(P.Star(5, outer_radius=.105, inner_radius=.045), .02, color="#ffe9b0").rotate(P.PI / 2, axis=P.RIGHT, about_point=P.ORIGIN),
                                     light((1.5, 1.2, .72), night * (.75 + .25 * X.sin(now * 2.1 + 2.4 * r.number)))), stars))

for y in (1.7, 3.5, 5.6):                      # black cloth in the wings
    for side in (-1, 1):
        scene.add(P.ParametricSurface(lambda u, v, y=y, side=side: (side * (5.0 + 2.6 * u), y + .07 * X.sin(TAU * 7 * u), 8 * v), resolution=(90, 2), material=black_cloth))
scene.add(P.Box(19, .1, 14, color="#1a1614", roughness=.9).shift((0, 10.8, 6.9)))

# ---------------------------------------------------------------- the lamp on the stage, and the dust in its light
stand = join(lathe([(.21, .05), (.21, .075), (.19, .085), (.03, .10), (.017, .14), (.014, 1.38), (.03, 1.39), (.035, 1.44), (.03, 1.47)], 28),
             *(ball(.032, (.17 * math.cos(a), .17 * math.sin(a), .032), sides=12) for a in (0.5, 0.5 + TAU / 3, 0.5 + 2 * TAU / 3)))
cage = [tube([(.085 * math.sin(b) ** .75 * math.cos(a), .085 * math.sin(b) ** .75 * math.sin(a), LAMP[2] - .135 * math.cos(b) + .005) for b in np.linspace(.25, math.pi, 17)], .0028, 6)
        for a in np.arange(8) * TAU / 8]
cage += [tube([(r * math.cos(a), r * math.sin(a), z) for a in np.linspace(0, TAU, 33)], .003, 6) for r, z in ((.084, LAMP[2]), (.073, LAMP[2] + .06), (.070, LAMP[2] - .065))]
place = (lamp_at[0], lamp_at[1], 0.)
scene.add(mesh(stand, color="#22201f", metalness=.5, roughness=.35).shift(place), mesh(join(*cage), **brass).shift(place),
          glowing(mesh(ball(.042, (0, 0, LAMP[2]), (1, 1, 1.15), 28), color="#e9e2d2", roughness=.25, casts_shadows=False), (9. * ember ** 1.6, 6.6 * ember ** 2.6, 4. * ember ** 5)).shift(place))

COUNT = 280
away = rng.normal(size=(COUNT, 3))
away *= (rng.uniform(.03, 1, COUNT) ** (1 / 2.2) * 1.9 / np.linalg.norm(away, axis=1))[:, None]
deep = np.linalg.norm(away, axis=1)
motes = P.Rows(home=away + LAMP, size=rng.uniform(.5, 1.25, COUNT) * (1.3 - .45 * deep), phase=rng.uniform(0, TAU, COUNT), bright=.5 / (.12 + deep ** 2),
               shown=lambda r: now < OUT + .22,                                       # without its light they would be black specks
               place=lambda r: (r.home[0] + .16 * X.sin(.23 * now + r.phase), r.home[1] + .13 * X.sin(.19 * now + 2 * r.phase),
                                r.home[2] + .12 * X.sin(.27 * now + 3 * r.phase) - .012 * now))
scene.add(P.Copies(lambda r: glowing(P.Sphere(radius=.003, resolution=8, color="#000000", casts_shadows=False),
                                     light((1.0, .74, .46), r.bright * ghost)), motes))

# ---------------------------------------------------------------- the chandelier
ring = lambda r, z: [(r * math.cos(a), r * math.sin(a), z) for a in np.linspace(0, TAU, 73)]          # noqa: E731
CROWNS = ((1.05, 0., 16), (.62, .42, 10), (.27, .74, 5))         # radius, height and lamps of its three rings
metal = [lathe([(0, -.42), (.05, -.38), (.075, -.30), (.04, -.22), (.03, -.10), (.10, 0), (.12, .10), (.05, .22), (.035, .40), (.07, .50), (.035, .60), (.03, .85), (.05, .95), (.015, 1.0), (.012, 4.6)], 28)]
candles = []
for r, z, n in CROWNS:
    metal += [tube(ring(r, z), .020, 10), tube(ring(r, z + .055), .010, 8)]
    for a in np.arange(n) * TAU / n:
        c, s = math.cos(a), math.sin(a)
        metal.append(lathe([(0, 0), (.022, .01), (.040, .05), (.042, .06), (.014, .06), (.013, .12), (0, .12)], 14, at=(r * c, r * s, z + .05)))
        candles.append((r * c, r * s, z + .215))
        if n == 16 and round(a * n / TAU) % 2 == 0:
            metal.append(tube([(q * c, q * s, z + .30 * math.sin(math.pi * (q / r) ** .8) * (1 - q / r) - .02) for q in np.linspace(.05, r, 15)], .012, 8))
drops = np.concatenate([[(r * math.cos(a), r * math.sin(a), z - .035 - .055 * k - (.05 if k == 2 else 0)) for a in np.arange(3 * n) * TAU / (3 * n) for k in range(3)] for r, z, n in CROWNS])
kind = np.tile([.6, .75, 1.3], len(drops) // 3)
chain = [[(R0 * (1 - q) + R1 * q) * math.cos(a), (R0 * (1 - q) + R1 * q) * math.sin(a), Z0 * (1 - q) + Z1 * q - .16 * math.sin(math.pi * q)]
         for (R0, Z0, _), (R1, Z1, _) in zip(CROWNS, CROWNS[1:]) for a in np.arange(16) * TAU / 16 for q in np.linspace(.06, .94, 12)]
glass = np.concatenate([drops, chain])
glass_size = np.concatenate([kind, np.full(len(chain), .5)])
sway = .010 * X.sin(now * .9)
hang = (CHANDELIER[0] + sway, CHANDELIER[1], CHANDELIER[2] + lift)
glint = P.Rows(place=glass, size=np.stack([glass_size, glass_size, 1.5 * glass_size], 1), phase=rng.uniform(0, TAU, len(glass)), turn=rng.uniform(0, 3, len(glass)))
scene.add(mesh(join(*metal), casts_shadows=False, **gilt).shift(hang),
          P.Copies(glowing(mesh(ball(.036, stretch=(1, 1, 1.55), sides=14), color="#fff1d6", casts_shadows=False), light((2.4, 1.35, .55), house)), P.Rows(place=np.array(candles))).shift(hang),
          P.Copies(lambda r: glowing(mesh(lathe([(0, -.022), (.017, 0), (0, .022)], 4), crease=5, color="#fff3dc", metalness=.2, roughness=.12, casts_shadows=False),
                                     light((1., .74, .44), house * (.42 + .40 * X.sin(2.3 * now + r.phase)))), glint).shift(hang))

# ---------------------------------------------------------------- the seats
ROWS, STEP, SPACE, INNER = 9, .92, .585, .93   # rows, from row to row, from seat to seat, the first seat's place beside the aisle
seats = []                                     # x, y, z, turn, row, side, number from the aisle
for row in range(ROWS):
    radius = 7.4 + row * STEP
    for side in (-1, 1):
        for k in range(7):
            a = side * (INNER + SPACE * k) / radius
            x, y = MIDDLE[0] + radius * math.sin(a), MIDDLE[1] - radius * math.cos(a)
            seats.append((x, y, float(floor(y)), a, row, side, k))
seats = np.array(seats)


def panel_back(wide, high, low, thick, y, lean=.10, round_by=.16, **look):
    """A seat's back: upright, its top rounded, leaning a little."""
    outline = [(-wide / 2, low), (wide / 2, low), (wide / 2, high - round_by)]
    outline += [(wide / 2 * math.cos(a) ** .55 if a < math.pi / 2 else -wide / 2 * abs(math.cos(a)) ** .55, high - round_by + round_by * math.sin(a)) for a in np.linspace(.12, math.pi - .12, 17)]
    outline += [(-wide / 2, high - round_by)]
    body = P.Extrusion(P.Polygon(*((x, z, 0) for x, z in outline)), thick, bevel=min(.018, thick * .4), **look)
    return body.rotate(P.PI / 2 + lean, axis=P.RIGHT, about_point=P.ORIGIN).shift((0, y, 0))


back = panel_back(.47, .93, .36, .075, -.155, **plush)
shell = panel_back(.53, .97, .20, .045, -.225, **walnut)
arm = mesh(join(*[(np.array([(x, y, z) for z in (z0, z1) for y in (y0, y1) for x in (x0, x1)], float),
                   np.array([(0, 2, 3), (0, 3, 1), (4, 5, 7), (4, 7, 6), (0, 1, 5), (0, 5, 4), (2, 6, 7), (2, 7, 3), (0, 4, 6), (0, 6, 2), (1, 3, 7), (1, 7, 5)]))
                  for x0, x1, y0, y1, z0, z1 in ((-.322, -.262, -.20, .20, .58, .62), (-.306, -.278, -.12, .10, 0, .58), (.262, .322, -.20, .20, .58, .62), (.278, .306, -.12, .10, 0, .58))]),
           crease=5, **walnut)
seat_rows = P.Rows(place=seats[:, :3], turn=seats[:, 3])
scene.add(P.Copies(back, seat_rows), P.Copies(shell, seat_rows), P.Copies(arm, seat_rows))

# ---------------------------------------------------------------- the people
SPEED, GAP = 3.3, .40                          # metres a second along the aisles, seconds from one to the next
COATS = ("#27364a", "#5b2a35", "#3c4a3a", "#7a5a35", "#1f2024", "#8a7350", "#34506a", "#6a3f55", "#a08e74", "#2f5550", "#8c3b2c", "#4b4458")
SKINS = ("#d3a07c", "#c38a64", "#a76c4a", "#7c4c30", "#d9ab88", "#53321f")
HAIRS = ("#1c1412", "#3a2216", "#6b4423", "#a87840", "#6d6864", "#15131a", "#5a2a18", "#8a6a3c")

FPS = 30
moments = np.arange(0, LENGTH, 1 / FPS)
taken = [i for i in range(len(seats)) if rng.random() < .93]
lanes = {}
for i in taken:                                # the four nearest the middle aisle use it, the others the aisles along the walls
    _, _, _, _, row, side, k = seats[i]
    lanes.setdefault((side, k < 4), []).append(i)
walks = []
for (side, by_middle), members in lanes.items():
    queues = {}                                # who sits deepest in a row goes first
    for i in sorted(members, key=lambda i: -seats[i][6] if by_middle else seats[i][6]):
        queues.setdefault(seats[i][4], []).append(i)
    order = []
    while queues:                              # the front rows fill a little before the others
        keys = sorted(queues)
        row = keys[min(int(rng.exponential(1.3)), len(keys) - 1)]
        order.append(queues[row].pop(0))
        if not queues[row]:
            del queues[row]
    gap = GAP if by_middle else GAP * 36 / 27
    for n, i in enumerate(order):
        walks.append((i, side, by_middle, DOORS + .25 * (side > 0) + gap * (n + rng.uniform(-.22, .22))))
sits, places, turns = {}, [], []
last = max(w[3] for w in walks)
squeeze = (SEATED - 3.6 - DOORS) / (last - DOORS)                          # everybody is in when the lights go
fine = np.arange(-1, LENGTH + 1, 1 / 120)


def smooth(v, over):
    """`v`, a row each 1/120 s, with its corners rounded over so many rows."""
    w = np.hanning(over) / np.hanning(over).sum()
    return np.stack([np.convolve(np.pad(c, over // 2, mode="edge"), w, "valid") for c in v.T], 1)


def ease(start, end):
    u = np.clip((fine - start) / (end - start), 0, 1)
    return u * u * (3 - 2 * u)


def about(yaw, tip):
    """The turn that tips a thing's front up by `tip` about its own x and then turns it by `yaw`, for many at once."""
    yaw, tip = np.broadcast_arrays(np.asarray(yaw) / 2, np.asarray(tip) / 2)
    return np.stack([np.cos(yaw) * np.sin(tip), np.sin(yaw) * np.sin(tip), np.sin(yaw) * np.cos(tip), np.cos(yaw) * np.cos(tip)], -1)


def goes(way, start, face, level, back, down):
    """Somebody walks along `way` from the moment `start`, turns to `face`, and sits `down` so far, `back` from there. When they sat."""
    far = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(way, axis=0), axis=1))])
    pace = SPEED * rng.uniform(.95, 1.05)
    end = start + far[-1] / pace
    gone_by = np.clip((fine - start) * pace, 0, far[-1])
    track = smooth(np.stack([np.interp(gone_by, far, way[:, c]) for c in (0, 1)], 1), 49)
    speed = np.gradient(track, 1 / 120, axis=0)
    fast = np.linalg.norm(speed, axis=1)
    walking = np.nonzero(fast > .4)[0]
    yaw = np.interp(np.arange(len(fine)), walking, np.unwrap(np.arctan2(-speed[walking, 0], speed[walking, 1])))
    yaw += (face + TAU * round((yaw[-1] - face) / TAU) - yaw) * ease(end - .15, end + .3)
    sit, phase = ease(end + .1, end + .65), rng.uniform(0, TAU, 3)
    settle = np.exp(-np.maximum(0, fine - end) / 9) * (1 - ease(DIM, DIM + 2)) * sit      # they look about them until it gets dark
    yaw += .45 * settle * np.sin(.9 * fine + phase[0]) * np.sin(.37 * fine + phase[1])
    track += sit[:, None] * np.array([math.sin(face), -math.cos(face)]) * back
    bob = .028 * np.abs(np.sin(math.pi * gone_by / .72 + phase[2])) * np.clip(fast / pace, 0, 1)
    z = np.where(fine < start - .1, -40, level(track[:, 1]) + bob - down * sit)      # nobody stands about before that
    places.append(np.stack([np.interp(moments, fine, v) for v in (*track.T, z)], 1))
    turns.append(np.interp(moments, fine, yaw))
    return end + .1


for i, side, by_middle, start in walks:
    a, row = seats[i][3], seats[i][4]
    radius = 7.4 + row * STEP - .30                                       # they pass in front of the seats
    lane = side * (.30 if by_middle else 4.98) + .05 * rng.uniform(-1, 1)
    b = np.linspace(math.asin(lane / radius), a, 24)
    way = np.array([(lane, -17.2)] + [(radius * math.sin(q), MIDDLE[1] - radius * math.cos(q)) for q in b])
    sits[i] = goes(way, DOORS + (start - DOORS) * squeeze, a, floor, .30, .43)

s_line, balcony, _ = horseshoe(.62, 160, 420)  # and in the galleries, those who go furthest first
for z, count in zip(TIERS, (15, 12)):
    for side in (0, 1):
        spots = 1.5 + np.arange(count) * .78 + rng.uniform(-.21, .21, count)
        for n, s in enumerate(spots[rng.random(count) < .86]):
            run = np.linspace(.5 * WAY, s, 60)
            run = run if side else WAY - run
            q = min(max((run[-1] - (FRONT - BEND)) / HALF, 0), math.pi)
            way = np.stack([np.interp(run, s_line, balcony[:, c]) for c in (0, 1)], 1)
            face = math.atan2(math.cos(q), .55 + math.sin(q))
            goes(way, DOORS + 1.2 + .62 * n + rng.uniform(-.12, .12), face, lambda y, z=z: np.full(len(y), z + .02), .02, .10)
places, turns = np.stack(places, 1), np.stack(turns, 1)


def person(coat, skin, hair, style):
    """Someone 1.62 m high in a long coat, looking along +y, in one of five heads of hair."""
    body = join(lathe([(.02, 0), (.15, 0), (.165, .03), (.155, .45), (.165, .80), (.185, 1.05), (.198, 1.18), (.19, 1.26), (.15, 1.325), (.085, 1.365), (.055, 1.39), (.05, 1.47)], 28, (1.12, .74, 1)),
                *(tube([(s * .19, 0, 1.25), (s * .235, .01, 1.12), (s * .245, .05, .95), (s * .215, .12, .80)], .047, 12) for s in (-1, 1)))
    head = join(ball(.108, (0, .012, 1.545), (.90, 1.0, 1.16), 24), ball(.022, (0, .122, 1.535), sides=10))
    cap = ball(.117, (0, -.012, 1.572), (.93, 1.0, 1.08), 24)
    if style == 1:
        cap = join(cap, ball(.055, (0, -.075, 1.70), sides=16))
    elif style == 2:
        cap = join(cap, ball(.112, (0, -.035, 1.50), (1.08, .86, 1.1), 22))
    elif style == 3:
        cap = join(ball(.112, (0, -.022, 1.555), (.95, .98, .95), 24), ball(.09, (0, -.045, 1.40), (1., .55, 1.7), 18))
    elif style == 4:
        cap = ball(.108, (0, -.03, 1.535), (.97, .96, .85), 24)
    return P.Group(mesh(body, color=coat, roughness=.85), mesh(head, color=skin, roughness=.55), mesh(cap, color=hair, roughness=.6))


def of(colors, count):
    return [colors[k] for k in rng.integers(0, len(colors), count)]


styles = rng.choice(5, places.shape[1], p=(.32, .22, .20, .19, .07))
for style in range(5):
    these = np.nonzero(styles == style)[0]
    people = P.Rows.from_samples(FPS, dict(place=places[:, these], turn=turns[:, these]), size=rng.uniform(.93, 1.05, len(these)),
                                 coat=of(COATS, len(these)), skin=of(SKINS, len(these)), hair=of(HAIRS, len(these)))
    scene.add(P.Copies(lambda r, style=style: person(r.coat, r.skin, r.hair, style), people))

# A seat is tipped up until somebody sits on it.
tipped = np.stack([1.25 * (1 - np.clip((moments - sits[i]) / .35, 0, 1)) if i in sits else np.full(len(moments), 1.25) for i in range(len(seats))], 1)
hinge = seats[:, :3] + np.stack([.13 * np.sin(seats[:, 3]), -.13 * np.cos(seats[:, 3]), np.full(len(seats), .42)], 1)
cushion = P.Box(.47, .40, .10, bevel=.035, **plush).shift((0, .20, 0))
scene.add(P.Copies(cushion, P.Rows.from_samples(FPS, dict(turn=about(seats[None, :, 3], tipped)), place=hinge)))

# the stagehand comes to the lamp, puts it out and wheels it away
stage_way = np.array([(-6.2, 3.2), (-3.4, 2.2), (-1.2, 1.55), (-.56, 1.46)])
far = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(stage_way, axis=0), axis=1))])
fine = moments
u = np.clip((fine - ENTER) / (REACH - ENTER), 0, 1)
u = 1 - (1 - u) ** 1.35
come = np.stack([np.interp(u * far[-1], far, stage_way[:, c]) for c in (0, 1)], 1)
window = np.hanning(15) / np.hanning(15).sum()
come = np.stack([np.convolve(np.pad(come[:, c], 7, mode="edge"), window, "valid") for c in (0, 1)], 1)
w = np.clip((fine - OUT - 1.2) / 3.4, 0, 1)
w = w * w * (3 - 2 * w)
going = np.stack([LAMP[0] + (WINGS[0] - LAMP[0]) * w, LAMP[1] + (WINGS[1] - LAMP[1]) * w], 1)
leave = np.array(WINGS) - LAMP[:2]
leave /= np.linalg.norm(leave)
round_it = np.clip((fine - OUT - .25) / 1.0, 0, 1)
round_it = round_it * round_it * (3 - 2 * round_it)                         # he pushes it, so he walks round to the other side first
start_angle = math.atan2(*(stage_way[-1] - LAMP[:2])[::-1])
end_angle = math.atan2(-leave[1], -leave[0])
turning = start_angle + ((end_angle - start_angle) % TAU) * round_it
at_lamp = going + .55 * np.stack([np.cos(turning), np.sin(turning)], 1)
hand = np.where((fine < REACH + .2)[:, None], come, at_lamp)
step = np.gradient(hand, 1 / FPS, axis=0)
fast = np.linalg.norm(step, axis=1)
walking = np.nonzero(fast > .15)[0]
to_lamp = np.arctan2(-(going - hand)[:, 0], (going - hand)[:, 1])
heading = np.interp(np.arange(len(fine)), walking, np.unwrap(np.arctan2(-step[walking, 0], step[walking, 1])))
near = np.clip((fine - REACH + .5) / .5, 0, 1)
yaw = heading * (1 - near) + near * (to_lamp + TAU * np.round((heading - to_lamp) / TAU))
trodden = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(hand, axis=0), axis=1))])
stride = np.clip(fast / .8, 0, 1)
swing = np.cos(math.pi * trodden / .60) * stride
up = .02 * np.abs(np.sin(math.pi * trodden / .60)) * stride


def between(start, end):
    u = np.clip((moments - start) / (end - start), 0, 1)
    return u * u * (3 - 2 * u)


held = 1.22 * between(REACH - .3, REACH + .2)                                # his right hand goes to the switch, then to the pole
held += .72 * between(REACH + .2, OUT - .1) * (1 - between(OUT + .15, OUT + .7))


def carried(thing, x, z, tip):
    """A part of whoever walks along `hand`, on a joint `x` to the side and `z` high, tipped forward by `tip`."""
    joint = np.column_stack([hand[:, 0] + x * np.cos(yaw), hand[:, 1] + x * np.sin(yaw), z + up])
    return P.Copies(thing, P.Rows.from_samples(FPS, dict(place=joint[:, None, :], turn=about(yaw, tip)[:, None, :])))


DRILL, SKIN, FELT = dict(color="#303e4c", roughness=.85), dict(color="#c98f6a", roughness=.55), dict(color="#3a2e26", roughness=.9)
eyes = join(*(ball(.0125, (s * .040, .104, 1.562), sides=12) for s in (-1, 1)))
moustache = tube([(x, .117 - 2.2 * x * x, 1.503 - 2.6 * x * x) for x in np.linspace(-.052, .052, 13)], .013, 10)
coat = lathe([(.02, .56), (.165, .56), (.175, .59), (.168, .80), (.182, 1.05), (.196, 1.18), (.188, 1.26), (.15, 1.325), (.085, 1.365), (.055, 1.39), (.05, 1.47)], 32, (1.12, .76, 1))
flat_cap = join(ball(.128, (0, -.005, 1.628), (1.0, 1.08, .42), 28), ball(.085, (0, .105, 1.612), (1.05, .75, .16), 20))
scene.add(carried(P.Group(mesh(coat, **DRILL), mesh(join(ball(.108, (0, .012, 1.545), (.90, 1.0, 1.16), 28), ball(.022, (0, .124, 1.533), sides=12)), **SKIN),
                          mesh(join(ball(.105, (0, -.022, 1.55), (.97, .95, 1.0), 24), moustache), color="#2a1c14", roughness=.7),
                          mesh(eyes, color="#0c0a0a", roughness=.2), mesh(flat_cap, **FELT)), 0, 0, 0))
for side in (-1, 1):
    leg = join(tube([(0, 0, .02), (0, .008, -.36), (0, 0, -.70)], .062, 16), ball(.062, (0, .045, -.715), (.95, 1.75, .85), 16))
    sleeve = join(ball(.062, (0, 0, -.005), sides=18), tube([(0, 0, 0), (0, 0, -.22), (0, .035, -.44)], .050, 16))
    scene.add(carried(mesh(leg, color="#15161a", roughness=.7), side * .085, .77, -side * .40 * swing),
              carried(P.Group(mesh(sleeve, **DRILL), mesh(ball(.043, (0, .042, -.49), (.8, 1, 1.15), 16), **SKIN)), side * .188, 1.235,
                      side * .34 * swing * (1 - between(REACH - .3, REACH + .2) * (side > 0)) + (held if side > 0 else 0)))

# the play: a white clown with a lantern, to where the lamp stood
way = np.array([(5.6, 3.3), (3.2, 2.5), (1.4, 1.95), (.35, 1.62), (0., LAMP[1])])
far = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(way, axis=0), axis=1))])
u = np.clip((moments - PIERROT) / (MARK - PIERROT), 0, 1)
u = u + (1 - (1 - u) ** 2 - u) * .8
walk = np.stack([np.convolve(np.pad(np.interp(u * far[-1], far, way[:, c]), 12, mode="edge"), np.hanning(25) / np.hanning(25).sum(), "valid") for c in (0, 1)], 1)
step = np.gradient(walk, 1 / FPS, axis=0)
fast = np.linalg.norm(step, axis=1)
walking = np.nonzero(fast > .12)[0]
yaw = np.interp(np.arange(len(moments)), walking, np.unwrap(np.arctan2(-step[walking, 0], step[walking, 1])))
face = math.pi * (1 if yaw[-1] > 0 else -1)
turned = np.clip((moments - MARK + .9) / 1.3, 0, 1)
yaw = yaw + (face - yaw) * turned * turned * (3 - 2 * turned)
trodden = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(walk, axis=0), axis=1))])
stride = np.clip(fast / .8, 0, 1)
swing = np.cos(math.pi * trodden / .56) * stride
hand, up = walk, .018 * np.abs(np.sin(math.pi * trodden / .56)) * stride
white = dict(color="#f3efe6", roughness=.8)
clown = P.Group(mesh(join(lathe([(.02, .575), (.245, .575), (.262, .61), (.262, .68), (.225, .95), (.195, 1.18), (.17, 1.28), (.10, 1.355), (.05, 1.40), (.05, 1.47)], 36, (1.08, .84, 1)),
                          ball(.074, (-.17, 0, 1.24), sides=24), tube([(-.17 - .115 * math.sin(1.9 * b), .11 * b * b, 1.24 - .50 * b) for b in np.linspace(0, 1, 15)], .07, 24), ball(.07, (-.279, .11, .74), sides=24),
                          ball(.034, (-.279, .12, .655), sides=20)), **white),
                mesh(lathe([(.05, 1.375), (.15, 1.365), (.195, 1.385), (.205, 1.40), (.19, 1.415), (.13, 1.42), (.05, 1.43)], 36), casts_shadows=False, **white),      # his ruff, which keeps no light from his chin
                mesh(join(ball(.108, (0, .012, 1.545), (.90, 1.0, 1.16), 24), ball(.02, (0, .122, 1.535), sides=10)), color="#fffaf0", roughness=.5),
                mesh(join(ball(.114, (0, -.020, 1.585), (.94, 1.0, 1.02), 24), eyes, tube([(x, .014 + .108 * math.sqrt(1 - (x / .0972) ** 2 - ((8 * x * x - .065) / .125) ** 2), 1.480 + 8 * x * x) for x in np.linspace(-.034, .034, 17)], .0042, 10), *(ball(.028, (0, y, z), sides=12) for y, z in ((.172, 1.16), (.196, .97), (.222, .78)))), color="#15131a", roughness=.6))
arm_up = .16 + .52 * between(MARK + .7, MARK + 2.1)                        # and lifts his lantern
reach_out, hold_at = .47 * np.cos(arm_up) + .20 * np.sin(arm_up), 1.25 + .47 * np.sin(arm_up) - .20 * np.cos(arm_up)
held_at = np.column_stack([walk[:, 0] + .20 * np.cos(yaw) - reach_out * np.sin(yaw), walk[:, 1] + .20 * np.sin(yaw) + reach_out * np.cos(yaw), up + hold_at])
lantern = P.Group(mesh(join(lathe([(.055, -.35), (.06, -.338), (.05, -.33)], 6), lathe([(.06, -.15), (.045, -.10), (.012, -.07), (.01, -.05)], 6),
                            tube([(.045 * math.cos(q), 0, -.05 + .045 * math.sin(q)) for q in np.linspace(0, TAU, 17)], .005, 6),
                            *(tube([(.05 * math.cos(q), .05 * math.sin(q), z) for z in (-.34, -.15)], .005, 6) for q in np.arange(6) * TAU / 6)), color="#2a2018", metalness=.5, roughness=.4),
                  glowing(mesh(ball(.030, (0, 0, -.25), (1, 1, 1.6), 16), color="#fff1d6", casts_shadows=False), (8., 4.6, 1.9)))
scene.add(P.Copies(lantern, P.Rows.from_samples(FPS, dict(place=held_at[:, None, :], turn=yaw[:, None]))),
          carried(mesh(join(ball(.074, sides=18), tube([(.07 * math.sin(math.pi * b), .40 * b, -.20 * math.sin(math.pi / 2 * b)) for b in np.linspace(0, 1, 15)], .07, 24), ball(.07, (0, .40, -.20), sides=24), ball(.036, (0, .47, -.20), sides=20)), **white), .19, 1.25, arm_up))
scene.add(carried(clown, 0, 0, 0))
for side in (-1, 1):
    scene.add(carried(P.Group(mesh(lathe([(.02, -.66), (.095, -.66), (.112, -.64), (.108, -.40), (.09, .0), (.02, .02)], 24), **white),
                              mesh(ball(.055, (0, .055, -.672), (.95, 1.8, .8), 16), color="#15131a", roughness=.5)), side * .095, .705, -side * .36 * swing))
flame = held_at - (0, 0, .25)
flame = tuple(X.sampled(X.SampledTable(0, moments[-1], flame[:, c]), now) for c in range(3))
burning = ramp(PIERROT - .4, PIERROT + .2) * (1 + .05 * X.sin(now * 17.) * X.sin(now * 5.3))
for name, way in (("flame-y", (0, -1, 0)), ("flame-x", (1, 0, 0))):
    panel(name, flame, (.06, .09), (9 + 5 * ramp(MARK + .7, MARK + 2.1)) * burning, (1.0, .60, .26), way=way, two_sided=True)

# ---------------------------------------------------------------- the lens
camera.add_effects(P.ShaderEffect("look.slang", "Glow", radius=.10, amount=.45, over=.72),
                   P.ShaderEffect("look.slang", "Glow", radius=.45, amount=.55, over=.72),
                   P.ShaderEffect("look.slang", "Glow", radius=1.7, amount=.60, over=.72),
                   P.ShaderEffect("look.slang", "Lens", corners=.42, grain=.018, moment=X.floor(now * 24)))

scene.wait(LENGTH)
if __name__ == "__main__":
    P.run(scene)
