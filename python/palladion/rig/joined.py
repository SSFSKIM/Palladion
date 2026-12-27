"""What a shadow is drawn from. It shows nothing of an object but where that is, and a drawn figure is hundreds of shapes that abut
and lie over one another. So as the package is written each picture without colours is given an outline in the object's place: the
opaque shapes that move as one are joined into one (`Client.shape`), which bends as they do. What isn't opaque, or changes its outline
by itself, is drawn there as it is, and is left out where the shape it moves with covers it.

It is the same picture to the eye and not to the bit: two shapes with a border in common let a little through along it, and what they
are joined into doesn't."""

from __future__ import annotations

import hashlib
from typing import Callable, NamedTuple

import numpy as np

from palladion.client.vector import Path as Filled
from palladion.core import FormPaint, Group, ImagePaint, LinearGradient, LinearPath, Path, PaintUse, SoftPicture, Tracker
from palladion.core.linear import AT_REST, moving, outline_columns
from palladion.core.nodes import WholePicture, _Paint, _Path2D
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import linear_of
from palladion.mobject.typeset import MeasureProviderUnavailable, MeasureProviderUnset, measure_provider
from palladion.mobject.values import fold, is_expr
from palladion.paint.node import _inverse, _through

from .bend import bendables, cubics
from .reads import is_scene
from .sheet import _top, bring, changes

_STANDS = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)
_PLACES = "translation", "rotation", "angle", "skew", "scale"
_SHOWS = "opacity", "layer_opacity", "visible", "stroke_scale"
_NEAR = 2e-4  # of an outline's size: what lies no farther outside it is covered by it
_KEPT: dict = {}  # what shapes were joined into, by what they were: a scene is written anew for each frame that is looked at


class _Apart(Exception):
    """What something is drawn of has no such outline, a text, what a layout places, a mask: its picture is its own, or that of its paths one by one (`_Outline.kept`)."""


class _Lies(NamedTuple):
    """How a path lies on what holds it, or on the figure that bends it: `way`, that figure and the sheet by which it goes, and its outline there. `large`:
    how much larger it is there than in its own coordinates, at the most. `itself`: where it comes to if it moves on that sheet by itself
    (`Posed._by_itself`), None of what doesn't."""

    way: tuple
    verbs: object
    points: np.ndarray
    large: float
    itself: tuple | None = None


def settle(core) -> None:
    """Gives the pictures without colours of the scene that is being written an outline to be drawn from."""
    nodes, stack, pictures = [], [core.root], {}
    while stack:
        nodes.append(n := stack.pop())
        stack.extend(n.children)
        if isinstance(n, SoftPicture) and n.tinted and n.source.type_name not in ("Outline", "Screen"):  # what a form casts has one, and what stands before a lamp is named itself
            pictures.setdefault(id(n.source), []).append(n)
    if not pictures:
        return
    beside = [(n, o) for n in nodes for o, _ in n.order_by]
    for them in pictures.values():
        source = them[0].source
        try:
            outline = _Outline(source, beside).made()
        except _Apart:
            continue
        if outline is not None:
            _put(core.root, source, outline)
            for n in them:
                n.source = outline


def _put(root, source, outline: Group) -> None:
    """Puts an outline into what it is that of, and on the scene the values that it goes by and no shape does which is drawn there."""
    source.add(outline)
    stack = [outline]
    while stack:
        stack.extend((n := stack.pop()).children)
        if isinstance(n, LinearPath):
            bring(root, n, n)


def flat(source, paths: list, of: type | None = None) -> Group | None:
    """An outline as those of `paths` that `source` holds have it, put into that and in its coordinates: joined, or where they can't be, each by itself. None where
    there is none to be had."""
    ways = [[p] for p in paths]
    for way in ways:
        while way[-1] is not source:
            if way[-1].parent is None:
                return None
            way.append(way[-1].parent)
    shapes = (of or _Outline)(source, [], {id(p) for p in paths}, {id(n) for way in ways for n in way})
    try:
        outline = shapes.made()
    except _Apart:
        try:
            outline = shapes.kept() if shapes.joins else None
        except _Apart:
            return None
    if outline is not None:
        _put(_top(source), source, outline)
    return outline


def shown(source, paths: list) -> Group | None:
    """The same with their colours: a copy of each of `paths` that has at every instant what that has, without the light on it."""
    return flat(source, paths, _Shown)


class _Held:
    """What moves, comes or goes, or clips by itself, and a group in the outline that does as it does. `above`: what stands still on what
    holds it, `up`, from there down."""

    def __init__(self, node, up: _Held | None, above: tuple):
        self.node, self.up, self.above, self._group = node, up, above, None

    def group(self, top: Group) -> Group:
        if self._group is None:
            self._group = _like(self.node, _below(self.up, self.above, top), (*_PLACES, *_SHOWS))
            self._group.isolate = self.node.isolate and _number(self.node, "opacity") != (1.0,)  # what lies in it fades as one
            self._group.blend = self.node.blend
            clip = next((c for c in self.node.children if c.group_part == fb.Part.Clip), None)
            if clip is not None:
                self._group.add(_alone(clip))
        return self._group


def _below(up: _Held | None, above: tuple, top: Group) -> Group:
    group = top if up is None else up.group(top)
    for n in above:
        group = _like(n, group, _PLACES)
    return group


def _like(node, up: Group, names) -> Group:
    """A group in `up` that has these properties as `node` has them."""
    group = Group(type_name="Joined")
    group.site = node.site
    _as_now(node, group, names)
    up.add(group)
    return group


def _as_now(node, to, names) -> None:
    said = node.stated_properties()
    for name in names:
        v = node.base(name)
        if node.clips(name):
            setattr(to, name, tuple(node.read(name, k) for k in range(len(v))) if isinstance(v, tuple) else node.read(name))
        elif name in said:
            setattr(to, name, v)


def _alone(node, here: bool = False):
    """A copy of a path that has at every instant the numbers which that has, without what else it holds. `here`: and without its place."""
    if node.clips("geometry"):
        raise _Apart
    kept, node.children = node.children, [c for c in node.children if isinstance(c, (_Paint, Tracker))]
    try:
        out = node.copy()
    finally:
        node.children = kept
    for name in ("lit", "bent", "_palladion_owner"):
        out.__dict__.pop(name, None)
    names = {c.prop.name for c in node.clips()}
    if here:
        out.replace_stated_properties({k: v for k, v in out.stated_properties().items() if k not in (*_PLACES, *_SHOWS)})
        names -= {*_PLACES, *_SHOWS}
    _as_now(node, out, names)
    out.site, out.order_by, out.fill_paint, out.stroke_paint = node.site, (), _under(node.fill_paint), _under(node.stroke_paint)
    return out


def _under(use: PaintUse | None) -> PaintUse | None:
    """The paint under a light."""
    return use.node.base_paint if use is not None and isinstance(use.node, FormPaint) else use


def _number(node, name: str) -> tuple | None:
    """What a property is at every instant; None where that changes."""
    v = node.base(name)
    v = tuple(map(fold, v if isinstance(v, tuple) else (v,)))
    return None if node.clips(name) or any(map(is_expr, v)) else v


def _wide(node, held: float | None) -> float | None:
    """How wide a stroke is, at the most, in the coordinates of a node, to what is said of it: a stroke is as wide in the scene whatever size its path
    is drawn in. `held`: the same in what holds the node. None where that changes."""
    by, size, turn = (_number(node, name) for name in ("stroke_scale", "scale", "rotation"))
    if held is None or by is None or size is None or turn is None or any(turn[:2]) or node.clips("skew") or any(node.base("skew")):
        return None
    least = min(map(abs, size[:2]))
    return held * by[0] / least if least > 0 else None


def _opaque(node) -> bool:
    """Whether all that a path fills hides what is behind it, at every instant."""
    use = _under(node.fill_paint)
    if _number(node, "fill_opacity") != (1.0,) or node.edge is not None:
        return False
    if use is None:
        return True
    if isinstance(use.node, LinearGradient):
        return all(_number(s, "opacity") == (1.0,) for s in use.node.stop_list().children)
    return isinstance(use.node, ImagePaint) and use.node.pixels is not None and int(use.node.pixels[..., 3].min()) == 255


class _Outline:
    """The outline of what `source` holds, in its own coordinates, or of some paths `only`, by their ids, with what is `above` them."""

    joins = True  # whether shapes become one, which fades otherwise than they do

    def __init__(self, source, beside: list, only: set | None = None, above: set | None = None):
        self.source, self.beside, self.only, self.above = source, beside, only, above
        self.solid: dict = {}  # by what they move with: the opaque shapes, and what is only drawn as it is
        self.rest: dict = {}
        self.sheets: dict = {}
        self.hides: dict = {}

    def made(self) -> Group | None:
        """It, or None where it would be no less to draw."""
        source, cuts = self.source, [c for c in self.source.children if c.group_part in (fb.Part.Clip, fb.Part.Mask)]
        if cuts and (self.only is None or any(c.group_part == fb.Part.Mask for c in cuts)):  # they act on what it shows, and not on this
            raise _Apart
        wide, above = 1.0, [source]
        while (n := above[-1].parent) is not None and not is_scene(n):
            above.append(n)
        for n in reversed(above[1:]):
            wide = _wide(n, wide)
        self._walk(source, None, (), _STANDS, wide)
        if self.only is None and not any(len(them) > 1 for them in self.solid.values()) and not any(key in self.solid for key in self.rest):
            return None
        whole, less = self._top(), 0
        top = whole if not cuts else _like(source, whole, ())
        for c in cuts:
            top.add(_alone(c))
        for key in dict.fromkeys((*self.solid, *self.rest)):
            held = key[0]
            joined = _joined([Filled(verbs, points, odd) for verbs, points, odd in self.solid.get(key, ())])
            if joined is not None:
                less += len(self.solid[key]) - 1
                (top if held is None else held.group(top)).add(self._node(key, *joined))
            for node, up, above, hidden, filled in self.rest.get(key, ()):
                if hidden is not None and joined is not None and hidden(key, joined):
                    less += 1
                    continue
                copy = _alone(node, node is source)
                if filled:
                    copy.fill_opacity, copy.fill_paint = 0.0, None
                _below(up, above, top).add(copy)
        return whole if less or self.only is not None and any(c.group_part == fb.Part.Content for c in top.children) else None

    def _top(self) -> Group:
        top = Group(type_name="Outline")
        top.group_part, top.site = fb.Part.Source, self.source.site
        _as_now(self.source, top, ("stroke_scale",))
        return top

    def kept(self) -> Group | None:
        """The same with every path as it is, in copies of all that holds it: with the clips and masks there, and each fade."""
        top = self._top()
        return top if self._keep(self.source, _like(self.source, top, ()), self.only) else None

    def _keep(self, n, into: Group, only: set | None) -> int:
        """Puts copies of what `n` holds into a group, of its paths `only` some, and says how many it has."""
        into.isolate, into.mask_kind, many = n.isolate, n.mask_kind, 0
        if isinstance(n, _Path2D) and (only is None or id(n) in only):
            into.add(own := _alone(n, here=True))
            own.group_part, own.blend, many = fb.Part.Content, fb.BlendMode.Normal, 1
        for c in n.children:
            cut = c.group_part in (fb.Part.Clip, fb.Part.Mask)
            if not cut and (c.group_part != fb.Part.Content or isinstance(c, (_Paint, Tracker)) or only is not None and id(c) not in self.above or c.blend == fb.BlendMode.Atop):
                continue
            if c.group_part == fb.Part.Clip:
                into.add(_alone(c))
                continue
            if c.keeps_time() or c.world or not isinstance(c, _Path2D) and c.KIND != fb.NodeKind.Group:
                raise _Apart
            group = _like(c, into, (*_PLACES, *_SHOWS))
            group.group_part, group.blend = c.group_part, c.blend
            held = self._keep(c, group, None if cut else only)
            many += 0 if cut else held
        return many

    def _walk(self, n, up: _Held | None, above: tuple, m: tuple, wide: float | None) -> None:
        """`up`: what it moves with, `m`: the map to that one's coordinates, past what is `above` it and stands still; `wide`: how wide a stroke is
        in what holds it (`_wide`)."""
        at, wide = (place := (up, above, m)), _wide(n, wide)
        if n is not self.source:
            if n.group_part != fb.Part.Content or isinstance(n, (_Paint, Tracker)):
                return
            if n.keeps_time() or n.world or any((n is a) != (n is b) for a, b in self.beside if n is a or n is b):
                raise _Apart
            if _number(n, "visible") == (0.0,) or n.blend == fb.BlendMode.Atop:
                return
            still, shows = self._still(n), [_number(n, name) for name in _SHOWS]
            goes = _Held(n, up, above), (), _STANDS
            at = goes if still is None or None in shows else (up, above if still == _STANDS else (*above, n), _through(m, still))
            plain = n.blend == fb.BlendMode.Normal
            if self.joins and plain and not n.isolate and n.KIND == fb.NodeKind.Group and shows[0] != (1.0,):  # what it holds fades each by itself
                raise _Apart
            place = at if plain and all(v == (1.0,) for v in shows) and not any(c.group_part == fb.Part.Clip for c in n.children) else goes
        if isinstance(n, _Path2D):
            if self.only is None or id(n) in self.only:
                self._path(n, up, above, at, wide)
        elif n.KIND != fb.NodeKind.Group or any(c.group_part == fb.Part.Mask for c in n.children):
            raise _Apart
        for c in n.children:
            if self.above is None or id(c) in self.above:
                self._walk(c, *place, wide)

    def _still(self, n) -> tuple | None:
        """The map a node has at every instant; None where it changes."""
        if any(_number(n, name) is None for name in _PLACES) or any(n.base("skew")):
            return None
        L, t = linear_of(n), n.base("translation")
        if abs(L[2, 0]) + abs(L[2, 1]) > 1e-9:  # out of the page
            raise _Apart
        return tuple(map(float, (L[0, 0], L[1, 0], L[0, 1], L[1, 1], t[0], t[1])))

    def _path(self, n, up, above: tuple, at: tuple, scale: float | None) -> None:
        width, much, trim = _number(n, "stroke_width"), _number(n, "stroke_opacity"), (_number(n, "trim_start"), _number(n, "trim_end"))
        fills, strokes = _number(n, "fill_opacity") != (0.0,), width != (0.0,) and much != (0.0,)
        if not fills and not strokes:
            return
        held, _, m = at
        lies = self._lies(n, m) if trim == ((0.0,), (1.0,)) else None
        if lies is None:
            self.rest.setdefault((held, None, None, None), []).append((n, up, above, None, False))
            return
        solid = lies.itself is None and fills and _opaque(n) and (
            n is self.source or held is not None and held.node is n or all(_number(n, name) == (1.0,) for name in _SHOWS[:3]))
        if solid:
            self.solid.setdefault((held, *lies.way), []).append((lies.verbs, lies.points, n.fill_rule == fb.FillRule.EvenOdd))
        if not solid or strokes:
            wide = 0.0
            if strokes:  # how far it may reach past the outline
                wide = width and scale is not None and n.widths is None and width[0] * scale * lies.large / 2 * (n.miter_limit if n.join == fb.LineJoin.Miter else 1.5)
            known = type(wide) is float and n.edge is None
            self.rest.setdefault((held, *lies.way), []).append((n, up, above, self._hidden(lies, wide) if known else None, solid))

    def _hidden(self, lies: _Lies, wide: float) -> Callable:
        """Whether the outline of what a path moves with hides it, at every instant."""
        if lies.itself is None:
            return lambda key, joined: _covers(joined, (lies.verbs, lies.points), wide)

        def hidden(key, joined) -> bool:
            if (of := (key, id(lies.itself), wide)) not in self.hides:
                verbs, points = joined
                by, _ = self.sheets[lies.way]
                sheet = by._sheet(lies.way[1])
                weights = np.asarray((sheet.edge or sheet.way).weights(points), float)
                self.hides[of] = all(_holds((verbs, points + weights @ moves), ring, wide) for moves, ring in lies.itself)
            return self.hides[of]

        return hidden

    def _lies(self, n, m: tuple) -> _Lies | None:
        """What bends a path besides what it moves with, and its outline there as it was drawn; None where nobody knows how that goes."""
        bent = n.__dict__.get("bent")
        if bent is None:
            if type(n) is not Path or changes(n):
                return None
            turn = np.reshape(m[:4], (2, 2))
            return _Lies((None, None, None), n.verbs, np.asarray(n.points, float).reshape(-1, 2) @ turn + m[4:], float(np.linalg.norm(turn, 2)))
        by = bent.by()
        if by is None or n.clips("geometry") or (itself := by._by_itself(bent.how)) is not None and not len(itself):
            return None
        name, own = by._lies(bent.how)[1], (*bent.M.T.flat, *bent.t)
        to = _through(m, _inverse(tuple(map(float, own))))
        points = np.asarray(n.terms[0][0], float) @ bent.M.T + bent.t
        same = tuple(np.round(to, 9))
        self.sheets.setdefault((id(by), name, same), (by, to))
        return _Lies((id(by), name, same), n.verbs, points, float(np.linalg.norm(bent.M, 2)), itself)

    def _node(self, key: tuple, verbs, points) -> Path | LinearPath:
        """The path of an outline."""
        held, *way = key
        if way[0] is None:
            out = Path(verbs, points, type_name="Outline")
        else:
            by, to = self.sheets[tuple(way)]
            by._settle()
            sheet, turn = by._sheet(way[1]), np.reshape(to[:4], (2, 2))
            shape, = bendables([(verbs, points)], sheet.edge or sheet.way, moves=sheet.poses)
            values = sheet.values if np.array_equal(turn, np.eye(2)) else \
                [(turn[0, 0] * x + turn[1, 0] * y, turn[0, 1] * x + turn[1, 1] * y) for x, y in sheet.values]
            out = LinearPath(shape.verbs, [(outline_columns(shape.points @ turn + to[4:]), AT_REST), *moving(shape.weights, values)],
                             type_name="Outline")
        out.fill_color, out.fill_opacity, out.stroke_opacity, out.stroke_width = (0.0, 0.0, 0.0), 1.0, 0.0, 0.0
        out.site = self.source.site
        return out


class _Shown(_Outline):
    joins = False

    def _path(self, n, up, above: tuple, at: tuple, scale: float | None) -> None:
        self.rest.setdefault((at[0], None, None, None), []).append((n, up, above, None, False))


def _joined(paths: list[Filled]) -> tuple | None:
    """The outline of all that these fill, None of nothing."""
    if not paths:
        return None
    if len(paths) == 1 and not paths[0].even_odd:
        return paths[0].verbs, paths[0].points
    try:
        join = measure_provider().shape
    except (MeasureProviderUnset, MeasureProviderUnavailable, AttributeError) as e:  # nobody joins shapes here
        raise _Apart from e
    h = hashlib.blake2b(digest_size=16)
    for p in paths:
        h.update(np.int64((len(p.verbs), len(p.points), p.even_odd)).tobytes() + np.asarray(p.verbs, np.uint8).tobytes() + np.asarray(p.points, float).tobytes())
    if (key := h.digest()) not in _KEPT:
        try:
            made = join("union", paths).outline
        except DiagnosticError as e:
            raise _Apart from e
        if len(_KEPT) > 4096:
            _KEPT.clear()
        _KEPT[key] = np.asarray(made.verbs), np.asarray(made.points, float).reshape(-1, 2)
    verbs, points = _KEPT[key]
    return (verbs, points) if len(verbs) else None


def _walked(verbs, points, steps: int = 6) -> list[np.ndarray]:
    """Points along the outlines of a path, each closed."""
    t = np.linspace(0, 1, steps, endpoint=False)[:, None]
    basis = np.hstack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t ** 2 * (1 - t), t ** 3])
    return [np.vstack([np.einsum("tk,nkd->ntd", basis, c).reshape(-1, 2), c[-1:, 3]]) for c, _ in cubics(verbs, points)]


def _holds(joined: tuple, ring: np.ndarray, wide: float) -> bool:
    """Whether an outline covers all that lies in a ring of places, and `wide` around it."""
    t, to = np.linspace(0, 1, 4, endpoint=False)[:, None, None], np.roll(ring, -1, 0)
    return _within(_walked(*joined, 3), [np.concatenate([(ring + (to - ring) * t).transpose(1, 0, 2).reshape(-1, 2), ring[:1]])], wide)


def _covers(joined: tuple, lines: tuple, wide: float) -> bool:
    """Whether an outline covers another path, and `wide` around it."""
    return _within(_walked(*joined), _walked(*lines), wide)


def _within(around: list, inner: list, wide: float) -> bool:
    """The same of points along both, closed."""
    if not inner:
        return True
    p = np.vstack(inner)
    near = _NEAR * float(np.ptp(np.vstack(around), axis=0).max())
    a, b = np.vstack([q[:-1] for q in around]), np.vstack([q[1:] for q in around])
    for part in np.array_split(p, max(1, len(p) // 256)):
        inside, far = _inside(part, a, b)
        if not np.all(np.where(inside, far >= wide - near, wide <= 0 and far <= near)):
            return False
    c, d = np.vstack([q[:-1] for q in inner]), np.vstack([q[1:] for q in inner])  # no hole of it lies within the path
    within, far = _inside(np.array([q[0] for q in around]), c, d)
    return not np.any(within & (far > near))


def _inside(p: np.ndarray, a: np.ndarray, b: np.ndarray) -> tuple:
    """Whether points lie within the lines from `a` to `b`, and how far from them."""
    v, w = b - a, p[:, None] - a
    side = v[:, 0] * w[..., 1] - v[:, 1] * w[..., 0]
    up, down = (a[:, 1] <= p[:, None, 1]) & (b[:, 1] > p[:, None, 1]), (a[:, 1] > p[:, None, 1]) & (b[:, 1] <= p[:, None, 1])
    turns = (up & (side > 0)).sum(1) - (down & (side < 0)).sum(1)
    s = np.clip((w * v).sum(-1) / np.maximum((v * v).sum(-1), 1e-300), 0, 1)
    return turns != 0, np.sqrt(((w - s[..., None] * v) ** 2).sum(-1).min(1))


__all__ = ["settle"]
