"""What an object draws, as one picture: the tree of its nodes with every outline in the coordinates of one place, for `laid.lay` to look at and for `stage` to bend."""

from __future__ import annotations

import math
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion.core import nodes as N
from palladion.expr import Expr
from palladion.ir import schema_fb as fb
from palladion.paint import node as gradients
from palladion.rig.bend import cubics
from palladion.rig.light import covered

STILL = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)
#: A drawing no larger than this, or no more of which is there anywhere, is nothing.
TINY, SEEN = 1e-6, .02


class CantLay(NotImplementedError):
    """What `as_one` can't bend yet: `what` says which of the object, `instead` the form that does it."""

    def __init__(self, what: str, instead: str = "Fade from the one to the other, `P.FadeTransform(a, b)`", of: int | None = None):
        super().__init__(f"{what}. {instead}")
        self.of = of  # which of the two, where that is known


def nothing_seen(of: int | None = None) -> CantLay:
    return CantLay("nothing of it is seen as the change begins", "Fade the other one in or out by itself, `P.FadeIn(x)` or `P.FadeOut(x)`, or start when both have something to show", of)


def through(m, points) -> np.ndarray:
    """Places through a map, six numbers as an `Affine2d` has them."""
    return np.asarray(points, float).reshape(-1, 2) @ np.reshape(m[:4], (2, 2)) + m[4:]


def sized(m) -> float:
    """How much longer a map makes lengths, the mean of all ways."""
    return math.sqrt(abs(m[0] * m[3] - m[1] * m[2]))


class Line(NamedTuple):
    """An outline as a node draws it: its verbs, its points in its own coordinates, and its stroke's shares of width at each, if they differ."""

    verbs: np.ndarray
    points: np.ndarray
    widths: np.ndarray | None = None


class Piece:
    """A node of the drawing. `kids`: what it holds, back to front, its clip and its mask apart; `map`: from its own coordinates to the drawing's; `line`: what a leaf draws;
    `wide`: its stroke's width there; `value(prop)`: a property as the change finds it, and `paint(prop)` as it goes on while that runs (`Drawn.live`)."""

    live: Callable | None = None
    nets: Callable | None = None  # `(a net its paints lie on, the map to the drawing) -> Net`

    def __init__(self, node, map_, thick: float, number: Callable, line_of: Callable):
        self.node, self.map, self.thick = node, map_, thick
        self.parent_map, self.within = STILL, 1.0  # that of what holds it, and by how much that widens its strokes
        self.number, self.value = number, lambda prop: number(node, prop)
        self.kids: list[Piece] = []
        self.clip = self.mask = None
        self.line: Line | None = None
        self.wide = 0.0
        if isinstance(node, N.WholePicture):
            return
        if isinstance(node, N.DRAWS):
            self.line = line_of(node)
        if self.line is not None:
            self.wide = float(self.value("stroke_width")[0]) * thick
            self.points = through(map_, self.line.points)
        shown = []
        for c in node.children:
            if isinstance(c, (N._Paint, N.StopList)) or c.group_part == fb.Part.Source:
                continue
            if self._number(number, c, "visible") == 0:
                continue
            kid = Piece(c, gradients._through(map_, placed(c, number)), thick * float(number(c, "stroke_scale")[0]), number, line_of)
            kid.parent_map, kid.within = map_, thick
            if c.group_part == fb.Part.Clip:
                self.clip = kid if kid.line is not None else None
            elif c.group_part == fb.Part.Mask:
                self.mask = kid
            else:
                shown.append(((float(number(c, "z_index")[0]), float(number(c, "paint_rank")[0]), len(shown)), kid))
        self.kids = [k for _, k in sorted(shown, key=lambda x: x[0])]

    @staticmethod
    def _number(number, node, prop) -> float:
        return float(number(node, prop)[0])

    def margin(self) -> float:
        """How far a clear carrier has to go past the matched outlines to keep their effects."""
        edge = getattr(self.node, "edge", None)
        if edge is not None:
            amount = self.number(edge, "soft")[0]
            places = [self.number(p, "soft")[0] for p in edge.children if isinstance(p, N.EdgePlace)]
            return .5 * amount * max(places, default=1.) * np.linalg.norm(np.reshape(self.map[:4], (2, 2)), 2)
        if (like := vars(self.node).get("_like")) is not None:  # a picture of a part
            return like[2] * sized(self.map)
        if isinstance(self.node, N.WholePicture):
            use = self.node.fill_paint
            sigma = self.number(use.node, "blur_sigma")
            # A cast displaces its source by the translation of the paint in the cast's own axes.
            dx, dy = (use.placed(self.node) or STILL)[4:]
            a, b, c, d = self.map[:4]
            offset = math.hypot(a * dx + c * dy, b * dx + d * dy)
            source = gradients._through(self.parent_map, placed(use.node.source, self.number))
            blur = max(sigma) * np.linalg.norm(np.reshape(source[:4], (2, 2)), 2)
            return offset + 4 * blur
        return 0.

    def paint(self, prop: str) -> tuple:
        return (None if self.live is None else self.live(self.node, prop)) or self.value(prop)

    def leaves(self) -> list["Piece"]:
        out = [self] if self.line is not None else []
        for k in (*self.kids, *(x for x in (self.clip, self.mask) if x is not None)):
            out += k.leaves()
        return out

    def all(self) -> list["Piece"]:
        return [self, *(x for k in (*self.kids, *(m for m in (self.clip, self.mask) if m is not None)) for x in k.all())]

    # -- a look at it ------------------------------------------------------------------------------
    def look(self, low, cell: float, size) -> np.ndarray:
        """Its colours by how much is there, and how much, on `size` squares from `low` on, rows upward."""
        out = np.zeros((size[1], size[0], 4), np.float32)
        if self.line is not None and len(self.points):
            self._ink(out, low, cell)
        for k in self.kids:
            top = k.look(low, cell, size)
            if k.node.blend != fb.BlendMode.PlusLighter:
                out *= 1 - top[..., 3:]
            out += top
        out *= float(self.value("opacity")[0]) * float(self.value("layer_opacity")[0])
        out[..., :3] *= float(self.value("brightness")[0])
        if self.clip is not None:
            out *= cover(self.clip.line.verbs, self.clip.points, low, cell, size, self.clip.node.fill_rule)[..., None]
        if self.mask is not None:
            m = self.mask.look(low, cell, size)
            out *= (m[..., :3] @ (.2126, .7152, .0722) if self.node.mask_kind == fb.MaskKind.Luminance else m[..., 3])[..., None]
        return out

    def _ink(self, out: np.ndarray, low, cell: float) -> None:
        node, size = self.node, out.shape[1::-1]
        for part in ("fill", "stroke"):
            much = float(self.value(f"{part}_opacity")[0])
            if much <= 0 or part == "stroke" and self.wide <= 0:
                continue
            a = cover(self.line.verbs, self.points, low, cell, size, getattr(node, "fill_rule", fb.FillRule.NonZero)) if part == "fill" else \
                stroked(self.line, self.points, self.wide, low, cell, size)
            use, on = getattr(node, f"{part}_paint", None), a > 0
            if use is None:
                own = np.array([*self.value(f"{part}_color"), 1.0], np.float32)
                own = np.broadcast_to(own, (*a.shape, 4))
            else:
                y, x = np.nonzero(on)
                own = np.zeros((*a.shape, 4), np.float32)
                own[y, x] = self._paint(use, np.stack([low[0] + (x + .5) * cell, low[1] + (y + .5) * cell], 1), cell, part)
            top = own * (a * much)[..., None]
            out *= 1 - top[..., 3:]
            out += top

    def place(self, use) -> tuple:
        """From a paint's own coordinates to the drawing's."""
        six = use.placed(self.node) or STILL
        if use.unit == "box":
            low, high = self.line.points.min(0), self.line.points.max(0)
            w, h = high - low
            w, h = w or h, h or w
            six = gradients._through((w, 0.0, 0.0, h, *low), six)
        return six if use.unit == "rest" else gradients._through(self.map, six)

    def _paint(self, use, points: np.ndarray, cell: float, part: str) -> np.ndarray:
        """Colours of a paint at places of the drawing, multiplied by how much is there."""
        paint, m = use.node, self.place(use)
        if use.unit == "rest":
            points = self.nets(self.node.rest, self.map).back(points)
        q = (points - m[4:]) @ np.linalg.inv(np.reshape(m[:4], (2, 2)))
        if isinstance(paint, N.ImagePaint) and paint.pixels is not None:
            from palladion.morph.laid import Picture

            h, w = paint.pixels.shape[:2]
            got = Picture(paint.pixels)
            k = max(1, int(cell / sized(m) * math.sqrt(w * h)))
            got((0, 0), k, (1, 1))
            few = got._few[min(k, max(h, w))]
            from scipy import ndimage

            at = (q * (w, h) / min(k, max(h, w)) + .5).T[::-1]
            out = np.stack([ndimage.map_coordinates(c, at, order=1) for c in np.moveaxis(few, 2, 0)], 1)
            if paint.tinted:
                out = out[:, 3:] * np.array([*self.value(f"{part}_color"), 1.0])
            return out
        if isinstance(paint, N._Gradient):
            (x0, y0, r0), (x1, y1, r1) = self.number(paint, "start"), self.number(paint, "end")
            if isinstance(paint, N.LinearGradient):
                d = np.array([x1 - x0, y1 - y0])
                t = (q - (x0, y0)) @ d / max(float(d @ d), 1e-12)
            else:
                t = (np.linalg.norm(q - (x1, y1), axis=1) - r0) / max(r1 - r0, 1e-12)
            stops = [] if (its := paint.stop_list()) is None else its.children
            at = np.array([self.number(c, "offset")[0] for c in stops])
            colours = np.array([[*self.number(c, "fill_color"), 1.0] for c in stops], float) * np.array([[self.number(c, "opacity")[0]] for c in stops])
            return np.stack([np.interp(t, at, colours[:, k]) for k in range(4)], 1)
        return np.full((len(points), 4), (*vars(paint).get("_like", (.5, .5, .5)), 1.0))


def placed(node, number: Callable) -> tuple:
    """The map from a node's own coordinates to its parent's."""
    x, y, z, w = number(node, "rotation")
    if abs(x) > 1e-9 or abs(y) > 1e-9:
        raise CantLay("it is turned out of the plane")
    a = float(number(node, "angle")[0]) + 2 * math.atan2(z, w)
    (sx, sy, _), (lean, *_), (tx, ty, _) = (number(node, p) for p in ("scale", "skew", "translation"))
    c, s = math.cos(a), math.sin(a)
    return (c * sx, s * sx, (c * lean - s) * sy, (s * lean + c) * sy, float(tx), float(ty))


def _window(points: np.ndarray, pad: float, low, cell: float, size) -> tuple:
    a = np.floor((points.min(0) - pad - low) / cell).astype(int) - 1
    b = np.ceil((points.max(0) + pad - low) / cell).astype(int) + 1
    a, b = np.clip(a, 0, size), np.clip(b, 0, size)
    return (*a, *b)


def cover(verbs, points: np.ndarray, low, cell: float, size, rule: int = fb.FillRule.NonZero) -> np.ndarray:
    """How much of each square an outline covers, rows upward."""
    out = np.zeros((size[1], size[0]), np.float32)
    x0, y0, x1, y1 = _window(points, 0, low, cell, size)
    if x1 > x0 and y1 > y0:
        box = (low[0] + x0 * cell, low[1] + y0 * cell, low[0] + x1 * cell, low[1] + y1 * cell)
        out[y0:y1, x0:x1] = covered([(verbs, points)], box, (int(y1 - y0), int(x1 - x0)), evenodd=rule == fb.FillRule.EvenOdd)[::-1]
    return out


def stroked(line: Line, points: np.ndarray, wide: float, low, cell: float, size) -> np.ndarray:
    """How much of each square a stroke covers, its ends and corners taken as round."""
    from scipy.spatial import cKDTree

    out = np.zeros((size[1], size[0]), np.float32)
    x0, y0, x1, y1 = _window(points, wide / 2, low, cell, size)
    if x1 <= x0 or y1 <= y0:
        return out
    t = np.linspace(0, 1, 17)
    by = np.stack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3], 1)
    all_ = np.column_stack([points, np.ones(len(points)) if line.widths is None else line.widths])
    on = [np.einsum("tk,nkd->ntd", by, c) for c, _ in cubics(line.verbs, all_)]
    a, b = (np.concatenate([o[:, s].reshape(-1, 3) for o in on]) for s in (slice(None, -1), slice(1, None)))
    n = np.maximum(1, np.ceil(np.linalg.norm((b - a)[:, :2], axis=1) / (.4 * cell)).astype(int))
    k = np.repeat(np.arange(len(a)), n)
    u = (np.arange(len(k)) - np.repeat(np.cumsum(n) - n, n) + .5) / n[k]
    p = a[k] + u[:, None] * (b - a)[k]
    y, x = np.mgrid[y0:y1, x0:x1]
    q = np.stack([low[0] + (x + .5) * cell, low[1] + (y + .5) * cell], -1).reshape(-1, 2)
    d, near = cKDTree(p[:, :2]).query(q, distance_upper_bound=wide / 2 + 2 * cell)
    half = np.where(np.isfinite(d), p[np.minimum(near, len(p) - 1), 2] * wide / 2, 0)
    much = np.clip((half - np.where(np.isfinite(d), d, 1e9)) / cell + .5, 0, 1) * np.minimum(1, 2 * half / cell)
    out[y0:y1, x0:x1] = much.reshape(x.shape)
    return out


class Net:
    """A net that paints lie on, whose corners are at `at` in the drawing now."""

    def __init__(self, rest: N.RestMesh, at: np.ndarray):
        self.rest, self.at, self._back = rest, at, None

    def back(self, points: np.ndarray) -> np.ndarray:
        """Where places of the drawing lie at rest."""
        if self._back is None:
            from scipy.interpolate import LinearNDInterpolator, NearestNDInterpolator

            self._back = LinearNDInterpolator(self.at, self.rest.places), NearestNDInterpolator(self.at, self.rest.places)
        got = self._back[0](points)
        gone = np.isnan(got[:, 0])
        got[gone] = self._back[1](points[gone]) if gone.any() else 0
        return got


def points_of(terms, values: Callable) -> np.ndarray:
    """The places that a sum gives (`LinearPath.terms`), `values(expressions)` their numbers."""
    return sum(np.asarray(m, float) @ np.reshape(values(its), (-1, 2)) for m, its in terms)


class Drawn:
    """What several nodes draw together, `tops` pairs of a node and the map from its parent's coordinates to the drawing's. `live(node, prop)`: what goes on changing meanwhile, or None. `after`: the same drawing as something paints it
    meanwhile, and how far that has come."""

    #: All of it as a source that a net can be painted with (`picture.carry`), where some of it can't be bent by its outlines; how one is made; the same of some of its pieces, one each;
    #: and whether a piece is such.
    picture: N.Group | None = None
    make_picture: Callable | None = None
    of_pieces: Callable | None = None
    needs: Callable = staticmethod(lambda piece: False)
    after: tuple | None = None

    def __init__(self, tops: Sequence[tuple], number: Callable, line_of: Callable, live: Callable | None = None, values: Callable | None = None):
        self.tops = [Piece(n, gradients._through(m, placed(n, number)), thick * float(number(n, "stroke_scale")[0]), number, line_of) for n, m, thick in tops]
        for p, (_, m, thick) in zip(self.tops, tops):
            p.parent_map, p.within = m, thick
        self.tops.sort(key=lambda p: (float(p.value("z_index")[0]), float(p.value("paint_rank")[0])))  # from the back to the front
        self.leaves = [p for t in self.tops for p in t.leaves()]
        self.nets: dict[int, Net] = {}
        for p in self.leaves:
            p.live, p.nets = live, self._net
        self._values = values
        inked = [p for p in self.leaves if len(p.points)]
        if not inked:
            raise nothing_seen()
        low = np.min([p.points.min(0) - p.wide / 2 for p in inked], 0)
        high = np.max([p.points.max(0) + p.wide / 2 for p in inked], 0)
        self.box = (*low, *high)
        # Match on the shape, not on its shadow. An edge and a shadow can each spread past the other.
        self.margin = max((p.margin() for p in inked), default=0.) + max(
            (p.margin() for t in self.tops for p in t.all() if isinstance(p.node, N.WholePicture)), default=0.)

    def seen(self) -> "Drawn":
        """Itself, if anything of it is seen."""
        low, long = np.array(self.box[:2]), max(self.box[2] - self.box[0], self.box[3] - self.box[1])
        if max(np.ptp(p.points, 0).max() for p in self.leaves if len(p.points)) < TINY or self(low, long / 256, (256, 256))[..., 3].max() <= SEEN:
            raise nothing_seen()
        return self

    def _net(self, rest: N.RestMesh, map_) -> Net:
        if id(rest) not in self.nets:
            self.nets[id(rest)] = Net(rest, through(map_, points_of(rest.terms, self._values)))
        return self.nets[id(rest)]

    def __call__(self, low, cell: float, size) -> np.ndarray:
        out = np.zeros((size[1], size[0], 4), np.float32)
        for t in self.tops:
            top = t.look(low, cell, size)
            out = out * (1 - top[..., 3:]) + top
        return out


def copied(p: Piece, line: Callable, rest: Callable, grows, clips: bool = False) -> N.Node | None:
    """What a piece draws, bent: `line(piece, whether it is a clip or in one)` what has become of its parts, "fill" its outline, "stroke" that of a wide stroke, and none where it draws
    nothing; `rest(a node, or None)` the net that its paints lie on, or all others do, and `grows` how much larger all of it is."""
    kids = [k for x in p.kids if (k := copied(x, line, rest, grows, clips)) is not None]
    its = {} if p.line is None or not len(p.points) else line(p, clips)
    if not its and not kids:
        return None
    node = p.node

    def painted(g, part: str, of: str) -> None:
        setattr(g, f"{part}_color", p.paint(f"{of}_color"))
        setattr(g, f"{part}_opacity", p.paint(f"{of}_opacity")[0])
        if (use := getattr(node, f"{of}_paint")) is not None:
            paint = use.node.copy()
            for a, b in zip(_all(use.node), _all(paint), strict=True):
                for prop in _MOVES if isinstance(use.node, N._Gradient) else ():
                    if hasattr(type(a), prop):
                        v = (None if p.live is None else p.live(a, prop)) or p.number(a, prop)
                        setattr(b, prop, v if len(v) > 1 else v[0])
            g.add(paint)
            g.rest = rest(node if use.unit == "rest" else None)
            setattr(g, f"{part}_paint", N.PaintUse(paint, p.place(use), "rest"))

    if "fill" in its:
        g = its["fill"]
        for k in ("fill_rule", "join", "cap", "miter_limit", "dash"):
            setattr(g, k, getattr(node, k))
        painted(g, "fill", "fill")
        if "stroke" in its:
            g.stroke_width, g.stroke_opacity = 0.0, 0.0
            fill, stroke = g, its["stroke"]
            painted(stroke, "fill", "stroke")
            stroke.stroke_width, stroke.stroke_opacity = 0.0, 0.0
            g = N.Group(type_name=node.type_name)
            much = p.paint("fill_opacity")[0]
            g.add(*([fill] if isinstance(much, Expr) or much != 0 else []), stroke)
        else:
            painted(g, "stroke", "stroke")
            g.stroke_width = p.paint("stroke_width")[0] * p.thick * grows
    else:
        g = N.Group(type_name=node.type_name)
    g.isolate, g.blend, g.mask_kind = node.isolate, node.blend, node.mask_kind
    g.opacity, g.layer_opacity, g.brightness = p.value("opacity")[0], p.value("layer_opacity")[0], p.value("brightness")[0]
    for x, what in ((p.clip, fb.Part.Clip), (p.mask, fb.Part.Mask)):
        if x is not None and (m := copied(x, line, rest, grows, True)) is not None:
            m.group_part = what
            g.add(m)
    g.add(*kids)
    return g


_MOVES = ("fill_color", "opacity", "offset", "start", "end")  # what of a gradient something can change


def _all(node) -> list:
    return [node, *(n for c in node.children for n in _all(c))]


def base(node, prop: str) -> tuple:
    v = node.base(prop)
    return v if isinstance(v, tuple) else (v,)


def line_of(node) -> Line:
    if type(node) is N.Glyph or isinstance(node, N.Glyph):
        raise CantLay("it holds letters, whose outlines only the build has", "Fade from the one to the other, `P.FadeTransform(a, b)`; into another text or a shape it goes letter by letter without as_one=")
    if type(node) not in (N.Path, N.ExprPath, N.LinearPath):
        raise CantLay(f"it holds a {node.type_name}, whose outline is computed as the film runs", "Give it a drawing that stands, or fade from one to the other, `P.FadeTransform(a, b)`")
    return Line(np.asarray(node.verbs), np.array(outline(node), float).reshape(-1, 2), getattr(node, "widths", None))


def outline(node) -> list | np.ndarray:
    """The points of an outline that follows nothing."""
    from palladion.expr import reads_in
    from palladion.rig.reads import as_it_begins

    values = node.points
    if isinstance(node, N.Path):
        return values
    if any(reads_in([v for v in values if isinstance(v, Expr)])):
        raise CantLay(f"the outline of its {node.type_name} follows a value", "Give a copy that stands, or fade from one to the other, `P.FadeTransform(a, b)`")
    numbers = lambda its: [as_it_begins(v) if isinstance(v, Expr) else float(v) for v in its]  # noqa: E731
    return numbers(values) if isinstance(node, N.ExprPath) else points_of(node.terms, numbers)
