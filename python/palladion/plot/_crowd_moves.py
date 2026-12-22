"""Which mark of a crowd goes to which place when a block changes its shape, on numbers alone.

**What the pairing is for.** All marks of a move leave together, travel straight and arrive
together. Two marks that lie `d` apart before and `e` apart after are then, a share `a` of the way,
`(1-a) d + a e` apart. Where `d . e >= 0` that never gets shorter than the hypotenuse of `(1-a) d`
and `a e`: at least `1/sqrt(2)` of the smaller of the two spacings, so marks of a radius up to
`CLEAR` of the spacing never touch. A pairing with `d . e >= 0` for every two marks is what
`pairs` finds. It is the one of least total squared travel, nearly: swapping the ends of two marks
with `d . e < 0` shortens that total, which is why the swaps end.

Each group is paired by itself, so this holds within one. Of two groups still in one rectangle a
mark or two may touch where they share a column; set apart first, they do not. A block that was turned
by less than a quarter comes near it too: a pair in it may graze, by a few hundredths of a width.

Many such marks move as one cloth that is stretched: there are no stripes and no parties, and ten
times the marks make the same picture."""

from __future__ import annotations

import numpy as np

CLEAR = .5 ** 1.5      # the largest radius, as a share of the spacing, at which moving marks stay apart
_MOMENTS = np.arange(1, 16) / 16
_REACH = .9            # of the spacing at a moment: two marks nearer than this may touch before the next
_ROUNDS = 200


def pairs(old: np.ndarray, new: np.ndarray, fine: tuple[float, float], laid: np.ndarray | None = None) -> np.ndarray:
    """For each mark at `old` (n, 2) the row of `new` (n, 2) it goes to. `fine` is the spacing of the
    marks before and after. `laid` are the marks of `old` in upright rows and columns, for a block
    that has been turned."""
    laid = _centred(old if laid is None else laid) / fine[0]
    old, new = _centred(old) / fine[0], _centred(new) / fine[1]  # in spacings
    if len(old) < 2:
        return np.arange(len(old))
    to = min((_by_lines(laid, new, axis) for axis in (0, 1)), key=lambda t: _travel(_fitted(laid, new), new, t))
    return _apart(old, new, to, fine)


def _centred(p):
    return p - (p.min(axis=0) + p.max(axis=0)) / 2


def _fitted(old, new):
    """`old` stretched to the size of `new`."""
    size, to = np.ptp(old, axis=0), np.ptp(new, axis=0)
    return old * np.where(size > 0, to / np.where(size > 0, size, 1), 1)


def _travel(old, new, to) -> float:
    return float(((new[to] - old) ** 2).sum())


def _by_lines(old, new, axis: int) -> np.ndarray:
    """The marks taken line by line along `axis`, and in each line of `new` along the other. A line of
    `old` that is shared by two lines of `new` gives them marks spread evenly over its length."""
    line, along = _rank(old[:, axis]), _rank(old[:, 1 - axis])
    order = np.lexsort((_spread(along), line))
    lines = _rank(new[:, axis])
    counts = np.bincount(lines)
    into = np.empty(len(old), dtype=int)
    into[order] = np.repeat(np.arange(len(counts)), counts)
    to = np.empty(len(old), dtype=int)
    to[np.lexsort((old[:, axis], along, into))] = np.lexsort((new[:, 1 - axis], lines))
    return to


def _rank(v) -> np.ndarray:
    return np.unique(np.round(v, 6), return_inverse=True)[1].reshape(-1)


def _spread(k) -> np.ndarray:
    """The van der Corput number of each index: any first part of them is spread evenly."""
    k, out, half = np.asarray(k).astype(np.int64).copy(), np.zeros(len(k)), .5
    while k.any():
        out += half * (k & 1)
        k >>= 1
        half /= 2
    return out


def _apart(old, new, to, fine) -> np.ndarray:
    """Swaps the ends of marks that would meet on the way, until none do."""
    n = len(old)
    for _ in range(_ROUNDS):
        i, j = _meeting(old * fine[0], new[to] * fine[1], fine)
        d, e = old[i] - old[j], new[to[i]] - new[to[j]]
        gain = -(d * e).sum(axis=1)
        bad = gain > 1e-9
        if not bad.any():
            break
        i, j, gain = i[bad], j[bad], gain[bad]
        # Each mark takes part in one swap at most: that of the greatest gain at both its marks.
        order = np.argsort(-gain, kind="stable")
        i, j = i[order], j[order]
        rank = np.arange(len(i))
        first = np.full(n, len(i))
        np.minimum.at(first, i, rank)
        np.minimum.at(first, j, rank)
        mine = (first[i] == rank) & (first[j] == rank)
        i, j = i[mine], j[mine]
        to[i], to[j] = to[j].copy(), to[i].copy()
    return to


def _meeting(old, new, fine):
    """The pairs of marks that come nearer than `_REACH` spacings to each other on the way."""
    found = []
    for a in _MOMENTS:
        reach = _REACH * ((1 - a) * fine[0] + a * fine[1])
        found.append(_near((1 - a) * old + a * new, reach))
    i, j = (np.concatenate(v) for v in zip(*found))
    k = np.unique(i * len(old) + j)
    return k // len(old), k % len(old)


def _near(p, reach):
    """The pairs of points nearer than `reach`, by a grid of cells that wide."""
    cell = np.floor((p - p.min(axis=0)) / reach).astype(np.int64) + 1
    wide = int(cell[:, 1].max()) + 2
    code = cell[:, 0] * wide + cell[:, 1]
    order = np.argsort(code, kind="stable")
    code = code[order]
    out_i, out_j = [], []
    for step in (0, 1, wide - 1, wide, wide + 1):  # the cell itself and half of those round it
        low, high = np.searchsorted(code, code + step, "left"), np.searchsorted(code, code + step, "right")
        if step == 0:
            low = np.arange(len(code)) + 1
        count = np.maximum(high - low, 0)
        i = np.repeat(np.arange(len(code)), count)
        j = np.arange(len(i)) - np.repeat(np.cumsum(count) - count, count) + np.repeat(low, count)
        a, b = order[i], order[j]
        near = ((p[a] - p[b]) ** 2).sum(axis=1) < reach * reach
        out_i.append(np.minimum(a, b)[near])
        out_j.append(np.maximum(a, b)[near])
    return np.concatenate(out_i), np.concatenate(out_j)


def meets(old: np.ndarray, new: np.ndarray, block: np.ndarray, reach: float, grown: float | None = None) -> bool:
    """Whether a mark on its straight way from its row of `old` to that of `new` comes within `reach` of
    one of `block`, marks in upright rows that stand still; `grown` is the reach where it arrives. With
    `old` equal to `new`, whether one stands there."""
    more = 0. if grown is None else grown - reach
    for low, high in _boxes(block):
        # Inside while each of these, a + b t, is above 0.
        a = np.hstack([old - low + reach, high + reach - old])
        b = np.hstack([new - old + more, old - new + more])
        with np.errstate(all="ignore"):
            at = -a / b
        enter = np.where(b > 0, at, np.where((b == 0) & (a <= 0), np.inf, 0)).max(axis=1)
        leave = np.where(b < 0, at, 1).min(axis=1)
        if (np.maximum(enter, 0) < np.minimum(leave, 1)).any():
            return True
    return False


def _boxes(block):
    """`block` as few boxes, each the rows that reach from one column to one other."""
    order = np.argsort(block[:, 1])
    x, y = block[order, 0], block[order, 1]
    starts = np.append(0, np.flatnonzero(np.diff(y) > 1e-6) + 1)  # of a row; its marks are level but for rounding
    spans = np.column_stack([np.minimum.reduceat(x, starts), np.maximum.reduceat(x, starts)])
    changes = np.append(0, np.flatnonzero((np.abs(np.diff(spans, axis=0)) > 1e-6).any(axis=1)) + 1)
    for a, b in zip(changes, np.append(changes[1:], len(spans))):
        yield np.array([spans[a, 0], y[starts[a]]]), np.array([spans[a, 1], y[starts[b - 1]]])
