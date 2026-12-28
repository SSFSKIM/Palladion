"""Seas as spectra: how much of each wave a sea has, by the wave's length and its way, and the tiles of waves that stand
for it. NumPy alone: what a `Sea` hands to its shaders, and what a script asks of it, both come from here.

A spectrum is `S(kx, ky)`: how much of the height's variance (m2) a step of wave numbers (1/m) brings, for arrays of both.
Any function of that form is a sea. Those made here know more of themselves: `peak`, the length of their strongest wave."""

from __future__ import annotations

import functools
import math
from collections.abc import Callable

import numpy as np

G, CAPILLARY = 9.81, 7.4e-5  # m/s2, and water's surface tension over its density, m3/s2
GROWN = 0.855  # a sea as old as its wind makes it no longer: peak frequency times wind over g


def frequency(k, depth: float = math.inf):
    """How fast a wave of wave number `k` turns, radians a second."""
    return np.sqrt((G * k + CAPILLARY * k**3) * np.tanh(np.minimum(k * depth, 50.0)))


def _rate(k, w, depth: float):
    """How fast a wave's frequency grows with its wave number: how fast its group goes."""
    deep = np.minimum(k * depth, 50.0)
    got = (G + 3 * CAPILLARY * k**2) * np.tanh(deep) / (2 * w)
    if math.isfinite(depth):
        got = got + (G * k + CAPILLARY * k**3) * depth / np.cosh(deep) ** 2 / (2 * w)
    return got


def _log_gamma(x):
    y = x + 6
    return (y - .5) * np.log(y) - y + .9189385332 + 1 / (12 * y) - 1 / (360 * y**3) - np.log(x * (x + 1) * (x + 2) * (x + 3) * (x + 4) * (x + 5))


def _spread(angle, s):
    """The share of a wave's strength that goes `angle` off the mean way, cos^2s of its half, whose sum over the circle is 1."""
    log = (2 * s - 1) * math.log(2) - math.log(math.pi) + 2 * _log_gamma(s + 1) - _log_gamma(2 * s + 1)
    return np.exp(log + 2 * s * np.log(np.maximum(np.abs(np.cos(angle / 2)), 1e-9)))


class Spectrum:
    """A spectrum that a function gives, with its strongest wave's length."""

    def __init__(self, of: Callable, peak: float, slopes: float | None = None):
        self.of, self.peak = of, float(peak)
        self.slopes = self._slopes() if slopes is None else slopes  # the mean square slope, all waves together

    def __call__(self, kx, ky):
        return np.maximum(np.nan_to_num(np.asarray(self.of(kx, ky), float), posinf=0.0), 0.0)

    def rings(self, count: int = 500) -> tuple[np.ndarray, np.ndarray]:
        """Wave numbers, evenly in their logarithm, and what the variance has there a step of the wave number."""
        k = np.geomspace(2 * math.pi / self.peak / 30, 3000.0, count)
        a = np.linspace(-math.pi, math.pi, 73)[:-1]
        kk, aa = np.meshgrid(k, a)
        return k, self(kk * np.cos(aa), kk * np.sin(aa)).mean(0) * 2 * math.pi * k

    def _slopes(self) -> float:
        k, e = self.rings()
        return float((e * k**2 * np.gradient(k)).sum())

    @functools.cached_property
    def height(self) -> float:
        """The significant height, that of the highest third of its waves from trough to crest."""
        k, e = self.rings()
        return 4 * math.sqrt(float((e * np.gradient(k)).sum()))

    def __add__(self, other: Spectrum) -> Spectrum:
        a, b = self, other
        return Spectrum(lambda kx, ky: a(kx, ky) + b(kx, ky), a.peak if a.slopes >= b.slopes else b.peak, a.slopes + b.slopes)


def _form(speed: float, fetch: float, depth: float, way: float) -> Spectrum:
    """JONSWAP's spectrum by its own numbers."""
    x = G * fetch / speed**2
    wp = 22.0 * G / speed * x ** (-1 / 3)
    grown = wp <= GROWN * G / speed
    wp = max(wp, GROWN * G / speed)
    strength, peaked = (.0081, 1.0) if grown else (.076 * x**-.22, 3.3)

    def of(kx, ky):
        k = np.hypot(kx, ky)
        there = k > 0
        k = np.where(there, k, 1.0)
        w = frequency(k, depth)
        r = np.exp(-((w - wp) ** 2) / (2 * (np.where(w <= wp, .07, .09) * wp) ** 2))
        e = strength * G**2 / w**5 * np.exp(-1.25 * (wp / w) ** 4) * peaked**r
        if math.isfinite(depth):
            h = w * math.sqrt(depth / G)
            e = e * np.where(h <= 1, .5 * h**2, np.where(h < 2, 1 - .5 * (2 - h) ** 2, 1.0))
        q = w / wp
        s = np.where(q <= 1, 6.97 * q**4.06, 9.77 * np.maximum(q, 1) ** (-2.33 - 1.45 * (speed * wp / G - 1.17)))
        spread = _spread(np.arctan2(ky, kx) - way, np.maximum(s, .35))
        return np.where(there, e * spread * _rate(k, w, depth) / k * np.exp(-(k * .002) ** 2), 0.0)

    return Spectrum(of, 2 * math.pi / _number(wp, depth), 0.0)


@functools.lru_cache(64)
def _strength(speed: float, fetch: float) -> float:
    """What the form is multiplied by to be as high over deep water as was measured, which its own numbers miss by up to a third."""
    return ((min(.0016 * math.sqrt(G * fetch / speed**2), .22) * speed**2 / G) / _form(speed, fetch, math.inf, 0.0).height) ** 2


@functools.lru_cache(64)
def wind_sea(speed: float, fetch: float, depth: float = math.inf, way: float = 0.0) -> Spectrum:
    """What a wind of `speed` m/s, 10 m up, makes of `fetch` metres of open water: JONSWAP's spectrum (Hasselmann et al. 1973),
    its waves spread as Hasselmann et al. (1980) found them, in shallow water as Bouws et al. (1985) did. The short waves are
    as steep as Cox and Munk (1954) measured them."""
    form, high = _form(speed, fetch, depth, way), _strength(speed, fetch)
    k0 = 2 * math.pi / form.peak
    k, e = form.rings()
    e = high * e * k**2 * np.gradient(k)
    short = 1 / (1 + (12 * k0 / k) ** 2)
    more = float(np.clip((.003 + .00512 * speed - e.sum()) / max((e * short).sum(), 1e-12), -.6, 5))
    return Spectrum(lambda kx, ky: high * form(kx, ky) * (1 + more / (1 + (12 * k0 / np.maximum(np.hypot(kx, ky), 1e-9)) ** 2)),
                    form.peak, float((e * (1 + more * short)).sum()))


def _number(w: float, depth: float) -> float:
    """The wave number of a wave that turns at `w`."""
    k = w * w / G
    for _ in range(40 if math.isfinite(depth) else 0):
        k = .5 * (k + w * w / (G * math.tanh(min(k * depth, 50.0))))
    return k


def swell(height: float, length: float, way: float = 0.0) -> Spectrum:
    """Long waves from a storm far away: `height` from trough to crest, nearly one length and one way."""
    k0 = 2 * math.pi / length
    sk, s = .13 * k0, 26.0

    def of(kx, ky):
        k = np.hypot(kx, ky)
        ring = np.exp(-((k - k0) ** 2) / (2 * sk**2)) / (sk * math.sqrt(2 * math.pi))
        return np.where(k > 0, (height / 4) ** 2 * ring * _spread(np.arctan2(ky, kx) - way, s) / np.maximum(k, 1e-9), 0.0)

    return Spectrum(of, length, (height / 4 * k0) ** 2)


def peak_of(of: Callable) -> float:
    """The length of the strongest wave of a spectrum that is a function alone."""
    k = np.geomspace(1e-3, 1e3, 1500)
    a = np.linspace(-math.pi, math.pi, 73)[:-1]
    kk, aa = np.meshgrid(k, a)
    e = np.nan_to_num(np.asarray(of(kk * np.cos(aa), kk * np.sin(aa)), float), posinf=0.0).mean(0) * k
    if not e.max() > 0:
        raise ValueError("Sea(spectrum=...): f(kx, ky) is above 0 for no wave between 6 mm and 6 km long")
    return 2 * math.pi / float(k[np.argmax(e)])


def designed(height: float, length: float, way: float, at, tile: float, turn: float) -> np.ndarray:
    """The waves that meet at `at` and make one of `height` there from trough to crest at the second 0: the likeliest form of a great
    wave in a sea whose waves are `length` long (Tromans, Anaturk and Hagemeijer 1991), N x N on a tile."""
    (kx, ky), (wx, wy) = lattice(N, tile, turn)
    k, k0 = np.maximum(np.hypot(wx, wy), 1e-9), 2 * math.pi / length
    q = np.sqrt(k / k0)
    s = np.where(k < 1e-6, 0.0, q**-5 * np.exp(-1.25 * q**-4) * 3.3 ** np.exp(-((q - 1) ** 2) / (2 * np.where(q < 1, .07, .09) ** 2)) * q**-1 / k)
    s = s * _spread(np.arctan2(wy, wx) - way, 18.0) * np.exp(-((k / (7 * k0)) ** 2))
    s[s < np.partition(s, -DESIGNED, axis=None)[-DESIGNED]] = 0  # few enough that what floats follows them all, since they add up in step
    return (height / 1.75 * s / s.sum() * np.exp(-1j * (wx * at[0] + wy * at[1]))).astype(np.complex64)


DESIGNED = 900  # waves


# ---- Tiles ---------------------------------------------------------------------------------------------------------------

N = 512  # texels a side
SMALL = 256  # of the tiles that foam is found from
ACROSS = 8.7  # peak lengths across the longest tile
TURNS = (0.0, 1.13, .55, -.38)  # each lattice to the wind, so that no two repeat along one line
PER_TILE = 6.0  # a wave is on the finest tile that holds as many of it


def lattice(n: int, length: float, turn: float = 0.0):
    """The wave numbers of a tile, in its own directions and in the scene's: (kx, ky), (wx, wy)."""
    f = np.fft.fftfreq(n, 1 / n) * 2 * math.pi / length
    kx, ky = np.meshgrid(f, f)
    c, s = math.cos(turn), math.sin(turn)
    return (kx, ky), (c * kx - s * ky, s * kx + c * ky)


class Tiles:
    """The lattices that carry a sea: two long ones that share its large waves, a middle one and a fine one."""

    def __init__(self, longest: float, way: float, seed: int):
        self.lengths = (longest, longest * .7071, longest / 13.7, longest / 13.7 / 14.3)
        self.turns = tuple(way + a for a in TURNS)
        self.seed = seed
        ends = [longest, *self.lengths[2:]]
        cut = [2 * math.pi * PER_TILE / l for l in ends[1:]]
        bands = list(zip([0.0, *cut], [*cut, math.inf]))
        self.bands = (bands[0], *bands)

    def waves(self, i: int, s: Spectrum) -> np.ndarray:
        """The waves of tile `i` for the sea `s`, N x N: the height is Re sum c exp(i (k.x - w t)). The same lot is drawn for every
        sea, so one sea turns into another wave by wave."""
        length = self.lengths[i]
        dk = 2 * math.pi / length
        (kx, ky), (wx, wy) = lattice(N, length, self.turns[i])
        k = np.hypot(kx, ky)

        def above(a: float) -> np.ndarray | float:
            return 1.0 if a == 0 else 0.0 if a == math.inf else 1 / (1 + np.exp(-14 * np.log(np.maximum(k, 1e-9) / a)))

        low, high = self.bands[i]
        share = above(low) * (1 - above(high)) * (k < dk * N / 2 * .92) * (.5 if i < 2 else 1.0)
        rng = np.random.default_rng([self.seed, i])
        lot = (rng.normal(size=(N, N)) + 1j * rng.normal(size=(N, N))) / math.sqrt(2)
        return (lot * np.sqrt(2 * s(wx, wy) * share) * dk).astype(np.complex64)


def small(c: np.ndarray) -> np.ndarray:
    """The longer waves of a tile, on SMALL x SMALL."""
    i = np.r_[0:SMALL // 2, N - SMALL // 2:N]
    return c[np.ix_(i, i)]


def longer(c: np.ndarray, length: float, than: float) -> np.ndarray:
    """The waves of a tile without those shorter than `than`: they break too, but no one sees foam of it."""
    (kx, ky), _ = lattice(len(c), length)
    return (c * np.exp(-((kx**2 + ky**2) * (than / (2 * math.pi)) ** 2))).astype(np.complex64)


def breaking(c: np.ndarray, length: float, turn: float, way: float) -> np.ndarray:
    """The waves of a tile as they draw the water together along `way`, each by the square of how far it runs along it: water breaks
    in lines across the way that its waves run, and not where some that cross stand up in a point."""
    _, (wx, wy) = lattice(len(c), length, turn)
    return (c * np.cos(np.arctan2(wy, wx) - way) ** 2).astype(np.complex64)


def slope_lost(c: np.ndarray, length: float, levels: int = 10) -> np.ndarray:
    """The mean square slope that a copy halved 0, 1, 2, ... times has lost."""
    n = len(c)
    (kx, ky), _ = lattice(n, length)
    f = np.abs(np.fft.fftfreq(n, 1 / n))
    e = np.abs(c) ** 2 / 2 * (kx**2 + ky**2)
    kept, out = np.ones((n, n)), []
    for level in range(levels):
        out.append(float((e * (1 - kept**2)).sum()))
        h = np.abs(np.cos(np.pi * f * 2**level / n))
        kept = kept * h[None, :] * h[:, None]
    return np.array(out)


def slope_all(c: np.ndarray, length: float) -> float:
    (kx, ky), _ = lattice(len(c), length)
    return float((np.abs(c) ** 2 / 2 * (kx**2 + ky**2)).sum())


def largest(c: np.ndarray, length: float, chop: float, in_step: bool = False) -> tuple[np.ndarray, np.ndarray]:
    """What the numbers of a tile's two fields stay within, (moved along x, y, up, squeezed xy) and (slope along x, y, squeezed
    xx, yy): six times their usual size, which one in ten million places passes; or of waves that
    are `in_step` somewhere, all of them together."""
    (kx, ky), _ = lattice(len(c), length)
    k = np.maximum(np.hypot(kx, ky), 1e-9)
    e = np.abs(c) ** 2 / 2

    def most(m) -> float:
        return (float((np.abs(c) * np.abs(m)).sum()) if in_step else 6 * math.sqrt(float((e * m**2).sum()))) + 1e-6

    return (np.array([most(chop * kx / k), most(chop * ky / k), most(1.0), most(chop * kx * ky / k)]),
            np.array([most(kx), most(ky), most(chop * kx * kx / k), most(chop * ky * ky / k)]))


def figures(cs: list, lengths, chop: float, foamed: list, in_step: bool = False) -> dict:
    """What a sea's shaders are told of its tiles, `foamed` being the waves that foam is found from: numbers of each tile, and of
    those the longer waves."""
    few = [small(c) for c in foamed]
    return dict(most=[largest(c, l, chop, in_step) for c, l in zip(cs, lengths)], lost=[slope_lost(c, l) for c, l in zip(cs, lengths)],
                slopes=sum(slope_all(c, l) for c, l in zip(cs, lengths)), variance=sum(float((np.abs(c) ** 2).sum()) / 2 for c in cs),
                small=few, small_lost=[slope_lost(c, l, 8) for c, l in zip(few, lengths)])


def squeezed(cs: list, lengths, chop: float) -> np.ndarray:
    """How much room the water takes along the way that its waves break (`breaking`) at some tens of thousands of places: 1 at rest,
    0 where it folds."""
    rng = np.random.default_rng(1)
    room = np.ones(60000)
    for c, length in zip(cs, lengths):
        n = len(c)
        (kx, ky), _ = lattice(n, length)
        room -= (chop * np.real(np.fft.ifft2(c * np.hypot(kx, ky))) * n * n).ravel()[rng.integers(0, n * n, len(room))]
    return room
