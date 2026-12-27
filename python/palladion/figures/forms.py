"""The outer form of what a figure wears, where the whole figure is one skin: level by level its lines are followed and filled, so that what is asked is which of them go round
both legs, round one, or hang free, and never how its triangles hang together or what they are called.

`skirted` is for what goes round both legs, a gown, a coat, a tunic; `caped` for a sheet that hangs by itself. Both give a `Form`, and `sheet` its clean skin."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from palladion.three_d.even import Onto, edges_of, finer, parted, pieces
from palladion.three_d.solid import Cells, ball, drawn, neighbours, skin, swept, trimmed

#: How wide a cell is, in metres: two walls of a garment lie about two of them apart.
CELL = .005
#: What hangs below the last level at which a skirt is whole: a hem that is higher at one side.
_RAGGED = .16
#: As thin as this, half through, is cloth and no limb.
_THIN = .014
#: Half as wide as a slit is that is shut.
_SLIT = .025
#: And half as wide as a strip is that is none of it.
_STRIP = .018
#: By how much what hangs is wider at its hem than the legs that come out of it.
_LEAP = 2.0
#: How high a pocket in its side is that is no fold.
_POCKET = .08
#: A place in the middle of a garment that is not of it by its maker's names, and is no opening either, in m2.
_HOLE = .01
#: How often a sheet is smoothed.
_SOFT = 60


@dataclass
class Form:
    """`filled`: the garment and all within it; `wall`: which triangles of the figure's skin may be its outside; `body`: what is under it and beside it, filled; `limbs`: which
    triangles are those of a limb, under it and a little below; `gone`: those that the clean sheet stands for, and what lies within it; `low`, `high`: where it ends and where it is tightest."""

    cells: Cells
    filled: np.ndarray
    wall: np.ndarray
    body: np.ndarray
    limbs: np.ndarray
    gone: np.ndarray
    low: float
    high: float
    apart: np.ndarray | None = None  # of a sheet that hangs, what hangs by itself


@dataclass
class Level:
    """Where one level cuts the figure's skin. `turns`: how often each of its lines goes round either leg; `apart`: which are another garment's."""

    hit: np.ndarray
    line: np.ndarray
    whose: np.ndarray
    turns: np.ndarray
    area: np.ndarray
    apart: np.ndarray


def _level(P: np.ndarray, F: np.ndarray, of: np.ndarray, z: float):
    """Where a level cuts the skin: the triangles, a line across each that has the inside to its left as seen from above, and which hang together."""
    above = P[F][..., 2] > z
    hit = np.flatnonzero(above.any(1) & ~above.all(1))
    if not len(hit):
        return hit, np.zeros((0, 2, 2)), hit
    a = above[hit]
    lone = np.where(a.sum(1) == 1, a.argmax(1), (~a).argmax(1))
    q = P[F[hit]]
    rows = np.arange(len(hit))

    def at(j, k):
        x, y = q[rows, j], q[rows, k]
        t = (z - x[:, 2]) / (y[:, 2] - x[:, 2])
        return (x + t[:, None] * (y - x))[:, :2]

    line = np.stack([at(lone, (lone + 1) % 3), at(lone, (lone + 2) % 3)], 1)
    way = line[:, 1] - line[:, 0]
    out = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])[:, :2]
    wrong = way[:, 1] * out[:, 0] - way[:, 0] * out[:, 1] < 0
    line[wrong] = line[wrong][:, ::-1]
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    e = np.concatenate([of[hit, lone], of[hit, (lone + 2) % 3]])
    number, e = np.unique(e, return_inverse=True)
    f = np.tile(rows, 2)
    n = len(hit)
    whose = connected_components(coo_matrix((np.ones(len(e)), (f, n + e)), (n + len(number),) * 2), directed=False)[1][:n]
    return hit, line, np.unique(whose, return_inverse=True)[1]


def _round(line: np.ndarray, whose: np.ndarray, p: np.ndarray) -> np.ndarray:
    """How often each of the lines goes round a place, to its left above 0."""
    a, b = line[:, 0] - p, line[:, 1] - p
    return np.bincount(whose, np.arctan2(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0], (a * b).sum(1))) / (2 * np.pi)


def _disc(r):
    return ball(r)[:, :, int(np.floor(r))]


def _filled(cells, line, close):
    """A level's lines, and what they go round, though they gape by twice `close` cells."""
    from scipy import ndimage

    own = a = drawn(cells, line)
    if close:
        a = ndimage.binary_dilation(a, _disc(close + .3))
    a = ndimage.binary_fill_holes(a)
    return ndimage.binary_erosion(a, _disc(close + .3)) | own if close else a


def _around(a, cells, places):
    """The piece of a level that has some places in it, None where they lie in several or in none."""
    from scipy import ndimage

    name = ndimage.label(a)[0]
    at = [name[tuple(cells.of(p))] for p in places]
    return name == at[0] if at[0] and len(set(at)) == 1 else None


def _has(a, cells, places):
    """The pieces of a level that have any of some places in them."""
    from scipy import ndimage

    name = ndimage.label(a)[0]
    at = np.array([name[tuple(cells.of(p))] for p in places])
    return np.isin(name, at[at > 0])


def _between(stack: dict) -> None:
    """Puts what is missing of a stack of filled levels, by their numbers, in between those next to it."""
    from scipy import ndimage

    depth = lambda a: ndimage.distance_transform_edt(a) - ndimage.distance_transform_edt(~a)  # noqa: E731
    ks = sorted(stack)
    for a, b in zip(ks[:-1], ks[1:]):
        if b - a > 1:
            x, y = depth(stack[a]), depth(stack[b])
            for k in range(a + 1, b):
                stack[k] = x + (y - x) * (k - a) / (b - a) > 0


def _steady(stack: dict, much: float = .12) -> None:
    """Takes out of a stack the levels that are unlike those about them: things touch there that don't belong together, or there is a hole."""
    was = dict(stack)
    for k, a in was.items():
        beside = [was[j] for j in range(k - 12, k + 13) if j in was]
        if len(beside) > 6:
            like = np.mean(beside, 0) > .5
            if (like ^ a).sum() > much * like.sum():
                del stack[k]


class Levels:
    """A figure cut level by level. `S`: its triangles by what hangs together; `other`: which are of another garment, by its
    maker's names, and `unsure` those whose names say nothing of that; `legs`: each a
    hip, a knee and an ankle at rest; `under`: the points and triangles of the body under the clothes; `room`: places that its cells have to reach as well."""

    def __init__(self, P, S, other, unsure, legs, under, room=np.zeros((0, 3))):
        Q, T = under
        at, S = parted(P, S)  # walls that touch along an edge are two
        P = P[at]
        self.P, self.S, self.legs = P, S, legs
        self.cells = cells = Cells.about(np.concatenate([P[S].reshape(-1, 3), Q, room]), CELL)
        self.heights = cells.heights()
        self.hip, self.ankle = min(leg[0, 2] for leg in legs), max(leg[2, 2] for leg in legs)
        self.middle = (legs[0][0, :2] + legs[1][0, :2]) / 2
        of, ot = edges_of(S, len(P))[1], edges_of(T, len(Q))[1]
        self.at, self.under = {}, np.zeros(cells.shape, bool)
        for k, z in enumerate(self.heights):
            _, line, _ = _level(Q, T, ot, z)
            if len(line):
                from scipy import ndimage

                a = ndimage.binary_opening(_filled(cells, line, 1), _disc(3))
                self.under[:, :, k] = _has(a, cells, self.centres(z) if z < self.hip else [self.middle])
            hit, line, whose = _level(P, S, of, z)
            n = int(whose.max()) + 1 if len(whose) else 0
            if n:
                turns = np.stack([_round(line, whose, p) for p in self.centres(z)], 1)
                area = np.bincount(whose, line[:, 0, 0] * line[:, 1, 1] - line[:, 0, 1] * line[:, 1, 0], n) / 2
                long = np.linalg.norm(line[:, 1] - line[:, 0], axis=1)
                apart = (np.bincount(whose, other[hit] * long, n) > np.bincount(whose, ~(other | unsure)[hit] * long, n)) & ~(turns > .5).all(1)
                self.at[k] = Level(hit, line, whose, turns, area, apart)

    def centres(self, z):
        return [np.array([np.interp(z, leg[::-1, 2], leg[::-1, k]) for k in range(2)]) for leg in self.legs]

    def round_both(self, some: np.ndarray, low: float, high: float) -> float:
        """How much of the lines that go round both legs, between two heights, lies on some of the triangles."""
        out = 0.0
        for k, at in self.at.items():
            if low <= self.heights[k] <= high:
                on = (at.turns > .5).all(1)[at.whose] & some[at.hit]
                out += float(np.linalg.norm(at.line[on, 1] - at.line[on, 0], axis=1).sum())
        return out

    def limb(self, k):
        """Which of a level's lines go round one leg alone."""
        at, z = self.at[k], self.heights[k]
        if z >= self.hip:
            return np.zeros(len(at.area), bool)
        n, mid = len(at.area), at.line.mean(1)
        long = np.linalg.norm(at.line[:, 1] - at.line[:, 0], axis=1)
        round_ = np.bincount(at.whose, long, n)
        middle = np.stack([np.bincount(at.whose, long * mid[:, k], n) / np.maximum(round_, 1e-12) for k in range(2)], 1)
        far = np.zeros(n)
        np.maximum.at(far, at.whose, np.linalg.norm(at.line - middle[at.whose][:, None], axis=2).max(1))
        off = np.min([np.linalg.norm(middle - p, axis=1) for p in self.centres(z)], 0)
        return (at.area > .0015) & (at.area > .012 * round_) & (far < .16) & (off < .1) & ~(at.turns > .5).all(1)

    def both_legs(self):
        """Both legs filled, below the hips: as they are drawn, and the body's under the clothes where they aren't; what is missing is between the next ones."""
        out = np.zeros(self.cells.shape, bool)
        ks = [k for k in range(len(self.heights)) if self.heights[k] < self.hip]
        for s in range(2):
            own = {}
            for k in ks:
                here, other = self.centres(self.heights[k])[s], self.centres(self.heights[k])[1 - s]
                a = np.zeros(self.cells.shape[:2], bool)
                if k in self.at:
                    at, limb = self.at[k], self.limb(k)
                    for i in np.flatnonzero(limb):
                        q = at.line[at.whose == i]
                        mid = q.mean((0, 1))
                        if np.linalg.norm(mid - here) < np.linalg.norm(mid - other):
                            a |= _filled(self.cells, q, 1)
                if not a.any():
                    a = _has(self.under[:, :, k], self.cells, [here])
                if a.any():
                    own[k] = a
            _between(own)
            for k, a in own.items():
                out[:, :, k] |= a
        return out


def _hem(L: Levels, got: dict, low: int) -> int | None:
    """The lowest level from which something hangs about the legs. Thighs that touch, or trousers above where they part, go round both legs too, and are no wider
    than the legs just below them: a hem is where the girth leaps."""
    def legs(k):
        """What there is at a level of the two legs alone."""
        if k not in L.at:
            return 0.0
        at, limb = L.at[k], L.limb(k)
        return float(at.area[limb].sum()) if limb.sum() > 1 else 0.0

    back = int(.03 / CELL)
    size = {k: a.sum() * CELL**2 for k, a in got.items() if k >= low} | {k: s for k in range(low - 3 * back, low) if (s := legs(k)) > 0}
    for k in sorted(k for k in got if k >= low and L.heights[k] < L.hip):
        before = [size[j] for j in range(k - 3 * back, k) if j in size]
        if not before or size[k] > _LEAP * min(before):
            return k
    return None


def skirted(L: Levels, tall: float) -> Form | None:
    """What goes round both legs at once."""
    from scipy import ndimage

    cells, heights, hip = L.cells, L.heights, L.hip
    filled, body, got_ = np.zeros(cells.shape, bool), L.both_legs(), {}
    for k, at in L.at.items():
        z = heights[k]
        if z >= hip:
            body[:, :, k] |= L.under[:, :, k]
        places = L.centres(z) if z < hip else [L.middle]
        line = at.line[~at.apart[at.whose]]
        some = []
        for close in (0, 1, 2, 4, 6):
            a = _filled(cells, line, close)
            got = _around(a | body[:, :, k], cells, places)
            if got is not None and z < hip and not (at.turns > .5).all(1).any():  # two trouser legs that touch are no skirt
                got = None if got.sum() < 1.25 * body[:, :, k].sum() else got
            if got is not None:
                some.append(got)
                if z >= hip:
                    break
        if some:  # the least that has to be closed for all within it to be shut in
            got_[k] = next(a for a in some if a.sum() > .96 * some[-1].sum())
    _steady(got_)
    whole = np.array(sorted(got_))
    if not len(whole) or heights[whole[0]] >= hip:
        return None
    gaps = np.flatnonzero(np.diff(whole[heights[whole] < hip + CELL]) > 8)
    low = whole[gaps[-1] + 1] if len(gaps) else whole[0]
    low = _hem(L, got_, low)
    if low is None or hip - heights[low] < .18 * (hip - L.ankle):  # where trousers part
        return None
    got_ = {k: a for k, a in got_.items() if k >= low}
    _between(got_)
    for k, a in got_.items():
        filled[:, :, k] = a
    girth, whole = {k: a.sum() for k, a in got_.items()}, sorted(got_)
    over = [k for k in whole if hip - .02 <= heights[k] < hip + .13 * tall]
    high = next(k for k in over if girth[k] <= 1.06 * min(girth[j] for j in over))

    # Below the level where it is whole parts of it hang on, thin and under what is there already.
    edge = filled[:, :, low] & ~ndimage.binary_erosion(filled[:, :, low], iterations=2)
    sweep, arcs = [], {}
    for k in range(low - 1, max(low - int(_RAGGED / CELL), 0), -1):
        if (at := L.at.get(k)) is None:
            break
        some, near = np.zeros_like(edge), ndimage.binary_dilation(edge, _disc(4))
        for i in np.flatnonzero(~(np.abs(at.turns) > .5).any(1) & ~at.apart):
            q = at.line[at.whose == i]
            long = np.linalg.norm(q[:, 1] - q[:, 0], axis=1).sum()
            a = drawn(cells, q)
            if long > .02 and abs(at.area[i]) < _THIN * long and (a & near).sum() > .3 * a.sum():
                some |= ndimage.binary_closing(a)
                arcs[k] = arcs.get(k, False) | (at.whose == i)
        if (round_ := (np.abs(at.turns) > .5).any(1) & ~at.apart).any():  # a hem that is welded to a leg is one line with it: what of that is thin
            q = at.line[on := round_[at.whose]]
            a = _filled(cells, q, 0)
            a &= ~ndimage.binary_opening(np.pad(a, 4), _disc(_THIN / CELL + .5))[4:-4, 4:-4]
            name, n = ndimage.label(a, np.ones((3, 3)))
            a &= (np.bincount(name.reshape(-1), (a & near).reshape(-1), n + 1) > .3 * np.maximum(np.bincount(name.reshape(-1), minlength=n + 1), .02 / CELL * 3))[name]
            if a.any():
                some |= a
                i = cells.of(q.mean(1))
                on[on] = ndimage.binary_dilation(a)[i[:, 0], i[:, 1]]
                arcs[k] = arcs.get(k, False) | on
        if not some.any():
            if k < min([low, *arcs]) - 4:
                break
            continue
        edge = some
        places, c = np.stack(np.nonzero(some), 1) * CELL + cells.low[:2], np.stack(L.centres(heights[k]))
        near = c[((places[:, None] - c) ** 2).sum(2).argmin(1)]
        sweep.append([np.column_stack([q, np.full(len(q), heights[k])]) for q in (places, near)])
    for k in range(low, len(heights)):  # a flap's edge that stands off, a button, a pocket's lid are drawn over it and are no fold of its; nor is a slit
        if filled[:, :, k].any():
            filled[:, :, k] = ndimage.binary_closing(np.pad(ndimage.binary_opening(filled[:, :, k], _disc(3)), 4), _disc(3))[4:-4, 4:-4]
    # Nor is a pocket that is shut above and below, where a deep fold is followed at some levels and not at the next: it would gape when the cloth bends.
    n, line = int(_POCKET / CELL), np.ones((1, 1, int(_POCKET / CELL) + 1), bool)
    filled[:, :, low:] |= ndimage.binary_closing(np.pad(filled, ((0, 0), (0, 0), (n, n))), line)[:, :, n:-n][:, :, low:]
    if sweep:
        filled |= swept(cells, *(np.concatenate(x) for x in zip(*sweep)))
    lowest = min([low, *arcs])

    # Which triangles are the outside of it: what faces out of the filled form, near its edge.
    wall, limbs = (np.zeros(len(L.S), int) for _ in range(2))
    ways = np.cross(L.P[L.S[:, 1]] - L.P[L.S[:, 0]], L.P[L.S[:, 2]] - L.P[L.S[:, 0]])[:, :2]
    ways /= np.maximum(np.linalg.norm(ways, axis=1, keepdims=True), 1e-300)
    for k, at in L.at.items():
        if k < lowest - int(.25 / CELL) or heights[k] > heights[high] + .2:
            continue
        limb = L.limb(k)[at.whose]
        np.add.at(limbs, at.hit, np.where(limb, 1, -1))
        if k < lowest:
            continue
        mid, way = at.line.mean(1), ways[at.hit]
        if k >= low:
            f = filled[:, :, k]
            deep = ndimage.distance_transform_edt(f)
            here, beyond = cells.of(mid), cells.of(mid + 2 * CELL * way)
            out = (deep[here[:, 0], here[:, 1]] < 5) & ndimage.binary_dilation(f, _disc(5))[here[:, 0], here[:, 1]] & (deep[beyond[:, 0], beyond[:, 1]] <= np.minimum(deep[here[:, 0], here[:, 1]], 1)) & ~at.apart[at.whose]
        else:
            c = np.stack(L.centres(heights[k]))
            near = c[((mid[:, None] - c) ** 2).sum(2).argmin(1)]
            out = arcs[k] & (((mid - near) * way).sum(1) > 0) if k in arcs else np.zeros(len(mid), bool)
        np.add.at(wall, at.hit, np.where(out, 2, -1))

    # Beside it, above and below, the figure as it is; and what is under it has a little room.
    for k, at in L.at.items():
        if k > high or k < lowest - 4:
            body[:, :, k] |= _filled(cells, at.line[~at.apart[at.whose]], 1)
        else:
            a = _filled(cells, at.line[~at.apart[at.whose]], 1)
            a &= ~_has(a, cells, [*L.centres(heights[k]), L.middle])
            body[:, :, k] |= ndimage.binary_opening(a & ~filled[:, :, k], _disc(3))
        if lowest <= k and filled[:, :, k].any():
            body[:, :, k] &= ~(filled[:, :, k] & ~ndimage.binary_erosion(filled[:, :, k], _disc(2.3)))
    within = ndimage.binary_dilation(filled, ball(2.3))
    c = cells.of(L.P[L.S].mean(1))
    lowest_of = L.P[L.S][..., 2].min(1)
    gone = (wall > 0) & (lowest_of < heights[high]) | within[c[:, 0], c[:, 1], c[:, 2]] & (c[:, 2] < high) & (limbs <= 0)
    return Form(cells, filled, wall > 0, _lumps(body), limbs > 0, gone, float(heights[lowest]), float(heights[high]))


def joined(form: Form, P: np.ndarray, F: np.ndarray) -> bool:
    """Puts a mesh that reaches into the body into one with it, a hand and its arm: in the notch between two solids that are one in the other cloth is caught."""
    from scipy import ndimage

    cells, of, a = form.cells, edges_of(F, len(P))[1], np.zeros(form.cells.shape, bool)
    low, high = cells.of(P[F].min((0, 1))), cells.of(P[F].max((0, 1)))
    for k in range(low[2], high[2] + 1):
        line = _level(P, F, of, cells.heights()[k])[1]
        if len(line):
            a[:, :, k] = _filled(cells, line, 1)
    here = tuple(slice(max(a_ - 10, 0), b + 11) for a_, b in zip(low, high))
    a, body, filled = a[here], form.body[here], form.filled[here]
    meets = bool((ndimage.binary_dilation(a, ball(2.3)) & body).any())
    if meets:
        body |= ndimage.binary_closing(np.pad(a | body, 4), ball(3))[4:-4, 4:-4, 4:-4] & ndimage.binary_dilation(a, ball(4)) & ~ndimage.binary_dilation(filled, ball(1.8))
    return meets


def without(form: Form, P: np.ndarray, some: np.ndarray) -> None:
    """Takes out of the body what lies nearest to some of the skin's points."""
    from scipy.spatial import cKDTree

    i = np.stack(np.nonzero(form.body), 1)
    out = i[some[cKDTree(P).query(form.cells.low + CELL * i, workers=4)[1]]]
    form.body[out[:, 0], out[:, 1], out[:, 2]] = False
    form.body = _lumps(form.body)


def opened(form: Form, P: np.ndarray, F: np.ndarray, S: np.ndarray, named: np.ndarray, least: float = .015) -> np.ndarray:
    """An open coat goes round both legs together with what it leaves free in front: that is of the legs, stays theirs, and what hangs ends beside it. `named`: which of the
    triangles are called what the legs are, or look so; `S`: the triangles by what hangs together. Which triangles are left free; the form is changed to that."""
    from scipy import ndimage
    from scipy.spatial import cKDTree

    c, size, w = P[F].mean(1), areas(P, F), np.flatnonzero(form.wall & form.gone)
    free = np.zeros(len(F), bool)
    if not named[w].any():
        return free
    near = cKDTree(c[w]).query_ball_point(c[w], .04)  # the names' borders are ragged
    share = named[w]
    for _ in range(3):
        share = np.array([size[w[n]] @ (share[n] > .5) / size[w[n]].sum() for n in near])
    some = w[share > .5]
    if len(some):
        of = edges_of(S, int(S.max()) + 1)[1]
        legs = np.zeros(of.max() + 1, bool)
        legs[of[form.limbs]] = True
        whose = pieces(S[some], of[some], np.zeros(len(legs), bool))
        low, high = np.full(whose.max() + 1, np.inf), np.full(whose.max() + 1, -np.inf)
        np.minimum.at(low, whose, c[some][:, 2]), np.maximum.at(high, whose, c[some][:, 2])
        # It goes on into a leg, and up a good part of the garment: what is called so at a hem alone is seen under that.
        some = some[((np.bincount(whose, size[some]) > least) & (np.bincount(whose, legs[of[some]].any(1)) > 0) & (high - low > .4 * (form.high - form.low)))[whose]]
    if not len(some):
        return free
    off, _ = cKDTree(c[some]).query(c)
    free[some] = named[some] | (np.bincount(w, share, len(F))[some] > .8)
    free |= named & form.gone & (off < .04)
    form.wall &= ~free
    form.gone &= ~free
    at, clear = np.ones(form.cells.shape, bool), np.ones(form.cells.shape, bool)
    for a, on in ((at, free), (clear, form.wall & form.gone)):
        i = form.cells.of(c[on])
        a[i[:, 0], i[:, 1], i[:, 2]] = False
    form.body |= form.filled & (ndimage.distance_transform_edt(at) * CELL < .04) & (ndimage.distance_transform_edt(clear) * CELL > .015)
    return free


def _lumps(a, least: float = 1e-4):
    """Without the pieces that are smaller than so many m3."""
    from scipy import ndimage

    name, n = ndimage.label(a)
    return (np.bincount(name.reshape(-1), minlength=n + 1) * CELL**3 > least)[name] & a


def caped(L: Levels, mine: np.ndarray) -> Form:
    """A sheet that hangs about a body and is open: `mine`, its own triangles. What lies between it and the body is filled, and so it has but one outside."""
    from scipy import ndimage

    cells = L.cells
    # Where it hangs by itself, what hangs together with the body is of that, whatever its name.
    votes = np.zeros(len(L.S), int)
    for at in L.at.values():
        apart = at.apart[at.whose]
        if (mine[at.hit] & apart).sum() > .5 * mine[at.hit].sum():
            np.add.at(votes, at.hit, np.where(apart, 1, -1))
    mine = mine & (votes >= 0)
    own = {k: _filled(cells, at.line[~at.apart[at.whose]], 1) for k, at in L.at.items()}
    _steady(own)
    _between(own)
    body = L.both_legs()
    for k, a in own.items():
        body[:, :, k] |= a if L.heights[k] < L.hip else a | L.under[:, :, k]
    body = _lumps(ndimage.binary_opening(body, ball(1.8)))
    P, G, _ = finer(L.P, L.S[mine], np.zeros((int(mine.sum()), 3, 0)), .8 * CELL * 2)
    p = P[np.unique(G)]
    p = np.concatenate([p, P[G].mean(1)])
    i = np.unique(cells.of(p), axis=0)
    near = ndimage.distance_transform_edt(~body, return_distances=False, return_indices=True)
    a, b = cells.low + CELL * i, cells.low + CELL * near[:, i[:, 0], i[:, 1], i[:, 2]].T
    filled = swept(cells, a, b)
    filled = ndimage.binary_closing(np.pad(filled | body, 3), ball(2.3))[3:-3, 3:-3, 3:-3]
    near = np.zeros(cells.shape, bool)
    near[i[:, 0], i[:, 1], i[:, 2]] = True
    body = _lumps(body & ~ndimage.binary_dilation(near, ball(2.3)))
    z = P[np.unique(G)][:, 2]
    return Form(cells, filled, mine, body, np.zeros(len(mine), bool), (votes > 0) | mine, float(z.min()), float(z.max()), votes > 0)


def sheet(form: Form, P, F, top: float | None = None, off: float = .004) -> tuple[np.ndarray, np.ndarray]:
    """The skin of a form where the garment's own outside lies on it: one clean sheet, with a rim where that ends. `top`: no higher than that."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import dijkstra

    V, G = skin(form.cells, form.filled, 1.)
    W = F[form.wall]
    onto, ways = Onto(P, W, .004), np.cross(P[W[:, 1]] - P[W[:, 0]], P[W[:, 2]] - P[W[:, 0]])
    M = neighbours(G, len(V))
    for _ in range(3):
        V = .5 * V + .5 * (M @ V)

    def beside():
        """Of each point how far it lies beside the garment's outside, and how far under it."""
        normal = facing(V, G)
        on, share = onto(V, normal)
        way = (share[..., None] * P[W[on]]).sum(1) - V
        high = (way * normal).sum(1)
        wrong = ((ways[on] * normal).sum(1) <= 0) | (np.linalg.norm(way, axis=1) > .025)
        return np.where(wrong, .025, np.linalg.norm(way - high[:, None] * normal, axis=1)), np.where(wrong, 0, high), normal

    for _ in range(2):  # the cells' own steps
        _, high, normal = beside()
        V = V + (M @ (M @ np.clip(high, -.006, .006)))[:, None] * normal
    E = edges_of(G, len(V))[0]
    long = np.linalg.norm(V[E[:, 0]] - V[E[:, 1]], axis=1)
    net = coo_matrix((np.concatenate([long, long]), (E.reshape(-1, order="F"), E[:, ::-1].reshape(-1, order="F"))), (len(V),) * 2).tocsr()

    def way(some, limit):
        """How far it is over the sheet to the next of some points."""
        return dijkstra(net, indices=np.flatnonzero(some), min_only=True, limit=limit) if some.any() else np.full(len(V), np.inf)

    far, _, normal = beside()
    far = np.where(normal[:, 2] < -.6, .025, far)  # what faces down shuts a hem: it would hang from that as a fringe
    far = .5 * far + .5 * (M @ far)
    # A slit that is narrow, a place that no wall lies on, is shut, as a coat is where one side of it lies over the other; and a strip as narrow goes.
    shut = way(way(far < off, 2 * _SLIT) >= _SLIT, 2 * _SLIT) >= _SLIT
    bare = shut & (far >= off)
    far = np.where(shut, np.minimum(far, .8 * off), far)
    if top is not None:
        far = np.maximum(far, V[:, 2] - top + off)
    deep = way(way(far >= off, 2 * _STRIP) >= _STRIP, 2 * _STRIP)
    far = np.where(deep > 1.3 * _STRIP, np.maximum(far, 1.2 * off), far)
    # A place inside it that is no larger than this is no opening of a garment: there it lay on what is under it.
    out = far >= off
    E, of, _ = edges_of(G, len(V))
    whose = pieces(G, of, ~out[E].any(1))
    small = out[G].any(1) & (np.bincount(whose, areas(V, G))[whose] < _HOLE)
    filled = np.zeros(len(V), bool)
    filled[G[small]] = True
    far, bare = np.where(filled, np.minimum(far, .8 * off), far), bare | filled & out
    far = np.clip(far, 0, 2 * off)
    for _ in range(8):  # its rim has no steps
        far = .5 * far + .5 * (M @ far)
    V, G = trimmed(_spanned(V, M, bare), G, far, off)
    whole = pieces(G, edges_of(G, len(V))[1], np.zeros(3 * len(G), bool))
    size = np.bincount(whole, areas(V, G))
    used, G = np.unique(G[(size > .1 * size.max())[whole]], return_inverse=True)
    V, G = V[used], G.reshape(-1, 3)
    E, _, count = edges_of(G, len(V))
    rim = E[count == 1]
    many = np.maximum(np.bincount(rim.reshape(-1), minlength=len(V)), 1)[:, None]
    on = np.unique(rim)
    for by in (.6, -.61) * 40:
        to = np.zeros_like(V)
        np.add.at(to, rim[:, 0], V[rim[:, 1]]), np.add.at(to, rim[:, 1], V[rim[:, 0]])
        V[on] += by * (to[on] / many[on] - V[on])
    # And it has no fold that is sharper than cloth has: what is drawn of it has the maker's again.
    M, fixed = neighbours(G, len(V)), np.isin(np.arange(len(V)), on)[:, None]
    for _ in range(_SOFT):
        for by in (.6, -.61):  # and in turn out again, or it would shrink
            V = np.where(fixed, V, V + by * (M @ V - V))
    return V, G


def _spanned(V, M, some):
    """The points of a mesh, some of which lie as a skin does that is drawn tight between the others."""
    if some.any():
        from scipy.sparse.linalg import spsolve
        from scipy.sparse import identity

        A = (identity(len(V)) - M).tocsr()[some]
        V = V.copy()
        V[some] = spsolve(A[:, some].tocsc(), -(A[:, ~some] @ V[~some]))
    return V


def areas(P, F):
    return np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1) / 2


def facing(P, F):
    N, across = np.zeros_like(P), np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])
    for k in range(3):
        np.add.at(N, F[:, k], across)
    return N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-300)
