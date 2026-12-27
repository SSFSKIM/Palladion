"""python smoke.py SCENE CELL SECONDS NAME [key=value ...]: a scene of smoke by moments, its film and a sheet of it in ~/p3/out."""
import os, sys, time
import numpy as np
from card import Card, push
from view import film, sheet
G = 9.81
nz = lambda v: np.asarray(v, float) / np.linalg.norm(v)

# size m (x, y, z), where its low corner is, wind, source (middle, radius, disc height), its speed, stuff, heat K, for how long; the fastest that is awaited; how dense a unit is, 1/m
SCENES = {
    'chimney': dict(size=(20, 9, 15), low=(-4, -4.5, 0), wind=(3, 0, 0), src=(0, 0, 3.2), r=.55, disc=.15, v=(0, 0, 2.5), heat=70, fast=7, dense=5, until=99, eye=(6, -26, 5), at=(6, 0, 7), fov=36, sun=(-.6, -.35, .6), albedo=.93, ground=1),
    'heap': dict(size=(14, 14, 16), low=(-7, -7, 0), wind=(.5, 0, 0), src=(0, 0, 1.4), r=1.1, disc=0, v=(0, 0, 3), heat=1100, fast=16, dense=6, until=.5, eye=(0, -30, 4), at=(0, 0, 7), fov=34, sun=(-.7, -.3, .55), albedo=.75, ground=1, glow=.0, cool=.55),
    'thread': dict(size=(.36, .36, .9), low=(-.18, -.18, -.02), wind=(0, 0, 0), src=(0, 0, .01), r=.005, disc=.002, v=(0, 0, .12), heat=160, fast=.7, dense=260, until=99, eye=(0, -1.6, .5), at=(0, 0, .42), fov=32, sun=(.8, .5, .3), albedo=.98, ground=0, noise=.02),
    'ball': dict(size=(18, 9, 12), low=(-4, -4.5, 0), wind=(3, 0, 0), src=(0, 0, 1.2), r=.55, disc=.15, v=(0, 0, 2.5), heat=70, fast=7, dense=5, until=99, eye=(5, -22, 5), at=(5, 0, 4.5), fov=36, sun=(-.6, -.35, .6), albedo=.93, ground=1, ball=(3, 0, 4.2, 1.2)),
}


class Moments:
    """The flow and the stuff, dense, on one card."""
    def __init__(s, card, q, cell, noise=.25, les=.1, lat=.12, sponge=10, nu=1.5e-5):
        s.c, s.q, s.cell = card, q, cell; n = [int(np.ceil(a / cell / m)) * m for a, m in zip(q['size'], (8, 8, 4))]; s.n = n; N = int(np.prod(n)); s.N = N; B = lambda k, w=(): card.buffer(None, N * k, 'f4', w)
        s.m, s.s = [B(10), B(10)], [B(2), B(2)]; s.solid = card.buffer(None, N, 'u4'); s.flow = B(3); s.count = card.buffer(None, 8, 'u4'); s.rec = card.buffer(None, 512, 'u1'); s.k = {e: card.kernel('lbm', e) for e in ('flow', 'carry', 'place', 'rest')}
        s.steps = max(1, int(np.ceil(q['fast'] / lat / cell / 24))); s.dt = 1 / 24 / s.steps; s.each = max(1, int(.8 / lat)); s.lat = lambda v: np.asarray(v, float) * s.dt / cell; s.flip = s.b = 0; s.t = 0.; s.o = dict(noise=q.get('noise', noise), les=les, sponge=sponge, nu=nu)
        s.write(); s.groups = [(a + b - 1) // b for a, b in zip(n, (8, 8, 4))]; s.run('place', 1); card.go()
    def write(s):
        q, h, o = s.q, s.cell, s.o; at = lambda p: (np.asarray(p[:3], float) - q['low']) / h - .5; ball = s.ball() if hasattr(s, 'ball') else q.get('ball'); on = 1. if s.t < q['until'] else 0.
        b = (*at(ball), ball[3] / h) if ball else (0, 0, 0, 0)
        s.rec.put(np.frombuffer(push('7Q4I4f3ff4f4f4f4f4f4f', s.m[0].at, s.m[1].at, s.s[0].at, s.s[1].at, s.solid.at, s.flow.at, s.count.at, *s.n, o['sponge'], 1 / (.5 + 3 * o['nu'] * s.dt / h ** 2), G / 300 * s.dt ** 2 / h, 0, o['noise'], *s.lat(q['wind']), s.t * 10 * .55 / q['r'] * (1 if q['r'] > .1 else .05),
            *at(q['src']), q['r'] / h, *s.lat(q['v']), on, 1., q['heat'], 1. if q['disc'] else 0., q['disc'] / h, *b, 0, 0, 0, 0, q.get('cool', .8) ** (s.dt * s.each), 1., o['les'], q['ground']), np.uint8))
    def run(s, k, a=0):
        g = ((3 * s.N + 63) // 64,) if k == 'rest' else s.groups
        if k == 'rest' and g[0] > 65535: s.c.fill(s.flow); return
        s.c.run(s.k[k], g, push('Q4I2f', s.rec.at, s.flip, a, s.b, 0, 0, 0))
    def frame(s):
        s.write(); s.c.fill(s.count)
        for i in range(s.steps):
            s.run('flow'); s.flip ^= 1
            if (i + 1) % s.each == 0 or i + 1 == s.steps: s.run('carry'); s.b ^= 1; s.c.fill(s.flow)
        t = s.c.go(); s.t += 1 / 24; c = s.count.get(); return t, c[0] / 1e6 * s.cell / s.dt, int(c[3])
    def total(s): return float(s.s[s.b].get().reshape(-1, 2)[:, 0].astype(np.float64).sum()) * s.cell ** 3


class Look:
    def __init__(s, card, q, cell, n, size=(960, 540)):
        s.c, s.n = card, n; h = [(a + 1) // 2 for a in n]; s.h = h; m = int(np.prod(h)); s.L, s.K = card.buffer(None, m, 'f4'), card.buffer(None, m, 'f4'); s.w, s.hh = size; s.rgb = card.buffer(None, size[0] * size[1], 'u4'); s.rec = card.buffer(None, 512, 'u1'); s.k = [card.kernel('look', e) for e in ('light', 'draw')]; s.q, s.cell = q, cell
    def frame(s, stuff, ball=None):
        q = s.q; z = nz(np.subtract(q['at'], q['eye'])); x = nz(np.cross(z, (0, 0, 1))); y = np.cross(x, z); t = np.tan(np.radians(q['fov']) / 2); b = ball or q.get('ball') or (0, 0, 0, 0)
        s.rec.put(np.frombuffer(push('4Q4I3ff3ff3ff3ff3ff3ff3ff4f', stuff.at, s.L.at, s.K.at, s.rgb.at, *s.n, 0, *q['eye'], s.cell, *(x * t * s.w / s.hh), s.w, *(y * t), s.hh, *z, q['dense'], *nz(q['sun']), q['albedo'], *q['low'], q.get('glow', 0.), *b[:3], b[3], q['ground'], .8, 0, 0), np.uint8))
        s.c.run(s.k[0], [(a + 3) // 4 for a in s.h], push('Q4I', s.rec.at, 0, 0, 0, 0)); s.c.run(s.k[1], ((s.w + 7) // 8, (s.hh + 7) // 8), push('Q4I', s.rec.at, 0, 0, 0, 0)); s.c.go(); return s.rgb.get().view(np.uint8).reshape(s.hh, s.w, 4)[..., :3].copy()


if __name__ == '__main__':
    name, cell, seconds, out = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]), os.path.expanduser('~/p3/out/' + sys.argv[4]); o = {k: float(v) for k, v in (a.split('=') for a in sys.argv[5:])}
    q = dict(SCENES[name]); card = Card(); q.update({k: o.pop(k) for k in list(o) if k in q}); s = Moments(card, q, cell, **o); v = Look(card, q, cell, s.n); print(f'{name}: {s.n} = {s.N / 1e6:.1f} M cells, {s.steps} steps a frame, on {card.name}', flush=True)
    shots, spent, began, bad = [], 0., time.time(), 0
    for f in range(int(seconds * 24)):
        t, fast, bad = s.frame(); spent += t; shots.append(v.frame(s.s[s.b]))
        if f % 12 == 11: print(f'{(f + 1) / 24:5.2f} s: fastest {fast:.2f} m/s, {spent / (f + 1) * 1e3:.0f} ms of card a frame, numbers that are none {bad}', flush=True)
        if bad or time.time() - began > float(os.environ.get('P3_MOST', 95)): break
    print(f'stuff {s.total():.3f} m3; {spent / len(shots) * 24:.1f} s of card a second of film, {s.N * s.steps * len(shots) / spent / 1e9:.2f} G cells a second'); film(out + '.mp4', shots, 24); sheet(out + '.jpg', [shots[int(i)] for i in np.linspace(len(shots) / 12, len(shots) - 1, 9)], 3)
