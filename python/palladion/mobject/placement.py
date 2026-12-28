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
from functools import partial, reduce, wraps

import numpy as np

from palladion import expr as X
from palladion.theme import constants as C
from palladion.theme.default import current_theme

from . import baseline
from . import manim_math as mm
from . import at_line, plain_reads, turn_to
from .frame import Placed, add, affine_vector, inverse, is_live, less, mul, taken_in, turned
from .membership import (held, item_group, item_group_above, keeps_shape, looking, member_read, members_now, owner_of,
                         reachable, reading, scene_affine, scene_linear, steady, to_scene)
from . import stepping as _stepping
from .slots import edited_together, note_edit, note_shift
from .stepping import CALL
from .together import Followers, _reads_another, follows, standing
from .values import (Lin, Vector, as_point, constant, fold, is_expr, lin_mid, lin_reduce, lin_sub, pack, point,
                     settled, split_constant, static)
from . import handle as _handle
from .cuts import is_cutter

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())
_FLIPS = [0]  # calls of `flip` under way
_ON_PAPER = {"width": 0, "height": 1, "depth": 2}
_IN_SPACE = {"width": 0, "depth": 1, "height": 2}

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


def _check_line(align, beside, direction, aligned_edge) -> None:
    """Refuses a `next_to(..., align=)` that names no line the two could stand on."""
    if align != "baseline":
        raise ValueError(f"next_to(align={align!r}): the one there is, \"baseline\", puts words on one line; to line up an "
                         "edge write `aligned_edge=P.UP`")
    d = _direction(direction)
    if not isinstance(beside, Placement) or d[0] == 0 or d[1] or d[2] or np.any(_direction(aligned_edge)):
        raise ValueError("next_to(align=\"baseline\") puts a thing on one line with another it stands to the left or the "
                         "right of: give it that object, `P.LEFT` or `P.RIGHT`, and no `aligned_edge`")


def _among_themselves(arrange):
    """Arranges the members of a layout's item, or of a part of one, in the item's own coordinates:
    where the layout puts the item, which changes as the item does, says nothing of how its members
    stand to one another."""
    @wraps(arrange)
    def arranged(self, *args, **kwargs):
        group = None if _IN_CALL and CALL.get() is not None else item_group_above(self)
        if group is None:
            return arrange(self, *args, **kwargs)
        with group.apart():
            return arrange(self, *args, **kwargs)

    return arranged


def plain_scale(scale):
    """Marks a `scale` that is the plain map of its handle's points about a point, and
    nothing else, when called as Manim's `put_start_and_end_on` calls it (a factor and an
    about-point): `animate.scales_plainly` answers from this mark. An override that does
    more (an arrow's keeps its tips' size) does not carry it."""
    scale.plain_scale = True
    return scale


class Placement:
    """Manim's reads and base edits, on the primitives of `handle.Mobject`."""

    def __init_subclass__(cls, **kwargs) -> None:
        super().__init_subclass__(**kwargs)
        plain_reads.install(cls)  # a subclass's own read is recorded as `Placement`'s are
        at_line.install(cls)

    # -- what reads reduce ---------------------------------------------------------------
    def _plain_points(self) -> np.ndarray | None:
        """The points of a path of numbers that is alone, all that a read of it reduces, else None: a path's
        (`VMobject`) to say."""
        return None

    def _plain_end(self, i: int) -> np.ndarray | None:
        """The first (0) or the last (-1) of `_plain_points`, or None."""
        return None

    def _is_alone(self) -> bool:
        """Whether an edit reaches this handle's own points and nothing else, in the scene's coordinates: a new path's
        (`VMobject._is_new`), which has nothing in it, over it or beside it to ask."""
        return False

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
        if not kids:
            return [self]
        return mm.remove_list_redundancies([self] + [m for s in kids for m in s._geometry_family(skip)])

    def _carriers(self, reads: bool = False, anchors: bool = True) -> list:
        """The handles of the family whose own geometry an edit reaches, each once: one
        whose node a rigid owner in the selection draws (by settled node ancestry) moves
        with that owner and gets no edit of its own. With `reads`, those a placement read
        of `anchors` (or of every point) reduces (`_reads_own`): a handle that gives a box
        counts with no points of its own, and a grouping owner that gives one hides none
        of its members (only a rigid owner reads them through its own geometry)."""
        family = [m for m in self._geometry_family() if (
            m._reads_own(anchors) and (m is self or not is_cutter(m)) if reads else m._carries())]
        rigid = {id(m) for m in family if m._owns_members() and m.RIGID or m.__dict__.get("_cut_along")}  # or a cutter goes along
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
        with steady():
            if self._BOUNDARY_ANCHORS:  # a VMobject: the anchors of its family
                return [g for m in (self._carriers(reads=True) if carriers is None else carriers)
                        for g in _groups(m, True)]
            return self._all_groups()

    def _all_groups(self, skip: frozenset = frozenset()) -> list:
        """Manim's `get_all_points`: own points, then each submobject's, a member reached
        twice counted twice (as `get_merged_array` counts it)."""
        own = _groups(self, False) if self._reads_own(False) else []
        kids, skip = self._geo_kids(skip)
        return own + [g for s in kids if not is_cutter(s) for g in s._all_groups(skip)]

    def _refuse_point_reads(self) -> None:
        """Raises the message of the first handle this read reaches that gives a box and
        refuses to hand its points out (`_refuses_point_reads`): through the family and,
        under a rigid owner, what it draws."""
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
        if _IN_CALL and (call := CALL.get()) is not None:  # a baked call: each carrier's box as the call has it
            return call.boxes(self, "anchor" if self._BOUNDARY_ANCHORS else "points"), None
        if _handle.is_view(self):
            return None, None
        anchors = bool(self._BOUNDARY_ANCHORS)
        carriers = self._carriers(reads=True, anchors=anchors)
        if not any(_handle.is_view(m) for m in carriers):
            return None, carriers
        out = []
        for m in carriers:
            if _handle.is_view(m):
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
        groups = _joined(self._boundary_groups(carriers)) if points is None else [(_point_rows(points), (None,) * 3)]
        return _extremum(groups, dim, key).value()

    def get_critical_point(self, direction):
        direction = _direction(direction)
        if (own := self._plain_points()) is not None:
            if len(own) > 1:
                own = own[mm.anchor_rows(len(own))]
            return point([_plain_extremum(own[:, d], direction[d]) for d in range(3)]) if len(own) else np.zeros(3)
        boxes, carriers = self._view_boxes()
        if boxes is not None:
            return point([_box_extremum(boxes, d, direction[d]).value() for d in range(3)]) if boxes \
                else np.zeros(3)
        groups = _joined([g for g in self._boundary_groups(carriers) if len(g[0])])
        if not groups:
            return np.zeros(3)
        return point([_extremum(groups, d, direction[d]).value() for d in range(3)])

    def _line_words(self) -> tuple | None:
        return baseline.words_of(self)

    def _words_height(self, rise: float):
        """How high the first line of its words is in the scene, or `rise` ems above that line."""
        h, y, em = self._line_words()
        return baseline.height_in_scene(h, y + rise * em)

    def get_edge_center(self, direction):
        return self.get_critical_point(direction)

    def get_corner(self, direction):
        return self.get_critical_point(direction)

    def get_center(self):
        return self.get_critical_point(np.zeros(3))

    def get_bounding_box(self):
        """OpenGL Mobject's: the lower-left, middle and upper-right corners of what
        placement reduces, as a 3×3 array (zeros with no points)."""
        with looking() if type(self).get_critical_point is Placement.get_critical_point else steady():  # else its own, which may edit
            return pack([self.get_critical_point(d) for d in ((-1, -1, -1), (0, 0, 0), (1, 1, 1))])

    def get_center_of_mass(self):
        self._refuse_point_reads()
        groups = [g for g in self._all_groups() if len(g[0])]
        n = sum(len(a) for a, _ in groups)
        if all(all(e is None for e in off) for _, off in groups) and all(a.dtype != object for a, _ in groups):
            return np.apply_along_axis(np.mean, 0, _stack(groups))
        # Expressions among the points or the translations: the mean as a sum and a division.
        groups = [(Placed(a.points.mean(0, keepdims=True), a.M, a.c), len(a), off) if isinstance(a, Placed) else (a, 1, off)
                  for a, off in groups]
        return point([fold(reduce(add, [add(mul(times, reduce(add, list(a[:, d]), 0.0)),
                                            0.0 if off[d] is None else mul(times * len(a), off[d]))
                                        for a, times, off in groups], 0.0) / n) for d in range(3)])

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
            if isinstance(a, Placed):
                a = a.corners()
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
                best = [b if b is c or not (is_expr(b) or is_expr(c)) and b == c else fold(X.where(take, c, b))
                        for c, b in zip(cand, best)]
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
        own = _joined([g for g in (_groups(self, False) if self._reads_own(False) else []) if len(g[0])])
        kids, skip = self._geo_kids(skip)
        kids = [k for k in kids if not is_cutter(k)]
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
        with steady():
            v = self._reduce_across_dimension(take_min, dim)
        return Lin(0.0) if v is None else v

    def reduce_across_dimension(self, reduce_func, dim: int):
        if reduce_func not in (min, max, np.min, np.max):
            raise TypeError("reduce_across_dimension takes min or max")
        return self._reduced(reduce_func in (min, np.min), dim).value()

    def length_over_dim(self, dim: int):
        if (own := self._plain_points()) is not None:
            return float(own[:, dim].max()) - float(own[:, dim].min()) if len(own) else 0.0
        with looking():
            return lin_sub(self._reduced(False, dim), self._reduced(True, dim)).value()

    @property
    def width(self):
        return self.length_over_dim(0)

    @width.setter
    def width(self, value) -> None:
        self.scale_to_fit_width(value)

    _Z_UP = False

    def _stands_in_space(self) -> bool:
        """A drawing keeps its axes even on a plane in space. A group goes by what it draws now."""
        h = self.__dict__.get("_real", self)
        return self._Z_UP or any(m._stands_in_space() for m in members_now(h) if not is_cutter(m))

    def _size_dim(self, name: str) -> int:
        return (_IN_SPACE if self._stands_in_space() else _ON_PAPER)[name]

    def _picture_height(self):
        """How tall it is along y. A drawing can state its own height, as a VectorizedPoint does."""
        return self.length_over_dim(1) if self._stands_in_space() else self.height

    @property
    def height(self):
        """Size along z in space, including a group with any such member. Along y for a drawing, even on a plane
        in space. Manim always measures y: use `length_over_dim(1)` for that."""
        return self.length_over_dim(self._size_dim("height"))

    @height.setter
    def height(self, value) -> None:
        self.scale_to_fit_height(value)

    @property
    def depth(self):
        """Size along y in space, including a group with any such member. Along z for a drawing, even on a plane
        in space. Manim always measures z: use `length_over_dim(2)` for that."""
        return self.length_over_dim(self._size_dim("depth"))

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
        if (p := self._plain_end(0)) is not None:
            return p
        self._refuse_point_reads()
        self.throw_error_if_no_points()
        return _row(self._scene_groups(False), 0)

    def get_end(self):
        if (p := self._plain_end(-1)) is not None:
            return p
        self._refuse_point_reads()
        self.throw_error_if_no_points()
        return _row(self._scene_groups(False), -1)

    def get_start_and_end(self):
        return self.get_start(), self.get_end()

    def point_from_proportion(self, alpha):
        raise NotImplementedError("Please override in a child class.")

    def proportion_from_point(self, point):
        raise NotImplementedError("Please override in a child class.")

    def at(self, *, share=None, distance=None):
        """A place along the line this draws: `road.at(share=.5)`, from 0 at its start to 1 at its end, or `road.at(distance=2)`,
        scene units from its start, on a closed line round and round. Of it `.place`, the point; `.turn`, by which a thing that
        points right points along the line; `.beside(.3)`, a point so far to its left.

            car.always.move_to(road.live.at(distance=1.5*P.expr.time()).place)

        A share's place is Manim's `point_from_proportion`: within one curve of the path it goes by the curve's parameter, so what
        moves evenly along a bent one goes by `distance`. `road.at` is of the line as it is at this line of the script and
        `road.live.at` of it at every moment. In a function of a row (`P.Rows`) it takes what the row says."""
        from palladion.flow.spot import spot

        return spot(self, share, distance)

    # -- base edits (the `place` family) -------------------------------------------------
    def shift(self, *vectors) -> Placement:
        call = CALL.get() if _IN_CALL else None
        if call is None:
            _guard_family(self)
        total = reduce(lambda a, b: a + b, [as_point(v, "shift") for v in vectors])
        if call is None and self._is_alone():
            self._shift_own(total)
            if is_live(*total):
                follows(self, (self,))
            return self
        from palladion.mobject.typeset import refuse_bent_glyph_edit

        moved: list = []
        own = call is None and not _handle.is_view(self)
        if own:
            moved = _items_whole(self)
        carriers = self._carriers()
        if moved:
            with_them = {id(c) for item, _ in moved for c in item._carriers()}
            carriers = [c for c in carriers if id(c) not in with_them]
        for m in carriers:
            refuse_bent_glyph_edit(m)  # each before any moves
        for _, group in moved:
            group.offset(total)
        along = Followers(carriers, [c for item, _ in moved for c in item._carriers()], v=total) if own else None
        with edited_together(carriers):
            for m in carriers:
                if call is not None:  # journalled in the scene's coordinates, once per carrier
                    call.shift(m, total)
                else:
                    v = m._shift_in(total) if along is None else along.shift(m, m._shift_in(total))
                    note_edit(m, partial(m._shift_own, v), v)
        if along is not None and is_live(*total):
            follows(self, carriers)
        return self

    def _put(self, v) -> Placement:
        """A shift to a place worked out from where things stand (`next_to`, `move_to`, `arrange`,
        `to_corner`, ...). A layout it is given to later says where it stands instead, where a
        `shift` its author writes from then on stays, as an offset from the slot (`slots.to_slot`)."""
        self.shift(self._worked_out(v))
        if not (_IN_CALL and CALL.get() is not None):
            put(self)
        return self

    def _worked_out(self, v):
        """`v`, worked out from where this object stands, for an edit of it: what it reads of a part that follows another
        is that part where its author put it. A view and a baked call read it as it is then."""
        return v if _IN_CALL and CALL.get() is not None or _handle.is_view(self) else standing(self, v)

    def _shift_in(self, v):
        """A vector in scene coordinates, in this handle's own (through the inverse of the
        chain's linear part)."""
        A = scene_linear(self)
        return v if A is None else point(affine_vector(inverse(A), v, np.zeros(3)))

    def _affine_in(self, func, L, about, *, local_pivot=False):
        """An edit about a point, in scene coordinates, as the edit of this handle's own
        points: `L` conjugated by the chain's linear part `A`, `about` through its inverse
        affine map, and `func` applied where the points are drawn."""
        chain = scene_affine(self)
        if chain is None:
            return func, L, about
        A, b = chain
        Ai = inverse(A)
        local_about = point(affine_vector(Ai, [add(about[i], -b[i]) for i in range(3)], np.zeros(3)))
        local_func = (lambda points: func(points @ A.T) @ Ai.T)
        return local_func, (None if L is None else taken_in(L, A, Ai, lambda: keeps_shape(self))), local_about

    def apply_points_function_about_point(self, func, about_point=None, about_edge=None, *, linear=None):
        """Applies `func` (of an n×3 array of points) about a point to the family's points.
        `linear` is its constant 3×3 linear part, which carries an expression translation."""
        call = CALL.get() if _IN_CALL else None
        if call is None:
            _guard_family(self)
        local_pivot = about_point is None  # a recording view needs the intent before we resolve the pivot
        if local_pivot:
            if about_edge is None:
                about_edge = C.ORIGIN
            about_point = self.get_critical_point(about_edge)
            if call is None and not _handle.is_view(self):
                about_point = standing(self, about_point)
        about = as_point(about_point, "about_point")
        about = about.copy() if about.dtype != object else about
        L = None if linear is None else np.asanyarray(linear)  # a turn by a value keeps its angle (`frame.Turned`)
        if L is not None and L.dtype != object:
            L = L.astype(float)
        if call is None and self._is_alone():
            self._affine_own(func, L, about)
            if L is not None and not _handle.is_view(self):
                turn_to.note(self, L)
            if is_live(*about, *(() if L is None else L.flat)):
                follows(self, (self,))
            return self
        from palladion.mobject.typeset import refuse_bent_glyph_edit

        carriers = self._carriers()
        for m in carriers:
            refuse_bent_glyph_edit(m)  # each before any moves
        # Mapped before any moves: in a layout, where a part stands changes as the ones before it do.
        edits = None
        if call is None and not _handle.is_view(self):
            along = Followers(carriers, L=np.identity(3) if L is None else L, about=about)
            edits = []
            for m in carriers:
                func_, L_, about_, v = along.edit(m, func, about)
                edits.append(m._affine_in(func_, L_ if L is not None else None, about_, local_pivot=local_pivot) if v is None
                             else m._shift_in(v))
        with edited_together(carriers):
            for k, m in enumerate(carriers):
                if call is not None:  # journalled in the scene's coordinates, once per carrier
                    call.affine(m, func, L, about)
                else:
                    edit = edits[k] if edits is not None else m._affine_in(func, L, about, local_pivot=local_pivot)
                    if isinstance(edit, tuple):
                        note_edit(m, partial(m._affine_own, *edit), L=edit[1])
                    else:
                        note_edit(m, partial(m._shift_own, edit), edit)
        if edits is not None and L is not None:
            turn_to.note(self, L)
        if edits is not None and is_live(*about, *(() if L is None else L.flat)):
            follows(self, carriers)
        return self

    @plain_scale
    def scale(self, scale_factor, *, about_point=None, about_edge=None) -> Placement:
        k = _value(scale_factor, "scale")
        L = k * np.eye(3) if not is_expr(k) else np.diag(np.array([k, k, k], dtype=object))
        return self.apply_points_function_about_point(lambda points: k * points, about_point, about_edge, linear=L)

    def rotate_about_origin(self, angle, axis=C.OUT) -> Placement:
        return self.rotate(angle, axis, about_point=C.ORIGIN)

    def rotate(self, angle, axis=C.OUT, *, about_point=None, about_edge=None) -> Placement:
        a, axis_ = _value(angle, "rotate"), _direction(axis)
        if (axis_[0] or axis_[1]) and not _FLIPS[0] and not vars(vars(self).get("_real", self)).keys().isdisjoint(("_stands", "_restood")):
            from . import planes

            if planes.is_card(self):
                return planes.rotate(self, a, axis_, about_point, about_edge)
        if is_expr(a):
            if _IN_CALL and CALL.get() is not None:
                raise TypeError(f"rotate by {a._shown()} inside an updater: there a value is the frame's number, read as "
                                "`tracker.get_value()`")
            return self.apply_points_function_about_point(None, about_point, about_edge, linear=turned(axis_, a))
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

    def float_on(self, water, *, draught=None, drifts: bool = True, wake: float = 1.0) -> Placement:
        """Has it go with the waves of `water`, a `P.Sea`: placed as it would lie on still water at z = 0, it rises, leans and is
        carried to and fro from there, a large thing by the long waves alone, a deep one slowly. Whatever else a script does
        with it, before or after, is done as on still water: `ship.animate.shift((40, 0, 0))` sails it over the waves.
        `draught` is how deep it lies, what of it is below 0 unless stated. `drifts=False` holds it at its place, as an anchor
        does. As it goes through a `P.Sea` it leaves a wake, by its length, its breadth, its draught and its speed: `wake=2` twice
        as high, `wake=0` none. `water` is also any function f(x, y) that gives how high it is there, or (dx, dy, dz): a cart on hilly ground,
        a leaf on a trembling skin."""
        from palladion.water.riding import ride

        ride(self, water, draught, drifts, wake)
        return self

    def turn_to(self, turn, *, about_point=None, about_edge=None) -> Placement:
        """Turned by `turn` from how it was made, whatever has turned it since: an angle about z, what `P.turn` gives, or a 3 by 3
        rotation matrix. It turns about its middle, or the edge or the point given, and stands in the same place each time it
        is turned back. `x.animate.turn_to(turn)` goes there the nearest way round, and `x.always.turn_to(value)` keeps it so."""
        return turn_to.turn(self, turn, about_point, about_edge)

    def flip(self, axis=C.UP, *, about_point=None, about_edge=None) -> Placement:
        _FLIPS[0] += 1  # of the drawing itself, at a distance too
        try:
            return self.rotate(C.TAU / 2, axis, about_point=about_point, about_edge=about_edge)
        finally:
            _FLIPS[0] -= 1

    def stretch(self, factor, dim: int, *, about_point=None, about_edge=None) -> Placement:
        f = _value(factor, "stretch")

        def func(points):
            points[:, dim] *= f
            return points

        L = np.eye(3) if not is_expr(f) else np.eye(3).astype(object)
        L[dim, dim] = f
        return self.apply_points_function_about_point(func, about_point, about_edge, linear=L)

    def apply_matrix(self, matrix, *, about_point=None, about_edge=None) -> Placement:
        if about_point is None and about_edge is None:
            about_point = C.ORIGIN
        from .handle import is_view

        full_matrix = np.identity(3)
        matrix = np.array(matrix)
        if matrix.dtype == object:
            matrix = np.vectorize(partial(_value, what="apply_matrix"), otypes=[object])(matrix)
            if any(is_expr(v) for v in matrix.reshape(-1)):
                if is_view(self):
                    _outlines_follow(self, "apply_matrix by a matrix that follows values")
                full_matrix = full_matrix.astype(object)
            else:
                matrix = matrix.astype(float)
        full_matrix[: matrix.shape[0], : matrix.shape[1]] = matrix
        return self.apply_points_function_about_point(lambda points: np.dot(points, full_matrix.T), about_point,
                                                      about_edge, linear=full_matrix)

    def stretch_about_point(self, factor, dim: int, point) -> Placement:
        return self.stretch(factor, dim, about_point=point)

    def center(self) -> Placement:
        self._put(-self.get_center())
        self._at_plot_point(None)
        return self

    def align_on_border(self, direction, buff=C.DEFAULT_MOBJECT_TO_EDGE_BUFFER) -> Placement:
        theme = current_theme()
        direction = _direction(direction)
        target_point = np.sign(direction) * (theme.frame_x_radius, theme.frame_y_radius, 0)
        point_to_align = self.get_critical_point(direction)
        shift_val = target_point - point_to_align - buff * np.array(direction)
        shift_val = shift_val * abs(np.sign(direction))
        self._put(shift_val)
        self._off_plot_point(np.flatnonzero(direction))
        return self

    def to_corner(self, corner=C.DL, buff=C.DEFAULT_MOBJECT_TO_EDGE_BUFFER) -> Placement:
        return self.align_on_border(corner, buff)

    def to_edge(self, edge=C.LEFT, buff=C.DEFAULT_MOBJECT_TO_EDGE_BUFFER) -> Placement:
        return self.align_on_border(edge, buff)

    def _at_plot_point(self, target, mask=(1, 1, 1)):
        """Placed at `target`: fades with it at the edge of a live plot, on the same nodes as the
        placement, and no longer with what it stood at before. A played move ends at a place
        that holds, so it only leaves the fade before it."""
        opacity = None if _handle.is_view(self) else target.__dict__.get("_plot_opacity") if isinstance(target, Placement) \
            else getattr(target, "_plot_opacity", None)
        if opacity is None:
            if self.__dict__.get("_plot_opacity") is None:
                return
            if not (mask[0] and mask[1]):
                return self._off_plot_point(np.flatnonzero(mask))
        if getattr(self, "_plot_place", None) is None:
            self._plot_place = object()  # names this handle's fade on its nodes
        self._plot_opacity = opacity
        for m in self._carriers():
            m._fade_at(self._plot_place, opacity)

    def _off_plot_point(self, dims) -> None:
        """Placed at numbers along `dims`: the fade goes once nothing of the place is the plot's."""
        if getattr(self, "_plot_opacity", None) is not None:
            at = self.get_center()
            if not any(is_expr(at[k]) for k in (0, 1) if k not in dims):  # else the rest of it is still
                self._at_plot_point(None)

    def _fade_at(self, place, opacity) -> None:
        """This handle's node under the fade of each place it stands at: its own, a group's."""
        from .handle import is_view

        node, moving = self.node, is_view(self)
        own, fades, drawn = getattr(self, "_plot_fades", None) or (None, {}, None)
        now = node.base("opacity")
        if not fades or not moving and now is not drawn and (is_expr(now) or is_expr(drawn) or now != drawn):
            own, fades = now, {}  # its author's
        fades = {k: v for k, v in fades.items() if k is not place} | ({} if opacity is None else {place: opacity})
        drawn = own
        for v in fades.values():
            drawn = drawn * v
        if moving:
            self._values["opacity"] = fold(drawn),
            builder = self._vs.builder  # the node's opacity follows the plot: what holds after is the change of it
            builder._mapped_props = (*type(builder)._mapped_props, "opacity")
        else:
            node.opacity = drawn
            drawn = node.base("opacity")
        self._plot_fades = own, fades, drawn

    def next_to(self, mobject_or_point, direction=C.RIGHT, buff=C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER,
                aligned_edge=C.ORIGIN, submobject_to_align=None, index_of_submobject_to_align=None,
                coor_mask=np.array([1, 1, 1]), align: str | None = None) -> Placement:
        """Manim's. `align="baseline"` puts what stands to the left or the right on one line with it, as in a
        sentence, where the middles of "up" and "gap" level would not: words with words by their baselines (of
        several lines the first), and a dot or an arrow with words at the middle of their small letters."""
        if align is not None:
            _check_line(align, mobject_or_point, direction, aligned_edge)
        np_direction = _direction(direction)
        np_aligned_edge = _direction(aligned_edge)
        if isinstance(mobject_or_point, Placement):
            mob = mobject_or_point
            target_aligner = mob[index_of_submobject_to_align] if index_of_submobject_to_align is not None else mob
            target_point = target_aligner.get_critical_point(np_aligned_edge + np_direction)
            plain_reads.note(target_aligner, "get_critical_point", (np_aligned_edge + np_direction,), {},
                             target_point, 2)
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
            if align is not None:
                own, target = baseline.level(aligner, target_aligner)
        # Componentwise, so an expression buff adds nothing along a direction or mask of 0 (no depth from a
        # horizontal move): `mul` keeps 0 * x = 0
        d, mask = target_point - point_to_align, np.broadcast_to(np.asarray(coor_mask), (3,))  # as numpy broadcasts
        if align is not None:
            d = [d[0], less(target, own), d[2]]
        self._put(point([mul(add(d[i], mul(np_direction[i], buff)), mask[i]) for i in range(3)]))
        self._at_plot_point(mobject_or_point, coor_mask)
        return self

    def rescale_to_fit(self, length, dim: int, stretch: bool = False, **kwargs) -> Placement:
        old_length = fold(self._worked_out([self.length_over_dim(dim)])[0])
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
        return self.rescale_to_fit(height, self._size_dim("height"), stretch=False, **kwargs)

    def stretch_to_fit_height(self, height, **kwargs) -> Placement:
        return self.rescale_to_fit(height, self._size_dim("height"), stretch=True, **kwargs)

    def scale_to_fit_depth(self, depth, **kwargs) -> Placement:
        return self.rescale_to_fit(depth, self._size_dim("depth"), stretch=False, **kwargs)

    def stretch_to_fit_depth(self, depth, **kwargs) -> Placement:
        return self.rescale_to_fit(depth, self._size_dim("depth"), stretch=True, **kwargs)

    def set_coord(self, value, dim: int, direction=C.ORIGIN) -> Placement:
        with _own_reads_against(value if dim != 2 else None):  # a number's box is planar: its depth reads nothing live
            curr = self.get_coord(dim, direction)
        shift_vect = [0.0, 0.0, 0.0]
        shift_vect[dim] = fold(value - curr)
        self._put(point(shift_vect))
        if not is_expr(value):
            self._off_plot_point([dim])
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
            plain_reads.note(point_or_mobject, "get_critical_point", (aligned_edge,), {}, target, 2)
        else:
            if hasattr(point_or_mobject, "type_scale"):  # a layout's `Area`
                raise TypeError(f"move_to({point_or_mobject._label()}): an area is a rectangle, not a point: "
                                "`mob.place_in(area)`, or `mob.animate.place_in(area)` in motion, fits the object to it and puts "
                                "it there (align=P.ORIGIN for the middle)")
            target = as_point(point_or_mobject, "move_to")
        with _own_reads_against(target):
            point_to_align = self.get_critical_point(aligned_edge)
        self._put((target - point_to_align) * np.asarray(coor_mask))
        self._at_plot_point(point_or_mobject, coor_mask)
        return self

    def place_in(self, area, align=C.UL, *, breaks=None) -> Placement:
        """`area.place(mob, align)`, written from the object. `mob.animate.place_in(area)` moves it there from
        where it is, sized as a placement there would size it, whatever size it has now:

            scene.play(race.animate.place_in(page.area("small")))"""
        return area.place(self, align, breaks=breaks)

    def replace(self, mobject, dim_to_match: int = 0, stretch: bool = False) -> Placement:
        boxed = mobject._base_box("points") is not None or mobject._base_box("anchor") is not None
        if not boxed and not mobject.get_num_points() and not mobject._submobjects:
            raise Warning("Attempting to replace mobject with no points")
        if stretch:
            self.stretch_to_fit_width(mobject.width)
            self.rescale_to_fit(mobject._picture_height(), 1, stretch=True)
        else:
            self.rescale_to_fit(mobject.length_over_dim(dim_to_match), dim_to_match, stretch=False)
        self.shift(self._worked_out(mobject.get_center() - self.get_center()))
        self._at_plot_point(mobject)
        return self

    def surround(self, mobject, dim_to_match: int = 0, stretch: bool = False, buff=C.MED_SMALL_BUFF) -> Placement:
        self.replace(mobject, dim_to_match, stretch)
        length = mobject.length_over_dim(dim_to_match)
        self.scale((length + buff) / length)
        off = self._worked_out(mobject.get_center() - self.get_center())
        # A part that follows another keeps its distance, so that the middle has moved with the size.
        if any(_reads_another(getattr(m, "_real", m)) for m in self._carriers()) if any(map(is_expr, off)) else max(map(abs, off)) > 1e-9:
            self.shift(off)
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
        size, angle, axis = mm.onto_ends(curr_start, curr_end, start, end)
        if self._put_at_once(curr_start, start, size, angle, axis):
            return self
        self.scale(size, about_point=curr_start)
        self.rotate(angle, about_point=curr_start, axis=axis)
        self.shift(start - curr_start)
        return self

    def _put_at_once(self, curr_start, start, size, angle, axis) -> bool:
        """Whether the three edits of `put_start_and_end_on` were made as one: a path's to say (`VMobject`)."""
        return False

    def _put_start_and_end_on_expressions(self, curr_start, curr_end, start, end) -> Placement:
        """Manim's scale about the start, turn and shift, where an end or the path is an
        expression (an expression path, AD6): in the plane, the scale and turn that take
        the current vector `c` to the target `t` are one linear map, the complex product
        by `t / c`, whose entries are expressions, and Manim's uniform scale `|t| / |c|`
        along z. A vector off the plane would turn about an axis that varies, and is
        refused."""
        c = [less(curr_end[d], curr_start[d]) for d in range(3)]
        t = [less(end[d], start[d]) for d in range(3)]
        c[2], t[2] = settled(c[2]), settled(t[2])
        if any(is_expr(v) or abs(v) > 1e-12 for v in (c[2], t[2])):
            raise TypeError("put_start_and_end_on: an end that is an expression is placed in the plane of the screen "
                            "(the turn about an axis that varies has no linear form); give the start and the end "
                            "the same z as the path's")
        if any(map(is_expr, (*c, *t))):
            _outlines_follow(self, "put_start_and_end_on by ends that follow values")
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
        return self.rescale_to_fit(mobject.height, self._size_dim("height"), **kwargs)

    def match_depth(self, mobject, **kwargs) -> Placement:
        return self.rescale_to_fit(mobject.depth, self._size_dim("depth"), **kwargs)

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
            plain_reads.note(mobject_or_point, "get_critical_point", (direction,), {}, p, 2)
        else:
            p = as_point(mobject_or_point, "align_to")
        for dim in range(3):
            if direction[dim] != 0:
                self.set_coord(p[dim], dim, direction)
        return self

    @_among_themselves
    def arrange(self, direction=C.RIGHT, buff=C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER, center: bool = True,
                **kwargs) -> Placement:
        in_layout = center and item_group_above(self.__dict__.get("_real", self)) is not None
        at = self.get_center() if in_layout else None
        worded = [m._line_words() is not None for m in self._submobjects] if kwargs.get("align") is not None else ()
        for k, (m1, m2) in enumerate(zip(self._submobjects[:-1], self._submobjects[1:], strict=True)):
            if any(worded) and not any(worded[k:k + 2]):  # two drawings in a row of words have their middles level
                m2.next_to(m1, direction, buff, **{name: v for name, v in kwargs.items() if name != "align"})
            else:
                m2.next_to(m1, direction, buff, **kwargs)
        if at is not None:  # in a layout, which places the item it is or is in
            self.shift(at - self.get_center())
        elif center:
            self.center()
        return self

    @_among_themselves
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

        from .membership import keeps_placed

        rect = BackgroundRectangle(self, color=color, fill_opacity=opacity, **kwargs)
        self.add_to_back(rect)
        if keeps_placed(rect):  # its hook converted it (#62), as `add_as_drawn` reads it
            self.background_rectangle = rect
            return self
        try:
            chain = scene_affine(rect)
            if chain is not None:  # x -> A^-1 (x - b): its offset, then its points and offset by A^-1
                A, b = chain
                Ai = inverse(A)
                rect._move_translation([less(0.0 if t is None else t, b[i]) for i, t in enumerate(rect._T)])
                rect._affine_own(lambda p: p @ Ai.T, Ai, np.zeros(3))
        except BaseException:
            self.remove(rect)
            raise
        self.background_rectangle = rect
        return self

    @property
    def placement(self):
        """Where it stands, how it is turned and how large, on this line of the script. Given back, it undoes every
        move, turn and change of size since, `place_in` among them; what changed inside it stays changed.

            home = system.placement
            scene.play(system.animate.scale(.5).to_corner(P.UL))
            scene.play(system.animate.set(placement=home))

        It fits the object itself and one drawn alike, a copy say: `small = system.copy().scale(.5).to_corner(P.UL)`,
        then `system.animate.set(placement=small.placement)`. It turns the short way round. An object that follows a
        value goes on following it. A `VGroup` has no place of its own: each member goes back to its own, one that came
        in since goes along with the first of the others, and one that has left stays where it is."""
        from .pose import taken

        return taken(self)

    @placement.setter
    def placement(self, placement) -> None:
        from .pose import give

        give(self, placement)

    def set(self, **kwargs) -> Placement:
        light = {w: kwargs.pop(w) for w in ("emission", "emission_strength", "unlit") if w in kwargs}
        if "opacity" in kwargs and not hasattr(self, "opacity"):  # which an attribute of that name would not change
            self.set_opacity(kwargs.pop("opacity"))
        # Together, in whatever order they are written; and a line that is light takes a colour once it is a drawing.
        if drawn := light.get("emission", "") is None:
            self._shines(**light)
        for attr, value in kwargs.items():
            setattr(self, attr, value)
        if light and not drawn:
            self._shines(**light)
        return self



plain_reads.install(Placement)
at_line.install(Placement)


def put(h) -> None:
    """`h` was moved to a place: what it, and each that moved with it, was shifted by before is no
    offset any more."""
    if not _handle.is_view(h):
        for m in h._carriers():
            note_shift(m)


def _groups(m, anchors: bool) -> list:
    """`m._placed_groups(anchors)`, once while one asker is `looking`, unless some handle's members change on the way (a
    read may declare an equation's glyphs)."""
    held = reading.groups
    if held is None:
        return m._placed_groups(anchors)
    got = held.get((id(m), anchors))
    if got is None or got[0] != _handle.MEMBERSHIP[0]:
        groups = m._placed_groups(anchors)
        got = held[id(m), anchors] = _handle.MEMBERSHIP[0], groups, m
    return got[1]


def _items_whole(h) -> list:
    """`(item, its group)` for `h`, or for each it holds, that is an item of a layout drawn with
    several nodes: a shift moves the item in the layout, which its pieces' own places do not say
    (the slot boxes them wherever they are)."""
    out, seen, stack = [], set(), [h]
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        group = item_group(m)
        if group is not None:
            out.append((m, group))
        elif m.node is None:
            stack += members_now(m)
    return out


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


def _value(v, what: str):
    """A factor or an angle of a base edit: a number, or a value that follows something, which the object's node (or,
    where its points follow values already, its points) then holds."""
    v = fold(v)
    if not is_expr(v):
        return _linear_number(v, what)
    if _IN_CALL:
        _refuse_animated(v)
    if v.has_param or v.has_loop:
        raise TypeError(f"{what} by {v._shown()}, which is the argument of a function being traced: it has a value only "
                        "inside that function. Give a number, or a value that follows something (`tracker.value`, "
                        "`P.time()`)")
    refuse_captured(what, v)
    return v


def _refuse_animated(v) -> None:
    """In a baked call, a factor or an angle that is an expression (`v`) is a value the call read
    and the source did not serve: that read's refusal (`Call.check_unserved`), naming it. Its
    callers read `_IN_CALL` first."""
    if (call := CALL.get()) is not None and call.unserved is not None:
        call.refuse(call.unserved)


def refuse_captured(what: str, *values) -> None:
    """Refuses a base edit by a read of the state at a clip's start, which no base holds."""
    for e in X.leaves(*(v for v in values if is_expr(v))):
        if e.op == X.Op.Read and getattr(e.owner, "captured", False):
            raise TypeError(f"{what} would read {e.owner!r}, a captured read (the state at a clip's start). It belongs to a "
                            "clip's expression (`.animate`, a progress clip); an object's base state takes live reads: "
                            "read the other object through `mob.live`, or without captured=True")


def _linear_number(v, what: str) -> float:
    """A factor or an angle that must be a number."""
    v = fold(v)
    if isinstance(v, (int, float, np.integer, np.floating)):
        return float(v)
    if is_expr(v):
        raise TypeError(f"`.animate.{what}` by a value that follows something ({v._shown()}): an animation ends at a "
                        f"number. Write `mob.{what}(value)` before the film and play what the value follows "
                        "(`tracker.animate.set_value(...)`)")
    raise TypeError(f"{what}: a number, not {type(v).__name__}")


def _outlines_follow(handle, what: str) -> None:
    """Lets the points of every path of `handle` follow values (`VMobject._bend`), for an edit that no node's turn and
    size say; refused, before anything changes, where the build draws an outline."""
    from .handle import is_view

    carriers = handle._carriers()
    if is_view(handle):  # an animation's: it moves points that follow values, and makes none
        if any(not getattr(m, "_expression_path", False) for m in carriers):
            raise TypeError(f"{what}, under `.animate`: an animation ends at numbers. Write it before the film, and play what "
                            "the values follow (`tracker.animate.set_value(...)`)")
        return
    for m in carriers:
        if not getattr(m, "_PATH", False):
            raise TypeError(f"{what} would bend the outline of {m!r}, which the build draws: give it a turn and a size "
                            "of its own, `mob.rotate(value)` and `mob.scale(value)`")
    for m in carriers:
        m._bend()


def _joined(groups: list) -> list:
    """Point groups under one and the same live map (what a turned group holds) as one, whose middle is known where the
    whole is even."""
    if len(groups) < 2 or not any(isinstance(a, Placed) for a, _ in groups):
        return groups
    out: dict = {}
    for k, (a, off) in enumerate(groups):
        if not isinstance(a, Placed):
            out[k] = (a, off)
            continue
        same = tuple(id(v) if is_expr(v) else v for v in (*a.M.reshape(-1), *a.c, *off))
        held = out.get(same)
        out[same] = (a if held is None else Placed(np.concatenate([held[0].points, a.points]), a.M, a.c, a.size), off)
    return list(out.values())


def _with(v: Lin, o) -> Lin:
    """`v` moved by the expression `o` (or by nothing, None)."""
    return Lin(v.c, o if v.e is None else (v.e if o is None else v.e + o))


_LEAST, _GREATEST = np.minimum.reduce, np.maximum.reduce


def _end(a: np.ndarray, off, dim: int, take_min: bool) -> Lin:
    if isinstance(a, Placed):
        return _with(a.end(dim, take_min), off[dim])
    if a.dtype != object:
        return Lin((_LEAST if take_min else _GREATEST)(np.asarray(a)[:, dim]), off[dim])
    col = a[:, dim]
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


def _plain_extremum(column: np.ndarray, key) -> float:
    """`_extremum` of one group of numbers."""
    if key < 0:
        return float(np.minimum.reduce(column))
    if key == 0:
        return (float(np.minimum.reduce(column)) + float(np.maximum.reduce(column))) / 2
    return float(np.maximum.reduce(column))


def _extremum(groups, dim: int, key) -> Lin:
    if key < 0:
        return lin_reduce([_end(a, off, dim, True) for a, off in groups], True)
    if key == 0:
        if len(groups) == 1 and isinstance(a := groups[0][0], Placed) and (middle := a.middle(dim)) is not None:
            return _with(_lin(middle), groups[0][1][dim])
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
    a, off = [g for g in groups if len(g[0])][index]
    pts = _stack([(a[index].reshape(1, 3), off)])
    return point(list(pts[0])) if pts.dtype == object else np.array(pts[0])


def _guard_family(handle) -> None:
    _handle.guard_family(handle)
