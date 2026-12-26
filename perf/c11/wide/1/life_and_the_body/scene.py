"""The giant: ordinary viruses drift over what looks like a hairy plain. The camera draws back, and the plain is one side of
a virus the size of a bacterium. Then its star-shaped gate lights up, and opens."""
import math

import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

import build as B

LENGTH = 8.0
HAIRS = 26000
t = X.time()


def ease(a, b, x=t):
    """0 before a, 1 after b, without a jolt at either end."""
    s = min(max((x - a) / (b - a), 0.0), 1.0) if isinstance(x, float) else X.minimum(X.maximum((x - a) / (b - a), 0.0), 1.0)
    return s * s * s * (s * (s * 6.0 - 15.0) + 10.0)


# ---------------------------------------------------------------- the giant, and when its gate opens
def direction(azimuth, elevation):
    a, e = math.radians(azimuth), math.radians(elevation)
    return np.array([math.cos(e) * math.cos(a), math.cos(e) * math.sin(a), math.sin(e)])


AXIS = direction(-64, 6)
SPIN = 0.32
C, FACES = B.icosahedron(AXIS, SPIN)

seam = ease(4.1, 5.15)                                   # the star lights along its arms
OPEN = 99 * P.DEGREES
opened = [ease(4.95 + .05 * k, 6.75 + .05 * k) + .035 * X.sin(7 * (t - 6.1)) * X.exp(-2.2 * X.maximum(t - 6.1, 0.0)) * ease(6.1, 6.4)
          for k in (0, 2, 1, 3, 2)]
lum = (.42 * ease(4.55, 5.45) + .58 * ease(5.2, 6.8)) * (1 + .03 * X.sin(9 * t) + .02 * X.sin(23 * t))

burst = ease(5.0, 5.5) * (1 - ease(5.6, 7.2))            # the first light through the crack dazzles

# ---------------------------------------------------------------- the camera: from one small thing out to the whole
HERO = np.array([-.10, -1.3, 6.42])
NEAR, FAR = 2.9, 20.5
FOV = 38 * P.DEGREES
START = HERO + [.18, 0, -.33]
END = np.array([.35, 0., .25])                           # what it looks at once it is out
TOWARD = AXIS * 3.6 + [0, 0, .1]                         # and in the end


def camera(at):
    """(what it looks at, how far off, the angle round and the angle up) at a time: numbers, or as they change."""
    m = math if isinstance(at, float) else X
    back = ease(1.05, 4.9, at)
    closer = ease(4.75, 9.0, at)
    wide = NEAR * m.exp(back * math.log(FAR / NEAR))
    distance = wide * (1 - .36 * closer) * (1 + .035 * (1 - ease(0, 2.2, at)))
    # The small thing goes evenly to its place high in the picture while the view widens.
    share = back * wide / FAR
    look = [float(a) + (float(b) - float(a)) * share + (float(g) - float(b)) * closer for a, b, g in zip(START, END, TOWARD)]
    return look, distance, (-93 + 9 * back - 3.2 * ease(4.4, 9.5, at)) * P.DEGREES, (5 - 2.0 * back) * P.DEGREES, back


def basis(azimuth, elevation, m=X):
    ca, sa, ce, se = m.cos(azimuth), m.sin(azimuth), m.cos(elevation), m.sin(elevation)
    return (-sa, ca, 0.0), (-se * ca, -se * sa, ce), (-ce * ca, -ce * sa, -se)       # right, up, ahead


def seen_from(at):
    """The camera's place and its three directions at a second, in numbers."""
    look, distance, a, e, _ = camera(float(at))
    r, u, w = (np.array(v) for v in basis(a, e, math))
    return np.array(look) - distance * w, r, u, w


look, distance, azimuth, elevation, back = camera(t)
right, up, ahead = basis(azimuth, elevation)
eye = tuple(look[k] - distance * ahead[k] for k in range(3))


def on_screen(p):
    """Where a point of the scene is in the frame, in its units."""
    d = [float(p[k]) - eye[k] for k in range(3)]
    x, y, z = (sum(d[k] * v[k] for k in range(3)) for v in (right, up, ahead))
    k = 4 / math.tan(FOV / 2) / X.maximum(z, .1)
    return x * k, y * k


scene = P.Scene(fps=60, background="#020812")
scene.camera.set(look_at=tuple(look), distance=distance, azimuth=azimuth, elevation=elevation, fov=FOV)

# ---------------------------------------------------------------- what things are made of
light = dict(eye=eye, gate=tuple(AXIS * 4.0), fog=.013 + .035 * (1 - back))
common = dict(values=dict(lum=lum, time=t), **light)
fibre = P.ShaderMaterial("look.slang", "Fibre", root="#0a0420", mid="#3f1585", tip="#ab3fbd", axis=tuple(AXIS),
                         values=dict(lum=lum, time=t, wave=.45 + 1.9 * X.maximum(t - 4.75, 0.0), woken=ease(4.6, 4.9) * (1 - ease(5.6, 6.6))), **light)
shell = P.ShaderMaterial("look.slang", "Shell", plate="#5a3cc0", cup="#160a48", star="#cba4ff", inner="#d9609f", seam=seam, ajar=ease(5.1, 6.4), **common)
heart = P.ShaderMaterial("look.slang", "Core", heat=ease(4.6, 5.35) * (.86 + .05 * X.sin(9 * t) + .04 * X.sin(23 * t)), **common)
KINDS = {"phage": ("#ffc247", "#ff7a3c", "#ff4d6d"), "adeno": ("#ff6f61", "#ffd166", "#fff1a8"), "corona": ("#22c7a0", "#b6f277", "#fff07a"),
         "adeno2": ("#4cc3ff", "#e6fbff", "#ff9ecb")}
skins = {k: P.ShaderMaterial("look.slang", "Small", a=a, b=b, c=c, shade=1., **{**common, "fog": .020 + .02 * (1 - back)}) for k, (a, b, c) in KINDS.items()}


@P.cached
def shapes(gate, spin, hairs, patches, eyes):
    rng = np.random.default_rng(11)
    C, faces = B.icosahedron(gate, spin)
    out = {"body": B.body(C, faces, rng), "lip": B.lip(C, faces), "core": B.core(rng, 2.45), "adeno": B.adeno(rng), "corona": B.corona(rng), "phage": B.phage(rng),
           "adeno.": B.adeno(rng, 0), "corona.": B.corona(rng, 0), "phage.": B.phage(rng, 0)}       # with a dot, plainer: for the far ones
    return out, [B.petal(C, faces, k, rng) for k in range(5)], B.hair_patches(C, faces, hairs, rng, patches, eyes)


made, petals, hair = shapes(tuple(AXIS), SPIN, HAIRS, 90, tuple(tuple(float(round(v, 3)) for v in seen_from(.25 * k)[0]) for k in range(33)))


def mesh(shape, material, **kw):
    V, n, U, F = shape
    return P.Mesh(V, F, normals=n, uvs=U, material=material, **kw)


giant = [mesh(made["body"], shell), mesh(made["lip"], shell, double_sided=True), mesh(made["core"], heart, casts_shadows=False).shift(tuple(AXIS * 1.25))]
giant[2].rotate(.12 * t, axis=(.3, .5, 1.), about_point=tuple(AXIS * 1.25))
for (shape, foot, line), o in zip(petals, opened):
    giant.append(mesh(shape, shell, double_sided=True).rotate(OPEN * o, axis=tuple(line), about_point=tuple(foot)))
for shape, root in hair:                                  # a slow swell runs through the fibres
    d = B.unit(root)
    a, b = (v[0] for v in B.frame_of(d))
    phase = float(root @ [.9, .5, .7])
    giant.append(mesh(shape, fibre).rotate(.045 * X.sin(1.5 * t - phase) + .02 * X.sin(2.9 * t + 1.7 * phase), axis=tuple(a), about_point=tuple(root))
                 .rotate(.03 * X.sin(1.1 * t + phase * 1.3), axis=tuple(b), about_point=tuple(root)))
scene.add(*giant)

# ---------------------------------------------------------------- the small ones
rng = np.random.default_rng(5)
SWARM = [  # kind, place, size, first turn (about x, y, z in degrees)
    ("adeno", HERO + [1.22, .85, .02], .86, (20, 10, 40)),
    ("corona", HERO + [-1.95, 2.3, .62], .98, (0, 0, 0)),
    ("adeno2", HERO + [.72, 4.4, 1.55], .84, (50, 0, 10)),
    ("phage", HERO + [3.3, 3.9, .95], .95, (-20, 32, 0)),
    ("corona", HERO + [-3.9, 6.0, .30], .95, (0, 40, 0)),
]
# The first of them goes down to the gate, and hangs before it when it opens.
eye_, right_, up_, ahead_ = seen_from(7.6)
A0, A1, A2 = HERO, HERO + [2.4, -4.6, -.4], AXIS * 3.9 + .36 * (eye_ - AXIS * 3.9)
dark = skins["phage"].copy()                              # against the light it is a dark shape
dark.set(shade=1 - .72 * ease(5.3, 6.9), fog=.013 + .027 * (1 - back))
hero = mesh(made["phage"], dark).scale(.98, about_point=(0, 0, 0)).rotate(-20 * P.DEGREES * (1 - ease(2.5, 6.0)), axis=P.UP, about_point=(0, 0, 0))
hero.rotate(.25 * t + 1.2 * ease(2.5, 7.0), axis=P.OUT, about_point=(0, 0, 0)).rotate(.10 * X.sin(1.1 * t) + .22 * ease(5.2, 7.4), axis=P.RIGHT, about_point=(0, 0, 0))
way = ease(2.5, 7.2)
hero.shift(tuple(float(A0[k]) * (1 - way) * (1 - way) + 2 * float(A1[k]) * way * (1 - way) + float(A2[k]) * way * way + .04 * X.sin(1.3 * t + 2 * k) for k in range(3)))
scene.add(hero)

# Some that the camera backs past, close by.
for at, (x, y, z), kind in ((2.35, (-1.15, .10, .75), "adeno2"), (2.75, (1.75, .75, 1.0), "corona"), (3.05, (-2.0, -1.0, 1.2), "phage"),
                            (3.4, (2.9, -1.5, 1.8), "adeno"), (3.75, (-3.4, 1.7, 2.2), "corona")):
    e, r, u, w = seen_from(at)
    SWARM.append((kind, e + x * r + y * u + z * w, .9, tuple(rng.uniform(-180, 180, 3))))
kinds = list(KINDS)
CLOUDS = [((-7.0, -5.0, -3.4), 5, 1.3), ((9.6, .5, 2.6), 4, 2.0), ((-9.0, 6.0, 4.5), 7, 2.0), ((11.0, 9.0, -1.5), 9, 2.2), ((5.2, -7.0, -4.8), 3, 1.0),
          ((-3.5, 12.0, 9.0), 6, 1.9), ((-13.0, 7.0, -4.5), 5, 2.0), ((15.0, 14.0, 7.0), 5, 2.0)]
for middle, count, spread in CLOUDS:
    left = count
    while left:
        p = np.array(middle) + rng.normal(0, spread, 3) * [1, 2.2, 1]
        if np.linalg.norm(p) < 7.0 or B.unit(p) @ AXIS > .86 or any(np.linalg.norm(p - q[1]) < 1.4 for q in SWARM):
            continue
        SWARM.append((kinds[len(SWARM) % 4], p, rng.uniform(.60, 1.0), tuple(rng.uniform(-180, 180, 3))))
        left -= 1

for i, (kind, p, size, turn) in enumerate(SWARM):
    m = mesh(made[kind.rstrip("2") + ("" if i < 10 else ".")], skins[kind]).scale(size, about_point=(0, 0, 0))
    for angle, axis in zip(turn, (P.RIGHT, P.UP, P.OUT)):
        m.rotate(float(angle) * P.DEGREES, axis=axis, about_point=(0, 0, 0))
    spin, phase = rng.uniform(.10, .26) * rng.choice((-1, 1)), rng.uniform(0, 6.28)
    m.rotate(spin * t + .10 * X.sin(1.1 * t + phase), axis=tuple(B.unit(rng.normal(size=3) + [0, 0, 1.2])), about_point=(0, 0, 0))
    way = B.unit(p - AXIS * 4.5)
    push = 1.5 / (1 + .06 * float(((p - AXIS * 4.5) ** 2).sum())) * ease(5.5, 8.6)   # the light brings a current with it
    drift = rng.normal(0, .05, 3)
    m.shift(tuple(float(p[k]) + float(drift[k]) * (t - 1.0) + .05 * X.sin(.9 * t + phase + 2.1 * k) + float(way[k]) * push for k in range(3)))
    scene.add(m)

# ---------------------------------------------------------------- what comes out: its genes, and sparks
G1, G2 = (v[0] for v in B.frame_of(AXIS))
STRANDS, REACH, PITCH = 6, 7.0, .80
to_us = seen_from(7.6)[0] - AXIS * 4
CLEAR = math.atan2(to_us @ G2, to_us @ G1) + .80             # none of them comes straight at the camera


def strand(k, s):
    """The middle of strand k, s along it, and two directions across it."""
    turn = CLEAR + .80 * k + .11 * s + .16 * X.sin(1.3 * s - 1.5 * t + 2.1 * k)
    wide = .55 + .46 * s + .14 * X.sin(1.7 * s + 1.3 * k - 1.2 * t) * X.minimum(s * .4, 1.0)
    high = 2.6 + s * (.92 - .050 * s) + .20 * X.sin(1.1 * s + 2.6 * k)
    c, n = X.cos(turn), X.sin(turn)
    out = [float(G1[i]) * c + float(G2[i]) * n for i in range(3)]
    side = [float(G2[i]) * c - float(G1[i]) * n for i in range(3)]
    middle = [out[i] * wide + float(AXIS[i]) * high for i in range(3)]
    return middle, side, [.87 * out[i] - .5 * float(AXIS[i]) for i in range(3)]


def grown(k):
    return REACH * (1 - X.exp(-1.15 * X.maximum(t - 5.55 - .13 * X.mod(k * 2.0, 5.0), 0.0)))


def rail(r):
    s = X.maximum(grown(r.k) - r.behind, 0.0)
    m, a, b = strand(r.k, s)
    q = 2 * math.pi * s / PITCH + r.half * math.pi
    return tuple(m[i] + .125 * (X.cos(q) * a[i] + X.sin(q) * b[i]) for i in range(3))


def rung(r):
    s = X.maximum(grown(r.k) - r.behind, 0.0)
    _, a, b = strand(r.k, s)
    q = 2 * math.pi * s / PITCH
    d = [X.cos(q) * a[i] + X.sin(q) * b[i] for i in range(3)]
    return P.quaternion(X.acos(X.minimum(X.maximum(d[2], -1.0), 1.0)), (-d[1], d[0] + 1e-6, 0.0 * d[2]))


def lit(shape, colour, strength):
    shape.node.emission = tuple(c * strength for c in colour)
    return shape


n = int(REACH / .017)
beads = P.Rows(place=rail, size=lambda r: .023 * X.minimum(1.0, X.maximum((grown(r.k) - r.behind) * 30, .001)), k=np.repeat(np.arange(STRANDS), 2 * n),
               half=np.tile(np.repeat([0, 1], n), STRANDS), behind=np.tile(np.linspace(0, REACH, n), 2 * STRANDS))
n = int(REACH / .105)
rungs = P.Rows(place=lambda r: tuple(strand(r.k, X.maximum(grown(r.k) - r.behind, 0.0))[0]), turn=rung, k=np.repeat(np.arange(STRANDS), n),
               size=lambda r: X.minimum(1.0, X.maximum((grown(r.k) - r.behind) * 30, .001)), behind=np.tile(np.linspace(.05, REACH, n), STRANDS))
scene.add(P.Copies(lambda r: lit(P.Sphere(resolution=10, color="#ffc27a", casts_shadows=False), (1.0, .40, .09), 1.15 * lum), beads),
          P.Copies(lambda r: lit(P.Cylinder(radius=.013, height=.24, resolution=6, color="#ff9e6a", casts_shadows=False), (1.0, .16, .07), .95 * lum), rungs))

n = 1500
aim = rng.normal(0, .42, (n, 2))
born = 5.15 + 2.9 * rng.uniform(0, 1, n) ** .8


def spark(r):
    age = X.maximum(t - r.born, 0.0)
    far = r.fast * (1 - X.exp(-.9 * age)) / .9
    curl = .25 * far
    x, y = r.x * far + .10 * curl * X.sin(3 * age + r.number), r.y * far + .10 * curl * X.cos(2.6 * age + 1.7 * r.number)
    return tuple(float(AXIS[i]) * (3.3 + far) + float(G1[i]) * (x + r.x * 1.8) + float(G2[i]) * (y + r.y * 1.8) for i in range(3))


sparks = P.Rows(place=spark, x=aim[:, 0], y=aim[:, 1], born=born, fast=rng.uniform(1.6, 6.5, n), big=rng.uniform(.006, .017, n) * rng.choice((1, 1, 1, 1.8), n),
                size=lambda r: r.big * X.minimum(X.maximum((t - r.born) * 6, .001), 1.0))
scene.add(P.Copies(lambda r: lit(P.Sphere(resolution=12, color="#ffcf90", casts_shadows=False), (1.0, .52, .17), 2.6), sparks))

# ---------------------------------------------------------------- the water, with what floats in it
n = 2600
place = np.c_[rng.uniform(-13, 13, n), rng.uniform(-22, 9, n), rng.uniform(-8, 10.5, n)]
place = np.concatenate([place, HERO + rng.uniform(-1, 1, (500, 3)) * [3.4, 4.5, 1.6]])
place = place[np.linalg.norm(place, axis=1) > 5.8]
n = len(place)
drift, late = rng.normal(0, .06, (n, 3)), rng.uniform(0, 6.28, n)
specks = P.Rows(at=place, by=drift, late=late, size=np.where(np.arange(n) < n - 480, rng.uniform(.003, .009, n), rng.uniform(.0015, .0050, n)),
                place=lambda r: tuple(r.at[k] + r.by[k] * t + .03 * X.sin(t + r.late + k) for k in range(3)))
scene.add(P.Copies(lambda r: lit(P.Sphere(resolution=12, color="#9fdcf0", casts_shadows=False), (.05, .24, .30), .8 - .4 * lum), specks))
W = B.ball(48, 32)
scene.add(P.Mesh(W[0] * 120, W[3][:, ::-1], normals=-W[1], material=P.ShaderMaterial("look.slang", "Water", **common), casts_shadows=False))

# ---------------------------------------------------------------- lamps
sun = Light(kind="directional", casts_shadows=True, angular_size=.03)
sun.translation = tuple(20 * B.unit(np.array([-.50, .78, .42])))
sun.aim((0., 0., 0.))
sun.color, sun.illuminance = (.45, .92, 1.0), 9.0 * (1 - .45 * lum)
sky = Light(kind="sky", casts_shadows=False)
sky.color, sky.horizon, sky.ground, sky.illuminance = (.16, .42, .75), (.10, .22, .50), (.30, .07, .34), .75 * (1 - .4 * lum)
side = Light(kind="directional", casts_shadows=False)      # a soft warm answer from below on the right
side.translation = (14., -14., -5.)
side.aim((0., 0., 0.))
side.color, side.illuminance = (1.0, .36, .66), .8 * (1 - .4 * lum)
key = Light(kind="directional", casts_shadows=False)       # a little warmth on the small ones, until the gate has its own
key.translation = (9., -16., 9.)
key.aim((0., 0., 0.))
key.color, key.illuminance = (1.0, .84, .66), 1.5 * (1 - .75 * ease(3.4, 5.4))
glow = Light(kind="rectangle", size=(3.0, 3.0), casts_shadows=True)
glow.translation = tuple(AXIS * 3.55)
glow.aim(tuple(AXIS * 12))
glow.color, glow.power = (1.0, .55, .18), 1500 * lum
scene.add(*(P.Mobject(n) for n in (sun, sky, side, key, glow)))

# ---------------------------------------------------------------- the picture
smooth = P.ShaderSampler()
scene.camera.add_effects(
    P.ShaderEffect("look.slang", "Motes", eye=eye, right=right, ahead=ahead, zoom=4 / math.tan(FOV / 2), span=.55 + .10 * distance, amount=.8,
                   gate=on_screen(AXIS * 4.3), values=dict(up=up, time=t, lum=lum)),
    P.ShaderEffect("look.slang", "Shafts", amount=1.6 * lum + 1.5 * burst, values={"from": on_screen(AXIS * 4.3), "length": .24, "smooth": smooth}),
    P.ShaderEffect("look.slang", "Glow", amount=.36 + .45 * burst, above=.55, radius=1.3, values={"smooth": smooth}),
    P.ShaderEffect("look.slang", "Finish", values={"time": t}))
scene.wait(LENGTH)

if __name__ == "__main__":
    P.run(scene)
