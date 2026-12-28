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

    def turret(self, at, radius: float, top: float, *, lean=(0.0, 0.0), bulges: int = 7, least: float = .2, old: float = 0, bulb: float = 0, life=None) -> None:
        """A stack of puffs from a point up to the height `top`, wider below, with bulges on it, whose head is round. `lean` is how far it
        leans over for each unit of height, and `least` how small a bulge may be, of what it is on. `old`, 0 to 1, is how long ago it
        stopped growing: it frays and lets the light through; and `bulb` how much wider its head is than what that stands on (.2: as
        a young one has it)."""
        lot, life = self.lot, life or self.life()
        x, y, low = map(float, at)
        over = max(top - low, 1e-6)
        z, sx, sy = low + .25 * radius, 0.0, 0.0
        rises = (lean[0] * top, lean[1] * top, top)
        last = False
        while not last:
            up = min(max((z - low) / over, 0), 1)
            now = radius * (1.16 - .3 * up + bulb * (.5 * up - .9 * math.sin(math.pi * min(1.25 * up, 1)))) * lot(.82, 1.15)
            last = z + now >= top * .97
            if last:
                z = max(low + .1 * now, top - now)
            here = z - low
            mx, my, drawn = x + sx + lean[0] * here, y + sy + lean[1] * here, here / over
            torn, thin = min(old * lot(.5, 1.1), 1), max(1 - .75 * old * lot(.5, 1.2), .1)
            self.puff((mx, my, z), now, torn=torn, thin=thin, life=life, rises=rises, _spreads=(sx, sy, 0.0), _drawn=drawn)
            for _ in range(bulges):
                up, a = lot(-.15, 1), lot(0, 2 * math.pi)
                level, size = math.sqrt(max(0.0, 1 - up * up)), now * lot(least, .55)
                ox, oy, oz = level * math.cos(a) * now * .85, level * math.sin(a) * now * .85, up * now * .85
                if z + oz - .6 * size > low:
                    self.puff((mx + ox, my + oy, z + oz), size, torn=min(torn * lot(.6, 1.5), 1), thin=max(thin * lot(.7, 1.1), .1) if old else 1, life=life,
                              rises=rises, _spreads=(sx + ox, sy + oy, oz), _drawn=drawn)
            sx, sy = sx + lot(-1, 1) * (.22 * now), sy + lot(-1, 1) * (.22 * now)
            z += max(now * lot(.55, .8), over / 24)  # a tower four times as high as wide has so many on each other

    def shreds(self, many: int, wide: float, high: float, least: float = .012, most: float = .045) -> None:
        """Torn bits beside a cloud so wide and high, in crowds of a few, each crowd of its own size and age, most of them low: what has come
        off it and is going. Their size is between two shares of the width."""
        lot, at, crowd, old = self.lot, (0.0, 0.0, 0.0), 1.0, 1.0
        for k in range(many):
            if k % 4 == 0:
                at = here = (*self._round(lot(0, 2 * math.pi), .5 * wide * lot(.95, 1.25)), high * lot(.03, .45))
                crowd, old = lot(.5, 1) ** 2, lot(.35, 1)
            else:
                step = 1.7 * most * wide * crowd
                here = (at[0] + lot(-1, 1) * step, at[1] + lot(-1, 1) * step, at[2] + lot(-.35, .35) * step)
            self.puff(here, wide * lot(least, most) * crowd, flat=lot(.45, .8), torn=min(old * lot(.7, 1.3), 1), thin=_mix(.6, .12, old), life=self.life(.4, .8), rises=(0, 0, 0))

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
    # small heads the light goes through, and little of a mountain of cloud, which looks hard and white.
    c.heads, c.edge, c.thick, c.base = .15, .06, 280, True
    lot, high = c.lot, c.high
    c._turn(lot(.45, .7))
    lean = lot(-.1, .35), lot(-.1, .1)
    # Two to four heaps in a row, one of them the highest and the youngest, each a head and what stands about it; low between them.
    many, first, hand = 2 + int(lot(0, 2.99)), lot(-.02, .16), -1 if lot(0, 1) < .5 else 1
    for k in range(many):
        u = hand * (first if k == 0 else (-1 if k % 2 else 1) * lot(.23, .36) * (1 if k < 3 else .4))
        v = lot(-.1, .1)
        old = lot(0, .1) if k == 0 else lot(0, .8)
        tall = high * (1 if k == 0 else lot(.35, .8))
        wide = (.135 if k == 0 else lot(.08, .115)) * lot(.9, 1.1)
        at = c._across[0] * u + c._along[0] * v, c._across[1] * u + c._along[1] * v
        c.turret((*at, 0), min(wide, .55 * tall + .1 * wide), tall, lean=lean, bulges=8, old=.6 * old, bulb=.1, life=c.life(0, .05) if k == 0 else c.life(.05, .5))
        for j in range(5):
            angle, far, radius, top = 2 * math.pi * (j + lot(0, .8)) / 5, wide * lot(.7, 1.4), wide * lot(.45, .8), tall * lot(.25, .72)
            c.turret((at[0] + far * math.cos(angle), at[1] + far * math.sin(angle), 0), min(radius, .6 * top), top, lean=lean, bulges=6, least=.22,
                     old=min(old * lot(.6, 1.6), 1), life=c.life(0, .5))
    bank = 16
    for k in range(bank):  # the low bank that all of it stands on, thin at its rim
        angle, far = 2.39996 * k + lot(-.3, .3), math.sqrt((k + .5) / bank)
        radius = _mix(.085, .05, far) * lot(.8, 1.2)
        c.turret((*c._round(angle, far * (.5 - radius)), 0), radius, max(high * lot(.12, .34) * (1 - .5 * far), .9 * radius), lean=lean, bulges=5, least=.25,
                 old=max(far * lot(-.3, .8), 0), life=c.life(.05, .5))
    c.shreds(16, 1, high, .012, .05)


def bank(c: Puffs) -> None:
    """Heaps in a loose row, as one sees them beyond the nearer ones: a unit long on the height 0, and a tenth of that high."""
    lot, many = c.lot, 11
    c.heads, c.edge, c.thick, c.base = .02, .06, 2000, True
    for k in range(many):
        wide, old = lot(.05, .13), lot(0, .8)
        x, y = (k + lot(.1, .9)) / many - .5, lot(-.11, .11)
        for j in range(5):
            angle, far = 2 * math.pi * (j + lot(0, .9)) / 5, (0 if j == 0 else wide * lot(.25, .5))
            radius, top = wide * (.2 if j == 0 else lot(.13, .2)), wide * (lot(.35, .6) if j == 0 else lot(.12, .35))
            c.turret((x + 1.5 * far * math.cos(angle), y + far * math.sin(angle), 0), min(radius, .8 * top), top, bulges=5, least=.25, old=.7 * old)


def _tower(c: Puffs, high: float, lean, slim: float) -> tuple:
    """A mountain of turrets; the life of its tallest."""
    lot = c.lot
    c._turn(lot(.55, .85))
    lean = lean[0] + lot(-.08, .2), lean[1] + lot(-.08, .08)
    tallest, hand = c.life(.1, .15), -1 if lot(0, 1) < .5 else 1
    # Towers in a row that is no line, each at its own age: the youngest is the highest, straight and hard, and the old lean and fray.
    towers = [(1, lot(-.04, .12), 1.0, .125, lot(0, .08)), (-1, lot(.16, .3), lot(.5, .84), .105, lot(0, .35)), (1, lot(.24, .36), lot(.34, .66), .1, lot(.05, .7)),
              (-1, lot(.34, .42), lot(.24, .5), .085, lot(0, .9)), (1, lot(.1, .2), lot(.4, .62), .11, lot(0, .3))]  # its side, how far, its height, its width, its age
    for k, (side, far, share, wide, old) in enumerate(towers):
        u, v = hand * side * far, lot(-.5, .5) * .34
        at = tuple((c._across[i] * u + c._along[i] * v) * slim for i in (0, 1))
        top, wide = high * share, wide * lot(.88, 1.14)
        own = lean[0] * (1 + old) + lot(-.05, .05), lean[1] * (1 + old) + lot(-.05, .05)
        c.turret((*at, 0), min(wide, .7 * top), top, lean=own, bulges=10, least=.18, old=.7 * old, bulb=.2, life=tallest if k == 0 else c.life(0, .5))
        shoulders = 5 if k < 3 else 3
        for j in range(shoulders):  # that came up beside it, each lower
            angle, radius, up, far = 2 * math.pi * (j + lot(0, .9)) / 5, wide * lot(.5, .85), top * lot(.3, .85), wide * lot(.6, 1.2)
            c.turret((at[0] + far * math.cos(angle), at[1] + far * math.sin(angle), 0), min(radius, .7 * up), up, lean=own,
                     old=min(max(old + lot(-.2, .35), 0), 1) * .7, bulb=.12, life=c.life(0, .5))
    crowd = 28
    for k in range(crowd):  # and the broad low mass that they come out of
        angle, far = 2.39996 * k + .4 * lot(-1, 1), math.sqrt((k + .5) / crowd)
        radius = _mix(.11, .065, far) * lot(.8, 1.2)
        top = high * lot(.16, .44) * (1 - .6 * far ** 3)
        c.turret((*c._round(angle, far * slim * (.5 - .7 * radius)), 0), min(radius, .7 * top), top, lean=lean, bulges=6, old=max(lot(-.4, .6) * far, 0), life=c.life(0, .5))
    c.shreds(20, 1, .6 * high, .01, .04)
    return tallest


def congestus(c: Puffs) -> None:
    """A mountain of turrets."""
    c.heads, c.edge, c.thick, c.base = .085, .05, 600, True
    _tower(c, c.high, (0, 0), 1)


def cumulonimbus(c: Puffs) -> None:
    """The storm's tower through its sheet of ice."""
    c.heads, c.edge, c.thick, c.base = .065, .055, 1000, True
    lot, high, wind = c.lot, c.high, c.wind
    side, up = np.array([wind[1], -wind[0], 0]), np.array([0, 0, 1.0])
    tower = _tower(c, high * .97, wind[:2] * .12, .9)
    ice = (.45, 1.6, 1.5, 2.0)  # its sheet begins where the tower has come so high, and spreads for as long as there is any of it;

    def up_with(share: float) -> np.ndarray:  # by then half as high as it will be, so what is higher in the end comes up in it
        return up * (high * max(share - .55, 0))
    head = wind * (.12 * high)  # where the tower goes through its sheet
    for _ in range(6):  # and still pushes up: a dome above it
        radius, x, y, z = lot(.07, .13), lot(-.1, .1), lot(-.1, .1), lot(.98, 1.06)
        c.puff(head + (x, y, high * z - .6 * radius), radius, life=tower, rises=(up + wind * .12) * high)
    # The tower opens into the sheet on all sides, like the mouth of a horn, more so down the wind, and its heads get smoother up there.
    down, back, wide, deep = lot(1.4, 2.0), lot(.4, .58), lot(.6, .85), high * lot(.07, .1)
    rings, round_ = 9, 17
    for j in range(rings):
        k = (j + .5) / rings
        for n in range(round_):
            t, radius, flat = 2 * math.pi * (n + .5 * (j & 1) + lot(-.3, .3)) / round_, lot(.07, .11) * (1 + .5 * k), _mix(1, .4, k) * lot(.85, 1.1)
            out = np.array([math.cos(t), math.sin(t), 0]) * _mix(.15, .42, k * k) + wind * (.4 * k * k)
            top = _mix(.66, .94, k)
            c.puff(head + out + up * (high * top - .5 * radius * flat), radius, flat=flat, heads=_mix(1, .15, k), life=ice, rises=out + up_with(top))
    # The sheet: ice, smooth and without heads but against the wind, flat above, thick at the tower; it lies longer down the wind than
    # against it, and there and to its sides it thins to a veil that nothing ends.
    many, waves = 420, [(n, .3 / n * lot(.5, 1), lot(0, 2 * math.pi)) for n in (2, 3, 5, 7, 11)]
    for k in range(many):
        s, t = ((k + .5) / many) ** .55, 2.39996 * k + lot(-.2, .2)
        with_it = .5 + .5 * math.cos(t)  # 0 against the wind, 1 with it
        rim = 1 + .5 * sum(a * math.sin(n * t + by) for n, a, by in waves)
        out = wind * (.5 * (down - back) * s * s + .5 * (down + back) * s * math.cos(t) * rim) + side * (wide * s * math.sin(t) * rim * (1 - .25 * with_it))
        far = s * (.45 + .55 * with_it)  # how far it is from where it is fed
        radius, tall = _mix(.17, .15, s) * lot(.8, 1.25), _mix(deep, .022 * high, min(1.15 * far, 1) ** .7) * lot(.85, 1.15)
        c.puff(head + out + up * (high * (.965 + .015 * s + lot(-.006, .006)) - tall), radius, flat=tall / radius, heads=_mix(.12 * (1 - far), .55, max(1 - 2.5 * with_it, 0) * s),
               torn=min(1.3 * max(far - .4, 0), .8), thin=max(max(1 - 1.05 * far, 0) ** 2.6 * lot(.5, 1.1), .0008), streaks=min(1.6 * far, 1), life=ice, rises=out + up_with(.975))


KINDS = {"cumulus": (cumulus, .45, "fair", "the heap of a fine day"), "congestus": (congestus, 1.0, "towering", "a mountain of turrets"),
         "cumulonimbus": (cumulonimbus, 1.0, "storm", "the storm's tower through its sheet of ice")}  # its height of its width; its other name


@functools.lru_cache(maxsize=64)
def named(kind: str, high: float, seed: int, wind: tuple[float, float]) -> Puffs:
    """A cloud of a named kind, a unit wide."""
    made = Puffs(seed, wind, high, list(KINDS).index(kind))
    KINDS[kind][0](made)
    return made


__all__ = ["Puffs", "KINDS", "named"]
