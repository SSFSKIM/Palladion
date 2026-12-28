"""What clouds are built from (C12): puffs, balls of mist whose common surface the engine gives its heads, and which a function
places. `P.Cloud`'s own kinds are the three functions at the end, made of the same words that a kind of one's own has."""

from __future__ import annotations

import functools
import math

import numpy as np

_ODD = (1 << 64) - 1


class _Lot:
    """Numbers by lot, the same on every machine."""

    def __init__(self, seed: int):
        self._s = (seed * 0x9E3779B97F4A7C15 + 0x1234567) & _ODD
        for _ in range(4):
            self(0, 1)

    def __call__(self, low: float, high: float) -> float:
        s = self._s
        s ^= s >> 12
        s = (s ^ (s << 25)) & _ODD
        s ^= s >> 27
        self._s = s
        return low + (high - low) * ((s * 0x2545F4914F6CDD1D & _ODD) >> 40) / 16777216


def _mix(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


class Puffs:
    """What a function that builds a cloud is given, `P.Cloud(plume)` with

        def plume(c):
            for k in range(40):
                c.puff((.02*k*k*c.lot(.8, 1), c.lot(-1, 1)*k/40, .2*k), .3 + .03*k, torn=k/40)

    Its lengths are the scene's, from the cloud's own `at`. `puff` places a ball of mist, `turret` a stack of them that boils up, and
    `shreds` torn bits beside it. `lot(a, b)` is a number between two by lot, another one at each call, and the same in the same cloud
    of the same `seed`. `wind` is the way that it blows, a vector one long.

    What it is like all over: `heads`, how wide the largest of the heads on it are, a share of the cloud's width (.1), or 0 for soft mist
    without a surface; `edge`, how soft it is, a share of those (.05); `thick`, how much of it lies in a line of sight through its whole
    width (1000: nothing shows through but at its rim; 3 is a veil); `ragged`, how much of what doesn't grow any more is torn (.8); and
    `base`, whether all of it ends flat at the height 0."""

    def __init__(self, seed: int = 1, wind=(1.0, 0.0), high: float = 1.0, _which: int = 3):
        self.lot = _Lot(seed * 16 + _which)
        self._lives = _Lot((seed * 16 + _which) ^ 0x6C69766573)
        self.seed = tuple(self.lot(0, 1) for _ in range(3))
        self.wind, self.high = np.array([*wind, 0.0]), high
        self.heads, self.edge, self.thick, self.ragged, self.base = .1, .05, 1000.0, .8, False
        self._rows: list[tuple] = []
        self._all = (0.0, 1.2, 1.2, 1.8)  # the life of a puff of which nobody says one

    # -- what lives ----------------------------------------------------------------------------------------------------------

    def life(self, soonest: float = 0.0, latest: float | None = None) -> tuple:
        """The ages, as `P.Cloud(age=)` counts them, at which a part is born, is full grown, begins to fray away and is gone: born by lot
        between two of them, and the rest by lot. Parts of one life come and go together."""
        lives = self._lives
        born, full, frays, lasts = lives(soonest, soonest if latest is None else latest), lives(1.05, 1.35), lives(1.05, 1.45), lives(.4, .55)
        return born, full, frays, frays + lasts

    def puff(self, at, radius: float, *, flat: float = 1, heads: float = 1, torn: float = 0, thin: float = 1, streaks: float = 0, life=None,
             rises=None, _spreads=(0.0, 0.0, 0.0), _drawn: float = 1) -> None:
        """A ball of mist at a point. `flat` is how high it is, of how wide; `heads` how high the heads on it stand, of as high as they
        may; `torn` goes from round heads, 0, to rags, 1; `thin` from nothing of it, 0, to all, 1; and `streaks` draws them out along
        the wind, as ice is high up. Of a cloud that grows `life` says when it comes and goes, and `rises` how far it comes by then, a
        vector: up from the height 0 unless it is stated."""
        x, y, z = map(float, at)
        self._rows.append((x, y, z, radius, flat, heads, torn, thin, streaks, *(life or self._all), *((0.0, 0.0, z) if rises is None else rises), *_spreads, _drawn))

    def turret(self, at, radius: float, top: float, *, lean=(0.0, 0.0), bulges: int = 7, least: float = .2, life=None) -> None:
        """A stack of puffs from a point up to the height `top`, wider below, with bulges on it, whose head is round. `lean` is how far it
        leans over for each unit of height, and `least` how small a bulge may be, of what it is on."""
        lot, life = self.lot, life or self.life()
        x, y, low = map(float, at)
        over = max(top - low, 1e-6)
        z, sx, sy = low + .25 * radius, 0.0, 0.0
        rises = (lean[0] * top, lean[1] * top, top)
        last = False
        while not last:
            now = radius * (1.16 - .3 * min(max((z - low) / over, 0), 1)) * lot(.82, 1.15)
            last = z + now >= top * .97
            if last:
                z = max(low + .1 * now, top - now)
            here = z - low
            mx, my, drawn = x + sx + lean[0] * here, y + sy + lean[1] * here, here / over
            self.puff((mx, my, z), now, life=life, rises=rises, _spreads=(sx, sy, 0.0), _drawn=drawn)
            for _ in range(bulges):
                up, a = lot(-.15, 1), lot(0, 2 * math.pi)
                level, size = math.sqrt(max(0.0, 1 - up * up)), now * lot(least, .55)
                ox, oy, oz = level * math.cos(a) * now * .85, level * math.sin(a) * now * .85, up * now * .85
                if z + oz - .6 * size > low:
                    self.puff((mx + ox, my + oy, z + oz), size, life=life, rises=rises, _spreads=(sx + ox, sy + oy, oz), _drawn=drawn)
            sx, sy = sx + lot(-1, 1) * (.22 * now), sy + lot(-1, 1) * (.22 * now)
            z += max(now * lot(.55, .8), (top - low) / 24)  # a tower four times as high as wide has so many on each other

    def shreds(self, many: int, wide: float, high: float, least: float = .015, most: float = .045) -> None:
        """Torn bits beside a cloud so wide and high, in small crowds, most of them low: what has come off it and is going. Their size is
        between two shares of the width."""
        lot, at = self.lot, (0.0, 0.0, 0.0)
        for k in range(many):
            angle, far, up, east, north, radius = lot(0, 2 * math.pi), .5 * wide * lot(1, 1.2), high * lot(.05, .6), lot(-1, 1), lot(-1, 1), wide * lot(least, most)
            step = 2.2 * most * wide
            if k % 3 == 0:
                at = here = (*self._round(angle, far), up)
            else:
                here = (at[0] + east * step, at[1] + north * step, at[2] + .3 * east * step)
            thin = lot(.12, .4)
            self.puff(here, radius, flat=.55, torn=1, thin=thin, life=self.life(.4, .8), rises=(0, 0, 0))

    # -- the outline of the named kinds, which is no circle ------------------------------------------------------------------

    _across, _along, _slender = (1.0, 0.0), (0.0, 1.0), 1.0

    def _turn(self, slender: float) -> None:
        a = self.lot(0, 2 * math.pi)
        self._across, self._along, self._slender = (math.cos(a), math.sin(a)), (-math.sin(a), math.cos(a)), slender

    def _round(self, angle: float, far: float) -> tuple[float, float]:
        c, s = math.cos(angle) * far, math.sin(angle) * self._slender * far
        return self._across[0] * c + self._along[0] * s, self._across[1] * c + self._along[1] * s

    # -- as a table ----------------------------------------------------------------------------------------------------------

    def columns(self) -> dict[str, np.ndarray]:
        """What the engine is told of it (package.fbs CloudOf), a row for each puff; what is as if nobody had said it is left out."""
        a = np.array(self._rows, np.float32)
        out = {"place": a[:, :3], "radius": a[:, 3], "flat": a[:, 4], "heads": a[:, 5], "torn": a[:, 6], "thin": a[:, 7], "streaks": a[:, 8],
               "life": a[:, 9:13], "rises": a[:, 13:16], "spreads": a[:, 16:19], "drawn": a[:, 19]}
        plain = {"flat": 1, "heads": 1, "torn": 0, "thin": 1, "streaks": 0, "rises": 0, "spreads": 0, "drawn": 1}
        return {name: v for name, v in out.items() if name not in plain or (v != plain[name]).any()}

    def box(self) -> tuple[np.ndarray, np.ndarray]:
        """The lowest and the highest corner of its puffs."""
        a = np.array([(x, y, z, r, r * flat) for x, y, z, r, flat, *_ in self._rows], float)
        reach = a[:, [3, 3, 4]]
        low, high = (a[:, :3] - reach).min(0), (a[:, :3] + reach).max(0)
        return np.array([*low[:2], max(low[2], 0.0) if self.base else low[2]]), high


# -- the named kinds, each a unit wide on the height 0 -------------------------------------------------------------------------
# What they are like, and why, is in docs/doperpowers/specs/2026-12-24-c12-densities-design.md, "A cloud, exactly".

def cumulus(c: Puffs) -> None:
    """The heap of a fine day."""
    # Through a droplet's cloud one sees some twenty metres: that is much of a heap a kilometre wide, whose edges are soft and whose
    # small heads the light goes through, and nothing of a mountain of cloud, which looks hard and white.
    c.heads, c.edge, c.thick, c.base = .16, .07, 400, True
    lot, high = c.lot, c.high
    c._turn(lot(.5, .8))
    lean = lot(-.15, .25), lot(-.1, .1)
    # Two or three heads side by side, one the highest, on a low bank of many smaller ones that ends in thin rims.
    heads, bank = 3, 13
    first, hand = lot(-.12, .12), -1 if lot(0, 1) < .5 else 1
    for k in range(heads + bank):
        head, by_lot, among = k < heads, lot(-1, 1), (k - heads + .5) / bank
        far = 0 if head else math.sqrt(among)
        radius = (.15 - .015 * k if head else _mix(.13, .075, far)) * lot(.85, 1.15)
        top = high * (1 if k == 0 else lot(.55, .9) if head else lot(.35, .7) * (1 - .6 * far * far))
        if head:
            u, v = hand * (first + (0, .21, -.24)[k] + .04 * by_lot), .05 * by_lot
            at = c._across[0] * u + c._along[0] * v, c._across[1] * u + c._along[1] * v
        else:
            at = c._round(2.39996 * k + .4 * by_lot, far * (.5 - radius))
        c.turret((*at, 0), min(radius, .55 * top + .1 * radius), top, lean=lean, bulges=6, least=.25, life=c.life(0, .05) if k == 0 else c.life(.05, .5))
    c.shreds(12, 1, high, .02, .06)


def _tower(c: Puffs, high: float, lean, slim: float) -> tuple:
    """A mountain of turrets; the life of its tallest."""
    lot = c.lot
    c._turn(lot(.6, .9))
    lean = lean[0] + lot(-.12, .12), lean[1] + lot(-.08, .08)
    towers, turrets, feet = 3, 14, 14
    tallest = c.life(.1, .15)
    # Three towers, each lower than the one before and apart from it, out of a crowd of turrets that comes half as high.
    first, hand = lot(0, 2 * math.pi), -1 if lot(0, 1) < .5 else 1
    for k in range(turrets):
        among, by_lot = (k - towers) / (turrets - towers), lot(-1, 1)
        angle = first + hand * (2.2 * k + .4 * by_lot) if k < towers else 2.39996 * k + .35 * by_lot
        far = lot(.1, .3) if k == 0 else lot(.5, .8) if k < towers else math.sqrt(among) * lot(.85, 1.1)
        radius = (.2 - .02 * k if k < towers else _mix(.19, .11, far)) * lot(.88, 1.14)
        top = high * (1 if k == 0 else lot(.62, .88) if k == 1 else lot(.45, .72) if k == 2 else lot(.3, .62) * (1 - .45 * far * far))
        c.turret((*c._round(angle, far * slim * (.5 - .8 * radius)), 0), min(radius, .7 * top), top, lean=lean, bulges=8, least=.2,
                 life=tallest if k == 0 else c.life(0, .5))
    for k in range(feet):  # its foot is flat, and ragged at the rim
        angle, far, radius = 2 * math.pi * (k + lot(0, .8)) / feet, lot(.2, .4), lot(.09, .14)
        up, flat, torn = .05 * high * lot(.2, 1), lot(.5, .8), lot(0, .55)
        c.puff((*c._round(angle, far), up), radius, flat=flat, torn=torn, life=c.life(0, .4), rises=(0, 0, 0))
    c.shreds(10, 1, .5 * high, .012, .035)
    return tallest


def congestus(c: Puffs) -> None:
    """A mountain of turrets."""
    c.heads, c.edge, c.thick, c.base = .1, .05, 1000, True
    _tower(c, c.high, (0, 0), 1)


def cumulonimbus(c: Puffs) -> None:
    """The storm's tower through its sheet of ice."""
    c.heads, c.edge, c.thick, c.base = .1, .05, 1400, True
    lot, high, wind = c.lot, c.high, c.wind
    side, up = np.array([wind[1], -wind[0], 0]), np.array([0, 0, 1.0])
    tower = _tower(c, high * .97, wind[:2] * .12, .85)
    ice = (.45, 1.6, 1.5, 2.0)  # its sheet begins where the tower has come so high, and spreads for as long as there is any of it;

    def up_with(share: float) -> np.ndarray:  # by then half as high as it will be, so what is higher in the end comes up in it
        return up * (high * max(share - .55, 0))
    head = wind * (.12 * high)  # where the tower goes through its sheet
    for _ in range(5):  # and still pushes up: a dome above it
        radius, x, y, z = lot(.09, .15), lot(-.1, .1), lot(-.1, .1), lot(.98, 1.05)
        c.puff(head + (x, y, high * z - .6 * radius), radius, life=tower, rises=(up + wind * .12) * high)
    # The tower opens into the sheet on all sides, like the mouth of a horn, more so down the wind.
    down, back, wide, deep = lot(1.5, 2.1), lot(.42, .6), lot(.6, .85), high * lot(.07, .1)
    rings, round_ = 8, 15
    for j in range(rings):
        k = (j + .5) / rings
        for n in range(round_):
            t, radius, flat = 2 * math.pi * (n + .5 * (j & 1) + lot(-.3, .3)) / round_, lot(.08, .12) * (1 + .35 * k), _mix(1, .45, k) * lot(.85, 1.1)
            out = np.array([math.cos(t), math.sin(t), 0]) * _mix(.16, .44, k * k) + wind * (.42 * k * k)
            top = _mix(.66, .945, k)
            c.puff(head + out + up * (high * top - .5 * radius * flat), radius, flat=flat, heads=_mix(1, .3, k), life=ice, rises=out + up_with(top))
    # The sheet: one flat body, flat above, thick at the tower and thinner toward its rim, that lies longer down the wind than against
    # it. Its rim is thick and lumpy against the wind, and down the wind it ends in threads.
    many, waves = 230, [(n, .3 / n * lot(.5, 1), lot(0, 2 * math.pi)) for n in (2, 3, 5, 7)]
    for k in range(many):
        s, t = math.sqrt((k + .5) / many), 2.39996 * k + lot(-.2, .2)
        with_it = .5 + .5 * math.cos(t)  # 0 against the wind, 1 with it
        rim = 1 + .5 * sum(a * math.sin(n * t + by) for n, a, by in waves)
        out = wind * (.5 * (down - back) * s * s + .5 * (down + back) * s * math.cos(t) * rim) + side * (wide * s * math.sin(t) * rim * (1 - .3 * with_it))
        ends = s ** 3 * with_it  # how much it is one of the threads at its end
        radius = _mix(.19, .1, s) * lot(.85, 1.15)
        tall = _mix(deep, _mix(.035, .008, with_it) * high, s ** .8) * lot(.9, 1.1)
        c.puff(head + out + up * (high * (.975 + .01 * s) - tall), radius, flat=tall / radius, heads=_mix(_mix(.5, .8, s * (1 - with_it)), .25, with_it * s),
               torn=min(1.1 * ends, .95), thin=1 - .96 * ends ** .7, streaks=min(3 * s * with_it, 1), life=ice, rises=out + up_with(.975))


KINDS = {"cumulus": (cumulus, .45, "fair", "the heap of a fine day"), "congestus": (congestus, 1.0, "towering", "a mountain of turrets"),
         "cumulonimbus": (cumulonimbus, 1.0, "storm", "the storm's tower through its sheet of ice")}  # its height of its width; its other name


@functools.lru_cache(maxsize=64)
def named(kind: str, high: float, seed: int, wind: tuple[float, float]) -> Puffs:
    """A cloud of a named kind, a unit wide."""
    made = Puffs(seed, wind, high, list(KINDS).index(kind))
    KINDS[kind][0](made)
    return made


__all__ = ["Puffs", "KINDS", "named"]
