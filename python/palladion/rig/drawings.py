"""Several drawings of one thing, and what stands between two of them: each drawing bends by its marks toward where the
others have theirs, and one of them is shown.

**What says how a thing stands is one weight a drawing**, together 1. At 1 on one drawing that drawing is seen as it was
drawn, bit for bit. Between two, each mark stands between its places on the two, and the drawing with the larger weight is
shown, bent there; where the weights pass each other the marks stand halfway, neither drawing is bent farther than that,
and the two change places. A weight above 1 goes on past a drawing, as an anticipation or an overshoot does. Weights add
and mix, so poses do, and whatever moves a value moves them: a play, a spring, a callback, another value.

**A mark that a drawing doesn't show** (the far eye in profile) is left out of what bends it. Where another drawing goes
toward this one, such a mark goes where the rest of that drawing carries it, or to the place given for it, a guess at
where it stands behind the others (`unseen`).

An outline of drawing d is then `rest + sum over the others e of w_e B_e`, B_e how far each of its points goes when d is
bent all the way to e's places: a core `LinearPath` with two columns for each other drawing, however many marks there
are. Marks that come later than the rest (a beard on a spring) take weights of their own, and a mark that is moved by
hand adds a column. Until one is moved its weight costs nothing."""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Iterable, Mapping, Sequence

import numpy as np

from palladion.core import Group, LinearPath, Tracker
from palladion.core.linear import AT_REST, outline_columns
from palladion.expr import eq, lift, where

from .bend import TOLERANCE, Bendable, Marks, bendables, once

Place = Sequence[float]


class DrawnKeys:
    """The drawings of one thing by name, each with the places of the same named marks: `places[drawing][mark]`, all in one
    space, in which the thing stands still. `unseen[drawing]` names marks whose place there is only a guess at something
    the drawing doesn't show; a mark without a place there may be left out."""

    def __init__(self, places: Mapping[str, Mapping[str, Place]], *, unseen: Mapping[str, Iterable[str]] | None = None):
        if not places:
            raise ValueError("drawings: give at least one, by name")
        self.names = tuple(places)
        self.places = {d: {m: np.array(tuple(p)[:2], dtype=np.float64) for m, p in places[d].items()} for d in self.names}
        self.unseen = {d: frozenset((unseen or {}).get(d, ())) for d in self.names}
        if extra := set(unseen or {}) - set(self.names):
            raise ValueError(f"unseen: no drawing is called {sorted(extra)[0]!r}; there are {', '.join(map(repr, self.names))}")
        for d in self.names:
            if odd := self.unseen[d] - self.places[d].keys():
                raise ValueError(f"unseen: the drawing {d!r} has no mark {sorted(odd)[0]!r}; leave out what it has no place for")
        #: Every mark some drawing shows, in the order they are named.
        self.marks = tuple(dict.fromkeys(m for d in self.names for m in self.shown(d)))
        self._bends = {d: Marks({m: self.places[d][m] for m in self.shown(d)}) for d in self.names}
        self._to = {d: self._aims(d) for d in self.names}

    def __len__(self) -> int:
        return len(self.names)

    def shown(self, drawing: str) -> tuple[str, ...]:
        """The marks that bend this drawing."""
        return tuple(m for m in self.places[drawing] if m not in self.unseen[drawing])

    def bend(self, drawing: str) -> Marks:
        return self._bends[drawing]

    def moves(self, drawing: str, other: str) -> np.ndarray:
        """How far each mark that `drawing` shows goes to stand as `other` has it: marks x 2."""
        return self._to[drawing][self.names.index(other)]

    def _aims(self, d: str) -> np.ndarray:
        own, rest = self.shown(d), self._bends[d].rest
        out = np.zeros((len(self.names), len(own), 2))
        for e, name in enumerate(self.names):
            if name == d:
                continue
            both = [k for k, m in enumerate(own) if m in self.places[name]]
            if not both:
                raise ValueError(f"the drawings {d!r} and {name!r} have no mark in common")
            goes = np.array([self.places[name][own[k]] for k in both]) - rest[both]
            if len(both) == len(own):
                out[e] = goes
            else:  # the rest of the drawing carries the others: a mark so placed changes nothing in the bend
                out[e] = Marks({own[k]: rest[k] for k in both}).weights(rest) @ goes
                out[e][both] = goes
        return out

    def farthest(self, drawing: str, others: Iterable[str] | None = None) -> float:
        """The longest way a mark of this drawing goes to another's places."""
        return max((float(np.linalg.norm(self.moves(drawing, e), axis=1).max()) for e in others or self.names if e != drawing),
                   default=0.0)

    def nodes(self, art: Mapping[str, Iterable[tuple]], weights: Mapping[str, object], *, keep, during, key: str = "drawings",
              moved: Mapping[str, tuple] | None = None, reach: float | None = None, tolerance: float = TOLERANCE) -> Group:
        """The thing in a scene: every drawing's shapes, `art[drawing]` as (fill, verbs, points) back to front, bent by `weights`, one
        a drawing, and only the drawing with the largest shown. It changes from one frame to the next, so a frame lies
        between two drawings nowhere. `keep` puts a tracker into the scene, `during` is all the time it is there. `moved`
        marks go so far besides in every drawing, `reach` at most: the end of a sleeve that stays with the arm."""
        if odd := set(art) ^ set(self.names):
            raise ValueError(f"{sorted(odd)[0]!r} is among the drawings' marks or among their shapes, and not in both")
        now, out = {d: once([(lift(weights[d]), 0.0)], keep, f"{key} weight {d}")[0][0] for d in self.names}, Group(key=key)
        moved = dict(zip(moved, once(list(moved.values()), keep, f"{key} moved"))) if moved else {}
        shown = Tracker(key=f"{key} shown")
        shown.step("value", lambda _: (largest([now[d] for d in self.names]), 0), during=during, hold=True)
        keep(shown)
        for i, d in enumerate(self.names):
            g = Group(key=f"{key} {d}")
            g.visible = where(eq(shown.read("value", 0), float(i)), 1.0, 0.0)
            for j, (fill, verbs, points) in enumerate(art[d]):
                n = self.outline(d, verbs, points, hands=tuple(moved), reach=reach, tolerance=tolerance).path([now], moved, key=f"{key} {d} {j}")
                n.fill_color, n.fill_opacity, n.stroke_opacity = fill, 1, 0
                g.add(n)
            out.add(g)
        return out

    def outline(self, drawing: str, verbs, points, *, late: Sequence[Iterable[str]] = (), hands: Sequence[str] = (),
                reach: float | None = None, tolerance: float = TOLERANCE) -> "DrawnOutline":
        """One outline of a drawing, in the marks' space, ready to follow the weights. `late`: sets of marks that take
        weights of their own. `hands`: the marks that are moved by hand besides, as far as `reach` (a quarter of the marks'
        spread unless given)."""
        return self.outlines(drawing, [(verbs, points)], late=late, hands=hands, reach=reach, tolerance=tolerance)[0]

    def outlines(self, drawing: str, of: Sequence[tuple], *, late: Sequence[Iterable[str]] = (), hands: Sequence[str] = (),
                 reach: float | None = None, tolerance: float = TOLERANCE) -> list["DrawnOutline"]:
        """`outline` of many, (verbs, points) each, worked out together."""
        bend, own = self._bends[drawing], self.shown(drawing)
        groups = [frozenset(g) for g in late]
        for g in (*groups, frozenset(hands)):
            if odd := g - set(self.marks):
                raise ValueError(f"no drawing shows a mark {sorted(odd)[0]!r}; there are {', '.join(self.marks)}")
        for a, g in enumerate(groups):
            if any(g & h for h in groups[:a]):
                raise ValueError("a mark comes late in one way: it is in two of the sets")
        when = np.array([next((g + 1 for g, names in enumerate(groups) if m in names), 0) for m in own])
        others = [e for e in self.names if e != drawing]
        moves = [np.where(when[:, None] == g, self.moves(drawing, e), 0) for g in range(len(groups) + 1) for e in others]
        held = [(m, own.index(m)) for m in hands if m in own]
        reach = bend.spread / 4 if reach is None else reach
        by_hand = [np.eye(len(own))[k][:, None] * (np.array(way) * reach) for _, k in held for way in ((1, 0), (0, 1))]
        whole = [sum(moves[g * len(others) + e] for g in range(len(groups) + 1)) for e in range(len(others))]
        going = [(i, m) for i, m in enumerate(moves) if np.any(m)]
        at = [(i // len(others), others[i % len(others)]) for i, _ in going]
        return [DrawnOutline(drawing, b, [b.weights @ m for _, m in going], at, {m: b.weights[:, k] for m, k in held}, frozenset(hands))
                for b in bendables(of, bend, moves=[m for m in (*moves, *whole, *by_hand) if np.any(m)], tolerance=tolerance)]


@dataclass(frozen=True)
class DrawnOutline:
    """An outline of one drawing: at rest `shape.points`, and `ways[i]` more (points x 2) for the weight that `at[i]` says,
    (which set of weights, 0 or a late one's number, and which drawing's), and `hands[mark]` times a mark's own move."""

    drawing: str
    shape: Bendable
    ways: list
    at: list
    hands: dict = field(default_factory=dict)
    free: frozenset = frozenset()  #: The marks it was told are moved by hand; one of them this drawing may not show.

    def _held(self, moved) -> list:
        moved = moved or {}
        if odd := set(moved) - self.free:
            raise ValueError(f"the mark {sorted(odd)[0]!r} is moved by hand: name it in the outline's `hands`")
        return [(m, by) for m, by in moved.items() if m in self.hands]

    def points(self, weights: Mapping[str, float] | Sequence[Mapping[str, float]], moved: Mapping[str, Place] | None = None):
        """Its points in numbers."""
        sets = [weights] if isinstance(weights, Mapping) else list(weights)
        out = self.shape.points.copy()
        for way, (g, e) in zip(self.ways, self.at):
            out += way * sets[g if g < len(sets) else 0].get(e, 0.0)
        for m, by in self._held(moved):
            out += np.outer(self.hands[m], tuple(by)[:2])
        return out

    def path(self, weights: Sequence[Mapping[str, object]], moved: Mapping[str, tuple] | None = None, **kw) -> LinearPath:
        """The core's node. `weights`: one set for the marks and one for each late set, a value for each drawing."""
        terms = [(outline_columns(self.shape.points), AT_REST)]
        if self.ways:
            values = [v for g, e in self.at for w in (weights[g][e],) for v in ((w, 0.0), (0.0, w))]
            terms.append((np.concatenate(self.ways, axis=1).astype(np.float32), values))
        if held := self._held(moved):
            terms.append((np.stack([self.hands[m] for m, _ in held], axis=1).astype(np.float32), [by for _, by in held]))
        return LinearPath(self.shape.verbs, terms, pieces=self.shape.pieces, **kw)


def switched(x, at: Sequence[float], values: Sequence[float]):
    """The first of the values until `x` comes to `at[0]`, the second from there to `at[1]`, and so on: at once, and exactly."""
    if len(values) == 1:
        return lift(float(values[0]))
    k = len(at) // 2
    return where(lift(x) >= float(at[k]) - 1e-6, switched(x, at[k + 1:], values[k + 1:]), switched(x, at[:k], values[:k + 1]))


def largest(weights: Sequence):
    """Which of the values is the largest, counted from 0; the first of several that are equal."""
    best, at = lift(weights[0]), lift(0.0)
    for i, w in enumerate(weights[1:], 1):
        more = lift(w) > best
        at, best = where(more, float(i), at), where(more, w, best)
    return at


def changes_at(places: Sequence[float]) -> list[float]:
    """Where along a row, by the drawings' places, each drawing comes to weigh more than the one before it (`along`): between places that
    aren't evenly apart, and before the first and the last of them, that isn't halfway."""
    slope, out = _row_slopes(np.asarray(places, float)), []
    for j, (a, b) in enumerate(zip(places, places[1:])):
        more = np.subtract(*(_piece(slope, j, w, b - a) for w in (j + 1, j)))
        out.append(a + (b - a) * min(r.real for r in np.roots(more[::-1]) if abs(r.imag) < 1e-9 and 0 <= r.real <= 1))
    return out


def _row_slopes(k: np.ndarray) -> np.ndarray:
    """Of every weight of a row at every place: the slope of the parabola through three neighbours."""
    d, unit, slope = np.diff(k), np.eye(len(k)), np.zeros((len(k), len(k)))
    chord = (unit[1:] - unit[:-1]) / d[:, None]
    slope[1:-1] = (chord[:-1] * d[1:, None] + chord[1:] * d[:-1, None]) / (d[:-1] + d[1:])[:, None]
    slope[0], slope[-1] = chord[0], chord[-1]
    return slope


def _piece(slope: np.ndarray, j: int, w: int, wide: float) -> tuple:
    """The weight `w` between the places `j` and `j + 1`, `wide` apart: the cubic's numbers from the constant one on."""
    a, b, m0, m1 = float(w == j), float(w == j + 1), slope[j, w] * wide, slope[j + 1, w] * wide
    return a, m0, 3 * (b - a) - 2 * m0 - m1, 2 * (a - b) + m0 + m1


def along(x, places: Sequence[float]) -> list:
    """The drawings' weights where they stand in a row at `places` and `x` says where between them: 1 on a drawing at its
    place, together 1 anywhere, without a corner as `x` passes a drawing, and on past the first and the last on the straight
    way there."""
    k = np.asarray(places, dtype=np.float64)
    n = len(k)
    if n == 1:
        return [lift(1.0)]
    if not np.all(np.diff(k) > 0):
        raise ValueError(f"the drawings' places along the row must rise, not {tuple(places)}")
    d = np.diff(k)
    slope, unit = _row_slopes(k), np.eye(n)
    x = lift(x)
    out = []
    for w in range(n):
        def line(j):  # on past the place j
            return float(unit[j, w]) + (x - float(k[j])) * float(slope[j, w]) if slope[j, w] else lift(float(unit[j, w]))

        value = line(n - 1)
        for j in reversed(range(n - 1)):
            c = _piece(slope, j, w, d[j])
            if any(c):
                u = (x - float(k[j])) / float(d[j])
                part = ((float(c[3]) * u + float(c[2])) * u + float(c[1])) * u + float(c[0])
            else:
                part = lift(0.0)
            value = where(x < float(k[j + 1]), part, value)
        out.append(where(x < float(k[0]), line(0), value))
    return out
