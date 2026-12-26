"""The sea of shots 1 and 5: a pure function of (material point, time), in numpy alone. Metres, Z up, the wind and the great wave go along +X.

    sea = Sea()                                    # the storm: Sea(calm=True) is the same water on a quiet morning: no great wave, Hs 0.5 m
    P = sea.at(ax, ay, t)                          # (n, 3): where the water that rests at (ax, ay) is at time t (seconds)
    z = sea.height(x, y, t)                        # the surface above a place in the world (a few steps of a fixed point)
    g = sea.sheet(cam, t, cols, rows, reach=)      # the part a camera sees, as a grid of points finest where the picture needs it:
                                                   #   dict(P (rows, cols, 3), V velocity m/s, foam 0..1, air 0..1 (milky water), thin 0..1 (light comes through), fine)
      cam = dict(at=, to=, focal=)
    foam needs a bake first (a minute, numpy+scipy):  venv/bin/python src/shot1_sea.py [calm]   -> sim/sea-<name>/
How: three square tiles of a wind spectrum by FFT (512 m, 96 m, 17 m; turned against each other so that no repeat shows) with choppy sideways
motion; over them one designed wave: a trochoid with a sharpened crest whose top is bent forward like a bent card. Everything (foam too) lives on
the water's own points, so the great wave stretches and gathers it by itself."""
import os, math, sys
import numpy as np
from concurrent.futures import ThreadPoolExecutor
HERE = os.path.dirname(os.path.abspath(__file__)); SIM = os.path.join(os.path.dirname(HERE), "sim")
F = np.float32

def sstep(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)

def vnoise(x, y, seed=0):
    "smooth value noise, -1..1, any arrays"
    r = np.random.default_rng(seed).uniform(-1, 1, (256, 256)).astype(F); xi, yi = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64); u, v = (x - xi).astype(F), (y - yi).astype(F)
    u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v); a, b, c, d = r[yi & 255, xi & 255], r[yi & 255, (xi + 1) & 255], r[(yi + 1) & 255, xi & 255], r[(yi + 1) & 255, (xi + 1) & 255]
    return (a + (b - a) * u) * (1 - v) + (c + (d - c) * u) * v
def fnoise(x, y, seed=0, oct=3, gain=.5):
    s, a, n = 0, 1., 0
    for i in range(oct): s = s + a * vnoise(x * 2 ** i, y * 2 ** i, seed + i); n += a; a *= gain
    return s / n

def along(y, t, seed=0, oct=2, gain=.5):
    "noise along a line, read slantwise through the lattice so that its bumps keep no even step"
    return fnoise(y * .797 + 3.3, y * .604 + t, seed, oct, gain)

def tap(T, u, v):
    "bilinear read of a square periodic tile (n, n) or (n, n, k); u, v in cells"
    n = T.shape[0]; ui, vi = np.floor(u), np.floor(v); fu, fv = (u - ui).astype(F), (v - vi).astype(F); ui = ui.astype(np.int64) % n; vi = vi.astype(np.int64) % n; u1 = (ui + 1) % n; v1 = (vi + 1) % n
    T = T.reshape(n * n, -1); a, b, c, d = vi * n + ui, vi * n + u1, v1 * n + ui, v1 * n + u1; fu, fv = fu[..., None], fv[..., None]
    r = (T[a] * (1 - fu) + T[b] * fu) * (1 - fv) + (T[c] * (1 - fu) + T[d] * fu) * fv
    return r[..., 0] if r.shape[-1] == 1 else r


class Band:
    "one tile of the wind sea: size L, n x n, wavelengths between lo and hi"
    def __init__(s, L, n, lo, hi, peak, alpha, spread, turn, chop, seed):
        s.L, s.n, s.turn, s.chop = L, n, turn, chop; k1 = 2 * np.pi * np.fft.fftfreq(n, L / n); kx, ky = np.meshgrid(k1, k1); k = np.hypot(kx, ky); k[0, 0] = 1
        kp = 2 * np.pi / peak; c = (kx * math.cos(-turn) + ky * math.sin(-turn)) / k                      # the wind is +X of the world
        D = np.where(c > 0, np.abs(c) ** (2 * spread), 0) * .92 + .035; D = D / (np.pi * .5)
        S = alpha / 2 * k ** -4. * np.exp(-1.25 * (kp / k) ** 2) * D; w = sstep(np.log(2 * np.pi / hi) - .15, np.log(2 * np.pi / hi) + .15, np.log(k)) * (1 - sstep(np.log(2 * np.pi / lo) - .15, np.log(2 * np.pi / lo) + .15, np.log(k))); S = S * w; S[0, 0] = 0
        g = np.random.default_rng(seed); z = (g.standard_normal((n, n)) + 1j * g.standard_normal((n, n))) / math.sqrt(2); s.h0 = z * np.sqrt(S * (2 * np.pi / L) ** 2 * .5) * n * n
        s.h1 = np.conj(np.roll(s.h0[::-1, ::-1], (1, 1), (0, 1))); s.w = np.sqrt(9.81 * k); s.ux, s.uy = kx / k, ky / k; s.kx, s.ky, s.k = kx, ky, k; s.memo = {}
    def spectrum(s, t): e = np.exp(1j * s.w * t); return s.h0 * np.conj(e) + s.h1 * e
    def tile(s, t):
        "(n, n, 3): sideways x, y (tile's axes) and height"
        if t in s.memo: return s.memo[t]
        H = s.spectrum(t); a = np.fft.ifft2(H + 1j * (1j * s.ux * H)); b = np.fft.ifft2(1j * s.uy * H).real
        T = np.stack([a.imag * s.chop, b * s.chop, a.real], -1).astype(F)
        if len(s.memo) > 6: s.memo.clear()
        s.memo[t] = T; return T
    def fold(s, t):
        "Jacobian of the sideways motion: below about .4 the surface folds over"
        H = s.spectrum(t) * s.chop; xx, yy, xy = (np.fft.ifft2(-q * H).real for q in (s.ux * s.kx, s.uy * s.ky, s.ux * s.ky)); return ((1 + xx) * (1 + yy) - xy * xy).astype(F)
    def cells(s, ax, ay): c, d = math.cos(s.turn), math.sin(s.turn); q = s.n / s.L; return (c * ax + d * ay) * q, (-d * ax + c * ay) * q
    def read(s, ax, ay, t):
        r = tap(s.tile(t), *s.cells(ax, ay)); c, d = math.cos(s.turn), math.sin(s.turn); return np.stack([c * r[..., 0] - d * r[..., 1], d * r[..., 0] + c * r[..., 1], r[..., 2]], -1)


class Giant:
    """the one great wave. `s` = metres of material ahead of the crest line (s > 0: the face the ship climbs)
    R, length: the trochoid; peak, width: the sharpened crest; bend: how far (radians) the top is bent forward, by place and time; top: metres of the crest that bend"""
    speed, x0, R, length, peak, width, top = 17., -182., 29., 350., 19., 30., 24.
    even = False
    def crest(g, t):
        "where the crest line is: it gathers way as it steepens (the first seconds slow, then it comes)"
        return g.x0 + (g.speed * t if g.even else g.speed * (t + .10 * (t - 4) * abs(t - 4) / 4 + .4))
    def wander(g, ay, t): return 16 * vnoise(ay / 170 + 3.1, ay * 0 + t * .03, 5) + 5 * vnoise(ay / 31 + 1.7, ay * 0 + t * .15, 6)
    def s(g, ax, ay, t): return ax - g.crest(t) - g.wander(ay, t) - .00020 * (ay - 40) ** 2 * (ay < 40)
    def m(g, ay, t):
        y = ay + 14 * vnoise(ay / 41, ay * 0 + t * .08, 13); return (1 + (.17 * sstep(2.5, 8.2, t) if not g.even else .1)) * (1 - .42 * sstep(20, 330, ay) - .16 * sstep(-90, -330, ay) + .10 * along(y / 60, t * .10, 11) + .07 * along(y / 21, t * .22, 12, 1) * (.4 + .9 * sstep(-.5, .6, along(y / 71, 0 * t, 14))))
    def bend(g, ay, t):
        grow = sstep(.5, 8.4, t); base = .22 + 1.02 * grow * np.exp(-((ay - 34 + 3 * t) / 62) ** 2) + .35 * grow * np.exp(-((ay + 150) / 80) ** 2) + .35 * grow * np.exp(-((ay - 170) / 60) ** 2)
        y = ay + 6 * vnoise(ay / 19, ay * 0 + t * .15, 24); p = sstep(-.35, .6, vnoise(y / 37 + 4, y * 0 + t * .12, 26))
        return base * (1 + .45 * along(y / 29, t * .22, 21) + p * .30 * along(y / 13, t * .45, 22, 1))
    def env(g, s): L = g.length; return 1 - .70 * sstep(.50 * L, .92 * L, s) - .5 * sstep(-.5 * L, -L, s)
    def shape(g, s, m):
        "before the bend: sideways, height"
        k = 2 * np.pi / g.length; e = g.env(s) * m; q = 1 / np.cosh(np.clip(s / g.width, -20, 20)) ** 2; x = -g.R * e * np.sin(k * s); z = g.R * e * np.cos(k * s) + g.peak * m * q; x = x - .30 * g.width * np.tanh(s / g.width) * m * q * 1.6; return x, z
    def unplace(g, x, ay, t):
        "the material x now standing over world x (before the bend): by a table, since near the crest many metres of water stand over one"
        if not hasattr(g, "_u"):
            u = np.concatenate([np.linspace(-2000, -300, 400, endpoint=False), np.linspace(-300, 400, 14001), np.linspace(400, 2000, 400)[1:]]); g._u = (u, np.linspace(.3, 1.6, 53), []); q = np.concatenate([np.linspace(-1500, -200, 1300, endpoint=False), np.linspace(-200, 300, 20001), np.linspace(300, 1500, 1200)[1:]]); g._q = q
            for m in g._u[1]: X = u + g.shape(u, m)[0]; g._u[2].append(np.interp(q, np.maximum.accumulate(X) + np.arange(len(u)) * 1e-9, u))
            g._u = (u, g._u[1], np.array(g._u[2], F))
        c0 = -g.s(np.zeros_like(ay), ay, t); m = g.m(ay, t); X = x - c0; q, T = g._q, g._u[2]; i = np.interp(X, q, np.arange(len(q))); j = np.clip((m - .3) / .025, 0, 51.999); i0, j0 = np.minimum(i.astype(np.int64), len(q) - 2), j.astype(np.int64); a, b = i - i0, j - j0
        return (T[j0, i0] * (1 - a) + T[j0, i0 + 1] * a) * (1 - b) + (T[j0 + 1, i0] * (1 - a) + T[j0 + 1, i0 + 1] * a) * b + c0
    def at(g, ax, ay, t):
        "displacement (x, z), the rest: s, chord (metres of water behind the point, level through the crest), h (0..1 up the bent top)"
        s = g.s(ax, ay, t); m = g.m(ay, t); dx, z = g.shape(s, m); X = s + dx; top = (g.R + g.peak) * m; zp = top - g.top * m; u = np.maximum(z - zp, 0); kap = np.maximum(g.bend(ay, t), 1e-3) / (g.top * m); an = kap * u
        xb = np.where(u > 0, X * np.cos(an) + (1 - np.cos(an)) / kap, X); zb = np.where(u > 0, zp + np.sin(an) / kap - X * np.sin(an), z)
        return xb - X + dx, zb, dict(s=s, m=m, h=u / (g.top * m), X=X, z0=z, top=top)
    def arc(g, s):
        "metres along the surface from the crest"
        if not hasattr(g, "_a"): u = np.linspace(-120, 120, 4801); x, z = g.shape(u, 1.); q = np.hypot(np.diff(u + x), np.diff(z)); q = np.concatenate([[0], np.cumsum(q)]); g._a = (u, q - np.interp(0, u, q))
        return np.interp(s, *g._a).astype(F)
    def chord(g, drop):
        "how wide the wave is `drop` metres below its crest"
        if not hasattr(g, "_c"):
            s = np.linspace(0, g.length * .4, 1200); x, z = g.shape(s, 1.); d = (g.R + g.peak) - z; g._c = (np.maximum.accumulate(d), 2 * (s + x))
        return np.interp(drop, *g._c)


class Sea:
    def __init__(s, calm=False, fine=True, giant=True, foam=True, pace=None, even=False, few=0):
        s.calm, s.name = calm, "calm" if calm else "storm"; s.pace = pace or (1. if calm else .78); s.giant = None if calm or not giant else Giant(); s.want_foam = foam; s.fine = fine
        if s.giant: s.giant.even = even
        s.few = few                                                                # > 0: only that many waves, and all smaller ones and the foam still, as a formula and pictures can give
        p, al, sp, ch = (26., .0045, 3., 1.0) if calm else (96., .030, 2., 1.45)
        s.bands = [Band(512., 1024, 7., 400., p, al, sp, .35, ch, 3), Band(96., 1024, .38, 7., p, al * 1.35, sp * .7, -.62, ch * .95, 4), Band(17., 1024, .05, .38, p, al * 1.9, sp * .5, 1.1, ch * .8, 5)]
        if few:
            b = s.bands[0]; q = np.sort(np.abs(b.h0).ravel())[-few]; keep = np.abs(b.h0) >= q; b.h0 = b.h0 * keep * 1.35; b.h1 = np.conj(np.roll(b.h0[::-1, ::-1], (1, 1), (0, 1)))
        s.ship = None                                                              # a function (x, y, t, z) -> dz, foam, of places in the world: the hull's own waves (shot1_ship)
        s._foam = {}; s.behind = None                                              # a function t -> y: where along the crest the water is surely thin (behind the ship, seen from the camera)
    def at(s, ax, ay, t, bands=3, full=False):
        ax, ay = np.asarray(ax, F), np.asarray(ay, F); P = np.zeros(ax.shape + (3,), F); w = t * s.pace; info = None
        if s.giant:
            dx, z, info = s.giant.at(ax, ay, t); P[..., 0] += dx; P[..., 2] += z
            q = 1 - .85 * sstep(.02, .5, info["h"])                                # on the thin top the wind sea is flattened a little
        else: q = 1.
        sm = s.bands[0].read(ax, ay, w)
        if s.giant and bands > 1:                                                  # the rising sheet is lumpy, torn in folds that climb with it
            h = info["h"]; on = h > .02
            if on.any(): S, y, k = s.giant.arc(info["s"][on]), ay[on], h[on] ** .7; a = fnoise(y / 7.3 + .3 * S / 7, S / 6.6 + t * .5, 301, 3, .5); c = fnoise(y / 2.3 + .4 * a, S / 2.3 + t * 1.1, 321, 3, .55); P[..., 0][on] += k * (1.7 * a + .42 * c); P[..., 1][on] += k * .3 * fnoise(y / 2.9, S / 2.5 - t * .8, 331, 2); P[..., 2][on] += k * (.7 * fnoise(y / 5.1 + 7, S / 5 - t * .6, 311, 3) + .2 * c)
        if s.few: w = 3.
        small = [b for n, b in enumerate(s.bands[1:]) if s.fine and bands > n + 1]; add = 0
        for b in small: add = add + b.read(ax, ay, w)
        if s.giant and small:                                                       # the small waves of the rising sheet are measured along it, or its stretch would pleat it like a curtain
            k = sstep(.01, .25, info["h"]); on = k > 0
            if on.any(): u = s.giant.arc(info["s"][on]) + 3. * t + 40; r = sum(b.read(u, ay[on], w) for b in small); kk = k[on][..., None]; add = np.array(add); add[on] = add[on] * (1 - kk) + kk * r * 1.6
        q = np.asarray(q)[..., None] if s.giant else 1.; P += sm * q + add; sm = sm + add; P[..., 0] += ax; P[..., 1] += ay
        white = 0
        if s.ship is not None: dz, white = s.ship(P[..., 0], P[..., 1], t, P[..., 2]); P[..., 2] += dz
        info = {**(info or {}), "white": white}
        return (P, info, sm) if full else P
    def rest(s, x, y, t, bands=1, it=14):
        "the material point now standing over (x, y)"
        ax, ay = np.array(x, F), np.array(y, F)
        for i in range(it): P = s.at(ax, ay, t, bands); ax = ax - .75 * (P[..., 0] - x); ay = ay - .75 * (P[..., 1] - y)
        return ax, ay
    def height(s, x, y, t, bands=1): return s.at(*s.rest(x, y, t, bands), t, bands)[..., 2]
    # -- foam
    def _load(s, i):
        if i not in s._foam:
            if len(s._foam) > 3: s._foam.clear()
            def soft(a, b, m): n = a.shape[0]; k = np.fft.fftfreq(n, b.L / n) * 2 * np.pi; return np.fft.irfft2(np.fft.rfft2(a) * np.exp(-.5 * m * m * (k[:, None] ** 2 + k[None, :n // 2 + 1] ** 2)), (n, n))
            s._foam[i] = []
            for k, b, m in (("a", s.bands[0], 2.6), ("b", s.bands[1], .8)): a = np.load(os.path.join(SIM, f"sea-{s.name}", f"{k}{i:04d}.npy")).astype(F) / 255; s._foam[i].append((.45 * a + 1.15 * soft(a, b, m)).astype(F))      # specks near each other become one patch, lone ones go
        return s._foam[i]
    def cover(s, ax, ay, t, small=.55):
        "how much of the surface is foam, before its threads are drawn"
        f = (3. if s.few else max(t, 0)) * 12; i = int(f); a = f - i; p, q = s._load(i), s._load(i + 1); r = 0
        for j, b in enumerate(s.bands[:2]): k = p[j].shape[0] / b.n; u, v = b.cells(ax, ay); r = r + (.95 if j == 0 else small) * tap(p[j] * (1 - a) + q[j] * a, u * k, v * k)
        return r
    def lace(s, ax, ay, long=1.35):
        if not hasattr(s, "_lace"): s._lace = np.load(os.path.join(SIM, "lace.npy")).astype(F) / 255
        n = s._lace.shape[0]; wx, wy = 1.6 * fnoise(ax / 11, ay / 11, 41), 1.6 * fnoise(ax / 11, ay / 11, 51); x, y = (ax + wx) / long, ay + wy
        return tap(s._lace, x / 40 * n, y / 40 * n), tap(s._lace, (x * .94 + y * .34 + 7) / 13 * n, (y * .94 - x * .34) / 13 * n)
    def foam(s, ax, ay, t, info, sm):
        "foam (threads and sheets), air (milky water round it)"
        c = s.cover(ax, ay, t, .55 * (1 - .9 * sstep(.02, .35, info["h"])) if s.giant else .55)
        if s.giant:
            g, g_ = info, s.giant; S, m = g["s"], g["m"]; w = np.maximum(S, 0)
            st = fnoise(ax / 95 + .3, ay / 6.5 + .05 * fnoise(ax / 25, ay / 25, 61), 60, 3) * (1 - .85 * sstep(.05, .5, g["h"])); c = c * (1.25 + .7 * st) + .70 * sstep(-.02, .42, st) * sstep(200, 40, S) * sstep(-140, -60, S) * (.45 + .9 * sstep(-.3, .4, fnoise(ax / 34, ay / 30, 63, 3)))      # wind streaks, up and down the face
            big = along(ay / 44, t * .10, 79, 2); tong = 3 + 30 * along(ay / 19, t * .16, 70, 4, .6) + 26 * big + 7 * sstep(2, 8, t); adv = fnoise(ay / 6.0 + .08 * g_.arc(S), (g_.arc(S) + 3 * t) / 6.5, 74, 5, .62)                                             # white water that spills from the crest
            c = c + .75 * sstep(0, 1, (tong - w) / 20 + .75 * adv) * (S > -200) * sstep(.55, .95, (g["z0"] + 25) / (g["top"] + 25)) + (.75 + .6 * adv) * np.exp(-((g_.arc(S) - .8) / (2.2 + 1.6 * along(ay / 8, t * .3, 83, 3))) ** 2) * sstep(.35, .7, g["h"]) + .85 * sstep(.86, 1., g["h"]) * sstep(-.12, .35, along(ay / 27, t * .13, 81, 4, .62)) * (1 + 1.2 * adv)
        if s.ship is not None: c = c + info["white"]
        L1, L2 = s.lace(ax, ay, 2.3 if s.giant else 1.35); L = .62 * L1 + .38 * L2
        if s.giant:                                                                # on the rising sheet the threads are measured along its surface (in the water's rest metres they would be drawn out into fur), and climb it
            k = sstep(.01, .22, info["h"]); on = k > 0
            if on.any(): a, b = s.lace(g_.arc(S[on]) + 3. * t + 100, ay[on], 1.15); L = np.array(L); L[on] = L[on] * (1 - k[on]) + k[on] * (.55 * a + .45 * b)
        c = np.clip(c, 0, 1.6)
        f = sstep(0., .5, c * 1.28 + L - 1.10) * sstep(.13 + (.18 * sstep(0, .3, info["h"]) if s.giant else 0), .50, c); return f * (1 - .5 * sstep(.75, .2, L) * sstep(.5, 1.2, c)), np.clip(sstep(.10, 1.1, c), 0, 1), c, L
    def thin(s, P, info, sm, ay, t):
        "0..1: how much light from behind comes through: by the water behind the point, level through its wave"
        h = sm[..., 2]; r = .30 * sstep(1.2, 4.2, h) if not s.calm else .5 * sstep(.15, .6, h)
        if s.giant:                                                                # thick and thin places of many sizes, and only some stretches of the crest are thin enough
            flute = fnoise(ay / 6.2 + .06 * info["s"], s.giant.arc(info["s"]) / 6 + .3 * t, 76, 5, .6) * 2.0; far = sstep(-.35, .45, along(ay / 38, t * .10, 77, 3)); far = np.maximum(.10 + .50 * far, np.exp(-((ay - (s.behind(t) if s.behind else 1e6)) / 27) ** 2)); d = np.maximum(info["top"] - info["z0"] - 1.1 * h, 0) + .25; r = np.maximum(r * .4, .13 * info["h"]) + np.exp(-s.giant.chord(d / info["m"]) / 10.5 * np.maximum(1 + .75 * flute, .15)) * (info["s"] > -60) * (.22 + .78 * far) * (1 - .72 * sstep(1., -5., s.giant.arc(info["s"])) * sstep(.6, 1.3, s.giant.bend(ay, t)))      # the sheet's outer side, seen over the lip, has the deep of the wave behind it
        return np.clip(r, 0, 1)
    # -- the sheet a camera sees
    def sheet(s, cam, t, cols, rows, near=2., reach=900., margin=1.10, dt=1 / 48, foam=True):
        at, to = np.asarray(cam["at"], float), np.asarray(cam["to"], float); d = (to - at)[:2]; yaw = math.atan2(d[1], d[0]); half = math.atan(18 / cam["focal"]) * margin
        an = yaw + np.arctan(np.linspace(-math.tan(half), math.tan(half), cols)); g = s.giant; n = 170 if g else 12; an1 = np.interp(np.linspace(0, cols - 1, n), np.arange(cols), an); r = np.tile(np.geomspace(near, reach, 2600), (n, 1)); px = cam["focal"] / 36 * 1920; pitch = math.atan2(to[2] - at[2], math.hypot(*d)) * px
        # Every column has its own rows, close together where its surface is tall in the picture. At the crest many metres of water stand over a hand's breadth, so the rows crowd there
        if g:
            X, Y = at[0] + np.cos(an1)[:, None] * r, at[1] + np.sin(an1)[:, None] * r; q = X + g.s(np.zeros_like(Y), Y, t); i = np.maximum(np.argmax(q < 0, 1), 1); j = np.arange(n); a, b = q[j, i - 1], q[j, i]; rc = r[j, i - 1] + (r[j, i] - r[j, i - 1]) * np.clip(a / np.maximum(a - b, 1e-9), 0, 1); e = np.concatenate([-np.geomspace(.002, 25, 1100)[::-1], np.geomspace(.002, 25, 1100)]); r = np.sort(np.concatenate([r, np.clip(rc[:, None] + e, near, reach)], 1), 1)
        X, Y = (at[0] + np.cos(an1)[:, None] * r).astype(F), (at[1] + np.sin(an1)[:, None] * r).astype(F); ax = g.unplace(X, Y, t).astype(F) if g else X; Q, inf, _ = s.at(ax, Y, t, 1, True); Q = Q.astype(float); el = np.arctan((Q[..., 2] - at[2]) / r) * px
        step = np.linalg.norm(np.diff(Q, axis=1, prepend=Q[:, :1]), axis=-1) / r * px; de = np.abs(np.diff(el, axis=1, prepend=el[:, :1])); see = np.where(el >= np.maximum.accumulate(el, 1) - 40, 1., .02); see = (np.maximum(see, (inf["h"] > .02) * (inf["s"] > -60) * 1.) if g else see) * np.where(np.abs(el - pitch) < 700, 1., .15); w = (.85 * de + .15 * np.minimum(step, 12 * de + .5)) * see + .004 * px * np.diff(np.log(r), axis=1, prepend=np.log(r[:, :1])); q = np.cumsum(w, 1); u = np.linspace(0, 1, rows); R = np.stack([np.interp(u * (q[i, -1] - q[i, 0]) + q[i, 0], q[i], r[i]) for i in range(n)], 1)
        ci = np.linspace(0, n - 1, cols); c0 = np.minimum(ci.astype(int), n - 2); fc = ci - c0; R = R[:, c0] * (1 - fc) + R[:, c0 + 1] * fc
        X, Y = (at[0] + np.cos(an) * R).astype(F), (at[1] + np.sin(an) * R).astype(F); ax, V = np.empty((rows, cols), F), np.zeros((rows, cols, 3), F); ay = Y
        froth = True; keys = ("foam", "air", "cover", "lace"); out = dict(P=np.empty((rows, cols, 3), F), V=V, ax=ax, ay=ay, thin=np.empty((rows, cols), F), **{k: np.zeros((rows, cols), F) for k in keys})
        s.bands[0].tile((t + dt) * s.pace); s.bands[0].tile(t * s.pace); [b.tile(3. if s.few else t * s.pace) for b in s.bands[1:]]
        if froth: s.lace(X[:1], ay[:1]); s.cover(X[:1], ay[:1], t)
        if g: g.chord(0.), g.arc(0.), g.unplace(X[:1], ay[:1], t)
        def part(i):                                                               # rows i..i+127, so that a few processors can share the sheet
            q = slice(i, i + 128); y = ay[q]; x = ax[q] = g.unplace(X[q], y, t).astype(F) if g else X[q]; P, info, sm = s.at(x, y, t, 3, True); out["thin"][q] = s.thin(P, info, sm, y, t)
            V[q] = (s.bands[0].read(x, y, (t + dt) * s.pace) - s.bands[0].read(x, y, t * s.pace)) / dt
            if g: k = (1 - .6 * info["h"]) / dt; d1, z1, _ = g.at(x, y, t + dt); d0, z0, _ = g.at(x, y, t); V[q][..., 0] += (d1 - d0) * k; V[q][..., 2] += (z1 - z0) * k
            if froth:
                f = s.foam(x, y, t, info, sm)
                if not (foam and s.want_foam): f = (f[0] * 0, f[1], f[2], f[3])
                for k, a in zip(keys, f): out[k][q] = a
                P[..., 2] += (.22 * np.clip(f[2], 0, 1.2) + .05 * (f[3] - .45)) * f[0]          # froth stands up a little: as a bed, for its threads would stand like grass
            out["P"][q] = P
        with ThreadPoolExecutor(int(os.environ.get("SEA_THREADS", min(os.cpu_count() or 1, 4)))) as ex: list(ex.map(part, range(0, rows, 128)))
        return out


# -- the bake --------------------------------------------------------------------------------------
def lace_tile(n=2048, L=40., seed=9):
    "threads of foam: the walls between cells of many sizes, pulled about; 1 on a thread, 0 in a cell's middle"
    from scipy.spatial import cKDTree
    from scipy.ndimage import gaussian_filter
    g = np.random.default_rng(seed); y, x = np.mgrid[0:n, 0:n] / n * L; P = np.stack([x, y], -1)
    def per(sig): f = gaussian_filter(g.standard_normal((n, n)), sig * n / L, mode="wrap"); return f / f.std()
    warp = np.stack([1.1 * per(2.2) + .35 * per(.6) + .10 * per(.15), 1.1 * per(2.2) + .35 * per(.6) + .10 * per(.15)], -1); out = np.zeros((n, n))
    for cell, wt, th in ((3.4, 1., .30), (1.3, .85, .30), (.5, .62, .32), (.2, .42, .35)):
        k = int((L / cell) ** 2); d, _ = cKDTree(g.uniform(0, L, (k, 2)), boxsize=L).query(((P + warp * min(1, cell / 1.6)) % L).reshape(-1, 2), k=2, workers=8); e = ((d[:, 1] - d[:, 0]) / cell).reshape(n, n)
        e = np.exp(-(e / (th * (1 + .5 * per(cell * 1.2)).clip(.25, 2))) ** 1.2) * wt * (.72 + .28 * np.clip(per(cell * 2.5), -1.5, 1.2)); out = np.maximum(out, e) + .12 * np.minimum(out, e)
    out = out + .05 * per(.05); out = np.clip((out - np.quantile(out, .02)) / (np.quantile(out, .995) - np.quantile(out, .02)), 0, 1); return (out * 255).astype(np.uint8)

def bake(sea, seconds=9., pre=28., fps=12):
    """foam on the two larger tiles: laid down where the surface folds, dragged downwind over the water into streaks, stirred, slowly dying.
    One file a tile every 1/12 s"""
    from scipy.ndimage import map_coordinates, gaussian_filter
    out = os.path.join(SIM, f"sea-{sea.name}"); os.makedirs(out, exist_ok=True); lp = os.path.join(SIM, "lace.npy")
    if not os.path.exists(lp): np.save(lp, lace_tile()); print("lace", flush=True)
    for name, b, (J0, J1), life, drift, start in (("a", sea.bands[0], (.030, .003) if not sea.calm else (.004, .0004), 6., 2.6, pre), ("b", sea.bands[1], (.030, .003) if not sea.calm else (.004, .0004), 2.2, .8, 10.)):
        J0, J1 = np.quantile(b.fold(3.), (J0, J1))                                  # what folds is the sharpest few hundredths of the surface
        n = b.n; g = np.random.default_rng(7); y, x = np.mgrid[0:n, 0:n].astype(F); cell = b.L / n; c = np.zeros((n, n), F); dt = 1 / fps
        psi = [gaussian_filter(g.standard_normal((n, n)), q / cell, mode="wrap") for q in ((9., 3.) if name == "a" else (1.6, .5))]; ux = sum(np.gradient(p, axis=0) / np.abs(np.gradient(p, axis=0)).std() for p in psi) * .45; uy = -sum(np.gradient(p, axis=1) / np.abs(np.gradient(p, axis=1)).std() for p in psi) * .45
        wx, wy = math.cos(-b.turn) * drift, math.sin(-b.turn) * drift; s = .5 * drift / 2.6
        cx, cy = x - (wx + ux * s) * dt / cell, y - (wy + uy * s) * dt / cell
        for i in range(-int(start * fps), int(seconds * fps) + 2):
            t = i * dt; J = b.fold(t * sea.pace) if True else 0; src = sstep(J0, J1, J); c = map_coordinates(c, (cy, cx), order=1, mode="grid-wrap"); c = c * math.exp(-dt / life); c = np.maximum(c, src) * .4 + .6 * np.minimum(c + src * dt * 5, 1)
            if i >= 0: np.save(os.path.join(out, f"{name}{i:04d}.npy"), (np.clip(c, 0, 1).reshape(n // 2, 2, n // 2, 2).mean((1, 3)) * 255).astype(np.uint8))
        print(name, "cover", c.mean(), "folding", (J < J0).mean(), "std z", b.tile(0.)[..., 2].std(), flush=True)

if __name__ == "__main__": bake(Sea(calm="calm" in sys.argv))
