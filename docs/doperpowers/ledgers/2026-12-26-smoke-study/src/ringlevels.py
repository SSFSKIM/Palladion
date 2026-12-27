"""python ringlevels.py [cell] [key=value]: the closed ring of ring.py, on bricks that come and go."""
import sys
import numpy as np
from card import Card
from levels import Levels, places
from ring import RING, ring, numbers
def cells(k): l = k >> 60; p = places(k)[:, None] * 8 + np.stack(np.meshgrid(range(8), range(8), range(8), indexing='ij'), -1)[..., ::-1].reshape(-1, 3); return p, l
def dense(s, q, h):
    n = [int(round(a / h)) for a in q['size']]; low = np.round(np.array(q['low']) / h).astype(int); u = np.zeros((*n[::-1], 3)); d = np.zeros(n[::-1]); p, l = cells(s.keys)
    for lev in range(s.top, s.first - 1, -1):
        i = np.flatnonzero(l == lev); m = s.m[s.flip[lev]].get().reshape(-1, 512, 10)[s.slots[i]]; at = p[i].reshape(-1, 3) << lev; v = m[..., 1:4].reshape(-1, 3) * s.h / s.dt; r = np.arange(1 << lev)
        for z in r:
            for y in r:
                for x in r: a = at + (x, y, z) - low; ok = ((a >= 0) & (a < n)).all(1); a = a[ok]; u[a[:, 2], a[:, 1], a[:, 0]] = v[ok]
    i = np.flatnonzero(l == 0); a = p[i].reshape(-1, 3) - low; ok = ((a >= 0) & (a < n)).all(1); a = a[ok]; d[a[:, 2], a[:, 1], a[:, 0]] = s.s[s.b].get().reshape(-1, 512, 2)[s.slots[i]][..., 0].ravel()[ok]
    return numbers(u, d, h, q['low'])
h = float(sys.argv[1]) if len(sys.argv) > 1 else .05; q = dict(RING, fast=6, src=(1, 0, 0), r=.3, v=(0, 0, 3)); card = Card()
class Ring(Levels):
    def turn(s):  # the first time: bricks where the ring lies
        if not len(s.keys):
            e = 8 * h; g = np.stack(np.meshgrid(*[np.arange(-8, 8)] * 3, indexing='ij'), -1).reshape(-1, 3); c = (g + .5) * e; near = np.hypot(np.hypot(c[:, 0], c[:, 1]) - 1, c[:, 2]) < .3 + .87 * e; f = s.first_ones = g[near]; from levels import key
            old = s.q; keep = s.most.get(); s.keys = np.sort(key(f, 0)); s.slots = np.arange(len(f)).astype('u4'); keep[:len(f)] = np.float32(1).view('u4'); s.most.put(keep); super().turn(); return
        super().turn()
s = Ring(card, dict(q, until=-1), h, pool=3000, nu=0, **{k: float(v) for k, v in (a.split('=') for a in sys.argv[2:])}); s.fast = 6.; s.pace(); s.rate = 1.
p, l = cells(s.keys); M = [np.zeros((s.pool, 512, 10), 'f4') for _ in '1']; S = np.zeros((s.pool, 512, 2), 'f4'); at = (p + .5) * (h * 2. ** l)[:, None, None]; u, far = ring(at.reshape(-1, 3)); v = (u * s.dt / s.h).reshape(-1, 512, 3); M[0][s.slots] = np.concatenate([0 * v[..., :1], v, v * v, v[..., :1] * v[..., 1:2], v[..., :1] * v[..., 2:], v[..., 1:2] * v[..., 2:]], -1); S[s.slots, :, 0] = (far.reshape(-1, 512) < .3) * (l == 0)[:, None]
for m in s.m: m.put(M[0].ravel())
s.s[s.b].put(S.ravel()); s.dt0 = s.dt; spent = 0.
for f in range(49):
    if f in (0, 12, 24, 48): print(f'{f / 24:4.1f} s: ' + ', '.join(f'{k} {v:.4g}' for k, v in dense(s, q, h).items()), s.n, s.steps, flush=True)
    if f < 48: spent += s.frame()[0]
print(f'{spent / 2:.2f} s of card a second of film')
