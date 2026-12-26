"""Four thousand years in eight seconds: an ox's head, cut into sandstone, turns and becomes the letter A; the sun goes down on
it, light stands in the cut, and from it all the world's signs light up, block after block, to the horizon.

`ox.py` has the poses of the sign, `signs.py` the other signs, `city.py` the blocks, `stone.slang` the stone, the sky and the glow."""

import math
from itertools import combinations

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light

import city
import ox
import signs

LENGTH, FPS = 8.0, 60
N = int(LENGTH * FPS) + 1
T = np.linspace(0, LENGTH, N)
now = X.time()


def live(values):
    """A value a frame, as what the scene reads at each moment: a number, or a tuple of them."""
    v = np.asarray(values, float)
    table = X.SampledTable(0, LENGTH, v)
    return X.sampled(table, now) if v.ndim == 1 else tuple(X.sampled(table, now, k) for k in range(v.shape[1]))


def keyed(*keys):
    """Through (time, value) keys without a corner: a monotone cubic."""
    t, v = np.array([k[0] for k in keys], float), np.array([np.atleast_1d(k[1]) for k in keys], float)
    h, s = np.diff(t), np.diff(v, axis=0) / np.diff(t)[:, None]
    m = np.zeros_like(v)
    for i in range(1, len(t) - 1):
        a, b = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
        with np.errstate(divide="ignore", invalid="ignore"):
            m[i] = np.where(s[i - 1] * s[i] > 0, (a + b) / (a / s[i - 1] + b / s[i]), 0)
    i = np.clip(np.searchsorted(t, T, "right") - 1, 0, len(h) - 1)
    u = np.clip((T - t[i]) / h[i], 0, 1)[:, None]
    out = (1 + 2 * u) * (1 - u) ** 2 * v[i] + u * (1 - u) ** 2 * h[i][:, None] * m[i] + u * u * (3 - 2 * u) * v[i + 1] + u * u * (u - 1) * h[i][:, None] * m[i + 1]
    return out[:, 0] if out.shape[1] == 1 else out


# ---------------------------------------------------------------- the sign
SIZE = 1.04
TURN = [(1.35, 2.3), (2.55, 3.45), (3.5, 4.05)]
pts = ox.at(T, TURN, ox.TURNS)
drawn = .42 + .58 * ox.smooth(T / 1.0)          # at first the head is there and the horns are still being cut


def cut_to(p, share):
    """The two sides of the head only as far as `share` of their length."""
    q = p.copy()
    for s in (0, ox.SIDE):
        side, k = p[s:s + ox.SIDE], np.arange(ox.SIDE) / (ox.SIDE - 1)
        for c in range(3):
            q[s:s + ox.SIDE, c] = np.interp(np.minimum(k, share), k, side[:, c])
    return q


pts = np.array([cut_to(p, s) if s < 1 else p for p, s in zip(pts, drawn)])
link = ox.ORDER + 4.0 * (ox.LINKS > 0)
link[2 * ox.SIDE + ox.BAR:2 * ox.SIDE + ox.BAR + 2] = -1.0                   # the eyes are dots

# Where the two horns are being cut at each moment.
TIPS = [SIZE * np.array([[np.interp(s * (ox.SIDE - 1), np.arange(ox.SIDE), p[k:k + ox.SIDE, c]) for c in (0, 1)] for p, s in zip(ox.at(T, TURN, ox.TURNS), drawn)])
        for k in (0, ox.SIDE)]

LOOK = "stone.slang"
TEXELS = (3072, 2048)


def strokes(p, limit, run=-9.0):
    """The picture of distances of one pose, or of the sign as it changes."""
    if p.ndim == 2:
        rows = [(*(SIZE * v for v in q), l) for q, l in zip(p, link)]
    else:
        rows = [(*live(SIZE * p[:, i]), l) for i, l in enumerate(link)]
    return P.ShaderTexture(LOOK, "Strokes", size=TEXELS, pts=rows, limit=limit, run=run)


pose = ox.poses()
square = keyed((2.9, 3.0), (3.4, 1.12), (3.8, SIZE), (8, SIZE))      # the peak and the feet are cut off straight
gold = keyed((3.85, -.2), (4.65, 1.3), (8, 1.3))
sign = strokes(pts, live(square), live(gold))
first, second = strokes(ox.turned(pose[0], 0), 3.0), strokes(ox.turned(pose[1], -90), 3.0)

# ---------------------------------------------------------------- the sun, and the light after it
azimuth = np.radians(np.where(T < 5.6, keyed((0, 32), (1.3, 58), (2.4, 113), (2.95, 115), (3.55, 138), (4.6, 137), (8, 136)), 38.0))   # the sun, then the moon
height = np.radians(np.where(T < 5.6, keyed((0, 18), (1.4, 25), (3.0, 26), (4.0, 19), (4.5, 9), (5.4, 1.5), (8, 1.5)), 27.0))
towards = np.column_stack([np.cos(height) * np.cos(azimuth), np.cos(height) * np.sin(azimuth), np.sin(height)])
SUNSET = (math.cos(math.radians(128)), math.sin(math.radians(128)), 0.0)


def facing(d):
    """The turn of a lamp that shines from the direction `d`."""
    z = d / np.linalg.norm(d)
    x = np.cross((0, 0, 1), z)
    x /= np.linalg.norm(x)
    y = np.cross(z, x)
    m = np.array([x, y, z]).T
    w = math.sqrt(max(0, 1 + m[0, 0] + m[1, 1] + m[2, 2])) / 2
    if w > .1:
        return np.array([(m[2, 1] - m[1, 2]) / (4 * w), (m[0, 2] - m[2, 0]) / (4 * w), (m[1, 0] - m[0, 1]) / (4 * w), w])
    a = math.sqrt(max(0, 1 + m[0, 0] - m[1, 1] - m[2, 2])) / 2
    return np.array([a, (m[0, 1] + m[1, 0]) / (4 * a), (m[0, 2] + m[2, 0]) / (4 * a), (m[2, 1] - m[1, 2]) / (4 * a)])


turns = np.array([facing(d) for d in towards])
for i in range(1, N):
    if turns[i] @ turns[i - 1] < 0:
        turns[i] *= -1
sun = Light(kind="directional", key="sun", casts_shadows=True, angular_size=.02)
sun.rotation = live(turns)
DAY = keyed((0, (1.0, .66, .38)), (1.6, (1, .80, .57)), (3.2, (1, .80, .58)), (4.5, (1, .50, .22)), (5.4, (1, .34, .16)), (8, (1, .34, .16)))
sun.color = live(np.where(T[:, None] < 5.6, DAY, (.45, .62, 1.0)))
sun.illuminance = live(keyed((0, 6.8), (1.4, 6.0), (3.2, 5.3), (4.5, 5.6), (5.25, .8), (5.55, 0), (5.7, 0), (6.8, 1.7), (8, 1.7)))

sky = Light(kind="sky", key="sky", casts_shadows=True)
sky.color = live(keyed((0, (.38, .55, 1.0)), (3.4, (.42, .58, 1.0)), (5.4, (.12, .20, .50)), (8, (.10, .19, .50))))
sky.horizon = live(keyed((0, (.62, .60, .66)), (3.4, (.62, .62, .68)), (5.4, (.26, .22, .34)), (8, (.07, .13, .32))))
sky.ground = live(keyed((0, (.3, .2, .12)), (3.4, (.3, .22, .15)), (5.4, (.08, .05, .05)), (8, (.03, .03, .05))))
sky.illuminance = live(keyed((0, .95), (3.4, 1.0), (5.2, .42), (6.4, .30), (8, .28)))

AIR = dict(sunset=SUNSET, low=live(keyed((0, (.5, .42, .36)), (4.4, (.5, .36, .28)), (5.6, (.07, .05, .085)), (7, (.020, .024, .055)), (8, (.016, .021, .052)))),
           glow=live(keyed((0, (.5, .3, .15)), (4.4, (1.0, .45, .16)), (5.6, (.9, .30, .10)), (8, (.62, .19, .055)))),
           high=live(keyed((0, (.2, .3, .5)), (4.4, (.13, .17, .33)), (5.6, (.012, .022, .07)), (8, (.003, .008, .032)))))

# ---------------------------------------------------------------- the camera
# How far it is from the sign (its logarithm), from which side and how high, how far under the middle of the picture the sign
# is seen, and the angle of the lens.
VIEW = keyed((0, (math.log(4.95), -86, 67.5, 0.2, 30)), (4.2, (math.log(4.72), -94, 68, 0.2, 30)), (7.75, (math.log(12.0), -81, 31.5, 13.4, 48)), (8, (math.log(12.1), -80.7, 31.2, 13.5, 48)))
near, side, over, under, lens = np.exp(VIEW[:, 0]), *np.radians(VIEW[:, 1:5]).T
eye = near[:, None] * np.column_stack([np.cos(over) * np.cos(side), np.cos(over) * np.sin(side), np.sin(over)])
az, el, fov = side, over - under, lens
look = eye - near[:, None] * np.column_stack([np.cos(el) * np.cos(az), np.cos(el) * np.sin(az), np.sin(el)])
EYE = live(eye)

scene = P.Scene(fps=FPS, background="#05070d", look="vivid")
view = scene.camera
view.set(look_at=live(look), distance=live(near), azimuth=live(az), elevation=live(el), fov=live(fov))
view.node.far = 2000.0

# ---------------------------------------------------------------- stone
smooth = P.ShaderSampler()
HAZE = live(keyed((0, .0), (4.2, .0), (6.0, .0055), (8, .0055)))
age = keyed((1.4, 0), (4.0, 1))
slab_stone = P.ShaderMaterial(LOOK, "Slab", field=sign, first=first, second=second, values={"smooth": smooth}, eye=EYE, sun=live(towards),
                              ghosts=live(np.column_stack([keyed((1.5, 0), (2.4, .9), (4.2, .42), (8, .42)), keyed((2.7, 0), (3.4, .7), (4.2, .34), (8, .34))])),
                              age=live(age), gold=live(gold), swell=live(keyed((0, 1), (6.9, 1), (7.8, 1.45), (8, 1.45))), shade=live(keyed((0, .60), (3.4, .60), (4.6, .8), (5.4, 1), (8, 1))), haze=HAZE, wind=live(9.0 * T), dust=live(keyed((0, .75), (.85, .75), (1.35, 0), (8, 0))), tips=live(np.hstack([TIPS[0], TIPS[1]])),
                              gust=live(keyed((0, .0), (.9, .0), (1.75, .62), (2.4, .12), (3.0, .50), (3.7, .0), (8, 0))), **AIR)
made = P.cached(city.city)
p, f, n, uv = city.slab()
slab = P.Mesh(p, f, normals=n, material=slab_stone)

atlas = P.ShaderTexture(LOOK, "Distances", size=(1280, 1280), values={"bytes": P.cached(signs.atlas)(160)}, span=signs.SPAN)
block_stone = P.ShaderMaterial(LOOK, "Block", values={"signs": atlas, "smooth": smooth}, eye=EYE, wave=live(keyed((4.6, -3), (5.1, 2.4), (5.6, 6), (6.2, 13), (6.8, 28), (7.3, 80), (7.85, 285), (8, 300))),
                               gold=1.0, haze=HAZE, **AIR)
p, f, n, uv = made()
blocks = P.Mesh(p, f, normals=n, uvs=uv, material=block_stone)

FAR = 900.0
heaven = P.Mesh([(-1600, FAR, -60), (1600, FAR, -60), (1600, FAR, 900), (-1600, FAR, 900)], [(0, 1, 2), (0, 2, 3)], double_sided=True, casts_shadows=False,
                material=P.ShaderMaterial(LOOK, "Sky", eye=EYE, stars=live(keyed((5.2, 0), (7.0, 1.6), (8, 1.8))), **AIR))

# ---------------------------------------------------------------- chips that fly from the cut, lie there, and are blown away
rng = np.random.default_rng(11)
COUNT = 1700
born = np.r_[rng.uniform(-.9, 0, COUNT // 4), rng.uniform(0, .96, COUNT - COUNT // 4)]
which = rng.integers(0, 2, COUNT)
size = np.clip(.0035 * rng.uniform(0, 1, COUNT) ** -.55, .0035, .030)
share = np.interp(born, T, drawn)
share[born < 0] = np.interp(born[born < 0], [-.9, 0], [.12, .42])
start = np.array([[np.interp(s * (ox.SIDE - 1), np.arange(ox.SIDE), pts[80, ox.SIDE * w:ox.SIDE * w + ox.SIDE, c]) for c in (0, 1)] for s, w in zip(share, which)]) * SIZE
start += rng.normal(0, .03, (COUNT, 2))
way, speed = rng.uniform(0, 2 * np.pi, COUNT), rng.gamma(2.2, .42, COUNT) * (1.15 - 9 * size)
GRAVITY = 15.0
rise = rng.uniform(.5, 2.7, COUNT) * (1.1 - 9 * size)
gone = 1.22 + .5 * rng.uniform(0, 1, COUNT) + 14 * size + .05 * (start[:, 0] + 2)      # when the wind takes it


def fly(r):
    age_, blown = X.maximum(now - r.born, 0), X.maximum(now - r.gone, 0)
    t = X.minimum(age_, r.air)
    slide = .07 * (1 - X.exp(-9 * X.maximum(age_ - r.air, 0)))
    away = .5 * r.pull * blown * blown
    return (r.x + r.vx * (t + slide) + away, r.y + r.vy * (t + slide) + .17 * away,
            r.rise * t - .5 * GRAVITY * t * t + .45 * r.size + r.hop * abs(X.sin(blown * 14)) * X.minimum(blown * 5, 1))


chips = P.Rows(x=start[:, 0], y=start[:, 1], born=born, vx=speed * np.cos(way), vy=speed * np.sin(way), rise=rise, air=2 * rise / GRAVITY, size=size, gone=gone,
               spin=rng.uniform(-22, 22, COUNT), pull=rng.uniform(34, 70, COUNT), hop=rng.uniform(.0, .035, COUNT), tint=rng.uniform(0, 1, COUNT),
               shown=lambda r: X.where(now > r.born, X.where(now < r.gone + .8, 1, 0), 0),
               place=fly, turn=lambda r: P.quaternion(r.spin * X.clip(now - r.born, 0, r.air) + 9 * X.maximum(now - r.gone, 0) * r.spin * .2, (.5, .6, .62)))

rough = rng.uniform(.55, 1.0, (12, 1))
corners = np.array([(0, 1, 1.6), (0, -1, 1.6), (0, 1, -1.6), (0, -1, -1.6), (1.6, 0, 1), (-1.6, 0, 1), (1.6, 0, -1), (-1.6, 0, -1), (1, 1.6, 0), (-1, 1.6, 0), (1, -1.6, 0), (-1, -1.6, 0)]) / 1.9 * rough * (1, .8, .6)
hull = []
for a, b, c in combinations(range(12), 3):                      # the sides of what the corners span
    m = np.cross(corners[b] - corners[a], corners[c] - corners[a])
    d = (corners - corners[a]) @ m
    if (d < 1e-9).all():
        hull.append((a, b, c))
    elif (d > -1e-9).all():
        hull.append((a, c, b))
field = P.Copies(lambda r: P.Mesh(corners, hull, color=P.interpolate_color("#a87c52", "#d8b58a", r.tint), roughness=.95), chips)

# ---------------------------------------------------------------- sparks over the city
COUNT = 1500
sx, sy = rng.uniform(-16, 16, COUNT), rng.uniform(-9, 34, COUNT)
lit = np.interp(np.hypot(sx, sy), [2, 13, 50], [5.1, 6.0, 7.0])
sparks = P.Rows(x=sx, y=sy, lit=lit + rng.uniform(0, 1.6, COUNT), up=rng.uniform(.35, 1.3, COUNT), a=rng.uniform(0, 6.28, COUNT), b=rng.uniform(1.2, 3.2, COUNT),
                size=rng.uniform(.007, .020, COUNT), shown=lambda r: X.where(now > r.lit, 1, 0),
                place=lambda r: (r.x + .16 * X.sin(r.b * now + r.a) + .10 * (now - r.lit), r.y + .16 * X.cos(.8 * r.b * now + r.a), -.45 + r.up * (now - r.lit)))


def spark(r):
    m = P.Mesh(corners, hull, color="#000000", roughness=1.0, casts_shadows=False)
    age_ = X.maximum(now - r.lit, 0)
    bright = 9.0 * X.minimum(age_ * 4, 1) * X.exp(-.9 * age_) * (.65 + .35 * X.sin(9 * now + 5 * r.a))
    m.node.emission = (bright, .40 * bright, .075 * bright)
    return m


ember = P.Copies(spark, sparks)

scene.add(P.Mobject(sun), P.Mobject(sky), slab, blocks, heaven, field, ember)
glow = P.ShaderEffect(LOOK, "Glow", radius=1.2, amount=live(keyed((3.8, 0.0), (4.8, .60), (8, .60))), over=.45, values={"smooth": smooth})
film = P.ShaderEffect(LOOK, "Film", dark=.60, grain=.022, rich=live(keyed((0, .90), (3.4, .92), (5.2, 1.0), (8, 1.0))), deep=live(keyed((0, .30), (3.4, .36), (5.2, .22), (8, .22))), values={"frame": X.floor(now * FPS + .01)})
lens = P.ShaderEffect(LOOK, "Lens", reach=.12, amount=live(keyed((0, .085), (2.3, .080), (3.3, .035), (4.6, .03), (5.4, 0), (8, 0))))
scene.camera.add_effects(lens, glow, film)
scene.wait(LENGTH)

if __name__ == "__main__":
    P.run(scene)
