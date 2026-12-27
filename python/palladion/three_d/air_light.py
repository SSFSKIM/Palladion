"""The light of a clear sky by the height of its sun, and of a thin cover of cloud under it: the picture behind `ClearSky`.

The air is Earth's: gas that scatters blue most, haze near the ground that scatters all colours and mostly on, and ozone that
takes orange. The light that a ray of view gathers is that of the sun, dimmed on its way, scattered once along the ray, and
that of all further scatterings by Hillaire's sum ("A Scalable and Production Ready Sky and Atmosphere Rendering Technique",
2020), whose numbers these are. Lengths are in kilometres."""

from __future__ import annotations

import hashlib
import math
from functools import cache, lru_cache
from pathlib import Path

import numpy as np

GROUND, TOP = 6360.0, 6460.0
GAS = np.array((5.802e-3, 13.558e-3, 33.1e-3))  # scattered per km at the ground, by colour
OZONE = np.array((0.650e-3, 1.881e-3, 0.085e-3))  # taken per km at 25 km
HAZE, HAZE_TAKES = 3.996e-3, 0.44e-3
ALBEDO = 0.25
FORWARD = 0.77  # how far haze sends light on in its own direction
EVEN = 0.28  # what share of it haze sends all round instead: large and wet grains do, and so a hazy horizon is pale all round
SUN_HALF = math.radians(0.2665)
EYE = 0.05  # how high one stands


def _matter(h, haze: float):
    """What a km of air at height `h` scatters, as gas and as haze, and what it takes in all."""
    h = np.maximum(h, 0.0)[..., None]
    gas, dust = GAS * np.exp(-h / 8.0), haze * HAZE * np.exp(-h / 1.2)
    return gas, dust, gas + dust * (1 + HAZE_TAKES / HAZE) + OZONE * np.maximum(0.0, 1 - np.abs(h - 25) / 15)


def _way_out(r, mu):
    """From a place `r` from Earth's middle, along a direction whose cosine to the vertical is `mu`: how far to the top of
    the air, and how far to the ground, or infinity."""
    b = r * mu
    top = -b + np.sqrt(np.maximum(b * b - r * r + TOP * TOP, 0))
    in_the_way = b * b - r * r + GROUND * GROUND
    ground = np.where((mu < 0) & (in_the_way >= 0), -b - np.sqrt(np.maximum(in_the_way, 0)), np.inf)
    return top, np.maximum(ground, 0)


class _Air:
    def __init__(self, haze: float):
        self.haze = haze
        # How much of the sun's light comes through, by height and by the cosine of the sun's angle from the vertical.
        self.heights = np.linspace(0, 1, 48) ** 2 * (TOP - GROUND - .01) + .005
        self.cosines = np.sin(np.linspace(-1, 1, 160) ** 3 * math.pi / 2)
        r, mu = np.meshgrid(GROUND + self.heights, self.cosines, indexing="ij")
        far, ground = _way_out(r, mu)
        t = (np.arange(48) + .5) / 48
        at = far[..., None] * t * t  # closer together near the start
        step = far[..., None] * 2 * t / 48
        h = np.sqrt(r[..., None] ** 2 + at**2 + 2 * r[..., None] * mu[..., None] * at) - GROUND
        self.through = np.where(np.isfinite(ground)[..., None], 0.0, np.exp(-np.sum(_matter(h, haze)[2] * step[..., None], axis=-2)))
        self._rest()

    def _place(self, h, mu):
        i = np.clip(np.sqrt(np.clip((h - .005) / (TOP - GROUND - .01), 0, 1)) * 47, 0, 46.999)
        j = np.clip((np.cbrt(np.arcsin(np.clip(mu, -1, 1)) / (math.pi / 2)) + 1) / 2 * 159, 0, 158.999)
        return i, j

    def _read(self, table, h, mu):
        i, j = self._place(h, mu)
        a, b = i.astype(int), j.astype(int)
        u, v = (i - a)[..., None], (j - b)[..., None]
        return (table[a, b] * (1 - u) + table[a + 1, b] * u) * (1 - v) + (table[a, b + 1] * (1 - u) + table[a + 1, b + 1] * u) * v

    def sun(self, h, mu):
        """The share of the sun's light at a height, its edge going down softly."""
        dip = -np.sqrt(np.maximum(0, 1 - (GROUND / (GROUND + np.maximum(h, 0))) ** 2))
        seen = np.clip((mu - dip) / (2 * SUN_HALF) + .5, 0, 1)
        return self._read(self.through, h, np.maximum(mu, dip + 1e-3)) * seen[..., None]

    def _rest(self):
        """What all scatterings after the first give a place from all round, by the same height and cosine, under a sun of 1."""
        n = 6
        c = 1 - 2 * (np.arange(n) + .5) / n
        turn = 2 * math.pi * (np.arange(2 * n) + .5) / (2 * n)
        way = np.stack([np.outer(np.sqrt(1 - c * c), np.cos(turn)).ravel(), np.outer(np.sqrt(1 - c * c), np.sin(turn)).ravel(), np.repeat(c, 2 * n)], -1)
        hs, ms = self.heights[::3], self.cosines[::5]
        h0, mu = np.meshgrid(hs, ms, indexing="ij")
        r = GROUND + h0
        second, again = np.zeros((*h0.shape, 3)), np.zeros((*h0.shape, 3))
        for w in way:
            top, ground = _way_out(r, np.full_like(r, w[2]))
            far = np.minimum(top, ground)
            passes = np.ones((*h0.shape, 3))
            steps = 12
            for k in range(steps):
                d = far * (k + .5) / steps
                rr = np.sqrt(r * r + d * d + 2 * r * w[2] * d)
                sun = (r * mu + d * (w[0] * np.sqrt(np.maximum(1 - mu * mu, 0)) + w[2] * mu)) / rr
                gas, dust, takes = _matter(rr - GROUND, self.haze)
                gone = np.exp(-takes * (far / steps)[..., None])
                here = passes * (1 - gone) / takes * (gas + dust)
                second += here * self.sun(rr - GROUND, sun) / (4 * math.pi)
                again += here
                passes = passes * gone
            hit = np.isfinite(ground)
            down = (r * mu + far * (w[0] * np.sqrt(np.maximum(1 - mu * mu, 0)) + w[2] * mu)) / GROUND
            second += np.where(hit[..., None], passes * self.sun(np.zeros_like(r), down) * np.maximum(down, 0)[..., None] * ALBEDO / math.pi, 0)
        second, again = second / len(way), again / len(way)
        coarse = second / (1 - np.minimum(again, .98))
        # On the finer grid of `through`.
        full = np.stack([np.stack([np.interp(self.heights, hs, coarse[:, j, k]) for j in range(len(ms))], 1) for k in range(3)], -1)
        self.rest = np.stack([np.stack([np.interp(self.cosines, ms, row[:, k]) for row in full], 0) for k in range(3)], -1)


@cache
def _itself() -> tuple[bytes, str]:
    return hashlib.sha256(Path(__file__).read_bytes()).digest(), np.__version__


def _kept(what: str, said: tuple, make):
    """What `make()` gives, which follows from these numbers and this file alone: kept between the runs of a script (`palladion/results`)."""
    from palladion import results

    return results.by_content("skies", hashlib.sha256(repr((_itself(), what, said)).encode()).hexdigest(), make)


@lru_cache(maxsize=4)
def _air(haze: float) -> _Air:
    air = _Air.__new__(_Air)
    air.__dict__.update(_kept("air", (haze,), lambda: vars(_Air(haze))))
    return air


def clear(high: int, elevation: float, haze: float, cover: float, seed: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """`sky`, the sun's own light at the ground, and the glow about it at its edge."""
    return _kept("clear", (high, elevation, haze, cover, seed), lambda: (
        sky(high, elevation, haze, cover, seed), sun_through(elevation, haze), View(elevation, haze)(np.array([elevation + .012]), np.zeros(1))[0]))


def _gathered(up, aside, elevation: float, haze: float, reach: float | None):
    """Along directions `up` above the horizon and `aside` from the sun, seen from the ground: what gas sends to the eye of
    the sun's light and what haze does, both before the way that each scatters it is counted, what is left by all further
    scatterings, and what comes through; up to the height `reach`, or out of the air."""
    air = _air(float(haze))
    mu, to = np.sin(up), math.sin(elevation)
    facing = np.cos(up) * np.cos(aside) * math.cos(elevation) + mu * to
    r = GROUND + EYE
    b = r * mu
    top, ground = _way_out(np.full_like(mu, r), mu)
    far = np.minimum(top, ground) if reach is None else np.minimum(-b + np.sqrt(b * b - r * r + (GROUND + reach) ** 2), 400.0)
    got, passes = np.zeros((3, *mu.shape, 3)), np.ones((*mu.shape, 3))
    steps, before = 32, np.zeros_like(far)
    for k in range(steps):
        end = far * ((k + 1) / steps) ** 2
        d, long = (before + end) / 2, end - before
        before = end
        rr = np.sqrt(r * r + d * d + 2 * b * d)
        sun = (r * to + d * facing) / rr
        gas, dust, takes = _matter(rr - GROUND, haze)
        gone = np.exp(-takes * long[..., None])
        here, once = passes * (1 - gone) / takes, air.sun(rr - GROUND, sun)
        for into, v in zip(got, (once * gas, once * dust, air._read(air.rest, rr - GROUND, sun) * (gas + dust))):
            into += here * v
        passes = passes * gone
    return got, passes


class View:
    """The clear sky under a sun of illuminance 1 above the air, from the ground, worked out over a small grid that is finer
    near the horizon and near the sun and read from it."""

    def __init__(self, elevation: float, haze: float, reach: float | None = None):
        self.elevation = elevation
        u, v = np.linspace(0, 1, 72), np.linspace(0, 1, 40)
        self.got, self.passes = _gathered(*np.meshgrid(math.pi / 2 * u**2.5, math.pi * v**1.5, indexing="ij"), elevation, haze, reach)

    def __call__(self, up, aside):
        """The light that comes from there and what comes through the air there. Below the horizon the sky's edge goes on."""
        i, j = (np.clip(up, 0, math.pi / 2) / (math.pi / 2)) ** .4 * 71, (np.abs(aside) / math.pi) ** (1 / 1.5) * 39
        a, b = np.minimum(i.astype(int), 70), np.minimum(j.astype(int), 38)
        u, v = (i - a)[..., None], (j - b)[..., None]

        def read(t):
            return (t[a, b] * (1 - u) + t[a + 1, b] * u) * (1 - v) + (t[a, b + 1] * (1 - u) + t[a + 1, b + 1] * u) * v

        up = np.maximum(up, 0)
        facing = np.cos(up) * np.cos(aside) * math.cos(self.elevation) + np.sin(up) * math.sin(self.elevation)
        gas_way = (3 / (16 * math.pi) * (1 + facing**2))[..., None]
        return read(self.got[0]) * gas_way + read(self.got[1]) * ((1 - EVEN) * onwards(facing, FORWARD) + EVEN / (4 * math.pi))[..., None] + read(self.got[2]), read(self.passes)


def onwards(facing, g: float):
    """The share of scattered light that goes on at the angle of this cosine, by the solid angle, `g` of it being forward."""
    return 3 / (8 * math.pi) * (1 - g * g) * (1 + facing**2) / ((2 + g * g) * (1 + g * g - 2 * g * facing) ** 1.5)


def sun_through(elevation: float, haze: float, height: float = EYE):
    """The sun's own light at a height, of 1 above the air."""
    r = GROUND + height
    return _air(float(haze)).sun(np.array(height), np.array(math.sin(elevation) if height == EYE else math.sin(elevation) * GROUND / r + 0.0))


# -- a thin cover of cloud -------------------------------------------------------------------------
CLOUDS = 6.5  # how high


def _grains(seed: int) -> np.ndarray:
    return np.random.default_rng(seed).random((256, 256), np.float32)


def _noise(grains, x, y):
    i, j = np.floor(x), np.floor(y)
    u, v = (x - i).astype(np.float32), (y - j).astype(np.float32)
    u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v)
    i, j = i.astype(np.int64) & 255, j.astype(np.int64) & 255
    i1, j1 = (i + 1) & 255, (j + 1) & 255
    return (grains[i, j] * (1 - u) + grains[i1, j] * u) * (1 - v) + (grains[i, j1] * (1 - u) + grains[i1, j1] * u) * v


def thickness(x, y, cover: float, seed: int):
    """How deep the cloud over each place is, in free paths of light: 0 where the sky is open. Banks some 20 km wide of small
    drawn-out flocks."""
    grains = _grains(seed)
    bend_x, bend_y = _noise(grains, x / 9, y / 9 + 40) - .5, _noise(grains, x / 9 + 80, y / 9) - .5
    u, v = (x + 6 * bend_x) / 5.2, (y + 6 * bend_y) / 2.6
    total, amount, size = 0.0, 0.0, 1.0
    for k in range(6):
        total, amount = total + size * _noise(grains, u * 2.03**k + 17 * k, v * 2.03**k + 31 * k), amount + size
        size *= .56
    fine = total / amount
    bank = _noise(grains, x / 24 + 11, y / 15 + 7) * .6 + _noise(grains, x / 8 + 3, y / 8 + 90) * .4
    dense = fine * .62 + bank * .38
    # What is above a bound that leaves so much of the sky covered; the noise lies about .5 with a spread of .1.
    bound = .5 + .1 * 1.42 * math.tan(math.pi / 2 * (.5 - min(max(cover, 0), 1)) * 1.25) if 0 < cover < 1 else (.0 if cover >= 1 else 9.0)
    return 2.6 * np.maximum(dense - bound, 0) / .14 * (.4 + cover)


def _wide(a: np.ndarray, rows: np.ndarray, columns: np.ndarray) -> np.ndarray:
    """`a`, whose rows and columns stand evenly from 0 to 1, read at those places."""
    def along(t, at):
        x = np.clip(at, 0, 1) * (t.shape[0] - 1)
        i = np.minimum(x.astype(int), t.shape[0] - 2)
        f = (x - i).astype(np.float32).reshape(-1, *[1] * (t.ndim - 1))
        return t[i] * (1 - f) + t[i + 1] * f

    return along(along(a.astype(np.float32), rows).transpose(1, 0, 2), columns).transpose(1, 0, 2)


def sky(high: int, elevation: float, haze: float, cover: float, seed: int) -> np.ndarray:
    """The upper half of a picture of all directions, `high` rows of `4 * high` columns with the sun over the middle one."""
    # All but the clouds' own shapes is smooth, so it is worked out at fewer places: closer together near the horizon.
    v, w = np.linspace(0, 1, min(high, 160)), np.linspace(-1, 1, 321)
    up, aside = np.meshgrid(math.pi / 2 * v**1.6, math.pi * np.sign(w) * np.abs(w) ** 1.6, indexing="ij")
    ups, turn = math.pi / 2 - (np.arange(high) + .5) * math.pi / 2 / high, (np.arange(4 * high) + .5) * math.pi / 2 / high - math.pi
    rows, columns = (ups / (math.pi / 2)) ** (1 / 1.6), (np.sign(turn) * (np.abs(turn) / math.pi) ** (1 / 1.6) + 1) / 2
    light, _ = View(elevation, haze)(up, aside)
    if not cover:
        return np.maximum(_wide(light, rows, columns), 0)
    air, slope, r = _air(float(haze)), math.sin(elevation), GROUND + EYE
    before, passes = View(elevation, haze, CLOUDS)(up, aside)
    facing = np.cos(up) * np.cos(aside) * math.cos(elevation) + np.sin(up) * slope
    dip = math.sqrt(1 - (GROUND / (GROUND + CLOUDS)) ** 2)  # they see the sun for longer than one on the ground
    sun = air.sun(np.array([CLOUDS]), np.array([slope]))[0] * passes
    lit = max(slope + dip, 0.0) / (1 + dip) + .12
    round_ = air._read(air.rest, np.array([2.0]), np.array([slope]))[0] * passes
    before, behind, once, often, dim = (_wide(a, rows, columns) for a in (
        before, np.maximum(light - before, 0), .8 * sun * onwards(facing, .75)[..., None], sun * lit / math.pi, 1.6 * round_))
    mu = np.sin(ups)
    out = np.minimum(-r * mu + np.sqrt((r * mu) ** 2 - r * r + (GROUND + CLOUDS) ** 2), 400.0) * np.cos(ups)
    # Far away a row of the picture passes over many of them, so it has their mean.
    x, y = (np.outer(np.minimum(out, 150), f(turn)).astype(np.float32) for f in (np.sin, np.cos))
    deep = thickness(x, y, cover, seed)
    far = np.clip((out - 60) / 90, 0, 1)[:, None].astype(np.float32)
    deep = (deep * (1 - far) + far * -np.log(np.mean(np.exp(-deep[out < 150])) + 1e-6))[..., None].astype(np.float32)
    through = np.exp(-deep)
    veil = 1 - through
    # Scattered once, and seen so where it is thin; many times; and what the sky round it gives it.
    return np.maximum(before + behind * through + once * (deep * np.exp(-.55 * deep)) + often * (veil / (1 + .16 * deep)) + dim * veil, 0)
