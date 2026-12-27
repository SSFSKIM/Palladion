"""python ring.py [cell] [key=value ...]: what a closed ring of spinning air keeps, by moments; the same numbers as flow maps are asked for."""
import sys
import numpy as np
from card import Card
from smoke import Moments, SCENES


def ring(at, R=1., a=.15, G=5., pieces=256):
    """The air's speed at points (n, 3), by Biot and Savart from a ring in the plane z = 0; and how far each is from its line."""
    t = np.arange(pieces) * 2 * np.pi / pieces; p = R * np.stack([np.cos(t), np.sin(t), 0 * t], 1); dl = R * 2 * np.pi / pieces * np.stack([-np.sin(t), np.cos(t), 0 * t], 1); u = np.zeros_like(at)
    for q, d in zip(p, dl): r = at - q; u += np.cross(d, r) / (((r * r).sum(1) + a * a) ** 1.5)[:, None]
    return u * G / 4 / np.pi, np.hypot(np.hypot(at[:, 0], at[:, 1]) - R, at[:, 2])
def numbers(u, stuff, h, low):
    """u (z, y, x, 3), stuff (z, y, x): what is compared."""
    u = u.astype(np.float64); d = lambda f, axis: (np.roll(f, -1, axis) - np.roll(f, 1, axis)) / 2 / h
    w = np.stack([d(u[..., 2], 1) - d(u[..., 1], 0), d(u[..., 0], 0) - d(u[..., 2], 2), d(u[..., 1], 2) - d(u[..., 0], 1)], -1)[2:-2, 2:-2, 2:-2]; ny, nx = w.shape[1:3]
    z = low[2] + (np.arange(stuff.shape[0]) + .5) * h; k = stuff.sum((1, 2), dtype=np.float64)
    return dict(energy=.5 * (u * u).sum() * h ** 3, enstrophy=.5 * (w * w).sum() * h ** 3, round=.5 * (w[:, ny // 2 - 1, nx // 2:, 1] + w[:, ny // 2, nx // 2:, 1]).sum() * h * h, peak=np.sqrt((w * w).sum(-1)).max(), height=(k * z).sum() / k.sum(), stuff=k.sum() * h ** 3, squares=(stuff.astype(np.float64) ** 2).sum() * h ** 3)
RING = dict(size=(4, 4, 5), low=(-2, -2, -1), wind=(0, 0, 0), src=(0, 0, 0), r=.1, disc=0, v=(0, 0, 0), heat=0, fast=7, dense=5, until=-1, ground=0, cool=1, eye=(0, -9, 1), at=(0, 0, 1.4), fov=36, sun=(-.6, -.35, .6), albedo=.9)
def set_ring(s, h, low):
    nx, ny, nz = s.n; z, y, x = np.meshgrid(*(low[k] + (np.arange(n) + .5) * h for k, n in ((2, nz), (1, ny), (0, nx))), indexing='ij'); u, far = ring(np.stack([x, y, z], -1).reshape(-1, 3)); v = u * s.dt / h
    s.m[s.flip].put(np.concatenate([0 * v[:, :1], v, v * v, v[:, :1] * v[:, 1:2], v[:, :1] * v[:, 2:], v[:, 1:2] * v[:, 2:]], 1).astype('f4').ravel()); s.s[s.b].put(np.stack([far < .3, 0 * far], 1).astype('f4').ravel())
def look_at(s, h, low): nx, ny, nz = s.n; return numbers(s.m[s.flip].get().reshape(nz, ny, nx, 10)[..., 1:4] * h / s.dt, s.s[s.b].get().reshape(nz, ny, nx, 2)[..., 0], h, low)


if __name__ == '__main__':
    h = float(sys.argv[1]) if len(sys.argv) > 1 else .05; card = Card(); s = Moments(card, RING, h, **{'sponge': 4, 'nu': 0, **{k: float(v) for k, v in (a.split('=') for a in sys.argv[2:])}}); set_ring(s, h, RING['low']); spent = 0.
    for f in range(49):
        if f in (0, 12, 24, 48): print(f'{f / 24:4.1f} s: ' + ', '.join(f'{k} {v:.4g}' for k, v in look_at(s, h, RING['low']).items()), flush=True)
        if f < 48: spent += s.frame()[0]
    print(f'{s.n} cells, {s.steps} steps a frame, {spent / 2:.2f} s of card a second of film')
