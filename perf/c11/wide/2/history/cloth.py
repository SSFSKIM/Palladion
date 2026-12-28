"""Cloth in the wind, solved in small steps: the General's cloak, a half circle of heavy wool hung from his shoulders, and the colours."""

import sculpt as S  # first: it says how many threads numpy may take
import numpy as np

FPS = 24


def drape(pattern, start, held, body, wind, *, heavy, slack=6e-5, seconds=8.5, before=2.6, steps=18, lick=1.0, seed=0.0):
    """A sheet whose points lie at `pattern` on the table and at `start` in the air; `held` of them stay. Its places, moment by moment."""
    rows, cols = pattern.shape[:2]
    p, flat = start.reshape(-1, 3).copy(), pattern.reshape(-1, 2)
    p += np.random.default_rng(2).normal(0, .002, p.shape)
    free = 1.0 - held.ravel()
    pins, v = start.reshape(-1, 3).copy(), np.zeros_like(p)
    n_ = np.arange(rows*cols).reshape(rows, cols)
    links = []

    def link(a, b, soft):
        a, b = a.ravel(), b.ravel()
        links.append((a, b, np.linalg.norm(flat[a] - flat[b], axis=1), free[a], free[b], soft/dt**2))
    dt = 1/FPS/steps
    for k in (0, 1):
        link(n_[k:-1:2], n_[k + 1::2], 0)
        link(n_[:, k:-1:2], n_[:, k + 1::2], 0)
        link(n_[k:-1:2, :-1], n_[k + 1::2, 1:], 2e-6)
        link(n_[k:-1:2, 1:], n_[k + 1::2, :-1], 2e-6)
        i, j = (np.arange(m - 2)[(np.arange(m - 2)//2) % 2 == k] for m in (rows, cols))       # bending: over one point
        link(n_[i], n_[i + 2], slack)
        link(n_[:, j], n_[:, j + 2], slack)
    wind, moments = np.array(wind, float), []
    for m in range(int(round((before + seconds)*FPS)) + 1):
        now = m/FPS + seed
        for _ in range(steps):
            now += dt
            grid = p.reshape(rows, cols, 3)
            n = np.cross(np.gradient(grid, axis=0), np.gradient(grid, axis=1)).reshape(-1, 3)
            n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
            gust = .86 + .34*np.sin(1.7*now + .4) + .2*np.sin(4.1*now + 1.9) + .13*np.sin(7.7*now)
            swirl = np.stack([.5*np.sin(5.2*now + 4.1*p[:, 0] + 3*p[:, 2]), 1.25*np.sin(3.9*now + 5.3*p[:, 0] + 2.2*p[:, 2]) + .5*np.sin(8.3*now + 9*p[:, 0]),
                              .6*np.sin(4.6*now + 4.6*p[:, 0] - 2*p[:, 2])], 1)*lick
            rel = wind*gust + swirl - v
            push = (rel*n).sum(1)
            a = np.clip(1.35/heavy*(np.abs(push)*push)[:, None]*n + .25/heavy*rel, -90, 90)
            a[:, 2] -= 9.81
            v = (v + dt*a*free[:, None])*(1 - .5*dt)
            q = p + dt*v
            q[free == 0] = pins[free == 0]
            for a_, b_, rest, wa, wb, soft in links:
                d = q[b_] - q[a_]
                long = np.sqrt((d*d).sum(1)) + 1e-12
                k = np.where(wa + wb > 0, (long - rest)/(long*(wa + wb + soft) + 1e-12), 0)[:, None]*d
                q[a_] += wa[:, None]*k
                q[b_] -= wb[:, None]*k
            for a_, b_, ra, rb in body:
                ab = b_ - a_
                t = np.clip((q - a_) @ ab/(ab @ ab), 0, 1)
                d = q - a_ - t[:, None]*ab
                far = np.sqrt((d*d).sum(1)) + 1e-9
                deep = (ra + (rb - ra)*t) - far
                hit = (deep > 0) & (free > 0)
                q[hit] += d[hit]*(deep[hit]/far[hit])[:, None]
                q[hit] -= .25*(q[hit] - p[hit])                                                # wool on wool
            v = (q - p)/dt
            p = q
        if m >= round(before*FPS):
            moments.append(p.astype(np.float32).copy())
    return np.array(moments), S.sheet(start)[1]


ROWS, COLS, NECK, HEM = 60, 76, .20, 1.36        # the half circle's two radii: what is gathered at the collar, and the hem


def cloak(j):
    """On the joints `j` of the General."""
    fan = np.linspace(-1, 1, COLS)*np.pi*.52
    r = NECK + (HEM - NECK)*np.linspace(0, 1, ROWS)
    pattern = np.stack([r[:, None]*np.cos(fan), r[:, None]*np.sin(fan)], -1)
    round_ = np.pi + np.linspace(-1, 1, COLS)*np.radians(128)                                   # round the neck, open in front
    collar = j["neck"] + np.array([-.02, 0, .012]) + np.stack([.108*np.cos(round_), .178*np.sin(round_),
                                                            .004 + .012*np.abs(np.sin(round_)) - .03*np.maximum(np.cos(round_), 0)], -1)
    s = (r - NECK)[:, None]
    out, fall = np.minimum(s, .22) + np.maximum(s - .22, 0)*.35, np.maximum(s - .16, 0)*.93
    start = collar + np.stack([out*np.cos(round_)*.9 - .1*s, out*np.sin(round_)*1.1, -fall + 0*round_], -1)
    held = np.zeros((ROWS, COLS))
    held[0] = 1
    down = np.array([0, 0, 1.])
    body = [(j["hips"], j["chest"], .175, .185), (j["chest"], j["neck"] - .06*down, .17, .12), (j["rs"], j["ls"], .108, .108),
            (j["rs"], j["re"], .104, .084), (j["re"], j["rh"], .078, .072), (j["ls"], j["le"], .104, .084), (j["le"], j["lh"], .078, .072),
            (j["hips"] - .01*down, j["hips"] - np.array([.03, 0, .36]), .185, .27), (j["rhip"], j["rk"], .12, .09), (j["rk"], j["ra"], .09, .07),
            (j["lhip"], j["lk"], .12, .09), (j["lk"], j["la"], .09, .07), (j["neck"], j["head"], .075, .1)]
    return drape(pattern, start, held, body, (-3.15, .55, .2), heavy=1.0)


FLY, HOIST = 1.62, 1.04


def colours():
    """The flag the army had that winter, thirteen stripes and the old union in the corner: its places from the pole at the origin, faces and colours."""
    rows, cols = 53, 82
    x, z = np.linspace(0, FLY, cols), np.linspace(0, -HOIST, rows)
    pattern = np.stack(np.meshgrid(z, x, indexing="ij"), -1)
    start = np.stack([-pattern[..., 1]*.93, .06*np.sin(5*pattern[..., 1]) + .02*pattern[..., 0], pattern[..., 0] - .32*pattern[..., 1]], -1)
    held = np.zeros((rows, cols))
    held[:, 0] = 1
    place, faces = drape(pattern, start, held, [], (-6.0, .6, .35), heavy=.52, slack=2e-5, lick=1.25, seed=3.3)
    red, white, blue = S.hexa("#8c1c1c"), S.hexa("#cfc6b2"), S.hexa("#16244a")
    c = np.zeros((rows, cols, 3))
    c[:] = np.where((np.minimum(np.arange(rows)*13//rows, 12) % 2 == 0)[:, None, None], red, white)
    high, wide = rows*7//13, int(cols*.40)
    v, u = np.mgrid[0:high, 0:wide]
    u, v = 2*u/(wide - 1) - 1, 2*v/(high - 1) - 1
    union = np.where((np.minimum(np.abs(u - v), np.abs(u + v)) < .17)[..., None], white, blue)
    union = np.where((np.minimum(np.abs(u)*1.15, np.abs(v)) < .30)[..., None], white, union)
    c[:high, :wide] = np.where((np.minimum(np.abs(u)*1.15, np.abs(v)) < .16)[..., None], red, union)
    return place, faces, c.reshape(-1, 3)
