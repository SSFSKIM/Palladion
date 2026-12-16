"""Placement and reads: Manim's `place` and `read` families on a handle's points (C3 AD4, AD11; Z4).

Ported from `manim/mobject/mobject.py` of Manim CE 0.20.1 (MIT: the licences of
3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file), with Manim's names, parameters and
arithmetic, written on the four primitives each kind of handle supplies (`handle.py`).

Every read and edit is in scene coordinates (Z4): a handle's own point groups are
mapped up the chain of owners above it (`_scene_groups`; a carrier that gives a box,
`_base_box`, is read by the box's corners instead, `_placed_groups`), and an edit's vector and
about-point are mapped down it (`_shift_in`, `_affine_in`). Reads reduce points plus
translation: numbers when both are constants, expressions otherwise (AD3). Manim reduces two point sets (AD4): `get_critical_point` and what is
built on it (`get_center`, `move_to`, `next_to`, ...) take the anchors of a
`VMobject` family and every point of a plain `Group`'s; `length_over_dim` (`width`,
`height`, ...) takes every point of every family. A choice among values that may be
expressions (the farthest point, the widest cell) is made with expression
comparisons, so a read of reactive geometry stays an expression.
"""

from __future__ import annotations

from contextlib import contextmanager
from contextvars import ContextVar
from functools import reduce

import numpy as np

from palladion import expr as X
from palladion.theme import constants as C
from palladion.theme.default import current_theme

from palladion.ir.diagnostics import DiagnosticError

from . import manim_math as mm
from .frame import add, affine_vector, matmul3, mul
from .membership import member_read, owner_of, scene_affine, scene_linear, to_scene
from . import stepping as _stepping
from .stepping import CALL
from .values import (Lin, Vector, as_point, constant, fold, is_expr, lin_mid, lin_reduce, lin_sub, pack, point,
                     split_constant, static)

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())

# Set while a placement follows something at each instant: under `always`, or where what it
# places against varies (a `.live` view's box, a point that follows a value). There a handle
# whose own box follows a value (a number that follows one, `tex/numbers.py`) answers its own
# reads at each instant, as Manim's updater re-reads it each frame; a placement against what
# stands still reads that box as it stands now.
OWN_READS_LIVE: ContextVar = ContextVar("palladion_own_reads_live", default=False)


def _varies(target) -> bool:
    """Whether a target point (or one coordinate) holds an expression that varies."""
    comps = target.flat if isinstance(target, np.ndarray) else target if isinstance(target, (list, tuple)) else (target,)
    return any(is_expr(c) and is_expr(fold(c)) for c in comps)


@contextmanager
def _own_reads_against(target):
    """The receiver's own reads in a placement against `target`: at each instant where the
    target varies (`OWN_READS_LIVE`)."""
    if OWN_READS_LIVE.get() or not _varies(target):
        yield
        return
    token = OWN_READS_LIVE.set(True)
    try:
        yield
    finally:
        OWN_READS_LIVE.reset(token)


def plain_scale(scale):
    """Marks a `scale` that is the plain map of its handle's points about a point, and
    nothing else, when called as Manim's `put_start_and_end_on` calls it (a factor and an
    about-point): `animate.scales_plainly` answers from this mark. An override that does
    more (an arrow's keeps its tips' size) does not carry it."""
    scale.plain_scale = True
    return scale


class Placement:
    """Manim's reads and base edits, on the primitives of `handle.Mobject`."""

    # -- what reads reduce ---------------------------------------------------------------
    def _has_own_points(self) -> bool:
        return bool(self._carries() and any(len(a) for a, _ in self._point_groups(False)))

    def _geo_kids(self, skip: frozenset) -> tuple[list, frozenset]:
        """The geometry children a walk from here visits, less what `skip` names (the
        handles an owner the walk passed through draws through another, rigid owner),
        and the skip set for below."""
        skip = self._geo_skip(skip)
        return [c for c in self._geometry_children() if id(c) not in skip], skip

    def _geo_skip(self, skip: frozenset) -> frozenset:
        return skip

    def _geometry_family(self, skip: frozenset = frozenset()) -> list:
        kids, skip = self._geo_kids(skip)
        return mm.remove_list_redundancies([self] + [m for s in kids for m in s._geometry_family(skip)])

    def _carriers(self, reads: bool = False, anchors: bool = True) -> list:
        """The handles of the family whose own geometry an edit reaches, each once: one
        whose node a rigid owner in the selection draws (by settled node ancestry) moves
        with that owner and gets no edit of its own. With `reads`, those a placement read
        of `anchors` (or of every point) reduces (`_reads_own`): a handle that gives a box
        counts with no points of its own, and a grouping owner that gives one hides none
        of its members (only a rigid owner reads them through its own geometry)."""
        family = [m for m in self._geometry_family() if (m._reads_own(anchors) if reads else m._carries())]
        rigid = {id(m) for m in family if m._owns_members() and m.RIGID}
        if not rigid:
            return family

        def drawn_by_selected(m) -> bool:
            h = m
            while (o := owner_of(h)) is not None:
                if id(o) in rigid:
                    return True
                h = o
            return False

        return [m for m in family if not drawn_by_selected(m)]

    def _scene_groups(self, anchors: bool) -> list:
        """This handle's own point groups in scene coordinates, once its owners allow the
        read (`Owner._member_read`)."""
        member_read(self)
        return to_scene(self, self._point_groups(anchors))

    def _reads_own(self, anchors: bool = True) -> bool:
        """Whether placement reads reduce this handle's own geometry: a carrier
        (`_carries`), or a handle that gives a box (`_base_box`), whatever its points.
        Edits and the point counts (`get_num_points`) go by `_carries` alone."""
        return self._carries() or self._base_box("anchor" if anchors else "points") is not None

    def _placed_local_groups(self, anchors: bool) -> list:
        """What placement reads reduce for this handle in its own coordinates: where it
        gives a box (`_base_box`), the box's eight corners; else its point groups (a rigid
        owner's, its members' read the same way: `Owner._point_groups(placed=True)`)."""
        box = self._base_box("anchor" if anchors else "points")
        if box is None:
            return self._point_groups(anchors)
        lo, hi = (np.asarray(v, dtype=float) for v in box)
        return [(np.array([[(lo, hi)[i >> k & 1][k] for k in range(3)] for i in range(8)]), (None, None, None))]

    def _placed_groups(self, anchors: bool) -> list:
        """What placement reads reduce for this handle, in scene coordinates: its own point
        groups (`_scene_groups`), or, where it or what it draws gives a box, those groups
        read by the box (`_placed_local_groups`), mapped through the same chain."""
        if not self._gives_boxes():
            return self._scene_groups(anchors)
        member_read(self)
        return to_scene(self, self._placed_local_groups(anchors))

    def _gives_boxes(self) -> bool:
        """Whether a placement read of this handle's own geometry consults a box: it gives
        one, or it is a rigid owner one of whose drawn members does. A view reads its own
        way (`.live` the engine's box) and never does."""
        return self._base_box("points") is not None or self._base_box("anchor") is not None

    def _boundary_groups(self, carriers: list | None = None) -> list:
        if self._BOUNDARY_ANCHORS:  # a VMobject: the anchors of its family
            return [g for m in (self._carriers(reads=True) if carriers is None else carriers)
                    for g in m._placed_groups(True)]
        return self._all_groups()

    def _all_groups(self, skip: frozenset = frozenset()) -> list:
        """Manim's `get_all_points`: own points, then each submobject's, a member reached
        twice counted twice (as `get_merged_array` counts it)."""
        own = self._placed_groups(False) if self._reads_own(False) else []
        kids, skip = self._geo_kids(skip)
        return own + [g for s in kids for g in s._all_groups(skip)]

    def _refuse_point_reads(self) -> None:
        """Raises the message of the first handle this read reaches that gives a box and
        refuses to hand its points out (`_refuses_point_reads`): through the family and,
        under a rigid owner, what it draws."""
        from .membership import held

        seen, stack = set(), [self]
        while stack:
            h = stack.pop()
            if id(h) in seen:
                continue
            seen.add(id(h))
            if h._base_box("points") is not None or h._base_box("anchor") is not None:
                msg = h._refuses_point_reads()
                if msg is not None:
                    raise TypeError(msg)
            stack.extend(h._geometry_children())
            if h._owns_members():
                stack.extend(held(h))

    def get_points_defining_boundary(self) -> np.ndarray:
        self._refuse_point_reads()
        return _stack(self._boundary_groups())

    def get_all_points(self) -> np.ndarray:
        self._refuse_point_reads()
        return _stack(self._all_groups())

    def get_num_points(self) -> int:
        return sum(len(a) for a, _ in self._point_groups(False)) if self._carries() else 0

    def has_points(self) -> bool:
        return self.get_num_points() > 0

    def has_no_points(self) -> bool:
        return not self.has_points()

    def _own_points(self) -> np.ndarray:
        return _stack(self._placed_groups(False) if self._reads_own(False) else [])

    def throw_error_if_no_points(self) -> None:
        if self.has_no_points():
            raise Exception(f"Cannot call Mobject.{_caller()} for a Mobject with no points")

    # -- reads (the `read` family) -------------------------------------------------------
    def _view_boxes(self) -> tuple[list | None, list | None]:
        """Where this handle is not a view but its family holds views (`VGroup(a.live,
        b.live)`): each carrier's box, `(lo, hi)` per dimension, a view's as it reads it
        (the engine's box of its node) and another's from its points, so the boundary
        reads combine the members' boxes as Manim's group does and as `VGroup(a,
        b).live` reads them; with the carriers walked (None for a view). The boxes are
        None where no member is a view (the points are read)."""
        from .handle import is_view

        if _IN_CALL and (call := CALL.get()) is not None:  # a baked call: each carrier's box as the call has it
            return call.boxes(self, "anchor" if self._BOUNDARY_ANCHORS else "points"), None
        if is_view(self):
            return None, None
        anchors = bool(self._BOUNDARY_ANCHORS)
        carriers = self._carriers(reads=True, anchors=anchors)
        if not any(is_view(m) for m in carriers):
            return None, carriers
        out = []
        for m in carriers:
            if is_view(m):
                out.append(m._box("anchor" if anchors else "points"))
                continue
            groups = [g for g in m._placed_groups(anchors) if len(g[0])]
            if groups:
                out.append(([lin_reduce([_end(a, off, d, True) for a, off in groups], True) for d in range(3)],
                            [lin_reduce([_end(a, off, d, False) for a, off in groups], False) for d in range(3)]))
        return out, carriers

    def get_extremum_along_dim(self, points=None, dim: int = 0, key: float = 0):
        boxes, carriers = self._view_boxes() if points is None else (None, None)
        if boxes is not None:
            return _box_extremum(boxes, dim, key).value()
        groups = self._boundary_groups(carriers) if points is None else [(_point_rows(points), (None,) * 3)]
        return _extremum(groups, dim, key).value()

    def get_critical_point(self, direction):
        direction = _direction(direction)
        boxes, carriers = self._view_boxes()
        if boxes is not None:
            return point([_box_extremum(boxes, d, direction[d]).value() for d in range(3)]) if boxes \
                else np.zeros(3)
        groups = [g for g in self._boundary_groups(carriers) if len(g[0])]
        if not groups:
            return np.zeros(3)
        return point([_extremum(groups, d, direction[d]).value() for d in range(3)])

    def get_edge_center(self, direction):
        return self.get_critical_point(direction)

    def get_corner(self, direction):
        return self.get_critical_point(direction)

    def get_center(self):
        return self.get_critical_point(np.zeros(3))

    def get_bounding_box(self):
        """OpenGL Mobject's: the lower-left, middle and upper-right corners of what
        placement reduces, as a 3×3 array (zeros with no points)."""
        return pack([self.get_critical_point(d) for d in ((-1, -1, -1), (0, 0, 0), (1, 1, 1))])

    def get_center_of_mass(self):
        self._refuse_point_reads()
        groups = [g for g in self._all_groups() if len(g[0])]
        n = sum(len(a) for a, _ in groups)
        if all(all(e is None for e in off) for _, off in groups) and all(a.dtype != object for a, _ in groups):
            return np.apply_along_axis(np.mean, 0, _stack(groups))
        # Expressions among the points or the translations: the mean as a sum and a division.
        return point([fold(reduce(add, [add(reduce(add, list(a[:, d]), 0.0),
                                            0.0 if off[d] is None else mul(len(a), off[d])) for a, off in groups],
                                  0.0) / n) for d in range(3)])

    def get_boundary_point(self, direction):
        """Manim's: the first of the boundary points farthest along `direction`. Points
        that share a translation are chosen among by their numbers; between groups
        moved by different expressions the choice is an expression (`where`)."""
        direction = _direction(direction)
        self._refuse_point_reads()
        groups = [g for g in self._boundary_groups() if len(g[0])]
        if not groups:  # Manim's argmax over no points raises
            raise ValueError(f"{type(self).__name__}.get_boundary_point: attempt to get argmax of an empty sequence "
                             "(it has no points, so no point is farthest along the direction)")
        dirs: dict[tuple, object] = {}
        best = best_score = None
        for a, off in groups:
            k = tuple(id(e) for e in off)
            if k not in dirs:
                terms = [off[d] * direction[d] for d in range(3) if off[d] is not None and direction[d] != 0]
                dirs[k] = reduce(lambda x, y: x + y, terms) if terms else None
            if a.dtype == object:  # control points that are expressions: each row a candidate, in order
                rows = [(i, _lin(reduce(add, [mul(a[i][d], direction[d]) for d in range(3)], 0.0)))
                        for i in range(len(a))]
            else:
                dots = np.dot(a, direction)
                i = int(np.argmax(dots))
                rows = [(i, Lin(float(dots[i])))]
            for i, dot in rows:
                score = Lin(dot.c, dirs[k] if dot.e is None else (dot.e if dirs[k] is None else dot.e + dirs[k]))
                cand = [a[i][d] if off[d] is None else fold(off[d] + a[i][d]) for d in range(3)]
                if best is None:
                    best, best_score = cand, score
                    continue
                if score.e is best_score.e:
                    if score.c > best_score.c:
                        best, best_score = cand, score
                    continue
                take = score.value() > best_score.value()
                best = [fold(X.where(take, cand[d], best[d])) for d in range(3)]
                best_score = Lin.of(X.where(take, score.value(), best_score.value()))
        return point(best)

    def get_midpoint(self):
        return self.point_from_proportion(0.5)

    def get_top(self):
        return self.get_edge_center(C.UP)

    def get_bottom(self):
        return self.get_edge_center(C.DOWN)

    def get_right(self):
        return self.get_edge_center(C.RIGHT)

    def get_left(self):
        return self.get_edge_center(C.LEFT)

    def get_zenith(self):
        return self.get_edge_center(C.OUT)

    def get_nadir(self):
        return self.get_edge_center(C.IN)

    def _reduce_across_dimension(self, take_min: bool, dim: int, skip: frozenset = frozenset()) -> Lin | None:
        """Manim's `reduce_across_dimension`: a leaf with no points contributes 0. A
        branch left with nothing only because the walk skipped what it held (another,
        rigid owner draws it) is absent (`None`), not an empty leaf."""
        own = [g for g in (self._placed_groups(False) if self._reads_own(False) else []) if len(g[0])]
        kids, skip = self._geo_kids(skip)
        if not own and not self._geometry_children():
            return Lin(0.0)
        rv = lin_reduce([_end(a, off, dim, take_min) for a, off in own], take_min) if own else None
        for k in kids:
            v = k._reduce_across_dimension(take_min, dim, skip)
            if v is not None:
                rv = v if rv is None else lin_reduce([v, rv], take_min)
        return rv

    def _reduced(self, take_min: bool, dim: int) -> Lin:
        if _IN_CALL and (call := CALL.get()) is not None:
            return call.reduced(self, take_min, dim)
        v = self._reduce_across_dimension(take_min, dim)
        return Lin(0.0) if v is None else v

    def reduce_across_dimension(self, reduce_func, dim: int):
        if reduce_func not in (min, max, np.min, np.max):
            raise TypeError("reduce_across_dimension takes min or max")
        return self._reduced(reduce_func in (min, np.min), dim).value()

    def length_over_dim(self, dim: int):
        return lin_sub(self._reduced(False, dim), self._reduced(True, dim)).value()

    @property
    def width(self):
        return self.length_over_dim(0)

    @width.setter
    def width(self, value) -> None:
        self.scale_to_fit_width(value)

    @property
    def height(self):
        return self.length_over_dim(1)

    @height.setter
    def height(self, value) -> None:
        self.scale_to_fit_height(value)

    @property
    def depth(self):
        return self.length_over_dim(2)

    @depth.setter
    def depth(self, value) -> None:
        self.scale_to_fit_depth(value)

    # Manim reaches these through `__getattr__` (a get_/set_ prefix on a property).
    def get_width(self):
        return self.width

    def get_height(self):
        return self.height

    def get_depth(self):
        return self.depth

    def set_width(self, value) -> Placement:
        self.width = value
        return self

    def set_height(self, value) -> Placement:
        self.height = value
        return self

    def set_depth(self, value) -> Placement:
        self.depth = value
        return self

    def get_coord(self, dim: int, direction=C.ORIGIN):
        return self.get_extremum_along_dim(dim=dim, key=_direction(direction)[dim])

    def get_x(self, direction=C.ORIGIN):
        return self.get_coord(0, direction)

    def get_y(self, direction=C.ORIGIN):
        return self.get_coord(1, direction)

    def get_z(self, direction=C.ORIGIN):
        return self.get_coord(2, direction)

    def get_start(self):
        self._refuse_point_reads()
        self.throw_error_if_no_points()
        return _row(self._scene_groups(False), 0)

    def get_end(self):
        self._refuse_point_reads()
        self.throw_error_if_no_points()
        return _row(self._scene_groups(False), -1)

    def get_start_and_end(self):
        return self.get_start(), self.get_end()

    def point_from_proportion(self, alpha):
        raise NotImplementedError("Please override in a child class.")

    def proportion_from_point(self, point):
        raise NotImplementedError("Please override in a child class.")

    # -- base edits (the `place` family) -------------------------------------------------
    def shift(self, *vectors) -> Placement:
        call = CALL.get() if _IN_CALL else None
        if call is None:
            _guard_family(self)
        total = reduce(lambda a, b: a + b, [as_point(v, "shift") for v in vectors])
        from .typeset import refuse_bent_glyph_edit

        carriers = self._carriers()
        for m in carriers:
            refuse_bent_glyph_edit(m)  # each before any moves
        for m in carriers:
            if call is not None:  # journalled in the scene's coordinates, once per carrier
                call.shift(m, total)
            else:
                m._shift_own(m._shift_in(total))
        return self

    def _shift_in(self, v):
        """A vector in scene coordinates, in this handle's own (through the inverse of the
        chain's linear part)."""
        A = scene_linear(self)
        return v if A is None else point(affine_vector(np.linalg.inv(A), v, np.zeros(3)))

    def _affine_in(self, func, L, about):
        """An edit about a point, in scene coordinates, as the edit of this handle's own
        points: `L` conjugated by the chain's linear part `A`, `about` through its inverse
        affine map, and `func` applied where the points are drawn."""
        chain = scene_affine(self)
        if chain is None:
            return func, L, about
        A, b = chain
        Ai = np.linalg.inv(A)
        local_about = point(affine_vector(Ai, [add(about[i], -b[i]) for i in range(3)], np.zeros(3)))
        local_func = (lambda points: func(points @ A.T) @ Ai.T)
        return local_func, (None if L is None else matmul3(matmul3(Ai, L), A)), local_about

    def apply_points_function_about_point(self, func, about_point=None, about_edge=None, *, linear=None):
        """Applies `func` (of an n×3 array of points) about a point to the family's points.
        `linear` is its constant 3×3 linear part, which carries an expression translation."""
        call = CALL.get() if _IN_CALL else None
        if call is None:
            _guard_family(self)
        if about_point is None:
            if about_edge is None:
                about_edge = C.ORIGIN
            about_point = self.get_critical_point(about_edge)
        about = as_point(about_point, "about_point")
        about = about.copy() if about.dtype != object else about
        L = None if linear is None else np.asarray(linear)
        if L is not None and L.dtype != object:
            L = L.astype(float)
        from .typeset import refuse_bent_glyph_edit

        carriers = self._carriers()
        for m in carriers:
            refuse_bent_glyph_edit(m)  # each before any moves
        for m in carriers:
            if call is not None:  # journalled in the scene's coordinates, once per carrier
                call.affine(m, func, L, about)
            else:
                m._affine_own(*m._affine_in(func, L, about))
        return self

    @plain_scale
    def scale(self, scale_factor, *, about_point=None, about_edge=None) -> Placement:
        k = _linear_factor(self, scale_factor, "scale", centred=_about_centre(about_point, about_edge))
        L = k * np.identity(3) if not is_expr(k) else np.diag(np.array([k, k, k], dtype=object))
        return self.apply_points_function_about_point(lambda points: k * points, about_point, about_edge, linear=L)

    def rotate_about_origin(self, angle, axis=C.OUT) -> Placement:
        return self.rotate(angle, axis, about_point=C.ORIGIN)

    def rotate(self, angle, axis=C.OUT, *, about_point=None, about_edge=None) -> Placement:
        turn = _turn_by_expression(angle)
        if turn is not None:  # an expression path turned by Manim's rotation matrix, its entries expressions
            _expression_carriers(self, "rotate", turn)
            rot_matrix = _expression_rotation(turn, _direction(axis))
            return self.apply_points_function_about_point(lambda points: np.dot(points, rot_matrix.T), about_point,
                                                          about_edge, linear=rot_matrix)
        a, axis_ = _linear_number(angle, "rotate"), _direction(axis)
        rot_matrix = mm.rotation_matrix(a, axis_)
        call = CALL.get() if _IN_CALL else None
        if call is None:
            return self.apply_points_function_about_point(lambda points: np.dot(points, rot_matrix.T), about_point,
                                                          about_edge, linear=rot_matrix)
        if abs(axis_[0]) > 1e-9 or abs(axis_[1]) > 1e-9 or axis_[2] == 0:  # the journal turns about OUT
            call.refuse_edit(self, "the turn out of the plane")
        call.turning.append(a if axis_[2] > 0 else -a)  # the signed angle, as `.animate`'s record keeps it
        try:
            return self.apply_points_function_about_point(lambda points: np.dot(points, rot_matrix.T), about_point,
                                                          about_edge, linear=rot_matrix)
        finally:
            call.turning.pop()

    def flip(self, axis=C.UP, *, about_point=None, about_edge=None) -> Placement:
        return self.rotate(C.TAU / 2, axis, about_point=about_point, about_edge=about_edge)

    def stretch(self, factor, dim: int, *, about_point=None, about_edge=None) -> Placement:
        f = _linear_factor(self, factor, "stretch")

        def func(points):
            points[:, dim] *= f
            return points

        L = np.identity(3) if not is_expr(f) else np.identity(3).astype(object)
        L[dim, dim] = f
        return self.apply_points_function_about_point(func, about_point, about_edge, linear=L)

    def apply_matrix(self, matrix, *, about_point=None, about_edge=None) -> Placement:
        if about_point is None and about_edge is None:
            about_point = C.ORIGIN
        full_matrix = np.identity(3)
        matrix = np.array(matrix)
        if matrix.dtype == object:
            matrix = np.vectorize(fold, otypes=[object])(matrix)
            if any(is_expr(v) for v in matrix.reshape(-1)):
                _expression_carriers(self, "apply_matrix", "a matrix of expressions",
                                     [v for v in matrix.reshape(-1) if is_expr(v)])
                full_matrix = full_matrix.astype(object)
            else:
                matrix = matrix.astype(float)
        full_matrix[: matrix.shape[0], : matrix.shape[1]] = matrix
        return self.apply_points_function_about_point(lambda points: np.dot(points, full_matrix.T), about_point,
                                                      about_edge, linear=full_matrix)

    def stretch_about_point(self, factor, dim: int, point) -> Placement:
        return self.stretch(factor, dim, about_point=point)

    def center(self) -> Placement:
        self.shift(-self.get_center())
        return self

    def align_on_border(self, direction, buff=C.DEFAULT_MOBJECT_TO_EDGE_BUFFER) -> Placement:
        theme = current_theme()
        direction = _direction(direction)
        target_point = np.sign(direction) * (theme.frame_x_radius, theme.frame_y_radius, 0)
        point_to_align = self.get_critical_point(direction)
        shift_val = target_point - point_to_align - buff * np.array(direction)
        shift_val = shift_val * abs(np.sign(direction))
        self.shift(shift_val)
        return self

    def to_corner(self, corner=C.DL, buff=C.DEFAULT_MOBJECT_TO_EDGE_BUFFER) -> Placement:
        return self.align_on_border(corner, buff)

    def to_edge(self, edge=C.LEFT, buff=C.DEFAULT_MOBJECT_TO_EDGE_BUFFER) -> Placement:
        return self.align_on_border(edge, buff)

    def next_to(self, mobject_or_point, direction=C.RIGHT, buff=C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER,
                aligned_edge=C.ORIGIN, submobject_to_align=None, index_of_submobject_to_align=None,
                coor_mask=np.array([1, 1, 1])) -> Placement:
        np_direction = _direction(direction)
        np_aligned_edge = _direction(aligned_edge)
        if isinstance(mobject_or_point, Placement):
            mob = mobject_or_point
            target_aligner = mob[index_of_submobject_to_align] if index_of_submobject_to_align is not None else mob
            target_point = target_aligner.get_critical_point(np_aligned_edge + np_direction)
        else:
            target_point = as_point(mobject_or_point, "next_to")
        if submobject_to_align is not None:
            aligner = submobject_to_align
        elif index_of_submobject_to_align is not None:
            aligner = self[index_of_submobject_to_align]
        else:
            aligner = self
        with _own_reads_against(target_point):
            point_to_align = aligner.get_critical_point(np_aligned_edge - np_direction)
        # Componentwise, so an expression buff adds nothing along a direction or mask of 0 (no depth from a
        # horizontal move): `mul` keeps 0 * x = 0
        d, mask = target_point - point_to_align, np.broadcast_to(np.asarray(coor_mask), (3,))  # as numpy broadcasts
        self.shift(point([mul(add(d[i], mul(np_direction[i], buff)), mask[i]) for i in range(3)]))
        return self

    def rescale_to_fit(self, length, dim: int, stretch: bool = False, **kwargs) -> Placement:
        old_length = fold(self.length_over_dim(dim))
        if not is_expr(old_length):
            if old_length == 0:  # Manim leaves a shape of no extent as it is
                return self
            factor = length / old_length
        else:  # the extent is known when it is read (an earlier clip may have collapsed it): the same rule there
            empty = X.eq(old_length, 0.0)
            factor = X.where(empty, 1.0, length / X.where(empty, 1.0, old_length))
        if stretch:
            self.stretch(factor, dim, **kwargs)
        else:
            self.scale(factor, **kwargs)
        return self

    def scale_to_fit_width(self, width, **kwargs) -> Placement:
        return self.rescale_to_fit(width, 0, stretch=False, **kwargs)

    def stretch_to_fit_width(self, width, **kwargs) -> Placement:
        return self.rescale_to_fit(width, 0, stretch=True, **kwargs)

    def scale_to_fit_height(self, height, **kwargs) -> Placement:
        return self.rescale_to_fit(height, 1, stretch=False, **kwargs)

    def stretch_to_fit_height(self, height, **kwargs) -> Placement:
        return self.rescale_to_fit(height, 1, stretch=True, **kwargs)

    def scale_to_fit_depth(self, depth, **kwargs) -> Placement:
        return self.rescale_to_fit(depth, 2, stretch=False, **kwargs)

    def stretch_to_fit_depth(self, depth, **kwargs) -> Placement:
        return self.rescale_to_fit(depth, 2, stretch=True, **kwargs)

    def set_coord(self, value, dim: int, direction=C.ORIGIN) -> Placement:
        with _own_reads_against(value if dim != 2 else None):  # a number's box is planar: its depth reads nothing live
            curr = self.get_coord(dim, direction)
        shift_vect = [0.0, 0.0, 0.0]
        shift_vect[dim] = fold(value - curr)
        self.shift(point(shift_vect))
        return self

    def set_x(self, x, direction=C.ORIGIN) -> Placement:
        return self.set_coord(x, 0, direction)

    def set_y(self, y, direction=C.ORIGIN) -> Placement:
        return self.set_coord(y, 1, direction)

    def set_z(self, z, direction=C.ORIGIN) -> Placement:
        return self.set_coord(z, 2, direction)

    def space_out_submobjects(self, factor: float = 1.5, **kwargs) -> Placement:
        self.scale(factor, **kwargs)
        for s in self._submobjects:
            s.scale(1.0 / factor)
        return self

    def move_to(self, point_or_mobject, aligned_edge=C.ORIGIN, coor_mask=np.array([1, 1, 1])) -> Placement:
        aligned_edge = _direction(aligned_edge)
        if isinstance(point_or_mobject, Placement):
            target = point_or_mobject.get_critical_point(aligned_edge)
        else:
            target = as_point(point_or_mobject, "move_to")
        with _own_reads_against(target):
            point_to_align = self.get_critical_point(aligned_edge)
        self.shift((target - point_to_align) * np.asarray(coor_mask))
        return self

    def replace(self, mobject, dim_to_match: int = 0, stretch: bool = False) -> Placement:
        boxed = mobject._base_box("points") is not None or mobject._base_box("anchor") is not None
        if not boxed and not mobject.get_num_points() and not mobject._submobjects:
            raise Warning("Attempting to replace mobject with no points")
        if stretch:
            self.stretch_to_fit_width(mobject.width)
            self.stretch_to_fit_height(mobject.height)
        else:
            self.rescale_to_fit(mobject.length_over_dim(dim_to_match), dim_to_match, stretch=False)
        self.shift(mobject.get_center() - self.get_center())
        return self

    def surround(self, mobject, dim_to_match: int = 0, stretch: bool = False, buff=C.MED_SMALL_BUFF) -> Placement:
        self.replace(mobject, dim_to_match, stretch)
        length = mobject.length_over_dim(dim_to_match)
        self.scale((length + buff) / length)
        return self

    def put_start_and_end_on(self, start, end) -> Placement:
        from .handle import is_view

        if is_view(self):  # under `.animate` (a subclass delegating here): the view's own form
            return self._kernel_put_start_and_end_on(start, end)
        for m in self._carriers():  # every operand checked before the first of its edits writes
            check = getattr(m, "_refuse_captured_operands", None)
            if check is not None:
                check(as_point(start, "start"), as_point(end, "end"))
        curr_start, curr_end = self.get_start_and_end()
        ends = [as_point(curr_start, "put_start_and_end_on"), as_point(curr_end, "put_start_and_end_on"),
                as_point(start, "start"), as_point(end, "end")]  # a number stays one; an Expr makes a Vector
        if any(is_expr(c) for p in ends for c in p):
            return self._put_start_and_end_on_expressions(*ends)
        curr_start, curr_end, start, end = (np.asarray(p, dtype=float) for p in ends)
        curr_vect = curr_end - curr_start
        if np.all(curr_vect == 0):
            raise ValueError("put_start_and_end_on: the start and the end coincide, so there is no direction "
                             "to turn (Manim collapses the points to the start)")
        target_vect = _numbers(end - start, "put_start_and_end_on")
        axis = (mm.normalize(np.cross(curr_vect, target_vect))
                if np.linalg.norm(np.cross(curr_vect, target_vect)) != 0 else C.OUT)
        self.scale(np.linalg.norm(target_vect) / np.linalg.norm(curr_vect), about_point=curr_start)
        self.rotate(mm.angle_between_vectors(curr_vect, target_vect), about_point=curr_start, axis=axis)
        self.shift(start - curr_start)
        return self

    def _put_start_and_end_on_expressions(self, curr_start, curr_end, start, end) -> Placement:
        """Manim's scale about the start, turn and shift, where an end or the path is an
        expression (an expression path, AD6): in the plane, the scale and turn that take
        the current vector `c` to the target `t` are one linear map, the complex product
        by `t / c`, whose entries are expressions, and Manim's uniform scale `|t| / |c|`
        along z. A vector off the plane would turn about an axis that varies, and is
        refused."""
        c = [_sub(curr_end[d], curr_start[d]) for d in range(3)]
        t = [_sub(end[d], start[d]) for d in range(3)]
        if any(is_expr(v) or v != 0 for v in (c[2], t[2])):
            raise TypeError("put_start_and_end_on: an end that is an expression is placed in the plane of the screen "
                            "(the turn about an axis that varies has no linear form); give the start and the end "
                            "the same z as the path's")
        cc = add(mul(c[0], c[0]), mul(c[1], c[1]))
        if not is_expr(cc) and cc == 0:
            raise ValueError("put_start_and_end_on: the start and the end coincide, so there is no direction "
                             "to turn (Manim collapses the points to the start)")
        tt = add(mul(t[0], t[0]), mul(t[1], t[1]))
        # Where the path's own vector is 0 (a varying length reaching 0) Manim returns early,
        # a branch a varying length cannot take: the scale is 1 there, and the turn the identity.
        k = _unit_part(_sqrt(tt), _sqrt(cc), 1.0)
        # The turn's cosine and sine, (t · c, t × c) / (|t| |c|): where t is 0 the scale has
        # collapsed the path and any turn leaves it so (the identity, never 0 / 0).
        norm = _sqrt(mul(tt, cc))
        cos, sin = (_unit_part(v, norm, fallback) for v, fallback in (
            (add(mul(t[0], c[0]), mul(t[1], c[1])), 1.0), (add(mul(t[1], c[0]), mul(-1.0, mul(t[0], c[1]))), 0.0)))
        self.scale(k, about_point=curr_start)  # the class's own scale, as Manim's (an arrow keeps its tips)
        self.apply_matrix(np.array([[cos, mul(-1.0, sin), 0.0], [sin, cos, 0.0], [0.0, 0.0, 1.0]], dtype=object),
                          about_point=curr_start)
        self.shift(start - curr_start)
        return self

    def match_dim_size(self, mobject, dim: int, **kwargs) -> Placement:
        return self.rescale_to_fit(mobject.length_over_dim(dim), dim, **kwargs)

    def match_width(self, mobject, **kwargs) -> Placement:
        return self.match_dim_size(mobject, 0, **kwargs)

    def match_height(self, mobject, **kwargs) -> Placement:
        return self.match_dim_size(mobject, 1, **kwargs)

    def match_depth(self, mobject, **kwargs) -> Placement:
        return self.match_dim_size(mobject, 2, **kwargs)

    def match_coord(self, mobject, dim: int, direction=C.ORIGIN) -> Placement:
        return self.set_coord(mobject.get_coord(dim, direction), dim=dim, direction=direction)

    def match_x(self, mobject, direction=C.ORIGIN) -> Placement:
        return self.match_coord(mobject, 0, direction)

    def match_y(self, mobject, direction=C.ORIGIN) -> Placement:
        return self.match_coord(mobject, 1, direction)

    def match_z(self, mobject, direction=C.ORIGIN) -> Placement:
        return self.match_coord(mobject, 2, direction)

    def align_to(self, mobject_or_point, direction=C.ORIGIN) -> Placement:
        direction = _direction(direction)
        if isinstance(mobject_or_point, Placement):
            p = mobject_or_point.get_critical_point(direction)
        else:
            p = as_point(mobject_or_point, "align_to")
        for dim in range(3):
            if direction[dim] != 0:
                self.set_coord(p[dim], dim, direction)
        return self

    def arrange(self, direction=C.RIGHT, buff=C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER, center: bool = True,
                **kwargs) -> Placement:
        for m1, m2 in zip(self._submobjects[:-1], self._submobjects[1:], strict=True):
            m2.next_to(m1, direction, buff, **kwargs)
        if center:
            self.center()
        return self

    def arrange_in_grid(self, rows=None, cols=None, buff=C.MED_SMALL_BUFF, cell_alignment=C.ORIGIN,
                        row_alignments=None, col_alignments=None, row_heights=None, col_widths=None,
                        flow_order: str = "rd", **kwargs) -> Placement:
        mobs = list(self._submobjects)
        start_pos = self.get_center()
        cell_alignment = _direction(cell_alignment)

        def init_size(num, alignments, sizes):
            if num is not None:
                return num
            if alignments is not None:
                return len(alignments)
            if sizes is not None:
                return len(sizes)
            return None

        cols = init_size(cols, col_alignments, col_widths)
        rows = init_size(rows, row_alignments, row_heights)
        if rows is None and cols is None:
            cols = int(np.ceil(np.sqrt(len(mobs))))
        if rows is None:
            rows = int(np.ceil(len(mobs) / cols))
        if cols is None:
            cols = int(np.ceil(len(mobs) / rows))
        if rows * cols < len(mobs):
            raise ValueError("Too few rows and columns to fit all submobjetcs.")
        buff_x, buff_y = buff if isinstance(buff, tuple) else (buff, buff)

        def init_alignments(alignments, num, mapping, name, dir_):
            if alignments is None:
                return [cell_alignment * dir_] * num
            if len(alignments) != num:
                raise ValueError(f"{name}_alignments has a mismatching size.")
            return [mapping[a] for a in alignments]

        row_alignments = init_alignments(row_alignments, rows, {"u": C.UP, "c": C.ORIGIN, "d": C.DOWN}, "row", C.RIGHT)
        col_alignments = init_alignments(col_alignments, cols, {"l": C.LEFT, "c": C.ORIGIN, "r": C.RIGHT}, "col",
                                         C.UP)
        mapper = {
            "dr": lambda r, c: (rows - r - 1) + c * rows,
            "dl": lambda r, c: (rows - r - 1) + (cols - c - 1) * rows,
            "ur": lambda r, c: r + c * rows,
            "ul": lambda r, c: r + (cols - c - 1) * rows,
            "rd": lambda r, c: (rows - r - 1) * cols + c,
            "ld": lambda r, c: (rows - r - 1) * cols + (cols - c - 1),
            "ru": lambda r, c: r * cols + c,
            "lu": lambda r, c: r * cols + (cols - c - 1),
        }
        if flow_order not in mapper:
            raise ValueError('flow_order must be one of the following values: "dr", "rd", "ld" "dl", "ru", "ur", '
                             '"lu", "ul".')
        order = mapper[flow_order]
        row_alignments = row_alignments[::-1]
        row_heights = None if row_heights is None else list(row_heights)[::-1]
        placeholder = _EMPTY
        mobs.extend([placeholder] * (rows * cols - len(mobs)))
        grid = [[mobs[order(r, c)] for c in range(cols)] for r in range(rows)]
        measured_heights = [_largest([_size(grid[r][c], 1) for c in range(cols)]) for r in range(rows)]
        measured_widths = [_largest([_size(grid[r][c], 0) for r in range(rows)]) for c in range(cols)]

        def init_sizes(sizes, num, measures, name):
            if sizes is None:
                sizes = [None] * num
            if len(sizes) != num:
                raise ValueError(f"{name} has a mismatching size.")
            return [sizes[i] if sizes[i] is not None else measures[i] for i in range(num)]

        heights = init_sizes(row_heights, rows, measured_heights, "row_heights")
        widths = init_sizes(col_widths, cols, measured_widths, "col_widths")
        x, y = 0, 0
        for r in range(rows):
            x = 0
            for c in range(cols):
                if grid[r][c] is not placeholder:
                    alignment = row_alignments[r] + col_alignments[c]
                    # Manim moves the cell to a Line from the cell's corner to the opposite one:
                    # its critical points are those of the two corners.
                    corners = [(x, y, 0.0), (fold(x + widths[c]), fold(y + heights[r]), 0.0)]
                    target = point([_extremum_of([_lin(p[d]) for p in corners], alignment[d]).value()
                                    for d in range(3)])
                    grid[r][c].move_to(target, alignment)
                x = fold(x + fold(widths[c] + buff_x))
            y = fold(y + fold(heights[r] + buff_y))
        self.move_to(start_pos)
        return self

    def _path_members(self, what: str) -> list:
        """The family's members with points, for an edit of their control points: each
        must be a path. One whose outlines the build draws (a typeset node, a wrapped
        node) is refused before any member changes: that edit is not available yet."""
        _guard_family(self)
        members = self.family_members_with_points()
        for m in members:
            if not getattr(m, "_PATH", False):
                raise NotImplementedError(f"{what} would edit the outlines of {m!r}, which the build draws: that is "
                                          "not available yet (the engine's warp, C3 AD8, will carry it)")
        return members

    def _warp_members(self, what: str) -> tuple[list, list]:
        """The family's members with points for an edit that a warp at the scene's start
        carries on content whose outlines the build draws (`apply_function`,
        `make_smooth`): `(paths, warped)`, each warped member's entry made (and refused)
        before any member changes (`Typeset._base_warp_entry`). A declared glyph is its
        equation's, edited as one when the equation is in the family, else refused."""
        _guard_family(self)
        family = {id(m) for m in self.get_family()}
        paths, warped = [], []
        for m in self.family_members_with_points():
            eq = getattr(m, "_equation", None)  # a declared glyph: its equation is edited as one
            if getattr(m, "_PATH", False):
                paths.append(m)
            elif hasattr(m, "_base_warp_entry"):
                warped.append(m)
            elif hasattr(eq, "_base_warp_entry"):
                if id(eq) not in family:
                    raise NotImplementedError(f"{what} would edit the outline of {m!r} alone: an edit of an "
                                              "equation's outline before the timeline maps the whole equation; "
                                              f"give it on the whole equation, or on the timeline as a warp of the "
                                              "glyphs (ApplyPointwiseFunction)")
                if not any(w is eq for w in warped):
                    warped.append(eq)
            else:
                raise NotImplementedError(f"{what} would edit the outlines of {m!r}, which the build draws: that is "
                                          "not available yet (the engine's warp, C3 AD8, will carry it)")
        return paths, warped

    def repeat(self, count: int) -> Placement:
        for m in self._path_members("repeat"):
            m._repeat_points(count)
        return self

    def reverse_points(self) -> Placement:
        for m in self._path_members("reverse_points"):
            m._reverse_points()
        return self

    def add_background_rectangle(self, color=None, opacity: float = 0.75, **kwargs) -> Placement:
        """Manim's: a `BackgroundRectangle` around this mobject, kept as
        `background_rectangle` and added behind the other members (`add_to_back`); its
        paint order among this mobject's own points is Manim's too (the mobject's own
        path, then the rectangle). The rectangle is made around where this mobject is
        on screen, so once a member it is put back there, in the coordinates of the owner
        that now holds it (a member's points are its owner's); an owner that
        `KEEPS_MEMBERS_PLACED` converts it on entry itself."""
        from palladion.geometry import BackgroundRectangle

        from .frame import add
        from .membership import _placing_owner, scene_affine
        from .values import split_constant

        def less(v, w):
            """`v - w` for the rectangle's offset `v` and the owners' `w`: the varying part
            they share (the rectangle was made through those owners) is taken off as that
            value, so a depth the owners give leaves none on the rectangle."""
            core, c = split_constant(w)
            if core is not None and v is core:
                return -c
            return add(0.0 if v is None else v, -w)

        rect = BackgroundRectangle(self, color=color, fill_opacity=opacity, **kwargs)
        self.add_to_back(rect)
        if getattr(_placing_owner(rect), "KEEPS_MEMBERS_PLACED", False):  # its hook converted it (#62), as
            # `add_as_drawn` reads it: the nearest owner that places it, through any grouping owners
            self.background_rectangle = rect
            return self
        try:
            chain = scene_affine(rect)
            if chain is not None:  # x -> A^-1 (x - b): its offset, then its points and offset by A^-1
                A, b = chain
                Ai = np.linalg.inv(A)
                rect._move_translation([less(rect._T[i], b[i]) for i in range(3)])
                rect._affine_own(lambda p: p @ Ai.T, Ai, np.zeros(3))
        except BaseException:
            self.remove(rect)
            raise
        self.background_rectangle = rect
        return self

    def set(self, **kwargs) -> Placement:
        for attr, value in kwargs.items():
            setattr(self, attr, value)
        return self



class _Empty:
    """Manim's placeholder in `arrange_in_grid`: a mobject of size 0."""

    width = height = 0


_EMPTY = _Empty()


def _size(m, dim: int):
    return 0 if m is _EMPTY else m.length_over_dim(dim)


def _caller() -> str:
    import sys

    return sys._getframe(2).f_code.co_name


def _direction(d) -> np.ndarray:
    """A direction: numbers only (it chooses a side, which no expression can)."""
    a = np.asarray(d)
    if a.dtype == object:
        a = np.array([constant(v, "a direction") for v in a.reshape(-1)])
    a = a.astype(float).reshape(-1)
    if a.size == 2:
        a = np.append(a, 0.0)
    if a.size != 3:
        raise ValueError(f"a direction has 2 or 3 components, got {a.size}")
    return a


def _sub(a, b):
    """`a - b`, exactly 0 (or the difference of the constants) where both share one
    expression: two points at one symbolic height are level."""
    (ea, ca), (eb, cb) = split_constant(a), split_constant(b)
    if ea is eb:
        return ca - cb
    return add(a, mul(-1.0, b))


def _div(a, b):
    a, b = fold(a), fold(b)
    if not is_expr(a) and a == 0:
        return 0.0
    if not is_expr(b) and b == 1:
        return a
    return fold(a / b)


def _unit_part(v, norm, fallback: float):
    """`v / norm`, or `fallback` where `norm` is 0."""
    v, norm = fold(v), fold(norm)
    if not is_expr(norm):
        return fallback if norm == 0 else _div(v, norm)
    return X.where(norm > 0.0, v / norm, fallback)


def _sqrt(v):
    v = fold(v)
    return X.sqrt(v) if is_expr(v) else float(np.sqrt(v))


def _point_rows(points) -> np.ndarray:
    """Points an author passes (any sequence of 2 or 3 components each), n×3: float64, or
    an object array where an expression is among them."""
    rows = [as_point(p) for p in np.asarray(points, dtype=object).reshape(len(points), -1)]
    if any(r.dtype == object for r in rows):
        out = np.empty((len(rows), 3), dtype=object)
        for i, r in enumerate(rows):
            out[i] = list(r)
        return out
    return np.array(rows, dtype=float).reshape(-1, 3)


def _numbers(p, what: str) -> np.ndarray:
    if isinstance(p, np.ndarray) and p.dtype != object:
        return p
    return np.array([constant(c, what) for c in p])


# The forms a path of numbers given an expression takes (`VMobject._refuse_constant`).
_EXPRESSION_PATH = ("build the path from expressions on an expression path, constructed with `expression_points=True` "
                    "(or a class whose `expression_points` is True), where scale, stretch and apply_matrix take "
                    "expressions; or animate the change on the timeline")


def _refuse_animated(v) -> None:
    """In a baked call, a factor or an angle that is an expression (`v`) is a value the call read
    and the source did not serve: that read's refusal (`Call.check_unserved`), naming it. Its
    callers read `_IN_CALL` first."""
    if (call := CALL.get()) is not None and call.unserved is not None:
        call.refuse(call.unserved)


def _linear_number(v, what: str, *, animated: bool = False) -> float:
    """A factor or an angle of an edit that must be a number: an expression there makes the
    points vary, which only an expression path (AD6) holds, and not under `.animate` (`animated`),
    whose turn is a number on any path. Refused at the author's line, naming a number."""
    v = fold(v)
    if isinstance(v, (int, float, np.integer, np.floating)):
        return float(v)
    if is_expr(v):
        if _IN_CALL:
            _refuse_animated(v)
        # An expression path takes a value of the scene (`_turn_by_expression`, `_linear_factor`); what
        # reaches here is one it takes nowhere: a traced function's parameter or a loop's state, a value
        # in a stepped bake's call, which records numbers, or a turn under `.animate`.
        file, line = X.call_site()
        if v.has_param or v.has_loop:
            raise ExpressionEditRefused(
                "MANIM_FORM_UNSUPPORTED",
                f"{what} by an expression of a traced function's parameter or a loop's state ({v._shown()}): an edit "
                f"of a mobject takes a number there, on any path. Give the {what} a number.", file, line)
        if _IN_CALL and CALL.get() is not None:
            raise ExpressionEditRefused(
                "MANIM_FORM_UNSUPPORTED",
                f"{what} by an expression ({v._shown()}) in an updater the bake runs: the bake records numbers each "
                f"frame, and the call's reads give the frame's numbers. Give the {what} a number.", file, line)
        if animated:
            raise ExpressionEditRefused(
                "MANIM_FORM_UNSUPPORTED",
                f"`.animate.{what}` by an expression ({v._shown()}): under `.animate` a {what} is by a number, on "
                f"any path. Give the {what} a number.{_tracker_number([v], what)}", file, line)
        raise ExpressionEditRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"{what} by an expression ({v._shown()}) makes the points vary: make the path an expression path when "
            f"it is made (`expression_points=True`), whose {what} takes expressions, or give the {what} a "
            f"number.{_tracker_number([v], what)}", file, line)
    raise TypeError(f"{what}: a number, not {type(v).__name__}")


class ExpressionEditRefused(DiagnosticError, TypeError):
    """An edit by an expression that its path or its form takes only as a number
    (`_expression_carriers`, `_linear_number`): MANIM_FORM_UNSUPPORTED, and a TypeError as the
    refusal of a value of the wrong kind."""


def _reads_tracker(values) -> bool:
    """Whether `tracker.base` in place of each `tracker.get_value()` in the expressions
    `values` gives numbers: every leaf of each that is not a constant is a read of a value
    tracker's value (a Read leaf of a core `Tracker`'s `Value` property, what `get_value()`
    reads), and every tracker read starts from a number (its base). A leaf of time, a runtime
    input, another node's state or another property of a tracker (its opacity) stays an
    expression after the substitution, and so does a tracker's base that varies: an edit by
    either is refused again."""
    from palladion.core import Tracker
    from palladion.ir.schema_fb import PropertyId

    trackers = []
    for v in values:
        for leaf in X.leaves(v):
            if leaf.op == X.Op.Const:
                continue
            target = leaf.owner if leaf.op == X.Op.Read else None
            if not (isinstance(getattr(target, "node", None), Tracker) and target.channel == "property"
                    and target.property == PropertyId.Value):
                return False
            trackers.append(target.node)
    return bool(trackers) and all(not is_expr(fold(c)) for t in trackers for c in t.base("value"))


def _about_centre(about_point, about_edge) -> bool:
    """Whether a scale is about the object's own centre: no point given, and no edge or the
    edge `ORIGIN` (Manim's `apply_points_function_about_point` default)."""
    if about_point is not None:
        return False
    if about_edge is None:
        return True
    edge = np.asarray(about_edge, dtype=object).reshape(-1)
    return all(isinstance(c := fold(v), (int, float)) and c == 0 for v in edge)


def _sized_where_made(m, what: str) -> str:
    """For a lone circle or dot scaled by an expression about its own centre (Manim's
    `set(width=w)`, `scale(k)`), the form that builds: its radius given as the expression
    where it is made. The caller asks only for such a scale (`_expression_carriers`): a
    group's or one about another point moves centres too, which a radius does not."""
    if what != "scale":
        return ""
    from palladion.geometry.arc import Circle, Dot

    if type(m) is Dot:  # a LabeledDot's or an AnnotationDot's look is not a plain Dot's
        made = "`Dot(point, radius=w / 2)`"
    elif type(m) is Circle:
        made = "`Circle(radius=w / 2)`"
    else:
        return ""
    return (f" A {type(m).__name__} whose size follows a value takes it where it is made, as its radius: "
            f"{made} for `set(width=w)`, and `radius=k * r` for `scale(k)` of radius `r`.")


def _tracker_number(values, what: str) -> str:
    """The sentence naming the number each tracker the expressions `values` read holds now,
    where that substitution gives numbers (`_reads_tracker`); else nothing."""
    if not _reads_tracker(values):
        return ""
    where = "matrix" if what == "apply_matrix" else what
    return (" For the number each tracker holds when this line runs (what Manim's `get_value()` gives here), write "
            f"`tracker.base` in place of each `tracker.get_value()` in the {where}.")


def _expression_carriers(handle, what: str, by, reads=(), *, centred: bool = False) -> None:
    """Refuses, before anything changes, an edit by an expression of a family whose points
    are not all an expression path's (AD6: the node class is chosen at construction),
    naming the forms that build. `by` is what the edit is by: words, or the expression
    (shown bounded, on refusal only); `reads`, where `by` is words, the expressions they
    stand for. `centred`: the edit is about the handle's own centre (a scale's
    `_about_centre`), where a lone plain Dot or Circle takes the size as its radius."""
    from .vmobject import VMobject

    carriers = handle._carriers()
    constant = [m for m in carriers if not getattr(m, "_expression_path", False)]
    if not constant:
        return
    shown = f"an expression ({by._shown()})" if is_expr(by) else by
    base = _tracker_number([by] if is_expr(by) else list(reads), what)
    # the timeline's form: a shear has no `.animate` form (its recorder takes no off-diagonal matrix)
    timeline = "`ApplyMatrix(matrix, mob)`" if what == "apply_matrix" else f"`mob.animate.{what}(...)`"
    one = len(constant) == 1
    whose = ", ".join(repr(m) for m in constant[:3]) + (f" and {len(constant) - 3} more" if len(constant) > 3 else "")
    if all(_made_as_expression_path(m) for m in constant):
        # every one of them can be made an expression path: each class is named, so the whole family follows
        made = ", ".join(f"`{n}(..., expression_points=True)`" for n in dict.fromkeys(type(m).__name__
                                                                                     for m in constant))
        form = (f"{'a constant path' if one else 'constant paths'}, chosen when made. For a {what} that follows "
                f"the value, make {'it an expression path' if one else 'each an expression path'} when it is made, "
                f"{made}, whose {what} takes expressions; or apply the {what} on the timeline with numbers "
                f"({timeline}).")
    else:
        # one that cannot (a typeset, placed by its node's transform) leaves numbers only, and such a node holds a
        # turn and a scale (`frame._decompose`), never a shear
        m = next(m for m in constant if not _made_as_expression_path(m))
        held = (", a matrix that turns and scales it (its node's transform holds no shear)"
                if what == "apply_matrix" and any(not isinstance(c, VMobject) for c in constant) else "")
        form = (f"a {type(m).__name__} is not made as an expression path (it takes no `expression_points`), so "
                f"{'it takes' if one else 'the edit takes'} a {what} by numbers only: give the {what} numbers{held}, "
                f"or apply it on the timeline with numbers ({timeline}).")
    sized = _sized_where_made(handle, what) if centred and len(carriers) == 1 and carriers[0] is handle else ""
    file, line = X.call_site()
    raise ExpressionEditRefused(
        "MANIM_FORM_UNSUPPORTED",
        f"{what} by {shown} makes the points of {whose} vary, and {'its' if one else 'their'} points are numbers: "
        f"{form}{sized}{base}", file, line)


def _made_as_expression_path(m) -> bool:
    """Whether `m`'s class makes an expression path given `expression_points=True`: a path
    (`VMobject`) whose constructor takes the keyword, by name or through `**kwargs`. A typeset
    or a glyph is placed by its node's transform and takes no such keyword."""
    import inspect

    from .vmobject import VMobject

    if not isinstance(m, VMobject):
        return False
    try:
        params = inspect.signature(type(m)).parameters.values()
    except (TypeError, ValueError):
        return False
    return any(p.name == "expression_points" or p.kind is p.VAR_KEYWORD for p in params)


def _turn_by_expression(angle):
    """The angle of `rotate(angle)` where it is an expression an expression path can be
    turned by (not a domain parameter's or a loop's, and no stepped bake's call active,
    whose refusal `_linear_number` gives); None for a number, which takes Manim's path."""
    v = fold(angle)
    if not is_expr(v) or v.has_param or v.has_loop or (_IN_CALL and CALL.get() is not None):
        return None
    return v


def _expression_rotation(angle, axis: np.ndarray) -> np.ndarray:
    """Manim's rotation matrix (SciPy's `from_rotvec(angle * normalize(axis)).as_matrix()`)
    for an angle that is an expression, its entries expressions by SciPy's arithmetic
    (`helpers.rotation_matrix`). About the screen's normal, the entries that are zero there
    (those coupling the plane with depth) and the one on depth (1) are the numbers they are,
    so the plane's points keep a depth of numbers."""
    from .helpers import rotation_matrix

    m = np.array(rotation_matrix(angle, axis), dtype=object)
    if axis[0] == 0 and axis[1] == 0 and axis[2] != 0:
        m[0, 2] = m[1, 2] = m[2, 0] = m[2, 1] = 0.0
        m[2, 2] = 1.0
    return m


def _linear_factor(handle, v, what: str, *, centred: bool = False):
    """A scale or stretch factor: a number, or an expression when every path it reaches
    is an expression path (whose points are then polynomial in its leaves)."""
    v = fold(v)
    if is_expr(v) and not v.has_param and not v.has_loop:
        if _IN_CALL:
            _refuse_animated(v)
        _expression_carriers(handle, what, v, centred=centred)
        return v
    return _linear_number(v, what)


def _end(a: np.ndarray, off, dim: int, take_min: bool) -> Lin:
    col = a[:, dim]
    if col.dtype != object:
        return Lin(np.min(col) if take_min else np.max(col), off[dim])
    # An expression path's points: exact among values that share an expression, by
    # expression min/max across the rest; the translation added to each.
    o = off[dim]
    values = []
    for v in col:
        e, c = split_constant(v)
        values.append(Lin(c, o if e is None else (e if o is None else e + o)))
    return lin_reduce(values, take_min)


def _lin(v) -> Lin:
    e, c = split_constant(v)
    return Lin(c, e)


def _largest(values):
    """The largest of numbers and expressions: exact among those that share an expression."""
    return lin_reduce([_lin(v) for v in values], False).value()


def _extremum_of(values: list[Lin], key) -> Lin:
    if key < 0:
        return lin_reduce(values, True)
    if key == 0:
        return lin_mid(lin_reduce(values, True), lin_reduce(values, False))
    return lin_reduce(values, False)


def _box_extremum(boxes, dim: int, key) -> Lin:
    """The extremum along `dim` of boxes `(lo, hi)`, as a view reads its carriers'."""
    if key < 0:
        return lin_reduce([lo[dim] for lo, _ in boxes], True)
    if key > 0:
        return lin_reduce([hi[dim] for _, hi in boxes], False)
    return lin_mid(lin_reduce([lo[dim] for lo, _ in boxes], True), lin_reduce([hi[dim] for _, hi in boxes], False))


def _extremum(groups, dim: int, key) -> Lin:
    if key < 0:
        return lin_reduce([_end(a, off, dim, True) for a, off in groups], True)
    if key == 0:
        lo = lin_reduce([_end(a, off, dim, True) for a, off in groups], True)
        hi = lin_reduce([_end(a, off, dim, False) for a, off in groups], False)
        return lin_mid(lo, hi)
    return lin_reduce([_end(a, off, dim, False) for a, off in groups], False)


def _stack(groups) -> np.ndarray:
    """The groups' points in scene coordinates: float64 when no translation is an expression."""
    groups = list(groups)
    if not groups:
        return static(np.zeros((0, 3)))
    if all(all(e is None for e in off) for _, off in groups):
        out = (np.concatenate([np.asarray(a) for a, _ in groups]) if len(groups) > 1
               else np.array(groups[0][0]))
        return out.view(Vector) if out.dtype == object else static(out)
    rows = []
    for a, off in groups:
        for p in a:
            rows.append(point([p[d] if off[d] is None else off[d] + p[d] for d in range(3)]))
    out = np.empty((len(rows), 3), dtype=object)
    for i, r in enumerate(rows):
        out[i] = list(r)
    return out.view(Vector)


def _row(groups, index: int):
    pts = _stack(groups)
    return point(list(pts[index])) if pts.dtype == object else np.array(pts[index])


def _guard_family(handle) -> None:
    from .handle import guard_family

    guard_family(handle)
