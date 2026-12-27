"""Eight seconds from "Reliving the history of writing": five thousand years run back over a broken clay tablet, until it is
wet again, and the sign that was lost is written: a star.
"""

import math
from pathlib import Path
import sys

import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light
from scipy.spatial import ConvexHull

sys.path.insert(0, str(Path(__file__).resolve().parent))
import maps  # noqa: E402

LOOK = Path(__file__).parent / "clay.slang"
A, B, R, U, V = maps.A, maps.B, maps.R, maps.U, maps.V
D = P.DEGREES
SECONDS, FPS = 8, 60

# THE SHOT: 0 s a broken tablet in a cold light. From 1 s days fly back over it; the cracks close and the clay is wet, the broken
# place last. At 4.4 s the reed comes down; four strokes, one star. At 7 s it is lifted, and the sun lies on what it wrote.
MADE = {-1: 0, 1.2: 0, 3.95: 1, 9: 1}
HELD = X.floor(X.time()*FPS + .4)/FPS                  # the clay is one shape in each frame, or its blur would need a tablet for every step of it
STROKES = {4.2: 45, 4.78: 0, 5.36: -45, 5.98: -90}     # when the reed touches the clay, and which way it lies then


@P.cached
def tablet(width):
    return maps.tablet()


def suns():
    """Where the sun is at each frame, and how strong: whole days that go by backwards, the nights cut short; the last stands still."""
    t = np.arange(-FPS, (SECONDS + 1)*FPS + 1)/FPS
    gone = np.interp(t, [1.0, 1.3, 1.78, 2.38, 3.06, 3.62, 4.35, 9], [0, .25, 1.0, 2.0, 3.0, 3.50, 3.72, 3.78])
    k = 9
    gone = np.convolve(np.pad(gone, k, mode="edge"), np.hanning(2*k + 3)[1:-1]/np.hanning(2*k + 3).sum(), "valid")
    day, a = np.floor(gone), (gone - np.floor(gone))/.86
    a = np.where(a < 1, a, 1.0)*math.pi
    right, back = math.radians(-58), math.radians(50)
    e, n = np.array([math.cos(right), math.sin(right), 0]), np.array([math.cos(back), math.sin(back), 0])
    way = np.cos(a)[:, None]*e + np.sin(a)[:, None]*(.55*n + .84*np.array([0, 0, 1.0])) + .06*np.array([0, 0, 1.0])
    way /= np.linalg.norm(way, axis=1)[:, None]
    much = np.clip(np.sin(a)/.35, 0, 1)*np.clip((t - 1.0)/.3, 0, 1)
    return t, way, much


def reed_mesh(length=15.0):
    """A split reed: two flat sides that meet in the edge that writes, the round skin over them."""
    n = 34
    arc = np.linspace(math.radians(-53), math.radians(233), n)
    side = np.array([(0, 0), *((.30*math.cos(a), .42 + .30*math.sin(a)) for a in arc)])
    xs = np.r_[0, .02, np.linspace(.25, length, 70)]
    knot = 1 + .07*np.exp(-((xs - 5.6)/.16)**2) + .02*np.sin(xs*.9)
    rings = [np.c_[np.full(len(side), x), side*k] for x, k in zip(xs, knot)]
    m = len(side)
    v = np.concatenate([*rings, [[0, 0, .36]]])
    f = [(i*m + j, i*m + (j + 1) % m, (i + 1)*m + (j + 1) % m) for i in range(len(xs) - 1) for j in range(m)]
    f += [(i*m + j, (i + 1)*m + (j + 1) % m, (i + 1)*m + j) for i in range(len(xs) - 1) for j in range(m)]
    f += [(len(v) - 1, (j + 1) % m, j) for j in range(m)]
    v[:, 2] += .010*v[:, 0]**1.6*.35
    return v, np.array(f)[:, ::-1]


def table(t, values):
    return X.sampled(X.SampledTable(float(t[0]), float(t[-1]), [float(x) for x in values]), X.time())


def writing():
    """The reed's way, and what it leaves: (its point, the way it lies, how steep), (heads, pressed)."""
    sx, sy = maps.STAR
    deep, flat, back = maps.DEEP, 11, .98*maps.ARM
    first, last = min(STROKES), max(STROKES)
    place = {-1: (sx + 40, sy + 40, 60), first - 1.0: (sx + 40, sy + 40, 60), first - .62: (sx + 5, sy + 4, 5)}
    turn, steep, heads, pressed = {-1: 34, first - .7: 34}, {-1: 38, first - .3: 38}, [], []
    for t, a in STROKES.items():
        c, s = math.cos(a*D), math.sin(a*D)
        hx, hy = sx - back*c, sy - back*s
        place[t - .15] = (hx + .22*c, hy + .22*s, .42)
        place[t] = (hx, hy, .02)
        place[t + .10] = place[t + .30] = (hx, hy, -.88*deep)
        place[t + .43] = (hx + .5*c, hy + .5*s, .62)
        turn[t - .15] = turn[t + .33] = a
        steep[t + .05], steep[t + .27], steep[t + .46] = 34, flat, 34
        heads.append((hx, hy, c, s))
        pressed.append((P.stops({t: 0, t + .10: deep}, time=HELD), P.stops({t + .04: .3, t + .29: 2.12*maps.ARM}, time=HELD), 0.0, 0.0))
    place[last + .75] = (sx + 3.4, sy - 2.6, 1.7)
    place[last + 1.2] = (sx + 14, sy - 10, 5)
    turn[last + .8], steep[last + .8] = -40, 34
    return (P.stops(place), P.stops(turn), P.stops(steep)), heads, pressed


def frond(length=11, pairs=17, wide=.22):
    """A palm leaf, which nobody sees but by its shadow."""
    rng = np.random.default_rng(3)
    v, f = [], []
    def blade(a, b, wide):
        way = np.subtract(b, a)
        side = np.cross(way, (0, 0, 1.0))
        side *= wide/np.linalg.norm(side)
        mid, k = np.add(a, .4*way), len(v)
        v.extend([a, mid + side, b, mid - side])
        f.extend([(k, k + 1, k + 2), (k, k + 2, k + 3)])
    blade((0, 0, 0), (length, 0, -1.2), .09)
    for i in range(pairs):
        x = length*(.12 + .86*i/pairs)
        n = 3.6*math.sin(math.pi*(.12 + .8*i/pairs))**.7
        for s in (-1, 1):
            a = math.radians(52 - 24*i/pairs + rng.normal(0, 5))
            m = n*rng.uniform(.82, 1.05)
            blade((x, 0, -1.2*(x/length)**2), (x + m*math.cos(a), s*m*math.sin(a), -1.2*(x/length)**2 - .25*m), wide)
    return np.array(v, float), np.array(f)


def stone(seed, flat=1.0):
    """A crumb of broken clay, about 1 wide: a lump with flat breaks."""
    rng = np.random.default_rng(seed)
    p = rng.normal(size=(420, 3))
    p /= np.linalg.norm(p, axis=1)[:, None]
    faces = ConvexHull(p).simplices
    turned = np.einsum("ij,ij->i", np.cross(p[faces[:, 1]] - p[faces[:, 0]], p[faces[:, 2]] - p[faces[:, 0]]), p[faces[:, 0]]) < 0
    faces[turned] = faces[turned][:, ::-1]
    n = rng.normal(size=(13, 3))
    n /= np.linalg.norm(n, axis=1)[:, None]
    out = np.minimum(1, (rng.uniform(.55, .85, 13)/np.maximum(p @ n.T, .05)).min(1))
    p = p*out[:, None]*.52*np.array([1, .8, flat])
    return p, faces


def crumbs(old, count=190):
    """What broke out of it, strewn about; as the years run back each flies home."""
    rng = np.random.default_rng(12)
    size = np.clip(rng.lognormal(-2.2, .6, count), .05, .5)
    size[:9] = rng.uniform(.5, .85, 9)
    a, far = rng.uniform(0, math.tau, count), 1.9 + 5.5*rng.beta(1, 2.6, count)
    u, v = maps.STAR[0] + far*np.cos(a), maps.STAR[1] + far*np.sin(a)*.8
    z = []
    for x, y, s in zip(u, v, size):
        if abs(x) < A + .4 and abs(y) < B + .4:
            i, j = int((x + U)*maps.PX), int((y + V)*maps.PX)
            z.append(float(old[j, i]) - .0035*(x*x + 1.6*y*y) + .28*s)
        else:
            z.append(-1.7 + .28*s)
    b, r = rng.uniform(0, math.tau, count), 1.15*np.sqrt(rng.uniform(0, 1, count))
    home = np.c_[maps.STAR[0] + r*np.cos(b), maps.STAR[1] + r*np.sin(b), np.full(count, -.34)]
    axis = rng.normal(size=(count, 3))
    axis /= np.linalg.norm(axis, axis=1)[:, None]
    go = 1.35 + 1.5*rng.beta(1.6, 1.6, count)
    def gone(r):
        return X.smoothstep(0, 1, (X.time() - r.go)/(.55 + .05*r.far))
    def where(r):
        w = gone(r)
        lift = 4*w*(1 - w)*r.hop
        return (r.sx + (r.hx - r.sx)*w, r.sy + (r.hy - r.sy)*w, r.sz + (r.hz - r.sz)*w + lift - 1.1*X.smoothstep(3.0, 3.55, X.time()))
    rows = P.Rows(sx=u, sy=v, sz=np.array(z), hx=home[:, 0], hy=home[:, 1], hz=home[:, 2], go=go, far=far, hop=rng.uniform(.5, 1.6, count),
                  size=size, which=rng.integers(0, 4, count), spin=rng.uniform(2, 7, count), ax=axis[:, 0], ay=axis[:, 1], az=axis[:, 2],
                  start=rng.uniform(0, math.tau, count), shade=rng.uniform(0, 1, count), place=where,
                  turn=lambda r: P.turn(r.start + r.spin*gone(r), (r.ax, r.ay, r.az)))
    return P.Copies([P.Mesh(*stone(k, f), normals="smooth", crease=28*D, material=P.ShaderMaterial(LOOK, "Crumb", earth=c, dust="#b3a48e")) for k, f, c in ((1, .8, "#86735f"), (2, .5, "#a09080"), (3, .6, "#93816e"), (4, .9, "#7c6a58"))], rows)


def build():
    s = P.Scene(fps=FPS, background="#07080b")
    heights, looks = tablet(maps.W)
    made = P.stops(MADE, time=HELD)
    (point, turn, steep), heads, pressed = writing()
    low, high = (-U, -V), (U, V)

    face = P.ShaderField(LOOK, "Tablet", x=(-U, U), y=(-V, V), cells=(maps.W, maps.H), range=((-1.3, 0, 0, 0), (.3, 1, 1, .7)),
                         heights=heights.astype(np.float16), made=made, head=heads, pressed=pressed, low=low, high=high)

    def body(u, v):
        out_x, out_y = X.maximum(X.abs(u) - A, 0), X.maximum(X.abs(v) - B, 0)
        q = X.sqrt(out_x*out_x + out_y*out_y + 1e-8)
        a = X.minimum(q/R, 1.95)
        dx, dy = X.where(u > 0, 1, -1)*out_x/q, X.where(v > 0, 1, -1)*out_y/q
        side, up = X.sin(a), X.cos(a)
        h = face(u, v)[0] - .0035*(u*u + 1.6*v*v)
        return (X.clip(u, -A, A) + dx*side*(R + h), X.clip(v, -B, B) + dy*side*(R + h), up*(R + h) - R)

    t, way, much = suns()
    toward = tuple(table(t, way[:, k]) for k in range(3))
    aslant = P.stops({-1: (-.79, .47, .39), 1.6: (-.86, .36, .33)})
    # The grid is finest about the star: a step of 1 goes `bend` far there, and further the further out.
    (sx, sy), bend = maps.STAR, (3.2, 2.6, 1.6, 1.15)
    ends = [float(np.real(r[np.abs(r.imag) < 1e-9][0])) for r in (np.roots([c, 0, a, -(end - at)]) for a, c, end, at in (
        (bend[0], bend[2], -U, sx), (bend[1], bend[3], -V, sy), (bend[0], bend[2], U, sx), (bend[1], bend[3], V, sy)))]
    clay = P.ShaderMaterial(LOOK, "Clay", clay=face, looks=looks[::-1].copy(), low=low, high=high, star=maps.STAR, bend=bend, lamp=(*aslant, P.stops({1.2: 1, 1.6: 0})), sun=(*toward, P.stops({1.0: 0, 1.3: 1})), gloss=.35,
                            begin=(ends[0], ends[1]), end=(ends[2], ends[3]),
                            dry="#927e66", pale="#aa9880", dust="#bcab92", inside="#84705a", deep="#2f261d", wet="#5c5041", dark="#3e362c")
    slab = P.ParametricSurface(lambda s, t: body(sx + bend[0]*s + bend[2]*s**3, sy + bend[1]*t + bend[3]*t**3), u_range=(ends[0], ends[2]), v_range=(ends[1], ends[3]),
                               resolution=(1700, 1300), material=clay, lines=False)

    v, f = reed_mesh()
    reed = P.Mesh(v, f, normals="smooth", crease=35*D, material=P.ShaderMaterial(LOOK, "Reed", skin="#a87f45", sun="#dab877", pith="#d8c7a2", mud="#5c5041", wetTo=(.05, .5)))
    reed.rotate(-steep*D, axis=P.UP, about_point=P.ORIGIN).rotate(turn*D, axis=P.OUT, about_point=P.ORIGIN).shift(point)

    last = way[-FPS]                                                   # where the sun stays, and a palm before it
    leaves = [frond(pairs=24, wide=.27), frond(), frond()]
    aside = np.cross(last, (0, 0, 1.0))
    aside /= np.linalg.norm(aside)
    above = np.cross(aside, last)
    square = np.stack([aside, above, last])                            # their flat sides to the sun
    # Each leaf: how far off, where its stalk begins as the sun sees it, which way it lies; the first the wind brings over the star, and lifts at 6.4 s.
    palm, now = [], X.time()
    for k, (off, x, y, lies) in enumerate(((24, -5.2, -.9, P.stops({-1: -16, 5.9: -18, 6.3: -22, 7.05: 5, 9: 9})), (27, 9.5, 1.9, 196), (30, -9, -2.6, 6))):
        leaf = P.Mesh(leaves[k][0] @ square, leaves[k][1], color="#3d4a26", double_sided=True)
        leaf.rotate((lies + 1.6*X.sin(1.7*now + 2*k) + .8*X.sin(2.9*now + 5*k))*D, axis=tuple(last), about_point=P.ORIGIN)
        palm.append(leaf.shift(tuple(np.array([*maps.STAR, 0]) + off*last + x*aside + y*above)))

    day = P.stops({1.0: 0, 3.8: 1})
    ground = P.ParametricSurface(lambda u, v: (u, v, -1.7), u_range=(-60, 60), v_range=(-60, 60), resolution=2, lines=False,
                                 material=P.ShaderMaterial(LOOK, "Ground", cold="#0c0d10", warm="#40352a", shade="#231d17", day=day))

    height = table(t, way[:, 2])
    sun = P.Lamp(direction=toward, illuminance=table(t, much*(1 - .5*np.clip((way[:, 2] - .35)/.5, 0, 1)))*P.stops({2.6: 8.5, 4.2: 17}), color=P.interpolate_color("#ffb878", "#fff0dc", X.smoothstep(.05, .6, height)), angular_size=.012)
    lamp = P.Lamp(direction=aslant, illuminance=P.stops({.9: 15, 1.7: 0}), color="#cddcf6", angular_size=.05, exclude=palm)
    fill = Light(kind="fill", color=P.interpolate_color("#5a6f96", "#8fa6d0", day))
    fill.illuminance = P.stops({.9: .5, 2.2: .8})

    bounce = P.Lamp(direction=(-.5, -.8, .35), illuminance=P.stops({1.5: .25, 3.8: .8}), color="#e9d8c0", specular=0, casts_shadows=False)

    # The sky over the river, that wet clay mirrors.
    sky = P.Lamp((sx + 7, sy + 17, 15), size=(17, 9), aim=(sx, sy, 0), illuminance=P.stops({2.2: 0, 4: 2.0}), color="#dfe7f4", diffuse=.25, casts_shadows=False)

    far = P.stops({-1: 25, 0: 24, 4.2: 12.5, 10.5: 6.8}, ratio=True)
    lean = P.stops({-1: 43, 9: 36})*D
    s.camera.set(look_at=P.stops({-1: (.05, -1.0, 0), 0: (.05, -.95, 0), 4.2: (*maps.STAR, 0), 9: (*maps.STAR, 0)}), distance=far,
                 azimuth=P.stops({-1: -83, 0: -85, 5: -126, 10: -138})*D, elevation=lean, fov=27*D)
    lens = P.ShaderEffect(LOOK, "Lens", soft=.42/far, line=0.0, sharp=P.stops({0: .8, 4: .9, 8: 1.35}), most=.32)
    s.camera.add_effects(lens)
    s.camera.finish = "film"

    s.add(ground, slab, reed, crumbs(heights[..., 1]), *palm, sun, lamp, bounce, sky, P.Mobject(fill))
    s.wait(SECONDS)
    return s


if __name__ == "__main__":
    P.run(build())
