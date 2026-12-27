"""One shape under way from a drawing to another: both drawings bent along the one flow that `laid.lay` found between them, so that they have one outline at every moment, and
mixed colour with colour under that one cover.

`Between` says where everything is at each share of the way, in numbers; `stage` makes the nodes that draw it by an expression of that share.

**The paint.** Where what is painted inside the two is the same (two key drawings of one figure), the paint of the one goes over into that of the other in the middle of the way. Where it isn't, two
drawings seen through one another would be a cross-fade, so what is painted goes over by way of what each is from far: the eyes of a cat melt into its fur, the fur turns into the colour of the hull,
and the portholes come up in that. At every moment the shares of what is laid over one another add up to one, and are added, so they cover as much as one drawing does.

**What only one of them shows** goes behind the edge of what both show, and is cut there: it is seen outside of it alone. So nothing lies under anything, and what is half transparent stays so.

**The one outline** is what both have halfway, carried along the flow. A drawing of its own stands a little past that, a corner that is sharp in it and round in the other: so until the middle the shape
is the first one's edge, which closes in on the common outline, and from there on the second's, which goes out from it (`_Side.edge`)."""

from __future__ import annotations

import math
from typing import Sequence

import numpy as np

from palladion import expr as X
from palladion.core import nodes as N
from palladion.core.linear import moving
from palladion.ir import schema_fb as fb
from palladion.morph import laid as L
from palladion.rig.bend import bendables, widths_cut
from palladion.rig.net import net

from .drawn import Drawn, Piece

V = fb.PathVerb
#: The shares of the way at which it is told; a smooth curve goes through them.
AT = (0.0, .25, .5, .75, 1.0)
#: More than this of the two has no place in the other: then all of the one becomes all of the other.
LITTLE = .4
#: So sure, on the mean, that what is painted inside the one is what is painted inside the other: then the paint goes over at once.
ALIKE = .75
#: From where to where the paint goes over then; and else, from where to where what is painted small goes, and what is painted large goes over.
AT_ONCE, SMALL, LARGE = (.32, .68), (.12, .5), (.22, .78)
#: Up to where what only one shows is gone. What stands a little past the outline of both is cut, and a hole closes, by then too, or before the paint goes over at once.
GOES, CUT = .5, AT_ONCE[0]
#: So many squares apart it is told where places go; on so many each way what a drawing is from far, which is blurred by so much of its size.
TOLD, FAR, BLUR = 3, 96, .05
#: Gaps as narrow as this, of the size, are none where the one drawing becomes the other whole.
GAPS = .03


def shares(r, m=X) -> list:
    """How much each of the shares `AT` counts at the share `r`: the one curve through them all (Lagrange's)."""
    out = []
    for i, a in enumerate(AT):
        v = 1.0
        for j, b in enumerate(AT):
            if i != j:
                v = v * ((r - float(b)) / float(a - b))
        out.append(v)
    return out


def eased(r, a: float, b: float, m=X):
    """0 up to a, 1 from b on, and smoothly between."""
    u = m.clip((r - a) / (b - a), 0.0, 1.0)
    return u * u * (3.0 - 2.0 * u)


class Put:
    """How a drawing lies before it is laid on the other: about `middle`, `size` times as large, its middle at the origin."""

    def __init__(self, middle, size: float):
        self.middle, self.size = np.asarray(middle, float), size

    def to(self, p) -> np.ndarray:
        return (np.asarray(p, float) - self.middle) * self.size

    def back(self, q) -> np.ndarray:
        return np.asarray(q, float) / self.size + self.middle


class _Seen:
    """A drawing as `lay` looks at it, put so. `closed`: gaps as narrow as this are none."""

    def __init__(self, drawing: Drawn, put: Put, closed: float = 0.0):
        self.drawing, self.put, self.closed, self._most = drawing, put, closed, None
        x0, y0, x1, y1 = drawing.box
        self.box = (*put.to((x0, y0)), *put.to((x1, y1)))

    def solid(self, a: np.ndarray) -> np.ndarray:
        """The same as if what is most solid of the drawing were quite so."""
        if self._most is None:
            x0, y0, x1, y1 = self.drawing.box
            few = self.drawing((x0, y0), max(x1 - x0, y1 - y0, 1e-9) / 128, (128, 128))[..., 3]
            self._most = float(np.quantile(few[few > .02], .9)) if (few > .02).any() else 1.0
        return np.minimum(a / self._most, 1.0) if self._most < .98 else a

    def __call__(self, low, cell, size):
        a = self.solid(self.drawing(self.put.back(low), cell / self.put.size, size))
        if not self.closed:
            return a
        from scipy import ndimage

        k = self.closed / 2 / cell
        on = np.pad(a[..., 3] > .5, int(k) + 2)
        shut = ndimage.distance_transform_edt(ndimage.distance_transform_edt(~on) <= k) > k
        shut = shut[int(k) + 2:-int(k) - 2, int(k) + 2:-int(k) - 2] & (a[..., 3] < 1)
        near = ndimage.distance_transform_edt(a[..., 3] < .98, return_distances=False, return_indices=True)
        return np.where(shut[..., None], a[tuple(near)], a)


class Between:
    """Where the places of two drawings are at each share of the way from the first to the second, but for how far the way goes, which is the object's own move: all of it lies about the middle of
    the first one's box."""

    def __init__(self, first: Drawn, second: Drawn, marks: Sequence[tuple] = ()):
        boxes = np.array([first.box, second.box])
        self.middles = (boxes[:, :2] + boxes[:, 2:]) / 2
        w, h = np.maximum(boxes[:, 2:] - boxes[:, :2], 1e-9).T
        self.grows = float(np.sqrt(w[1] * h[1] / (w[0] * h[0])))
        self.puts = Put(self.middles[0], 1.0), Put(self.middles[1], 1 / self.grows)
        marks = [(self.puts[0].to(a), self.puts[1].to(b)) for a, b in marks]
        self.seen = [_Seen(d, p) for d, p in zip((first, second), self.puts)]
        self.laid = L.lay(*self.seen, marks)
        self.cell, self._told, self._look = self.laid._cell, {}, {}
        self.whole = self.laid.apart[0] > LITTLE
        self.alike = not self.whole and self._sure() >= ALIKE
        if not self.alike:  # two things seen from far: what gaps there are in them is no matter
            size = max(max(s.box[2] - s.box[0], s.box[3] - s.box[1]) for s in self.seen)
            self.laid = L.lay(*(_Seen(s.drawing, s.put, GAPS * size) for s in self.seen), marks, whole=self.whole)
            self.cell, self._told = self.laid._cell, {}
        #: The outline that both have halfway. Where the one was pulled far to be the other, what is rough of it is the pulling's.
        self.outline = [_even(p, 2.5 * self.cell) for p in self.laid.outline] if self.whole else self.laid.outline

    def _sure(self) -> float:
        """How sure it is, on the mean over what both show, that what is painted there is the same."""
        from .drawn import cover

        if not self.laid.outline:
            return 0.0
        k = L.SQUARES // 64
        a = cover(_ring_verbs([len(p) for p in self.laid.outline]), np.concatenate(self.laid.outline), self.laid._low, self.cell * k, (64, 64))
        y, x = np.nonzero(a > .9)
        inside = self.laid._low + np.stack([x + .5, y + .5], 1) * self.cell * k
        return float(self.laid.sure(self.at(inside, .5)[0], 0).mean()) if len(inside) else 0.0

    def size(self, share: float) -> float:
        """How large the one shape is then, 1 as the first."""
        return self.grows ** share

    def _quarter(self, way: int) -> L.Way:
        """A quarter of the way there, or back."""
        if way not in self._told:
            count = int(np.ceil(L.SQUARES / TOLD)) + 9
            self._told[way] = L.Way(self.laid._flow, .25 * way * (-1 if self.laid.turned else 1), -4 * TOLD, TOLD, count)
        return self._told[way]

    def at(self, q: np.ndarray, start: float) -> np.ndarray:
        """Where laid places are at each of AT, that are there at the share `start`: 0, the first drawing's own, .5, or 1, the second's. Shares x places x 2."""
        put, k = self.laid._put, int(round(4 * start))
        q = np.asarray(q, float).reshape(-1, 2)
        out = [None] * len(AT)
        out[k] = p = self.laid._in(q if put is None else put(q, .5 - start))
        for way, stop in ((1, len(AT)), (-1, -1)):
            p = out[k]
            for i in range(k + way, stop, way):
                out[i] = p = p + self._quarter(way)(p)
        out = [self.laid._out(p) for p in out]
        return np.stack(out if put is None else [put(p, a - .5) for p, a in zip(out, AT)])

    def columns(self, q: np.ndarray, start: float) -> np.ndarray:
        """The same as the object has them, a row for each place: x and y at the first of AT, at the second, and so on."""
        out = self.at(q, start) * np.array([self.size(a) for a in AT])[:, None, None] + self.middles[0]
        return np.moveaxis(out, 0, 1).reshape(len(q), -1)

    def look(self, of: int) -> np.ndarray:
        """The drawing on the squares it was laid by."""
        if of not in self._look:
            its = self.seen[of]
            self._look[of] = its.drawing(its.put.back(self.laid._low), self.cell / its.put.size, (L.SQUARES, L.SQUARES))
        return self._look[of]

    def on(self, picture: np.ndarray, laid_places: np.ndarray) -> np.ndarray:
        """What such squares have at places."""
        from scipy import ndimage

        at = ((laid_places - self.laid._low) / self.cell - .5).T[::-1]
        return np.stack([ndimage.map_coordinates(c, at, order=1) for c in np.moveaxis(picture, 2, 0)], 1)

    def alone(self, of: int) -> list:
        return [p for p in self.laid.alone if p.of == of]


class Halfway:
    """The way of what lies halfway, as a way of bending (`rig.bend`): two columns for each of AT, where a place is then, aside and up."""

    def __init__(self, between: Between):
        self.between = between

    def __len__(self) -> int:
        return 2 * len(AT)

    def weights(self, points) -> np.ndarray:
        b = self.between
        return b.columns(points, .5)

    def slopes(self, points) -> np.ndarray:
        p, h = np.asarray(points, float).reshape(-1, 2), self._step()
        return np.stack([(self.weights(p + e) - self.weights(p - e)) / (2 * h) for e in (np.array([h, 0]), np.array([0, h]))], 1)

    def _step(self) -> float:
        return .25 * self.between.cell

    def poses(self) -> list[np.ndarray]:
        """Where its columns are taken at some shares of the way: what a curve is cut for."""
        return [np.array(values(shares(r, np)), float) for r in (0.0, .15, .35, .5, .65, .85, 1.0)]


class Along(Halfway):
    """How drawing `of` goes, from its own coordinates."""

    def __init__(self, between: Between, of: int):
        self.between, self.of = between, of

    def weights(self, points) -> np.ndarray:
        b = self.between
        return b.columns(b.puts[self.of].to(np.asarray(points, float).reshape(-1, 2)), self.of)

    def _step(self) -> float:
        return .25 * self.between.cell / self.between.puts[self.of].size


def values(much: Sequence) -> list[tuple]:
    """The value of each column of `Between.columns`, each of AT counting so much."""
    return [x for v in much for x in ((v, 0.0), (0.0, v))]


def stage(first: Drawn, second: Drawn, between: Between, r) -> N.Group:
    """The one shape, by an expression `r` of its share of the way."""
    out = N.Group(type_name="OneShape")
    out.isolate = True
    sides = [_Side(d, between, of, r) for of, d in enumerate((first, second))]
    if between.alike:
        over = eased(r, *AT_ONCE)
        own = 1.0 - over, over
    else:
        a, b = SMALL
        own = 1.0 - eased(r, a, b), eased(r, 1 - b, 1 - a)
        left, over = 1.0 - own[0] - own[1], eased(r, *LARGE)
        from_far(out, between, sides, r, (left * (1.0 - over), left * over))
    for side, much in zip(sides, own):
        side.draw(out, much)
    return out


def from_far(out: N.Group, between: Between, sides: Sequence["_Side"], r, much: tuple) -> None:
    """The one shape painted with what each drawing is from far, so much of the one and of the other."""
    from scipy import ndimage

    way = Halfway(between)
    lines = [p for side in sides for p in side.wide]
    points = np.concatenate(lines)
    low, high = points.min(0), points.max(0)
    side = float((high - low).max()) * 1.04 / FAR
    size = np.maximum(np.ceil((high - low) * 1.04 / side).astype(int), 2)
    low = (low + high) / 2 - size * side / 2
    y, x = np.mgrid[:size[1], :size[0]] + .5
    p = np.stack([low[0] + x * side, low[1] + y * side], -1).reshape(-1, 2)
    n = net([(_ring_verbs([len(q)]), q) for q in lines], way, moves=way.poses())
    rest = N.RestMesh(n.places, n.triangles, moving(n.weights.astype(np.float32), values(shares(r))))
    out.add(rest)
    k = max(1, int(side / between.cell / 2))
    there = between.at(p, .5)
    for of in (0, 1):
        few = np.stack([ndimage.uniform_filter(c, k) for c in np.moveaxis(between.look(of), 2, 0)], 2)
        a = between.on(few, there[-of]).reshape(size[1], size[0], 4)
        on, s = (a[..., 3] > .02).astype(float), BLUR * FAR
        total = weight = 0
        for wide, share in ((s, 1.0), (3 * s, 1e-3), (12 * s, 1e-6)):  # past what is painted goes on what is nearest
            total = total + share * np.stack([ndimage.gaussian_filter(c, wide, mode="constant") for c in np.moveaxis(a, 2, 0)], 2)
            weight = weight + share * ndimage.gaussian_filter(on, wide, mode="constant")
        a = total / np.maximum(weight, 1e-12)[..., None]
        colour = a[..., :3] / np.maximum(a[..., 3:], 1e-6)
        pixels = np.rint(np.clip(np.concatenate([colour, a[..., 3:]], 2), 0, 1) * 255).astype(np.uint8)[::-1]
        paint = N.ImagePaint(pixels)
        out.add(paint)
        for half, its in enumerate(sides):  # the shape that the first makes until the middle, and the second from there on
            shape = its.edge("FromFar")
            shape.rest, shape.fill_paint = rest, N.PaintUse(paint, (size[0] * side, 0, 0, size[1] * side, *low), "rest")
            shape.fill_opacity, shape.stroke_opacity, shape.stroke_width, shape.blend = much[of], 0.0, 0.0, fb.BlendMode.PlusLighter
            lit = X.where(much[of] > 0.0, 1.0, 0.0)
            shape.visible = X.where(r < .5, lit, 0.0) if half == 0 else X.where(r < .5, 0.0, lit)
            out.add(shape)


def _ring_verbs(counts: Sequence[int]) -> np.ndarray:
    return np.concatenate([np.r_[V.MoveTo, np.full(n - 1, V.LineTo), V.Close] for n in counts]).astype(np.uint8)


def _even(line: np.ndarray, wide: float) -> np.ndarray:
    """A closed line without what is smaller than this."""
    from scipy import ndimage

    step = np.linalg.norm(np.roll(line, -1, 0) - line, axis=1)
    if step.sum() < 12 * wide:
        return line
    n = max(8, int(step.sum() / (wide / 2)))
    on = np.linspace(0, step.sum(), n, endpoint=False)
    p = np.stack([np.interp(on, np.r_[0, np.cumsum(step)], np.r_[line[:, d], line[0, d]]) for d in (0, 1)], 1)
    return ndimage.gaussian_filter1d(p, 2.0, axis=0, mode="wrap")


def _on_squares(between: Between, lines: Sequence[np.ndarray]) -> np.ndarray:
    """How much of each square that the drawings were laid by lies within these lines, halfway."""
    from .drawn import cover

    return cover(_ring_verbs([len(p) for p in lines]), np.concatenate(lines), between.laid._low, between.cell, (L.SQUARES, L.SQUARES))


def _within(line: np.ndarray, points: np.ndarray) -> np.ndarray:
    """Which places lie in a closed line."""
    a, z = line[None], np.roll(line, -1, 0)[None]
    x, y = points[:, 0, None], points[:, 1, None]
    crosses = (a[..., 1] > y) != (z[..., 1] > y)
    with np.errstate(all="ignore"):
        left = x < a[..., 0] + (y - a[..., 1]) * (z[..., 0] - a[..., 0]) / (z[..., 1] - a[..., 1])
    return (crosses & left).sum(1) % 2 == 1


def _dense(line: np.ndarray, often: int = 4) -> np.ndarray:
    u = np.arange(often)[:, None] / often
    return (line[:, None] * (1 - u) + np.roll(line, -1, 0)[:, None] * u).reshape(-1, 2)


def _reaching(line: np.ndarray, to: np.ndarray, others: Sequence[np.ndarray], starts: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """A closed line and where each of its places goes on the others, given as the nearest one's number: with places put in where two neighbours go far from each other on one line, so that it reaches
    all that lies between, a notch say that is in the other alone."""
    ours, theirs = [], []
    ring = np.searchsorted(starts, to, "right") - 1
    for i in range(len(line)):
        j = (i + 1) % len(line)
        other = others[ring[i]]
        on = other[(to[i] - starts[ring[i]] + np.arange((to[j] - to[i]) % len(other))) % len(other)] if ring[i] == ring[j] else other[:0]
        if not 1 < len(on) < len(other) / 2:
            on = other[[to[i] - starts[ring[i]]]]
        on = on[::4]
        u = np.arange(len(on))[:, None] / len(on)
        ours.append(line[i] * (1 - u) + line[j] * u)
        theirs.append(on)
    return np.concatenate(ours), np.concatenate(theirs)


def _outward(line: np.ndarray) -> np.ndarray:
    """At each place of a closed line that goes round what it holds counterclockwise, one step out."""
    t = np.roll(line, -1, 0) - np.roll(line, 1, 0)
    n = np.stack([t[:, 1], -t[:, 0]], 1)
    return n / np.maximum(np.linalg.norm(n, axis=1), 1e-12)[:, None]


class _Side:
    """One of the two drawings on its way: its outlines cut for it, its net, and the edge it is seen within."""

    #: How far past the outline of both, in squares, what a drawing shows is still the one shape's.
    PAST = 7

    def __init__(self, drawing: Drawn, between: Between, of: int, r):
        self.drawing, self.between, self.of, self.r = drawing, between, of, r
        self.way, self.goes = Along(between, of), shares(r)
        self.leaves = [p for p in drawing.leaves if len(p.points)]
        poses = self.way.poses()
        lines = [(p.line.verbs, p.points) for p in self.leaves]
        # a column says where a place is and not how far it goes, so a curve is cut without what it was at rest
        self.shapes = {id(p): s for p, s in zip(self.leaves, bendables(lines, self.way, moves=poses))}
        painted = [p for p in self.leaves if p.node.fill_paint is not None or p.node.stroke_paint is not None]
        self.rest = None
        if painted:
            self.net = net([(p.line.verbs, p.points) for p in painted], self.way, moves=poses, margin=max(p.wide for p in painted) / 2)
            self.rest = self._net(self.net.weights, values(self.goes))
        self.grows = X.exp((r if of == 0 else r - 1.0) * math.log(between.grows)) if abs(between.grows - 1) > 1e-3 else 1.0
        self.alone = between.alone(of)
        self._edges()

    def _net(self, weights, moves) -> N.RestMesh:
        return N.RestMesh(self.net.places, self.net.triangles, moving(weights.astype(np.float32), moves))

    def left(self, until: float):
        """1 where the drawing is as it was drawn, 0 from `until` on, by its own way."""
        return 1.0 - eased(self.r, 0.0, until) if self.of == 0 else eased(self.r, 1.0 - until, 1.0)

    def draw(self, out: N.Group, much) -> None:
        core = N.Group(type_name="Drawing")
        core.isolate, core.blend, core.layer_opacity = True, fb.BlendMode.PlusLighter, much
        core.visible = X.where(much > 0.0, 1.0, 0.0)
        core.add(self._clip())
        self._put(core, None, self.rest)
        out.add(core)
        for part in self.alone:
            out.add(self._alone(part))

    # -- what only this one shows ---------------------------------------------------------------------
    def _alone(self, part) -> N.Group:
        b, put, left = self.between, self.between.puts[self.of], self.left(GOES)
        root = b.at(part.root, .5)[:, 0]
        sizes = np.array([b.size(a) for a in AT])[:, None]
        # so far besides its own way it goes, for a place that is at x: (small - 1) (x - middle - its root) + away
        add = ((1 - part.small) * (b.middles[0] + sizes * root) + part.away * sizes).reshape(-1)
        moves = values([*self.goes, *((1.0 - left) * v for v in self.goes)])
        gone = lambda w: np.c_[w, (part.small - 1) * w + add]  # noqa: E731
        lies = put.back(part.line)
        low, high = lies.min(0), lies.max(0)
        g = N.Group(type_name="Alone")
        g.isolate, g.blend, g.visible = True, fb.BlendMode.PlusLighter, X.where(left > 0.0, 1.0, 0.0)
        g.add(self._clip(outside=True))
        inner = N.Group(type_name="Part")
        inner.isolate = True
        rings = [x + 1.5 * b.cell / put.size * _outward(x) for x in (lies, *(put.back(h) for h in part.holes))]
        clip = _polygon([gone(self.way.weights(x)) for x in rings], moves, "Clip")
        clip.group_part = fb.Part.Clip
        inner.add(clip)
        rest = None if self.rest is None else self._net(gone(self.net.weights), moves)
        self._put(inner, (low, high, gone, moves), rest)
        g.add(inner)
        return g

    # -- the edge ----------------------------------------------------------------------------------------
    def _edges(self) -> None:
        """The outline that both have; and this drawing's own, all round but where a part begins that is seen by itself. From each place of its own it is the shortest way to
        a place of the other, so that the one closes in on the other and never crosses itself."""
        from scipy import ndimage
        from scipy.spatial import cKDTree

        b, lines = self.between, self.between.outline
        self.closes = [(k, root) for k, line in enumerate(lines) if (root := self._closes(line)) is not None]
        shut = {k for k, _ in self.closes}
        islands = [i for i, p in enumerate(lines) if i not in shut and any(_within(lines[k], p[:1])[0] for k in shut)] if shut else []
        on = _on_squares(b, [p for k, p in enumerate(lines) if k not in shut and k not in islands])
        near = np.clip(self.PAST + .5 - ndimage.distance_transform_edt(on < .5), 0, 1)
        deep = np.clip(ndimage.distance_transform_edt(on > .5) - 2 * self.PAST + .5, 0, 1)  # a gap there is of what is painted, no more of the outline
        for p in self.alone:
            near *= 1 - np.minimum(1, ndimage.maximum_filter(_on_squares(b, [b.at(q, self.of)[2] for q in (p.line, *p.holes)]), 3))
        y, x = np.nonzero(near)
        own = np.zeros_like(near)
        own[y, x] = b.on(b.seen[self.of].solid(b.look(self.of))[..., 3:], b.at(b.laid._low + (np.stack([x, y], 1) + .5) * b.cell, .5)[-self.of])[:, 0]
        rings = [b.laid._low + (p + .5) * b.cell for p in L.lines(np.maximum(deep, np.minimum(own, near))) if abs(L.area(p)) > 30]
        tight = [_dense(p) for p in lines]
        tree, starts = cKDTree(np.concatenate(tight)), np.cumsum([0, *map(len, tight)])
        pairs = [_reaching(p, tree.query(p)[1], tight, starts) for p in rings]
        pairs += [(lines[i], lines[i]) for i in islands]
        #: The rings of the edge as it is at first, halfway's coordinates.
        self.wide = [p for p, _ in pairs]
        pairs += [(np.broadcast_to(at, lines[k].shape), lines[k]) for k, at in self.closes]
        way, end = Halfway(b), slice(-2, None) if self.of else slice(0, 2)
        # as the object has them: where each place is at first, where it goes, and how far past the drawing it is for the drawing itself, which is let through whole
        self.rings = [np.c_[w := way.weights(x), way.weights(z), way.weights(x + 1.5 * b.cell * _outward(x))[:, end] - w[:, end]] for x, z in pairs]

    def _closes(self, line: np.ndarray) -> np.ndarray | None:
        """Of a hole of what both show that this one has none in: the place on which it closes. None of any other line, and of a hole so bent that it can't close on one place."""
        b = self.between
        if L.area(line) >= 0:
            return None
        rim = [p for p in self.alone if np.linalg.norm(b.at(p.line, self.of)[2][:, None] - line[None], axis=2).min(1).max() < 4 * b.cell]
        if not rim:
            return None
        low, high = line.min(0), line.max(0)
        t = (np.arange(24) + .5) / 24
        p = np.stack(np.meshgrid(*(a + (z - a) * t for a, z in zip(low, high))), -1).reshape(-1, 2)
        p = p[_within(line, p)]
        if not len(p):
            return None
        # from the root every place of the rim is seen: the rim goes round it one way all along
        a, z = line[None] - p[:, None], np.roll(line, -1, 0)[None] - p[:, None]
        turns = a[..., 0] * z[..., 1] - a[..., 1] * z[..., 0]
        bad = np.maximum(turns, 0).sum(1) / np.abs(turns).sum(1)
        if bad.min() > .02:
            return None
        good = p[bad <= max(bad.min(), .005)]
        self.alone = [x for x in self.alone if not any(x is y for y in rim)]
        return good.mean(0)

    def edge(self, name: str, outside: bool = False) -> N.LinearPath:
        """The outline of the one shape as long as this drawing makes it, or all but what is in it."""
        left, past, weights = self.left(CUT if self.between.alike else GOES), self.left(SMALL[0]), self.rings
        if outside:
            b = self.between
            big = b.middles[0] + 40 * max(1.0, b.grows) * b.cell * L.SQUARES * np.array([(-1, -1), (1, -1), (1, 1), (-1, 1)])
            weights = [np.c_[np.tile(big, (1, 2 * len(AT))), np.zeros((4, 2))], *(w[::-1] for w in weights)]
        return _polygon(weights, values([*(f * v for f in (left, 1.0 - left) for v in self.goes), past]), name)

    def _clip(self, outside: bool = False) -> N.LinearPath:
        out = self.edge("Clip", outside)
        out.group_part = fb.Part.Clip
        return out

    # -- the drawing itself -------------------------------------------------------------------------------
    def _put(self, into: N.Group, part, rest) -> None:
        if rest is not None and rest.parent is None:
            into.add(rest)
        for t in self.drawing.tops:
            if (made := self._made(t, part, rest)) is not None:
                into.add(made)

    def _made(self, p: Piece, part, rest) -> N.Node | None:
        kids = [k for x in p.kids if (k := self._made(x, part, rest)) is not None]
        shape = self.shapes.get(id(p))
        if shape is not None and part is not None and ((p.points.min(0) - p.wide / 2 > part[1]).any() or (p.points.max(0) + p.wide / 2 < part[0]).any()):
            shape = None
        if shape is None and not kids:
            return None
        node = p.node
        if shape is None:
            g = N.Group(type_name=node.type_name)
        else:
            weights, moves = (shape.weights, values(self.goes)) if part is None else (part[2](shape.weights), part[3])
            widths = None if p.line.widths is None else widths_cut(p.line.verbs, p.points, p.line.widths, shape)
            g = N.LinearPath(shape.verbs, moving(weights.astype(np.float32), moves), pieces=shape.pieces, widths=widths, type_name=node.type_name)
            for k in ("fill_rule", "join", "cap", "miter_limit", "dash"):
                setattr(g, k, getattr(node, k))
            for prop in ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity"):
                v = p.value(prop)
                setattr(g, prop, v if len(v) > 1 else v[0])
            g.stroke_width = p.wide * self.grows
            for name in ("fill_paint", "stroke_paint"):
                if (use := getattr(node, name)) is not None:
                    paint = use.node.copy()
                    g.add(paint)
                    g.rest = rest
                    setattr(g, name, N.PaintUse(paint, p.place(use), "rest"))
        g.isolate, g.blend, g.mask_kind = node.isolate, node.blend, node.mask_kind
        g.opacity, g.layer_opacity = p.value("opacity")[0], p.value("layer_opacity")[0]
        for x, what in ((p.clip, fb.Part.Clip), (p.mask, fb.Part.Mask)):
            if x is not None and (m := self._made(x, None if part is None else (np.full(2, -1e18), np.full(2, 1e18), *part[2:]), rest)) is not None:
                m.group_part = what
                g.add(m)
        g.add(*kids)
        return g


def _polygon(weights: list, moves, name: str) -> N.LinearPath:
    return N.LinearPath(_ring_verbs([len(w) for w in weights]), moving(np.concatenate(weights).astype(np.float32), moves), type_name=name)


__all__ = ["Between", "stage"]
