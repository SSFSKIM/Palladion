"""What numbers given at even places are between two of them where they are a curve (common.fbs SamplesBetween.Curve), op for op as
the engine works it out: the slopes at the samples, and the cubics between them. For tables, grids, and the grids whose places
aren't even (`field.py`), whose slopes go by their distances."""

from __future__ import annotations

import functools
from itertools import permutations

import numpy as np


def curve(a, b, m, n, f):
    """A share `f` of the way from the sample `a` to `b`, whose slopes are `m` and `n` a step. Numbers, arrays or expressions."""
    d = b - a
    return a + f * (m + f * (3.0 * d - 2.0 * m - n + f * (m + n - 2.0 * d)))


def with_none_past(v: np.ndarray, axis: int) -> np.ndarray:
    """The samples as `slopes` takes them, of an axis that is held at its ends: two more at either, that aren't there."""
    wide = [(0, 0)] * v.ndim
    wide[axis] = (2, 2)
    return np.pad(np.asarray(v, np.float64), wide, constant_values=np.nan)


def slopes(v: np.ndarray, axis: int, apart: np.ndarray | None = None) -> np.ndarray:
    """The slope along `axis` at each sample of `v` but the first two and the last two there; one that isn't there is no finite
    number, and has none. A step, or `apart` from one to the next: then a step counts by how steep it is."""
    v = np.moveaxis(v, axis, 0)
    there = np.isfinite(v)
    with np.errstate(invalid="ignore", over="ignore"):
        step = np.where(there[1:] & there[:-1], np.diff(v, axis=0), np.nan)
        if apart is not None:
            apart = apart.reshape(-1, *[1] * (v.ndim - 1))
            step = step / apart
        far, before, after, beyond = step[:-3], step[1:-2], step[2:-1], step[3:]

        def most(near, next_, across):
            """How steep it is on one side: beside a level step what comes after it counts where the numbers turn back there."""
            return np.where((next_ < 0) & (across > 0) | (next_ > 0) & (across < 0), np.maximum(np.abs(near), np.abs(next_)), np.abs(near))

        held = 3 * np.minimum(most(before, far, after), most(after, beyond, before))
        if apart is None:
            mean = (before + after) / 2
        else:
            mean = (before * apart[1:-2] + after * apart[2:-1]) / (apart[1:-2] + apart[2:-1])
        out = np.maximum(-held, np.minimum(held, mean))
    out = np.where(np.isnan(before), np.where(np.isnan(after), 0.0, after), np.where(np.isnan(after), before, out))
    return np.moveaxis(np.where(there[2:-2], out, np.nan), 0, axis)


def numbers(v: np.ndarray, axes: tuple[int, ...], apart: dict | None = None) -> list[np.ndarray]:
    """The numbers at the samples of a grid whose axes are those of `v`: the k-th are the slopes along each of `axes` whose bit k has, the
    first the values themselves; along several, the mean over every order of them. `v` has two more samples at either end of each axis,
    as `slopes` takes them, and `apart` is that of an axis."""
    out = []
    for k in range(1 << len(axes)):
        along = [a for n, a in enumerate(axes) if k >> n & 1]
        w = v[tuple(slice(2, -2) if a in axes and a not in along else slice(None) for a in range(v.ndim))]
        orders = [functools.reduce(lambda w, a: slopes(w, a, (apart or {}).get(a)), order, w) for order in permutations(along)]
        out.append(sum(orders[1:], orders[0]) / len(orders))
    return out


def cell(at: list[list[np.ndarray]], share: list[np.ndarray]) -> np.ndarray:
    """A place in a cell of a grid, `share` of the way through it along each axis: `at[c][k]` are the numbers `k` of its corner `c`,
    whose bits say on which side of each axis it is. Where a share is 0 the corners after it aren't asked."""
    for f in share:
        at = [[np.where(f == 0, a[k], curve(a[k], b[k], a[k + 1], b[k + 1], f)) for k in range(0, len(a), 2)]
              for a, b in zip(at[::2], at[1::2], strict=True)]
    return at[0][0]
