"""`VMobject`: a path that holds Manim's cubic control points (C3 AD2, AD4; the `path` family).

Ported from `manim/mobject/types/vectorized_mobject.py` of Manim CE 0.20.1 (MIT: the
licences of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file): the point-building methods, their curve
segmentation (four points per cubic curve, subpaths split where a curve does not start
where the last ended), the reads of curves, anchors and subpaths, and how Cairo draws
the points (`Camera.set_cairo_context_path`), operation for operation.

The base state (Z4, settled before M2) is Manim's control points as an n×3 array plus
the node's transform. What is a number goes into the points, so every such edit is
Manim's arithmetic on Manim's arrays; what follows a value goes on the node:

- A shift by a value moves the translation; an edit by numbers then transforms the points
  and maps the translation.
- A turn or a size by a value is the node's (`_transform`), about the middle of the points,
  which move to their own origin for it. From then on the points stay as they are, in the
  node's coordinates (`_outline`), and every edit composes onto the node (`Frame.edit`).

**The outline follows values** where a point given to it does (AD6): the node, a core `Path`,
becomes a core `ExprPath` in place (`_follow_values`), so what refers to it, its order, its
paint and its key stay. The points are then an object array of numbers and `Expr`s, edits
map them by object arithmetic (a scale, stretch or matrix may itself be an expression),
reads reduce to expressions, and a read that needs a number raises root I1's guard. A shape
made of values is such a path from the start (`expression_points`). The points take live
reads only: a captured read is a clip's.

The node's verbs and 2D points are written from the control points on every edit: a
move to each subpath's start and a cubic per curve, as Cairo is told. No close is
written: the engine's stroke joins a subpath whose ends coincide by Manim's test on its
points in scene units (C3 AD4; C1's K5.c). The structure is a resource fixed at build,
so it is decided without evaluating an expression, and without moving a point, by each reader
with its own rule from the points as they are: two components are the same where they
are two numbers equal by that rule (Manim's), one expression object (equal expressions
are one object), or two values the path knows as one (`_alias`). An affine map sends
equal points to equal points, so where it maps a pair of points that are the same (in
3D, or in the plane by a map that keeps z out of it) to components no rule can decide
(two expression objects, or an expression and a number), it records each such pair of
values as one: a circle built from numbers and scaled by an expression still closes,
though its seam now differs by 1e-16 times an expression. An alias names values, not
indices, so it follows the anchors that keep those values (a reversal, a repeat, a
subcurve, an inserted curve, an appended path) and is dropped when the points are set
anew, so a path's structure never depends on what it held before; numbers are always
decided afresh. The smoother keeps Manim's own closure predicate, with aliases learned
under that predicate (`_alias_closed`). Reading `points` gives the array (an object
`Vector` on an expression path); assigning it is a Manim idiom (`MANIM_IDIOM`, compat/).
On screen the depth is not drawn, as Manim's camera drops it; on an in-world plane,
which draws its content flat, a path with depth is refused at the hand-over
(`embed.refuse_off_plane`).

**How a class declares itself (Z4).** A shape class subclasses `VMobject`, passes its
style defaults to `super().__init__` as Manim's classes do, and builds its points
either in `generate_points()` (called by the constructor, as Manim's `Mobject`
calls it) or after `super().__init__` with the path methods. A class that makes
handles of its own (a label, a tip) keys each `child_key(role)`, which is `None` for
an unkeyed parent and `"<key>.<role>"` otherwise, so a keyed object's parts keep
their identity across edits of the scene.
"""

from __future__ import annotations

from math import isfinite

import numpy as np

from palladion import expr as X
from palladion.compat import idioms
from palladion.core import PLACING, ExprPath, Path
from palladion.expr import Expr, lift
from palladion.ir import schema_fb as fb
from palladion.paint.gradients import Paint
from palladion.paint.node import _MADE, go, goes_along, lay_anew
from palladion.theme import constants as C
from palladion.theme.colors import BLACK
from palladion.theme.default import current_theme

from . import guards, turn_to
from . import manim_math as mm
from .frame import (Frame, Placed, Turned, add, add_column, affine_vector, hand, inverse, is_live, less, linear_of, map_rows,
                    matrix_quaternion, moved_place, mul, numbers, stand_plain, tilts, unrounded)
from .handle import Mobject, _guard_edit
from .membership import alone, is_item_group, member_read, owner_of, scene_affine, to_scene
from .placement import _stack
from . import stepping as _stepping
from .stepping import CALL
from .style import _paint_color
from .vector import VectorFamily
from .values import _NUMBERS, Static, Vector, all_numbers, as_point, fold, is_expr, objects, pack, point, split_constant, static

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


V = fb.PathVerb
_NONE3 = (None, None, None)
_ARRAYS = (np.ndarray, Static)
_THIRDS = np.linspace(0, 1, 4).tolist()  # where a straight curve has its points


def _identity(node) -> bool:
    """Whether the node's linear part is the identity: its base, the frame's in a baked call."""
    return node.is_unturned()


def _equal_2d(p0: np.ndarray, p1: np.ndarray, atol: float) -> np.ndarray:
    """Manim's `consider_points_equals_2d`, over rows."""
    rtol = 1.0e-5
    return ((np.abs(p0[:, 0] - p1[:, 0]) <= atol + rtol * np.abs(p1[:, 0]))
            & (np.abs(p0[:, 1] - p1[:, 1]) <= atol + rtol * np.abs(p1[:, 1])))


def _same(p0, p1, dims: int, atol: float, rtol: float = 1.0e-5, alias: frozenset = frozenset()) -> bool:
    """Whether two points are one for the path's structure, decided without evaluating:
    each of the first `dims` components is two numbers equal as Manim considers them
    (`|a - b| <= atol + rtol |b|`), one expression object, or a pair in `alias`."""
    for d in range(dims):
        a, b = fold(p0[d]), fold(p1[d])
        if isinstance(a, Expr) or isinstance(b, Expr):
            if a is not b and frozenset((a, b)) not in alias:
                return False
        elif abs(a - b) > atol + rtol * abs(b):
            return False
    return True


def _handles_scaled(points, factor):
    """`points` with each cubic's handles at `factor` of their distance from their anchors."""
    if len(points) < 4:
        return points
    a1, h1, h2, a2 = [points[i::4] for i in range(4)]
    return _interleave(a1, a1 + factor * (h1 - a1), a2 + factor * (h2 - a2), a2)


def _flat(P: np.ndarray) -> tuple | None:
    """Points that lie in one plane, as that plane's own: `(points at depth 0, the plane's turn, its origin)` with
    `P = turn @ point + origin`; None where they lie in none."""
    origin = P.mean(0)
    _, spread, axes = np.linalg.svd(P - origin, full_matrices=False)
    if len(P) > 3 and spread[2] > 1e-9 * max(1.0, spread[0]):
        return None
    normal = axes[2] if len(axes) > 2 and spread[1] > 1e-9 * max(1.0, spread[0]) else np.eye(3)[2] - axes[0] * axes[0][2]
    if not np.abs(normal).max() > 1e-9:  # a line lies in many planes: in the one nearest the picture's, or straight in depth
        normal = np.eye(3)[0]
    x, y, z = np.where(np.abs(normal) <= 1e-15, 0.0, normal) / np.linalg.norm(normal) * (-1.0 if normal[2] < 0 else 1.0)
    # The shortest turn there from the picture's plane, so that what is laid on the path, a gradient, lies as it did.
    turn = np.array([[1.0 - x * x / (1.0 + z), -x * y / (1.0 + z), x], [-x * y / (1.0 + z), 1.0 - y * y / (1.0 + z), y], [-x, -y, z]])
    points = (P - origin) @ turn
    points[:, 2] = 0.0
    return points, turn, origin


_SPACE = np.ones((3, 3))  # any map that takes depth into the picture


def _anchors(P: np.ndarray) -> np.ndarray:
    """The two anchors of each cubic of the control points `P`; a lone point is its own."""
    if len(P) <= 1:
        return P
    return np.stack([P[:len(P) // 4 * 4:4], P[3::4]], axis=1).reshape(-1, 3)  # not a path just started after them


def _interleave(anchors1, handles1, handles2, anchors2) -> np.ndarray:
    """Manim's `set_anchors_and_handles` array: four points per curve."""
    assert len(anchors1) == len(handles1) == len(handles2) == len(anchors2)
    arrays = [np.asarray(a) for a in (anchors1, handles1, handles2, anchors2)]
    points = np.empty((4 * len(anchors1), 3), dtype=object if any(_objects(a) for a in arrays) else float)
    for index, array in enumerate(arrays):
        points[index::4] = array
    return points


def _level(P, L, T, about) -> tuple:
    """An edit of points that follow values, without the depths that are only rounding (a flip by numbers leaves some):
    each would be a depth that follows a value."""
    small = lambda v: not is_expr(v) and abs(v) <= 1e-12  # noqa: E731
    L, about = L.copy(), list(about)
    for i, j in ((0, 2), (1, 2), (2, 0), (2, 1)):
        if small(L[i, j]):
            L[i, j] = 0.0
    if small(T[2]) and small(about[2]):
        T, about[2] = [*T[:2], 0.0], 0.0
    if is_live(L[2, 2]):
        P = P.copy()
        P[[small(z) for z in P[:, 2]], 2] = 0.0
    return P, L, T, about


def straight(starts, ends, dtype=float) -> np.ndarray:
    """The curves that run straight from each of `starts` to its one of `ends`: four points each."""
    if dtype == object and len(starts):  # all at once: an operation on a few values costs more than its values do
        at = np.array(_THIRDS)[None, :, None]
        rows = mm.interpolate(np.asarray(starts)[:, None].view(Vector), np.asarray(ends)[:, None].view(Vector), at)
        return np.asarray(rows).reshape(-1, 3)
    points = np.empty((4 * len(starts), 3), dtype=dtype)
    for i, t in enumerate(_THIRDS):
        points[i::4] = mm.interpolate(starts, ends, t)
    return points


def closed_corners(groups) -> np.ndarray | None:
    """The points of straight subpaths, each through a group's corners and back to its first, as `start_new_path` and
    `add_points_as_corners` make them one by one; None unless every corner is three numbers or values."""
    try:
        arrays = [np.asarray(g) for g in groups]
    except ValueError:  # rows of unequal lengths
        return None
    if not arrays or any(a.ndim != 2 or a.shape[0] == 0 or a.shape[1] != 3 or a.dtype.kind not in "iufO" for a in arrays):
        return None
    values = any(a.dtype == object for a in arrays)
    if values:
        flat, _, plain = X.folded([v for a in arrays for v in a.astype(object).reshape(-1).tolist()], fold)
        if not plain:
            return None
        starts = objects(flat).reshape(-1, 3)
    else:
        starts = np.concatenate([a.astype(float) for a in arrays])
    first = np.cumsum([0] + [len(a) for a in arrays])
    after = np.arange(1, len(starts) + 1)
    after[first[1:] - 1] = first[:-1]
    return straight(starts, starts[after], object if values else float)


def _turns(L) -> bool:
    """Whether an edit by numbers in the picture's plane, an author's, does more than size what is upright."""
    return not (_MADE[0] or is_live(*L.reshape(-1)) or tilts(L) or L[0, 0] > 0 and L[1, 1] > 0 and L[0, 1] == L[1, 0] == 0)


def _mixes_z(L) -> bool:
    """Whether a linear map's x or y takes anything from z."""
    return any(isinstance(fold(L[i, 2]), Expr) or fold(L[i, 2]) != 0 for i in (0, 1))


def _rows(points) -> np.ndarray:
    """What an author gives as points, `(x, y)` or `(x, y, z)` each, as an array of rows."""
    if len(points) and all(isinstance(p, (list, tuple, np.ndarray)) and np.ndim(p) == 1 for p in points):
        points = [as_point(p) for p in points]
    return np.asarray(points) if len(points) else np.zeros((0, 3))


def _objects(p) -> bool:
    return isinstance(p, np.ndarray) and p.dtype == object


def _brief(e) -> str:
    return e._shown() if isinstance(e, Expr) else repr(e)


_CURVES: dict[int, tuple] = {}  # by the number of curves of one unbroken subpath: its verbs, and where its rows' x and y are


def _one_subpath(k: int) -> tuple[np.ndarray, np.ndarray]:
    got = _CURVES.get(k)
    if got is None:
        verbs = np.full(k + 1, V.CubicTo, dtype=np.uint8)
        verbs[0] = V.MoveTo
        rows = np.insert(np.delete(np.arange(4 * k), np.s_[::4]), 0, 0)
        got = _CURVES[k] = verbs, np.stack([3 * rows, 3 * rows + 1], axis=1).reshape(-1)
    return got


_ALL = np.logical_and.reduce  # an array's own `all`, less a call of Python's around it


def _unbroken(P: np.ndarray) -> bool:
    """Whether each curve of the numbers `P` starts on the last one's end, to the bit, in the plane."""
    if P.dtype == object or len(P) < 4:
        return False
    ends = P[3:-1:4, :2]
    return bool(_ALL(ends == P[4::4, :2], axis=None)) and bool(_ALL(np.isfinite(ends), axis=None))


def _subpaths(P: np.ndarray, breaks, tolerance: float, alias: frozenset = frozenset()) -> list:
    """`VMobject._structure`."""
    if not breaks and _unbroken(P):
        return [(0, 4 * (len(P) // 4))]
    idx = np.arange(4, len(P), 4)
    if P.dtype != object:
        cut = idx[~_equal_2d(P[idx - 1], P[idx], tolerance)] if idx.size else idx
    else:
        ends, starts = P[3:-1:4, :2].tolist(), P[4::4, :2].tolist()
        cut = [i for i, a, b in zip(idx, ends, starts, strict=True)
               if not (a[0] is b[0] and a[1] is b[1] or _same(a, b, 2, tolerance, alias=alias))]
    if breaks:
        cut = sorted(set(cut).union(breaks))
    bounds = [0, *[int(i) for i in cut], len(P)]
    return [(i1, i1 + 4 * ((i2 - i1) // 4)) for i1, i2 in zip(bounds[:-1], bounds[1:], strict=True) if i2 - i1 >= 4]


def _lowered(P: np.ndarray, structure) -> tuple[np.ndarray, np.ndarray]:
    """`VMobject._lower` of the points `P`, whose subpaths `structure()` gives."""
    if len(P) == 0:
        return np.zeros(0, dtype=np.uint8), np.zeros(0, dtype=P.dtype)
    if len(P) == 1:
        return np.array([V.MoveTo, V.CubicTo], dtype=np.uint8), P[[0] * 4, :2].reshape(-1)
    spans = structure()
    if len(spans) == 1:
        (start, end), = spans
        verbs, at = _one_subpath((end - start) // 4)
        return verbs.copy(), P[start:end].take(at)
    spans = np.array(spans, dtype=int).reshape(-1, 2)
    curves = (spans[:, 1] - spans[:, 0]) // 4
    moves = np.cumsum(curves + 1) - curves - 1  # the place of each subpath's MoveTo among the verbs
    verbs = np.full(curves.sum() + len(spans), V.CubicTo, dtype=np.uint8)
    verbs[moves] = V.MoveTo
    # A subpath's points, but for the first of each of its curves after the first, which the last one ends in.
    first = np.repeat(spans[:, 0] - 4 * (np.cumsum(curves) - curves), curves) + 4 * np.arange(curves.sum())
    rows = np.repeat(first, 3) + np.tile([1, 2, 3], len(first))
    rows = np.insert(rows, 3 * (np.cumsum(curves) - curves), spans[:, 0])
    return verbs, P[rows, :2].reshape(-1)


# What a read of a plain path (`VMobject._plain_points`) does not ask, by the class's own names: one that answers
# any of them its own way is read the long way.
_READ_BY = ("_view_boxes", "_reduced", "_reduce_across_dimension", "_boundary_groups", "_carriers", "_geometry_family",
            "_geo_kids", "_geo_skip", "_geometry_children", "_carries", "_reads_own", "_base_box", "_gives_boxes",
            "_placed_groups", "_placed_local_groups", "_scene_groups", "_point_groups", "_outline", "_seen", "_view",
            "_points", "_T", "_BOUNDARY_ANCHORS", "_equation")
# The same for the edits that make a shape (`VMobject._takes_points`).
_EDITED_BY = ("apply_points_function_about_point", "set_anchors_and_handles", "_carriers", "_geometry_family", "_geo_kids",
              "_geo_skip", "_geometry_children", "_carries", "_shift_own", "_affine_own", "_shift_in", "_affine_in",
              "_set_points", "_admit", "_fold", "_clear_transform", "_in_layout", "_move_translation", "_view", "_points",
              "_T", "_equation")
# What a read of a plain path's ends asks besides.
_ENDS_BY = ("_refuse_point_reads", "throw_error_if_no_points", "has_no_points", "has_points", "get_num_points")
_SIZED_BY = ("stretch_to_fit_width", "stretch_to_fit_height", "rescale_to_fit", "stretch", "length_over_dim",
             "get_critical_point")  # what a shape made to a width and a height is made of
_PUT_BY = ("scale", "rotate", "shift", "rotate_sheen_direction")  # what `put_start_and_end_on` is made of
_OWN_WAY: dict[tuple, bool] = {}  # (class, names) -> whether it answers one of them its own way


def _own_way(cls, names: tuple) -> bool:
    known = _OWN_WAY.get((cls, names))
    if known is None:
        known = _OWN_WAY[cls, names] = any(getattr(cls, n, None) is not getattr(VMobject, n) for n in names)
    return known


class VMobject(VectorFamily, Mobject):
    _BOUNDARY_ANCHORS = True
    _VECTOR = True
    _PATH = True
    n_points_per_cubic_curve = 4
    tolerance_for_point_equality = 1e-6
    _breaks: tuple[int, ...] = ()  # point offsets of explicit pen lifts, even at coincident anchors
    expression_points = False  # a class whose points are expressions sets it (AD6)
    _bent = None  # what bends it, a part of a rig (`rig.figure.Bent`): its outline is then a `LinearPath`, and its edits its node's

    def __init__(self, fill_color=None, fill_opacity=None, stroke_color=None, stroke_opacity=None,
                 stroke_width=None, *, color=None, cap_style=None, joint_type=None, z_index=0, blend: str = "normal",
                 brightness=1, shadow=None, glow=None, key: str | None = None, expression_points: bool | None = None):
        """Paint not given is the current theme's (Manim's defaults in the default theme:
        white, no fill, strokes of width 4 at full opacity, mitred at a limit of 10 with
        butt caps, as Cairo leaves them; `cap_style="round"` and `joint_type="round"` round
        the ends and the corners, `set_cap_style`); a shape given a `fill_color` is filled.
        As in Manim (`init_colors` after
        `generate_points`), the path's paint as it stands after `generate_points` (which
        may have changed it) reaches the members it made. `expression_points=True`
        (default: the class's attribute) is how a shape made of values says, before its
        points, that they follow them; any path given such points becomes one."""
        theme = current_theme()
        exprs = type(self).expression_points if expression_points is None else bool(expression_points)
        Mobject.__init__(self, (ExprPath if exprs else Path)([], [], join=theme.line_join, cap=theme.line_cap,
                                                             miter_limit=theme.miter_limit, key=key,
                                                             type_name=type(self).__name__))
        self.expression_points = exprs
        self._pts = np.zeros((0, 3), dtype=object if exprs else float)
        self._alias: frozenset = frozenset()  # pairs of values known as one (module docstring)
        self._alias_closed: frozenset = frozenset()  # the same, under the smoother's closure predicate
        fill_opacity = theme.filled(fill_color) if fill_opacity is None else fill_opacity
        stroke_opacity = theme.stroke_opacity if stroke_opacity is None else stroke_opacity
        stroke_width = theme.stroke_width if stroke_width is None else stroke_width
        self._first_paint(theme.color if color is None else color, fill_color, fill_opacity, stroke_color, stroke_width,
                          stroke_opacity)
        if z_index:
            self.z_index = z_index
        self._first_effects(shadow, glow, blend, brightness)
        self._unlowered = True  # its node is given the points once, when they are made
        try:
            self.generate_points()
        finally:
            del self._unlowered
        if len(self._pts):
            self._lower_to_node()
        if self._submobjects:
            self._paint_members()
        self._init_stroke_form(cap_style, joint_type)

    _PAINT = ("fill_color", "fill_opacity", "stroke_color", "stroke_width", "stroke_opacity")

    def _paint_members(self) -> None:
        """Manim's `init_colors`: the path's paint as it stands reaches the members it made,
        each by its own paint rules (the setters: a surface's fill on its material, a
        collection's own style). A colour `generate_points` gave as an expression
        (`self.node.fill_color = (r, 0, 0)`), which a colour of the SDK cannot hold, is
        written as the node stores it on each member node that stores that paint, never
        evaluated; a member that holds its colour otherwise (a surface's linear material)
        refuses it before anything changes."""
        from .handle import guard_family

        stored = {k: self.node.base(k) for k in self._PAINT}
        raw = {k for k in ("fill_color", "stroke_color") if any(is_expr(fold(c)) for c in stored[k])}
        paint = {k: None if k in raw else self._get_paint(k) for k in self._PAINT}
        if raw:
            for s in self._submobjects:
                guard_family(s)
                for m in s.get_family():
                    if m._material():
                        raise NotImplementedError(
                            f"{type(self).__name__}: its {' and '.join(sorted(raw))} is an expression, and its member "
                            f"{type(m).__name__}'s colour is its material's, held linear, which an expression "
                            "colour of the path cannot become: colour that member with a colour of its own")
        for s in self._submobjects:
            s.set_fill(paint["fill_color"], paint["fill_opacity"])
            s.set_stroke(paint["stroke_color"], paint["stroke_width"], paint["stroke_opacity"])
            for m in s.get_family() if raw else ():
                if m._paints():
                    for k in raw:
                        setattr(m.node, k, stored[k])

    def generate_points(self) -> None:
        """Builds the points of a shape class (Manim's hook); a plain path has none."""

    def child_key(self, role: str) -> str | None:
        return None if self.key is None else f"{self.key}.{role}"

    @property
    def _expression_path(self) -> bool:
        """Whether the node is an `ExprPath` (a view of the handle shares its node)."""
        return isinstance(self.node, ExprPath)

    def get_group_class(self):
        from .collection import VGroup

        return VGroup

    @property
    def n_points_per_curve(self) -> int:
        return self.n_points_per_cubic_curve

    def get_unit_normal(self):
        """OpenGL VMobject's: the unit normal of the polygon of the curves' end anchors,
        by the right-hand rule; OUT for fewer than three points, and for a polygon with
        no area the normal of its first two edges (Manim's fallbacks)."""
        p = self.points
        if len(p) < 3:
            return mm.OUT.copy()
        n = self.n_points_per_curve
        p0, p1 = p[0::n], p[n - 1::n]
        area = 0.5 * pack([sum((p0[:, 1] + p1[:, 1]) * (p1[:, 2] - p0[:, 2])),
                           sum((p0[:, 2] + p1[:, 2]) * (p1[:, 0] - p0[:, 0])),
                           sum((p0[:, 0] + p1[:, 0]) * (p1[:, 1] - p0[:, 1]))])
        length = sum(c * c for c in area) ** 0.5
        if length > 0:
            return area / length
        return mm.get_unit_normal(p[1] - p[0], p[2] - p[1])

    # -- the base state ----------------------------------------------------------------
    # The node's properties are the state at every moment: an author may set its
    # translation, turn or scale directly. A read maps the control points through them
    # and changes nothing. A base edit first folds the constant translation and linear
    # part the node holds into the points (the drawn shape unchanged), so the node keeps
    # only an expression translation and the edit is Manim's arithmetic on the points
    # Manim would hold; whether a read happened before it makes no difference. A turn or a
    # size that follows a value stays on the node, with all it holds (`_live`).
    @property
    def _live(self) -> bool:
        """Whether the node's turn or its size follows a value: then its points are its own (`_outline`), and every
        edit of where and how it stands is the node's."""
        if _IN_CALL and CALL.get() is not None:
            return False
        # Rows.along, like a rig, needs the local points to stay put when the path moves.
        return self._bent is not None or "row_outline" in vars(self.node) or not self.node.is_unturned() and (not numbers(self.node) or self._turned_whole())

    def _turned_whole(self) -> bool:
        """Whether its node keeps a turn by numbers too: its points follow values, and it is painted with what goes with its
        shape, whose place in a box that changes would be no number."""
        return self._expression_path and goes_along(self.node)

    def _set_paint(self, name: str, value) -> None:
        if name.endswith("color") and self._turned_whole() and isinstance(_paint_color(value, self), Paint):
            self._take_in(np.asarray(self._view()[0]))  # laid upright in the box it has now
        super()._set_paint(name, value)

    def _seen(self, a: np.ndarray) -> tuple:
        """Rows of the path's outline (`_outline`) where its node puts them, as a point group."""
        return Frame(self.node).map_groups([(a, _NONE3)])[0] if self._live else (a, self._T)

    @property
    def _outline(self) -> np.ndarray:
        """The points the path's own edits build on, and the coordinates `_local` gives a point of the scene in: its own
        where its node turns or sizes it by a value, else the points as they read. Of a part of a rig that bends, those of
        the pose at this line."""
        if self._bent is not None:
            return self._bent.posed(self)
        if not self._live:
            return self._points
        return self._pts.view(Vector) if self._pts.dtype == object else self._pts

    def _view(self) -> tuple[np.ndarray, tuple]:
        """The points with the node's constant transform applied (the path's own array
        when that is the identity), and the translation's expression parts. In a baked call,
        the points as the call has them in the scene's frame (`Call.points`), or a refusal."""
        if _IN_CALL and (call := CALL.get()) is not None:
            return call.points(self)
        node = self.node
        if node.is_unplaced():
            return self._pts, _NONE3
        # Only a script shadow retains a mapped view. Its node must keep the
        # original local path for live point reads; repeated ordinary reads at
        # the same cut needn't multiply that path by the same matrix again.
        if "_cut_view" in self.__dict__:
            held = self._cut_view
            key = (self._pts, *map(node.stored, PLACING))
            if held is not None and all(x is y for x, y in zip(held[0], key)):
                return held[1]
        if self._live:
            result = self._seen(self._pts)
        else:
            T, c = zip(*map(split_constant, node.base("translation")))
            A = self._pts
            if not _identity(node):
                A = map_rows(A, linear_of(node))
            if any(c):
                A = map_rows(A, None, c)
            result = A, T
        if "_cut_view" in self.__dict__:
            self._cut_view = key, result
        return result

    def _clear_transform(self) -> None:
        """Leaves the node only its translation's expression parts."""
        node = self.node
        if node.is_unplaced():
            return
        if not _identity(node):
            self._paints_go(linear_of(node), edit=False)
            stand_plain(node)
        T, constant_part = [], False
        for v in node.base("translation"):
            e, c = split_constant(v)
            T.append(e)
            constant_part = constant_part or c != 0
        if constant_part:
            node.translation = tuple(0.0 if e is None else e for e in T)

    def _fold(self) -> None:
        """Before an edit: the node's constant transform goes into the points (not for a
        layout container's item, whose node keeps its offset and turn: `_points` writes
        through them; nor where a turn or a size follows a value, which is the node's)."""
        _guard_edit(self)  # every edit folds first: refused before anything changes
        if not self._in_layout() and not self._live:
            self._take_in(self._view()[0])

    def _take_in(self, A: np.ndarray) -> None:
        if A is not self._pts:
            self._learn(A, mixes_z=True)
            by = linear_of(self.node)
            self._clear_transform()
            self._pts, self._paint_by = A, by
            self._lower_to_node()

    def _paints_go(self, L, edit: bool = True) -> None:
        """Before its points go through `L`: see `paint.node.go`."""
        node = self.node
        if edit and "_paint_stays" in self.__dict__:  # so a constructor makes it
            return
        if (node.fill_paint is not None or node.stroke_paint is not None) and not is_live(*L.reshape(-1)):
            go(node, self._pts, L, edit)

    def _follow_values(self) -> None:
        """Makes the outline one whose points may follow values, in place: the node is the one it was, with its order, its
        paint and its key, and all that refers to it does."""
        _guard_edit(self)
        if not self._expression_path:
            if self._bent is not None:
                raise TypeError(f"{self!r} bends with the figure it is a part of, and its outline is drawn from that: change it before "
                                "it is put on the figure")
            if type(self.node) is not Path:
                raise TypeError(f"{type(self).__name__}: its outline is the build's own ({type(self.node).__name__}), which no "
                                "points of values can be: give them to a VMobject")
            self.node.__class__ = ExprPath
            self.node.points = tuple(lift(float(c)) for c in self.node.points)
            P = self._pts.copy()
            P[np.abs(P[:, 2]) <= 1e-12, 2] = 0.0  # what a flip by numbers rounds to: a term of every expression, later
            self._pts = P.astype(object)
            self.expression_points = True

    def _bend(self) -> None:
        """Before an edit that no turn and size of the node say (a matrix of values): all of the transform but a
        translation that follows a value goes into the points."""
        live = self._live
        self._follow_values()
        self._take_in(np.asarray(self._view()[0])) if live else self._fold()

    @property
    def _points(self) -> np.ndarray:
        """The points with the node's constant transform applied: on an expression path a
        `Vector`, whose arithmetic adds no node for a 0 or a 1 (Manim's interpolations
        keep their ends' expression objects, which decide the structure)."""
        A = self._view()[0]
        return np.asarray(A).view(Vector) if A.dtype == object else A

    @_points.setter
    def _points(self, value) -> None:
        """Points as they read (the node's constant transform applied) become the path's
        own. A layout container's item keeps its node's transform (its offset from the
        slot): the points are written back through it."""
        _guard_edit(self)
        value = self._admit(value)
        if value.dtype == object:
            self._follow_values()
        if self._in_layout():
            node = self.node
            c = np.array([split_constant(v)[1] for v in node.base("translation")])
            p = map_rows(value, None, -c)
            self._pts = p if _identity(node) else map_rows(p, inverse(linear_of(node)))
            return
        self._clear_transform()
        self._pts = value

    def _admit(self, points) -> np.ndarray:
        """`points` as the path holds them, n×3: float64, or an object array of numbers and `Expr`s on a path whose
        points follow values, which it becomes where one of these does (`_follow_values`). A captured read is refused
        before anything changes."""
        exprs = self._expression_path
        if isinstance(points, np.ndarray) and points.dtype != object:
            a = np.asarray(points).astype(float).reshape(-1, 3) if points.size else np.zeros((0, 3))
            return a.astype(object) if exprs else a
        a = np.array(points, dtype=object)
        if a.size == 0:
            return np.zeros((0, 3), dtype=object if exprs else float)
        flat, varies, _ = X.folded(a.reshape(-1).tolist(), fold)
        if not varies:
            a = np.array(flat, dtype=float).reshape(-1, 3)
            return a.astype(object) if exprs else a
        found = [v for v in flat if isinstance(v, Expr)]
        self._refuse_captured(found)
        return objects(flat).reshape(-1, 3)

    def _refuse_captured(self, exprs) -> None:
        if not any([getattr(target, "captured", False) for target in X.reads_in(exprs)]):
            return
        for leaf in X.leaves(*exprs):
            if leaf.op == fb.ExprOp.Read and getattr(leaf.owner, "captured", False):
                raise TypeError(f"{type(self).__name__}: the path's base state (a control point, or its "
                                f"translation) would read {leaf.owner!r}, a captured read "
                                "(the state at a clip's start). A captured read belongs to a clip's expression "
                                "(`.animate`, a progress clip); a path's points are base values and take live "
                                "reads: read the other object through `mob.live`, or without captured=True")

    @property
    def _T(self) -> tuple:
        """The node's translation where it is an expression (None where it is not)."""
        return self._view()[1]

    @_T.setter
    def _T(self, T) -> None:
        _guard_edit(self)
        T = tuple(T)
        if T != _NONE3 or any(is_expr(c) or c != 0.0 for c in self.node.translation):
            self.node.translation = tuple(0.0 if c is None else c for c in T)

    @property
    def points(self) -> np.ndarray:
        """The control points, n×3 (scene coordinates, the translation applied): a copy,
        read-only where they are numbers; on an expression path an object `Vector`."""
        a = self._world(self._outline)
        if a.dtype != object:
            a.flags.writeable = False
        return a

    @points.setter
    def points(self, value) -> None:
        idioms.idiom("Mobject", "points")

    def _world(self, a: np.ndarray):
        """Rows of the outline (`_outline`) in scene coordinates (the node's place and the
        owners above applied), detached from the path's own array."""
        member_read(self)
        a, T = self._seen(a)
        if T == _NONE3 and alone(self):
            return np.array(a, dtype=object).view(Vector) if a.dtype == object else static(np.array(a))
        return _stack(to_scene(self, [(a, T)]))

    def _world_point(self, p: np.ndarray):
        """One point of the outline in scene coordinates: a float64 array, or a `Vector` (AD3)."""
        member_read(self)
        a, T = self._seen(p.reshape(1, 3))
        if T == _NONE3 and alone(self):
            return point(list(a[0])) if a.dtype == object else static(np.array(a[0], dtype=float))
        return point(list(_stack(to_scene(self, [(a, T)]))[0]))

    def _set_points(self, points, keep: bool = False, *, breaks: tuple[int, ...] | None = None) -> VMobject:
        """Numbers, or numbers and `Expr`s on an expression path (the shape's own Manim
        arithmetic gives either). New points drop the aliases; `keep` is for points made
        from the path's own as they read (reversed, repeated, appended to, subdivided),
        which keep the values the aliases name: the node's transform is folded first, so
        those values are the path's own. Explicit breaks likewise survive
        `keep` edits; an edit that remaps curves supplies their new offsets."""
        if keep:
            points = self._admit(points)  # refused before the fold writes anything
            self._fold()
        if keep and self._live:  # the node's transform stays, and the points are the outline's own
            if points.dtype == object:
                self._follow_values()
            self._pts = points
        else:
            self._points = points
        if not keep:
            self._alias = self._alias_closed = frozenset()
        if breaks is not None or not keep:
            self._breaks = breaks or ()
        still = keep and "_paint_stays" not in self.__dict__  # none of them moved: they are reversed, or more of them
        if still:
            self._paint_stays = True
        try:
            self._lower_to_node()
        finally:
            if still:
                del self._paint_stays
        return self

    def _append_points(self, new_points) -> VMobject:
        new_points = self._admit(new_points)  # refused before anything changes
        points = self._outline
        return self._set_points(np.concatenate([np.asarray(points), new_points]) if len(points) else new_points,
                                keep=True)

    def _new_outline(self, points) -> VMobject:
        """Points (`_local_array(new=True)`) for all the path had. How the old ones stood (a turn, a size and a place
        that followed values) is gone with them; a layout still places its item."""
        points = self._admit(points)  # refused before anything changes
        if not self._in_layout() and (self._live or self._T != _NONE3):
            _guard_edit(self)
            stand_plain(self.node)
            self.node.translation = (0.0, 0.0, 0.0)
        self._set_points(points)
        lay_anew(self.node)
        return self

    def _local(self, p, new: bool = False) -> np.ndarray:
        """A point an author gives, in the coordinates of the outline (`_outline`): the
        owners' transform and what follows a value of the path's own taken off; of a `new`
        outline, only the owners'."""
        p = as_point(p)
        chain = scene_affine(self)
        if chain is not None:  # a point on screen, in the owner's coordinates
            A, b = chain
            p = point(affine_vector(inverse(A), [add(p[i], -b[i]) for i in range(3)], np.zeros(3)))
        if new and not self._in_layout():
            return p
        if self._live:
            node = self.node
            return point(affine_vector(inverse(linear_of(node)), [less(v, t) for v, t in zip(
                p, node.base("translation"), strict=True)], np.zeros(3)))
        if self._T != _NONE3:
            p = point([fold(p[i] - self._T[i]) if self._T[i] is not None else p[i] for i in range(3)])
        return p

    def _local_array(self, points, new: bool = False) -> np.ndarray:
        """Points an author gives, in the coordinates of the path's outline: float64, or a
        `Vector` where an expression is among them."""
        a = points if isinstance(points, np.ndarray) else _rows(points)
        if not a.size:
            return np.zeros((0, 3))
        if a.dtype != object and alone(self) and a.shape[-1:] == (3,) and \
                (new and not self._in_layout() or not self._live and self._T == _NONE3):
            return a.astype(float).reshape(-1, 3)
        if a.dtype == object and alone(self) and a.shape[-1:] == (3,) and self._T == _NONE3 and not self._live:
            flat, varies, plain = X.folded(a.reshape(-1).tolist(), fold)
            if plain:  # as below, all at once
                return objects(flat).reshape(-1, 3).view(Vector) if varies else np.array(flat, dtype=float).reshape(-1, 3)
        rows = [self._local(p, new) for p in a.reshape(-1, a.shape[-1])]
        if not any(r.dtype == object for r in rows):
            return np.array(rows, dtype=float).reshape(-1, 3)
        out = np.empty((len(rows), 3), dtype=object)
        for i, r in enumerate(rows):
            out[i] = list(r)
        return out.view(Vector)

    #: By what linear map the points have just been moved, where the edit knows it, for a paint that goes along: those of a line don't tell.
    _paint_by = None

    def _lower_to_node(self) -> None:
        by = self.__dict__.pop("_paint_by", None)
        if "_unlowered" in self.__dict__:
            return
        _guard_edit(self)
        if self._bent is not None:
            self._follow_values()  # which says why not
        node = self.node
        verbs, points = self._lower()
        old = None if node.fill_paint is None and node.stroke_paint is None or "_paint_stays" in self.__dict__ or _MADE[0] else node.points
        if isinstance(node, ExprPath):
            node.verbs, node.points = verbs, tuple(map(lift, X.folded(points.tolist(), fold)[0]))
        else:
            node.verbs, node.points = verbs, points.astype(float, copy=False)
        if "row_outline" in vars(node):
            from .handle import _authored_method

            node.row_outline = node.row_outline[0] + 1, _authored_method()
        if old is not None:
            from palladion.paint.node import carried

            carried(node, old, by)

    def _structure(self, P: np.ndarray) -> list:
        """The subpaths Cairo is told, as (start, end) index pairs of whole curves: a curve
        continues the last where its first point is the last's end (2D, `_same`). Whether a
        stroked subpath closes is the engine's, in scene units (C3 AD4)."""
        if P.dtype == object and all_numbers(P):  # of a path whose place alone follows a value
            numbers = P.astype(float)
            P = numbers if np.isfinite(numbers).all() else P
        return _subpaths(P, self._breaks, self.tolerance_for_point_equality, self._alias)

    def _learned(self, new: np.ndarray, mixes_z: bool) -> tuple[set, set]:
        """For `new`, an affine image of the path's own points index for index: each pair of
        points the structure compares (a curve's end and the next one's start, a subpath's
        ends; a new path's lone start is none) that is the same now (in 3D, or in the plane
        when the map keeps z out of x and y) maps to components that are the same; those no
        rule could decide (not two numbers, not one object) are the aliases it gives, under
        the structure's rule and, for a subpath's ends, under the smoother's."""
        P = self._pts
        if len(P) < 4 or np.asarray(new).dtype != object or all_numbers(new):  # decided afresh where they land
            return set(), set()
        spans, drawn = self._subpath_spans(), self._structure(P)
        P, new = P.tolist(), np.asarray(new).tolist()
        tol, alias, closed = self.tolerance_for_point_equality, self._alias, self._alias_closed
        n = len(P) - len(P) % 4
        pairs = {(i - 1, i) for i in range(4, n, 4)}
        pairs |= {(i1, i2 - 1) for i1, i2 in drawn}
        pairs |= {(i1, i1 + 4 * ((i2 - i1) // 4) - 1) for i1, i2 in spans}

        def undecided(a: int, b: int, dims: int) -> set:
            out = set()
            for d in range(dims):
                x, y = fold(new[a][d]), fold(new[b][d])
                if x is not y and (isinstance(x, Expr) or isinstance(y, Expr)):
                    out.add(frozenset((x, y)))
            return out

        draw, smooth = set(), set()
        for a, b in pairs:
            dims = 3 if _same(P[a], P[b], 3, tol, alias=alias) else (
                2 if not mixes_z and _same(P[a], P[b], 2, tol, alias=alias) else 0)
            draw |= undecided(a, b, dims)
        for i1, i2 in spans:
            a, b = i1, i1 + 4 * ((i2 - i1) // 4) - 1
            if mm.is_closed(np.array([P[a], P[b]], dtype=object), closed):
                smooth |= undecided(a, b, 3)
        return draw, smooth

    def _learn(self, new: np.ndarray, mixes_z: bool) -> None:
        """Records the aliases `new` (an affine image of the own points) gives."""
        draw, smooth = self._learned(new, mixes_z)
        if draw:
            self._alias = self._alias | draw
        if smooth:
            self._alias_closed = self._alias_closed | smooth

    def _map_points(self, new, mixes_z: bool = True) -> None:
        """Points that are an affine image of the path's own, index for index."""
        self._learn(np.asarray(new), mixes_z)
        self._points = new

    def _lower(self) -> tuple[np.ndarray, np.ndarray]:
        """The path's verbs and points for its node. A path of one point (a `VectorizedPoint`, a path
        just started) is one null curve there, as Manim's `align_points` makes it: it draws nothing,
        a morph grows from it or shrinks to it, and the engine's box of what holds it takes it in,
        as a read in Python does."""
        P = self._pts
        if not self._breaks and _unbroken(P) and type(self)._structure is VMobject._structure:  # the common path
            verbs, at = _one_subpath(len(P) // 4)
            return verbs.copy(), P.take(at)
        return _lowered(P, lambda: self._structure(P))

    def _reveal(self, start, end) -> list:
        """A path shows a part of itself by its visible range (`Mobject._reveal`): the
        node's trim, Manim's proportion of curves (`pointwise_become_partial`), for the
        ends given."""
        from palladion.timeline.animation import Change

        if self.node.trim_mode == fb.TrimMode.ArcLength:
            raise NotImplementedError(f"a reveal of {self!r}, whose trim is measured in ArcLength mode: Manim reveals a "
                                      "path by its proportion of curves, which that trim does not measure; reveal it "
                                      "with the node's trim in Proportion mode, or animate trim_start and trim_end")
        ends = (("trim_start", start), ("trim_end", end))
        return [Change(self.node, prop, lambda p, cur, f=f: (f(p),)) for prop, f in ends if f is not None]

    def _plain_points(self) -> np.ndarray | None:
        P = self._pts
        if P.dtype == object or self._submobjects or self._bent is not None or _own_way(type(self), _READ_BY):
            return None
        return P if self.node.is_unplaced() and alone(self) else None  # not in a stepped bake's call either

    def _plain_end(self, i: int) -> np.ndarray | None:
        P = self._plain_points()
        return np.array(P[i]) if P is not None and len(P) and not _own_way(type(self), _ENDS_BY) else None

    def _takes_points(self) -> bool:
        """Whether a constructor may give this path its points as numbers all at once, for the edits that make them:
        nothing but the points is there yet to be edited, and no edit is the class's own."""
        return self._pts.dtype != object and self._is_new()

    def _is_new(self) -> bool:
        """`_takes_points` of a path whose place, size or points may follow a value too."""
        return not self._submobjects and self.node.parent is None and self.node.is_unplaced() \
            and not _own_way(type(self), _EDITED_BY)

    def _is_alone(self) -> bool:
        return len(self._pts) > 0 and self._bent is None and self._is_new()

    def _size_at_once(self, width, height) -> bool:
        """`stretch_to_fit_width` and `stretch_to_fit_height` of a new shape, by numbers, as one edit."""
        if (_IN_CALL or type(width) not in _NUMBERS or type(height) not in _NUMBERS or not len(self._pts)
                or not self._takes_points() or _own_way(type(self), _SIZED_BY) or self._plain_points() is None
                or self.node.fill_paint is not None or self.node.stroke_paint is not None):  # which would go with it
            return False
        P, ends = self._pts, mm.anchor_rows(len(self._pts))
        for dim, length in enumerate((width, height)):
            old = float(P[:, dim].max()) - float(P[:, dim].min())
            if old != 0:
                lo, hi = P[ends].min(0), P[ends].max(0)
                about = (lo + hi) / 2
                P = P - about
                P[:, dim] *= length / old
                P += about
        if P is not self._pts:
            self._set_points(P, breaks=self._breaks)
        return True

    def _put_at_once(self, curr_start, start, size, angle, axis) -> bool:
        if _IN_CALL or not self._takes_points() or _own_way(type(self), _PUT_BY):
            return False
        _guard_edit(self)
        self._paints_go(size * mm.rotation_matrix(angle, axis))
        self._set_points(mm.put_on_ends(self._pts, curr_start, start, size, angle, axis), breaks=self._breaks)
        self.rotate_sheen_direction(float(angle), axis)
        turn_to.note(self, mm.rotation_matrix(angle, axis))
        return True

    # -- the primitives of placement ---------------------------------------------------
    def _carries(self) -> bool:  # the path's own points: a clip on the node does not change how many
        return len(self._pts) > 0

    def _has_own_points(self) -> bool:
        return len(self._pts) > 0

    def _point_groups(self, anchors: bool) -> list:
        if len(self._pts) == 0:
            return []
        P = self._outline
        return [self._seen(_anchors(P) if anchors else P)]

    def _placed_local_groups(self, anchors: bool) -> list:
        if not self._bent_far() or self._base_box("anchor" if anchors else "points") is not None:
            return super()._placed_local_groups(anchors)
        P = self._bent.seen(self)  # as the engine's box of it
        return [self._seen(_anchors(P) if anchors else P)] if len(P) else self._point_groups(anchors)

    def _gives_boxes(self) -> bool:
        return self._bent_far() or super()._gives_boxes()

    def _bent_far(self) -> bool:
        """Whether it is a part of a rig that bends by more than its own points say (`Posed._BENDS_FAR`)."""
        return self._bent is not None and self._bent.by()._BENDS_FAR

    # An item of a layout container (AD11): a shift offsets it from its slot, so it goes to
    # the node's translation and leaves the shape alone; a linear edit changes the room it
    # takes, so it goes into the points (the offset moving with it). A shift made before the
    # item joins the container is in its points already: what an item carries in is its
    # shape, and the layout absorbs it.
    def _in_layout(self) -> bool:
        p = self.node.parent
        return p is not None and p.KIND in (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer) and \
            not is_item_group(owner_of(self))

    def _refuse_captured_operands(self, *values) -> None:
        """An edit's symbolic operands, refused for a captured read before any arithmetic
        (a product by a zero coordinate would hide it from the points)."""
        if all([v is None or type(v) in _ARRAYS and v.dtype != object for v in values]):
            return
        found = [c for v in values if v is not None for c in np.asarray(v, dtype=object).reshape(-1)
                 if isinstance(c, Expr)]
        if found:
            self._refuse_captured(found)

    def _shift_own(self, v) -> None:
        if _IN_CALL and (call := CALL.get()) is not None:  # reached around the placement verbs, which journal
            call.refuse_edit(self, "the points")
        self._refuse_captured_operands(v)
        if self._live:
            _guard_edit(self)
            Frame(self.node).edit(None, None, v)
            return
        if self._in_layout():
            self.node.translation = tuple(add(t, v[i]) for i, t in enumerate(self.node.translation))
            self._lower_to_node()
            return
        self._fold()
        self._paint_by = np.identity(3)
        if v.dtype != object and self._T == _NONE3:
            if self._pts.dtype == object:
                self._map_points(map_rows(self._pts, None, v), mixes_z=False)
            else:
                self._points = self._points + v
            self._lower_to_node()
            return
        self._move_translation([add(self._T[i] if self._T[i] is not None else 0.0, v[i]) for i in range(3)])

    def _affine_own(self, func, L, about) -> None:
        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_edit(self, "the points")
        objects = self._pts.dtype == object
        self._refuse_captured_operands(L, about)  # refused before anything changes
        if L is not None and (self._live or is_live(*L.reshape(-1)) and (
                not objects or isinstance(L, Turned) and not tilts(L))
                or objects and self._turned_whole() and _turns(L)):
            self._transform(L, about)
            return
        if self._in_layout() and L is not None:
            node = self.node
            P = self._pts if _identity(node) else map_rows(self._pts, linear_of(node))
            by = L @ linear_of(node)
            # about the shape's own origin; computed whole before anything is written
            P = map_rows(P, L) if objects else func(P.astype(float))
            T = tuple(affine_vector(L, list(node.base("translation")), about))
            self._learn(P, mixes_z=True)
            self._clear_transform()
            self._paints_go(L)
            self._pts, self._paint_by = P, by
            node.translation = T
            self._lower_to_node()
            return
        self._fold()
        self._paint_by = L
        if L is not None:
            self._paints_go(L)
        if objects and L is not None:
            # An expression path: its points by object arithmetic, the about-point and the
            # translation through the translation (whose constant part folds into the points).
            P, L, T, about = _level(self._pts, L, [0.0 if c is None else c for c in self._T], about)
            self._map_points(map_rows(P, L), mixes_z=_mixes_z(L))
            self._move_translation(affine_vector(L, T, about))
            return
        if about.dtype != object and self._T == _NONE3:
            points = self._points - about
            points = func(points)
            points += about
            self._set_points(points, breaks=self._breaks)
            return
        if L is None:
            raise TypeError(f"{type(self).__name__}: a map that is not linear cannot move a path whose position "
                            "is an expression")
        self._points = func(self._points.copy())
        self._move_translation(moved_place(L, [0.0 if c is None else c for c in self._T], about))

    def _transform(self, L, about) -> None:
        """An edit of a turn or a size that follows a value: the node's. The first one finds the points where numbers
        have put them, and moves the middle of their box, where most edits are about, to their own origin."""
        node = self.node
        if not self._live:
            self._fold()
            if self._pts.dtype != object and len(self._pts) and not self._in_layout():
                self._stand_apart(about, L)
        elif tilts(L) and any(is_expr(z) or abs(z) > 1e-12 for z in self._pts[:, 2]):
            self._refuse_depth()
        Frame(node).edit(L, about, None)

    def _stand_apart(self, about, L) -> None:
        """The points about their own origin, and the node where they were."""
        P, node = self._pts, self.node
        turn, box = None, _anchors(P)
        middle = (box.min(0) + box.max(0)) / 2
        for i, c in enumerate(about):
            if not is_expr(c) and abs(c - middle[i]) <= 1e-12 * max(1.0, abs(middle[i])):
                middle[i] = c  # the same place, but for rounding
        middle[np.abs(middle) <= 1e-12 * max(1.0, float(np.abs(box).max()))] = 0.0
        if not tilts(L):
            middle[2] = 0.0  # a depth no turn in the picture's plane moves stays the points'
            if not np.any(middle) and not np.any(P[:, 2]):  # there already
                return
        P = P - middle
        P[np.abs(P[:, 2]) <= 1e-12, 2] = 0.0
        if tilts(L) and np.any(P[:, 2] != 0):  # turned in space by numbers before
            flat = _flat(P)
            if flat is None:
                self._refuse_depth()
            P, turn, at = flat
            middle = middle + at
            self._paints_go(turn.T, edit=False)
        self._pts = P
        node.translation = tuple(add(0.0 if t is None else t, float(m)) for t, m in zip(self._T, middle, strict=True))
        if turn is not None:
            node.rotation = matrix_quaternion(turn)
        self._lower_to_node()

    def _has_depth(self) -> bool:
        """Whether its points have a depth, which its node, that draws x and y, does not hold."""
        z = self._pts[:, 2]
        return any(is_expr(fold(v)) or abs(v) > 1e-12 for v in z) if z.dtype == object else bool(np.any(np.abs(z) > 1e-12))

    def _in_one_plane(self) -> bool:
        return self._pts.dtype == object or _flat(self._pts) is not None

    def _lie_flat(self) -> None:
        """Before a play turns it in space: its points in a plane of their own, which the node turns, where they lie in one."""
        if self._live or self._in_layout() or type(self.node) is not Path:
            return
        self._fold()
        if _flat(self._pts) is None:
            return
        self._stand_apart((), _SPACE)
        self.node._laid_flat = True

    def _refuse_depth(self) -> None:
        raise TypeError(f"{type(self).__name__}: a turn out of the picture's plane by a value, of a path whose points lie in "
                        "no one plane: the engine draws a path flat in its own. Turn it by the value first, or make it a "
                        "Curve3D")

    def _move_translation(self, t) -> None:
        """Sets the translation, folding its constant components into the points."""
        _guard_edit(self)
        if self._live:
            self.node.translation = tuple(fold(v) for v in t)
            return
        T, P = [], self._pts.copy()
        for i, v in enumerate(t):
            e, c = split_constant(v)
            if c != 0:
                add_column(P, i, c)
            T.append(e)
        self._learn(P, mixes_z=False)
        self._pts = P
        self._T = tuple(T)
        self._lower_to_node()

    def _own_depths(self) -> np.ndarray:
        return self._pts[:, 2]

    def _repeat_points(self, count: int) -> None:
        breaks = tuple(i * len(self._pts) + k for i in range(count) for k in self._breaks)
        self._set_points(np.concatenate([self._outline] * count), keep=True, breaks=breaks)

    def _reverse_points(self) -> None:
        breaks = tuple(len(self._pts) - k for k in reversed(self._breaks))
        self._set_points(self._outline[::-1], keep=True, breaks=breaks)

    def _local_points(self, anchors: bool) -> np.ndarray:
        """The path's points in its node's own coordinates (what the engine draws under the
        node's world transform): its anchors, or every control point."""
        return _anchors(self._pts) if anchors else self._pts

    # -- building points (Manim's names) ------------------------------------------------
    # Each takes points of the scene, numbers or values: a path given values follows them from then on.
    def set_points(self, points) -> VMobject:
        """Every control point anew, four to a cubic curve (its start, two handles and its end)."""
        if len(points) % 4 > 1:
            raise ValueError(f"set_points: {len(points)} control points; a cubic curve takes four (its start, two handles "
                             "and its end). For corners or for points on a smooth curve write "
                             "`set_points_as_corners(points)` or `set_points_smoothly(points)`")
        return self._new_outline(self._local_array(points, new=True))

    def append_points(self, new_points) -> VMobject:
        """Manim's: more control points after those it has."""
        return self._append_points(self._local_array(new_points))

    def clear_points(self) -> VMobject:
        return self._new_outline(np.zeros((0, 3)))

    def set_anchors_and_handles(self, anchors1, handles1, handles2, anchors2) -> VMobject:
        return self._new_outline(_interleave(*(self._local_array(a, new=True) for a in (anchors1, handles1, handles2,
                                                                                        anchors2))))

    def start_new_path(self, point) -> VMobject:
        point = self._local(point)
        n_points = len(self._outline)
        if n_points % 4 != 0:
            last_anchor = self._outline[::4][-1]
            closure = [last_anchor] * (4 - (n_points % 4))
            return self._append_points(closure + [point])
        return self._append_points([point])

    def add_cubic_bezier_curve(self, anchor1, handle1, handle2, anchor2) -> None:
        self._append_points(self._local_array([anchor1, handle1, handle2, anchor2]))

    def add_cubic_bezier_curves(self, curves) -> None:
        self._append_points(self._local_array(curves))

    def add_cubic_bezier_curve_to(self, handle1, handle2, anchor) -> VMobject:
        self.throw_error_if_no_points()
        return self._curve_to(self._local(handle1), self._local(handle2), self._local(anchor))

    def _curve_to(self, handle1, handle2, anchor) -> VMobject:
        if self.has_new_path_started():
            return self._append_points([handle1, handle2, anchor])
        return self._append_points([self._outline[-1], handle1, handle2, anchor])

    def add_quadratic_bezier_curve_to(self, handle, anchor) -> VMobject:
        handle, anchor = self._local(handle), self._local(anchor)
        self.throw_error_if_no_points()
        last = self._outline[-1]
        return self._curve_to(2 / 3 * handle + 1 / 3 * last, 2 / 3 * handle + 1 / 3 * anchor, anchor)

    def add_line_to(self, point) -> VMobject:
        return self._line_to(self._local(point))

    def _line_to(self, point) -> VMobject:
        self.throw_error_if_no_points()
        last = self._outline[-1]
        return self._curve_to(*(mm.interpolate(last, point, t) for t in _THIRDS[1:]))

    def add_smooth_curve_to(self, *points) -> VMobject:
        if len(points) == 1:
            handle2 = None
            new_anchor = self._local(points[0])
        elif len(points) == 2:
            handle2, new_anchor = self._local(points[0]), self._local(points[1])
        else:
            raise ValueError("Only call add_smooth_curve_to with 1 or 2 points")
        if self.has_new_path_started():
            return self._line_to(new_anchor)
        self.throw_error_if_no_points()
        last_h2, last_a2 = self._outline[-2:]
        last_tangent = last_a2 - last_h2
        handle1 = last_a2 + last_tangent
        if handle2 is None and (self._live or _objects(self._outline) or _objects(new_anchor)):
            # the tangent turned half round about the way to the anchor, as the scene shows both
            end, before = self._world_point(last_a2), self._world_point(last_h2)
            way, tangent = as_point(points[0], "add_smooth_curve_to") - end, end - before
            along = 2.0 * sum(a * b for a, b in zip(tangent, way)) / sum(a * a for a in way)
            handle2 = self._local(point([p - (along * a - t) for p, a, t in zip(end + way, way, tangent)]))
        elif handle2 is None:
            to_anchor_vect = new_anchor - last_a2
            new_tangent = mm.rotate_vector(last_tangent, C.PI, axis=to_anchor_vect)
            handle2 = new_anchor - new_tangent
        return self._append_points([last_a2, handle1, handle2, new_anchor])

    def has_new_path_started(self) -> bool:
        return len(self._outline) % 4 == 1

    def get_last_point(self):
        return self._world_point(self._outline[-1])

    def is_closed(self) -> bool:
        """Manim's; on an expression path, on its own points (the values its aliases name;
        the node's transform maps equal points to equal points)."""
        P = self._pts if self._expression_path else self._outline
        return self.consider_points_equals(P[0], P[-1])

    def close_path(self) -> None:
        """Manim's, with the subpath's start taken in the path's own frame (not through the
        scene and back), so the line ends on that very point, an expression object included."""
        if not self.is_closed():
            self._line_to(self._subpaths_local()[-1][0])

    def add_points_as_corners(self, points) -> VMobject:
        self.throw_error_if_no_points()
        points = self._local_array(points)
        num_points = points.shape[0]
        if num_points == 0:
            return self
        objects = _objects(points) or self._pts.dtype == object
        start_corners = np.empty((num_points, 3), dtype=object if objects else float)
        start_corners[0] = self._outline[-1]
        start_corners[1:] = points[:-1]
        end_corners = points
        if objects:  # Manim's interpolation, keeping the corners' expression objects
            start_corners, end_corners = start_corners.view(Vector), np.asarray(end_corners).view(Vector)
        new_points = straight(start_corners, end_corners, object if objects else float)
        # Manim drops a new path's lone start first; here the whole result is admitted at
        # once, so a refused corner leaves the path as it was.
        return self._set_points(np.concatenate([np.asarray(self._started()), np.asarray(new_points)]), keep=True)

    def _started(self) -> np.ndarray:
        """The points without a new path's lone start (which the next curve repeats)."""
        return self._outline[:-1] if self.has_new_path_started() else self._outline

    def round_corners(self, radius: float = .5) -> VMobject:
        """Rounds the corners of the shape, whatever its curves are: one too tight for `radius` takes the largest that
        fits."""
        from palladion.geometry.shapes import round_corners

        round_corners(self, radius)
        return self

    def set_points_as_corners(self, points) -> VMobject:
        points = self._local_array(points, new=True)
        return self._new_outline(_interleave(*(mm.interpolate(points[:-1], points[1:], t) for t in _THIRDS)))

    def set_points_smoothly(self, points) -> VMobject:
        self.set_points_as_corners(points)
        self.make_smooth()
        return self

    def _change_anchor_mode_own(self, mode: str) -> None:
        self._fold()  # the anchors as the path holds them, the values its aliases name
        new = []
        P = self._outline
        for i1, i2 in self._subpath_spans():
            subpath = P[i1:i2]
            anchors = np.append(subpath[::4], subpath[-1:], 0)
            if anchors.dtype == object:
                anchors = anchors.view(Vector)
            if mode == "smooth":  # Manim's own closure predicate, expression pairs by identity or alias
                h1, h2 = mm.get_smooth_cubic_bezier_handle_points(anchors, alias=self._alias_closed)
            else:
                a1, a2 = anchors[:-1], anchors[1:]
                h1 = mm.interpolate(a1, a2, 1.0 / 3)
                h2 = mm.interpolate(a1, a2, 2.0 / 3)
            new_subpath = np.array(subpath)
            new_subpath[1::4] = h1
            new_subpath[2::4] = h2
            new.append(new_subpath)
        self._set_points(np.concatenate(new) if new else np.zeros((0, 3)), keep=True)

    def add_subpath(self, points) -> VMobject:
        assert len(points) % 4 == 0
        return self._append_points(self._local_array(points))

    def append_vectorized_mobject(self, vectorized_mobject: VMobject) -> None:
        _guard_edit(self)  # refused before any alias is written
        together = not self._live and not vectorized_mobject._live and all(
            a is b if is_expr(a) or is_expr(b) else a == b for a, b in zip(vectorized_mobject._T, self._T, strict=True))
        if together and alone(self) and alone(vectorized_mobject):
            new = vectorized_mobject._points
        else:  # the other path where it is drawn, in this one's coordinates
            new = self._local_array(vectorized_mobject.points)
        # admitted whole, so a refused path leaves this one as it was; its aliases come with its
        # values, through the map that took its own points to `new`
        draw, smooth = vectorized_mobject._learned(np.asarray(new), mixes_z=True)
        points = np.concatenate([np.asarray(self._started()), np.asarray(new)])
        self._admit(points)  # refused before the aliases change
        self._alias = self._alias | vectorized_mobject._alias | draw
        self._alias_closed = self._alias_closed | vectorized_mobject._alias_closed | smooth
        offset = len(points) - len(new)
        breaks = self._breaks + tuple(offset + k for k in vectorized_mobject._breaks)
        self._set_points(points, keep=True, breaks=breaks)

    def _scale_handles_own(self, factor: float) -> None:
        if len(self._pts) < 4:
            return
        self._set_points(_handles_scaled(self._outline, factor), keep=True)

    def _function_mapped(self, func, factor: float):
        """Manim's `VMobject.apply_function` of this path's own points (its handles pulled
        by the receiver's `factor`, `func` of the n×3 points in the scene's coordinates about the origin,
        the handles pushed back), computed and refused here but not written: a family's
        edit writes each member once every member has its points (`_set_function_mapped`)."""
        _guard_edit(self)
        local, _, about = self._affine_in(func, None, np.zeros(3))
        P = _handles_scaled(self._points, factor)
        P = local(P - about) + about
        return self._admit(_handles_scaled(P, 1.0 / factor))

    def _set_function_mapped(self, points) -> None:
        self._fold()
        self._set_points(points, breaks=self._breaks)

    # -- reading points (Manim's names) -------------------------------------------------
    def consider_points_equals(self, p0, p1) -> bool:
        """Manim's; for points with expressions, the structure's rule (`_same`): equal
        numbers or one expression object per component, never an evaluation."""
        p0, p1 = np.asarray(p0), np.asarray(p1)
        if _objects(p0) or _objects(p1):
            return _same(p0, p1, 3, self.tolerance_for_point_equality, alias=self._alias)
        if p0.shape == p1.shape == (3,) and p0.dtype == p1.dtype == np.float64:  # `np.allclose`, by hand
            return all([abs(a - b) <= self.tolerance_for_point_equality + 1.0e-5 * abs(b) and isfinite(b) or a == b
                        for a, b in zip(p0.tolist(), p1.tolist())])
        return np.allclose(p0, p1, atol=self.tolerance_for_point_equality)

    def consider_points_equals_2d(self, p0, p1) -> bool:
        p0, p1 = np.asarray(p0), np.asarray(p1)
        if _objects(p0) or _objects(p1):
            return _same(p0, p1, 2, self.tolerance_for_point_equality, alias=self._alias)
        rtol = 1.0e-5
        atol = self.tolerance_for_point_equality
        if abs(p0[0] - p1[0]) > atol + rtol * abs(p1[0]):
            return False
        return abs(p0[1] - p1[1]) <= atol + rtol * abs(p1[1])

    def gen_cubic_bezier_tuples_from_points(self, points) -> tuple:
        remainder = len(points) % 4
        points = points[: len(points) - remainder]
        return tuple(points[i:i + 4] for i in range(0, len(points), 4))

    def get_cubic_bezier_tuples_from_points(self, points) -> np.ndarray:
        return pack(np.array(self.gen_cubic_bezier_tuples_from_points(points)))

    def get_cubic_bezier_tuples(self) -> np.ndarray:
        return self.get_cubic_bezier_tuples_from_points(self.points)

    def _gen_subpaths_from_points(self, points, filter_func):
        filtered = filter(filter_func, range(4, len(points), 4))
        split_indices = [0] + list(filtered) + [len(points)]
        return (points[i1:i2] for i1, i2 in zip(split_indices[:-1], split_indices[1:], strict=True) if (i2 - i1) >= 4)

    def get_subpaths_from_points(self, points) -> list:
        return list(self._gen_subpaths_from_points(
            points, lambda n: not self.consider_points_equals(points[n - 1], points[n])))

    def gen_subpaths_from_points_2d(self, points):
        return self._gen_subpaths_from_points(
            points, lambda n: not self.consider_points_equals_2d(points[n - 1], points[n]))

    def _parted(self, points: np.ndarray) -> list:
        """The first point of each curve of the numbers `points` that does not start where the last ended:
        `consider_points_equals` (`np.allclose`) of every joint at once."""
        ends, starts = points[3:-1:4], points[4::4]
        with np.errstate(invalid="ignore"):
            met = (np.abs(ends - starts) <= self.tolerance_for_point_equality + 1.0e-5 * np.abs(starts)) \
                & np.isfinite(starts) | (ends == starts)
        return (4 * np.flatnonzero(~met.all(axis=1)) + 4).tolist()

    def _subpath_spans(self) -> list:
        """Manim's subpaths of the path's own points, as (start, end) index pairs: split
        where a curve does not start where the last ended (3D)."""
        # an expression path's own points, whose values its aliases name; a constant path's as read
        P = self._pts if self._expression_path else self._outline
        if type(self).consider_points_equals is not VMobject.consider_points_equals:
            split = [n for n in range(4, len(P), 4) if not self.consider_points_equals(P[n - 1], P[n])]
        elif P.dtype == object:
            rows, tol = P.tolist(), self.tolerance_for_point_equality
            split = [n for n in range(4, len(P), 4) if not _same(rows[n - 1], rows[n], 3, tol, alias=self._alias)]
        else:
            split = self._parted(P)
        if self._breaks:
            split = sorted(set(split).union(self._breaks))
        bounds = [0, *split, len(P)]
        return [(i1, i2) for i1, i2 in zip(bounds[:-1], bounds[1:], strict=True) if i2 - i1 >= 4]

    def _subpaths_local(self) -> list:
        P = self._outline
        return [P[i1:i2] for i1, i2 in self._subpath_spans()]

    def get_subpaths(self) -> list:
        return [self._world(s) for s in self._subpaths_local()]

    def get_nth_curve_points(self, n: int):
        assert n < self.get_num_curves()
        return self._world(self._outline[4 * n:4 * (n + 1)])

    def get_nth_curve_function(self, n: int):
        return self._curve_function(n)

    def _scene_curves(self) -> tuple[np.ndarray, tuple]:
        """The control points on screen, as one representation every curve read shares:
        a constant n×3 array mapped through the owners above, and the translation whose
        components are expressions (`None` where they are not), which a length drops. Under
        a turn or a size that follows a value, the points as they are with their map
        (`Placed`): a length is theirs times the size."""
        member_read(self)
        if alone(self):
            return self._seen(self._outline)
        (a, off), = to_scene(self, [self._seen(self._outline)])
        return a, off

    def _numeric_curves(self, what: str) -> tuple[np.ndarray, tuple]:
        """`_scene_curves` for a read that needs the points as numbers (a length, a
        proportion along the path): root I1's guard at the author's line where a control
        point varies."""
        a, off = self._scene_curves()
        return a if isinstance(a, Placed) and a.size is not None else self._numbers(np.asarray(a), what), off

    def _numbers(self, a: np.ndarray, what: str) -> np.ndarray:
        if a.dtype != object:
            return a
        found = guards.case_of(a)
        if found is not None:
            case, c = found
            guards.raise_case(case, f"{type(self).__name__}.{what}() needs this path's control points as numbers, and "
                                    f"a control point {case.reads} ({_brief(c)}): it has no number in Python. Compute "
                                    "it as an expression of the values the points are built from, or read it from a "
                                    "path built from numbers.")
        return np.array([[float(c) for c in row] for row in a]).reshape(-1, 3)

    def _shown(self, p: np.ndarray, off: tuple, of=None):
        """A point of the scene curve `of`, with the expression translation added."""
        if isinstance(of, Placed):
            return point(list(_stack([(of.at(p).reshape(1, 3), off)])[0]))
        return static(np.array(p, dtype=float)) if off == _NONE3 else point(list(_stack([(p.reshape(1, 3), off)])[0]))

    def _curve_function(self, n: int, curves=None):
        a, off = curves if curves is not None else self._scene_curves()
        still = isinstance(a, Placed)
        f = mm.bezier((a.points if still else a)[4 * n:4 * (n + 1)])
        if off == _NONE3 and not still:
            return f
        return lambda t: self._shown(np.asarray(f(t)), off, a)

    @staticmethod
    def _length_pieces(control_points: np.ndarray, sample_points: int | None) -> np.ndarray:
        curve = mm.bezier(control_points)
        points = np.array([curve(a) for a in np.linspace(0, 1, 10 if sample_points is None else sample_points)])
        return np.linalg.norm(points[1:] - points[:-1], axis=1)

    def get_nth_curve_length_pieces(self, n: int, sample_points: int | None = None) -> np.ndarray:
        a, _ = self._numeric_curves("get_nth_curve_length_pieces")
        if isinstance(a, Placed):
            return pack([mul(a.size, float(p)) for p in self._length_pieces(a.points[4 * n:4 * (n + 1)], sample_points)])
        return self._length_pieces(a[4 * n:4 * (n + 1)], sample_points)

    def get_nth_curve_length(self, n: int, sample_points: int | None = None) -> float:
        return np.sum(self.get_nth_curve_length_pieces(n, sample_points=sample_points))

    def get_nth_curve_function_with_length(self, n: int, sample_points: int | None = None):
        curves = self._numeric_curves("get_nth_curve_function_with_length")
        return self._curve_function(n, curves), self._curve_length(curves[0], n, sample_points)

    def get_num_curves(self) -> int:
        return len(self._outline) // 4

    def get_curve_functions(self):
        curves = self._scene_curves()
        for n in range(self.get_num_curves()):
            yield self._curve_function(n, curves)

    def get_curve_functions_with_lengths(self, sample_points: int | None = None):
        curves = self._numeric_curves("get_curve_functions_with_lengths")
        for n in range(self.get_num_curves()):
            yield self._curve_function(n, curves), self._curve_length(curves[0], n, sample_points)

    def _curve_length(self, a, n: int, sample_points: int | None = None):
        if isinstance(a, Placed):
            return mul(a.size, float(self._curve_length(a.points, n, sample_points)))
        return np.sum(self._length_pieces(a[4 * n:4 * (n + 1)], sample_points))

    def _curve_lengths(self, a: np.ndarray, sample_points: int | None = None) -> list:
        if isinstance(a, Placed):
            return [mul(a.size, float(length)) for length in self._curve_lengths(a.points, sample_points)]
        if type(self)._length_pieces is VMobject._length_pieces and a.dtype == np.float64:
            pieces = mm.length_pieces(a[:len(a) // 4 * 4].reshape(-1, 4, 3), 10 if sample_points is None else sample_points)
            return [np.sum(p) for p in pieces]
        return [self._curve_length(a, n, sample_points) for n in range(len(a) // 4)]

    def point_from_proportion(self, alpha: float):
        """Manim's: the point at proportion `alpha` of the path's length, by its curves'
        length table. A number outside [0, 1] raises, as Manim's does. An expression is
        a point of expressions (`proportion.py`, a choice over the curves); outside
        [0, 1] it holds the nearer end, since an expression cannot raise at the frame.
        A single cubic (including a straight segment) needs no table and can have
        moving control points. This is the cubic parameter, not true arc length."""
        alpha = fold(alpha)
        if not is_expr(alpha) and (alpha < 0 or alpha > 1):
            raise ValueError(f"Alpha {alpha} not between 0 and 1.")
        P = self._outline
        if P.dtype == object and len(P) == 4:
            # One cubic needs no length table. Its residue is alpha even
            # while its handles move; if it collapses every alpha agrees.
            if is_expr(alpha):
                alpha = X.minimum(X.maximum(alpha, 0.), 1.)
            from .proportion import cubic
            return self._world_point(np.asarray(cubic(P, alpha), dtype=object))
        if is_expr(alpha):
            from .proportion import point_from_proportion
            return point_from_proportion(self, alpha)
        self.throw_error_if_no_points()
        if alpha == 1:
            return self.get_last_point()
        whole, off = self._numeric_curves("point_from_proportion")
        a = whole.points if isinstance(whole, Placed) else whole  # a share of the length is one whatever the size
        lengths = self._curve_lengths(a)
        target_length = alpha * sum(lengths)
        current_length = 0
        for n, length in enumerate(lengths):
            if current_length + length >= target_length:
                residue = (target_length - current_length) / length if length != 0 else 0
                return self._shown(np.asarray(mm.bezier(a[4 * n:4 * (n + 1)])(residue)), off, whole)
            current_length += length
        raise Exception("point_from_proportion found no curve")

    def proportion_from_point(self, point) -> float:
        self.throw_error_if_no_points()
        a, off = self._numeric_curves("proportion_from_point")
        p = as_point(point, "proportion_from_point")
        if isinstance(a, Placed):
            p = affine_vector(inverse(a.M), [less(p[i], add(0.0 if off[i] is None else off[i], a.c[i])) for i in range(3)],
                              np.zeros(3))
            a, off = a.points, _NONE3
        p = np.array([fold(p[i] - off[i]) if off[i] is not None else p[i] for i in range(3)], dtype=object)
        if any(is_expr(c) for c in p):
            raise TypeError(f"{type(self).__name__}.proportion_from_point: the path or the point moves with an "
                            "expression, so where along it the point lies has no number in Python")
        p = p.astype(float)
        lengths = self._curve_lengths(a)
        target_length = 0
        for n, length in enumerate(lengths):
            proportions = mm.proportions_along_bezier_curve_for_point(p, a[4 * n:4 * (n + 1)])
            if len(proportions) > 0:
                target_length += length * max(proportions)
                break
            target_length += length
        else:
            raise ValueError(f"Point {point} does not lie on this curve.")
        return target_length / sum(lengths)

    def get_anchors_and_handles(self) -> list:
        return [self._world(self._outline[i::4]) for i in range(4)]

    def get_start_anchors(self):
        return self._world(self._outline[::4])

    def get_end_anchors(self):
        return self._world(self._outline[3::4])

    def get_anchors(self):
        return self._world(_anchors(self._outline))

    def get_arc_length(self, sample_points_per_curve: int | None = None) -> float:
        return sum(self._curve_lengths(self._numeric_curves("get_arc_length")[0], sample_points_per_curve))

    def get_num_points(self) -> int:
        return len(self._outline)

    def insert_n_curves(self, n: int) -> VMobject:
        new_path_point = self._outline[-1] if self.has_new_path_started() else None
        new_points = self.insert_n_curves_to_point_list(n, self._outline)
        if new_path_point is not None:
            new_points = np.concatenate([new_points, [new_path_point]])
        # bezier_remap assigns output curve j to input floor(j * old / new).
        # The first output at an input break k is therefore ceil(k * new / old).
        old, new = len(self._pts) // 4, len(new_points) // 4
        breaks = tuple(4 * ((k // 4 * new + old - 1) // old) for k in self._breaks)
        return self._set_points(new_points, keep=True, breaks=breaks)

    def insert_n_curves_to_point_list(self, n: int, points) -> np.ndarray:
        if len(points) == 1:
            return np.repeat(points, 4 * n, 0)
        bezier_tuples = self.get_cubic_bezier_tuples_from_points(points)
        new_bezier_tuples = mm.bezier_remap(bezier_tuples, len(bezier_tuples) + n)
        return new_bezier_tuples.reshape(-1, 3)

    def _become_partial(self, vmobject: VMobject, a: float, b: float) -> VMobject:
        """Manim's `pointwise_become_partial`: the part of `vmobject` from proportion `a`
        to `b` of its curves. Internal: the public name is a Manim idiom (compat/)."""
        aliases = vmobject._alias, vmobject._alias_closed
        whole = vmobject._outline
        if a <= 0 and b >= 1:
            draw, smooth = vmobject._learned(np.asarray(whole), mixes_z=True)
            aliases = aliases[0] | draw, aliases[1] | smooth
            self._stand_as(vmobject)
            self._alias, self._alias_closed = self._alias | aliases[0], self._alias_closed | aliases[1]
            return self._set_points(whole, keep=True, breaks=vmobject._breaks)
        num_curves = vmobject.get_num_curves()
        if num_curves == 0:
            return self
        lower_index, lower_residue = mm.integer_interpolate(0, num_curves, a)
        upper_index, upper_residue = mm.integer_interpolate(0, num_curves, b)
        vp = whole.copy()
        if lower_index == upper_index:
            points = mm.partial_bezier_points(vp[4 * lower_index:4 * (lower_index + 1)], lower_residue, upper_residue)
        else:
            points = np.empty((4 * (upper_index - lower_index + 1), 3), dtype=vp.dtype)
            points[:4] = mm.partial_bezier_points(vp[4 * lower_index:4 * (lower_index + 1)], lower_residue, 1)
            points[4:-4] = vp[4 * (lower_index + 1):4 * upper_index]
            points[-4:] = mm.partial_bezier_points(vp[4 * upper_index:4 * (upper_index + 1)], 0, upper_residue)
        self._stand_as(vmobject)
        self._alias, self._alias_closed = self._alias | aliases[0], self._alias_closed | aliases[1]
        start = 4 * lower_index
        breaks = tuple(k - start for k in vmobject._breaks if start < k <= 4 * upper_index)
        return self._set_points(points, keep=True, breaks=breaks)

    def _stand_as(self, other: VMobject) -> None:
        """Takes the place of `other`, for points of its outline."""
        if not other._live:
            if self._live:
                self._clear_transform()
            self._T = other._T
        elif other is not self:
            _guard_edit(self)
            for prop in PLACING:
                setattr(self.node, prop, other.node.base(prop))

    def get_subcurve(self, a: float, b: float) -> VMobject:
        if self.is_closed() and a > b:
            vmob = self.copy()
            vmob._become_partial(self, a, 1)
            vmob2 = self.copy()
            vmob2._become_partial(self, 0, b)
            vmob.append_vectorized_mobject(vmob2)
        else:
            vmob = self.copy()
            vmob._become_partial(self, a, b)
        return vmob

    def get_point_mobject(self, center=None) -> VectorizedPoint:
        point = VectorizedPoint(self.get_center() if center is None else center)
        point.match_style(self)
        return point

    def get_direction(self) -> str:
        P = self._outline if not self._live or hand(self.node) > 0 else self._points  # a turn or a size leaves the way round
        return mm.shoelace_direction(self._numbers(P[::4], "get_direction"))

    def reverse_direction(self) -> VMobject:
        self._reverse_points()
        return self

    def force_direction(self, target_direction: str) -> VMobject:
        if target_direction not in ("CW", "CCW"):
            raise ValueError('Invalid input for force_direction. Use "CW" or "CCW"')
        if self.get_direction() != target_direction:
            self.reverse_direction()
        return self


class VectorizedPoint(VMobject):
    """An invisible anchor: a path of one point, which reads as 0.01 wide and high."""

    def __init__(self, location=C.ORIGIN, color=BLACK, fill_opacity=0, stroke_width=0, artificial_width=0.01,
                 artificial_height=0.01, *, key: str | None = None, **kwargs):
        self.artificial_width = artificial_width
        self.artificial_height = artificial_height
        super().__init__(color=color, fill_opacity=fill_opacity, stroke_width=stroke_width, key=key, **kwargs)
        self._set_points(np.zeros((1, 3)))
        self.set_location(location)

    @property
    def width(self):
        return self.artificial_width

    @width.setter
    def width(self, value) -> None:
        self.scale_to_fit_width(value)

    @property
    def height(self):
        return self.artificial_height

    @height.setter
    def height(self, value) -> None:
        self.scale_to_fit_height(value)

    def get_location(self):
        return self._world_point(self._outline[0])

    def set_location(self, new_loc) -> None:
        self.shift(as_point(new_loc, "set_location") - self.get_location())


__all__ = ["VMobject", "VectorizedPoint"]
