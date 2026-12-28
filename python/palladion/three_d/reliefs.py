"""The kinds of relief that `P.Relief` works into a solid (`modelled.py`): each large things first, then what lies on them, and
the small only where the larger leaves it. The numbers are shares of the solid's own size."""

from __future__ import annotations

from typing import Callable, NamedTuple

import numpy as np

from .forms import Form, noise, shared, unit


class Made(NamedTuple):
    height: Callable  # places and ways out (n x 3) -> metres
    finest: float  # the size of the smallest thing in it that the mesh should show
    form: Form | None = None  # in place of the solid's own
    deep: float = 0.0  # about how far it goes; 0: not known


class Points(NamedTuple):
    """What a function of an author's is given."""

    place: np.ndarray
    normal: np.ndarray
    chance: np.ndarray


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def of(kind, form: Form, depth, size, seed: int, along) -> Made:
    if callable(kind):
        return Made(lambda p, n: kind(Points(p, n, np.random.default_rng(seed).random(len(p)))), (size or form.size / 8) / 12, deep=depth or 0.0)
    if kind not in _KINDS:
        raise ValueError(f"P.Relief({kind!r}): one of {', '.join(map(repr, _KINDS))}, or a function of its points")
    wide = form.high - form.low
    s = float(np.prod(np.maximum(wide, .15 * wide.max())) ** (1 / 3))  # as large as a cube of that much room, a plate a little larger
    for name, v in (("height", depth), ("size", size)):
        if v is not None and not v > 0:
            raise ValueError(f"P.Relief({name}={v!r}): metres, above 0")
    grain = np.eye(3)[int(np.argmax(wide))] if along is None else unit(np.asarray(along, float))
    return _KINDS[kind](form, s, depth, size, seed, grain)


def _stretched(p: np.ndarray, grain: np.ndarray, times: float) -> np.ndarray:
    """Places drawn together along the grain, so that what is laid on them is so many times as long as wide."""
    return p - (p @ grain)[:, None] * grain * (1 - 1 / times)


def _bent(p: np.ndarray, size: float, by: float, seed: int) -> np.ndarray:
    """Places moved a little by a noise, so that no two things of a pattern are alike (Quilez, "Domain Warping")."""
    return p + by * np.stack([noise(p + 31.7 * size * k, size, octaves=2, seed=seed + k) for k in range(3)], -1)


def _rock(form, s, depth, size, seed, grain):
    d, z = depth or .055 * s, size or .5 * s
    rng = np.random.default_rng(seed)
    # First what has broken off: flat faces, each through the outermost part of the solid in some direction.
    ways = unit(rng.normal(size=(15, 3)))
    ways[:, 2] *= .8
    ways = unit(ways)
    middle, half = (form.low + form.high) / 2, (form.high - form.low) / 2
    probe = middle + unit(rng.normal(size=(4000, 3))) * half * 1.8
    for _ in range(3):  # onto the skin
        off, out = form.at(probe)
        probe = probe - off[:, None] * out
    faces = []
    for w, share in zip(ways, rng.uniform(.45, .98, len(ways)) ** .6):
        reach = float(((probe - middle) @ w).max()) * share
        faces.append(Form((lambda w, reach: lambda p, way=True: ((p - middle) @ w - reach, np.broadcast_to(w, p.shape) if way else None))(w, reach),
                          form.low, form.high))
    broken = shared([form, *faces], .035 * s)._replace(fine=None)

    def height(p, n):
        q = _bent(p, z, .22 * z, seed + 11)
        large = noise(q, z, octaves=2, seed=seed + 1)
        steps = noise(q, .45 * z, "ridges", octaves=5, roughness=.55, seed=seed + 2)
        clefts = noise(_bent(_bent(p, .3 * z, .09 * z, seed + 12), .07 * z, .015 * z, seed + 13), (.9 * z, .9 * z, .55 * z), "cracks", octaves=1, seed=seed + 3)
        wide = smooth(-.05, .45, noise(p, .8 * z, octaves=2, seed=seed + 6))  # a cleft narrows to its end
        fine = noise(p, .10 * z, octaves=4, roughness=.6, seed=seed + 4)
        rough = smooth(-.3, .5, noise(p, .8 * z, octaves=2, seed=seed + 5))  # some faces lie rough and some smooth
        return d * (.55 * large + .75 * (steps - .5) * (.4 + .6 * rough) - .60 * wide * (1 - smooth(0, .015 + .055 * wide, clefts)) + .14 * fine * (.3 + .7 * rough))

    return Made(height, .10 * z / 3, broken, d)


def _stone(form, s, depth, size, seed, grain):
    d, z = depth or .03 * s, size or .6 * s

    def height(p, n):
        pits = 1 - smooth(.10, .42, noise(_bent(p, .1 * z, .03 * z, seed + 7), .085 * z, "cells", octaves=1, seed=seed + 2))
        some = smooth(.05, .5, noise(p, .5 * z, octaves=2, seed=seed + 3))
        return d * (noise(p, z, octaves=3, roughness=.35, seed=seed + 1) - .22 * pits * some + .05 * noise(p, .06 * z, octaves=2, seed=seed + 4))

    return Made(height, .085 * z / 4, deep=d)


def _clay(form, s, depth, size, seed, grain):
    d, z = depth or .018 * s, size or .16 * s

    def height(p, n):
        press = noise(_stretched(_bent(p, z, .25 * z, seed + 7), grain, .6), z, "cells", octaves=1, seed=seed + 1)
        return d * (.9 * smooth(0, .85, press) - .5 + .5 * noise(p, 2.6 * z, octaves=2, seed=seed + 2) + .10 * noise(_stretched(p, grain, .15), .12 * z, octaves=2, seed=seed + 3))

    return Made(height, z / 9, deep=d)


def _plaster(form, s, depth, size, seed, grain):
    d, z = depth or .007 * s, size or .30 * s

    def height(p, n):
        # Strokes of a trowel, each a little otherwise than the next: a flat with a ridge where it ended.
        q = _bent(p, 1.4 * z, .35 * z, seed + 7)
        stroke = noise(_stretched(q, grain, 2.2), z, "cells", octaves=1, seed=seed + 1)
        lies = noise(_stretched(q, grain, 2.2), z, "pieces", octaves=1, seed=seed + 1)
        scraped = noise(_stretched(p, grain, 9), .12 * z, octaves=2, seed=seed + 2)
        grit = smooth(.35, .6, noise(p, .035 * z, octaves=1, seed=seed + 5)) * smooth(0, .4, noise(p, .8 * z, octaves=2, seed=seed + 6))
        return d * (.7 * noise(p, 2.5 * z, octaves=2, seed=seed + 3) + .30 * (lies - .5) * (1 - smooth(.55, .9, stroke)) + .30 * smooth(.5, .85, stroke) + .10 * scraped - .25 * grit)

    return Made(height, z / 32, deep=d)


def _hammered(form, s, depth, size, seed, grain):
    d, z = depth or .012 * s, size or .11 * s

    def height(p, n):
        blows = noise(_bent(p, 2 * z, .2 * z, seed + 7), z, "cells", octaves=1, seed=seed + 1)
        return d * (np.minimum(blows, .8) ** 2 / .64 - .5 + .35 * noise(p, 5 * z, octaves=2, seed=seed + 2))

    return Made(height, z / 9, deep=d)


def _bark(form, s, depth, size, seed, grain):
    d, z = depth or .05 * s, size or .16 * s

    def height(p, n):
        q = _stretched(_bent(p, 1.6 * z, .35 * z, seed + 7), grain, 3.2)
        plates = noise(q, z, "cracks", octaves=1, seed=seed + 1)
        ridge = noise(_stretched(p, grain, 6), .35 * z, "ridges", octaves=4, roughness=.6, seed=seed + 2)
        return d * (smooth(0, .30, plates) - .6 + .5 * (ridge - .4) * smooth(.03, .25, plates) + .4 * noise(p, 4 * z, octaves=2, seed=seed + 3))

    return Made(height, z / 12, deep=d)


def _cracked(form, s, depth, size, seed, grain):
    d, z = depth or .02 * s, size or .2 * s

    def height(p, n):
        q = _bent(p, .6 * z, .12 * z, seed + 7)
        large, small = noise(q, z, "cracks", octaves=1, seed=seed + 1), noise(q, .42 * z, "cracks", octaves=1, seed=seed + 2)
        some = smooth(.0, .4, noise(p, 1.5 * z, octaves=1, seed=seed + 3))
        curl = smooth(0, .35, large)  # a flake's rim stands up a little as it dries
        return d * (-(1 - smooth(.0, .10, large)) - .45 * some * (1 - smooth(.0, .13, small)) + .22 * (1 - curl) + .15 * noise(p, .5 * z, octaves=3, seed=seed + 4))

    return Made(height, z / 34, deep=.4 * d)


def _concrete(form, s, depth, size, seed, grain):
    d, z = depth or .008 * s, size or .05 * s

    def height(p, n):
        def holes(size, much, k):
            r = noise(p, size, "cells", octaves=1, seed=seed + k)
            there = smooth(1 - much - .02, 1 - much + .02, noise(p, size, "pieces", octaves=1, seed=seed + k))
            return there * np.sqrt(np.maximum(1 - (r / .33) ** 2, 0))

        return d * (.5 * noise(p, 9 * z, octaves=3, seed=seed + 1) - 1.0 * holes(z, .14, 2) - .55 * holes(.5 * z, .18, 3) + .10 * noise(p, .5 * z, octaves=3, seed=seed + 4))

    return Made(height, .5 * z / 5, deep=d)


def _wood(form, s, depth, size, seed, grain):
    d, z = depth or .0045 * s, size or .09 * s

    def height(p, n):
        q = _bent(p, 5 * z, .8 * z, seed + 7)
        rings = noise(_stretched(q, grain, 14), z, octaves=1, seed=seed + 1)
        lines = np.abs(np.modf(6 + 3 * rings)[0] - .5) * 2  # where the year's rings come out at the skin
        pores = noise(_stretched(p, grain, 22), .16 * z, "ridges", octaves=2, seed=seed + 2)
        return d * (.8 * lines ** 1.5 - .5 * smooth(.55, .95, pores) + .5 * noise(p, (6 * z,) * 3, octaves=2, seed=seed + 3))

    return Made(height, .16 * z / 2, deep=d)


_KINDS = {"rock": _rock, "stone": _stone, "clay": _clay, "plaster": _plaster, "hammered": _hammered, "bark": _bark, "cracked": _cracked,
          "concrete": _concrete, "wood": _wood}
