"""A virus as we know it, a tenth of a micrometre wide; behind it one that shouldn't exist. Then the giant opens its star.

One unit is 100 nanometres. The giant is built after Mimivirus: a capsid of 500 nm with five faces that open like a flower
about one corner (the "stargate"), a coat of fibres 125 nm long everywhere else, and inside more genes than some bacteria have.
"""

import math

import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

D = P.DEGREES
rng = np.random.default_rng(11)
unit = lambda v: np.asarray(v, float)/np.linalg.norm(v, axis=-1, keepdims=True)

WATER, RIM, GOLD = "#07283a", "#b4eeff", "#ffb04a"
R = 2.6                                                   # the giant's middle to a corner
AXIS = unit([-.50, -.80, .30])                            # where its star looks: past the camera's left shoulder

# The giant's own axes: z out of the star, one arm of the star up in the picture.
side = unit(np.cross([0, 0, 1], AXIS))
Q = np.stack([side, np.cross(AXIS, side), AXIS], 1)       # columns: own x, y, z in the scene
world = lambda p: np.asarray(p, float) @ Q.T

# ---------------------------------------------------------------------------------------------- THE SHOT, seconds and values
FAR = P.stops({-1: 2.15, 1.0: 2.4, 4.4: 15.6, 5.6: 15.4, 8.2: 13.1, 9.5: 12.0}, ratio=True)
GO = P.stops({-1: 0, .9: .02, 4.4: 1, 9: 1.03})            # what the camera looks at goes from the small one to the giant
LIFT = P.stops({5.4: 0, 8.2: .55, 9.5: .8})                # and up a little as it goes in
CLEAR = P.stops({.6: 5, 4.2: 32}, ratio=True)              # the water clears
DAWN = P.stops({.7: .03, 3.7: 1})                          # and the light finds the giant, which was a dark wall
SEAM = P.stops({3.5: 0, 4.5: 1, 4.9: 1.6, 5.7: 0})                # light in the cracks of the star
BURN = P.stops({4.55: 0, 5.35: 1.2, 6.3: .96, 6.95: 1.16, 7.35: 1, 8.2: 1.22})      # and what comes out of it
ANGLE = {4.55: 0, 5.0: 6, 6.8: 95, 7.5: 100, 8.6: 96.5}        # how far the petals are open, degrees
OPEN = lambda late: P.stops(ANGLE, time=X.time() - late)*D
WAVE = 4.95                                                # when the push goes through the fibres

HERO = np.array([-2.75, -4.7, 1.35])
VIEW = np.array([-1.15, 0, .3])


# ------------------------------------------------------------------------------------------------------------- shapes
def lathe(profile, sides, phase=0.):
    """A body of rings (radius, height) about z, with as many sides."""
    a = phase + np.arange(sides)*math.tau/sides
    v = np.concatenate([np.c_[r*np.cos(a), r*np.sin(a), np.full(sides, z)] for r, z in profile])
    f = []
    for k in range(len(profile) - 1):
        for i in range(sides):
            j = (i + 1) % sides
            p, q, s, t = k*sides + i, k*sides + j, (k + 1)*sides + j, (k + 1)*sides + i
            f += [(p, q, s), (p, s, t)]
    return v, np.array(f)


def hair(bend, twist, root=.0135, tip=.0065, knob=.021, sides=5, rings=10):
    """One fibre of length 1 along z, bent to one side, thinner towards its end, with the small knob that they have there."""
    z = np.r_[np.linspace(0, .965, rings), .975, .988, 1., 1.008]
    r = np.r_[np.linspace(root, tip, rings), .75*knob, knob, .75*knob, .001]
    x, y = bend*z**2, twist*z**2*(1 - z)*2.2
    a = np.arange(sides)*math.tau/sides
    v = np.concatenate([np.c_[x[k] + r[k]*np.cos(a), y[k] + r[k]*np.sin(a), np.full(sides, z[k])] for k in range(len(z))])
    f = [t for k in range(len(z) - 1) for i in range(sides) for j in [(i + 1) % sides]
         for t in ((k*sides + i, k*sides + j, (k + 1)*sides + j), (k*sides + i, (k + 1)*sides + j, (k + 1)*sides + i))]
    shade = np.repeat(np.clip(.16 + .84*z**1.5, 0, 1), sides)
    return v, np.array(f), shade


# The icosahedron: a corner on the axis, two rings of five, a corner behind.
h5, r5 = 1/math.sqrt(5), 2/math.sqrt(5)
ring = lambda z, off: np.array([[r5*math.cos(math.radians(72*k + off)), r5*math.sin(math.radians(72*k + off)), z] for k in range(5)])
UP, LOW = ring(h5, 90), ring(-h5, 126)
TOP, BOTTOM = np.array([0, 0, 1.]), np.array([0, 0, -1.])
PETALS = [(TOP, UP[k], UP[(k + 1) % 5]) for k in range(5)]
REST = ([(UP[k], LOW[k], UP[(k + 1) % 5]) for k in range(5)] + [(LOW[k], LOW[(k + 1) % 5], UP[(k + 1) % 5]) for k in range(5)]
        + [(BOTTOM, LOW[(k + 1) % 5], LOW[k]) for k in range(5)])
PUFF = .30                                                # how far it is from flat-faced to round


def puffed(p):
    return R*((1 - PUFF)*p + PUFF*unit(p))


def lattice(face, n, inset=1.):
    """Places in even rows over a face, as shares of its three corners."""
    ijk = np.array([(i, j, n - i - j) for i in range(n + 1) for j in range(n + 1 - i)], float)/n
    ijk = 1/3 + (ijk - 1/3)*inset
    return ijk, ijk @ np.array(face)


def outward(face, flat):
    a, b, c = face
    n = unit(np.cross(b - a, c - a))
    return unit((1 - PUFF)*n + PUFF*unit(flat))


def sheet(face, n=14, depth=0.):
    """A face of the shell as a mesh, `depth` below its outside."""
    ijk = [(i, j) for i in range(n + 1) for j in range(n + 1 - i)]
    at = {p: k for k, p in enumerate(ijk)}
    share = np.array([(i/n, j/n, (n - i - j)/n) for i, j in ijk])
    flat = share @ np.array(face)
    v = puffed(flat) - depth*outward(face, flat)
    f = []
    for i, j in ijk:
        if i + j < n:
            f.append((at[i, j], at[i + 1, j], at[i, j + 1]))
            if i + j < n - 1:
                f.append((at[i + 1, j], at[i + 1, j + 1], at[i, j + 1]))
    return v, np.array(f)


# ------------------------------------------------------------------------------------------------------------- the giant
CELL = R*1.0515/20                                         # from one block of the shell to the next, 14 nm


def blocks(faces, inside=False):
    """The six-sided blocks that the shell is built of, on these faces."""
    v, f = lathe([(1.02, -.5), (1.02, .30), (.80, .62), (.46, .62), (.24, .36), (.001, .34)], 6)
    v = v*[.56*CELL, .56*CELL, .62*CELL]
    at, out, along, tone = [], [], [], []
    for face in faces:
        share, flat = lattice(face, 19, 19/20)
        if len(faces) == 1 and not inside:                 # none under the star's arms
            flat = flat[(share[:, 1] > .04) & (share[:, 2] > .04)]
        n = outward(face, flat)
        at.append(puffed(flat) - (.15*n if inside else 0)), out.append(-n if inside else n)
        e = face[1] - face[0]
        along.append(unit(np.cross(n, np.broadcast_to(e, n.shape))))
        tone.append(rng.uniform(0, 1, len(flat)))
    at, out, along, tone = map(np.concatenate, (at, out, along, tone))
    rows = P.Rows(place=world(at), turn=P.turn(z=world(out), x=world(along)), tone=tone)
    low, high = ("#6e1838", "#cf4458") if inside else ("#4a3a96", "#8a74dc")
    return P.Copies(lambda r: P.Mesh(v, f, normals="smooth", crease=35*D, color=P.interpolate_color(low, high, r.tone), roughness=.42, coat=.3 if inside else .5, coat_roughness=.28), rows)


def room(root, out, size):
    """How much of its length a fibre keeps so that the open petals have room over it."""
    keep = np.ones(len(root))
    for a, b, c in PETALS:
        a, b, c = (puffed(p[None])[0] for p in (a, b, c))
        hinge, way = (b + c)/2, unit(c - b)
        turn, u = 102*D, a - hinge
        u = unit(u*math.cos(turn) + np.cross(way, u)*math.sin(turn) + way*np.dot(way, u)*(1 - math.cos(turn)))    # where the point of the petal goes
        up = unit(np.cross(u, way))
        up = up if up @ hinge < 0 else -up
        up = -up if up[2] < 0 else up                      # from the petal's back towards its lit side
        high, rise = (root - hinge) @ up, out @ up
        across = np.abs((root - hinge) @ way) < 1.75
        t = np.where((rise > 0) & across & ((root - hinge) @ u > -.3), (-.40 - high)/np.maximum(rise, 1e-6)/size, 9)
        keep = np.minimum(keep, np.clip(t, .12, 1))
    return keep


def coat(count):
    """The fibres: on every face but the five that open. They sway, and lean away as the star bursts open."""
    faces = REST
    pick = rng.integers(0, len(faces), count)
    s = np.sort(rng.uniform(0, 1, (count, 2)), 1)
    share = np.c_[s[:, 0], s[:, 1] - s[:, 0], 1 - s[:, 1]]
    flat = np.einsum("nk,nkj->nj", share, np.array([faces[k] for k in pick]))
    root, out = puffed(flat), unit(flat)
    lean = rng.normal(0, .20, (count, 3))
    out = unit(out + lean - out*np.sum(lean*out, 1, keepdims=True))
    spin = unit(rng.normal(0, 1, (count, 3)))
    away = unit(flat - [0, 0, 1])                          # from the star, along the shell
    away = away - out*np.sum(away*out, 1, keepdims=True)
    angle = np.arccos(np.clip(unit(flat)[:, 2], -1, 1))    # how far round from the star
    tint = np.array([P.interpolate_color("#6a5fd6", "#c3b6ff", t) for t in np.linspace(0, 1, 9)], object)
    phase, size, shade = rng.uniform(0, 1.2, count), rng.uniform(.95, 1.32, count), rng.integers(0, 9, count)
    size = size*room(root, out, size)
    root, out, away, spin = world(root), world(out), world(away), world(spin)

    def ahead(r):
        since = X.time() - WAVE - .42*r.angle
        push = X.where(since > 0, X.exp(-1.5*since)*(1 - X.exp(-9*since))*X.cos(4.2*since), 0)*1.15*X.exp(-.35*r.angle)
        return tuple(r.out[k] + push*r.away[k] + .075*X.sin(1.1*X.time() + r.phase + 1.3*r.place[k]) for k in range(3))

    def some(k, bend, twist):
        v, f, dark = hair(bend, twist)
        m = np.arange(count) % 4 == k
        rows = P.Rows(place=root[m], out=out[m], away=away[m], spin=spin[m], angle=angle[m], phase=phase[m], size=size[m],
                      turn=lambda r: P.turn(z=ahead(r), x=(r.spin[0], r.spin[1], r.spin[2])), tint=[tint[j] for j in shade[m]])
        return P.Copies(lambda r: P.Mesh(v, f, normals="smooth", crease=80*D, vertex_colors=np.repeat(dark[:, None], 3, 1), color=r.tint, roughness=.5), rows)

    return P.Group(*(some(k, *b) for k, b in enumerate(((.10, .05), (.24, -.08), (.40, .10), (-.16, .16)))))


def petal(k):
    face = PETALS[k]
    a, b, c = (puffed(p[None])[0] for p in face)
    parts = [P.Mesh(*(lambda v, f: (world(v), f))(*sheet(face, depth=.03)), normals="smooth", color="#1d1840", roughness=.6),
             P.Mesh(*(lambda v, f: (world(v), f[:, ::-1]))(*sheet(face, depth=.13)), normals="smooth", color="#4a1d1c", roughness=.6),
             blocks([face]), blocks([face], inside=True)]
    # The star's arm runs along both long edges: half of it on this petal, half on the next.
    mid = (face[0] + face[1] + face[2])/3
    for end, other in ((face[1], face[2]), (face[2], face[1])):
        t = np.linspace(0, .97, 26)[:, None]
        line = face[0] + t*(end - face[0])
        n = outward(face, line)
        inwards = unit(other - end)
        path = puffed(line) + .035*n + inwards*.062
        wide = .095*(1 - .55*t[:, 0])*np.clip(.3 + 6*t[:, 0], 0, 1)
        parts.append(ridge(path, n, inwards, wide))
        parts.append(P.Curve3D(world(puffed(line) + .085*unit(line) + inwards*.006), thickness=.015, color=P.BLACK, emission="#ff8a24", emission_strength=11*SEAM, lights_others=0))
    whole = P.Group(*parts)
    hinge, way = world((b + c)/2), world(unit(c - b))
    turn = OPEN(.07*((2*k) % 5))
    return whole.rotate(turn, axis=way, about_point=hinge)


def ridge(path, up, over, wide):
    """Half an arm of the star: a rounded bar that gets thinner outwards."""
    a = np.linspace(0, math.tau, 13)[:-1]
    v = np.concatenate([p + np.outer(np.cos(a)*w*.62, o) + np.outer(np.sin(a)*w*1.15, u) for p, u, o, w in zip(path, up, np.broadcast_to(over, path.shape), wide)])
    n, m = len(path), len(a)
    f = [t for k in range(n - 1) for i in range(m) for j in [(i + 1) % m]
         for t in ((k*m + i, k*m + j, (k + 1)*m + j), (k*m + i, (k + 1)*m + j, (k + 1)*m + i))]
    f += [(0, i + 1, i) for i in range(1, m - 1)] + [((n - 1)*m, (n - 1)*m + i, (n - 1)*m + i + 1) for i in range(1, m - 1)]
    v, f = world(v), np.array(f)
    middle = v.reshape(n, m, 3).mean(1)[0]
    if np.dot(np.cross(v[f[0, 1]] - v[f[0, 0]], v[f[0, 2]] - v[f[0, 0]]), v[0] - middle) < 0:
        f = f[:, ::-1]
    return P.Mesh(v, f, normals="smooth", crease=50*D, color="#9a8ce0", roughness=.35)


def genome():
    """What it carries: a thread of a million letters, wound into a ball that glows."""
    parts = [P.Sphere(radius=1.60, material=P.ShaderMaterial("light.slang", "Ember", burn=BURN, drift=X.time(), low="#8a1406", high="#ff9a36"), lights_others=.4)]
    g = np.random.default_rng(5)
    t = np.linspace(0, math.tau, 420, endpoint=False)
    for kind in range(4):                                  # turns of the thread: rings that wander and curl, in bundles
        w = sum(g.normal(0, .07/k)*np.sin(k*t + g.uniform(0, 6)) for k in (2, 3, 5, 7))
        u = sum(g.normal(0, .012)*np.sin(k*t + g.uniform(0, 6)) for k in (3, 4, 9))
        curl = .016*(.4 + .6*np.sin(3*t + kind)**2)
        line = unit(np.c_[np.cos(t), np.sin(t), w + curl*np.sin(74*t)])*(1 + u + curl*np.cos(74*t))[:, None]
        n = 70
        bundle = unit(g.normal(0, 1, (14, 3)))[g.integers(0, 14, n)]
        axis = unit(bundle + g.normal(0, .13, (n, 3)))
        hot = g.uniform(0, 1, n)
        rows = P.Rows(place=np.zeros((n, 3)), turn=P.turn(z=axis, x=unit(g.normal(0, 1, (n, 3)))), size=1.61 + .16*g.uniform(0, 1, n)**.7, hot=hot,
                      tint=[P.interpolate_color("#ff3c08", "#ffb84e", h**1.5) for h in hot])
        parts.append(P.Copies(lambda r, line=line: P.Curve3D(line, thickness=.0052, closed=True, color=P.BLACK, specular=0, emission=r.tint, samples=420,
                                                  emission_strength=(.6 + 13*r.hot**4)*BURN + .02, lights_others=0), rows))
    return P.Group(*parts)


@P.cached
def threads(count, seed, rate=24, seconds=8.5, rings=130, sides=5):
    """Threads that rise out of the open star one after another, each led by its tip, and go on winding: points at each moment."""
    g = np.random.default_rng(seed)
    now = np.arange(int(rate*seconds) + 1)/rate
    a = np.arange(sides)*math.tau/sides
    all_, faces = [], []
    for k in range(count):
        around, r = 2.4*k + seed + g.uniform(-.3, .3), 1.2*math.sqrt((k + .5)/count)
        long, turns, begin, phase = g.uniform(.8, 2.7)*(1.3 - .45*r), g.uniform(1.2, 2.8), 5.7 + .05*k + g.uniform(0, .1), g.uniform(0, 6)
        grown = 1 - np.exp(-1.15*np.maximum(now - begin, 0)**1.35)
        u = np.linspace(0, 1, rings)[None]*np.maximum(grown, .004)[:, None]              # moments by rings: how far along its way
        t = now[:, None]
        z = math.sqrt(1.64**2 - r*r) - .06 + long*u
        wide = r*(1 + .8*u) + .16*np.sin(5*u + phase + .7*t)*u
        curl = (.04 + .22*u**1.7)*np.clip(8*u, 0, 1)
        b, c = around + .5*np.sin(2.2*u + phase + .4*t), math.tau*turns*u**1.4 + phase - 1.1*t
        line = np.stack([wide*np.cos(b) + curl*np.cos(c), wide*np.sin(b) + curl*np.sin(c), z + .5*curl*np.sin(c + 1)], -1)
        ahead = np.gradient(line, axis=1)
        ahead = ahead/np.maximum(np.linalg.norm(ahead, axis=-1, keepdims=True), 1e-9)
        one = np.cross(ahead, [.31, .9, .3])
        one = one/np.linalg.norm(one, axis=-1, keepdims=True)
        two = np.cross(ahead, one)
        thick = .0068*np.r_[np.ones(rings - 4), 1, .9, .7, .1][None, :, None, None]*np.clip(grown*20, 0, 1)[:, None, None, None]
        tube = line[:, :, None] + thick*(one[:, :, None]*np.cos(a)[:, None] + two[:, :, None]*np.sin(a)[:, None])
        all_.append(tube.reshape(len(now), -1, 3))
        o = k*rings*sides
        faces += [(o + p, o + q, o + v) for i in range(rings - 1) for j in range(sides) for m in [(j + 1) % sides]
                  for p, q, v in ((i*sides + j, i*sides + m, (i + 1)*sides + m), (i*sides + j, (i + 1)*sides + m, (i + 1)*sides + j))]
    return np.concatenate(all_, 1) @ Q.T, np.array(faces)


def escaping():
    out = []
    for seed, count, color in ((1, 16, "#ffb54e"), (2, 14, "#ff7426")):
        points, faces = threads(count, seed)
        out.append(P.Mesh.from_samples(24, points, faces, material=P.ShaderMaterial("light.slang", "Hot", light=color, burn=P.stops({5.4: 0, 6: 4})), casts_shadows=False))
    return P.Group(*out)


def giant():
    shell = [P.Mesh(*(lambda v, f: (world(v), f))(*sheet(face, depth=.03)), normals="smooth", color="#17143a", roughness=.7) for face in REST]
    shell += [P.Mesh(*(lambda v, f: (world(v), f[:, ::-1]))(*sheet(face, depth=.12)), normals="smooth", color="#5e1430", roughness=.7) for face in REST]
    shell += [P.Sphere(tuple(world(.985*puffed(p))), radius=.105, color="#6f60c8", roughness=.4, coat=.5, coat_roughness=.28) for p in UP]      # where five faces meet
    return P.Group(*shell, blocks(REST), coat(11000), *(petal(k) for k in range(5)), genome(), escaping())


# ------------------------------------------------------------------------------------------------------------- small ones
def ball_points(n):
    k = np.arange(n) + .5
    z, a = 1 - 2*k/n, k*math.pi*(1 + math.sqrt(5))
    return np.c_[np.sqrt(1 - z*z)*np.cos(a), np.sqrt(1 - z*z)*np.sin(a), z]


def spiky(coat_, spikes, tips, count=54, seed=0, fine=16, lumps=1500):
    """A virus as everybody knows it: 100 nm with its spikes, each of three stems wound together under a head of three lobes."""
    g = np.random.default_rng(seed)
    r = .36
    n = unit(ball_points(count) + g.normal(0, .07, (count, 3)))
    z = unit(n + g.normal(0, .10, n.shape))
    x = unit(np.cross(z, g.normal(0, 1, n.shape)))
    y, size = np.cross(z, x), g.uniform(.90, 1.10, count)
    h = np.linspace(-.03, .09, 14)
    stems = [P.Curve3D(np.c_[.0075*np.cos(a + 30*h), .0075*np.sin(a + 30*h), h], thickness=.0065, color=spikes, roughness=.5) for a in (0, 2.094, 4.189)]
    # A lobe: how far out, how high, how large, how deep in colour.
    lobe = [(.013, .078, .013, .75), (.021, .092, .016, .55), (.032, .108, .0185, .3), (.037, .127, .0195, .1), (.030, .146, .0175, 0.), (.015, .153, .014, .2),
            (.046, .116, .010, .8), (.024, .128, .017, .6)]
    heads = [((n*r + size[:, None]*(d*math.cos(a + 9*up)*x + d*math.sin(a + 9*up)*y + up*z)), size*big, np.full(count, deep)) for a in (0, 2.094, 4.189) for d, up, big, deep in lobe]
    place, big, deep = (np.concatenate(c) for c in zip(*heads))
    heads = P.Copies(lambda q: P.Sphere(radius=1, resolution=fine, color=P.interpolate_color(tips, spikes, q.deep), roughness=.5, coat=.4, coat_roughness=.3),
                     P.Rows(place=place, size=big, deep=deep))
    skin = ball_points(lumps)
    patch = .5 + .5*np.sin(5*skin[:, 0] + 2*np.sin(4*skin[:, 1]))*np.cos(4*skin[:, 2] + 1.7*np.sin(3*skin[:, 0]))
    rows = P.Rows(place=skin*(r - .008 + .006*g.uniform(-1, 1, (len(skin), 1))), tone=np.clip(.75*patch + .35*g.uniform(-.5, 1, len(skin)), 0, 1), size=g.uniform(.0165, .0225, len(skin))*math.sqrt(1500/lumps))
    dark, light = P.interpolate_color(coat_, "#1a0010", .42), P.interpolate_color(coat_, "#ffd9b0", .16)
    skin = P.Copies(lambda q: P.Sphere(radius=1, resolution=fine, color=P.interpolate_color(dark, light, q.tone), roughness=.45, coat=.6, coat_roughness=.22), rows)
    return P.Group(P.Sphere(radius=r, color=dark, roughness=.55), skin, heads,
                   P.Copies(P.Group(*stems), P.Rows(place=n*r, turn=P.turn(z=z, x=x), size=size)))


def phage(color, legs="#d8c8a8"):
    """One that hunts bacteria, 200 nm long: head, tail and six legs. Its head is up."""
    corners = np.concatenate([[TOP], UP, LOW, [BOTTOM]])
    find = lambda p: int(np.argmin(np.linalg.norm(corners - p, axis=1)))
    head = P.Mesh(corners*.46*[1, 1, 1.25] + [0, 0, .66], [[find(p) for p in face] for face in PETALS + REST], color=color, roughness=.4)
    ribs = [P.Torus(.078, .026, color=color, roughness=.45).shift((0, 0, z)) for z in np.linspace(-.62, .04, 15)]
    foot = lambda a: [P.Line3D((.07*math.cos(a), .07*math.sin(a), -.66), (.42*math.cos(a), .42*math.sin(a), -.36), thickness=.014, color=legs),
                      P.Line3D((.42*math.cos(a), .42*math.sin(a), -.36), (.62*math.cos(a), .62*math.sin(a), -.86), thickness=.011, color=legs)]
    studs = [lattice(face, 6, .86)[1] for face in PETALS + REST]
    normal = np.concatenate([np.repeat(unit(np.cross(q[1] - q[0], q[2] - q[0])*[1, 1, .8])[None], len(p), 0) for q, p in ((np.array(f), p) for f, p in zip(PETALS + REST, studs))])
    studs = P.Copies(P.Sphere(radius=.03, color=color, roughness=.4), P.Rows(place=np.concatenate(studs)*.46*[1, 1, 1.25] + [0, 0, .66], turn=P.turn(z=normal), size=np.tile([[1., 1., .55]], (len(normal), 1))))
    return P.Group(head, studs, P.Cylinder(.05, .72, color="#4a3a55").shift((0, 0, -.28)), *ribs, P.Cylinder(.12, .05, color=legs).shift((0, 0, .11)),
                   P.Cylinder(.14, .07, color=legs).shift((0, 0, -.67)), *(q for k in range(6) for q in foot(k*math.pi/3)))


def floating(count, seed):
    """Places in the water round the giant, none between us and its star, and how each drifts and is pushed as the light comes."""
    g = np.random.default_rng(seed)
    at = np.c_[g.uniform(-13, 13, count), g.uniform(-11.5, 9, count), g.uniform(-7, 7, count)]
    at = at[np.linalg.norm(at, axis=1) > 4.1]
    at = at[(at[:, 1] > 0) | (np.linalg.norm(at[:, [0, 2]] - [.1, 0], axis=1) > 3.4 + .1*at[:, 1])]
    a, b = np.array([-2.9, -6.4, 1.5]), np.array([-1.2, -15.5, -1.0])                                  # nor close to the way that the camera goes
    along = np.clip((at - a) @ (b - a)/np.sum((b - a)**2), 0, 1)[:, None]
    at = at[np.linalg.norm(at - a - along*(b - a), axis=1) > 3]
    push = P.stops({5: 0, 7: .55, 9: .9})
    place = lambda r: tuple(r.at[k] + .10*X.sin(.6*X.time() + r.phase + 1.9*k) + r.at[k]/9*push*X.exp(-.02*r.at[k]*r.at[k]) for k in range(3))
    return g, len(at), dict(at=at, phase=g.uniform(0, 6.3, len(at)), tone=g.uniform(0, 1, len(at)), place=place)


def dust():
    """What else floats there: proteins, crumbs, torn threads. Small, and most of it in the dark."""
    g, n, where = floating(800, 8)
    specks = P.Rows(size=.010 + .014*g.uniform(0, 1, n)**4, **where)
    out = [P.Copies(lambda r: P.Sphere(radius=1, resolution=14, color=P.interpolate_color("#3f7688", "#a98e6c", r.tone), roughness=.7, casts_shadows=False), specks)]
    for seed, bend in ((3, .5), (4, -.9)):
        g, n, where = floating(130, seed)
        t = np.linspace(-1, 1, 24)
        shape = np.c_[bend*t**2*.7, .25*np.sin(3*t + bend), t]
        bits = P.Rows(size=g.uniform(.05, .17, n), axis=unit(g.normal(0, 1, (n, 3))), spin=g.uniform(-.5, .5, n), **where,
                      turn=lambda r: P.turn(r.phase + r.spin*X.time(), tuple(r.axis[k] for k in range(3))))
        out.append(P.Copies(lambda r, shape=shape: P.Curve3D(shape, thickness=.045, color=P.interpolate_color("#2f6476", "#94755a", r.tone), roughness=.7, casts_shadows=False), bits))
    return P.Group(*out)


def near_lens(count=30):
    """Specks nearer to the lens than its focus: soft discs that go by as it draws back."""
    g = np.random.default_rng(31)
    out = []
    for k in range(count):
        far = g.uniform(.5, 9)                             # from the small one towards us
        aside = g.choice([-1, 1])*(g.uniform(.45, 1.05)*.578*(14.5 - 4.6 - far) + .3)
        at = np.array([-1.3 + aside, -4.6 - far, .4 + g.uniform(-1, 1)*.32*(14.5 - 4.6 - far) - .02*far])
        out.append(P.Halo(tuple(at[j] + .12*X.sin(.5*X.time() + k + 2*j) for j in range(3)), radius=g.uniform(.035, .12)*(.6 + .12*far), lamp=.75,
                          color="#6fc6da" if k % 4 else "#f0b98a", strength=g.uniform(.03, .10)))
    for k in range(26):                                    # and as many behind the small one, seen in the first second
        at = np.array([-3 - g.uniform(.2, 4.6), g.uniform(-3.2, 2.5), 1.2 + g.uniform(-2.2, 2.2)])
        out.append(P.Halo(tuple(at[j] + .10*X.sin(.6*X.time() + k + 2*j) for j in range(3)), radius=g.uniform(.03, .13), lamp=.7, color="#6fc6da" if k % 5 else "#f0b98a",
                          strength=g.uniform(.05, .22)))
    return out


def in_the_light(thing_at, radius):
    p = (np.asarray(thing_at) @ Q)
    return (*p, radius)


def drifting(thing, at, turn, spin, seed, blown=0.):
    """It tumbles slowly where it is; as the light comes out it is pushed along."""
    t = X.time()
    way = unit(at)
    push = blown*P.stops({4.9: 0, 6.2: .7, 9: 1.25})
    place = tuple(at[k] + .05*X.sin(.9*t + seed + 2*k) + push*way[k] for k in range(3))
    thing.rotate(turn[0], axis=turn[1], about_point=P.ORIGIN)
    thing.rotate(spin*(t - 1), axis=unit([math.sin(seed), .4, math.cos(seed)]), about_point=P.ORIGIN)
    return thing.shift(place)


def far_lamp(way, lux, color, wide=.05, **more):
    return P.Lamp(direction=tuple(unit(way)), illuminance=lux, color=color, angular_size=wide, **more)


def build():
    s = P.Scene(fps=60, background=WATER)
    look = tuple(HERO[k] + (VIEW[k] - HERO[k])*GO + (0, 0, LIFT)[k] for k in range(3))
    s.camera.set(look_at=look, distance=FAR, azimuth=P.stops({-1: -97, 1: -95, 4.5: -90, 9: -84.5})*D,
                 elevation=P.stops({-1: 9, 1: 7, 4.5: -5, 9: -7})*D, fov=36*D, saturation=1.12, vignette=.7, bloom=1.5, exposure=P.stops({4.4: .1, 5.6: .35}))

    hero = drifting(spiky("#dc3b2c", "#d9582a", "#ffd98c", fine=32), HERO, (.4, P.RIGHT), .22, 1, blown=.5)
    A, B = (-4.9, -2.6, -2.1), (-6.5, -1.6, .7)
    small = [drifting(spiky("#c7892f", "#e8c05a", "#fff0b0", seed=2), A, (1.2, P.UP), .3, 2, .3),
             drifting(phage("#4fb3a5"), B, (.9, P.UP), .16, 3, .7),
             drifting(phage("#d07a9c"), (4.3, -3.2, -2.2), (-2.2, P.UP), -.2, 4, .1),
             drifting(spiky("#3f8fb0", "#7fd0dc", "#e0fbff", seed=4), (5.6, 1.5, 3.3), (.3, P.UP), .25, 5, .1)]

    far = [("#7a5fc0", "#a58be0", "#e8dcff", (10.2, 11, .8)), ("#c7892f", "#e8c05a", "#fff0b0", (-12, 9, -1.4)), ("#b8455c", "#e08a7a", "#ffe0c8", (6.5, 12, 6.6)),
           ("#3f8fb0", "#7fd0dc", "#e0fbff", (7.5, 10, -6.0)), ("#4fa58a", "#8fd8b0", "#f0ffe0", (-11, 9, 6.6))]
    small += [drifting(spiky(a, b, c, count=36, seed=7 + k, fine=9, lumps=380), at, (k, P.UP), .2, 6 + k, 0) for k, (a, b, c, at) in enumerate(far)]
    small.append(drifting(phage("#6f8fd8"), (-2.6, 10.5, -5.6), (1.9, P.RIGHT), .12, 12, 0))

    fill = Light(kind="fill", color="#2f7f9a")
    fill.illuminance = .38
    heart = Light(kind="ball", color=GOLD, radius=.45, casts_shadows=True)
    heart.power = 1900
    heart.translation, heart.strength = list(world([0, 0, 2.05])), BURN
    key = P.Lamp(tuple(HERO + [-2.2, -2.0, 2.6]), size=(1.6, 1.6), aim=tuple(HERO), illuminance=P.stops({4.2: 9, 5.6: 1.5}), color="#fff0dc", only=hero)
    edge = [P.Lamp(direction=tuple(unit(way)), illuminance=lux*P.stops({3: 1, 5: .5}), color=c, only=hero) for way, lux, c in (((.82, .52, .34), 34, "#d6f4ff"), ((-.55, .80, .62), 20, "#9fdcff"))]
    lamps = [*edge, far_lamp((.75, .8, .55), 34*DAWN, RIM), far_lamp((-.9, .55, .15), 6*(.10 + .90*DAWN), "#4fb0ff"), key,
             far_lamp((-.85, -.42, .8), P.stops({.7: .06, 3.7: 6.5, 4.3: 6.5, 5.5: 2.4}), "#e6e2ff", wide=.12),
             P.Mobject(heart), P.Mobject(fill)]

    # The light in the water, turned as the giant is.
    round_ = math.acos((np.trace(Q) - 1)/2)
    about = unit([Q[2, 1] - Q[1, 2], Q[0, 2] - Q[2, 0], Q[1, 0] - Q[0, 1]])
    out, middle = 13., 7.6
    tip = 1 + 1.2585*X.cos(142.6*D - OPEN(.12))
    beam = P.ShaderVolume("light.slang", "Beam", size=(13, 13, out), near="#ffd59a", far="#ff7a34", gain=.55*BURN*P.stops({5.3: 1, 5.8: 1.25, 6.9: 1}), tip=tip, drift=X.time(), middle=middle,
                          front=P.stops({4.6: 1.6, 5.9: 9, 6.8: 16}), first=in_the_light(HERO, .42), second=in_the_light(A, .42), third=in_the_light(B, .4))
    beam.rotate(round_, axis=about, about_point=P.ORIGIN).shift(tuple(AXIS*middle))
    murk = P.ShaderVolume("light.slang", "Murk", size=(30, 10, 20), light="#4fd0dc", deep="#0e5a78", gain=.10*(.3 + .7*DAWN), drift=X.time(), detail=.5).shift((2.5, 13, 2.5))
    air = [P.Haze(half_at=CLEAR), murk, beam, dust(), *near_lens(),
           P.Halo((-9.5, 5, 4.5), radius=8.5, color="#2c9fb4", strength=.5, lamp=.02)]
    s.add(giant(), hero, *small, *lamps, *air)
    s.wait(8)
    return s


if __name__ == "__main__":
    P.run(build())
