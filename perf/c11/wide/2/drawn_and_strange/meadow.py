"""The meadow: ground, grass, flowers, trees, and dandelion clocks whose seeds a sneeze sets free."""
import numpy as np
import palladion as P
from palladion import expr as X
from sculpt import joined, strand, unit

D = P.DEGREES


def land(x, y, m=np):
    """The height of the ground, for numbers and for values."""
    far = m.maximum(y - 9, 0) if m is np else X.maximum(y - 9, 0)
    side = m.maximum(abs(x) - 7, 0) if m is np else X.maximum(X.maximum(x, -x) - 7, 0)
    return .10 * m.sin(.55 * x + .4) * m.sin(.45 * y) + 6.5 * (1 - m.exp(-(far / 30) ** 2)) + .012 * side ** 2 * m.exp(-side / 14) + .9 * m.sin(.11 * x + 1) * (1 - m.exp(-far / 12))


class Air:
    """What moves the grass: a light wind, the breath that is drawn in at `mouth` and the wave that the sneeze at `t0` sends out."""

    def __init__(self, mouth, t0, speed=9.5, draw=None):
        self.mouth, self.t0, self.speed, self.draw = mouth, t0, speed, draw

    def lean(self, x, y, phase, t, stiff=1.0):
        dx, dy = x - self.mouth[0], y - self.mouth[1]
        far = X.sqrt(dx * dx + dy * dy + .05)
        wind = .07 * X.sin(1.5 * t + .5 * x + .3 * y + phase) + .045 * X.sin(3.1 * t - .8 * x + 2.3 * phase)
        age = X.maximum(t - self.t0 - far / self.speed, 0)
        hit = 1.25 * X.exp(-far / 11) * X.smoothstep(0, .10, age) * X.exp(-2.1 * age) * X.cos(6.5 * age + .3 * X.sin(phase))
        pull = -.62 * self.draw * X.exp(-far / 1.7) if self.draw is not None else 0
        go = (hit + pull) * stiff / far
        return X.clip(go * dx + wind * stiff, -1.25, 1.25), X.clip(go * dy + .4 * wind * stiff, -1.25, 1.25)

    def reaches(self, x, y):
        return self.t0 + np.hypot(x - self.mouth[0], y - self.mouth[1]) / self.speed


def bent(lx, ly, yaw):
    """The turn of a thing that stands along z, turned by `yaw` and then leaning by (lx, ly)."""
    sx, sy = -.5 * ly, .5 * lx
    c = X.sqrt(X.maximum(1 - sx * sx - sy * sy, .05))
    S, C = X.sin(.5 * yaw), X.cos(.5 * yaw)
    return C * sx + sy * S, C * sy - sx * S, c * S, c * C


def top(x, y, z, h, lx, ly):
    """Where the end of a stem `h` long is as it leans so."""
    s2 = .25 * (lx * lx + ly * ly)
    c = X.sqrt(X.maximum(1 - s2, .05))
    return x + h * lx * c, y + h * ly * c, z + h * (1 - 2 * s2)


def hair(sun, tint, deep=.3, through=1.8, gloss=.6):
    return P.ShaderMaterial("look.slang", "Hair", lamps=list(sun), tint=tint, deep=deep, through=through, gloss=gloss)


def clump(rng, blades=7, spread=.32, thick=.024, points=4, bend=.7):
    parts = []
    for _ in range(blades):
        a, r = rng.uniform(0, 2 * np.pi), spread * np.sqrt(rng.random())
        root = np.array([r * np.cos(a), r * np.sin(a), 0])
        b, long = rng.uniform(0, 2 * np.pi), rng.uniform(.55, 1.05)
        t = np.linspace(0, 1, points)
        out = bend * rng.uniform(.3, 1.2) * t ** 2 * long * .6
        path = root + np.stack([out * np.cos(b), out * np.sin(b), long * (t - .18 * bend * t ** 3)], -1)
        parts.append(strand(path, thick * (1 - t ** 2 * .95), (0, 0, .8), 3))
    return joined(parts)


def grass(rng, sun, air, keep_off, eye):
    """Clumps of blades, close together before the camera and fewer, larger ones behind."""
    n = 230000
    x, y = rng.uniform(-30, 30, n), -13 + 52 * rng.random(n) ** 1.15
    d = np.hypot(x - eye[0], y - eye[1])
    ok = (rng.random(n) < np.clip(1.0 / (1 + (d / 8) ** 1.9), .035, 1)) & (np.abs(x + .5) < 3.2 + .66 * (y + 10)) & (d > 1.7) & ~keep_off(x, y)
    x, y, d = x[ok], y[ok], d[ok]
    k = len(x)
    size = rng.uniform(.75, 1.3, k) * (.42 + .014 * d)
    size *= np.clip(.45 + .22 * (d - 1.7), .45, 1)                       # low before the lens
    patch = .5 + .5 * np.sin(.7 * x + 1.3 * np.sin(.5 * y)) * np.sin(.6 * y + .4 * x)
    c = np.array([[.40, .62, .20]]) * (1 - patch[:, None]) + np.array([[.64, .73, .29]]) * patch[:, None]
    rows = P.Rows(place=np.stack([x, y, land(x, y) - .02], -1), gx=x, gy=y, ph=rng.uniform(0, 6.3, k), yaw=rng.uniform(0, 6.3, k),
                  size=np.stack([size * 1.3, size * 1.3, size], -1), tint=c * rng.uniform(.78, 1.1, (k, 1)), which=rng.integers(0, 3, k),
                  turn=lambda r: bent(*air.lean(r.gx, r.gy, r.ph, X.time()), r.yaw))
    meshes = [clump(rng) for _ in range(3)]
    return P.Copies(lambda r: [P.Mesh(v, f, normals=m, material=hair(sun, tuple(r.tint))) for v, f, m in meshes], rows)


def ground():
    return P.ParametricSurface(lambda u, v: (u, v, land(u, v, X)), u_range=(-90, 90), v_range=(-16, 80), resolution=160, color="#4a6a22", lines=False, roughness=1)


# ---------------------------------------------------------------- flowers
def petals(count, long, wide, lift, inner=.12):
    v, f = [], []
    for k in range(count):
        a = 2 * np.pi * k / count
        o, s = np.array([np.cos(a), np.sin(a), 0]), np.array([-np.sin(a), np.cos(a), 0])
        i = len(v)
        for t, w in ((inner, .5), (.5, 1.), (.85, .8), (1., .25)):
            for q in (-1, 1):
                v.append(o * long * t + s * q * wide * w + np.array([0, 0, lift * t * t]))
        f += [(i + 2 * j + a_, i + 2 * j + b_, i + 2 * j + c_) for j in range(3) for a_, b_, c_ in ((0, 2, 3), (0, 3, 1))]
    return np.array(v), np.array(f)


def flowers(rng, sun, air, keep_off, eye):
    n = 1500
    x, y = rng.uniform(-14, 14, n), rng.uniform(-6, 22, n)
    near = np.sin(.9 * x + 2) * np.sin(.8 * y + x * .3) + rng.normal(0, .35, n) > .1
    ok = near & ~keep_off(x, y) & (np.hypot(x - eye[0], y - eye[1]) > 2.6)
    x, y = x[ok], y[ok]
    k = len(x)
    h, ph, yaw, kind = rng.uniform(.40, .68, k), rng.uniform(0, 6.3, k), rng.uniform(0, 6.3, k), rng.choice(3, k, p=[.55, .27, .18])
    base = dict(gx=x, gy=y, gz=land(x, y), h=h, ph=ph, yaw=yaw, which=kind)
    at = lambda r: air.lean(r.gx, r.gy, r.ph, X.time(), .8)
    heads = P.Rows(**base, size=rng.uniform(.085, .13, k), place=lambda r: top(r.gx, r.gy, r.gz, r.h, *at(r)), turn=lambda r: bent(at(r)[0] - .25, at(r)[1] - .45, r.yaw))
    stems = P.Rows(place=np.stack([x, y, land(x, y)], -1), size=np.stack([.6 * h + .3, .6 * h + .3, h], -1), gx=x, gy=y, ph=ph, yaw=yaw, turn=lambda r: bent(*at(r), r.yaw))
    pv, pf = petals(13, 1.0, .13, .10)
    qv, qf = petals(22, .95, .10, .45)
    bv, bf = petals(6, 1.0, .34, .55)
    daisy = P.Group(P.Mesh(pv, pf, color="#fffaf0", roughness=.7, double_sided=True), P.Sphere(radius=.30, color="#f5b81f", roughness=.8, resolution=(12, 12)).stretch(.55, 2))
    gold = P.Group(P.Mesh(qv, qf, color="#ffc71f", roughness=.7, double_sided=True), P.Mesh(qv * .68 + [0, 0, .12], qf, color="#ffb011", roughness=.7, double_sided=True))
    bell = P.Mesh(bv, bf, color="#8d6fe0", roughness=.7, double_sided=True)
    sv, sf, sn = strand([(0, 0, 0), (.01, 0, .5), (0, 0, 1)], np.array([.012, .011, .010]), (0, 0, .5), 4)
    return P.Group(P.Copies([daisy, gold, bell], heads), P.Copies(P.Mesh(sv, sf, normals="smooth", color="#6f9a35", roughness=.8), stems))


# ---------------------------------------------------------------- trees
def trees(rng, sun):
    lv, lf = petals(5, 1.0, .34, .8, .05)
    spots, tints, sizes, ways, trunks, highs = [], [], [], [], [], []
    tones = np.array([[.36, .56, .16], [.52, .66, .19], [.25, .46, .18], [.72, .68, .22]])

    def heap(c, R, count, tone, leaf):
        n = unit(rng.normal(size=(count, 3)) + [0, 0, .2])
        spots.append(c + n * R * rng.uniform(.72, 1.12, (count, 1)) * [1.1, 1.1, .85]), ways.append(unit(n + [0, 0, .3] + rng.normal(0, .45, (count, 3))))
        sizes.append(rng.uniform(.7, 1.3, count) * leaf), tints.append(tone * rng.uniform(.68, 1.18, (count, 1)))

    for _ in range(170):
        y = 34 + 34 * rng.random() ** 1.3
        x = rng.uniform(-1, 1) * (16 + .75 * y)
        z, h = land(x, y), rng.uniform(5.5, 10.5)
        trunks.append((x, y, z)), highs.append(h)
        tone, wide = tones[rng.choice(4, p=[.4, .3, .2, .1])], rng.uniform(.8, 1.3)
        for _ in range(rng.integers(10, 14)):
            u = rng.uniform(.22, .97)
            r = wide * .30 * h * np.sin(np.pi * u ** .8) ** .7 * np.sqrt(rng.random())
            q = rng.uniform(0, 6.3)
            heap(np.array([x + r * np.cos(q), y + r * np.sin(q), z + h * u]), h * rng.uniform(.09, .17), 32, tone, .31 * h / 8)
    for _ in range(260):                                    # the wood's edge
        y = 32 + 9 * rng.random()
        x = rng.uniform(-1, 1) * (14 + .75 * y)
        heap(np.array([x, y, land(x, y) + rng.uniform(.1, .7)]), rng.uniform(.6, 1.5), 36, tones[rng.choice(4, p=[.35, .35, .2, .1])], .24)
    p, w, q, c = np.concatenate(spots), np.concatenate(ways), np.concatenate(sizes), np.concatenate(tints)
    ok = np.abs(p[:, 0] + .5) < 6 + .62 * (p[:, 1] + 10)
    p, w, q, c = p[ok], w[ok], q[ok], c[ok]
    leaves = P.Copies(lambda r: P.Mesh(lv, lf, normals=unit(np.concatenate([lv[:, :2] * .5, 0 * lv[:, :1] + 1], 1)), double_sided=True, material=hair(sun, tuple(r.tint), .5, 1.6, .2)),
                      P.Rows(place=p, turn=P.turn(z=w), size=q, tint=c.clip(0, 1)))
    tv, tf, tn = strand([(0, 0, -.1), (.02, 0, .4), (0, .02, .8)], np.array([.028, .02, .010]), (0, 0, 0), 7)
    wood = P.Copies(P.Mesh(tv, tf, normals="smooth", color="#5a4636", roughness=.95), P.Rows(place=np.array(trunks), size=np.array(highs)))
    hills = P.ParametricSurface(lambda u, v: (u, v, 8 + 26 * X.exp(-((v - 190) / 45) ** 2) * (.75 + .25 * X.sin(.021 * u + .8) + .12 * X.sin(.055 * u))), u_range=(-260, 260), v_range=(90, 260),
                                resolution=120, color="#5f8a45", lines=False, roughness=1)
    return P.Group(leaves, wood, hills)


# ---------------------------------------------------------------- dandelion clocks
def seed_mesh(rays, thick, dome=.20):
    """A seed: the grain at the foot, its beak, and the parachute; its axis is z, one unit long."""
    parts = [strand([(0, 0, 0), (0, 0, .08), (0, 0, .20)], np.array([.016, .046, .012]), (0, 0, .2), 5),
             strand([(0, 0, .18), (0, 0, .72)], np.array([.011, .009]), (0, 0, .2), 3)]
    dark = sum(len(q[0]) for q in parts)
    for k in range(rays):
        a, l = 2 * np.pi * k / rays + .1 * (k % 2), .44 + .06 * (k % 3)
        o = np.array([np.cos(a), np.sin(a), 0])
        parts.append(strand([(0, 0, .72), o * l * .55 + [0, 0, .72 + dome * .72], o * l + [0, 0, .72 + dome * (.95 + .1 * (k % 2))]], np.array([thick, thick, thick * .5]), (0, 0, .8), 3))
    v, f, n = joined(parts)
    c = np.where((np.arange(len(v)) < dark)[:, None], np.array([[.45, .34, .20]]), np.array([[1., .98, .94]]))
    return v, f, n, c


def ball(count):
    i = np.arange(count) + .5
    z, a = 1 - 2 * i / count, np.pi * (1 + 5 ** .5) * i
    r = np.sqrt(1 - z * z)
    return np.stack([r * np.cos(a), r * np.sin(a), z], -1)


def flight(r, t, start, burst, drag, rise):
    """Where a freed seed is: thrown out, then held by the air, then adrift."""
    age = X.maximum(t - r.rel, 0)
    gone = (1 - X.exp(-drag * age)) / drag
    late = X.smoothstep(.2, 1.8, age)
    wob = [late * r.wide * (X.sin(r.f1 * age + r.ph + 2.1 * k) + .5 * X.sin(1.7 * r.f1 * age + 1.3 * r.ph + k)) for k in range(3)]
    up = rise * r.lift * (1 - X.exp(-.9 * age)) - .10 * age * late
    return (start[0] + burst[0] * gone + wob[0] + r.breeze * age * late, start[1] + burst[1] * gone + wob[1], start[2] + burst[2] * gone + .6 * wob[2] + up), age


def breeze(x, y, burst, drag):
    """The air carries seeds to the right, but those that would then hang between him and the lens to the left."""
    ends, deep = x + burst[:, 0] / drag + .22 * 4.2, y + burst[:, 1] / drag
    return np.where((ends > -1.9) & (ends < 2.6) & (deep < .6), -.16, .22)


def adrift(r, age, way, tip=1.0):
    """How it points: outward on its clock, upright once it floats."""
    s = X.smoothstep(0, .7, age)
    lean = [.38 * X.sin(r.f1 * age * 1.3 + r.ph + 1.6 * k) for k in range(2)]
    return P.turn(z=(way[0] * (1 - s) + s * lean[0] * tip, way[1] * (1 - s) + s * lean[1] * tip, way[2] * (1 - s) + s))


def down(mesh, sun, shine=1.0):
    v, f, n, c = mesh
    return P.Mesh(v, f, normals=n, vertex_colors=c, material=P.ShaderMaterial("look.slang", "Down", lamps=list(sun), shine=shine))


def seeds(mesh, sun, rows, loose=2.4):
    """Seeds by rows; `loose` is how much brighter one is that floats alone in the sun than those packed on a clock."""
    return P.Copies(lambda r: down(mesh, sun, 1 + (loose - 1) * X.smoothstep(.05, .7, X.time() - r.rel)), rows)


def shrunk(r, small):
    """A seed looks large on its clock, where many lie together; alone it is drawn smaller."""
    s = X.smoothstep(0, .55, X.time() - r.rel)
    return r.full * (1 - (1 - small) * s)


def clocks(rng, sun, air, keep_off, eye, hero):
    """The clocks of the field; each empties as the wave gets to it."""
    n = 900
    x, y = rng.uniform(-13, 13, n), rng.uniform(-5, 24, n)
    ok = ~keep_off(x, y, .35) & (np.hypot(x - eye[0], y - eye[1]) > 3.0) & (np.hypot(x - hero[0], y - hero[1]) > 1.1) & (np.abs(x) < 5 + .55 * (y + 7))
    got = []
    for i in np.flatnonzero(ok):
        if all((x[i] - x[j]) ** 2 + (y[i] - y[j]) ** 2 > .8 for j in got):
            got.append(i)
    got = np.array(got[:150])
    x, y = x[got], y[got]
    k = len(x)
    z, h, ph, R = land(x, y), rng.uniform(.62, 1.0, k), rng.uniform(0, 6.3, k), rng.uniform(.13, .175, k)
    sv, sf, sn = strand([(0, 0, 0), (.02, 0, .5), (0, 0, 1)], np.array([.014, .012, .011]), (0, 0, .4), 6)
    stems = P.Copies(P.Mesh(sv, sf, normals="smooth", color="#8aa04a", roughness=.7), P.Rows(
        place=np.stack([x, y, z], -1), size=np.stack([np.ones(k), np.ones(k), h], -1), gx=x, gy=y, ph=ph, yaw=ph,
        turn=lambda r: bent(*air.lean(r.gx, r.gy, r.ph, X.time(), .55), r.yaw)))
    knobs = P.Copies(P.Sphere(radius=1, color="#d9cfa0", roughness=.8, resolution=(12, 12)), P.Rows(
        size=.18 * R, gx=x, gy=y, gz=z, h=h, ph=ph, place=lambda r: top(r.gx, r.gy, r.gz, r.h, *air.lean(r.gx, r.gy, r.ph, X.time(), .55))))
    per = np.where(y > 9, 13, 48)
    q = np.repeat(np.arange(k), per)
    w = unit(np.concatenate([ball(c) for c in per]) + rng.normal(0, .06, (len(q), 3)))
    m = len(q)
    rel = air.reaches(x, y)[q] + rng.uniform(0, .28, m) ** 1.2
    out = unit(np.stack([x - air.mouth[0], y - air.mouth[1]], -1))[q]
    burst = np.stack([out[:, 0] * rng.uniform(.4, 2.4, m), out[:, 1] * rng.uniform(.4, 2.4, m), rng.uniform(1.0, 4.2, m)], -1) + .9 * w

    def where(r, t):
        c = top(r.gx, r.gy, r.gz, r.h, *air.lean(r.gx, r.gy, r.sp, X.minimum(t, r.rel), .55))
        free, age = flight(r, t, c, r.burst, 1.5, 1.9)
        return free, age

    rows = P.Rows(gx=x[q], gy=y[q], gz=z[q], h=h[q], sp=ph[q], ph=rng.uniform(0, 6.3, m), way=w, rel=rel, burst=burst, f1=rng.uniform(.7, 1.7, m), wide=rng.uniform(.05, .22, m),
                  lift=rng.uniform(.25, 1.5, m), full=R[q] * rng.uniform(.92, 1.08, m) * np.where(y > 9, 1.15, 1)[q], size=lambda r: shrunk(r, .72),
                  breeze=breeze(x[q], y[q], burst, 1.5), place=lambda r: where(r, X.time())[0], turn=lambda r: adrift(r, X.maximum(X.time() - r.rel, 0), r.way))
    # and what lies loose in the grass goes up with the wave: the air fills from the front to the wood
    j = 1000
    gy = -5 + 17 * rng.random(j) ** 1.35
    gx = rng.uniform(-1, 1, j) * (4.5 + .5 * (gy + 6)) - .5
    go = (np.hypot(gx - eye[0], gy - eye[1]) > 2.4) & ~keep_off(gx, gy)
    gx, gy = gx[go], gy[go]
    j = len(gx)
    away = unit(np.stack([gx - air.mouth[0], gy - air.mouth[1]], -1))
    up = P.Rows(gx=gx, gy=gy, gz=land(gx, gy) + .05, ph=rng.uniform(0, 6.3, j), way=unit(rng.normal(size=(j, 3))), rel=air.reaches(gx, gy) + rng.uniform(0, .5, j),
                burst=np.stack([away[:, 0] * rng.uniform(.3, 2, j), away[:, 1] * rng.uniform(.3, 2, j), rng.uniform(2.5, 6.0, j)], -1), f1=rng.uniform(.7, 1.6, j), wide=rng.uniform(.06, .26, j),
                lift=rng.uniform(.2, 1.5, j), full=rng.uniform(.13, .19, j), size=lambda r: r.full * .8 * X.smoothstep(0, .25, X.time() - r.rel),
                breeze=np.where((gx > -2.8) & (gy < .6), -.16, .22), place=lambda r: flight(r, X.time(), (r.gx, r.gy, r.gz), r.burst, 1.5, 1.9)[0], turn=lambda r: adrift(r, X.maximum(X.time() - r.rel, 0), r.way))
    fine = seed_mesh(18, .0090)
    return P.Group(stems, knobs, seeds(fine, sun, rows), seeds(fine, sun, up))


def hero_clock(rng, sun, base, at, mouth, t0, nose, land_at, off):
    """The clock before the nose: `at` is where its middle is, a value. One seed leaves it early, at `off`, and is on the nose at `land_at`."""
    n = 190
    w = unit(ball(n) + rng.normal(0, .03, (n, 3)))
    held = at(t0)
    away = unit(np.array(held, float) - np.array(mouth, float))
    burst = away * rng.uniform(3.5, 13, (n, 1)) + w * rng.uniform(.8, 3.2, (n, 1)) + [0, 0, .9]
    rows = P.Rows(way=w, rel=t0 + .01 + .04 * rng.random(n) + .05 * (1 + (w @ away)) / 2, burst=burst, ph=rng.uniform(0, 6.3, n), f1=rng.uniform(.7, 1.6, n), wide=rng.uniform(.06, .25, n),
                  lift=rng.uniform(.1, 1.0, n), full=.235 * rng.uniform(.95, 1.05, n), size=lambda r: shrunk(r, .66), shown=(np.arange(n) != 41) * 1.0,
                  breeze=breeze(float(held[0]), float(held[1]), burst, 2.3), place=lambda r: flight(r, X.time(), at(X.minimum(X.time(), t0 + .02)), r.burst, 2.3, .8)[0], turn=lambda r: adrift(r, X.maximum(X.time() - r.rel, 0), r.way))
    c = at(X.time())
    stem = P.Curve3D(lambda u: (base[0] + (c[0] - base[0]) * u * u, base[1] + (c[1] - base[1]) * u * u, base[2] + (c[2] - base[2]) * u), t_range=(0, 1), thickness=.016, color="#8fae52", roughness=.6)
    return P.Group(stem, P.Sphere(radius=.045, color="#d9cfa0", roughness=.8).move_to(c), seeds(seed_mesh(26, .0055), sun, rows, 1.7))
