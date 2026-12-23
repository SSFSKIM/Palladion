"""The forces between molecules, and what they decide. Silent, one shot.

Three liquids whose molecules weigh the same stand side by side. The camera goes into each and shows the
one force that matters there, always by the same means, where the electrons are; then all three are warmed
together and let go in the order of their grip.

The liquids are simulated here (rigid molecules of three heavy atoms, Lennard-Jones forces, a thermostat),
in angstroms and seconds; the scene is in units of 10 angstroms. What is written on the thermometer and
under the tanks is measured data (CRC Handbook): normal boiling points and enthalpies of vaporization.
"""

import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Camera, Group, Light, Surface

TAU = 2 * math.pi
A = 0.1  # units an angstrom

# ================================================================ the data
SUBSTANCES = {  # molar mass (g/mol), boiling point (deg C), enthalpy of vaporization (kJ/mol), force, colour of its carbon
    "propane": dict(mass=44, boil=-42, grip=19, force="dispersion", color="#4f7dff", ink="#8fb0ff"),
    "acetaldehyde": dict(mass=44, boil=20, grip=26, force="+ dipole–dipole", color="#f0a02c", ink="#ffc061"),
    "ethanol": dict(mass=46, boil=78, grip=39, force="+ hydrogen bonds", color="#1fb884", ink="#5fe0b4"),
}
KINDS = list(SUBSTANCES)
START = -60
INK, SOFT, ELECTRON, BARE = "#f3f1ea", "#9fb0d0", "#86e6ff", "#ffb27a"
NIGHT = "#0a1022"
VDW = {"C": 1.70, "H": 1.12, "O": 1.52}    # radii in angstroms
CORE = {"C": 0.42, "H": 0.27, "O": 0.42}   # the same atoms as balls on sticks


def paint(kind, element):
    return {"C": SUBSTANCES[kind]["color"], "H": "#fbf6ea", "O": "#ff4a45"}[element]


# ================================================================ small geometry
def unit(v):
    return np.asarray(v, float) / np.linalg.norm(v)


def linear(c):
    c = np.array([int(c[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return np.where(c > .04045, ((c + .055) / 1.055) ** 2.4, c / 12.92)


def about_y(angle):
    c, s = math.cos(angle), math.sin(angle)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def turning(a, b):
    """The turn about y that takes the direction a, in the x-z plane, to b."""
    return about_y(math.atan2(a[2], a[0]) - math.atan2(b[2], b[0]))


def sheet(rows, columns):
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(columns), indexing="ij")
    p, q = i * columns + j, i * columns + (j + 1) % columns
    return np.stack([p, q, q + columns, p, q + columns, p + columns], -1).reshape(-1, 3)


def directions(n):
    a, b = np.arange(n) * TAU / n, np.linspace(-math.pi / 2, math.pi / 2, n // 2 + 1)
    B, A_ = np.meshgrid(b, a, indexing="ij")
    return np.stack([np.cos(B) * np.cos(A_), np.cos(B) * np.sin(A_), np.sin(B)], -1).reshape(-1, 3), sheet(n // 2 + 1, n)


def ball(radius, at=(0, 0, 0), n=18):
    v, t = directions(n)
    return v * radius + np.asarray(at, float), t, v


def tube(line, radius, sides=12):
    p = np.asarray(line, float)
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    u = np.cross(d[0], (0, 0, 1) if abs(d[0][2]) < .9 else (1, 0, 0))
    a, rings, normals = np.arange(sides) * TAU / sides, [], []
    for at, along in zip(p, d):
        u = unit(u - along * (u @ along))
        out = np.outer(np.cos(a), u) + np.outer(np.sin(a), np.cross(along, u))
        rings.append(at + radius * out)
        normals.append(out)
    return np.vstack(rings), sheet(len(p), sides), np.vstack(normals)


def join(shapes):
    p, t, n = zip(*shapes)
    first = np.cumsum([0] + [len(q) for q in p])
    return np.vstack(p), np.vstack([q + k for q, k in zip(t, first)]), np.vstack(n)


def surface(shape, color, key, *, roughness=.42, ink=False, opacity=None):
    p, t, n = shape
    s = Surface(positions=p, indices=t, normals=n, double_sided=True, key=key, domain="display" if ink else "inherit")
    s.base_color = tuple(linear(color)) if isinstance(color, str) else color
    if not ink:
        s.roughness = roughness
    if opacity is not None:
        s.opacity = opacity
    return s


# ================================================================ the molecules, in angstroms
def fourth(a, b, c, length, angle, dihedral):
    """An atom bound to c, given the bonds a-b-c."""
    angle, dihedral = math.radians(angle), math.radians(dihedral)
    bc = unit(c - b)
    n = unit(np.cross(b - a, bc))
    return c + length * (-math.cos(angle) * bc + math.sin(angle) * (math.cos(dihedral) * np.cross(n, bc) + math.sin(dihedral) * n))


def molecule(kind):
    """(element, place) of each atom, the three heavy ones first and their middle at 0; and the bonds."""
    first, length, angle = {"propane": (1.53, 1.53, 112), "acetaldehyde": (1.50, 1.21, 124), "ethanol": (1.53, 1.43, 108.5)}[kind]
    a, b = np.array([-first, 0, 0]), np.zeros(3)
    c = length * np.array([math.cos(math.radians(180 - angle)), 0, math.sin(math.radians(180 - angle))])
    atoms, bonds = [("C", a), ("C", b), ("C" if kind == "propane" else "O", c)], [(0, 1), (1, 2)]

    def hydrogen(at, on):
        bonds.append((on, len(atoms)))
        atoms.append(("H", at))

    for d in (0, 120, 240) if kind == "acetaldehyde" else (60, 180, 300):
        hydrogen(fourth(c, b, a, 1.09, 111, d), 0)
    away = -unit(unit(a) + unit(c))
    if kind == "acetaldehyde":
        hydrogen(1.11 * away, 1)
    else:
        for side in (1, -1):
            hydrogen(1.09 * (away * math.cos(math.radians(53.5)) + side * np.array([0, math.sin(math.radians(53.5)), 0])), 1)
    if kind == "propane":
        for d in (60, 180, 300):
            hydrogen(fourth(a, b, c, 1.09, 111, d), 2)
    if kind == "ethanol":
        hydrogen(fourth(a, b, c, .96, 108.5, 180), 2)
    middle = (a + b + c) / 3
    return [(e, p - middle) for e, p in atoms], bonds


MOLECULES = {kind: molecule(kind) for kind in KINDS}


def places(kind):
    return np.array([p for _, p in MOLECULES[kind][0]])


# ================================================================ the liquids: a small molecular dynamics
COUNT, HALF, DEEP = 56, 15.0, 4.2         # molecules in a tank; its half width and half depth
FILM, SUBSTEPS, REST = 30, 6, 5.0         # samples a second, steps between them, seconds to settle beforehand
CALM = .045                               # seconds over which the fastest rattle is evened out
SLOW, READ = .3, 1.3                      # the liquids' pace while two molecules are shown; seconds to read a sentence before its picture moves
COLD = 18.0 + 3 * SLOW * READ             # seconds of cold liquid, before the warming starts
WARMING = [(0, START)]                    # (seconds, deg C): to each boiling point, and a while there
for _s, _climb in zip(SUBSTANCES.values(), (1.5, 3.3, 3.3)):
    WARMING += [(WARMING[-1][0] + _climb, _s["boil"]), (WARMING[-1][0] + _climb + 1.7, _s["boil"])]
BOILS = [COLD + next(t for t, c in WARMING if c == s["boil"]) for s in SUBSTANCES.values()]
LENGTH = COLD + WARMING[-1][0] + 3.8


def temperature(s):
    return np.interp(np.asarray(s) - COLD, *zip(*WARMING))


def liquid(k, kind):
    """Three heavy atoms of each molecule at each sample: (samples, COUNT, 3, 3)."""
    rng = np.random.default_rng(40 + k)
    shape = places(kind)[:3]
    pairs = ((0, 1), (1, 2), (0, 2))
    rest = [np.linalg.norm(shape[i] - shape[j]) for i, j in pairs]
    x = np.zeros((COUNT, 3, 3))
    for n in range(COUNT):
        q = np.linalg.qr(rng.normal(size=(3, 3)))[0]
        x[n] = shape @ (q * np.sign(np.linalg.det(q))).T + ((n % 6 - 2.5) * 4.9, (n // 6 % 2 - .5) * 4.6, 3 + n // 12 * 4.6)
    v = np.zeros_like(x)
    oxygen = np.tile([False, False, kind != "propane"], COUNT)
    owner = np.arange(COUNT).repeat(3)
    first, second = np.triu_indices(3 * COUNT, 1)
    apart = owner[first] != owner[second]
    first, second = first[apart], second[apart]
    held, release = np.ones(COUNT), np.full(COUNT, np.inf)
    dt, film = 1 / (FILM * SUBSTEPS), []
    for step in range(int((REST + LENGTH) * FILM) * SUBSTEPS + 1):
        s = step * dt - REST
        heat = 150 * (273 + (temperature(s) if s > -2.5 else 0)) / 293        # kT for a mass of 1
        at, speed = x.reshape(-1, 3), v.reshape(-1, 3)
        if step % 10 == 0:
            d = at[first] - at[second]
            near = (d * d).sum(1) < 81
            a, b = first[near], second[near]
            size, depth = np.where(oxygen[a], 3.15, 3.9) / 2 + np.where(oxygen[b], 3.15, 3.9) / 2, np.full(len(a), 230.0)
            if kind == "ethanol":                                              # oxygens draw each other close
                size[oxygen[a] & oxygen[b]], depth[oxygen[a] & oxygen[b]] = 2.6, 900.0
            if kind == "acetaldehyde":                                         # an oxygen and the other end
                depth[oxygen[a] ^ oxygen[b]] = 330.0
        if s >= BOILS[k] - .25 and np.isinf(release[0]):                       # it boils: they let go one by one, the top sooner
            order = np.argsort(np.argsort(rng.normal(size=COUNT) * 7 - x[:, :, 2].mean(1)))
            release = s + .1 + (3.2, 3.2, 5.0)[k] * (order / COUNT) ** .85
        free = s > release
        held = np.where(free, np.maximum(held - 2.2 * dt, .04), 1)
        d = at[a] - at[b]
        r2 = np.maximum((d * d).sum(1), 4)
        i6 = (size * size / r2) ** 3
        pull = np.sqrt(held[owner[a]] * held[owner[b]])
        f = np.clip(24 * depth * (2 * i6 * i6 - pull * i6) / r2, -3000, 3000)[:, None] * d
        force = np.stack([np.bincount(a, f[:, c], len(at)) - np.bincount(b, f[:, c], len(at)) for c in range(3)], 1)
        up = free[owner]
        force[:, 2] += np.where(up, 130, -75) + np.where(at[:, 2] < 2.3, 900 * (2.3 - at[:, 2]), 0)
        for c, half in ((0, HALF - 1.7), (1, DEEP - 1.0)):
            past = np.abs(at[:, c]) - half
            force[:, c] -= np.where((past > 0) & ((c == 1) | (at[:, 2] < 30)), 900 * past * np.sign(at[:, c]), 0)
        drag = np.where(up, 5.5, 2.5)[:, None]
        speed = (speed + dt * force) * (1 - drag * dt) + np.sqrt(2 * drag * heat * dt) * rng.normal(size=speed.shape)
        old = x
        x = x + dt * speed.reshape(x.shape)
        for _ in range(5):                                                     # the molecules are rigid
            for (i, j), length in zip(pairs, rest):
                e = x[:, i] - x[:, j]
                far = np.sqrt((e * e).sum(-1, keepdims=True))
                push = e * (.5 * (length - far) / far)
                x[:, i] += push
                x[:, j] -= push
        v = (x - old) / dt
        if s > -dt / 2:
            film.append(x)
    reach_ = int(3 * CALM / dt)
    bell = np.exp(-.5 * (np.arange(-reach_, reach_ + 1) * dt / CALM) ** 2)
    film = np.array(film[:1] * reach_ + film + film[-1:] * reach_)
    even = np.zeros((len(film) - 2 * reach_, *film.shape[1:]))
    for i, w in enumerate(bell / bell.sum()):
        even += w * film[i:i + len(even)]
    return even[::SUBSTEPS]


def quaternions(m):
    """(..., 3, 3) turns as (..., x y z w), one continuous line along the first axis."""
    t = np.stack([1 + m[..., 0, 0] - m[..., 1, 1] - m[..., 2, 2], 1 - m[..., 0, 0] + m[..., 1, 1] - m[..., 2, 2],
                  1 - m[..., 0, 0] - m[..., 1, 1] + m[..., 2, 2], 1 + m[..., 0, 0] + m[..., 1, 1] + m[..., 2, 2]], -1)
    a, b, c = m[..., 2, 1], m[..., 0, 2], m[..., 1, 0]
    d, e, f = m[..., 1, 2], m[..., 2, 0], m[..., 0, 1]
    rows = np.stack([np.stack([t[..., 0], c + f, b + e, a - d], -1), np.stack([c + f, t[..., 1], a + d, b - e], -1),
                     np.stack([b + e, a + d, t[..., 2], c - f], -1), np.stack([a - d, b - e, c - f, t[..., 3]], -1)], -2)
    q = np.take_along_axis(rows, t.argmax(-1)[..., None, None], -2)[..., 0, :]
    q /= np.linalg.norm(q, axis=-1, keepdims=True)
    sign = np.sign((q[1:] * q[:-1]).sum(-1))
    return np.concatenate([q[:1], q[1:] * np.cumprod(np.where(sign == 0, 1, sign), 0)[..., None]])


def poses(kind, film):
    """Where each molecule is and how it is turned: (samples, COUNT, 3) and (samples, COUNT, 3, 3)."""
    def frame(x):
        e = x[..., 1, :] - x[..., 0, :]
        e = e / np.linalg.norm(e, axis=-1, keepdims=True)
        n = np.cross(e, x[..., 2, :] - x[..., 1, :])
        n = n / np.linalg.norm(n, axis=-1, keepdims=True)
        return np.stack([e, np.cross(n, e), n], -1)
    return film.mean(-2), frame(film) @ frame(places(kind)[:3]).T


# ================================================================ the stage
WIDE, NEAR = (7.4, 8.0), 1.95                # units from the top of the picture to its bottom: far, without and with room, and close
SPACING, FLOOR, RIM = 4.15, -2.05, 2.55      # between tanks; their floor, and how high their glass is
CENTRES = [(k - 1) * SPACING for k in range(3)]
BACK = 3.4                                   # how far back the liquids stand while two molecules are shown
LEFTWARD = -.95                              # what the wide view looks at once it has made room
STAGE = FLOOR + 1.0                          # how high the two molecules stand that the camera visits
FOV, TILT = math.radians(26), math.radians(7)

scene = P.Scene(fps=60, background=NIGHT)
sim = P.ValueTracker(0, key="sim")           # seconds of the liquids' own time
far = P.ValueTracker(1, key="far")           # 1: all three tanks are in the picture; 0: two molecules are
visit = P.ValueTracker(CENTRES[0], key="visit")   # where along the tanks the close view stands
room = P.ValueTracker(0, key="room")         # 1: the wide view makes room above for the vapour and at the left for the thermometer
swing = P.ValueTracker(0, key="swing")       # the camera's turn round what it looks at
deep = P.ValueTracker(0, key="deep")         # 1: the liquids stand back in the dark

wide = WIDE[0] + (WIDE[1] - WIDE[0]) * room.value
height = NEAR * X.exp(X.log(wide / NEAR) * far.value)
share = (height - NEAR) / (wide - NEAR)
LOOK = (visit.value + (LEFTWARD * room.value - visit.value) * share, 0.0, STAGE + (-.72 * (1 - room.value) - STAGE) * share)
distance = height / (2 * math.tan(FOV / 2))
cs, sn = X.cos(swing.value), X.sin(swing.value)
st, ct = math.sin(TILT), math.cos(TILT)

camera = Camera(key="camera")
camera.vertical_fov = FOV
camera.near, camera.far = .05, 200
camera.translation = (LOOK[0] + distance * sn * ct, LOOK[1] - distance * cs * ct, LOOK[2] + distance * st)
_q = (math.pi / 2 - TILT) / 2
_c, _s = X.cos(swing.value / 2), X.sin(swing.value / 2)
camera.rotation = (_c * math.sin(_q), _s * math.sin(_q), _s * math.cos(_q), _c * math.cos(_q))


def screen(p):
    """Where a point of the world stands in the picture."""
    x, y, z = (p[i] - LOOK[i] for i in range(3))
    across, back = cs * x + sn * y, cs * y - sn * x
    k = 4 / math.tan(FOV / 2) / (distance + back * ct - z * st)
    return across * k, (back * st + z * ct) * k


def lamp(key, towards, color, lux):
    b = unit(towards)
    r = unit(np.cross((0, 0, 1), b))
    u = np.cross(b, r)
    w = math.sqrt(1 + r[0] + u[1] + b[2]) / 2
    light = Light(kind="directional", key=key)
    light.rotation = ((u[2] - b[1]) / 4 / w, (b[0] - r[2]) / 4 / w, (r[1] - u[0]) / 4 / w, w)
    light.color, light.illuminance = color, lux
    return light


sky = Light(kind="environment", key="sky")
sky.color, sky.illuminance = (.55, .68, 1), .34
world = [camera, sky, lamp("key", (-.55, -.75, .85), (1, .95, .87), 5.6), lamp("rim", (.9, .55, .4), (.45, .66, 1), 3.4),
         lamp("rim2", (-.9, .7, .15), (.75, .5, 1), 1.5)]


def mix(a, b, u):
    return tuple(p + (q - p) * u for p, q in zip(a, b))


def wall(u, v):
    x, z = 34 * u, 24 * v
    return x - 1, 9 + .022 * (x * x + z * z), z + 1


clock = sim.value
degrees = X.sampled(X.SampledTable(0, LENGTH, temperature(np.linspace(0, LENGTH, int(LENGTH * 20) + 1))), clock)
warmth = (degrees - START) / (max(s["boil"] for s in SUBSTANCES.values()) - START)       # 0 cold to 1 hot
backdrop = Surface(wall, u_range=(-1, 1), v_range=(-1, 1), samples=(65, 65), double_sided=True, key="wall")
backdrop.base_color, backdrop.roughness, backdrop.metalness = mix(mix(linear("#0e183a"), linear("#401a2c"), warmth), linear("#171e33"), deep.value), 1.0, deep.value
world.append(backdrop)


def dusk(color, share):
    """A colour of the liquids, `share` of the way into the dark that they stand back in."""
    return mix(linear(color), linear("#0c142b"), .95 * share)


def dull(s, share):
    """The surface s without its shine, by the same share: a dark thing still mirrors a lamp, but rough metal hardly does."""
    s.roughness, s.metalness = s.roughness + (1 - s.roughness) * share, share
    return s


# ---------------------------------------------------------------- tanks
glass = []
for k, kind in enumerate(KINDS):
    w, r, corner = HALF * A + .09, RIM, .3
    turns = np.linspace(0, math.pi / 2, 10)
    path = [(-w, z) for z in np.linspace(r, corner, 20)[:-1]]
    path += [(-w + corner - corner * math.cos(a), corner - corner * math.sin(a)) for a in turns]
    path += [(x, 0) for x in np.linspace(-w + corner, w - corner, 30)[1:-1]]
    path += [(w - corner + corner * math.sin(a), corner - corner * math.cos(a)) for a in turns]
    path += [(w, z) for z in np.linspace(corner, r, 20)[1:]]
    depth_ = DEEP * A + .08
    rails = [tube([(x, y, z) for x, z in path], .02) for y in (-depth_, depth_)]
    rails += [tube([(x, y, r) for y in (-depth_, depth_)], .02) for x in (-w, w)]
    g = dull(surface(join(rails), dusk("#7f95c4", .93 * deep.value), f"glass.{kind}", roughness=.3), deep.value)
    g.translation = (CENTRES[k], BACK * deep.value, FLOOR)
    glass.append(g)

# ---------------------------------------------------------------- the crowd, and the two of each tank that are visited
crowd, heroes = [], {}

films = []
for k, kind in enumerate(KINDS):
    at, turn = poses(kind, liquid(k, kind))
    quat = quaternions(turn)
    films.append((at, turn, quat))
    early = at[int(6 * FILM)]
    order = np.argsort(np.linalg.norm((early - (0, -1.5, (STAGE - FLOOR) / A)) * (1, .8, 1.3), axis=1))
    heroes[k] = sorted(order[:2], key=lambda n: early[n, 0])
    atoms, bonds = MOLECULES[kind]
    meshes = {e: join([ball(VDW[e] * .86 * A, p * A) for q, p in atoms if q == e]) for e in dict.fromkeys(e for e, _ in atoms)}
    members = []
    for n in range(COUNT):
        if n in heroes[k]:
            continue
        table = X.SampledTable(0, (len(at) - 1) / FILM, np.concatenate([at[:, n] * A, quat[:, n]], 1))
        g = Group(*(dull(surface(m, dusk(paint(kind, e), deep.value), f"{kind}.{n}.{e}"), deep.value) for e, m in meshes.items()), key=f"{kind}.{n}")
        g.translation = tuple(X.sampled(table, clock, c) for c in range(3))
        g.rotation = tuple(X.sampled(table, clock, c) for c in range(3, 7))
        members.append(g)
    tank = Group(*members, key=f"liquid.{kind}")
    tank.translation = (CENTRES[k], BACK * deep.value, FLOOR)
    crowd.append(tank)

visits = [{name: P.ValueTracker(0, key=f"{name}{k}") for name in ("step", "open", "cloud", "drive", "gap", "turn", "tie")} for k in range(3)]


def standing(k):
    """The turns that bring the two molecules of visit k into place, and the point of each that faces the other."""
    p = places(KINDS[k])
    if k == 0:                                                # side by side
        one = about_y(math.pi / 2) @ turning(p[2] - p[0], (1, 0, 0))
        return (one, about_y(math.pi) @ one), (np.zeros(3), np.zeros(3))
    if k == 1:                                                # the oxygen of one to the carbon of the next
        one = turning(p[2] - p[1], (1, 0, 0))
        other = np.diag([1., -1., -1.]) @ one
        return (one, other), (one @ p[2], other @ p[1])
    donor = turning(p[-1] - p[2], (1, 0, 0))                  # O-H to the free side of the next oxygen
    other = np.diag([1., -1., -1.]) @ turning(-(unit(p[1] - p[2]) + unit(p[-1] - p[2])), (-1, 0, 0))
    return (donor, other), (donor @ p[-1], other @ p[2])


APART = (4.7, 3.3, 1.95)       # angstroms between those two points when the molecules hold each other
LIFT = .12

EVEN = {"C": 1.85, "H": 1.35, "O": 1.70}   # how far the electrons reach round each atom while they are shared evenly


def cloud(kind, p, drawn):
    """The balls that a molecule's cloud is made of, one round each of its atoms p: their middles and radii."""
    p, r = p.copy(), [EVEN[e] for e, _ in MOLECULES[kind][0]]
    if drawn and kind == "acetaldehyde":
        r[2], r[1], r[-1], r[0] = 2.10, 1.45, .85, 1.75
    if drawn and kind == "ethanol":
        p[2] -= .95 * unit(p[-1] - p[2])                      # the far side of the oxygen: its hydrogen looks out
        r[2], r[-1], r[1] = 1.62, .05, 1.70
    return p, np.array(r)


def field(points, centres, radii, blend=.32):
    far_ = np.linalg.norm(points[..., None, :] - centres, axis=-1) - radii
    return -blend * np.log(np.exp(-far_ / blend).sum(-1))


def envelope(centres, radii, n=64):
    """The skin of a cloud: along each direction from the middle, where the field is 0."""
    v, t = directions(n)
    steps = np.linspace(6.5, .1, 260)
    inside = field(v[:, None] * steps[:, None], centres, radii) < 0
    first = inside.argmax(1)
    hi, lo = steps[np.maximum(first - 1, 0)], steps[first]
    for _ in range(18):
        m = (hi + lo) / 2
        into = field(v * m[:, None], centres, radii) < 0
        lo, hi = np.where(into, m, lo), np.where(into, hi, m)
    p = v * hi[:, None]
    n_ = np.stack([field(p + d, centres, radii) - field(p - d, centres, radii) for d in np.eye(3) * 1e-3], -1)
    return p * A, t, n_ / np.linalg.norm(n_, axis=1, keepdims=True)


GEM, GEM_SIDES = directions(8)[0], sheet(5, 8)


def specks(points, size):
    p = (points[:, None] + GEM * size[:, None, None]).reshape(-1, 3) * A
    return p, (GEM_SIDES + len(GEM) * np.arange(len(points))[:, None, None]).reshape(-1, 3), np.tile(GEM, (len(points), 1))


def electrons(kind, centres, rng, count=620):
    """Points of an even cloud, and for each the way it goes when the cloud is drawn aside."""
    radii, out = cloud(kind, centres, False)[1], []
    while sum(map(len, out)) < count:
        p = rng.uniform(centres.min(0) - 2, centres.max(0) + 2, (4000, 3))
        f = field(p, centres, radii)
        out.append(p[(f < -.06) & (rng.random(len(p)) < np.exp(f / .8 + .1))])
    p = np.vstack(out)[:count]
    near = np.linalg.norm(p[:, None] - centres, axis=-1).argmin(1)
    if kind == "propane":                                     # the whole cloud slides, its middle the most
        reach_x = np.abs(p[:, 0]).max()
        bin_ = np.clip(((p[:, 0] / reach_x + 1) * 5).astype(int), 0, 9)
        way = np.stack([1.25 * (1 - .74 * ((bin_ + .5) / 5 - 1) ** 2), 0 * p[:, 0], 0 * p[:, 0]], 1)
        return p, bin_, way
    give = np.zeros(len(centres))                             # what the oxygen takes of each atom's share
    if kind == "acetaldehyde":
        give[:] = .2                                          # its three hydrogens' too
        give[[0, 1, 2, len(centres) - 1]] = .36, 1.2, 0, .95
    else:
        give[:] = .1
        give[[0, 1, 2, len(centres) - 1]] = .15, .5, 0, 1.12
    way = give[near][:, None] * (centres[2] - centres[near])
    if kind == "ethanol":
        way[(near == 2) | (near == len(centres) - 1)] -= .7 * unit(centres[-1] - centres[2])
    return p, near, way


VISITED = [(come + k * SLOW * READ, go + (k + 1) * SLOW * READ) for k, (come, go) in enumerate(((6.1, 8.9), (9.1, 11.5), (11.7, 14.5)))]              # when the liquids' own time has each pair step out and back
FACING_AWAY = (1, 1)
t = X.time()
hold = {}
for k, kind in enumerate(KINDS):
    v = {name: tracker.value for name, tracker in visits[k].items()}
    atoms, bonds = MOLECULES[kind]
    turns, facing_ = standing(k)
    rng = np.random.default_rng(7 + k)
    at, turn, quat = films[k]
    for side, n in enumerate(heroes[k]):
        name, R = f"{kind}.{'left right'.split()[side]}", turns[side]
        p = places(kind) @ R.T
        size = {e: VDW[e] * .86 + (CORE[e] - VDW[e] * .86) * v["open"] for e in VDW}
        parts, away = [], deep.value * (1 - v["step"])
        for i, (e, _) in enumerate(atoms):
            color = dusk(paint(kind, e), away)
            if kind == "ethanol" and i == len(atoms) - 1:      # the hydrogen that loses its electrons
                color = mix(color, linear("#ff7414"), v["drive"])
            b = dull(surface(ball(A, n=36), tuple(color), f"{name}.{e}{i}", roughness=.34), away)
            b.translation, b.scale = tuple(p[i] * A), (size[e],) * 3
            parts.append(b)
        sticks = []
        for i, j in bonds:
            double = kind == "acetaldehyde" and (i, j) == (1, 2)
            beside = np.cross(unit(p[j] - p[i]), (0, 1, 0)) * .17
            for o in ((-1, 1) if double else (0,)):
                sticks.append(tube([(p[i] + o * beside) * A, (p[j] + o * beside) * A], (.085 if double else .115) * A, 16))
        parts.append(dull(surface(join(sticks), dusk("#93a4c8", away), f"{name}.bonds", roughness=.4), away))

        lean = v["drive"] if k == 0 else 0
        for drawn in ((False,) if k == 0 else (False, True)):
            skin = surface(envelope(*cloud(kind, p, drawn)), "#2c9dff", f"{name}.skin{int(drawn)}", roughness=.3,
                           opacity=.14 * v["cloud"] * (1 if k == 0 else v["drive"] if drawn else 1 - v["drive"]))
            skin.translation = (.5 * A * lean, 0, 0)
            parts.append(skin)
        where_, group, way = electrons(kind, p, rng)
        for g in np.unique(group):
            some = np.flatnonzero(group == g)
            for j, chosen in enumerate(np.array_split(rng.permutation(some), max(1, round(len(some) / 26)))):
                s = surface(specks(where_[chosen], rng.uniform(.028, .058, len(chosen))), ELECTRON, f"{name}.electrons{g}.{j}", ink=True, opacity=.95 * v["cloud"])
                f, h = rng.uniform(2.2, 4.4, 3), rng.uniform(0, TAU, 3)
                d = way[chosen].mean(0)
                s.translation = tuple(A * (d[c] * v["drive"] + .11 * X.sin(f[c] * t + h[c])) for c in range(3))
                parts.append(s)

        hero = Group(*parts, key=name)
        to = -1 if side == 0 else 1
        stand = [CENTRES[k] + A * (to * (APART[k] + v["gap"]) / 2 - facing_[side][0]), -.1, STAGE + LIFT - A * facing_[side][2]]
        if k == 0:
            stand[2] = stand[2] + A * .10 * X.sin(1.3 * t + side)
        half = v["turn"] / 2 if side == 1 else 0.0             # and it sways a little about the other two axes
        pose = (.05 * X.sin(1.1 * t + 2 * side), X.sin(half), .08 * X.sin(.8 * t + 1 + side), X.cos(half))
        # Its place in the liquid, turned as its own mesh is. Of the two signs of a turn, the one nearer to the pose it goes
        # to, and after the visit the one nearer to the pose it comes from (FACING_AWAY: the second of tank 1 arrives turned).
        q = quaternions(turn[:, n] @ R.T)
        come, go = (int(s * FILM) for s in VISITED[k])
        q[:(come + go) // 2] *= np.sign(q[come][1 if (k, side) == FACING_AWAY else 3]) or 1
        q[(come + go) // 2:] *= np.sign(q[go][3]) or 1
        table = X.SampledTable(0, (len(at) - 1) / FILM, np.concatenate([at[:, n] * A, q], 1))
        home = [CENTRES[k] + X.sampled(table, clock, 0), BACK * deep.value + X.sampled(table, clock, 1), FLOOR + X.sampled(table, clock, 2)]
        hero.translation = mix(home, stand, v["step"])
        hero.rotation = mix([X.sampled(table, clock, c) for c in range(3, 7)], pose, v["step"])
        world.append(hero)
        hold[k, side] = stand

scene.add(*(P.Mobject(n) for n in (*world, *glass, *crowd)))


# ================================================================ what is written and drawn over the picture
def words(text, size, color=INK, weight=P.NORMAL, **kw):
    return P.Text(text, font_size=size, color=color, weight=weight, **kw)


def spot(k, side, local):
    """The place in the picture of a point of a visited molecule, `local` angstroms from its middle."""
    x, y, z = local
    if side == 1:
        a = visits[k]["turn"].value
        x, z = X.cos(a) * x + X.sin(a) * z, X.cos(a) * z - X.sin(a) * x
    c = hold[k, side]
    return screen((c[0] + A * x, c[1] + A * y, c[2] + A * z))


def seen(value):
    """0 to 1, and 0 before a value has come a third of its way."""
    return X.minimum(X.maximum(1.5 * value - .5, 0), 1)


def sign(minus, at, shown):
    x, y = at
    m = words("δ⁻" if minus else "δ⁺", 40, ELECTRON if minus else BARE, P.BOLD).move_to((x, y, 0))
    m.set_opacity(shown)
    return m


charges, ties = [], []
for side in (0, 1):                                            # dispersion: the ends change places with the cloud
    for end in (-1, 1):
        at_ = spot(0, side, (2.6 * end if (end < 0) == (side == 0) else 1.1 * end, 0, 4.2))
        lean = visits[0]["drive"].value * end
        charges += [sign(True, at_, seen(lean)), sign(False, at_, seen(-lean))]
for k in (1, 2):                                              # the other two: a sign beside the atom that has it
    p = [places(KINDS[k]) @ R.T for R in standing(k)[0]]
    beside = {1: (((.2, 2.75), (-1.9, -1.9)), ((2.0, 1.9), (-.3, 3.0))), 2: ((None, (-.35, 1.75)), ((-.55, -1.85), None))}[k]
    for side in (0, 1):
        for minus, atom, off in zip((True, False), (2, 1 if k == 1 else -1), beside[side]):
            if off:
                charges.append(sign(minus, spot(k, side, p[side][atom] + (off[0], 0, off[1])), seen(visits[k]["drive"].value)))
for k, (count, radius) in enumerate(((5, .045), (6, .06), (4, .06))):
    _, points = standing(k)
    one, two = spot(k, 0, points[0] + (0 if k else 1.0, 0, 0)), spot(k, 1, points[1] - (0 if k else 1.0, 0, 0))
    first, last = ((0, 1), (.2, .8), (.27, .70))[k]
    for i in range(count):
        u = first + (last - first) * i / (count - 1)
        beat_ = .5 + .5 * X.sin(5 * t - 2 * abs(i - (count - 1) / 2))
        d = P.Dot((one[0] + (two[0] - one[0]) * u, one[1] + (two[1] - one[1]) * u, 0), radius=radius, color=INK)
        d.set_opacity(visits[k]["tie"].value * (.55 + .45 * beat_))
        ties.append(d)
scene.add(*charges, *ties)

LINE1, LINE2 = (0, -2.72, 0), (0, -3.38, 0)
TITLES = [words(x, 44, SUBSTANCES[kind]["ink"], P.BOLD).move_to(LINE1) for x, kind in
          zip(("London dispersion", "Dipole–dipole attraction", "Hydrogen bond"), KINDS)]
WHY = [words(x, 24).move_to(LINE2) for x in
       ("Electrons crowd to one side for an instant, and the neighbour’s follow.",
        "Oxygen keeps more than its share: one end stays negative, the other positive.",
        "Oxygen strips this hydrogen almost bare, and the next oxygen draws it in.")]
COST = [words(f"To pull a mole of them apart: {s['grip']} kJ", 24).move_to(LINE2) for s in SUBSTANCES.values()]
TUGS = [P.VGroup(*(P.Arrow((d * 3.9, .55, 0), (d * 5.5, .55, 0), buff=0, stroke_width=9, color=INK) for d in (-1, 1))) for _ in KINDS]

# ---------------------------------------------------------------- the wide view: names, and the thermometer
def tag(text, size, color, at, width=None, height=.52):
    """Dark words on a plate of the substance's colour."""
    label = words(text, size, NIGHT, P.BOLD).move_to(at)
    plate = P.RoundedRectangle(width=width or label.width + .5, height=height, corner_radius=height / 2, stroke_width=0, fill_color=color, fill_opacity=1)
    return P.VGroup(plate.move_to(at), label)


under = {}
for k, kind in enumerate(KINDS):
    d = SUBSTANCES[kind]
    x, y = screen((CENTRES[k], 0, FLOOR - .02))
    for name, text, size, color, weight, drop in (("name", kind, 30, d["ink"], P.BOLD, .48), ("mass", f"{d['mass']} g/mol", 24, INK, P.NORMAL, .95),
                                                  ("force", d["force"], 24, INK, P.NORMAL, .95)):
        m = under[kind, name] = words(text, size, color, weight).move_to((x, y - drop, 0))
        if name == "name":                       # all three on one line, letters below it or not
            m.shift((0, y - drop - .12 - m[-1].get_bottom()[1], 0))
    under[kind, "grip"] = tag(f"{d['grip']} kJ/mol", 19, d["ink"], (x, y - 1.44, 0), width=.08 * d["grip"], height=.38)      # as long as it is strong
opening = [words(x, 34).move_to((0, 2.75, 0)) for x in ("Three liquids whose molecules weigh almost the same.", "Warm them up. Which boils first?")]
warm_title = words("Warm all three together.", 32).move_to((-LEFTWARD, 3.45, 0))
closing = words("Stronger pull, higher boiling point.", 32).move_to((-.98, 3.46, 0))   # over the tanks that are empty by then

STEM, Y0, PER = -5.95, 1.575, .0172


def level(c):
    return Y0 + PER * c


glow = P.interpolate_color("#4f8dff", "#ff6a3c", warmth)
FOOT, TOP = FLOOR + .1, level(90)
thermometer = P.VGroup(
    P.RoundedRectangle(width=.3, height=TOP - FOOT, corner_radius=.15, stroke_color=SOFT, stroke_width=2.5).move_to((STEM, (TOP + FOOT) / 2, 0)),
    P.Line((STEM, FOOT, 0), (STEM, level(degrees), 0), stroke_width=14, color=glow), P.Dot((STEM, FOOT, 0), radius=.28, color=glow))
numbers = P.VGroup()
for c in range(START, 79):
    m = words(f"{c} °C".replace("-", "–"), 34, INK, P.BOLD)
    m.move_to((STEM + .8, 3.5, 0), aligned_edge=P.RIGHT)
    m.set_opacity(X.where(X.eq(X.floor(degrees + .5), c), 1., 0.))
    numbers.add(m)
marks = []
for k, d in enumerate(SUBSTANCES.values()):
    y, x = level(d["boil"]), CENTRES[k] - LEFTWARD
    marks.append((P.Line((STEM + .15, y, 0), (x, y, 0), color=d["ink"], stroke_width=3),
                  tag(f"{d['boil']} °C".replace("-", "–"), 28, d["ink"], (x, y, 0))))

# ================================================================ the time
now = 0.0


def beat(seconds, pace=1.0):
    """The liquids' own time runs on by `seconds` at `pace`; everything of the beat is timed by it."""
    global now
    now += seconds * pace
    return sim.animate(run_time=seconds, rate_func=P.linear).set_value(now)


def to(tracker, value, seconds, rate=P.ease_in_out_sine):
    return tracker.animate(run_time=seconds, rate_func=rate).set_value(value)


def fade(seconds=.5):
    return dict(run_time=seconds)


def arrive(k, b):
    """The two molecules of tank k come forward and open into atoms, bonds and electrons."""
    v = visits[k]
    return [to(v["step"], 1, 1.5).at(b.end - 1.7), to(v["open"], 1, .9).at(b.end - .9), to(v["cloud"], 1, .9).at(b.end - .7),
            P.FadeIn(TITLES[k], **fade()).at(b.end - .5)]


def leave(k, b):
    v = visits[k]
    return [to(v["cloud"], 0, .5), to(v["tie"], 0, .3), to(v["drive"], 0, .5), to(v["open"], 0, .8), to(v["step"], 0, 1.3).at(b.start + .2),
            P.FadeOut(TITLES[k], COST[k], **fade(.4))]


V = visits

# 1. three liquids, one weight
b = beat(5.9, .8)
scene.play(b, P.FadeIn(opening[0], **fade(.7)).at(b.start + .3),
           *(P.FadeIn(under[kind, "name"], **fade()).at(b.start + .9 + .25 * k) for k, kind in enumerate(KINDS)),
           *(P.FadeIn(under[kind, "mass"], **fade()).at(b.start + 1.6 + .25 * k) for k, kind in enumerate(KINDS)),
           P.Sequential(P.FadeOut(opening[0], **fade(.4)).at(b.start + 3.5), P.FadeIn(opening[1], **fade(.5))))

# 2. into the first
b = beat(2.8, .7)
scene.play(b, P.FadeOut(opening[1], *(under[kind, n] for kind in KINDS for n in ("name", "mass")), **fade(.5)),
           to(far, 0, 2.8, P.ease_in_out_cubic), to(deep, 1, 2.4).at(b.start + .3), to(swing, .10, 2.8), *arrive(0, b))

b = beat(4.9 + READ, SLOW)
scene.play(b, to(swing, -.06, 4.9 + READ), P.FadeIn(WHY[0], **fade()).at(b.start + .2),
           P.Sequential(P.Wait(READ + .5), to(V[0]["drive"], -1, .55), P.Wait(.85), to(V[0]["drive"], 1, .75), P.Wait(.85), to(V[0]["drive"], 0, .6)),
           P.Sequential(P.Wait(READ + .9), to(V[0]["tie"], 1, .3), P.Wait(.7), to(V[0]["tie"], 0, .3), P.Wait(.3), to(V[0]["tie"], 1, .3), P.Wait(.7), to(V[0]["tie"], 0, .4)),
           P.Sequential(P.Wait(READ + 1.0), to(V[0]["gap"], -.35, .5), P.Wait(.5), to(V[0]["gap"], 0, .45), P.Wait(.2), to(V[0]["gap"], -.35, .5), P.Wait(.4), to(V[0]["gap"], .1, .6)))
b = beat(2.4, SLOW)
scene.play(b, P.FadeOut(WHY[0], **fade(.3)), P.FadeIn(COST[0], **fade()).at(b.start + .3), P.FadeIn(TUGS[0], **fade(.3)).at(b.start + .3),
           to(V[0]["gap"], 5.2, 1.7, P.ease_in_quad).at(b.start + .6), P.FadeOut(TUGS[0], **fade(.3)).at(b.start + 2.0))

# 3. the second
b = beat(1.8, SLOW)
V[1]["turn"].set_value(math.pi)
V[1]["gap"].set_value(1.6)
scene.play(b, to(visit, CENTRES[1], 1.8, P.ease_in_out_cubic), to(swing, .08, 1.8), *leave(0, b), *arrive(1, b))
b = beat(4.7 + READ, SLOW)
scene.play(b, to(swing, -.06, 4.7 + READ), P.FadeIn(WHY[1], **fade()).at(b.start + .2), to(V[1]["drive"], 1, .9).at(b.start + READ + .3),
           P.Sequential(P.Wait(READ + 1.3), to(V[1]["gap"], 2.3, .5), to(V[1]["gap"], 0, 1.0, P.ease_in_out_cubic).at(b.start + READ + 2.3)),
           to(V[1]["turn"], 0, 1.4, P.ease_in_out_cubic).at(b.start + READ + 1.6), to(V[1]["tie"], 1, .4).at(b.start + READ + 3.0))
b = beat(2.4, SLOW)
scene.play(b, P.FadeOut(WHY[1], **fade(.3)), P.FadeIn(COST[1], **fade()).at(b.start + .3), P.FadeIn(TUGS[1], **fade(.3)).at(b.start + .3),
           P.Sequential(P.Wait(.6), to(V[1]["gap"], 1.5, .9, P.ease_out_quad), to(V[1]["gap"], 0, .6, P.ease_in_out_cubic)), P.FadeOut(TUGS[1], **fade(.3)).at(b.start + 1.5))

# 4. the third
b = beat(1.8, SLOW)
V[2]["gap"].set_value(1.5)
scene.play(b, to(visit, CENTRES[2], 1.8, P.ease_in_out_cubic), to(swing, .08, 1.8), *leave(1, b), *arrive(2, b))
b = beat(4.7 + READ, SLOW)
scene.play(b, to(swing, -.06, 4.7 + READ), P.FadeIn(WHY[2], **fade()).at(b.start + .2), to(V[2]["drive"], 1, 1.0).at(b.start + READ + .4),
           to(V[2]["gap"], 0, .8, P.ease_in_cubic).at(b.start + READ + 2.4), to(V[2]["tie"], 1, .3).at(b.start + READ + 3.1))
b = beat(2.4, SLOW)
scene.play(b, P.FadeOut(WHY[2], **fade(.3)), P.FadeIn(COST[2], **fade()).at(b.start + .3), P.FadeIn(TUGS[2], **fade(.3)).at(b.start + .3),
           P.Sequential(P.Wait(.6), to(V[2]["gap"], .3, .9, P.ease_out_quad), to(V[2]["gap"], 0, .4, P.ease_in_out_cubic)), P.FadeOut(TUGS[2], **fade(.3)).at(b.start + 1.5))

# 5. back out, and the warming
b = beat(2.8, .8)
scene.play(b, to(room, 1, .1), to(far, 1, 2.8, P.ease_in_out_cubic), to(deep, 0, 2.2), to(swing, 0, 2.8), *leave(2, b),
           P.FadeIn(thermometer, numbers, **fade()).at(b.end - .5),
           *(P.FadeIn(under[kind, n], **fade()).at(b.end - .5 + .12 * k) for k, kind in enumerate(KINDS) for n in ("name", "force", "grip")))
b = beat(COLD - now)
scene.play(b, P.FadeIn(warm_title, **fade()).at(b.start + .3))
b = beat(LENGTH - COLD)
scene.play(b, P.FadeOut(warm_title, **fade()).at(b.start + 3.2),
           *(P.Create(line, run_time=.5).at(b.start + (BOILS[k] - COLD)) for k, (line, _) in enumerate(marks)),
           *(P.GrowFromCenter(plate, run_time=.35).at(b.start + (BOILS[k] - COLD) + .4) for k, (_, plate) in enumerate(marks)),
           P.FadeIn(closing, **fade(.6)).at(b.start + BOILS[2] - COLD + 1.3))
if __name__ == "__main__":
    P.run(scene)
