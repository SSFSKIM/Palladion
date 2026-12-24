"""Pictures of the layers for the eye, over solids traced in numpy: what authors build from stacked translucent discs and
shells today beside the same look from densities, and how layers meet one another.

    tools/env python3 spikes/round-layers/pictures.py OUTDIR [NAME...]
"""
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

import probe as P
from probe import ball, beam, halo, haze, pane, shaft, soft, spot, tube, unit

lin = lambda s: P.np.where((c := np.array([int(s[i:i + 2], 16) for i in (1, 3, 5)]) / 255) > .04045, ((c + .055) / 1.055)**2.4, c / 12.92)


# ---------------------------------------------------------------- solids: boxes, balls, rods, with one sun and small lamps
class World:
    def __init__(self, sun=None, sky=(.05, .06, .08), lamps=()):
        self.things, self.sun, self.sky, self.lamps = [], sun, np.asarray(sky, float), lamps  # sun: way to it, light; lamp: place, light

    def box(self, lo, hi, colour, pattern=None, glow=0.):
        self.things.append(("box", np.array(lo, float), np.array(hi, float), np.asarray(colour, float), pattern, glow))

    def ball(self, c, r, colour, glow=0., gloss=0.):
        self.things.append(("ball", np.array(c, float), np.broadcast_to(np.asarray(r, float), 3), np.asarray(colour, float), gloss, glow))

    def rod(self, a, b, r, colour, glow=0.):
        self.things.append(("rod", np.array(a, float), np.array(b, float), np.asarray(colour, float), r, glow))

    def meet(self, o, d, near=1e-4, far=np.inf, any_=False):
        t, n, which = np.full(len(d), far), np.zeros_like(d), np.full(len(d), -1)
        with np.errstate(all="ignore"):
            for k, (kind, p, q, _, extra, glow) in enumerate(self.things):
                if any_ and glow:
                    continue
                if kind == "box":
                    i = 1 / d
                    a, b = (p - o) * i, (q - o) * i
                    lo, hi = np.minimum(a, b), np.maximum(a, b)
                    s0, s1 = lo.max(1), hi.min(1)
                    s = np.where(s0 > near, s0, s1)
                    ok = (s1 > s0) & (s > near) & (s < t)
                    if ok.any() and not any_:
                        x = o[ok] + s[ok, None] * d[ok] if o.ndim == 2 else o + s[ok, None] * d[ok]
                        u = (x - (p + q) / 2) / ((q - p) / 2)
                        axis = np.abs(u).argmax(1)
                        m = np.zeros_like(x)
                        m[np.arange(len(x)), axis] = np.sign(u[np.arange(len(x)), axis])
                        n[ok] = m
                elif kind == "ball":
                    e, v = (o - p) / q, d / q
                    a, b, c = (v * v).sum(1), (v * e).sum(-1), (e * e).sum(-1) - 1
                    D = b * b - a * c
                    r = np.sqrt(np.maximum(D, 0))
                    s = (-b - r) / a
                    s = np.where(s > near, s, (-b + r) / a)
                    ok = (D > 0) & (s > near) & (s < t)
                    if ok.any() and not any_:
                        n[ok] = ((e[ok] if e.ndim == 2 else e) + s[ok, None] * v[ok]) / q
                else:
                    h = np.linalg.norm(q - p)
                    w = (q - p) / h
                    e, z = o - p, d @ w
                    ez = e @ w
                    v = d - z[:, None] * w
                    e = e - (ez[:, None] if np.ndim(ez) else ez) * w
                    a, b, c = (v * v).sum(1), (v * e).sum(-1), (e * e).sum(-1) - extra**2
                    D = b * b - a * c
                    s = (-b - np.sqrt(np.maximum(D, 0))) / a
                    at = ez + s * z
                    ok = (D > 0) & (s > near) & (s < t) & (at > 0) & (at < h)
                    if ok.any() and not any_:
                        n[ok] = (e[ok] if e.ndim == 2 else e) + s[ok, None] * v[ok]
                t, which = np.where(ok, s, t), np.where(ok, k, which)
        if any_:
            return which >= 0
        return t, n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12), which

    def shade(self, eye, d):
        t, n, which = self.meet(eye, d)
        out = np.zeros((len(d), 3))
        hit = which >= 0
        x = eye + np.where(hit, t, 0)[:, None] * d
        n = np.where(((n * d).sum(1) > 0)[:, None], -n, n)
        v = -d / np.linalg.norm(d, axis=1, keepdims=True)
        colour, glow, gloss = np.zeros((len(d), 3)), np.zeros(len(d)), np.zeros(len(d))
        for k, (kind, p, q, c, extra, g) in enumerate(self.things):
            m = which == k
            if m.any():
                colour[m] = extra(x[m], c) if kind == "box" and extra else c
                glow[m] = g
                gloss[m] = extra if kind == "ball" else 0
        out[hit] = colour[hit] * self.sky * (.75 + .25 * n[hit, 2:3])
        start = x + 1e-3 * n

        def light(to, far, power):
            nonlocal out
            nl = (n * to).sum(1)
            see = hit & (nl > 0) & (glow == 0)
            if see.any():
                dark = self.meet(start[see], to[see], far=far[see], any_=True)
                h = to[see] + v[see]
                h /= np.linalg.norm(h, axis=1, keepdims=True)
                spec = gloss[see] * np.maximum((n[see] * h).sum(1), 0)**60 * 3
                out[see] += np.where(dark, 0, nl[see])[:, None] * power[see] * (colour[see] / np.pi + spec[:, None])

        if self.sun:
            light(np.broadcast_to(unit(self.sun[0]), d.shape), np.full(len(d), 1e9), np.broadcast_to(np.asarray(self.sun[1], float), d.shape))
        for at, power in self.lamps:
            to = np.asarray(at, float) - x
            r = np.linalg.norm(to, axis=1)
            light(to / r[:, None], r - .02, np.asarray(power, float) / (r * r)[:, None])
        out = np.where((glow > 0)[:, None], colour * glow[:, None], out)
        return np.where(hit, t, 1e9), out


def _rows(job):
    world, eye, d = job
    return world.shade(eye, d.reshape(-1, 3))


def solid_picture(world, cam, w, h):
    d = cam.rays(w, h)
    with ProcessPoolExecutor(12) as pool:
        got = list(pool.map(_rows, [(world, cam.eye, part) for part in np.array_split(d, 48)]))
    return np.concatenate([g[0] for g in got]).reshape(h, w), np.concatenate([g[1] for g in got]).reshape(h, w, 3)


def half(x):
    """Two by two pixels to one, in light."""
    x = np.where(x > .04045, ((x + .055) / 1.055)**2.4, x / 12.92)
    return P.encode((x[::2, ::2] + x[1::2, ::2] + x[::2, 1::2] + x[1::2, 1::2]) / 4)


class Studio:
    def __init__(self, out):
        self.out, self.batch, self.after = Path(out), P.Batch("pictures"), []
        self.out.mkdir(parents=True, exist_ok=True)

    def draw(self, name, cam, solid, layers, defines=None, moments=1, moves=None, background=(.01, .012, .02), far=200., every=False, w=1920, h=1080, twice=True, steps=1, **k):
        """One picture. `solid` as solid_picture gives it, at twice the size where `twice`."""
        W, H = (2 * w, 2 * h) if twice else (w, h)
        depth, colour = solid
        rec, rows = P.pack(layers, cam, moments, moves)
        if every:                                            # all in each tile's list, by depth
            order = sorted(range(len(layers)), key=lambda i: (layers[i].reach[0] - cam.eye) @ cam.f)
            tiles, lists = np.full(((H + 15) // 16, (W + 15) // 16), len(layers) << 24, "u4"), np.array(order, "u4")
        else:
            tiles, lists, _ = P.tile_lists(layers, cam, W, H, moves)
        if not len(lists):
            lists = np.zeros(1, "u4")
        n = name.replace("/", "_")
        b = self.batch
        files = [b.keep(f"{n}.{x}", y) for x, y in (("l", rec), ("r", rows), ("t", tiles), ("i", lists), ("s", P.solids(np.minimum(depth, 1e9), colour)))]
        out = b.dir / f"{n}.raw"
        b.add(n, P.kernel(**(defines or dict(P.FULL, LAMPS=1, **P.ASK2))), W, H, moments, files, cam, out=out, far=far, background=background, steps=steps, **k)
        self.after.append((name, out, W, H, twice))

    def finish(self):
        P.build_all()
        self.batch.run()
        for name, raw, W, H, twice in self.after:
            v = P.picture(raw, W, H)
            P.png(self.out / f"{name}.png", half(v) if twice else v)


# ---------------------------------------------------------------- the pictures
def molecule(studio):
    """forces: propane's electrons, as one soft density of eleven balls of one colour, and as today's thin skin."""
    A = 1.
    C = np.array([(-1.27, 0, -.28), (0, 0, .58), (1.27, 0, -.28)])
    H = np.array([(-2.16, 0, .37), (-1.30, .88, -.93), (-1.30, -.88, -.93), (0, .88, 1.23), (0, -.88, 1.23), (2.16, 0, .37), (1.30, .88, -.93), (1.30, -.88, -.93)])
    cam = P.Camera((1.2, -13, 2.6), (0, 0, .1), fov=28)
    world = World(sun=((-.5, -.7, .9), (3.4, 3.3, 3.1)), sky=(.35, .4, .5))
    for p in C:
        world.ball(p, .42, lin("#4f7dff"), gloss=.3)
    for p in H:
        world.ball(p, .27, lin("#fbf6ea"), gloss=.3)
    for i, j in ((0, 1), (1, 2)):
        world.rod(C[i], C[j], .115, lin("#93a4c8"))
    for k, p in enumerate(H):
        world.rod(C[(0, 0, 0, 1, 1, 2, 2, 2)[k]], p, .115, lin("#93a4c8"))
    solid = solid_picture(world, cam, 3840, 2160)
    blue = lin("#2c9dff")
    electrons = [soft(p, 2.35, blue * 1.2, .42) for p in C] + [soft(p, 1.75, blue * 1.2, .26) for p in H]
    studio.draw("molecule-density", cam, solid, electrons, defines=dict(P.FULL, LAMPS=1, **P.MIXED), background=lin("#0a1022"))
    skins = [ball(p, 1.85, blue, .14, .3) for p in C] + [ball(p, 1.35, blue, .14, .3) for p in H]
    studio.draw("molecule-glass-balls", cam, solid, skins, defines=dict(KIND=-1, MOST=16, DENSE=1, SLOTS=22, LAMPS=1, **P.ASK2), background=lin("#0a1022"))
    # drawn aside, moving: the electrons lean to one side within the shutter
    lean = [np.array([2.2, 0, 0])] * len(electrons)
    studio.draw("molecule-density-blurred", cam, solid, electrons, defines=dict(P.FULL, LAMPS=1, **P.MIXED), moments=8, moves=lean, background=lin("#0a1022"))


def wood(x, c):
    k = np.floor(x[:, 0] / .28)
    return c * (.82 + .3 * ((k * .618) % 1))[:, None]


def room(studio):
    """reading_room: a lamp's halo and its cone of light, the moon through a window's panes, a little dust in the air."""
    moon_way = unit((-.35, .72, .62))                         # to the moon, through the window in the far wall
    lamp = np.array([-1.35, 1.6, 1.33])
    second = np.array([2.1, 3.0, 1.33])
    warm = np.array([1., .62, .28])
    world = World(sun=(moon_way, np.array([.55, .75, 1.25]) * 2.6), sky=(.05, .058, .08), lamps=[(lamp + (0, 0, -.05), warm * 5), (second + (0, 0, -.05), warm * 5)])
    world.box((-6, -4, -.1), (6, 6, 0), lin("#6a452c"), wood)
    X, Z = [-1.0, -.0, 1.0, 2.0], [1.7, 2.75, 3.8]           # the window's bars
    wall = lin("#4c5058")
    world.box((-6, 6, 0), (X[0], 6.25, 6), wall)
    world.box((X[-1], 6, 0), (6, 6.25, 6), wall)
    world.box((X[0], 6, 0), (X[-1], 6.25, Z[0]), wall)
    world.box((X[0], 6, Z[-1]), (X[-1], 6.25, 6), wall)
    for x in X[1:-1]:
        world.box((x - .05, 6, Z[0]), (x + .05, 6.2, Z[-1]), lin("#2a2320"))
    world.box((X[0], 6, Z[1] - .05), (X[-1], 6.2, Z[1] + .05), lin("#2a2320"))
    world.box((-6.1, -4, 0), (-6, 6, 6), wall)
    world.box((6, -4, 0), (6.1, 6, 6), wall)
    world.box((-40, 30, -10), (40, 30.1, 40), (.035, .05, .10), glow=1.)
    for at, wide in ((lamp, 1.5), (second, 1.2)):
        x, y = at[:2]
        world.box((x - wide, y - .55, .70), (x + wide, y + .55, .76), lin("#7a4a2a"))
        for i in (-1, 1):
            for j in (-1, 1):
                world.box((x + i * (wide - .1) - .04, y + j * .45 - .04, 0), (x + i * (wide - .1) + .04, y + j * .45 + .04, .7), lin("#4a2c1a"))
        world.rod((x, y + .22, .76), (x, y + .22, 1.40), .018, lin("#b08a3a"))
        world.box((x - .10, y + .12, .76), (x + .10, y + .32, .785), lin("#b08a3a"))
        world.box((x - .23, y - .10, 1.40), (x + .23, y + .24, 1.47), (.05, .30, .15), glow=1.4)
        world.ball(at, (.12, .035, .035), warm, glow=9.)
        world.box((x - .75, y - .35, .76), (x - .35, y - .05, .80), lin("#e8dfc8"))
        world.box((x + .35, y - .25, .76), (x + .62, y + .1, .84), lin("#7c2f2a"))
        world.box((x + .37, y - .22, .84), (x + .60, y + .06, .90), lin("#2d4a6b"))
    cam = P.Camera((.35, -3.4, 1.75), (.35, 3, 1.55), fov=46)
    solid = solid_picture(world, cam, 3840, 2160)
    n = -moon_way
    panes = []
    for i in range(3):
        for j in range(2):
            mid = np.array([(X[i] + X[i + 1]) / 2, 6., (Z[j] + Z[j + 1]) / 2])
            panes.append(shaft(mid, ((X[i + 1] - X[i]) / 2 - .06, 0, 0), (0, 0, (Z[j + 1] - Z[j]) / 2 - .06), n * (mid[2] / -n[2]) * 1.25, np.array([.45, .65, 1.1]) * 1.3, .055, (.16, .16)))
    dust = haze(0, 2.5, (.03, .04, .07), .02)
    glows = []
    for at in (lamp, second):
        glows += [halo(at, 1.5, warm * 1.6, .16, .05), spot(at + (0, 0, .02), at + (0, 0, -.60), .85, warm * 1.5, .10, .12)]
    studio.draw("room-without", cam, solid, [], background=(.03, .04, .08))
    studio.draw("room-layers", cam, solid, panes + glows + [dust], background=(.03, .04, .08))
    # as authors build it: fourteen slices for the moon, one disc for a halo
    slices = []
    for s in panes:
        along = np.linalg.inv(s.A)[:, 2]
        u, v = np.linalg.inv(s.A)[:, 0], np.linalg.inv(s.A)[:, 1]
        for k in range(14):
            slices.append(pane(s.c + along * (k + .5) / 14, u, v, s.colour, 1 - np.exp(-s.thick * np.linalg.norm(along) / 14 * 1.6 * (1 - (k + .5) / 14))))
    discs = [pane(at + (0, -.1, 0), (r, 0, 0), (0, 0, r), warm * 1.6, .035, disc=True) for at in (lamp, second) for r in np.linspace(.15, 1.1, 8)]
    studio.draw("room-stacked", cam, solid, slices + discs, defines=dict(KIND=-1, MOST=64, DENSE=1, SLOTS=1, LAMPS=0, **P.INLIST), background=(.03, .04, .08))


def road(x, c):
    return np.where((np.abs(x[:, 0] - .4) < .07)[:, None] & (x[:, 1:2] % 3 < 1.6), .5, c)


def fields(x, c):
    return c * (.8 + .4 * ((np.floor(x[:, :1] * .8) + np.floor(x[:, 1:2] * .8)) % 2))


def squares(x, c):
    return c * (.7 + .6 * ((np.floor(x[:, :1]) + np.floor(x[:, 2:3])) % 2))


def street(studio):
    """hub_gear: a pool of light on a dark road; here lamps in mist, near and far."""
    warm = np.array([1., .70, .38])
    posts = [(-2.6, 4 + 9 * i, 4.2) for i in range(6)] + [(3.4, 8.5 + 9 * i, 4.2) for i in range(6)]
    world = World(sky=(.05, .06, .085), lamps=[((x, y, z - .16), warm * 34) for x, y, z in posts[:3] + posts[6:9]])
    world.box((-60, -20, -.1), (60, 200, 0), (.05, .055, .065), road)
    for i, (x, y, z) in enumerate(posts):
        out = -.55 if x < 0 else .55
        world.rod((x + out, y, 0), (x + out, y, z + .1), .06, (.05, .05, .06))
        world.box((min(x, x + out) - .05, y - .04, z + .07), (max(x, x + out) + .05, y + .04, z + .13), (.05, .05, .06))
        world.box((x - .22, y - .12, z), (x + .22, y + .12, z + .07), (.05, .05, .06))
        world.ball((x, y, z - .05), (.16, .08, .05), warm, glow=16)
    for x, y, h in ((-7.5, 10, 5), (-8.5, 22, 7), (8.5, 14, 6), (9.5, 30, 9), (-9.5, 42, 10)):
        world.box((x - 1.8, y - 3, 0), (x + 1.8, y + 3, h), (.09, .09, .11))
    world.ball((1.6, 6.5, .55), .55, (.5, .08, .06), gloss=.6)
    cam = P.Camera((.2, -4.5, 1.7), (.35, 12, 2.0), fov=42)
    solid = solid_picture(world, cam, 3840, 2160)
    lights = []
    for x, y, z in posts:
        lights += [halo((x, y, z - .05), 2.4, warm * 2.2, .20, .05), spot((x, y, z + .02), (x, y, 0), 2.1, warm * 1.3, .13, .04)]
    mist = haze(0, 1.0, (.045, .055, .08), .05)
    studio.draw("street-without", cam, solid, [], background=(.008, .011, .02))
    studio.draw("street-layers", cam, solid, lights + [mist], background=(.008, .011, .02), far=300.)


def clouds(studio):
    """A cloud of 34 soft balls under a sun: each asks how much of all the others lies towards it. A glass ball and a pane in it."""
    parts = P.cloud_parts()
    world = World(sun=((-.55, -.35, .8), (4.2, 4., 3.7)), sky=(.42, .5, .65))
    world.box((-60, -30, -.6), (60, 120, -.5), (.16, .24, .10), fields)
    for x, y, h in ((-3.4, 3, 1.5), (3.3, 2.0, 2.2), (.4, 4, 1.2)):
        world.box((x - .35, y - .35, -.5), (x + .35, y + .35, h), (.55, .5, .42))
    cam = P.Camera((0, -9.5, 1.7), (0, 0, 1.55), fov=36)
    solid = solid_picture(world, cam, 3840, 2160)
    sun = dict(dirs=[unit((-.55, -.35, .8)), (0, 0, 1), (0, 0, 1)], lamp=(1.75, 1.65, 1.5), sky=(.26, .33, .46))
    lit = dict(KIND=-1, MOST=40, DENSE=1, SLOTS=1, SCATTER=3, GROUP=1, LAMPS=1, **P.INLIST)
    studio.draw("cloud", cam, solid, parts, defines=lit, background=(.16, .28, .52), every=True, **sun)
    rough = []
    for l in parts:
        l.b, l.thick = 1.7, 4 * l.thick
        rough.append(l)
    eaten = dict(lit, DETAIL=5)
    studio.draw("cloud-eaten", cam, solid, rough, defines=eaten, background=(.16, .28, .52), every=True, **sun)
    for k in range(4):                                       # the camera goes round it: does the noise stay with the cloud?
        a = -.18 + .12 * k
        round_ = P.Camera((9.5 * np.sin(a), -9.5 * np.cos(a), 1.7), (0, 0, 1.55), fov=30)
        studio.draw(f"cloud-turned-{k}", round_, solid_picture(world, round_, 960, 540), rough, defines=eaten, background=(.16, .28, .52), every=True, w=960, h=540, twice=False, **sun)
    glass = [ball((-1.55, -1.0, 1.25), .8, (.2, .8, .9), .3, .12), pane((1.5, -.9, 1.5), (.8, .5, 0), (0, 0, .75), (.95, .4, .1), .4)]
    puffs = [soft((-.9, -.7, 1.0), (1.1, .8, .6), (.85, .88, .95), .85), soft((1.0, -.2, 1.3), (1.3, .9, .8), (.95, .75, .6), .8), haze(-.5, .7, (.45, .52, .62), .07)]
    studio.draw("cut-by-glass", cam, solid, puffs + glass, background=(.16, .28, .52), **sun)


def crossing(studio):
    """Two clouds pass through one another: by the depth of their middles, asked, and in small steps."""
    cam = P.Camera((0, -8, 0), (0, 0, 0), fov=30)
    w, h = 480, 270
    solid = (np.full((h, w), 1e9), np.zeros((h, w, 3)))
    for k, y in enumerate((-.6, -.05, .05, .6)):
        two = [soft((-.35, y, 0), (1.3, 1.1, 1.), (1.0, .28, .10), .93), soft((.35, -y, 0), (1.3, 1.1, 1.), (.08, .35, 1.0), .93)]
        for how, defines in (("sorted", dict(P.FULL, **P.INLIST)), ("asked", dict(P.FULL, **P.ASK2)), ("steps", dict(KIND=-1, MOST=64, FOLD=3))):
            studio.draw(f"crossing-{how}-{k}", cam, solid, two, defines=defines, w=w, h=h, twice=False, far=14., steps=3000)


def moving(studio):
    """A glow, a glass ball and a cone of light that fly within the shutter: eight moments, and 255."""
    cam = P.Camera((0, -10, 0), (0, 0, 0), fov=30)
    w, h = 960, 540
    world = World(sun=((-.5, -.7, .9), (2.2, 2.1, 2.)), sky=(.2, .23, .3))
    world.box((-20, 3, -20), (20, 3.2, 20), (.22, .23, .26), squares)
    solid = solid_picture(world, cam, w, h)
    things = [soft((-2.6, 0, .9), .9, (1.5, .7, .25), .8), ball((.3, 0, .9), .75, (.25, .75, .95), .35, .2), halo((3.1, 0, .9), 1.1, (1.2, 1.0, .6), .5, .06), spot((-3.6, 0, -.4), (-1.0, 0, -1.7), .7, (.5, .9, 1.4), .5, .05),
              tube((.2, 0, -1.6), (1.7, .4, -.6), .33, (.9, .5, .2), .35)]
    for speed in (.25, 1.0):
        moves = [np.array([speed, 0, .25 * speed])] * len(things)
        for m in (1, 8, 255):
            studio.draw(f"moving-{speed}-{m}", cam, solid, things, moments=m, moves=moves if m > 1 else None, w=w, h=h, twice=False)


ALL = dict(molecule=molecule, room=room, street=street, clouds=clouds, crossing=crossing, moving=moving)

if __name__ == "__main__":
    studio = Studio(sys.argv[1])
    for name in sys.argv[2:] or ALL:
        ALL[name](studio)
    studio.finish()
