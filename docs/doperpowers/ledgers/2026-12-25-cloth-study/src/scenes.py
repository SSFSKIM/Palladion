"""The study's scenes by name: scene(name, spacing) gives what Run and View take."""
import numpy as np
import mesh
def still(P): return lambda t: P
def scene(name, s, kind='free', **o):
    if name == 'flag':
        P, F = mesh.lattice(3, 2, s, kind); q = np.linspace(0, 3, 3001); h = .3 * np.sin(2.4 * q); at = lambda f: np.interp(P[:, 0], q, np.concatenate([[0], np.cumsum((f(h)[1:] + f(h)[:-1]) / 2)]) * (q[1] - q[0])); X = np.stack([at(np.cos), at(np.sin), P[:, 1] + 3], 1); r = dict(fabric='nylon', held=np.where(P[:, 0] < 1e-6)[0], wind=(7, 0, 0), gust=.3, gust_size=1.5, loss=.003); v = dict(eye=(5.6, -5.2, 2.6), at=(1.5, 0, 3.8), fov=30, reach=2.6)
    elif name == 'drape':
        P, F = mesh.lattice(1.8, 1.8, s, kind); X = np.stack([P[:, 0] - .9, P[:, 1] - .9, np.full(len(P), .80)], 1); a = .13; X[:, :2] = X[:, :2] @ np.array([[np.cos(a), np.sin(a)], [-np.sin(a), np.cos(a)]]); T = mesh.table(.5, .04, max(s, .02), .75); G = mesh.floor(4, max(4 * s, .1)); r = dict(fabric='linen', bodies=[(*T, still(T[0])), (*G, still(G[0]))]); v = dict(eye=(2.2, -2.6, 1.55), at=(0, 0, .42), fov=33, reach=1.6, color=(.80, .76, .66))
    elif name == 'disc':                      # the laboratories' drape test: 30 cm of cloth over 18
        P, F = mesh.lattice(.32, .32, s, kind); P = P - .16; P, F = mesh.cut(P, F, lambda c: np.linalg.norm(c, axis=1) < .15); X = np.stack([P[:, 0], P[:, 1], np.full(len(P), .204)], 1); T = mesh.table(.09, .01, max(s, .003), .2); r = dict(fabric='cotton', bodies=[(*T, still(T[0]))]); v = dict(eye=(.35, -.45, .5), at=(0, 0, .16), fov=33, reach=.3, line=.02)
    elif name in ('sleeve', 'crushed'):      # crushed: an elbow so sharp that the arm folds through itself, as skinned ones do, and leaves no room
        R, L = .045, .62; Z = np.linspace(-L / 2, L / 2, max(8, round(L / max(s, .008))) + 1); m = max(16, round(2 * np.pi * R / max(s, .008))); t = np.arange(m) * 2 * np.pi / m; A = np.stack([np.repeat(Z, m), np.tile(R * np.cos(t), len(Z)), np.tile(R * np.sin(t), len(Z))], 1); i = (np.arange(len(Z) - 1)[:, None] * m + np.arange(m)).ravel(); j = (np.arange(len(Z) - 1)[:, None] * m + (np.arange(m) + 1) % m).ravel(); B = np.concatenate([np.stack([i, i + m, j + m], 1), np.stack([i, j + m, j], 1)])[:, [0, 2, 1]]
        ramp = lambda t, a, b: (lambda q: q * q * q * (q * (q * 6 - 15) + 10))(np.clip((t - a) / (b - a), 0, 1))
        def bent(A, t):
            bend = np.radians(140) * (ramp(t, .5, 2) - ramp(t, 5.5, 7)); tw = np.radians(70) * (ramp(t, 2.5, 3.5) - ramp(t, 4, 5)); x = A[:, 0]; r_ = .075 if name == 'crushed' else .11; k = np.clip(x / r_, -1, 1); w = (.5 + .5 * np.sin(k * np.pi / 2)); th = bend * w; y, z = A[:, 1].copy(), A[:, 2].copy(); q = tw * np.clip(x / .25, 0, 1); y, z = y * np.cos(q) - z * np.sin(q), y * np.sin(q) + z * np.cos(q)
            g = np.linspace(-L / 2, L / 2, 801); gw = bend * (.5 + .5 * np.sin(np.clip(g / (.075 if name == 'crushed' else .11), -1, 1) * np.pi / 2)); cx, cz = np.cumsum(np.cos(gw)) * (g[1] - g[0]), np.cumsum(np.sin(gw)) * (g[1] - g[0]); cx -= np.interp(0, g, cx); cz -= np.interp(0, g, cz); px, pz = np.interp(x, g, cx), np.interp(x, g, cz); return np.stack([px - np.sin(th) * z, y, pz + np.cos(th) * z + 1], 1)
        W, H = 2 * np.pi * (R + .012), .46; P0, F0 = mesh.lattice(W, H, s, 'grid'); nx = np.unique(np.round(P0[:, 0], 9)).size; col = np.arange(len(P0)) % nx; keep = col < nx - 1; ix = np.where(keep, np.cumsum(keep) - 1, 0); ix[~keep] = ix[np.where(~keep)[0] - (nx - 1)]
        a = P0[:, 0] / (R + .012); X = np.stack([P0[:, 1] - H / 2, (R + .012) * np.cos(a), (R + .012) * np.sin(a) + 1], 1)[keep]; ends = np.where(X[:, 0] < 1e-6 - H / 2)[0]; hold = X[ends] - (0, 0, 1)      # held above the elbow, at its own distance from the arm; the cuff is free
        F = ix[F0]; P = P0; r = dict(fabric='cotton', held=(ends, np.arange(len(ends))), bodies=[(hold, np.zeros((0, 3), int), lambda t: bent(hold, t)), (A, B, lambda t: bent(A, t))], corners=(P0, F0), pattern_of=np.where(keep)[0], fold=(1,) if name == 'crushed' else ()); v = dict(eye=(.25, -1.25, 1.3), at=(.03, 0, 1.08), fov=30, reach=.5, line=.03, color=(.32, .42, .62)); r.update(o); return P0, F, X, r, v
    elif name == 'shirt':                     # the figure of the candle shot
        from figure import Figure, shirt
        g = Figure(); C, CF, F, X, of = shirt(g, s); r = dict(fabric=(.13, 2000, 1800, 90, 1.4e-5, 1.1e-5), bodies=[(q[0], f, g.pose(k)) for k, (q, f) in enumerate(g.parts)], corners=(C, CF), pattern_of=of, fold=((0, 1),), t0=g.first, calm=.3); v = dict(eye=(1.1, -2.1, 1.35), at=(.03, -.1, .98), fov=26, reach=.8, line=.05, color=(.66, .58, .46), other=(.62, .45, .36)); r.update(o); return C, F, X, r, v
    r.update(o); return P, F, X, r, v
