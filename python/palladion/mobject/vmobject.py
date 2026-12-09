"""`VMobject`: a path that holds Manim's cubic control points (C3 AD2, AD4; the `path` family).

Ported from `manim/mobject/types/vectorized_mobject.py` of Manim CE 0.20.1 (MIT: the
licences of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file): the point-building methods, their curve
segmentation (four points per cubic curve, subpaths split where a curve does not start
where the last ended), the reads of curves, anchors and subpaths, and how Cairo draws
the points (`Camera.set_cairo_context_path`), operation for operation.

The base state (Z4, settled before M2) is Manim's control points as a constant n×3
array plus a translation, the node's, which may be an `Expr`. While the translation
is constant it is folded into the points, so every edit is Manim's arithmetic on
Manim's arrays. A shift by an expression moves the translation; an affine base edit
with a constant linear part then transforms the points and maps the translation.
A linear part that is an expression is refused, naming the expression path (AD6),
which lands with V1's schema.

The node is a core `Path` whose verbs and 2D points are written from the control
points on every edit: a move to each subpath's start, a cubic per curve, and a close
where a subpath ends where it began, as Cairo is told. Reading `points` gives the
constant array; assigning it is a Manim idiom (`MANIM_IDIOM`, compat/). On screen
the depth is not drawn, as Manim's camera drops it; on an in-world plane, which
draws its content flat, a path with depth is refused at the hand-over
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

import numpy as np

from palladion.compat import idioms
from palladion.core import Path
from palladion.ir import schema_fb as fb
from palladion.theme import constants as C
from palladion.theme.colors import BLACK
from palladion.theme.default import current_theme

from . import manim_math as mm
from .frame import add, affine_vector, linear_of
from .handle import Mobject
from .membership import member_read, owner_of, scene_affine, to_scene
from .placement import _stack
from .vector import VectorFamily
from .values import as_point, fold, is_expr, pack, point, split_constant, static

V = fb.PathVerb
_NONE3 = (None, None, None)


def _identity(node) -> bool:
    return tuple(node.rotation) == (0.0, 0.0, 0.0, 1.0) and node.angle == 0 and tuple(node.scale) == (1, 1, 1)


def _equal_2d(p0: np.ndarray, p1: np.ndarray, atol: float) -> np.ndarray:
    """Manim's `consider_points_equals_2d`, over rows."""
    rtol = 1.0e-5
    return ((np.abs(p0[:, 0] - p1[:, 0]) <= atol + rtol * np.abs(p1[:, 0]))
            & (np.abs(p0[:, 1] - p1[:, 1]) <= atol + rtol * np.abs(p1[:, 1])))


class VMobject(VectorFamily, Mobject):
    _BOUNDARY_ANCHORS = True
    _VECTOR = True
    _PATH = True
    n_points_per_cubic_curve = 4
    tolerance_for_point_equality = 1e-6

    def __init__(self, fill_color=None, fill_opacity=None, stroke_color=None, stroke_opacity=None,
                 stroke_width=None, *, color=None, z_index=0, key: str | None = None):
        """Paint not given is the current theme's (Manim's defaults in the default theme:
        white, no fill, strokes of width 4 at full opacity, mitred at a limit of 10 with
        butt caps, as Cairo leaves them). As in Manim (`init_colors` after
        `generate_points`), the path's paint as it stands after `generate_points` (which
        may have changed it) reaches the members it made."""
        theme = current_theme()
        Mobject.__init__(self, Path([], [], join=theme.line_join, cap=theme.line_cap, miter_limit=theme.miter_limit,
                                    key=key, type_name=type(self).__name__))
        self._pts = np.zeros((0, 3))
        fill_opacity = theme.fill_opacity if fill_opacity is None else fill_opacity
        stroke_opacity = theme.stroke_opacity if stroke_opacity is None else stroke_opacity
        stroke_width = theme.stroke_width if stroke_width is None else stroke_width
        self.set_color(theme.color if color is None else color, family=False)
        self.set_fill(fill_color, fill_opacity, family=False)
        self.set_stroke(stroke_color, stroke_width, stroke_opacity, family=False)
        if z_index:
            self.z_index = z_index
        self.generate_points()
        if self._submobjects:
            paint = {k: self._get_paint(k) for k in
                     ("fill_color", "fill_opacity", "stroke_color", "stroke_width", "stroke_opacity")}
            for s in self._submobjects:
                s.set_fill(paint["fill_color"], paint["fill_opacity"])
                s.set_stroke(paint["stroke_color"], paint["stroke_width"], paint["stroke_opacity"])

    def generate_points(self) -> None:
        """Builds the points of a shape class (Manim's hook); a plain path has none."""

    def child_key(self, role: str) -> str | None:
        return None if self.key is None else f"{self.key}.{role}"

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
    # Manim would hold; whether a read happened before it makes no difference.
    def _view(self) -> tuple[np.ndarray, tuple]:
        """The points with the node's constant transform applied (the path's own array
        when that is the identity), and the translation's expression parts."""
        node = self.node
        T, c = [], np.zeros(3)
        for i, v in enumerate(node.translation):
            e, c[i] = split_constant(v)
            T.append(e)
        A = self._pts
        if not _identity(node):
            A = A @ linear_of(node).T
        if c.any():
            A = A + c
        return A, tuple(T)

    def _clear_transform(self) -> None:
        """Leaves the node only its translation's expression parts."""
        node = self.node
        if not _identity(node):
            node.rotation, node.angle, node.scale = (0.0, 0.0, 0.0, 1.0), 0.0, (1.0, 1.0, 1.0)
        T, constant_part = [], False
        for v in node.translation:
            e, c = split_constant(v)
            T.append(e)
            constant_part = constant_part or c != 0
        if constant_part:
            node.translation = tuple(0.0 if e is None else e for e in T)

    def _fold(self) -> None:
        """Before an edit: the node's constant transform goes into the points (not for a
        layout container's item, whose node keeps its offset and turn: `_points` writes
        through them)."""
        from .handle import _guard_edit

        _guard_edit(self)  # every edit folds first: refused before anything changes
        if self._in_layout():
            return
        A, _ = self._view()
        if A is not self._pts:
            self._pts = A
            self._clear_transform()
            self._lower_to_node()

    @property
    def _points(self) -> np.ndarray:
        return self._view()[0]

    @_points.setter
    def _points(self, value) -> None:
        """Points as they read (the node's constant transform applied) become the path's
        own. A layout container's item keeps its node's transform (its offset from the
        slot): the points are written back through it."""
        from .handle import _guard_edit

        _guard_edit(self)
        if self._in_layout():
            node = self.node
            c = np.array([split_constant(v)[1] for v in node.translation])
            p = np.asarray(value, dtype=float) - c
            self._pts = p if _identity(node) else p @ np.linalg.inv(linear_of(node)).T
            return
        self._clear_transform()
        self._pts = value

    @property
    def _T(self) -> tuple:
        """The node's translation where it is an expression (None where it is not)."""
        return self._view()[1]

    @_T.setter
    def _T(self, T) -> None:
        from .handle import _guard_edit

        _guard_edit(self)
        T = tuple(T)
        if T != _NONE3 or tuple(self.node.translation) != (0.0, 0.0, 0.0):
            self.node.translation = tuple(0.0 if c is None else c for c in T)

    @property
    def points(self) -> np.ndarray:
        """The control points, n×3 (scene coordinates, the translation applied): a copy,
        read-only where they are numbers."""
        a = self._world(self._points)
        if a.dtype != object:
            a.flags.writeable = False
        return a

    @points.setter
    def points(self, value) -> None:
        idioms.idiom("Mobject", "points")

    def _world(self, a: np.ndarray):
        """Points in scene coordinates (the translation and the owners above applied),
        detached from the path's own array."""
        member_read(self)
        T = self._T
        if T == _NONE3 and owner_of(self) is None:
            return static(np.array(a))
        return _stack(to_scene(self, [(a, T)]))

    def _world_point(self, p: np.ndarray):
        """One point in scene coordinates: a float64 array, or a `Vector` (AD3)."""
        member_read(self)
        T = self._T
        if T == _NONE3 and owner_of(self) is None:
            return static(np.array(p, dtype=float))
        return point(list(_stack(to_scene(self, [(p.reshape(1, 3), T)]))[0]))

    def _set_points(self, points) -> VMobject:
        p = np.array(points, dtype=float)
        self._points = p.reshape(-1, 3) if p.size else np.zeros((0, 3))
        self._lower_to_node()
        return self

    def _append_points(self, new_points) -> VMobject:
        new_points = np.asarray(new_points, dtype=float).reshape(-1, 3)
        n = len(self._points)
        points = np.empty((n + len(new_points), 3))
        points[:n] = self._points
        points[n:] = new_points
        return self._set_points(points)

    def _clear_points(self) -> None:
        self._set_points(np.zeros((0, 3)))

    def _local(self, p) -> np.ndarray:
        """A point an author gives, in the frame of the constant points (the expression
        translation taken off); a control point is a number."""
        p = as_point(p)
        chain = scene_affine(self)
        if chain is not None:  # a point on screen, in the owner's coordinates
            A, b = chain
            p = point(affine_vector(np.linalg.inv(A), [add(p[i], -b[i]) for i in range(3)], np.zeros(3)))
        if self._T != _NONE3:
            p = point([fold(p[i] - self._T[i]) if self._T[i] is not None else p[i] for i in range(3)])
        if p.dtype == object:
            raise TypeError(f"{type(self).__name__}: control points are numbers, and a point given here would vary "
                            "with an expression: that is an expression path (C3 AD6), which lands with V1's schema; "
                            "build the path from numbers, then move it")
        return p

    def _local_array(self, points) -> np.ndarray:
        a = np.asarray(points)
        if a.dtype != object and self._T == _NONE3 and owner_of(self) is None:
            return a.astype(float).reshape(-1, 3)
        return np.array([self._local(p) for p in a.reshape(-1, 3)]).reshape(-1, 3)

    def _lower_to_node(self) -> None:
        from .handle import _guard_edit

        _guard_edit(self)
        node = self.node
        node.verbs, node.points = self._lower()

    def _lower(self) -> tuple[np.ndarray, np.ndarray]:
        P = self._pts
        if len(P) == 0:
            return np.zeros(0, dtype=np.uint8), np.zeros(0)
        idx = np.arange(4, len(P), 4)
        cut = idx[~_equal_2d(P[idx - 1], P[idx], self.tolerance_for_point_equality)] if idx.size else idx
        bounds = [0, *cut.tolist(), len(P)]
        verbs, out = [], []
        for i1, i2 in zip(bounds[:-1], bounds[1:], strict=True):
            if i2 - i1 < 4:
                continue
            sub = P[i1:i2]
            m = len(sub) // 4
            quads = sub[: 4 * m].reshape(m, 4, 3)
            verbs.append([V.MoveTo] + [V.CubicTo] * m)
            out.append(sub[0:1, :2])
            out.append(quads[:, 1:, :2].reshape(-1, 2))
            if _equal_2d(sub[0:1], sub[-1:], self.tolerance_for_point_equality)[0]:
                verbs.append([V.Close])
        return (np.array([v for vs in verbs for v in vs], dtype=np.uint8),
                np.concatenate(out).reshape(-1) if out else np.zeros(0))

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

    # -- the primitives of placement ---------------------------------------------------
    def _carries(self) -> bool:  # the path's own points: a clip on the node does not change how many
        return len(self._pts) > 0

    def _has_own_points(self) -> bool:
        return len(self._pts) > 0

    def _point_groups(self, anchors: bool) -> list:
        if len(self._points) == 0:
            return []
        return [(self._anchor_array() if anchors else self._points, self._T)]

    # An item of a layout container (AD11): a shift offsets it from its slot, so it goes to
    # the node's translation and leaves the shape alone; a linear edit changes the room it
    # takes, so it goes into the points (the offset moving with it). A shift made before the
    # item joins the container is in its points already: what an item carries in is its
    # shape, and the layout absorbs it.
    def _in_layout(self) -> bool:
        p = self.node.parent
        return p is not None and p.KIND in (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer)

    def _fold_linear(self) -> None:
        """The node's constant linear part goes into the points; its translation stays."""
        if not _identity(self.node):
            self._pts = self._pts @ linear_of(self.node).T
            self.node.rotation, self.node.angle, self.node.scale = (0.0, 0.0, 0.0, 1.0), 0.0, (1.0, 1.0, 1.0)

    def _shift_own(self, v) -> None:
        if self._in_layout():
            self.node.translation = tuple(add(t, v[i]) for i, t in enumerate(self.node.translation))
            self._lower_to_node()
            return
        self._fold()
        if v.dtype != object and self._T == _NONE3:
            self._points = self._points.astype("float")
            self._points += v
            self._lower_to_node()
            return
        self._move_translation([add(self._T[i] if self._T[i] is not None else 0.0, v[i]) for i in range(3)])

    def _affine_own(self, func, L, about) -> None:
        if self._in_layout() and L is not None:
            self._fold_linear()
            self._pts = func(self._pts.astype(float))  # about the shape's own origin
            self.node.translation = tuple(affine_vector(L, list(self.node.translation), about))
            self._lower_to_node()
            return
        self._fold()
        if about.dtype != object and self._T == _NONE3:
            points = self._points - about
            points = func(points)
            points += about
            self._set_points(points)
            return
        if L is None:
            raise TypeError(f"{type(self).__name__}: a map that is not linear cannot move a path whose position "
                            "is an expression")
        self._points = func(self._points.copy())
        self._move_translation(affine_vector(L, [0.0 if c is None else c for c in self._T], about))

    def _move_translation(self, t) -> None:
        """Sets the translation, folding its constant components into the points."""
        from .handle import _guard_edit

        _guard_edit(self)
        T = []
        for i, v in enumerate(t):
            e, c = split_constant(v)
            if c != 0:
                self._pts[:, i] += c
            T.append(e)
        self._T = tuple(T)
        self._lower_to_node()

    def _own_depths(self) -> np.ndarray:
        return self._pts[:, 2]

    def _repeat_points(self, count: int) -> None:
        self._set_points(np.concatenate([self._points] * count))

    def _reverse_points(self) -> None:
        self._set_points(self._points[::-1])

    def _local_points(self, anchors: bool) -> np.ndarray:
        """The path's points in its node's own coordinates (what the engine draws under the
        node's world transform): its anchors, or every control point."""
        P = self._pts
        if not anchors or P.shape[0] <= 1:
            return P
        return np.array(list(zip(P[::4], P[3::4], strict=True))).reshape(-1, 3)

    def _anchor_array(self) -> np.ndarray:
        if self._points.shape[0] == 1:
            return self._points
        s, e = self._points[::4], self._points[3::4]
        return np.array(list(zip(s, e, strict=True))).reshape(-1, 3)

    # -- building points (Manim's names) ------------------------------------------------
    def set_anchors_and_handles(self, anchors1, handles1, handles2, anchors2) -> VMobject:
        assert len(anchors1) == len(handles1) == len(handles2) == len(anchors2)
        points = np.empty((4 * len(anchors1), 3))
        for index, array in enumerate([anchors1, handles1, handles2, anchors2]):
            points[index::4] = array
        return self._set_points(points)

    def start_new_path(self, point) -> VMobject:
        point = self._local(point)
        n_points = len(self._points)
        if n_points % 4 != 0:
            last_anchor = self._points[::4][-1]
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
        return self._append_points([self._points[-1], handle1, handle2, anchor])

    def add_quadratic_bezier_curve_to(self, handle, anchor) -> VMobject:
        handle, anchor = self._local(handle), self._local(anchor)
        self.throw_error_if_no_points()
        last = self._points[-1]
        return self._curve_to(2 / 3 * handle + 1 / 3 * last, 2 / 3 * handle + 1 / 3 * anchor, anchor)

    def add_line_to(self, point) -> VMobject:
        return self._line_to(self._local(point))

    def _line_to(self, point) -> VMobject:
        self.throw_error_if_no_points()
        last = self._points[-1]
        return self._curve_to(*(mm.interpolate(last, point, t) for t in np.linspace(0, 1, 4)[1:]))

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
        last_h2, last_a2 = self._points[-2:]
        last_tangent = last_a2 - last_h2
        handle1 = last_a2 + last_tangent
        if handle2 is None:
            to_anchor_vect = new_anchor - last_a2
            new_tangent = mm.rotate_vector(last_tangent, C.PI, axis=to_anchor_vect)
            handle2 = new_anchor - new_tangent
        return self._append_points([last_a2, handle1, handle2, new_anchor])

    def has_new_path_started(self) -> bool:
        return len(self._points) % 4 == 1

    def get_last_point(self):
        return self._world_point(self._points[-1])

    def is_closed(self) -> bool:
        return self.consider_points_equals(self._points[0], self._points[-1])

    def close_path(self) -> None:
        if not self.is_closed():
            self.add_line_to(self.get_subpaths()[-1][0])

    def add_points_as_corners(self, points) -> VMobject:
        self.throw_error_if_no_points()
        points = self._local_array(points)
        num_points = points.shape[0]
        if num_points == 0:
            return self
        start_corners = np.empty((num_points, 3))
        start_corners[0] = self._points[-1]
        start_corners[1:] = points[:-1]
        end_corners = points
        if self.has_new_path_started():
            self._points = self._points[:-1]
        new_points = np.empty((4 * start_corners.shape[0], 3))
        new_points[::4] = start_corners
        new_points[3::4] = end_corners
        for i, t in enumerate(np.linspace(0, 1, 4)):
            new_points[i::4] = mm.interpolate(start_corners, end_corners, t)
        return self._append_points(new_points)

    def set_points_as_corners(self, points) -> VMobject:
        points = self._local_array(points)
        return self.set_anchors_and_handles(*(mm.interpolate(points[:-1], points[1:], t) for t in np.linspace(0, 1, 4)))

    def set_points_smoothly(self, points) -> VMobject:
        self.set_points_as_corners(points)
        self.make_smooth()
        return self

    def _change_anchor_mode_own(self, mode: str) -> None:
        new = []
        for subpath in self._subpaths_local():
            anchors = np.append(subpath[::4], subpath[-1:], 0)
            if mode == "smooth":
                h1, h2 = mm.get_smooth_cubic_bezier_handle_points(anchors)
            else:
                a1, a2 = anchors[:-1], anchors[1:]
                h1 = mm.interpolate(a1, a2, 1.0 / 3)
                h2 = mm.interpolate(a1, a2, 2.0 / 3)
            new_subpath = np.array(subpath)
            new_subpath[1::4] = h1
            new_subpath[2::4] = h2
            new.append(new_subpath)
        self._set_points(np.concatenate(new) if new else np.zeros((0, 3)))

    def add_subpath(self, points) -> VMobject:
        assert len(points) % 4 == 0
        return self._append_points(self._local_array(points))

    def append_vectorized_mobject(self, vectorized_mobject: VMobject) -> None:
        if vectorized_mobject._T != self._T:
            raise TypeError("append_vectorized_mobject: the two paths are placed by different expressions")
        if self.has_new_path_started():
            self._points = self._points[:-1]
        if owner_of(self) is None and owner_of(vectorized_mobject) is None:
            self._append_points(vectorized_mobject._points)
        else:  # the other path where it is drawn, in this one's coordinates
            self._append_points(self._local_array(vectorized_mobject.points))

    def _scale_handles_own(self, factor: float) -> None:
        if len(self._points) < 4:
            return
        a1, h1, h2, a2 = [self._points[i::4] for i in range(4)]
        self.set_anchors_and_handles(a1, a1 + factor * (h1 - a1), a2 + factor * (h2 - a2), a2)

    # -- reading points (Manim's names) -------------------------------------------------
    def consider_points_equals(self, p0, p1) -> bool:
        return np.allclose(p0, p1, atol=self.tolerance_for_point_equality)

    def consider_points_equals_2d(self, p0, p1) -> bool:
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

    def _subpaths_local(self) -> list:
        return self.get_subpaths_from_points(self._points)

    def get_subpaths(self) -> list:
        return [self._world(s) for s in self._subpaths_local()]

    def get_nth_curve_points(self, n: int):
        assert n < self.get_num_curves()
        return self._world(self._points[4 * n:4 * (n + 1)])

    def get_nth_curve_function(self, n: int):
        return self._curve_function(n)

    def _scene_curves(self) -> tuple[np.ndarray, tuple]:
        """The control points on screen, as one representation every curve read shares:
        a constant n×3 array mapped through the owners above, and the translation whose
        components are expressions (`None` where they are not), which a length drops."""
        member_read(self)
        P = self._points
        if owner_of(self) is None:
            return P, self._T
        (a, off), = to_scene(self, [(P, self._T)])
        return a, off

    def _shown(self, p: np.ndarray, off: tuple):
        """A point of the constant scene curve, with the expression translation added."""
        return static(np.array(p, dtype=float)) if off == _NONE3 else point(list(_stack([(p.reshape(1, 3), off)])[0]))

    def _curve_function(self, n: int, curves=None):
        a, off = curves if curves is not None else self._scene_curves()
        f = mm.bezier(a[4 * n:4 * (n + 1)])
        if off == _NONE3:
            return f
        return lambda t: self._shown(np.asarray(f(t)), off)

    @staticmethod
    def _length_pieces(control_points: np.ndarray, sample_points: int | None) -> np.ndarray:
        curve = mm.bezier(control_points)
        points = np.array([curve(a) for a in np.linspace(0, 1, 10 if sample_points is None else sample_points)])
        return np.linalg.norm(points[1:] - points[:-1], axis=1)

    def get_nth_curve_length_pieces(self, n: int, sample_points: int | None = None) -> np.ndarray:
        return self._length_pieces(self._scene_curves()[0][4 * n:4 * (n + 1)], sample_points)

    def get_nth_curve_length(self, n: int, sample_points: int | None = None) -> float:
        return np.sum(self.get_nth_curve_length_pieces(n, sample_points=sample_points))

    def get_nth_curve_function_with_length(self, n: int, sample_points: int | None = None):
        curves = self._scene_curves()
        return (self._curve_function(n, curves),
                np.sum(self._length_pieces(curves[0][4 * n:4 * (n + 1)], sample_points)))

    def get_num_curves(self) -> int:
        return len(self._points) // 4

    def get_curve_functions(self):
        curves = self._scene_curves()
        for n in range(self.get_num_curves()):
            yield self._curve_function(n, curves)

    def get_curve_functions_with_lengths(self, sample_points: int | None = None):
        curves = self._scene_curves()
        for n in range(self.get_num_curves()):
            yield (self._curve_function(n, curves),
                   np.sum(self._length_pieces(curves[0][4 * n:4 * (n + 1)], sample_points)))

    def _curve_lengths(self, a: np.ndarray, sample_points: int | None = None) -> list:
        return [np.sum(self._length_pieces(a[4 * n:4 * (n + 1)], sample_points)) for n in range(len(a) // 4)]

    def point_from_proportion(self, alpha: float):
        if alpha < 0 or alpha > 1:
            raise ValueError(f"Alpha {alpha} not between 0 and 1.")
        self.throw_error_if_no_points()
        if alpha == 1:
            return self.get_last_point()
        a, off = self._scene_curves()
        lengths = self._curve_lengths(a)
        target_length = alpha * sum(lengths)
        current_length = 0
        for n, length in enumerate(lengths):
            if current_length + length >= target_length:
                residue = (target_length - current_length) / length if length != 0 else 0
                return self._shown(np.asarray(mm.bezier(a[4 * n:4 * (n + 1)])(residue)), off)
            current_length += length
        raise Exception("point_from_proportion found no curve")

    def proportion_from_point(self, point) -> float:
        self.throw_error_if_no_points()
        a, off = self._scene_curves()
        p = as_point(point, "proportion_from_point")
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
        return [self._world(self._points[i::4]) for i in range(4)]

    def get_start_anchors(self):
        return self._world(self._points[::4])

    def get_end_anchors(self):
        return self._world(self._points[3::4])

    def get_anchors(self):
        return self._world(self._anchor_array())

    def get_arc_length(self, sample_points_per_curve: int | None = None) -> float:
        return sum(self._curve_lengths(self._scene_curves()[0], sample_points_per_curve))

    def get_num_points(self) -> int:
        return len(self._points)

    def insert_n_curves(self, n: int) -> VMobject:
        new_path_point = self._points[-1] if self.has_new_path_started() else None
        new_points = self.insert_n_curves_to_point_list(n, self._points)
        if new_path_point is not None:
            new_points = np.concatenate([new_points, [new_path_point]])
        return self._set_points(new_points)

    def insert_n_curves_to_point_list(self, n: int, points) -> np.ndarray:
        if len(points) == 1:
            return np.repeat(points, 4 * n, 0)
        bezier_tuples = self.get_cubic_bezier_tuples_from_points(points)
        new_bezier_tuples = mm.bezier_remap(bezier_tuples, len(bezier_tuples) + n)
        return new_bezier_tuples.reshape(-1, 3)

    def _become_partial(self, vmobject: VMobject, a: float, b: float) -> VMobject:
        """Manim's `pointwise_become_partial`: the part of `vmobject` from proportion `a`
        to `b` of its curves. Internal: the public name is a Manim idiom (compat/)."""
        if a <= 0 and b >= 1:
            self._T = vmobject._T
            return self._set_points(vmobject._points)
        num_curves = vmobject.get_num_curves()
        if num_curves == 0:
            return self
        lower_index, lower_residue = mm.integer_interpolate(0, num_curves, a)
        upper_index, upper_residue = mm.integer_interpolate(0, num_curves, b)
        vp = vmobject._points.copy()
        if lower_index == upper_index:
            points = mm.partial_bezier_points(vp[4 * lower_index:4 * (lower_index + 1)], lower_residue, upper_residue)
        else:
            points = np.empty((4 * (upper_index - lower_index + 1), 3))
            points[:4] = mm.partial_bezier_points(vp[4 * lower_index:4 * (lower_index + 1)], lower_residue, 1)
            points[4:-4] = vp[4 * (lower_index + 1):4 * upper_index]
            points[-4:] = mm.partial_bezier_points(vp[4 * upper_index:4 * (upper_index + 1)], 0, upper_residue)
        self._T = vmobject._T
        return self._set_points(points)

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
        return mm.shoelace_direction(self._points[::4])

    def reverse_direction(self) -> VMobject:
        return self._set_points(self._points[::-1])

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
        return self._world_point(self._points[0])

    def set_location(self, new_loc) -> None:
        self.shift(as_point(new_loc, "set_location") - self.get_location())


__all__ = ["VMobject", "VectorizedPoint"]
