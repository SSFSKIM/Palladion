"""The sea at a place as expressions: how high it stands, how it leans, how it carries a ship. The strongest of its waves are
summed for each asker, on the processor; the sheet's picture has them all."""

from __future__ import annotations

import math
from collections.abc import Callable
from dataclasses import dataclass

import numpy as np

from palladion import expr as X

from . import spectrum as W

MOST = 24000  # of the waves, how many are summed at the most, some 6 ns each (the processor adds up many terms of a loop at once)
LEFT = .006  # what share of the height's variance may be left out: a thirteenth of the height that a small thing sees
FOLLOWED = 260, 1500  # of them, how many carry the water to and fro, the long ones: while the place at rest is sought, and at last
DAMPED = .5  # how much the water about a body holds back what it does against it, 1 being where it no longer overshoots
ROUNDS = 3, 2  # by which the water that has come to a place is found: roughly, and at last


@dataclass(frozen=True)
class Body:
    """What floats: half its length and width (m), how deep it lies, and which way its length runs."""

    half: tuple[float, float] = (0.0, 0.0)
    draught: float = 0.0
    way: float = 0.0


class Waves:
    """Waves of one or more sets, each with its own amount and its own seconds: rows of (kx, ky, turns a second, then for each set
    the real and the imaginary part)."""

    def __init__(self, rows: np.ndarray, chop: float, depth: float, in_step: bool = False):
        self.rows, self.chop, self.depth, self.in_step = rows, chop, depth, in_step  # in step somewhere: none may be left out

    @classmethod
    def of(cls, tiles: W.Tiles, states: list, chop: float, depth: float, most: int = MOST) -> Waves:
        """The strongest waves of a sea. `states`: for each of its states the waves of its tiles."""
        rows = np.concatenate([cls.of_tile(length, turn, [s[i] for s in states], chop, depth, most).rows
                               for i, (length, turn) in enumerate(zip(tiles.lengths, tiles.turns))])
        return cls(rows[np.argsort(-np.hypot(rows[:, 3::2], rows[:, 4::2]).max(1))[:most]], chop, depth)

    @classmethod
    def of_tile(cls, length: float, turn: float, states: list, chop: float, depth: float, most: int = MOST, in_step: bool = False) -> Waves:
        """The same of one tile, `length` long and turned by `turn`."""
        cs = np.stack([c.ravel() for c in states])
        strong = np.abs(cs).max(0)
        pick = np.argsort(-strong)[:min(most, max(int(np.count_nonzero(strong)), 2))]
        _, (kx, ky) = W.lattice(W.N, length, turn)
        kx, ky = kx.ravel()[pick].astype(float), ky.ravel()[pick].astype(float)
        return cls(np.column_stack([kx, ky, W.frequency(np.hypot(kx, ky), depth), *(v for c in cs[:, pick].astype(complex) for v in (c.real, c.imag))]), chop, depth, in_step)

    def carried(self, body: Body) -> Waves:
        """The waves as a body follows them: it lies across the short ones, which then lift one end and sink the other, and a
        heavy one comes late and overshoots."""
        rows = self.rows.copy()
        c, s = math.cos(body.way), math.sin(body.way)
        a, b = (rows[:, 0] * c + rows[:, 1] * s) * body.half[0], (rows[:, 1] * c - rows[:, 0] * s) * body.half[1]
        amount = np.sinc(a / math.pi) * np.sinc(b / math.pi) * np.exp(-np.hypot(rows[:, 0], rows[:, 1]) * body.draught * .5)
        r = rows[:, 2] / math.sqrt(W.G / max(body.draught, 1e-3))
        amount = amount * (1 - 2j * DAMPED * r) / (1 - r**2 - 2j * DAMPED * r)  # e^(-i w t): what lags has a phase above 0
        for j in range(3, rows.shape[1], 2):
            v = (rows[:, j] + 1j * rows[:, j + 1]) * amount
            rows[:, j], rows[:, j + 1] = v.real, v.imag
        strong = np.hypot(rows[:, 3::2], rows[:, 4::2]).max(1) ** 2
        rows = rows[order := np.argsort(-strong)]
        if self.in_step:
            return Waves(rows[strong[order] > 0], self.chop, self.depth, True)
        held = np.cumsum(strong[order])
        return Waves(rows[: max(int(np.searchsorted(held, held[-1] * (1 - LEFT))) + 1, 2)], self.chop, self.depth)

    def summed(self, x, y, sets, *, lean: bool = False, most: int | None = None) -> tuple:
        """Of the water whose place at rest is (x, y): how far it is moved along x, along y, and up; with `lean` its slopes
        too. `sets`: (amount, seconds) for each."""
        n = len(self.rows)
        some = n if most is None else min(n, most)
        k = np.maximum(np.hypot(self.rows[:, 0], self.rows[:, 1]), 1e-9)
        table = X.SampledTable(0.0, n - 1.0, np.column_stack([self.rows, self.chop / k]))

        def wave(i, *so_far):
            kx, ky, w, chop = (X.sampled(table, i, c) for c in (0, 1, 2, self.rows.shape[1]))
            along = kx * x + ky * y
            re, im = 0.0, 0.0
            for s, (amount, seconds) in enumerate(sets):
                a, b = X.sampled(table, i, 3 + 2 * s), X.sampled(table, i, 4 + 2 * s)
                phase = along - w * seconds
                cos, sin = X.cos(phase), X.sin(phase)
                re, im = re + (a * cos - b * sin) * amount, im + (a * sin + b * cos) * amount
            more = (-im * chop * kx, -im * chop * ky, re, -im * kx, -im * ky)
            return tuple(v + m for v, m in zip(so_far, more))

        return X.loop(some, (0.0,) * (5 if lean else 3), wave)


def moved(groups: list, x, y, *, lean: bool = False, roughly: bool = False) -> tuple:
    """How the water whose place at rest is (x, y) is moved, along x, y and up; with `lean` its slopes along both too.
    `groups`: Waves, each with its sets."""
    each = [w.summed(x, y, sets, lean=lean, most=None if lean or w.in_step else FOLLOWED[not roughly]) for w, sets in groups]
    return tuple(sum(v[1:], v[0]) for v in zip(*each))


def rest(move: Callable, x, y, roughly: Callable | None = None) -> tuple:
    """The place at rest of the water that has come to (x, y), `move(x, y)` being how what was at rest there is moved, and `roughly`
    the same for less work."""
    rx, ry = x, y
    for by in (roughly or move,) * ROUNDS[0] + (move,) * ROUNDS[1]:
        dx, dy, *_ = by(rx, ry)
        rx, ry = x - dx, y - dy
    return rx, ry
