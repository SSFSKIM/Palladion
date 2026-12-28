"""The one shape under way between two drawings.

Its edge is one curve at every moment (`contour`), and what is painted goes along with it, by mean value coordinates of the curve. So at every share of the way both drawings fill the same
curve, whatever they have in them, and their shares, added, are one everywhere.

**Two drawings of two things**, a cloud and a ship. From back to front: 1. the ground, the curve painted with soft pictures of the
two: the first grows a little soft, then is what it looks like from far, which goes over into the second's, and that grows clear again; 2. the first drawing, bent, whole at the
beginning and gone by the middle, a gap of it that has closed filled with the paint beside it; 3. the second, the same from the end. No detail of the two is ever seen at once,
but for what both have (`inside.details`): an eye goes to where the other's eye is and takes its form.

**Two drawings of one thing**, two poses of a man. A limb turns, and stays as long as it is; what is painted inside goes to its own place in the other drawing (`inside`); and the paint of the one goes
over into the other's at once, about the middle."""

from __future__ import annotations

import functools
import hashlib
import math
from pathlib import Path
from types import SimpleNamespace
from typing import Callable, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import nodes as N
from palladion.core.linear import moving
from palladion.ir import schema_fb as fb
from palladion.rig.bend import cubics
from palladion.rig.net import net

from palladion.morph import laid as L
from palladion.morph.laid import kept

from .contour import LEVELS, TOLD, Silhouette, _inside, _off, _onto, _within, kin, means, most, pair
from .drawn import Drawn, Net, Piece, copied, cover, nothing_seen
from .inside import Inside, details

V = fb.PathVerb
#: From where to where of the way: what is painted small in the first one goes (in the second it comes as long before the end), what is painted large goes over; until
#: when the first outline melts (the second takes its form from as long before the end on); and its gaps close.
SMALL, LARGE, MELTED, CLOSES = (.12, .5), (.2, .68), .56, (0.0, .32)
#: On so many squares each way what a drawing is from far, which is blurred by so much of its size; and by so much on the way there.
FAR, BLUR, NEAR = 96, .07, .02
#: How far apart the places of an outline are at the most, and how far off it the line between two of them, in squares of the contour's.
STEP, OFF = 2.5, .02
#: How far beyond a part, in squares of the contour's, the net under its paints reaches.
_MARGIN = 3.0
#: A stroke wider than so many of these squares is bent as a shape: it grows wider and narrower with what it is part of.
WIDE = 3.0


#: Two drawings are of one thing where they are less apart than this, and it is so sure on the mean that what is painted in the one is what is painted in the other. Then the paint goes
#: over at once, from here to there, and the lines are told at these shares of the way.
LITTLE, SURE, AT_ONCE, AT = .25, .75, (.32, .68), (0.0, .25, .5, .75, 1.0)
#: Painted this much alike they are two drawings of one thing also where they lie further apart, if marks say what is where. And when so much of what is painted inside is still not on
#: one place halfway, an author is told.
ALIKE, LEFT = .82, .005


def eased(r, a: float, b: float, m=X):
    """0 up to a, 1 from b on, and smoothly between."""
    u = m.clip((r - a) / (b - a), 0.0, 1.0)
    return u * u * (3.0 - 2.0 * u)


class _Seen:
    """A drawing as `lay` looks at it, about the middle of a silhouette and by its size."""

    def __init__(self, drawing: Drawn, middle, size: float):
        self.drawing, self.middle, self.size = drawing, np.asarray(middle, float), size
        self.box = tuple((np.reshape(drawing.box, (2, 2)) - self.middle).ravel() * size)

    def __call__(self, low, cell, size):
        return self.drawing(np.asarray(low) / self.size + self.middle, cell / self.size, size)


class Curve:
    """Where all of two drawings is on the way from the one to the other. Its places are told from the middle of the first."""

    def __init__(self, first: Drawn, second: Drawn, marks: Sequence[tuple] = ()):
        self.drawings, boxes = (first, second), np.array([first.box, second.box])
        self.middles = (boxes[:, :2] + boxes[:, 2:]) / 2
        w, h = np.maximum(boxes[:, 2:] - boxes[:, :2], 1e-9).T
        self.grows = float(np.sqrt(w[1] * h[1] / (w[0] * h[0])))
        its = [(d, m, s) for d, m, s in zip((first, second), self.middles, (1.0, 1 / self.grows))]
        self.laid = L.lay(*(_Seen(*x) for x in its))
        #: Whether the two are drawings of one thing: then what is painted in the one goes with what is painted in the other.
        alike = self._sure()
        self.one = alike > SURE and (self.laid.apart[0] < LITTLE or len(marks) > 0 and alike > ALIKE)
        #: Where the two are weak as a pair, told about the middles of both, and why: "far", or "inside".
        self.weak = ("far", self.laid.apart[1]) if alike > ALIKE and not self.one else None
        self.sides = tuple(Silhouette(*x, slits=False) for x in its)
        for of, s in enumerate(self.sides):
            if not s.outer:
                raise nothing_seen(of)
        if not self.one and not kin(*self.sides):  # what is between two fingers is a gap that closes, unless the other has such fingers too
            self.sides = tuple(Silhouette(*x) for x in its)
        self.lines = pair(*self.sides, marks, AT if self.one else None)
        #: The rings of all lines, a row a place: x and y of each part.
        self.rings = [r for line in self.lines for r in np.split(line.parts.reshape(len(line.parts), -1), np.cumsum(line.counts)[:-1])]
        self.kept = _Kept(self.sides, marks)
        if self.one:
            left, *worst = self.kept(np.array([-1.0]), lambda: np.array([self.met.left, *self.met.worst]))
            if left > LEFT:
                self.weak = "inside", np.array(worst)
        #: The details that both have, each with how the places of its outline go and with what is painted on it; and the pieces that go so, of each of the two.
        there = lambda of, x: Way(self, of).weights(x).reshape(len(x), -1, 2).transpose(0, 2, 1) @ np.array(self.parts(1.0 - of, np), float) + self.middles[1 - of]  # noqa: E731
        # A sheet has no detachable parts. Taking one out would leave it painted twice.
        found, gone = details(first, second, self.sides, there) if first.picture is second.picture is None else ([], (set(), set()))
        self.details = [_Going(d, self, (first, second)) for d in found]
        self.gone = [{id(d.leaves[k]) for k in its} for d, its in zip((first, second), gone)]
        self.without = [functools.partial(_without, gone=its) for its in gone]
        #: What each goes with, found once however often a stage is made.
        self.bent = [_Bent(d, self, of) for of, d in enumerate((first, second))]
        self.kept.close()

    def _sure(self) -> float:
        """How sure it is, on the mean over what both show, that what is painted there is the same."""
        if not self.laid.outline:
            return 0.0
        n, line = 64, np.concatenate(self.laid.outline)
        low, high = line.min(0), line.max(0)
        cell = float((high - low).max()) / n
        y, x = np.nonzero(cover(ring_verbs([len(p) for p in self.laid.outline]), line, low, cell, (n, n)) > .9)
        there = self.laid.back(low + np.stack([x + .5, y + .5], 1) * cell, 0)
        return float(self.laid.sure(there, 0).mean()) if len(there) else 0.0

    @functools.cached_property
    def met(self) -> Inside:
        """The two halfway, and how what is painted in the one is brought onto the same of the other."""
        half = slice(2 * (len(AT) // 2), 2 * (len(AT) // 2) + 2)
        cut = lambda f: [ring for line in self.lines for ring in np.split(f(line), np.cumsum(line.counts)[:-1])]  # noqa: E731
        return Inside(cut(lambda x: x.parts[:, len(AT) // 2]), [cut(lambda x, of=of: x.ends[of]) for of in (0, 1)], self.sides,
                      [lambda p, way=Way(self, of, alone=True): way._means(p)[:, half] for of in (0, 1)])

    def parts(self, r, m=X) -> list:
        """How much each part of a line counts at the share `r`: the line's as it is told at each of `AT`; or the first's at each of `LEVELS`, the second's, and what is left of the
        two between (`contour._parts`)."""
        g = m.exp(r * math.log(self.grows)) if abs(self.grows - 1) > 1e-6 else 1.0
        if self.one:
            return [v * g for v in shares(r)]
        out = [[share * w for w in levels(1.0 - (1.0 - m.clip(u / MELTED, 0.0, 1.0)) ** 2, m)] for share, u in ((1.0 - r, r), (r, 1.0 - r))]
        first, *between, last = shares(r)  # what is left of the two turns and bends on its way: that in place of the straight one
        out[0][-1], out[1][-1] = out[0][-1] + first - (1.0 - r), out[1][-1] + last - r
        return [v * g for v in (*out[0], *out[1], *between)]

    def stage(self, r, at=None) -> N.Group:
        return stage(*self.drawings, self, r, at)

    def at(self, k: int, r: float) -> np.ndarray:
        """Line `k` at a share, in numbers."""
        return np.einsum("nkd,k->nd", self.lines[k].parts, np.array(self.parts(r, np), float))


def between(first: Drawn, second: Drawn, marks: Sequence[tuple] = (), same: Sequence[tuple] = (), names: Sequence[dict] = ({}, {})) -> "Figure | Blocks | Curve":
    """How the one goes over into the other: by the parts that both have, where they are made of the same; else as one shape that melts. `marks`: places known to be the same; `same`: what is
    known to be the same part, the ids of the nodes that draw it in either; `names`: what the parts are called, by the ids of their nodes. Writing goes as blocks (`block`)."""
    from .block import Blocks

    blocks = None if marks else Blocks.for_pair(first, second)
    if blocks is not None and any(isinstance(p.node, N.Glyph) for d in (first, second) for p in d.leaves):
        return blocks
    figure = Figure(first, second, names, same, marks)
    return figure if figure.good else blocks or Curve(first, second, marks)


def levels(v, m=X) -> list:
    """How much each of `LEVELS` counts where a line has melted so far, `v` of 0 to 1: a smooth curve through them all, each piece by the four nearest."""
    last = len(LEVELS) - 1
    out = []
    for k in range(-1, last + 2):
        x = m.abs(v * float(last) - float(k))
        out.append(m.where(x < 1.0, (1.5 * x - 2.5) * x * x + 1.0, m.where(x < 2.0, ((2.5 - .5 * x) * x - 4.0) * x + 2.0, 0.0)))
    first, *its, end = out  # those before the first and behind the last go straight on
    its[0], its[1], its[-1], its[-2] = its[0] + 2.0 * first, its[1] - first, its[-1] + 2.0 * end, its[-2] - end
    return its


def shares(r, told: Sequence[float] = AT) -> list:
    """How much each of the shares `told` counts at the share `r`: the one curve through them all (Lagrange's)."""
    out = []
    for i, a in enumerate(told):
        v = 1.0
        for j, b in enumerate(told):
            if i != j:
                v = v * ((r - float(b)) / float(a - b))
        out.append(v)
    return out


class _Kept:
    """What of a pair is long in the making, kept between runs beside what `laid` keeps: the answers in the order they are asked for, each with what was asked."""

    def __init__(self, sides: Sequence[Silhouette], marks: Sequence[tuple]):
        h = hashlib.blake2b(_code(), digest_size=20)
        for s in sides:
            h.update(np.ascontiguousarray(s.look).tobytes() + np.array([*s.low, s.cell, *s.middle, s.size], float).tobytes())
        h.update(np.asarray(marks, float).tobytes())
        self.key, self.next, self.new = h.digest(), 0, False
        self.numbers = kept.read(self.key) or {}

    def __call__(self, asked: np.ndarray, answer: Callable[[], np.ndarray]) -> np.ndarray:
        k, name = self.next, np.frombuffer(hashlib.blake2b(np.ascontiguousarray(asked).tobytes(), digest_size=16).digest(), np.uint8)
        self.next += 1
        if (got := self.numbers.get(f"{k}")) is None or not np.array_equal(self.numbers[f"{k} asked"], name):
            self.numbers[f"{k}"], self.numbers[f"{k} asked"], self.new = (got := answer()), name, True
        return got.copy()

    def close(self) -> None:
        if self.new:
            kept.write(self.key, self.numbers)
            self.new = False


@functools.cache
def _code() -> bytes:
    h = hashlib.blake2b(digest_size=20)
    for file in sorted(Path(__file__).parent.glob("*.py")):
        h.update(file.read_bytes())
    return h.digest()


class Way:
    """How drawing `of` goes, from its own coordinates, as a way of bending: x and y for each part of the lines."""

    def __init__(self, curve: Curve, of: int, alone: bool = False, sheet: bool = False):
        self.curve, self.of, self.alone = curve, of, alone
        self.inner = curve.one and not alone
        # A component absent on this side is a point, not a patch of the drawing. Extrapolating its coordinates
        # to the empty margin of the sheet magnifies that margin by 10,000 as it opens.
        self.sheet, self.lines = sheet, curve.lines
        if sheet:
            self.lines = [line for line in curve.lines if np.ptp(line.ends[of], 0).max() > .001 * np.ptp(line.ends[1 - of], 0).max()] or curve.lines

    def __len__(self) -> int:
        return 2 * self.curve.lines[0].parts.shape[1]

    def _means(self, p: np.ndarray) -> np.ndarray:
        """The same of places told about the middle, by the lines alone."""
        c = self.curve
        out, best = np.empty((len(p), len(self))), np.full(len(p), np.inf)
        for line in self.lines:
            its = line.ends[self.of]
            if len(self.lines) > 1:
                off = _off(its[:line.counts[0]], p)
                mine = np.flatnonzero(off < best)
                best[mine] = off[mine]
            else:
                mine = np.arange(len(p))
            if len(mine):
                x, beside = p[mine], 0.0
                if not c.one or self.sheet:  # beside the line: with the nearest of its places
                    near = _onto(its, x, line.counts)
                    beside = np.tile(np.where(_inside(its, x, line.counts)[:, None], 0.0, x - near), line.parts.shape[1])
                    x = np.where(beside[:, :2] == 0, x, near)
                out[mine] = means(its, x, line.counts) @ line.parts.reshape(len(its), -1) + beside
        return out

    def weights(self, points) -> np.ndarray:
        side = self.curve.sides[self.of]
        p = (np.asarray(points, float).reshape(-1, 2) - side.middle) * side.size
        return self._along(p) if self.alone else self.curve.kept(p, lambda: self._along(p))

    def _along(self, p: np.ndarray) -> np.ndarray:
        out = self._means(p)
        if self.inner:
            half = 2 * (len(AT) // 2)
            much = [2 * (a if self.of == 0 else 1 - a) for a in AT]
            for k, (q, m) in enumerate(zip(self.curve.met.slid(p, out[:, half:half + 2], self.of, much), much)):
                if m:
                    out[:, 2 * k:2 * k + 2] = self._means(q)[:, 2 * k:2 * k + 2]
        return out

    def poses(self) -> list[np.ndarray]:
        return [np.array(xy(self.curve.parts(r, np)), float) for r in (0.0, .1, .22, .35, .5, .65, .78, .9, 1.0)]


def xy(much: Sequence) -> list[tuple]:
    """The value of each column, each of `much` counting in x and in y."""
    return [x for v in much for x in ((v, 0.0), (0.0, v))]


def _beyond(edges: Sequence[tuple], far: float) -> np.ndarray:
    """The places of closed lines moved outward."""
    out = []
    for rings, counts in edges:
        for a in np.split(rings, np.cumsum(counts)[:-1]):
            d = np.roll(a, -1, 0) - a
            d /= np.maximum(np.linalg.norm(d, axis=1), 1e-12)[:, None]
            t = d + np.roll(d, 1, 0)
            t /= np.maximum((t ** 2).sum(1) / 2, .5)[:, None]  # as far from both sides, but for the sharpest corners
            out.append(a + far * np.stack([t[:, 1], -t[:, 0]], 1))
    return np.concatenate(out)


def ring_verbs(counts: Sequence[int]) -> np.ndarray:
    return np.concatenate([np.r_[V.MoveTo, np.full(n - 1, V.LineTo), V.Close] for n in counts]).astype(np.uint8)


def stage(first: Drawn, second: Drawn, curve: Curve, r, at=None) -> N.Group:
    """The one shape, by an expression `r` of its share of the way, its middle `at` a place: that of the first one's."""
    out = N.Group(type_name="OneShape")
    out.isolate, out.translation = True, (*map(float, curve.middles[0] if at is None else at), 0.0)
    if curve.one:
        over = eased(r, *AT_ONCE)
        own, left = (1.0 - over, over), None
    else:
        a, b = SMALL
        c, d = a + .5 * (b - a), a + .7 * (b - a)
        own = 1.0 - eased(r, a, d), eased(r, 1 - d, 1 - a)
        near = 1.0 - eased(r, c, b) - own[0], eased(r, 1 - b, 1 - c) - own[1]
        left, over = 1.0 - own[0] - own[1] - near[0] - near[1], eased(r, *LARGE)
    sides = [_Side(d, curve, of, r, out) for of, d in enumerate((first, second))]
    if left is not None:
        ground = N.Group(type_name="Ground")
        ground.isolate, ground.blend = True, fb.BlendMode.PlusLighter
        ground.visible = X.where(left + near[0] + near[1] > 0.0, 1.0, 0.0)
        into = ground
        for side in sides:
            into = side.clipped(into)
        for side, much, some in zip(sides, (left * (1.0 - over), left * over), near):
            for k, share in enumerate((much, some)):
                into.add(*side.far(curve.rings, xy(side.parts), "Ground", share, k))
        out.add(ground)
    for side, much in zip(sides, own):
        side.draw(out, much)
    for d in curve.details:
        out.add(*d.drawn(r, sides))
    return out


def _without(drawing: Drawn, low, cell: float, size, gone: set) -> np.ndarray:
    """What a drawing looks like without some of its pieces."""
    its = [(drawing.leaves[k], drawing.leaves[k].points) for k in gone]
    try:
        for p, _ in its:
            p.points = p.points[:0]
        return drawing(low, cell, size)
    finally:
        for p, points in its:
            p.points = points


class _Going:
    """A detail that both drawings have, on its way: seen all the time, in front of all else, and going over from the one's place, form and colour to the other's. What only one of the two has painted on it goes with it."""

    def __init__(self, detail, curve: Curve, drawings: Sequence[Drawn]):
        self.pieces, self.closed = detail.pieces, detail.closed
        ways = [Way(curve, of) for of in (0, 1)]
        both = [w.weights(x) for w, x in zip(ways, detail.ends)]
        n = len(both[0])
        self.verbs = ring_verbs([n]) if self.closed else np.r_[V.MoveTo, np.full(n - 1, V.LineTo)].astype(np.uint8)
        self.weights = np.hstack(both)
        apart = both[1].mean(0) - both[0].mean(0)
        self.on = []
        for of, its in enumerate(detail.on):
            for p in (drawings[of].leaves[k] for k in sorted(its)):
                parts = {}
                for part, (verbs, places, widths) in flat(p, curve.sides[of].cell):
                    w = ways[of].weights(places)
                    parts[part] = verbs, np.hstack([w - of * apart, w + (1 - of) * apart]), widths
                self.on.append((of, p, parts))

    def drawn(self, r, sides: Sequence) -> list:
        e, over = eased(r, 0.0, 1.0), eased(r, *LARGE)
        parts = sides[0].parts
        moves = xy([*((1.0 - e) * v for v in parts), *(e * v for v in parts)])
        mixed = lambda x, y: tuple(p if p is q else p * (1.0 - over) + q * over for p, q in zip(x, y, strict=True))  # noqa: E731
        g = N.LinearPath(self.verbs, moving(self.weights.astype(np.float32), moves), type_name="Detail")
        a, b = self.pieces
        for k in ("fill_rule", "join", "cap", "miter_limit"):
            setattr(g, k, getattr(a.node, k))
        for part in ("fill", "stroke"):
            setattr(g, f"{part}_color", mixed(a.paint(f"{part}_color"), b.paint(f"{part}_color")))
            setattr(g, f"{part}_opacity", mixed(a.paint(f"{part}_opacity"), b.paint(f"{part}_opacity"))[0])
        wide = [(p.paint("stroke_width")[0] * p.thick * side.grows,) for p, side in zip(self.pieces, sides)]
        g.stroke_width = mixed(*wide)[0]
        out = [g]
        for of, p, its in self.on:
            line = lambda p, clips, its=its: {part: N.LinearPath(verbs, moving(w.astype(np.float32), moves), widths=widths, type_name=p.node.type_name) for part, (verbs, w, widths) in its.items()}  # noqa: E731
            made = copied(p, line, None, sides[of].grows)
            much = 1.0 - eased(r, *SMALL) if of == 0 else eased(r, 1 - SMALL[1], 1 - SMALL[0])
            made.opacity, made.visible = made.opacity * much, X.where(much > 0.0, 1.0, 0.0)
            out.append(made)
        return out


class _Bent:
    """What of a drawing goes along, in numbers: its outlines, the net its paints lie on, its gaps, and what it is from far."""

    def __init__(self, drawing: Drawn, curve: Curve, of: int):
        way, side = Way(curve, of, sheet=drawing.picture is not None), curve.sides[of]
        cell = side.cell
        self.net = net([(ring_verbs(line.counts), line.ends[of] / side.size + side.middle) for line in way.lines], way, moves=way.poses(), margin=2 * cell + drawing.margin)
        #: What it is from far, that on the way there, and what is beside its gaps; and the same as something paints it meanwhile. The first two are told where all of it is halfway: what lies on both
        #: sides of a notch meets there, and goes over softly from the one to the other.
        self.half = None
        if not curve.one:
            self.half = self.net.weights.reshape(len(self.net.weights), -1, 2).transpose(0, 2, 1) @ np.array(curve.parts(.5, np), float)
        look = curve.without[of]
        self.shades = [self._shades(SimpleNamespace(look=look(drawing, side.low, cell, side.look.shape[:2]), most=side.most, low=side.low, cell=cell, gaps=side.gaps, _stand=side._stand) if curve.gone[of] else side)]
        if drawing.after is not None:
            look = look(drawing.after[0], side.low, cell, side.look.shape[:2])
            self.shades.append(self._shades(SimpleNamespace(look=look, most=most(look), low=side.low, cell=cell, gaps=side.gaps, _stand=side._stand)))
        much = [curve.parts(r if of == 0 else 1 - r, np) for r in np.linspace(*CLOSES, 33)]
        self.counts = np.flatnonzero(np.abs(much).max(0) > 1e-9)  # which parts count while its gaps close

        def told(places):
            w = way.weights(places.reshape(-1, 2)).reshape(*places.shape[:2], -1, 2)[:, :, self.counts]
            return np.moveaxis(w, 0, 1).reshape(places.shape[1], -1)

        self.gaps = [([told(np.broadcast_to(p, (len(TOLD), *p.shape))) for p in g.whole], told(g.closing), [told(np.broadcast_to(p, (len(TOLD), *p.shape))) for p in g.within]) for g in side.gaps]
        #: The nets that its paints lie on already, bent on.
        self.nets = {key: (n.rest, way.weights(n.at)) for key, n in drawing.nets.items()}
        self.gone = curve.gone[of]
        #: In how many things that stand in gaps each gap lies.
        self.deep = [sum(bool(_within(p, g.whole[0][:1])[0]) for h in side.gaps if h is not g for p in h.within) for g in side.gaps]
        if drawing.picture is not None:
            return  # its only outline is the outside of the net
        edges = [(line.ends[of], line.counts) for line in curve.lines]
        edge = _beyond(edges, 2 * cell * side.size) / side.size + side.middle
        counts = [n for _, c in edges for n in c]
        faint = side.look[..., 3][cover(ring_verbs(counts), edge, side.low, cell, side.look.shape[:2]) == 0].max(initial=0.0) > .02  # and something of it lies further out

        def outlines(p):
            """What is bent of a piece. A picture that lies loosely round what is seen of it is cut a little beyond that, or a corner of it that folds up would show."""
            if not faint and isinstance(getattr(p.node.fill_paint, "node", None), N.ImagePaint) and all((_off(r, (p.points - side.middle) * side.size) > 3 * cell * side.size).all() for r in [(o - side.middle) * side.size for o in side.outer]):
                return [("fill", (ring_verbs(counts), edge, None))]
            return flat(p, cell)

        its = [((id(p), part), got) for p in drawing.leaves if len(p.points) for part, got in outlines(p)]
        weights = way.weights(np.concatenate([places for _, (_, places, _) in its]))
        cuts = np.cumsum([0, *(len(places) for _, (_, places, _) in its)])
        #: By the id of a piece and the part of it: its outline, which is what is filled; or that of its stroke, where that is so wide that it is bent as a shape.
        self.lines = {key: (verbs, weights[a:b], widths) for (key, (verbs, _, widths)), a, b in zip(its, cuts, cuts[1:])}


    def _shades(self, side) -> tuple:
        from scipy import ndimage

        beside = _beside(side) if side.gaps else None
        if self.half is None:
            return None, None, beside, _lies(side), None
        filled = _few(side)
        if beside is not None:  # a gap has the colour of what is painted beside it
            filled = filled + np.maximum(side.most - filled[..., 3:], 0) * np.concatenate([beside[::-1, :, :3] / 255.0, np.ones((FAR, FAR, 1))], 2)
        low, high = self.half.min(0), self.half.max(0)
        size = float((high - low).max()) * 1.04
        low = (low + high) / 2 - size / 2
        at = np.stack(np.meshgrid(*[(np.arange(FAR) + .5) / FAR * size] * 2), 2).reshape(-1, 2) + low
        own = Net(SimpleNamespace(places=self.net.places, triangles=self.net.triangles), self.half).back(at)
        there = np.isfinite(own).all(1)
        long = side.look.shape[0] * side.cell
        x = ((np.nan_to_num(own) - side.low) / long * FAR - .5).T[::-1]
        seen = np.stack([ndimage.map_coordinates(c, x, order=1) * there for c in np.moveaxis(filled, 2, 0)], 1).reshape(FAR, FAR, 4)
        far, near = (_spread(seen, seen[..., 3], ((s * FAR, 1.0), (3 * s * FAR, 1e-3), (12 * s * FAR, 1e-6)), side.most) for s in (BLUR, NEAR))
        return far, near, beside, _lies(side), (size, 0.0, 0.0, size, *map(float, low))


class _Side:
    """One of the two drawings on its way."""

    def __init__(self, drawing: Drawn, curve: Curve, of: int, r, out: N.Group):
        self.drawing, self.curve, self.r, self.of = drawing, curve, r, of
        self.parts, self.bent = curve.parts(r), curve.bent[of]
        self.grows = 1.0 if abs(curve.grows - 1) < 1e-6 else X.exp((r if of == 0 else r - 1.0) * math.log(curve.grows))
        n = self.bent.net
        self.rest = N.RestMesh(n.places, n.triangles, moving(n.weights.astype(np.float32), xy(self.parts)))
        self.paints = [[N.ImagePaint(x) if x is not None else None for x in shades[:3]] for shades in self.bent.shades]
        out.add(self.rest, *(x for its in self.paints for x in its if x is not None))
        *_, own, half = self.bent.shades[0]
        halfway = self.rest
        if half is not None:
            halfway = N.RestMesh(self.bent.half, n.triangles, moving(n.weights.astype(np.float32), xy(self.parts)))
            out.add(halfway)
        #: On which net each of the pictures lies, and how.
        self.lies = [(halfway, half), (halfway, half), (self.rest, own)]
        self.out, self.nets = out, {}
        #: How far its gaps have closed; and how much each place at which that is told counts, with each of the four that counts then.
        self.closed = t = eased(r, *CLOSES) if of == 0 else 1.0 - eased(r, 1 - CLOSES[1], 1 - CLOSES[0])
        last = len(TOLD) - 1
        hats = [X.maximum(1.0 - X.abs(t * float(last) - float(k)), 0.0) for k in range(last + 1)]
        self.closing = xy([h * self.parts[k] for h in hats for k in self.bent.counts])
        self.gaps, self.deep = self.bent.gaps, self.bent.deep

    def far(self, weights: list, moves, name: str, much, which: int, blend: int = fb.BlendMode.PlusLighter) -> list[N.LinearPath]:
        """A shape painted with one of the drawing's pictures (`_Bent.shades`), by so much; twice where that goes over into another."""
        if not weights:
            return []
        shares = [much]
        if len(self.paints) > 1:
            over = self.drawing.after[1]
            shares = [much * (1.0 - over) if blend == fb.BlendMode.PlusLighter else much, much * over]
        out = []
        for share, its in zip(shares, self.paints, strict=True):
            shape = _polygons(weights, moves, name)
            shape.rest, shape.fill_paint = self.lies[which][0], N.PaintUse(its[which], self.lies[which][1], "rest")
            shape.fill_opacity, shape.stroke_opacity, shape.stroke_width, shape.blend = share, 0.0, 0.0, blend
            shape.visible = X.where(share > 0.0, 1.0, 0.0)
            out.append(shape)
        return out

    def clipped(self, into: N.Group) -> N.Group:
        """In `into`, a group in which nothing is drawn where this one's gaps still are."""
        if not self.gaps:
            return into
        c = self.curve
        far = 6 * max(1.0, c.grows) * max(np.abs(line.parts).max() for line in c.lines)
        n = len(self.closing)
        big = np.array([(-far, -far), (far, -far), (far, far), (-far, far)])
        for deep in range(max(self.deep) + 1):
            its = [gap for gap, d in zip(self.gaps, self.deep) if d == deep]
            rings = [np.c_[np.zeros((4, n)), big], *(np.c_[p, np.zeros((len(p), 2))] for _, closing, within in its for p in (closing[::-1], *within))]
            clip = _polygons(rings, [*self.closing, (1.0, 0.0), (0.0, 1.0)], "Clip")
            clip.group_part, clip.visible = fb.Part.Clip, X.where(self.closed < 1.0, 1.0, 0.0)
            g = N.Group(type_name="Gaps")
            g.add(clip)
            into.add(g)
            into = g
        return into

    def draw(self, out: N.Group, much) -> None:
        core = N.Group(type_name="Drawing")
        core.isolate, core.blend, core.layer_opacity = True, fb.BlendMode.PlusLighter, much
        core.visible = X.where(much > 0.0, 1.0, 0.0)
        if self.gaps:  # what has closed is as the paint beside it
            self.clipped(core).add(*self.far([w for whole, _, _ in self.gaps for w in whole], self.closing, "Closed", eased(self.closed, 0.0, .01), 2, fb.BlendMode.Normal))
        if self.drawing.picture is not None:
            from .picture import carry

            carry(self, core)
        else:
            for t in self.drawing.tops:
                if (made := copied(t, self._line, self._net, self.grows)) is not None:
                    core.add(made)
        out.add(core)

    def _net(self, node) -> N.RestMesh:
        if node is None:
            return self.rest
        if (key := id(node.rest)) not in self.nets:
            rest, weights = self.bent.nets[key]
            self.nets[key] = N.RestMesh(rest.places, rest.triangles, moving(weights.astype(np.float32), xy(self.parts)))
            self.out.add(self.nets[key])
        return self.nets[key]

    def _line(self, p: Piece, clips: bool) -> dict:
        return {part: N.LinearPath(verbs, moving(weights.astype(np.float32), xy(self.parts)), widths=widths, type_name=p.node.type_name)
                for part in (("fill",) if clips else ("fill", "stroke")) if id(p) not in self.bent.gone and (id(p), part) in self.bent.lines for verbs, weights, widths in (self.bent.lines[id(p), part],)}


def flat(p: Piece, cell: float) -> list[tuple]:
    """What is bent of a piece, a part and its verbs, places and shares of width: its outline as lines, so short that they go along with whatever bends them; and a wide stroke's own outline."""
    every = np.column_stack([p.points, np.ones(len(p.points)) if p.line.widths is None else p.line.widths])
    lines = []
    for c, closed in cubics(p.line.verbs, every):
        bent = 6 * np.maximum(np.linalg.norm((c[:, 0] - 2 * c[:, 1] + c[:, 2])[:, :2], axis=1), np.linalg.norm((c[:, 1] - 2 * c[:, 2] + c[:, 3])[:, :2], axis=1))
        long = np.linalg.norm(np.diff(c[..., :2], axis=1), axis=2).sum(1)
        n = np.maximum(1, np.ceil(np.maximum(long / (STEP * cell), np.sqrt(bent / (8 * OFF * cell))))).astype(int)
        k = np.repeat(np.arange(len(c)), n)
        t = (np.arange(len(k)) - np.repeat(np.cumsum(n) - n, n)) / n[k]
        by = np.stack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3], 1)
        q = np.einsum("nk,nkd->nd", by, c[k])
        if not closed:
            q = np.vstack([q, c[-1:, 3]])
        lines.append((q, closed))
    q = np.concatenate([x for x, _ in lines])
    verbs = np.concatenate([np.r_[V.MoveTo, np.full(len(x) - 1, V.LineTo), *([V.Close] if closed else [])] for x, closed in lines]).astype(np.uint8)
    out = [("fill", (verbs, q[:, :2], None if p.line.widths is None else q[:, 2]))]
    if p.wide > WIDE * cell and p.node.dash is None and float(p.value("stroke_opacity")[0]) > 0:
        rings = [r for x, closed in lines for r in around(x[:, :2], x[:, 2] * p.wide / 2, closed, p.node, OFF * cell)]
        if rings:  # none round what has no length
            out.append(("stroke", (ring_verbs([len(r) for r in rings]), np.concatenate(rings), None)))
    return out


def around(line: np.ndarray, half: np.ndarray, closed: bool, node, slack: float) -> list[np.ndarray]:
    """The outline of a stroke along a line of short pieces, half as wide as said at each place: one ring, or two of a closed line. What it lies over twice it goes round twice, the same way."""
    keep = np.r_[True, np.linalg.norm(np.diff(line, axis=0), axis=1) > 1e-9]
    if closed and np.linalg.norm(line[0] - line[-1]) < 1e-9:
        keep[-1] = False
    line, half = line[keep], half[keep]
    n = len(line)
    if n < 2:
        if node.cap == fb.LineCap.Butt or not n:
            return []
        t = np.arange(24) * math.tau / 24
        return [line + half[0] * np.stack([np.cos(t), np.sin(t)], 1)]
    d = np.roll(line, -1, 0) - line if closed else np.diff(line, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    normal = np.stack([-d[:, 1], d[:, 0]], 1)

    def arc(at, r, a, turn):
        steps = max(1, int(np.ceil(abs(turn) / (2 * math.acos(max(0.0, 1 - min(1.0, slack / max(r, 1e-12))))) if r > slack else 1)))
        t = a + turn * np.linspace(0, 1, steps + 1)
        return at + r * np.stack([np.cos(t), np.sin(t)], 1)

    def side(sign):
        """The places at one side of it, from its beginning on."""
        out = []
        for i in range(n):
            before = normal[i - 1] if closed or i else normal[0]
            after = normal[i] if closed or i < n - 1 else normal[-1]
            turn = math.atan2(before[0] * after[1] - before[1] * after[0], float(before @ after))
            if abs(turn) < .3:  # a curve
                m = before + after
                out.append(line[i] + sign * half[i] * m / max(float(m @ before), 1e-9) * 1.0)
                continue
            a, b = line[i] + sign * half[i] * before, line[i] + sign * half[i] * after
            if turn * sign > 0:  # the inner side: over its own middle, or the ends of short pieces would stick out
                out += [a, line[i], b]
            elif node.join == fb.LineJoin.Round:
                out += list(arc(line[i], half[i], math.atan2(*(sign * before)[::-1]), turn))
            elif node.join == fb.LineJoin.Miter and 1 / max(math.cos(turn / 2), 1e-9) <= node.miter_limit:
                m = before + after
                out.append(line[i] + sign * half[i] * m / max(float(m @ before), 1e-9))
            else:
                out += [a, b]
        return np.array(out)

    left, right = side(1), side(-1)
    if closed:
        return [right, left[::-1]]
    ends = []
    for at, r, way in ((line[-1], half[-1], d[-1]), (line[0], half[0], -d[0])):
        if node.cap == fb.LineCap.Round:
            ends.append(arc(at, r, math.atan2(-way[0], way[1]), math.pi)[1:-1])
        elif node.cap == fb.LineCap.Square:
            across = np.array([-way[1], way[0]])
            ends.append(np.stack([at + r * (way - across), at + r * (way + across)]))
        else:
            ends.append(np.empty((0, 2)))
    return [np.vstack([right, ends[0], left[::-1], ends[1]])]


def _lies(side) -> tuple:
    """How a picture of all that a drawing was looked at on lies in its coordinates."""
    size = side.look.shape[0] * side.cell
    return size, 0.0, 0.0, size, *map(float, side.low)


def _beside(side: Silhouette) -> np.ndarray:
    """What is painted beside its gaps, in them: the colour of what is nearest, but not of what stands in one."""
    from scipy import ndimage

    a = _few(side)
    n = side.look.shape[0]
    stand = ndimage.map_coordinates(side._stand.astype(float), np.meshgrid(*[(np.arange(FAR) + .5) * n / FAR - .5] * 2, indexing="ij"), order=1)
    stand = ndimage.maximum_filter(stand, 5) > .02
    return _spread(a, a[..., 3] * ~stand, ((.7, 1.0), (2, 1e-3), (6, 1e-6), (18, 1e-9)), side.most)


def _few(side: Silhouette) -> np.ndarray:
    """What a drawing looks like on few squares."""
    from scipy import ndimage

    n = side.look.shape[0]
    k = max(1, int(n / FAR / 2))
    at = np.meshgrid(*[(np.arange(FAR) + .5) * n / FAR - .5] * 2, indexing="ij")
    return np.stack([ndimage.map_coordinates(ndimage.uniform_filter(c.astype(float), k), at, order=1) for c in np.moveaxis(side.look, 2, 0)], 2)


def _spread(a: np.ndarray, much: np.ndarray, wides: Sequence[tuple], most: float) -> np.ndarray:
    """A picture smoothed, by `much` of each place: by the first of the widths, and where nothing is so near by the next."""
    from scipy import ndimage

    total = weight = 0
    a = a * (much / np.maximum(a[..., 3], 1e-6))[..., None]
    for wide, share in wides:
        total = total + share * np.stack([ndimage.gaussian_filter(c, wide, mode="constant") for c in np.moveaxis(a, 2, 0)], 2)
    weight = np.maximum(total[..., 3:], 1e-300)
    colour = np.where(total[..., 3:] > 1e-200, total[..., :3] / weight, .5)
    alpha = np.full((*a.shape[:2], 1), 1.0 if most > .98 else most)
    return np.rint(np.clip(np.concatenate([colour, alpha], 2), 0, 1) * 255).astype(np.uint8)[::-1]


def _polygons(weights: list, moves, name: str) -> N.LinearPath:
    return N.LinearPath(ring_verbs([len(w) for w in weights]), moving(np.concatenate(weights).astype(np.float32), moves), type_name=name)


from .figure import Figure  # noqa: E402 - it draws with what is here

__all__ = ["Curve", "Figure", "Way", "between", "eased", "stage"]
