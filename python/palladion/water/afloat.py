"""The sea at a place as expressions: how high it stands, how it leans, how it carries a ship. The strongest of its waves are
summed for each asker, on the processor; the sheet's picture has them all."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from palladion import expr as X

from . import spectrum as W

STRONGEST = 220  # of the waves, how many are summed: they hold about nine tenths of a sea's height, the more the longer they are
ROUNDS = 4  # by which the water that has come to a place is found


@dataclass(frozen=True)
class Body:
    """What floats: half its length and width (m), how deep it lies, and which way its length runs."""

    half: tuple[float, float] = (0.0, 0.0)
    draught: float = 0.0
    way: float = 0.0


class Waves:
    """Waves of one or more sets, each with its own amount and its own seconds: rows of (kx, ky, turns a second, then for each set
    the real and the imaginary part)."""

    def __init__(self, rows: np.ndarray, chop: float, depth: float):
        self.rows, self.chop, self.depth = rows, chop, depth

    @classmethod
    def of(cls, tiles: W.Tiles, states: list, chop: float, depth: float, most: int = STRONGEST) -> Waves:
        """`states`: for each state of the sea the waves of its tiles."""
        rows = []
        for i, length in enumerate(tiles.lengths):
            cs = np.stack([s[i].ravel() for s in states])
            pick = np.argsort(-np.abs(cs).max(0))[:most]
            _, (kx, ky) = W.lattice(W.N, length, tiles.turns[i])
            rows.append(np.column_stack([kx.ravel()[pick], ky.ravel()[pick], *(v for c in cs[:, pick] for v in (c.real, c.imag))]))
        rows = np.concatenate(rows).astype(float)
        rows = rows[np.argsort(-np.hypot(rows[:, 2::2], rows[:, 3::2]).max(1))[:most]]
        w = W.frequency(np.hypot(rows[:, 0], rows[:, 1]), depth)
        return cls(np.column_stack([rows[:, :2], w, rows[:, 2:]]), chop, depth)

    def carried(self, body: Body) -> Waves:
        """The waves as a body follows them: it lies across the short ones, which then lift one end and sink the other, and a
        heavy one comes late and overshoots."""
        rows = self.rows.copy()
        c, s = math.cos(body.way), math.sin(body.way)
        a, b = (rows[:, 0] * c + rows[:, 1] * s) * body.half[0], (rows[:, 1] * c - rows[:, 0] * s) * body.half[1]
        amount = np.sinc(a / math.pi) * np.sinc(b / math.pi) * np.exp(-np.hypot(rows[:, 0], rows[:, 1]) * body.draught * .5)
        r = rows[:, 2] / math.sqrt(W.G / max(body.draught, 1e-3))
        amount = amount / (1 - r**2 - 2j * .35 * r)  # e^(-i w t): what lags has a phase above 0
        for j in range(3, rows.shape[1], 2):
            v = (rows[:, j] + 1j * rows[:, j + 1]) * amount
            rows[:, j], rows[:, j + 1] = v.real, v.imag
        return Waves(rows, self.chop, self.depth)

    def summed(self, x, y, sets, *, lean: bool = False) -> tuple:
        """Of the water whose place at rest is (x, y): how far it is moved along x, along y, and up; with `lean` its slopes
        too. `sets`: (amount, seconds) for each."""
        n = len(self.rows)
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

        return X.loop(n, (0.0,) * (5 if lean else 3), wave)

    def at(self, x, y, sets, *, lean: bool = False) -> tuple:
        """The same of the water that has come to (x, y), and its place at rest first."""
        rx, ry = x, y
        for _ in range(ROUNDS):
            dx, dy, *_ = self.summed(rx, ry, sets)
            rx, ry = x - dx, y - dy
        return rx, ry, self.summed(rx, ry, sets, lean=lean)
