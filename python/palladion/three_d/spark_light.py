"""How much light `Sparks` give at each time, worked out as the scene is built (`Sparks.flicker`).

Of one spark the light goes with its brightness and with how large it is seen from no particular side: `width^2`, times a function of
the share of its life that is over. So what it burns between two times is a difference of that function's integral, and the light of all
in a part of a frame is their sum over those that live then. They are the table's own: each by its row, the turn and the seed."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import Op
from palladion.layout.ink import Unread, _Over
from palladion.theme.colors import srgb_to_linear
from palladion.timeline.moments import history

from . import sparks as S

_FINE = 48.0  # parts a second, at least: at 24 frames a second the light of an open shutter is one part
_STEPS = 1 << 14
_GRID = (np.arange(_STEPS) + .5) / _STEPS  # of a life
_SEEN = .2126, .7152, .0722  # how bright red, green and blue light are
_BORN = 1 << 16  # rows and turns taken at a time


def lots(seed: int, *of) -> np.ndarray:
    """`expr.random` of whole numbers from 0, for arrays at once."""
    full = np.uint64(0xFFFFFFFF)
    of = np.broadcast_arrays(*(np.asarray(v, np.uint64) for v in of))
    n = [*of, *(np.zeros_like(of[0]) for _ in range(3 - len(of)))]
    a, b, c = (((v ^ np.uint64(w)) * np.uint64(1664525) + np.uint64(1013904223)) & full for v, w in zip(n, (seed, 0, seed * 0x85EBCA6B & 0xFFFFFFFF)))
    a, b, c = a + b * c & full, b + c * a & full, c + a * b & full
    a, b, c = (v ^ v >> np.uint64(16) for v in (a, b, c))
    return ((a + b * c & full) >> np.uint64(8)).astype(float) * 2.0**-24


class _At(_Over):
    """An expression of the time alone, at many times at once."""

    def value(self, e, frame):
        if e.op == Op.Time:
            return self.params[0]
        if e.op == Op.Read:
            raise Unread("where something is")
        if e.op == Op.Random:
            return lots(e.index, *(np.floor(np.asarray(self.value(a, frame)) + .5) for a in e.args))
        return super().value(e, frame)


def flicker(compiler, node):
    lines = node.parent
    kind, table = node.kind, {c.name: c.values[:, 0] for c in lines.table.columns if c.values is not None}
    rows = len(table["spark"])
    bit = table.get("bit", np.zeros(rows)) > 0
    bursts = table.get("bursts", np.zeros(rows)) > 0
    begins, ends = S._from_to(next(c for c in lines.children if isinstance(c, S._Gate)))
    frame = compiler.core.frame / FLICKS_PER_SECOND
    spans, frames = S.shown(compiler, lines)
    part = frame / math.ceil(_FINE * frame - 1e-9)
    long = kind.lasts[1] + (S._BIT_LASTS[1] if bit.any() else 0.0)
    first, last = begins, ends + long
    if kind.turn is not None:
        first, last = max(begins, 0.0), min(last, (frames + 1) * frame)
    low = math.floor(first / part) - 1
    light = np.zeros(max(math.ceil(last / part), low + 1) + 1 - low)

    color = [float(v) for v in srgb_to_linear(tuple(S.fold(v) for v in lines.base("stroke_color")))]
    burnt = [_burnt(color, *of) for of in ((_GRID, 1 - _GRID ** 6), (S._BURSTS_AT * _GRID, 1 - (S._BURSTS_AT * _GRID) ** 6),
                                           (S._BURSTS_AT * _GRID, 1 - _GRID ** 2))]  # of one that goes out, one that bursts, a bit of it
    share = node.base("value")[1]
    share = history(compiler, share, node) if S.is_expr(share) else None
    turns = np.zeros(1)
    if kind.turn is not None:
        turns = np.arange(max(math.floor((first - long) / kind.turn), 0), math.ceil(min(ends, last) / kind.turn) + 2)
    for some in np.array_split(turns, math.ceil(len(turns) * rows / _BORN)):
        turn, row = (v.ravel() for v in np.meshgrid(some, np.arange(rows), indexing="ij"))
        phase = table["phase"][row]
        born = begins + phase * (ends - begins) if kind.turn is None else (turn - 1) * kind.turn + phase
        is_ = np.ones(len(born), bool) if kind.turn is None else (born >= begins) & (born < ends) & (born < last) & (born > first - long)
        spark = table["spark"][row]
        if share is not None:
            is_ &= lots(kind.seed, spark, turn, 5) < _of_the_time(share, np.maximum(born, 0.0), node.site)
        turn, row, born, spark = turn[is_], row[is_], born[is_], spark[is_]
        big, life = kind.of(lambda k: lots(kind.seed, spark, turn, k))
        area = kind.width(big) ** 2
        one = ~bit[row]
        for these, whole in ((one & ~bursts[row], burnt[0]), (one & bursts[row], burnt[1])):
            _add(light, low, part, born[these], life[these], area[these], whole)
        its = S._between(*S._BIT_LASTS, lots(kind.seed, row[~one], turn[~one], 40))
        _add(light, low, part, (born + life)[~one], its, area[~one] * S._BIT_WIDTH ** 2, burnt[2])

    if kind.turn is None:
        light /= max(light.max(), 1e-300)
    else:
        light /= _steady(kind, burnt, bursts[~bit].mean()) * (~bit).sum() / kind.turn
    at = (low + np.arange(len(light)) + .5) * part
    light[~np.any([(at >= a * frame) & (at < b * frame) for a, b in spans] or [np.zeros(len(at), bool)], axis=0)] = 0.0
    return X.sampled(X.SampledTable(at[0], at[-1], light), X.time())


def _burnt(color, x, left) -> np.ndarray:
    """What has burnt of one as wide as 1 that lives for a second, at each step of the grid: `x` is how far it has cooled there."""
    seen = sum(w * c for w, c in zip(_SEEN, S._tones(color, x)))
    return np.r_[0.0, np.cumsum(S._glows(x, left) * seen * S._shrunk(x) ** 2)] / _STEPS


def _add(light, low: int, part: float, born, life, area, burnt) -> None:
    """Adds to `light`, whose parts are `part` seconds long and the first the one of number `low`, that of each while it lives."""
    order = np.argsort(-life)
    born, life, area = born[order], life[order], area[order] * life[order] / part
    at = np.floor(born / part).astype(np.int64)
    was = np.zeros(len(born))
    while len(born):
        at += 1
        over = np.minimum((at * part - born) / life, 1.0)
        now = burnt[(over * _STEPS + .5).astype(np.int64)]
        k = at - 1 - low
        into = (k >= 0) & (k < len(light))
        light += np.bincount(k[into], (area * (now - was))[into], len(light))
        n = np.flatnonzero(over < 1.0)
        n = n[-1] + 1 if len(n) else 0  # the longest are first
        born, life, area, at, was = born[:n], life[:n], area[:n], at[:n], now[:n]


def _steady(kind, burnt, bursts: float) -> float:
    """What one gives on average over all that the lots may be, with its bits."""
    u = (np.arange(1024) + .5) / 1024
    big, life = kind.of(lambda k: u[:, None] if k == 0 else u[None, ::8])
    area = kind.width(big) ** 2
    bits = S._BITS * S._BIT_WIDTH ** 2 * area.mean() * S._between(*S._BIT_LASTS, u).mean() * burnt[2][-1]
    return (area * life).mean() * ((1 - bursts) * burnt[0][-1] + bursts * burnt[1][-1]) + bursts * bits


def _of_the_time(e, times: np.ndarray, site) -> np.ndarray:
    try:
        with np.errstate(all="ignore"):
            return np.broadcast_to(np.asarray(_At([times], {}).value(e, None), float), times.shape)
    except (Unread, KeyError):
        S._refuse("Sparks.flicker: their rate= follows something that isn't known before the film is drawn, so how much of their light "
                  "burns isn't either", "Let the rate follow a ValueTracker or a formula of the time, or give the lamp a strength by that "
                  "same value.", site)
