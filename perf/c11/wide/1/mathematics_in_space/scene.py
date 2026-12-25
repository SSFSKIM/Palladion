"""Unfolding The Dragon: a strip of paper folded in half twelve times is opened again, each crease to a right angle.

The strip is worked out as it is folded: `strip(t)` starts from one stretch of paper and undoes the folds one after
another. To undo a fold is to take all the paper there is so far, and to swing a second half of it a quarter turn about
the end of the first. At first the strip is a pile of 32 sheets; what is folded finer than that is left out until its fold
opens, as the pile would be too thick to see anything of it.
"""

import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light
from palladion.mobject.handle import Mobject

from paper import atlas

FPS, LENGTH = 60, 8.0
FOLDS = 12                                    # 2**12 = 4096 stretches of paper between creases
BRICK = 5                                     # the first folds, whose layers are seen lying on each other
LAYER = .011                                  # how thick a sheet is there
HIGH, BAND = .84, .075                        # how wide the strip is, standing on its edge, and its gilded border

STARTS = (0.05, 0.62, 1.12, 1.56, 1.95, 2.32, 2.68, 3.02, 3.36, 3.70, 4.08, 4.55)
LASTS = (1.10, 1.02, 0.98, 0.95, 0.95, 0.95, 0.95, 0.98, 1.02, 1.10, 1.30, 1.75)
TILT = (0, 0, 0, .40, .36, .28, .22, .16, .12, .10, .08, .06)         # how steeply the second half is lifted off the first,
LIFT = (0, 0, 0, 0, .05, .12, .19, .25, .28, .30, .31, .29)             # and how far it bends up as a wing does while it swings

EDGE, FLOOR = "#ffa726", "#093347"


def ease(x):
    x = min(max(x, 0.), 1.)
    return x * x * x * (x * (6 * x - 15) + 10)


def turned(v, a):
    c, s = math.cos(a), math.sin(a)
    return np.stack([c * v[:, 0] - s * v[:, 1], s * v[:, 0] + c * v[:, 1], v[:, 2]], 1)


def unit(v):
    return v / np.linalg.norm(v, axis=1, keepdims=True)


def strip(t):
    """At time t, of each stretch: its middle on the floor, the way it runs, the way up, its length, how much
    of its thickness it has, and whether it is there."""
    at = np.array([[0., 0, 0], [1, 0, 0]])                                  # the creases, on the floor
    up = np.array([[0., 0, 1]])
    aside = np.zeros((1, 1))                                                # how far left of the middle of its pile a sheet lies
    there, full = np.ones(1, bool), np.ones(1)
    bend = np.zeros(2)                                                      # at each crease: 1 to the left, -1 to the right
    for k in range(FOLDS):
        now = (t - STARTS[k]) / LASTS[k]
        e = ease((now - .11) / .78)
        turn, reach = -math.pi / 2 * e, 2 ** (k / 2)
        away = turned(at[::-1] - at[-1], turn)
        # it is lifted clear of the first half, swung over and set down, so that few walls go through another
        steep = TILT[k] * ease(now / .36) * (1 - ease((now - .62) / .38))
        wing = LIFT[k] * max(math.sin(math.pi * e), 0)
        out = away[:, :2].mean(0)
        out = out / max(np.linalg.norm(out), 1e-9)

        def height(p):
            along_, far = p @ out, np.linalg.norm(p, axis=1) / reach
            return steep * (.5 * along_ + np.sqrt(.25 * along_ ** 2 + .02)) + wing * reach * far ** 2 / (far + .35)

        mid, d = .5 * (away[1:, :2] + away[:-1, :2]), .05
        slope = np.stack([(height(mid + s) - height(mid - s)) / (2 * d) for s in ((d, 0), (0, d))], 1)
        away[:, 2] += height(away[:, :2]) - height(np.zeros((1, 2)))
        # every wall leans with the plane it stands on, so that the strip stays whole at its creases
        lean = turned(up[::-1], turn) - np.c_[slope, np.zeros(len(up))]
        # the two halves lie on either side of the plane in which the pile parts
        pile = LAYER * 2 ** (BRICK - k) if k < BRICK else 0
        by = (1 - e) * pile / 4
        aside = np.r_[aside - by, -(aside + by)[::-1]]
        at = np.r_[at, away[1:] + at[-1]]
        up = np.r_[up, unit(lean)]
        there = np.r_[there, np.full(len(there), k < BRICK or t >= STARTS[k])]
        # from the sixth fold on the second half comes out of the first, inside which it is not seen
        full = np.r_[full, full[::-1] * (1 if k < BRICK else .4 + .6 * ease((now - .10) / .25))]
        bend = np.r_[bend[:-1], 1, -bend[:-1][::-1]]
    run = at[1:] - at[:-1]
    left = unit(np.stack([-run[:, 1], run[:, 0], np.zeros(len(run))], 1))
    run = unit(run)
    # round a crease a sheet on the outside is longer, one on the inside shorter
    before, after = -aside[:, 0] * bend[:-1], -aside[:, 0] * bend[1:]
    middle = .5 * (at[1:] + at[:-1]) + aside * left + .5 * (after - before)[:, None] * run
    return middle, run, up, 1 + before + after, full, there


def quaternions(x, z):
    """The turns that take +x to `x` and +z as near to `z` as that leaves it."""
    y = unit(np.cross(z, x))
    z = np.cross(x, y)
    m = np.stack([x, y, z], 2)
    w = np.sqrt(np.maximum(1 + m[:, 0, 0] + m[:, 1, 1] + m[:, 2, 2], 0)) / 2
    a = np.sqrt(np.maximum(1 + m[:, 0, 0] - m[:, 1, 1] - m[:, 2, 2], 0)) / 2
    b = np.sqrt(np.maximum(1 - m[:, 0, 0] + m[:, 1, 1] - m[:, 2, 2], 0)) / 2
    c = np.sqrt(np.maximum(1 - m[:, 0, 0] - m[:, 1, 1] + m[:, 2, 2], 0)) / 2
    signs = [np.where(m[:, i, j] - m[:, j, i] < 0, -1., 1.) for i, j in ((2, 1), (0, 2), (1, 0))]
    q = np.stack([a * signs[0], b * signs[1], c * signs[2], w], 1)
    # a half turn has no w to take the signs from
    half = w < 1e-4
    if half.any():
        s = np.where(m[half, 0, 1] + m[half, 1, 0] < 0, -1., 1.)
        q[half] = np.stack([a[half], b[half] * s, c[half], np.zeros(half.sum())], 1)
    return q / np.linalg.norm(q, axis=1, keepdims=True)


@P.cached
def film():
    moments = round(FPS * LENGTH) + 1
    place, turn, long, there, way = [], [], [], [], []
    for n in range(moments):
        at, run, up, length, full, seen = strip(n / FPS)
        place.append(at)
        long.append(np.c_[length * (.985 + .015 * full), full, .99 + .01 * full])
        turn.append(quaternions(run, up))
        there.append(seen)
        way.append(run)
    turn = np.array(turn)
    flip = np.sign(np.sum(turn[1:] * turn[:-1], axis=2))
    flip[flip == 0] = 1
    turn[1:] *= np.cumprod(flip, axis=0)[:, :, None]
    return np.array(place, np.float32), np.array(turn, np.float32), np.array(long, np.float32), np.array(there), np.array(way, np.float32)


def smoothed(v, seconds):
    s = seconds * FPS
    k = np.arange(-round(3 * s), round(3 * s) + 1)
    w = np.exp(-.5 * (k / s) ** 2)
    pad = len(k) // 2
    v = np.r_[np.repeat(v[:1], pad, 0), v, np.repeat(v[-1:], pad, 0)]
    return np.stack([np.convolve(c, w / w.sum(), "valid") for c in v.reshape(len(v), -1).T], 1)


place, turn, long, there, way = film()
moments = len(place)
seconds = np.arange(moments) / FPS

# ---------------------------------------------------------------- where it is seen from
middle, size = np.zeros((moments, 3)), np.zeros(moments)
for n in range(moments):
    seen = place[n][there[n]]
    lo, hi = seen.min(0), seen.max(0)
    middle[n] = .5 * (lo + hi)
    size[n] = np.sqrt(((seen - middle[n])[:, :2] ** 2).sum(1).max()) + .5
size = np.exp(smoothed(np.log(size), .30))[:, 0]
middle = smoothed(middle / size[:, None], .30) * size[:, None]


def along(*stops):
    """A value that passes smoothly through (second, value) pairs."""
    t, v = zip(*stops)
    return smoothed(np.interp(seconds, t, v), .35)[:, 0]


def follow(values):
    values = np.asarray(values).reshape(moments, -1)
    table = X.SampledTable(0, (moments - 1) / FPS, values)
    got = [X.sampled(table, X.time(), k) for k in range(values.shape[1])]
    return got[0] if len(got) == 1 else got


scene = P.Scene(fps=FPS, background="#030507")
view = scene.camera
FOV = 30 * P.DEGREES
LAST = 108.4                                  # from here the finished dragon lies along the picture, its tail to the left
distance = size * along((0, 4.25), (1.75, 3.3), (3.7, 1.6), (5.1, 3.05), (6.0, 2.95), (6.8, 2.9), (8, 2.75))
azimuth = P.DEGREES * along((0, LAST + 62), (3, LAST + 40), (6.8, LAST + 4), (8, LAST))
elevation = P.DEGREES * along((0, 20), (1.6, 18.5), (4.0, 16), (6.6, 60), (8, 63))


# from afar the gilded edge is drawn thicker than paper is, so that it stays a line
thick, long = np.sqrt(LAYER ** 2 + (.0008 * distance) ** 2), long.copy()
long[:, :, 0] *= ((1 + thick) / (1 + LAYER))[:, None]
long[:, :, 1] *= (thick / LAYER)[:, None]


def pictured(points, at, n):
    """Where the camera of frame n, looking at `at`, sees the points: across, up (1 is the frame's top) and how far off."""
    ca, sa, ce, se = np.cos(azimuth[n]), np.sin(azimuth[n]), np.cos(elevation[n]), np.sin(elevation[n])
    back, right, above = np.array([ce * ca, ce * sa, se]), np.array([-sa, ca, 0]), np.array([-se * ca, -se * sa, ce])
    rel = points - at
    deep = distance[n] - rel @ back
    return rel @ right / deep / math.tan(FOV / 2), rel @ above / deep / math.tan(FOV / 2), deep, right, above


def centred(at):
    """`at`, moved so that the strip lies in the middle of the picture."""
    out = at.copy()
    for n in range(moments):
        mid, half = place[n][there[n]], .5 * way[n][there[n]]
        seen = np.r_[mid - half, mid + half, mid - half + (0, 0, HIGH), mid + half + (0, 0, HIGH)]
        for _ in range(4):
            x, y, deep, right, above = pictured(seen, out[n], n)
            ahead = deep > .3 * distance[n]
            by = [.5 * (np.percentile(v[ahead], 1) + np.percentile(v[ahead], 99)) for v in (x, y)]
            out[n] += (by[0] * right + by[1] * above) * distance[n] * math.tan(FOV / 2) * .9
    return smoothed((out - middle) / size[:, None], .30) * size[:, None] + middle


target = centred(middle)
view.set(look_at=follow(target), distance=follow(distance), azimuth=follow(azimuth), elevation=follow(elevation), fov=FOV)

# ---------------------------------------------------------------- the last thing that happens: fire runs down the whole strip
LIGHTS, ENDS = 5.9, 7.35
share = (np.arange(place.shape[1]) + .5) / place.shape[1]
passed = np.interp(seconds, (LIGHTS, ENDS), (0, 1.0))[:, None] - share[None]                  # how far the fire is past each stretch
woken = np.interp(seconds, (ENDS, ENDS + .16, LENGTH), (0, .30, .12))[:, None]                 # at the end all of it flares up
heat = np.where(passed >= 0, .15 + woken + .85 * np.exp(-np.maximum(passed, 0) / .06), np.exp(np.minimum(passed, 0) / .003))
heat = (heat * np.clip((seconds - LIGHTS) / .1, 0, 1)[:, None]).astype(np.float32)[:, :, None]

# ---------------------------------------------------------------- light: lamps that keep their place about the strip as it grows
dimmed = along((0, 1), (5.7, 1), (7.2, .13))
risen = along((0, 0), (4.0, 0), (5.4, 1), (8, 1))                       # a lamp from above, for when it is seen from above


def lamp(name, round_, high, off, size_, color, lux, shadows, share=1.0):
    """A panel `off` times as far away as the strip is large, `size_` times as large, that gives `lux` in the middle."""
    a, h = round_ * P.DEGREES, high * P.DEGREES
    panel = Light(kind="rectangle", size=size_, key=name, color=color, casts_shadows=shadows)
    panel.translation = off * math.cos(h) * math.cos(a), off * math.cos(h) * math.sin(a), off * math.sin(h)
    panel.aim((0, 0, 0))
    panel.power = follow(math.pi * lux * dimmed * share * (off * size) ** 2)
    return Mobject(panel)


lamps = P.Group(lamp("key", LAST - 100, 34, 2.3, (.36, .36), (1.0, .78, .52), 13, True),
                lamp("above", LAST - 145, 66, 2.6, (.5, .5), (1.0, .80, .54), 11, True, risen),
                lamp("front", LAST + 35, 42, 2.6, (1.6, 1.6), (1.0, .84, .70), 1.5, False),
                lamp("rim", LAST + 135, 18, 2.4, (1.4, .5), (.50, .66, 1.0), 2.4, True))
lamps.scale(follow(size), about_point=P.ORIGIN).shift(follow(middle * (1, 1, 0)))
fill = Light(kind="fill", key="fill", color=(1.0, .92, .84))
fill.illuminance = follow(.16 * dimmed)
room = Light(kind="sky", key="room", color=(.7, .8, .9), horizon=(.45, .60, .70), ground=(.10, .10, .12), casts_shadows=True)
room.illuminance = follow(.06 * dimmed)                                 # what the gold has to reflect
fill, room = Mobject(fill), Mobject(room)

# ---------------------------------------------------------------- the paper: red on one side, blue on the other, a gilded border
rows = P.Rows.from_samples(FPS, dict(place=place, turn=turn, size=long, heat=heat), there=there)


RIGHT, LEFT, EDGES = ("right",), ("left",), ("right", "left", "ends", "top")


def sheet(low, high, thick, long, sides):
    """Some faces of a box in the x-z plane, and where each corner lies on the picture of the paper, whose upper half is
    the right side's red and whose lower half is the left side's blue."""
    x, y, whole = .5 * long, .5 * thick, (0, 0, 1, 1)
    faces = {"right": [([(-x, -y, low), (x, -y, low), (x, -y, high), (-x, -y, high)], (0, .5, 1, 1))],
             "left": [([(x, y, low), (-x, y, low), (-x, y, high), (x, y, high)], (0, 0, 1, .5))],
             "ends": [([(x, -y, 0), (x, y, 0), (x, y, high), (x, -y, high)], whole),
                      ([(-x, y, 0), (-x, -y, 0), (-x, -y, high), (-x, y, high)], whole)],
             "top": [([(-x, -y, high), (x, -y, high), (x, y, high), (-x, y, high)], whole)]}
    faces = [f for side in sides for f in faces[side]]
    points = np.array([p for corners, _ in faces for p in corners], float)
    uvs = np.array([at for _, (a, b, c, d) in faces for at in ((a, b), (c, b), (c, d), (a, d))], float)
    triangles = [(4 * i + a, 4 * i + b, 4 * i + c) for i in range(len(faces)) for a, b, c in ((0, 1, 2), (0, 2, 3))]
    return points, triangles, uvs


COLOUR, METAL, ROUGH = (P.ImagePaint(a) for a in P.cached(atlas)(high=HIGH - BAND))


def burning(heat, embers, flame):
    """The light of a thing by how hot it is: red as embers are, and towards white where the fire is."""
    return tuple(a * heat + b * heat ** 3 for a, b in zip(embers, flame))


def side(which, glow):
    points, triangles, uvs = sheet(0, HIGH - BAND, .9 * LAYER, 1 + LAYER, which)
    out = P.Mesh(points, triangles, uvs=uvs, color=COLOUR, metalness=METAL, roughness=ROUGH)
    out.node.emission = glow
    return out


def paper(row):
    points, triangles, _ = sheet(HIGH - BAND, HIGH, .9 * LAYER, 1 + LAYER, EDGES)
    border = P.Mesh(points, triangles, color=EDGE, metalness=.6, roughness=.46)
    border.node.emission = burning(row.heat, (4.0, 1.5, .10), (7, 4, .5))
    red = side(RIGHT, burning(row.heat, (.55, .03, .004), (2.6, .9, .08)))
    blue = side(LEFT, burning(row.heat, (.05, .02, .01), (.5, .25, .08)))
    return P.Group(red, blue, border)


dragon = P.Copies(paper, rows)

# ---------------------------------------------------------------- the floors of the red rooms, which the fire lights
right = .5 * np.stack([way[-1][:, 1], -way[-1][:, 0]], 1)
corner, room_of, walls = np.unique(np.floor(place[-1][:, :2] + right + .01).astype(int), axis=0, return_inverse=True, return_counts=True)
room_of, shut = room_of.reshape(-1), walls >= 3
warmth = np.stack([np.bincount(room_of, h, len(walls)) / walls for h in heat[:, :, 0]])[:, shut]
chance = np.random.default_rng(3)
fast, when = chance.uniform(2.5, 6, shut.sum()), chance.uniform(0, 7, shut.sum())
warmth = warmth * (1 + .30 * np.sin(fast * seconds[:, None] + when) + .16 * np.sin(2.3 * fast * seconds[:, None] + 2 * when))


def ember(row):
    out = P.Mesh([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)], [(0, 1, 2), (0, 2, 3)], color="#2a0d08", roughness=1, casts_shadows=False)
    out.node.emission = burning(row.heat, (1.5, .13, .008), (4.5, 2.0, .2))
    return out


floors = P.Copies(ember, P.Rows.from_samples(FPS, dict(heat=warmth[:, :, None].astype(np.float32)), place=np.c_[corner[shut], np.full(shut.sum(), .012)],
                                             there=warmth > .004))

# ---------------------------------------------------------------- the table
rings, spokes = 40, 96
radii = np.r_[0, np.geomspace(.02, 1, rings)][1:]
angles = np.arange(spokes) * P.TAU / spokes
points = np.r_[[(0., 0, 0)], [(r * math.cos(a), r * math.sin(a), 0) for r in radii for a in angles]]
faces = [(0, 1 + i, 1 + (i + 1) % spokes) for i in range(spokes)]
for r in range(rings - 1):
    for i in range(spokes):
        a, b = 1 + r * spokes + i, 1 + r * spokes + (i + 1) % spokes
        faces += [(a, a + spokes, b + spokes), (a, b + spokes, b)]
light = P.ManimColor(FLOOR).to_rgba()[:3]
shades = [light * min(1, 1.25 / (1 + (30 * r / 3.2) ** 2)) for r in np.r_[0, np.repeat(radii, spokes)]]   # it goes off into the dark
table = P.Mesh(points, faces, normals="smooth", vertex_colors=np.array(shades), metalness=.85, roughness=.8)
shine = along((0, 1), (4.0, 1), (5.4, .5), (8, .5))                          # darker when it is all that lies round the strip
table.node.base_color = follow(np.repeat(shine[:, None], 3, 1))
table.scale(follow(size * 30), about_point=P.ORIGIN).shift(follow(np.c_[middle[:, :2], np.full(moments, -.003)]))

view.add_effects(P.ShaderEffect("look.slang", "Spill", radius=.16, amount=.55, above=.5, tint="#ffe2bd"),
                 P.ShaderEffect("look.slang", "Spill", radius=1.1, amount=1.1, above=.45, tint="#ffb070"),
                 P.ShaderEffect("look.slang", "Grade", corners=.42, contrast=1.12, colour=1.10, shade="#7fb8d8", grain=.03, moment=X.time() * FPS))

scene.add(table, dragon, floors, lamps, fill, room)
scene.wait(LENGTH)

if __name__ == "__main__":
    P.run(scene)
