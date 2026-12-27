"""What lies behind the face in one view of a head and before it in the next: an ear, a lock, a knot of hair behind the cap.

Where the two views change places it is one shape in both (`twins`), and in the one a part of it is covered by what is drawn over it. In the other nothing is, so that
part would be there at once. Of a real head the edge of the cheek moves past the ear and uncovers it. So it does here: the part that was covered is folded onto the edge that
covers it (`uncovered`), where the two change, and opens from there as the head turns on, or closes as it comes."""

from __future__ import annotations

from typing import Callable, Mapping, NamedTuple, Sequence

import numpy as np

from .light import covered
from .meets import Lies, Toward, _colour
from .twins import CORNER, _walked, through

#: How many squares a part has along its longer side as it is looked at, how much of one is covered at the least that is behind something, and at how many places of each of
#: its cubics that is asked.
SQUARES, COVERS, FINE = 160, .5, 64
#: How many squares off the edge may be that it comes out from.
FAR = 2 * SQUARES
#: How thick what is uncovered may be, in widths of its line, to be left as it is; without a line in this share of its own size.
THICK, BARE = 1.0, .04


class Drawn(NamedTuple):
    """A path of a view where that changes places with another: its verbs and its points then, in the head; whether what lies behind it is out of sight; how wide its line
    is there; and what of the head it is, which the like of it in the other view is too."""

    verbs: np.ndarray
    points: np.ndarray
    covers: bool
    line: float
    what: object = None


def drawn(h, shape, lies: Lies, what: object, goes=None, whole: bool = False, nth: int = 0) -> Drawn:
    """`goes`: how it goes toward the other view (`meets.Toward`), of which it is the `nth`; None where it doesn't."""
    if goes is None:
        there = lies.there(shape.points)
    else:
        own, on = goes.halfway
        there = (shape.points + shape.weights @ own + goes.rows(shape.verbs, shape.points, whole, nth) @ on) @ lies.M.T + lies.t
    line = _colour(h, "stroke")
    return Drawn(shape.verbs, there, _colour(h, "fill")[3] > .9, line[4] * float(np.sqrt(abs(np.linalg.det(lies.M)))) if line[3] > 0 else 0.0, what)


def uncovered(mine: Drawn, over: Sequence[Drawn], its_over: Sequence[Drawn], about: int = 4) -> np.ndarray | None:
    """How far each point of a part goes so that nothing more of it is seen than of its like in the other view: what is drawn `over` it here and `its_over` there.
    None where that is next to nothing. `about`: how many squares round it are looked at."""
    from scipy import ndimage

    low, high = mine.points.min(0), mine.points.max(0)
    cell = max(float((high - low).max()), 1e-6) / SQUARES
    low, size = low - about * cell, np.ceil((high - low) / cell).astype(int) + 2 * about
    box, rows = (*low, *(low + size * cell)), (int(size[1]), int(size[0]))
    under = lambda them: np.max([np.zeros(rows), *(covered([(d.verbs, d.points)], box, rows)[::-1] for d in them if d.covers)], axis=0)  # noqa: E731
    itself = covered([(mine.verbs, mine.points)], box, rows)[::-1] if mine.covers else _along(mine, low, cell, rows)
    # What is over it in both only has another shape there. What is over it there and under it here has gone past it.
    past = np.zeros(rows)
    for what in {d.what for d in its_over if d.covers}:
        here, there = (under([d for d in them if d.what == what]) for them in (over, its_over))
        on = (itself > COVERS) & (there > COVERS)
        if (on & (here > COVERS)).sum() < .5 * on.sum():
            past = np.maximum(past, there)
    more = (itself > COVERS) & (past > COVERS) & (under(over) < COVERS)
    if not more.any():
        return None
    thick = 2 * float(ndimage.distance_transform_edt(np.pad(more, 1)).max()) * cell if mine.covers else float(more.sum()) * cell
    if thick < (THICK * mine.line if mine.line > 0 else BARE * SQUARES * cell):
        return None
    if (past > COVERS).all():  # the edge that it comes out from is farther off
        return uncovered(mine, over, its_over, FAR) if about < FAR else None
    behind = (itself > COVERS) & (past > COVERS)
    _, (r, c) = ndimage.distance_transform_edt(past > COVERS, return_indices=True)

    def edge(places: np.ndarray) -> np.ndarray:
        i, j = np.clip(np.rint((places - low) / cell - .5).astype(int), 0, size - 1).T
        return low + (np.stack([c[j, i], r[j, i]], 1) + .5) * cell

    hidden = lambda places: ndimage.map_coordinates(past, ((places - low) / cell - .5).T[::-1], order=1, mode="nearest") > COVERS  # noqa: E731
    return _folded(mine.points, hidden, edge, [low + loop * cell for loop in _around(behind)] if mine.covers else (), cell)


def _around(mask: np.ndarray) -> list[np.ndarray]:
    """The lines around the areas of a mask, each once round it, in squares from its corner."""
    m, after = np.pad(mask, 1).astype(np.int8), {}
    for down in (0, 1):  # along the tops and bottoms of the squares, then along their sides
        for y, x in np.argwhere(np.diff(m, axis=down)).tolist():
            step = ((x, y + 1), (x + 1, y + 1)) if not down else ((x + 1, y), (x + 1, y + 1))
            a, b = step if m[y + 1 - down, x + down] != down else step[::-1]
            after.setdefault(a, []).append(b)
    out = []
    while after:
        at = next(iter(after))
        loop = []
        while at in after:
            loop.append(at)
            to = after[at].pop()
            if not after[at]:
                del after[at]
            at = to
        out.append(np.array(loop, float) - 1)
    return out


def _other_way(line: np.ndarray, loops: Sequence[np.ndarray]) -> tuple[int, np.ndarray]:
    """The way from the beginning of a line to its end that goes the other way round the area of which it is an edge, and which area that is."""
    far = [[np.linalg.norm(loop - p, axis=1) for p in (line[0], line[-1])] for loop in loops]
    k = min(range(len(loops)), key=lambda k: far[k][0].min() + far[k][1].min())
    loop, a, b = loops[k], *(int(np.argmin(f)) for f in far[k])
    ways = [np.roll(loop, -a, axis=0)[:(b - a) % len(loop) + 1], np.roll(loop[::-1], -(len(loop) - 1 - a), axis=0)[:(a - b) % len(loop) + 1]]
    off = lambda way: float(np.mean(np.min(np.linalg.norm(way[:, None] - line[None, ::4], axis=2), axis=1)))  # noqa: E731
    return k, max(ways, key=off)


def _folded(points: np.ndarray, hidden: Callable, edge: Callable, loops: Sequence[np.ndarray], cell: float) -> np.ndarray | None:
    """How far the points of cubics that go on from one another move so that what of their line is `hidden` lies along the edge that hides it, the other way round the
    area of which it is the one side (`loops`), or, where nothing of it is seen, all of it at the nearest `edge`. A line without an area (no `loops`) is drawn as far as it is
    seen."""
    n = (len(points) - 1) // 3
    curves = np.stack([points[3 * k:3 * k + 4] for k in range(n)])
    line = _walked(curves, FINE)[:-1]
    far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(np.r_[line, points[-1:]], axis=0), axis=1))]
    out, closed, count, long = hidden(line), bool(np.linalg.norm(points[0] - points[-1]) < 1e-3 * far[-1]), len(line), far[-1]
    # How far along the outline each cubic begins, and which of those have a corner there, which stays one.
    at, (ends, begins) = far[np.arange(0, n + 1) * FINE], (curves[:, 3] - curves[:, 2], curves[:, 1] - curves[:, 0])
    turn = np.abs(np.angle(np.exp(1j * (np.arctan2(*begins.T[::-1]) - np.arctan2(*np.roll(ends, 1, axis=0).T[::-1])))))
    ties = {int(k): float(at[k]) for k in np.flatnonzero(turn > CORNER) if closed or k}
    if not out.any():
        return None
    if not loops:
        if out.all():
            return edge(line[count // 2:count // 2 + 1]) - points
        a, b = (float(far[k]) for k in (np.argmin(out), count - np.argmin(out[::-1])))
        ties = {0: a, **{k: s for k, s in ties.items() if a < s < b}, n: b}
        return _again(np.r_[line, points[-1:]], far, np.interp(np.arange(n + 1), list(ties), list(ties.values())), False) - points
    if out.all():
        goes = edge(np.r_[line, points[-1:]])
        return _again(goes, far, at, closed) - points
    goes, corners = np.r_[line, points[-1:]], []
    first = int(np.flatnonzero(~out)[0]) if closed else 0  # begun where it is seen, no run goes over the end
    starts, stops = (np.flatnonzero(np.diff(np.r_[False, np.roll(out, -first), False].astype(int)) == way) for way in (1, -1))
    sides: dict[int, list] = {}
    for on in ((first + np.arange(a, b)) % count for a, b in zip(starts, stops)):
        if not closed and (on[0] == 0 or on[-1] == count - 1):
            goes[on] = edge(line[on])
        elif len(on) > 2:
            area, way = _other_way(line[on], loops)
            sides.setdefault(area, []).append((on, way))
    for (on, way), *more in sides.values():
        if not more:  # of what goes across it, a lock over the middle of an ear, neither edge is one that it goes behind
            goes[on] = _evenly(np.r_[line[on[:1] - 1], way, line[(on[-1:] + 1) % count]], len(on), cell)
            corners += [float(far[on[0]]), float(far[(on[-1] + 1) % count])]
    if np.array_equal(goes[:-1], line):
        return None
    if closed:
        goes[-1] = goes[0]
    else:
        ties |= {0: 0.0, n: long}
    # Where it goes in and comes out the outline has a corner, so that there a cubic ends, the nearest one: those about it are as much longer or shorter.
    for s in sorted(set(corners)):
        off = np.abs(at[:n if closed else n + 1] - s)
        k = min((k for k in np.argsort(np.minimum(off, long - off) if closed else off)[:3].tolist() if k not in ties), default=None, key=lambda k: abs(at[k] - s))
        if k is not None:
            ties[k] = s if not closed or abs(at[k] - s) < long / 2 else s - long
    ks = np.array(sorted(ties))
    if len(ks):
        ss = np.array([ties[k] for k in ks])
        at = np.interp(np.arange(n + 1), *((np.r_[ks - n, ks, ks + n], np.r_[ss - long, ss, ss + long]) if closed else (ks, ss)))
    return _again(goes, far, at, closed) - points


def _again(line: np.ndarray, far: np.ndarray, at: np.ndarray, closed: bool) -> np.ndarray:
    """The points of cubics that go on from one another along a line, whose places are so `far` along it, and that begin and end `at` so far each."""
    put = lambda s: np.stack([np.interp(np.mod(s, far[-1]) if closed else s, far, v) for v in line.T], 1)  # noqa: E731
    begin, ends = at[:-1], at[1:]
    just = 1e-6 * far[-1]  # a corner belongs to both, each from its own side
    whole = through(put(begin + just), put(begin + .32 * (ends - begin)), put(begin + .68 * (ends - begin)), put(ends - just))
    whole[1:, 0] = whole[:-1, 3]
    if closed:
        whole[0, 0] = whole[-1, 3]
    return np.r_[whole[:1, 0], whole[:, 1:].reshape(-1, 2)]


def _evenly(places: np.ndarray, count: int, cell: float) -> np.ndarray:
    """So many places along a way from its first to its last, evenly, the way made smooth between them, which goes from square to square."""
    from scipy import ndimage

    far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(places, axis=0), axis=1))]
    many = max(int(far[-1] / cell), 8)
    p = np.stack([np.interp(np.linspace(0, far[-1], many), far, v) for v in places.T], 1)
    ends = np.linspace(p[0], p[-1], many)
    p = ends + np.stack([ndimage.gaussian_filter1d(np.pad(v, many, "reflect", reflect_type="odd"), 4)[many:-many] for v in (p - ends).T], 1)
    far = np.r_[0, np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]
    return np.stack([np.interp(np.linspace(0, far[-1], count + 2)[1:-1], far, v) for v in p.T], 1)


def _along(line: Drawn, low: np.ndarray, cell: float, rows: tuple) -> np.ndarray:
    """The squares that a line goes through."""
    from .parts import all_along

    out, at = np.zeros(rows), ((all_along(line.verbs, line.points) - low) / cell).astype(int)
    out[np.clip(at[:, 1], 0, rows[0] - 1), np.clip(at[:, 0], 0, rows[1] - 1)] = 1
    return out


def uncovers(order: Mapping[int, Sequence], twins: Sequence[tuple], goes: Mapping[tuple, tuple]) -> None:
    """Has each part that two views have come out from behind what covers it in the other. `order`: of each view what is drawn, back to front, by its name and `Drawn`;
    `twins`: the names of a part in the one view and in the other; `goes`: by the view and the name, the `Toward` of a part and what it was `put` by."""
    after = {k: {name: i for i, (name, _) in enumerate(them)} for k, them in order.items()}
    to = {}
    for a, b in twins:
        for (k, mine), (other, its) in ((a, b), (b, a)):
            over = [d for _, d in order[k][after[k][mine] + 1:]]
            its_over = [d for _, d in order[other][after[other][its] + 1:]]
            if (by := uncovered(order[k][after[k][mine]][1], over, its_over)) is not None:
                to[k, mine] = by
    for key, by in to.items():
        way, nth, own, other, at, same = goes[key]
        # The half of the way that is by how the other one bends goes by that at the edge, so that it is there however the head is held.
        near, off = other.back(at + by)
        there = np.linalg.norm(off, axis=1, keepdims=True) < .1 * np.linalg.norm(by, axis=1, keepdims=True)
        way.put(nth, own, other, at + 2 * by, np.where(there, near, same))  # it is half of the way there where they change


__all__ = ["Drawn", "drawn", "uncovered", "uncovers"]
