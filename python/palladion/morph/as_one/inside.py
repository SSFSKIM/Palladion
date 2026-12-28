"""What is painted inside of two drawings that go over into one another: how all of it is brought onto the same of the other halfway, of two drawings of one thing (`Inside`); and the
details that both have, an eye, a mouth, which go to their place in the other and take its form (`details`)."""

from __future__ import annotations

import math
from typing import NamedTuple, Sequence

import numpy as np

from palladion.ir import schema_fb as fb
from palladion.morph.laid.outline import area

from .contour import SMALL, _Round, _line, _off, _together, _within
from .drawn import Drawn, Piece, cover, stroked

#: On so many squares each way they are looked at; on how many times larger ones first; and how often at each.
SQUARES, COARSE, OFTEN = 288, (8, 4, 2, 1), 80


class Inside:
    """`rings`: the shape halfway; `ends`: the same rings in each of the two drawings; `sides`: their silhouettes, by whose middle and size `ends` is told; `there`: for each a function that
    says where halfway places so told are."""

    def __init__(self, rings: Sequence[np.ndarray], ends: Sequence, sides: Sequence, there: Sequence):
        from palladion.morph.as_one.stage import ring_verbs

        low, high = np.min([r.min(0) for r in rings], 0), np.max([r.max(0) for r in rings], 0)
        n = SQUARES
        self.cell = float((high - low).max()) / (n - 16)
        self.low = (low + high) / 2 - n / 2 * self.cell
        self.much = cover(ring_verbs([len(r) for r in rings]), np.concatenate(rings), self.low, self.cell, (n, n))
        self.rings, self.ends, self.back = rings, ends, []
        self.seen = [self._seen(*x) for x in zip(sides, ends, there)]
        self.off = self._laid()
        from scipy import ndimage

        a, b = self.met()
        differs = np.abs(a - b).max(2) * self.much
        #: How much of the shape is painted otherwise in the two after that, and the place where most of it is.
        self.left = float(differs.sum() / self.much.sum())
        y, x = np.unravel_index(ndimage.gaussian_filter(differs, 4).argmax(), differs.shape)
        self.worst = self.low + np.array([x + .5, y + .5]) * self.cell

    def _seen(self, side, ends, there) -> np.ndarray:
        """What a drawing looks like when all of it has gone halfway; outside of the shape as at its edge."""
        from scipy import ndimage
        from scipy.interpolate import LinearNDInterpolator

        y, x = np.nonzero(side.look[1::3, 1::3, 3] > .02 * side.most)
        p = np.concatenate([(side._out(np.stack([x, y], 1) * 3.0 + 1) - side.middle) * side.size, *ends])
        y, x = np.nonzero(self.much > .5)
        self.back.append(LinearNDInterpolator(there(p), p))
        back = self.back[-1](self.low + np.stack([x + .5, y + .5], 1) * self.cell)
        at = ((back / side.size + side.middle - side.low) / side.cell - .5).T[::-1]
        got = np.stack([ndimage.map_coordinates(c, np.nan_to_num(at), order=1) for c in np.moveaxis(side.look, 2, 0)], 1)
        full = np.isfinite(back[:, 0]) & (got[:, 3] > .5 * side.most)
        out, know = np.zeros((*self.much.shape, 3)), np.zeros(self.much.shape, bool)
        out[y[full], x[full]] = got[full, :3] / got[full, 3:]
        know[y[full], x[full]] = True
        near = ndimage.distance_transform_edt(~know, return_distances=False, return_indices=True)
        return out[near[0], near[1]]

    def _laid(self) -> np.ndarray:
        """How far what is at a place in the second one lies from the same in the first, x and y in squares, told in the middle between them. The two are pulled onto each other by what is painted,
        first by what is large; at the edge only along it."""
        from scipy import ndimage

        n, off = SQUARES, None
        for k in COARSE:
            m = n // k
            few = lambda a: a.reshape(m, k, m, k, -1).mean((1, 3))  # noqa: E731
            a, b = ([ndimage.gaussian_filter(c, .7) for c in np.moveaxis(few(s), 2, 0)] for s in self.seen)
            on = few(self.much)[..., 0]
            deep = ndimage.gaussian_filter(ndimage.distance_transform_edt(np.pad(on, 1) > .5)[1:-1, 1:-1], 1.0)
            out = np.stack(np.gradient(deep)[::-1])
            out /= np.maximum(np.sqrt((out ** 2).sum(0)), 1e-6)
            edge = np.clip(1.5 - deep / 2, 0, 1) if k < 8 else np.clip(1.5 - deep, 0, 1)
            weight = [np.maximum(ndimage.gaussian_filter(on, s), 1e-3) for s in (1.5, .8)]
            soft = lambda f, i: np.stack([ndimage.gaussian_filter(c * on, (1.5, .8)[i]) / weight[i] for c in f])  # noqa: E731
            u = np.zeros((2, m, m)) if off is None else np.stack([np.repeat(np.repeat(c, 2, 0), 2, 1) for c in off]) * 2
            y, x = np.mgrid[:m, :m].astype(float)
            for _ in range(OFTEN):
                one, two = ([ndimage.map_coordinates(c, (y + s * u[1], x + s * u[0]), order=1, mode="nearest") for c in its] for its, s in ((a, -.5), (b, .5)))
                push = np.zeros_like(u)
                size = np.zeros((m, m))
                for p, q in zip(one, two):
                    d, g = p - q, np.stack(np.gradient((p + q) / 2)[::-1])
                    push += d * g
                    size += (g ** 2).sum(0) + d * d
                push = soft(2 * push / np.maximum(size, 1e-4), 0)
                u = soft(u + push, 1)
                u -= edge * (u * out).sum(0) * out
            off = u
        return off

    def slid(self, places: np.ndarray, there: np.ndarray, of: int, much: Sequence[float]) -> list[np.ndarray]:
        """The places of a drawing, which are `there` halfway, brought so many times as far as they are to go there so that both drawings show the same at one place: told in the drawing itself.
        What lies on its outline goes along that."""
        from scipy import ndimage

        def far_of(x):
            """How far places halfway are to go."""
            p = (x - self.low) / self.cell - .5
            far = np.zeros_like(p)
            for _ in range(12):
                far = (.5 if of == 0 else -.5) * np.stack([ndimage.map_coordinates(c, (p + far).T[::-1], order=1, mode="nearest") for c in self.off], 1)
            return far * self.cell

        far = far_of(there)
        # the nearest of the outline: after which of its places, how far on to the next one, and how far off
        best, which, after, on = np.full(len(there), np.inf), np.zeros(len(there), int), np.zeros(len(there), int), np.zeros(len(there))
        for i, own in enumerate(self.ends[of]):
            d = np.roll(own, -1, 0) - own
            long = np.maximum((d ** 2).sum(1), 1e-24)
            for at in range(0, len(there), 1024):
                x = places[at:at + 1024, None] - own[None]
                u = np.clip((x * d[None]).sum(2) / long, 0, 1)
                off = np.linalg.norm(x - u[..., None] * d[None], axis=2)
                m, r = off.argmin(1), np.arange(len(x))
                r = r[off[r, m] < best[at:at + 1024]]
                best[at + r], which[at + r], after[at + r], on[at + r] = off[r, m[r]], i, m[r], u[r, m[r]]
        near = np.clip(2 - best / self.cell, 0, 1)[:, None]
        near = near * near * (3 - 2 * near)
        slips = []
        for ring in self.rings:  # evenly told along it, and smoothly
            long = np.linalg.norm(np.roll(ring, -1, 0) - ring, axis=1)
            s = np.r_[0, np.cumsum(long)]
            even = np.linspace(0, s[-1], max(8, int(s[-1] / self.cell)) + 1)
            x = np.stack([np.interp(even, s, np.r_[ring[:, c], ring[0, c]]) for c in (0, 1)], 1)[:-1]
            d = np.roll(x, -1, 0) - np.roll(x, 1, 0)
            slip = (far_of(x) * d).sum(1) / np.maximum(np.linalg.norm(d, axis=1), 1e-12)
            slip = ndimage.gaussian_filter1d(slip, 6.0, mode="wrap")
            slips.append((even, np.r_[slip, slip[0]]))
        first = self.back[of](there)
        out = []
        for k in much:
            inner = places + np.nan_to_num(self.back[of](there + k * far) - first)
            by = inner.copy()
            for i, (ring, own) in enumerate(zip(self.rings, self.ends[of])):
                its = np.flatnonzero((which == i) & (near[:, 0] > 0))
                d = np.roll(ring, -1, 0) - ring
                long = np.maximum(np.linalg.norm(d, axis=1), 1e-12)
                s = np.r_[0, np.cumsum(long)]
                j = after[its]
                along = s[j] + on[its] * long[j]
                to, turn = [], []
                for t in (along, along + k * np.interp(along, *slips[i])):
                    j = np.clip(np.searchsorted(s, t % s[-1], side="right") - 1, 0, len(ring) - 1)
                    u = ((t % s[-1] - s[j]) / long[j])[:, None]
                    e = own[(j + 1) % len(own)] - own[j]
                    to.append(own[j] + u * e)
                    turn.append(e / np.maximum(np.linalg.norm(e, axis=1), 1e-12)[:, None])
                (a, b), (c, d) = np.moveaxis(places[its] - to[0], 1, 0), turn[0].T
                x, y = a * c + b * d, b * c - a * d  # as far off, turned as the outline is
                c, d = turn[1].T
                by[its] = to[1] + np.stack([x * c - y * d, x * d + y * c], 1)
            out.append(inner * (1 - near) + by * near)
        return out

    def met(self) -> list[np.ndarray]:
        """What each looks like after that."""
        from scipy import ndimage

        y, x = np.mgrid[:SQUARES, :SQUARES].astype(float)
        return [np.stack([ndimage.map_coordinates(c, (y + s * self.off[1], x + s * self.off[0]), order=1, mode="nearest") for c in np.moveaxis(seen, 2, 0)], 2)
                for seen, s in zip(self.seen, (-.5, .5))]


#: A detail is no larger than this share of all, nor longer than this in sizes of it. And two of them are the same where they lie, on the mean of the two drawings, no further apart than this, and differ
#: no more in size, in how long they are for their width, and in colour; all four together, for one that is off in two of them is off. The next best is at least so much worse.
LARGEST, LONGEST, NEAR, SIZES, FORMS, COLOURS, CLEAR = .1, .4, .3, 2.5, 3.0, .35, .08
#: As alike in size, form and colour as this are two eyes of one face. They have two that are alike to go to, or none goes.
TWINS = .25, .5, .08


class Detail(NamedTuple):
    """A detail of both drawings: its piece in each and the same places of its outline in each, in a row; and what is painted on it alone, by the numbers of the pieces."""

    pieces: tuple[Piece, Piece]
    ends: tuple[np.ndarray, np.ndarray]
    closed: bool
    on: tuple[list[int], list[int]]


class _Seen(NamedTuple):
    """A detail of one drawing."""

    of: int  # which piece
    line: np.ndarray
    closed: bool
    middle: np.ndarray
    size: float
    form: float
    colour: np.ndarray
    on: list


def details(first: Drawn, second: Drawn, sides: Sequence, there) -> tuple[list[Detail], tuple[set, set]]:
    """The details that both drawings have, from the back to the front, and which pieces of each go with them. `there(which, places)`: where places of the one lie in the other, when all of it has
    gone over. Where there is any doubt it is none."""
    from scipy.optimize import linear_sum_assignment

    its = [_details(d, s) for d, s in zip((first, second), sides)]
    out, gone = [], (set(), set())
    if not all(its):
        return out, gone
    long = [math.sqrt(sum(map(area, s.outer))) for s in sides]
    far = np.zeros((len(its[0]), len(its[1])))
    for of in (0, 1):
        at = there(of, np.array([x.middle for x in its[of]]))
        d = np.linalg.norm(at[:, None] - np.array([x.middle for x in its[1 - of]])[None], axis=2) / long[1 - of]
        far += (d if of == 0 else d.T) / 2
    size, form = (np.log(np.array([[(getattr(b, k) / long[1]) / (getattr(a, k) / long[0]) if k == "size" else getattr(b, k) / getattr(a, k) for b in its[1]] for a in its[0]])) for k in ("size", "form"))
    colour = np.array([[np.abs(a.colour - b.colour).max() for b in its[1]] for a in its[0]])
    unlike = (far / NEAR) ** 2 + (size / math.log(SIZES)) ** 2 + (form / math.log(FORMS)) ** 2 + (colour / COLOURS) ** 2
    unlike[[[a.closed != b.closed for b in its[1]] for a in its[0]]] = 9.0
    alike = [np.array([[a.closed == b.closed and abs(math.log(a.size / b.size)) < TWINS[0] and abs(math.log(a.form / b.form)) < TWINS[1] and np.abs(a.colour - b.colour).max() < TWINS[2] for b in x] for a in x]) for x in its]
    chosen = {(i, j) for i, j in zip(*linear_sum_assignment(np.minimum(unlike, 1.0))) if unlike[i, j] < 1}
    for i, j in sorted(chosen):
        if not all(any((k, m) in chosen for m in np.flatnonzero(alike[1][j])) for k in np.flatnonzero(alike[0][i])) or alike[0][i].sum() != alike[1][j].sum():
            continue  # one of two eyes, and the other has nowhere to go
        others = np.r_[np.delete(unlike[i], j), np.delete(unlike[:, j], i)]
        if not len(others) or others.min() > unlike[i, j] + CLEAR:
            a, b = its[0][i], its[1][j]
            out.append((a, b, Detail((first.leaves[a.of], second.leaves[b.of]), _same_line(a, b), a.closed, (a.on, b.on))))
    whole = {a.of for a, *_ in out}, {b.of for _, b, _ in out}
    out = [d._replace(on=tuple([k for k in on if k not in w] for on, w in zip(d.on, whole))) for *_, d in sorted(out, key=lambda x: x[0].of)]
    for d in out:
        for of in (0, 1):
            gone[of].update(d.on[of])
    return out, tuple(g | w for g, w in zip(gone, whole))


def _plain(top: Piece, plain: bool = True) -> list[tuple[Piece, bool]]:
    """The pieces that draw, from the back to the front, and whether each is seen as it is painted."""
    much = [float(top.value(p)[0]) for p in ("opacity", "layer_opacity", "brightness")]
    plain = plain and much == [1.0, 1.0, 1.0] and top.clip is None and top.mask is None and top.node.blend == fb.BlendMode.Normal
    return [*([(top, plain and not top.kids)] if top.line is not None and len(top.points) else []), *(x for k in top.kids for x in _plain(k, plain and top.line is None))]


def _details(drawing: Drawn, side) -> list[_Seen]:
    from .stage import flat

    number = {id(p): k for k, p in enumerate(drawing.leaves)}
    pieces = [x for t in drawing.tops for x in _plain(t)]
    long = math.sqrt(sum(map(area, side.outer)))
    rows, wide = side.look.shape[:2]
    out = []
    for k, (p, plain) in enumerate(pieces):
        fill, stroke = float(p.value("fill_opacity")[0]), float(p.value("stroke_opacity")[0]) * (p.wide > 0)
        node = p.node
        if not plain or node.fill_paint is not None or node.stroke_paint is not None or node.dash is not None or p.line.widths is not None or not (fill or stroke):
            continue
        verbs, line, _ = flat(p, side.cell)[0][1]
        if (verbs == fb.PathVerb.MoveTo).sum() != 1 or len(line) < 3:
            continue
        closed = fill > 0
        if not closed and verbs[-1] == fb.PathVerb.Close:
            continue
        box = np.ptp(line, 0)
        much = abs(area(line)) if closed else float(np.linalg.norm(np.diff(line, axis=0), axis=1).sum()) ** 2
        if max(box) > LONGEST * long or closed and not 1e-5 < much / long ** 2 < LARGEST:
            continue
        if not any(_off(ring, line).max() < -(p.wide / 2 + 3 * side.cell) for ring in side.outer):
            continue
        # it is seen all over, but for what lies on it alone
        a = cover(verbs, line, side.low, side.cell, (wide, rows), node.fill_rule) if closed else stroked(p.line, p.points, p.wide, side.low, side.cell, (wide, rows))
        on, whole = [], a > .98
        for q, its in pieces[k + 1:]:
            if closed and _within(line, q.points).all():
                if not its or q.node.fill_paint is not None or q.node.stroke_paint is not None or q.line.widths is not None:
                    whole[:] = False
                on.append(number[id(q)])
                b = np.maximum(cover(q.line.verbs, q.points, side.low, side.cell, (wide, rows)), stroked(q.line, q.points, q.wide, side.low, side.cell, (wide, rows)) if q.wide > 0 else 0)
                from scipy import ndimage

                whole &= ~(ndimage.maximum_filter(b, 3) > 0)
        colour = np.array(p.value("fill_color" if closed else "stroke_color"), float)
        if whole.sum() < 4 or np.abs(side.look[whole][:, :3] - colour * (fill if closed else stroke)).max(1).mean() > .02:
            continue
        low, high = line.min(0), line.max(0)
        spread = np.sqrt(np.maximum(np.linalg.eigvalsh(np.cov(line.T)), 1e-12))
        out.append(_Seen(number[id(p)], line, closed, (low + high) / 2, math.sqrt(much), float(spread[1] / max(spread[0], .05 * spread[1])), colour, on))
    return out


def _same_line(a: _Seen, b: _Seen) -> tuple[np.ndarray, np.ndarray]:
    """The outlines of the two told by places that go together."""
    p, q = ((x.line - x.middle) / x.size for x in (a, b))
    if a.closed:
        p, q = (x[::-1] if area(x) < 0 else x for x in (p, q))
        one, two = _Round(p, SMALL), _Round(q, SMALL)
        p, q = _line(one, two, _together(one, two), 1.0, (0.0, 1.0)).ends
    else:
        if np.linalg.norm(p[0] - q[0]) + np.linalg.norm(p[-1] - q[-1]) > np.linalg.norm(p[0] - q[-1]) + np.linalg.norm(p[-1] - q[0]):
            q = q[::-1]
        s, t = (np.r_[0, np.cumsum(np.linalg.norm(np.diff(x, axis=0), axis=1))] for x in (p, q))
        s, t = s / s[-1], t / t[-1]
        u = np.unique(np.round(np.r_[s, t], 6))
        p, q = (np.stack([np.interp(u, w, x[:, c]) for c in (0, 1)], 1) for w, x in ((s, p), (t, q)))
    return p * a.size + a.middle, q * b.size + b.middle


__all__ = ["Detail", "Inside", "details"]
