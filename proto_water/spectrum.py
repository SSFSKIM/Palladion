"""Seas as spectra: how much each wave of a sea is, by its length and its way (prototype)."""
import numpy as np

G, T = 9.81, 7.4e-5


def omega(k, depth=np.inf):
    return np.sqrt((G * k + T * k**3) * np.tanh(np.minimum(k * depth, 50.0)))


def wind_sea(U, reach, depth=np.inf, way=0.0, swell=0.0, spread=1.0, short=None):
    """JONSWAP (TMA in shallow water) with Hasselmann's spreading, Horvath's swell. U m/s at 10 m, reach m."""
    chi = G * reach / U**2
    wp = max(22.0 * G / U * chi**(-1 / 3), 0.855 * G / U)  # never past the fully grown sea
    alpha = 0.076 * chi**-0.22 if wp > 0.856 * G / U else 0.0081
    gamma = 3.3 if wp > 0.856 * G / U else 1.0

    def S(kx, ky):
        k = np.hypot(kx, ky)
        ok = k > 0
        k = np.where(ok, k, 1.0)
        w = omega(k, depth)
        r = np.exp(-((w - wp)**2) / (2 * (np.where(w <= wp, .07, .09) * wp)**2))
        E = alpha * G**2 / w**5 * np.exp(-1.25 * (wp / w)**4) * gamma**r
        # the equilibrium range by k^-3 with a cut where viscosity ends it, as Elfouhaily's short waves
        if np.isfinite(depth):
            wh = w * np.sqrt(depth / G)
            E = E * np.where(wh <= 1, .5 * wh**2, np.where(wh < 2, 1 - .5 * (2 - wh)**2, 1.0))
        th = np.arctan2(ky, kx) - way
        th = np.arctan2(np.sin(th), np.cos(th))
        x = w / wp
        s = np.where(x <= 1, 6.97 * x**4.06, 9.77 * np.maximum(x, 1)**(-2.33 - 1.45 * (U * wp / G - 1.17)))
        s = np.maximum(s / spread, .35) + 16.1 * np.tanh(1 / x) * swell**2
        from numpy import cos
        lg = _lgamma
        logA = (2 * s - 1) * np.log(2) - np.log(np.pi) + 2 * lg(s + 1) - lg(2 * s + 1)
        D = np.exp(logA + 2 * s * np.log(np.maximum(np.abs(cos(th / 2)), 1e-9)))
        dwdk = (G + 3 * T * k**2) * np.tanh(np.minimum(k * depth, 50.)) / (2 * w)
        if np.isfinite(depth):
            dwdk = dwdk + (G * k + T * k**3) * depth / np.cosh(np.minimum(k * depth, 50.))**2 / (2 * w)
        out = E * D * dwdk / k * np.exp(-(k * (short or .002))**2)
        return np.where(ok, out, 0.0)
    S.peak = 2 * np.pi * G / wp**2
    return S


def _lgamma(x):
    x = np.asarray(x, float)
    y = x + 6
    t = np.log(x * (x + 1) * (x + 2) * (x + 3) * (x + 4) * (x + 5))
    return (y - .5) * np.log(y) - y + .9189385332 + 1 / (12 * y) - 1 / (360 * y**3) - t


def bands(lengths, n, per_long=6.0):
    """The wave numbers between which each tile carries the sea: a wave is on the finest tile that holds `per_long` of it."""
    cut = [2 * np.pi * per_long / L for L in lengths[1:]]
    return list(zip([0.0, *cut], [*cut, np.inf]))


def rougher(S, U):
    """The short waves as strong as a wind of U makes them: the mean square slope that Cox and Munk measured."""
    k = np.geomspace(1e-3, 800, 500)
    th = np.linspace(-np.pi, np.pi, 73)[:-1]
    K, A = np.meshgrid(k, th)
    e = S(K * np.cos(A), K * np.sin(A)).mean(0) * 2 * np.pi * k**3 * k  # slopes^2 a step of log k
    short = 1 / (1 + (12 * 2 * np.pi / S.peak / k)**2)
    d = np.gradient(np.log(k))
    want, has, boost = .003 + .00512 * U, (e * d).sum(), (e * short * d).sum()
    more = np.clip((want - has) / boost, -.6, 5)

    def R(kx, ky):
        q = np.maximum(np.hypot(kx, ky), 1e-9)
        return S(kx, ky) * (1 + more / (1 + (12 * 2 * np.pi / S.peak / q)**2))
    R.peak = S.peak
    R.all = float((e * (1 + more * short) * d).sum())
    return R


def tile(S, length, n, band, turn=0.0, seed=0, share_of=1.0):
    """Complex amplitudes of a tile: c with height = Re sum c exp(i(k.x - w t)); lattice turned by `turn`."""
    f = np.fft.fftfreq(n, 1 / n)
    dk = 2 * np.pi / length
    kx, ky = np.meshgrid(f * dk, f * dk)
    c, s = np.cos(turn), np.sin(turn)
    wx, wy = c * kx - s * ky, s * kx + c * ky
    k = np.hypot(kx, ky)
    lo, hi = band
    soft = lambda a: 1 / (1 + np.exp(-np.log(np.maximum(k, 1e-9) / a) * 14)) if 0 < a < np.inf else (np.ones_like(k) if a == 0 else np.zeros_like(k))
    share = soft(lo) * (1 - soft(hi))
    share = np.where(k < dk * n / 2 * .92, share, 0)
    rng = np.random.default_rng([seed, int(length * 1000)])
    g = rng.normal(size=(n, n)) + 1j * rng.normal(size=(n, n))
    # waves shorter than the lattice can't tell: outermost row (Nyquist) is empty by the cut above
    return (g / np.sqrt(2) * np.sqrt(2 * np.maximum(S(wx, wy), 0) * share * share_of) * dk).astype(np.complex64)


def slope_left(c, length, turn, levels=9):
    """Mean square slope across and along that a copy halved l times has lost."""
    n = len(c)
    f = np.fft.fftfreq(n, 1 / n)
    dk = 2 * np.pi / length
    kx, ky = np.meshgrid(f * dk, f * dk)
    e = np.abs(c)**2 / 2
    out, H = [], np.ones((n, n))
    for l in range(levels + 1):
        w = 1 - H**2
        out.append((float((e * kx**2 * w).sum()), float((e * ky**2 * w).sum())))
        step = 2**l
        H = H * np.abs(np.cos(np.pi * f * step / n))[None, :] * np.abs(np.cos(np.pi * f * step / n))[:, None]
    return np.array(out)


def squeeze_left(c, length, chop=1.0):
    n = len(c)
    f = np.fft.fftfreq(n, 1 / n) * 2 * np.pi / length
    kx, ky = np.meshgrid(f, f)
    return float((np.abs(c)**2 / 2 * (kx**2 + ky**2)).sum() * chop**2 / 2)


def height(cs, lengths, turns, x, y, t, depth=np.inf, most=None):
    z = np.zeros(np.broadcast(x, y).shape)
    for c, L, a in zip(cs, lengths, turns):
        n = len(c)
        f = np.fft.fftfreq(n, 1 / n) * 2 * np.pi / L
        kx, ky = np.meshgrid(f, f)
        pick = np.argsort(-np.abs(c).ravel())[:most or 400]
        kx, ky, a_ = kx.ravel()[pick], ky.ravel()[pick], c.ravel()[pick]
        u, v = np.cos(a) * x + np.sin(a) * y, -np.sin(a) * x + np.cos(a) * y
        w = omega(np.hypot(kx, ky), depth)
        z = z + (np.real(a_ * np.exp(1j * (np.multiply.outer(u, kx) + np.multiply.outer(v, ky) - w * t)))).sum(-1)
    return z


def squeezed(cs, lengths, turns, chop=1.0):
    """The least width of the water at the places of a tile, as they fall together: of the first two tiles by lot."""
    rng = np.random.default_rng(1)
    q = np.zeros((3, 60000))
    for c, L, a in zip(cs, lengths, turns):
        n = len(c)
        f = np.fft.fftfreq(n, 1 / n) * 2 * np.pi / L
        kx, ky = np.meshgrid(f, f)
        k = np.maximum(np.hypot(kx, ky), 1e-9)
        xx, yy, xy = (-chop * np.real(np.fft.ifft2(c * m / k)) * n * n for m in (kx * kx, ky * ky, kx * ky))
        i = rng.integers(0, n * n, q.shape[1])
        xx, yy, xy = xx.ravel()[i], yy.ravel()[i], xy.ravel()[i]
        u, v = np.cos(a), np.sin(a)
        q += np.array([u * u * xx + v * v * yy - 2 * u * v * xy, v * v * xx + u * u * yy + 2 * u * v * xy, u * v * (xx - yy) + (u * u - v * v) * xy])
    return 1 + .5 * (q[0] + q[1]) - np.sqrt(.25 * (q[0] - q[1])**2 + q[2]**2)


if __name__ == "__main__":
    for U, F in ((3, 5e3), (8, 5e4), (14, 2e5), (22, 5e5)):
        S = wind_sea(U, F)
        Ls = [S.peak * 9 * r for r in (1, 1 / 13.7, 1 / 13.7 / 14.3, 1 / 13.7 / 14.3 / 12.9)]
        cs = [tile(S, L, 512, b, .4 * i) for i, (L, b) in enumerate(zip(Ls, bands(Ls, 512)))]
        hs = 4 * np.sqrt(sum((np.abs(c)**2).sum() / 2 for c in cs))
        ms = [slope_left(c, L, 0)[-1].sum() for c, L in zip(cs, Ls)]
        print(f"U {U} reach {F/1e3} km: peak {S.peak:.1f} m, Hs {hs:.2f} m, slopes^2 {np.round(ms, 4)} sum {sum(ms):.4f}, Cox-Munk {.003+.00512*U:.4f}, tiles {np.round(Ls, 2)}")
