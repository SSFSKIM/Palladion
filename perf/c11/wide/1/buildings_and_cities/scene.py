"""What's inside the Statue of Liberty? Her copper skin comes off plate by plate, and there stands an iron tower."""

import numpy as np
from scipy.interpolate import PchipInterpolator
from scipy.ndimage import gaussian_filter1d

import iron
import palladion as P
import sdf
import skin
import statue as S
from palladion import expr as X
from palladion.core import Light

LENGTH, FPS = 8.0, 60
FINE, COARSE = .095, .20                           # the grids her body is cut from, metres: its face, and its back
PLATE = 1.73                                      # how high a row of plates is, and about how wide a plate
OPEN, CLOSED_ABOVE = np.radians(112), 25.95       # how far round the front goes, and up to where


def rgb(h):
    return np.array([int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)])


def mixed(a, b, t):
    return a + (b - a) * np.clip(t, 0, 1)[:, None]


def patina(p, n, open_):
    """A century of weather on copper: pale where rain runs, dark in the folds."""
    x, y, z = p.T
    t = np.clip(open_, 0, 1) ** 1.2
    c = mixed(rgb("#0b2f2f"), rgb("#3f8673"), t * 1.6)
    c = mixed(c, rgb("#86bfa8"), (t - .60) * 1.5)
    big = sdf.wob(31, x, y, z, scale=5)
    run = sdf.wob(32, x * 2.2, y * 2.2, z * .20, scale=.8, octaves=3)
    c = c * (1 + .10 * big)[:, None]
    c = mixed(c, rgb("#23504a"), .50 * np.clip(run - .30, 0, 1) * 1.6)
    c = mixed(c, rgb("#a9d3c0"), .30 * np.clip(-run - .35, 0, 1) * 1.6)
    return np.clip(c, 0, 1)


def bare(p):
    """The back of it: brown copper."""
    x, y, z = p.T
    w = sdf.wob(41, x, y, z, scale=1.6, octaves=3)
    return np.clip(mixed(np.broadcast_to(rgb("#8f4a24"), (len(p), 3)), rgb("#4a2010"), .45 + .5 * w), 0, 1)


EDGE = rgb("#ffb27a")


ROWS = np.arange(0, CLOSED_ABOVE + .01, PLATE)
Z, PSI, APSI, LEFT, SLEEVE = 2, 7, 8, 9, 10               # what a point of her body carries beside place, normal, openness


def pieces(h):
    """Her body, cut from a grid of `h`, by name: plates `(angle, row)`, and what is kept."""
    p, t, n = S.net(S.body, (-9, -7, -.3), (9, 6.5, 34), h)
    o = sdf.openness(S.body, p, n)
    p, n, o = np.split(sdf.softened(p, t, n, o), [3, 6], axis=1)
    q = p.astype(np.float32)
    robe, sleeve, left = (sdf.batched(f, q) for f in (S.robe, S.sleeve, S.left_arm))
    psi = np.concatenate([S.around(q[i:i + 400_000])[0] for i in range(0, len(q), 400_000)])
    v = np.column_stack([p, n, o, psi, np.abs(psi), left - robe, sleeve - robe])
    out = {}
    floor = (v[t, Z].max(1) < .03) & (v[t, 5].mean(1) < -.7)
    v, t = skin.split(v, t[~floor], SLEEVE, 0)
    rest, of_sleeve = skin.side(v, t, SLEEVE, 0)
    v, rest = skin.split(v, rest, Z, ROWS[11])
    rest, below = skin.side(v, rest, Z, ROWS[11])
    v, rest = skin.split(v, rest, LEFT, 0)
    of_robe, of_left = skin.side(v, rest, LEFT, 0)
    of_robe = np.vstack([of_robe, below])
    out["shoulder"] = v, of_left
    out["sleeve"] = v, of_sleeve
    rng = np.random.default_rng(5)
    # the robe, row by row
    for z in ROWS[1:]:
        v, of_robe = skin.split(v, of_robe, Z, z)
    for i, z in enumerate(ROWS):
        above, _ = skin.side(v, of_robe, Z, z)
        if i + 1 == len(ROWS):
            out["collar"] = v, above
            break
        _, band = skin.side(v, above, Z, ROWS[i + 1])
        until = OPEN + np.radians(9) * (1 if i % 2 else -1) + np.radians(rng.uniform(-3, 3))
        w, band = skin.split(v, band, APSI, until)
        back, front = skin.side(w, band, APSI, until)
        out[f"back{i}"] = w, back
        count = 10 if z < 19 else 9
        lines = np.linspace(-until, until, count + 1) + np.r_[0, rng.uniform(-.045, .045, count - 1), 0]
        for a in lines[1:-1]:
            w, front = skin.split(w, front, PSI, a)
        for a, b in zip(lines, lines[1:]):
            up, _ = skin.side(w, front, PSI, a)
            _, one = skin.side(w, up, PSI, b)
            out[(a + b) / 2, i] = w, one
    return {k: skin.piece(*m) for k, m in out.items() if len(m[1])}


@P.cached
def her():
    """The pieces of the statue that stay, and the plates that go, each as points, triangles, normals and colours."""
    fine, coarse = pieces(FINE), pieces(COARSE)

    def coated(m, colour):
        v, f = m
        n = v[:, 3:6] / np.maximum(np.linalg.norm(v[:, 3:6], axis=1, keepdims=True), 1e-9)
        return v[:, :3], f, n, colour(v[:, :3], n, v[:, 6])

    stay, go, about = {}, [], []
    for key, m in fine.items():
        behind = coated(coarse[key], lambda p, n, o: bare(p)) if key in coarse else None
        thick = .30 if isinstance(key, str) else .16
        if isinstance(key, str) and key.startswith("back"):
            stay[key] = skin.sheet(coated(coarse[key], patina), behind, .07, EDGE)
            continue
        got = skin.sheet(coated(m, patina), behind, thick, EDGE)
        a, b, c = (m[0][m[1][:, k], :3] for k in range(3))
        area = np.linalg.norm(np.cross(b - a, c - a), axis=1)
        if isinstance(key, str) or area.sum() / 2 < 1.7 or key[1] > 10 and (key[0] > .72 or key[0] < -1.3):
            stay[str(key)] = got
            continue
        middle = ((a + b + c) / 3 * area[:, None]).sum(0) / area.sum()
        way = m[0][:, 3:6].mean(0)
        go.append((got[0] - middle, *got[1:]))
        about.append((*middle, *(way / np.linalg.norm(way)), *key))

    # the parts that are not robe; what of them is inside it is left out
    for name, f, lo, hi, h, reach in (("arm", S.right_arm, (-9, -4, 24), (-2, 3, 41), .10, (.2, .5, 1.0)),
                                      ("torch", S.torch, (-9, -4, 35), (-4, 1.5, 43), .085, (.1, .3, .7)),
                                      ("hand", S.left_hand, (2.5, -7, 16), (9.5, 0, 24), .07, (.1, .3, .6)),
                                      ("head", S.bust, (-3.5, -3.8, 26), (3.5, 3.5, 35), .042, (.12, .35, .9))):
        p, t, n = S.net(f, lo, hi, h)
        o = sdf.openness(f, p, n, reach)
        p, n, o = np.split(sdf.softened(p, t, n, o), [3, 6], axis=1)
        n, o = n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9), o[:, 0]
        if name in ("arm", "head"):
            hid = sdf.batched(lambda q: np.minimum(S.robe(q), S.sleeve(q)), p.astype(np.float32)) < -.12
            t = t[~hid[t].all(1)]
        c = patina(p, n, o)
        if name == "head":
            c[S.in_a_window(p)] = rgb("#1a1208")
        used, back = np.unique(t, return_inverse=True)
        stay[name] = p[used], back.reshape(-1, 3), n[used], c[used]
    p, t, n = S.net(S.flame, (-9, -4, 42), (-4, 1.5, 46.8), .075)
    o = sdf.openness(S.flame, p, n, (.1, .3, .6))
    return stay, go, np.array(about), (p, t, n, mixed(rgb("#8a4a0a"), rgb("#ffc04a"), o * 1.2))


@P.cached
def frame():
    rings = np.arange(PLATE / 2, 25, PLATE)
    return iron.tower(), iron.bars(rings, np.radians(np.arange(0, 360, 18) - 171.)), iron.arms(), *iron.stairs()


stay, go, about, flame = her()
tower, bars, arms, treads, rails, bands = frame()

scene = P.Scene(fps=FPS, look="film")
now = X.time()


def solid(mesh, **look):
    p, f, n, *c = mesh
    return P.Mesh(p, f, normals=n, **({"vertex_colors": c[0]} if c else {}), **look)


# ---------------------------------------------------------------- the light: a low sun from the left, a blue evening round it
sun = Light(kind="directional", color=(1.0, .66, .37), casts_shadows=True, angular_size=.02)
sun.translation = (-82, -42, 32)
sun.aim((0, 0, 0), illuminance=8.5)
rim = Light(kind="directional", color=(.50, .58, 1.0), casts_shadows=True)
rim.translation = (60, 60, 34)
rim.aim((0, 0, 0), illuminance=1.3)
sky = Light(kind="sky", color=(.36, .52, .95), horizon=(.85, .62, .60), ground=(.20, .22, .30), casts_shadows=False)
sky.illuminance = .60
dome = P.Sphere(radius=800, casts_shadows=False, material=P.ShaderMaterial(
    "look.slang", "Evening", zenith="#1c3768", high="#5f7db4", lilac="#a08bb4", rose="#d98f94", gold="#f0b184", haze="#8d8aa8",
    cloud="#ffc6a0", under="#a9708f", city="#38456b", sea="#1d3557", hour=now, values={"light": .95})).shift(8 * P.IN)
dome.node.double_sided = True

# ---------------------------------------------------------------- what stays
still = [solid(m, roughness=.68) for m in stay.values()]
green = dict(color="#7fb9a4", roughness=.68)
slab, border, letters, railing = S.fittings()
rays = [P.Mesh(*S.rays(), **green), solid(slab, color="#79b09c", roughness=.68), solid(border, **green),
        solid(letters, color="#1d4a43", roughness=.8), solid(railing, **green)]
fire = solid(flame, roughness=.32, metalness=.6)
fire.node.emission = (.34, .13, .01)
inside = [solid(tower, color="#a8957c", roughness=.6), solid(arms, color="#8f7c66", roughness=.6),
          solid(bars, color="#57463a", roughness=.6), solid(treads, color="#c79a68", roughness=.7),
          solid(rails, color="#3a2f28", roughness=.6), solid(bands, color="#ffcf7a", roughness=.5)]
inside[5].node.emission = (1.1, .56, .13)
stone = dict(color="#a8968a", roughness=.8)
block = [P.Box(w, w, h, bevel=.08, **stone).shift(z * P.OUT) for w, h, z in
         ((12.6, .5, -.25), (15.4, .5, -.75), (17.2, .9, -1.45), (15.6, .8, -2.3), (14.6, 14, -9.7), (15.6, 1.0, -8.6))]

# ---------------------------------------------------------------- the people, who climb while all this happens
who = np.random.default_rng(8)
count = 26
low = np.sort(np.linspace(.6, 22.5, count) + who.uniform(-.3, .3, count))
pace, tall = who.uniform(.8, 1.15, count), who.uniform(.92, 1.06, count)
tint = [("#e2453c", "#f2c230", "#f4f1e8", "#3b7ddd", "#26324a", "#e8803a")[k] for k in who.integers(0, 6, count)]


def climbers(aside, up, swings=0.0):
    """Where a part of each climber is: so far aside and up in his own axes, swinging as a leg does."""
    def turn(r):
        c, s, half = X.cos(.5 * r.angle), X.sin(.5 * r.angle), .25 * swings * X.sin(7.5 * r.pace * now + 2.4 * r.low)
        return c * X.sin(half), s * X.sin(half), s * X.cos(half), c * X.cos(half)

    return P.Rows(low=low, flight=np.arange(count) % 2, pace=pace, tint=tint, size=tall,
                  high=lambda r: r.low + .30 * r.pace * now,
                  angle=lambda r: 2 * P.PI * r.high / iron.TURN + P.PI * r.flight,
                  place=lambda r: (iron.AXIS[0] + (1.05 + aside) * X.cos(r.angle), iron.AXIS[1] + (1.05 + aside) * X.sin(r.angle), r.high + up * r.size),
                  turn=turn if swings else lambda r: P.quaternion(r.angle, P.OUT))


people = [P.Copies(lambda r: P.Cylinder(.21, .72, color=r.tint, roughness=.8), climbers(0, 1.16)),
          P.Copies(P.Sphere(radius=.155, color="#c98f6b", roughness=.7), climbers(0, 1.68)),
          *(P.Copies(P.Cylinder(.085, .84, color="#22293a", roughness=.8).shift(.42 * P.IN), climbers(.1 * s, .84, 1.1 * s)) for s in (-1, 1))]

# ---------------------------------------------------------------- the plates
rng = np.random.default_rng(11)
n = len(go)
place, way, psi, row = about[:, :3], about[:, 3:6].copy(), about[:, 6], about[:, 7]
left = np.where(psi > 0, 1.0, -1.0)
share = np.clip(1 - np.abs(psi) / OPEN, 0, 1)                             # 1 in front, 0 at the edge that stays
out = 10.4 + 17.5 * share
goal = np.column_stack([left * out, -4.5 - .010 * out**2 + rng.uniform(-.5, .5, n),
                        13 + (place[:, 2] - 13) * (1.08 + .012 * (out - 10)) + .20 * (out - 10) + rng.uniform(-.2, .2, n)])
far = np.hypot(place[:, 2] - 23.4, 4.9 * np.abs(psi)) / 26
start = .85 + 2.25 * np.clip(far, 0, 1.2) ** .85 + rng.uniform(-.10, .10, n)
long, late = rng.uniform(1.7, 2.1, n), rng.uniform(0, 6.28, n)
shown = np.where(rng.uniform(0, 1, n) < .13, np.pi, 0)                    # a few hang with their backs to us
turned = -psi - left * (2 * np.pi - shown) + rng.normal(0, .16, n)
axis = np.column_stack([rng.normal(0, .10, (n, 2)), np.ones(n)])
bulge = 3.2 + 4.0 * share + 1.5 * (row > 9)
beside = (psi > .15) & (row > 8)                                          # those next to the tablet come straight out, clear of it
way[beside], bulge[beside] = (0, -1, 0), 9.0


def flight(k):
    """Plate `k`, on its way from her side to its place in the air: it lifts off, swings out in front, turning once, and hangs."""
    gone = X.minimum(X.maximum((now - float(start[k])) / float(long[k]), 0), 1)
    eased = gone * gone * gone * (gone * (6 * gone - 15) + 10)
    lift = 1.1 * X.sin(X.minimum(gone * 2.2, 1) * P.PI / 2) * (1 - eased)
    away = [float(place[k, i]) + float(goal[k, i] - place[k, i]) * eased + float(way[k, i]) * lift for i in range(3)]
    away[1] = away[1] - float(bulge[k]) * X.sin(P.PI * X.sqrt(eased))
    away[2] = away[2] + .16 * X.sin(.9 * now + float(late[k])) * eased
    turn = (float(turned[k]) + .07 * X.sin(.7 * now + float(2 * late[k]))) * eased
    return solid(go[k], roughness=.62).rotate(turn, axis=axis[k], about_point=P.ORIGIN).shift(away)


flying = [flight(k) for k in range(n)]

# ---------------------------------------------------------------- the camera
def path(keys, soft=.28):
    t, v = zip(*keys)
    ts = np.linspace(0, LENGTH, int(LENGTH * FPS) + 1)
    return X.sampled(X.SampledTable(0, LENGTH, gaussian_filter1d(PchipInterpolator(t, v)(ts), soft * FPS, mode="nearest")), now)


view = scene.camera
view.set(look_at=(path([(0, -2.0), (1.2, -1.9), (3.4, -.6), (4.8, 0), (6.2, 0), (8, .5)]), 0.,
                  path([(0, 31.0), (1.2, 30.2), (3.2, 23.0), (4.8, 21.0), (6.2, 21.2), (8, 22.4)])),
         distance=path([(0, 42), (1.2, 43), (3.2, 82), (4.6, 105), (5.2, 104), (6.6, 78), (8, 53)]),
         azimuth=path([(0, -118), (1.2, -114), (3.2, -101), (5.0, -92), (8, -82)]) * P.DEGREES,
         elevation=path([(0, -15), (1.2, -13), (3.2, -5), (5.0, 0), (8, 3)]) * P.DEGREES, fov=29 * P.DEGREES)

scene.add(P.Mobject(sun), P.Mobject(sky), P.Mobject(rim), dome, *still, *rays, fire, *inside, *people, *block, *flying)
view.add_effects(P.ShaderEffect("look.slang", "Spill", radius=.5, amount=.35, above=.72),
                 P.ShaderEffect("look.slang", "Grade", corners=.38, contrast=.35, colour=1.12))
scene.wait(LENGTH)

if __name__ == "__main__":
    P.run(scene)
