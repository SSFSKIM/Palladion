"""The air of shot 4 as a formula: for one ray, the light that the air sends and the share of what lies behind that it lets through.
Single scattering in a shell (Rayleigh and haze) with the sun's own way through the air, plus an even share for light scattered more than once.
Lengths in Earth radii; the frame is the Earth's own: x to longitude 0, y to 90 E, z to the North Pole. numpy alone.

    light, through = air(eye, rays, sun, amount=1.)        # rays: (..., 3) of length 1; both answers (..., 3)

`TALL` makes the air that many times as high as it is, with its density divided by as much, so that the colours stay and the rim is seen."""
import numpy as np
TALL = 1.9
KM = 1 / 6371.
HR, HM, TOP = 8. * KM * TALL, 1.6 * KM * TALL, 1 + 72 * KM * TALL
BR = np.array([5.80e-3, 13.56e-3, 33.1e-3]) / KM / TALL        # Rayleigh, for each km, at 680, 550 and 440 nm
BM = np.array([4.0e-3] * 3) / KM / TALL; BME = BM * 1.11
OZ = np.array([.65e-3, 1.88e-3, .085e-3]) / KM / TALL          # ozone, centred 25 km up: what keeps the twilight blue
SUN = np.array([1., .97, .92])
_lut = None

def _dens(h):
    return np.exp(-h / HR), np.exp(-h / HM), np.maximum(0, 1 - np.abs(h - 25 * KM * TALL) / (15 * KM * TALL))

def sun_table(nh=64, nm=512, n=60):
    "sunlight left at height h under a sun whose cosine from the zenith is m: (nh, nm, 3)"
    global _lut
    if _lut is None:
        h = (np.linspace(0, 1, nh) ** 2 * (TOP - 1))[:, None]; m = np.linspace(-.35, 1, nm)[None]; r = 1 + h
        b = r * m; L = -b + np.sqrt(np.maximum(b * b - r * r + TOP * TOP, 0)); t = (np.arange(n) + .5) / n; tau = np.zeros((nh, nm, 3))
        for x in t:
            s = x * L; q = np.sqrt(r * r + s * s + 2 * r * m * s); a, c, o = _dens(np.maximum(q - 1, 0)); d = (L / n)[..., None]
            tau += d * (a[..., None] * BR + c[..., None] * BME + o[..., None] * OZ)
        low = np.sqrt(np.maximum(1 - m * m, 0)) * r; soft = .0045           # how near the sun's way passes to the ground, with the sun's own width
        see = np.where(m < 0, np.clip((low - 1) / soft + .5, 0, 1), 1.); _lut = np.exp(-np.minimum(tau, 60)) * see[..., None]
    return _lut

def sunlight(h, m):
    T = sun_table(); nh, nm, _ = T.shape
    x = np.sqrt(np.clip(h / (TOP - 1), 0, 1)) * (nh - 1); y = np.clip((m + .35) / 1.35, 0, 1) * (nm - 1)
    i = np.minimum(x.astype(np.int32), nh - 2); j = np.minimum(y.astype(np.int32), nm - 2); u = (x - i)[..., None].astype(np.float32); v = (y - j)[..., None].astype(np.float32); T = T.astype(np.float32)
    return (T[i, j] * (1 - v) + T[i, j + 1] * v) * (1 - u) + (T[i + 1, j] * (1 - v) + T[i + 1, j + 1] * v) * u

def air(eye, rays, sun, amount=1., n=14, power=3.14, more=.22):
    eye = np.asarray(eye, float); shape = rays.shape[:-1]; d = rays.reshape(-1, 3); light = np.zeros((len(d), 3), np.float32); thru = np.ones((len(d), 3), np.float32)
    b = d @ eye; c = eye @ eye; q = b * b - c + TOP * TOP; hit = (q > 0) & (-b + np.sqrt(np.maximum(q, 0)) > 0)
    if not hit.any(): return light.reshape(*shape, 3), thru.reshape(*shape, 3)
    D = d[hit]; b = b[hit]; s = np.sqrt(q[hit]); a0 = np.maximum(-b - s, 0); a1 = -b + s; g = b * b - c + 1; down = (g > 0) & (b < 0); a1 = np.where(down, -b - np.sqrt(np.maximum(g, 0)), a1)
    mid = np.where(down, a1, np.clip(-b, a0, a1)); mu = D @ sun; PR = 3 / (16 * np.pi) * (1 + mu * mu); gg = .76; PM = 3 / (8 * np.pi) * (1 - gg ** 2) * (1 + mu * mu) / ((2 + gg ** 2) * (1 + gg ** 2 - 2 * gg * mu) ** 1.5)
    out = np.zeros((len(D), 3)); tau = np.zeros((len(D), 3))
    # steps lie closer together near the lowest point of the ray (down rays: near the ground), where the air is dense
    e = np.linspace(0, 1, n + 1); near = 1 - (1 - e) ** 2; legs = [(a0, mid, near)] + [(mid, a1, 1 - near[::-1])]
    for u0, u1, w in legs:
        if not (u1 - u0 > 1e-9).any(): continue
        for k in range(n):
            t0, t1 = u0 + (u1 - u0) * w[k], u0 + (u1 - u0) * w[k + 1]; t = (t0 + t1) / 2; dt = np.maximum(t1 - t0, 0)[:, None]; p = eye + D * t[:, None]; r = np.linalg.norm(p, axis=1)
            a, m, o = _dens(np.maximum(r - 1, 0)); a, m, o = a[:, None], m[:, None], o[:, None]; ext = a * BR + m * BME + o * OZ; step = ext * dt; S = sunlight(np.maximum(r - 1, 0), (p @ sun) / r)
            mo = more * (1 + 2.4 * (1 - np.exp(-tau.mean(1, keepdims=True)))) / (4 * np.pi); src = S * (a * BR * (PR[:, None] + mo) + m * BM * (PM[:, None] + mo))
            out += np.exp(-tau) * src * (1 - np.exp(-step)) / np.maximum(ext, 1e-9); tau += step
    light[hit] = out * SUN * power * amount; thru[hit] = np.exp(-tau * amount)
    return light.reshape(*shape, 3), thru.reshape(*shape, 3)

def rays(cam_quat, fov_y, w, h, sub=(.5, .5), rows=None):
    "camera rays, one for each pixel; quaternion (w, x, y, z), looks along -z"
    w0, x, y, z = cam_quat; R = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w0), 2 * (x * z + y * w0)], [2 * (x * y + z * w0), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w0)], [2 * (x * z - y * w0), 2 * (y * z + x * w0), 1 - 2 * (x * x + y * y)]])
    t = np.tan(fov_y / 2); X = ((np.arange(w) + sub[0]) / w * 2 - 1) * t * w / h; Y = (1 - (np.arange(h) + sub[1]) / h * 2) * t
    if rows is not None: Y = Y[rows]
    d = np.stack(np.broadcast_arrays(X[None], Y[:, None], -1.), -1); d /= np.linalg.norm(d, axis=-1, keepdims=True); return d @ R.T

def daylight(m):
    "the colour and strength of all daylight on the ground, sun and sky together, balanced to white for a sun half way up: the sky gives back part of the blue"
    T = sunlight(np.zeros(np.shape(m)) + .0002, np.asarray(m, float)) ** .74; return T / sunlight(np.array([.0002]), np.array([.55])) ** .74 * .9
