"""shot4_paths.py: where the wind of one hour (ERA5, 10 m, 4 January 2018, 18 UTC, held still) carries thousands of specks, 24 places a second.
-> assets/s4/paths.npz: p (n, m, 3) directions, v (n, m) m/s, top (n, m) km of cloud below, born, life (s), kind. Run with venv4."""
import os, numpy as np
from scipy import ndimage as nd
O = os.path.expanduser("~/cin3d/assets/s4/"); W = np.load(O + "wind.npz"); U, V = [np.concatenate([a, a[:, :1]], 1) for a in (W["u"], W["v"])]; C = np.load(O + "cloud_top.npz"); rng = np.random.default_rng(7)
FAST = 34000.                      # times as fast as the air moved
TAIL, FPS = 1.35, 24
def at(F, p):
    lon = np.degrees(np.arctan2(p[:, 1], p[:, 0])) + 180; lat = 90 - np.degrees(np.arcsin(np.clip(p[:, 2], -1, 1))); return nd.map_coordinates(F, [lat * 4, lon * 4], order=1, mode="nearest")
def vel(p):
    u, v = at(U, p), at(V, p); e = np.stack([-p[:, 1], p[:, 0], 0 * u], 1); e /= np.maximum(np.linalg.norm(e, axis=1), 1e-9)[:, None]; n = np.cross(p, e); return (e * u[:, None] + n * v[:, None]) * FAST / 6.371e6, np.hypot(u, v)
def seeds(n, x0, x1, y0, y1):
    z = rng.uniform(np.sin(np.radians(y0)), np.sin(np.radians(y1)), n); lo = np.radians(rng.uniform(x0, x1, n)); c = np.sqrt(1 - z * z); return np.stack([c * np.cos(lo), c * np.sin(lo), z], 1)
near = seeds(26000, -100, 20, -12, 72); rest = seeds(9000, -180, 180, 0, 89); rest = rest[~((np.degrees(np.arctan2(rest[:, 1], rest[:, 0])) > -100) & (np.degrees(np.arctan2(rest[:, 1], rest[:, 0])) < 20) & (rest[:, 2] < np.sin(np.radians(72))))]
p = np.concatenate([near, rest]); n = len(p); life = rng.uniform(1.9, 4.4, n); born = np.where(np.arange(n) < len(near), rng.uniform(-4.2, 5.0, n), rng.uniform(-1.0, 5.0, n)); m = int((life.max() + .1) * FPS) + 2
# the speck's middle passes the seed, so that threads neither all start nor all end in the calms
q = p.copy(); back = life * .45
for k in range(24): v, _ = vel(q); r = vel(q - v * (back / 48)[:, None])[0]; q = q - r * (back / 24)[:, None]; q /= np.linalg.norm(q, axis=1)[:, None]
P, S = np.empty((n, m, 3), np.float32), np.empty((n, m), np.float32); h = 1 / FPS
for k in range(m):
    a, s = vel(q); P[:, k] = q; S[:, k] = s; b, _ = vel(q + a * h / 2); q = q + b * h; q /= np.linalg.norm(q, axis=1)[:, None]
lon = np.degrees(np.arctan2(P[..., 1], P[..., 0])); lat = np.degrees(np.arcsin(np.clip(P[..., 2], -1, 1))); T = C["all"].astype(np.float32); T = nd.maximum_filter(T, (5, 5)); H, L = T.shape
top = nd.map_coordinates(T, [(90 - lat) / 180 * H - .5, (lon + 180) / 360 * L - .5], order=1, mode="nearest"); top = nd.gaussian_filter1d(nd.maximum_filter1d(top, 15, axis=1), 6, axis=1)
np.savez(O + "paths.npz", p=P, v=S, top=top.astype(np.float16), born=born.astype(np.float32), life=life.astype(np.float32), tail=TAIL, luck=rng.uniform(0, 1, n).astype(np.float32)); print(P.shape, "speed", np.percentile(S, [5, 50, 95, 99.9]))
