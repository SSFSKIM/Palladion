"""The handle: a Python object standing for nodes of the scene (C3 AD2, contract Z4).

A handle holds its core node as `handle.node`, made when the handle is constructed,
and stands for that node for the whole scene. Manim's names live on the handle and
the core's on the node, so neither shadows the other: `mob.scale(2)` is Manim's
method, `mob.node.scale` the core's property. A collection (`Group`, `VGroup`) has no
node (`node` is `None`): it is an ordered set of handles that owns nothing.

Every handle has Manim's family: `submobjects`, the handles it was given with `add`.
Family is a matter of handles; the nodes of a family stay where they are (top-level
nodes are children of the scene's root), so one node may be in several groups. An
**owner** is the exception the engine needs: its node is a core group whose children
are its members' nodes (a layout container, an in-world plane, a typeset node with
its glyphs). `scene.add`, the timeline and every vocabulary class expand a handle to
the nodes it stands for (`scene_nodes`).

Placement, reads, style, grouping and copying keep Manim's names, parameters and
arithmetic (ported from `manim/mobject/mobject.py` of Manim CE 0.20.1, MIT, licence in
MANIM-LICENSE.txt beside this file). They are written on four primitives each kind of
handle supplies (Z4):

- `_point_groups(anchors)`: its own points in scene coordinates, as a list of
  `(array, offset)`: a constant n×3 array plus a translation whose components are
  `None` or expressions. `anchors=True` gives the points Manim's placement reduces
  (a path's anchors), `False` every point (widths, heights).
- `_shift_own(v)` and `_affine_own(func, L, about)`: a base edit of its own geometry,
  `func` being Manim's function of the points and `L` its constant linear part.
- `_geometry_children()`: the members a base edit reaches through their own geometry
  (an owner whose node's transform carries its members has none).

Reads reduce points plus translation: numbers when both are constants, expressions
otherwise (AD3). Manim reduces two point sets (AD4): `get_critical_point` and what is
built on it (`get_center`, `move_to`, `next_to`, ...) take the anchors of a
`VMobject` family and every point of a `Group`; `length_over_dim` (`width`,
`height`, ...) takes every point of every family.
"""

from __future__ import annotations

import random
from functools import reduce

import numpy as np

from palladion.core import Node
from palladion.theme import constants as C
from palladion.theme.default import current_theme

from . import manim_math as mm
from .style import StyleMixin
from .values import Lin, as_point, constant, fold, lin_mid, lin_reduce, lin_sub, point


class Mobject(StyleMixin):
    """A handle standing for one node; `Mobject(node)` wraps a core node.

    A wrapped node's geometry is the build's: Python edits its transform (a shift
    moves its translation) and cannot read its extent.
    """

    _BOUNDARY_ANCHORS = False  # Manim's Mobject: get_points_defining_boundary is every point
    _VECTOR = False  # a VMobject in Manim's sense: a VGroup may hold it
    _VECTOR_MEMBERS = False  # a VGroup: its submobjects are VMobjects

    def __init__(self, node: Node | None):
        if not isinstance(node, Node):
            raise TypeError(f"a handle stands for a core node, not {type(node).__name__}")
        self.node = node
        self._init_family()

    def _init_family(self) -> None:
        self.submobjects: list[Mobject] = []
        self._style_init()

    @property
    def key(self) -> str | None:
        return None if self.node is None else self.node.key

    def __repr__(self) -> str:
        k = f" key={self.key!r}" if self.key is not None else ""
        return f"<{type(self).__name__}{k}>"

    # -- the four primitives (Z4) ------------------------------------------------------
    def _point_groups(self, anchors: bool) -> list:
        raise TypeError(f"{type(self).__name__} wraps a {self.node.type_name} node whose extent is the build's: "
                        "Python cannot read it")

    def _carries(self) -> bool:
        """Whether a base edit of the family reaches this handle's own geometry."""
        return self.node is not None

    def _shift_own(self, v) -> None:
        self._frame_edit(np.identity(3), None, v)

    def _affine_own(self, func, L, about) -> None:
        self._frame_edit(L, about, None)

    def _geometry_children(self) -> list:
        return self.submobjects

    # A wrapped node: its transform holds the edits.
    def _frame_edit(self, L, about, v) -> None:
        from .frame import frame_of

        frame_of(self).edit(L, about, v)

    # -- family ------------------------------------------------------------------------
    def _assert_valid_submobjects(self, mobjects) -> None:
        for i, m in enumerate(mobjects):
            if not isinstance(m, Mobject) or (self._VECTOR_MEMBERS and not m._VECTOR):
                if isinstance(m, Node):
                    raise TypeError(f"{type(self).__name__} takes handles, not core nodes: wrap it as Mobject(node)")
                need = "VMobject" if self._VECTOR_MEMBERS else "Mobject"
                hint = " You can try adding this value into a Group instead." if isinstance(m, Mobject) else ""
                raise TypeError(f"Only values of type {need} can be added as submobjects of {type(self).__name__}, "
                                f"but the value {m!r} (at index {i}) is of type {type(m).__name__}.{hint}")
            if m is self:
                raise ValueError(f"Cannot add {type(self).__name__} as a submobject of itself (at index {i}).")

    def add(self, *mobjects) -> Mobject:
        self._assert_valid_submobjects(mobjects)
        self.submobjects = mm.list_update(self.submobjects, mm.remove_list_redundancies(list(mobjects)))
        return self

    def insert(self, index: int, mobject) -> None:
        self._assert_valid_submobjects([mobject])
        self.submobjects.insert(index, mobject)

    def add_to_back(self, *mobjects) -> Mobject:
        self._assert_valid_submobjects(mobjects)
        self.remove(*mobjects)
        self.submobjects = list(dict.fromkeys(mobjects)) + self.submobjects
        return self

    def remove(self, *mobjects) -> Mobject:
        for m in mobjects:
            if any(s is m for s in self.submobjects):
                self.submobjects.remove(m)
        return self

    def split(self) -> list:
        return ([self] if self._has_own_points() else []) + list(self.submobjects)

    def __getitem__(self, value):
        parts = self.split()
        if isinstance(value, slice):
            return self.get_group_class()(*parts[value])
        return parts[value]

    def __iter__(self):
        return iter(self.split())

    def __len__(self) -> int:
        return len(self.split())

    def get_group_class(self):
        from .collection import Group

        return Group

    def get_family(self, recurse: bool = True) -> list:
        return mm.remove_list_redundancies([self] + [m for s in self.submobjects for m in s.get_family()])

    def family_members_with_points(self) -> list:
        return [m for m in self.get_family() if m._has_own_points()]

    def sort(self, point_to_num_func=lambda p: p[0], submob_func=None) -> Mobject:
        if submob_func is None:
            def submob_func(m):
                return constant(point_to_num_func(m.get_center()), "sort")
        self.submobjects.sort(key=submob_func)
        return self

    def shuffle(self, recursive: bool = False) -> None:
        if recursive:
            for s in self.submobjects:
                s.shuffle(recursive=True)
        random.shuffle(self.submobjects)

    def invert(self, recursive: bool = False) -> None:
        if recursive:
            for s in self.submobjects:
                s.invert(recursive=True)
        self.submobjects.reverse()

    def arrange_submobjects(self, *args, **kwargs) -> Mobject:
        return self.arrange(*args, **kwargs)

    def sort_submobjects(self, *args, **kwargs) -> Mobject:
        return self.sort(*args, **kwargs)

    def shuffle_submobjects(self, *args, **kwargs) -> None:
        return self.shuffle(*args, **kwargs)

    def family_nodes(self) -> list[Node]:
        """The nodes this handle stands for, in Manim's paint order (the family's): its node,
        then its submobjects' (an owner's members come with its node)."""
        out: list[Node] = []
        seen: set[int] = set()

        def walk(m: Mobject) -> None:
            if m.node is not None and id(m.node) not in seen:
                seen.add(id(m.node))
                out.append(m.node)
            if not m._owns_members():
                for s in m.submobjects:
                    walk(s)

        walk(self)
        return out

    def scene_nodes(self) -> list[Node]:
        """What `scene.add` adds for this handle: its family's nodes that are not an owner's members."""
        return [n for n in self.family_nodes() if n.parent is None]

    def _owns_members(self) -> bool:
        """An owner's members' nodes are its node's children: they come with it."""
        return False

    # -- copy ----------------------------------------------------------------------------
    def copy(self) -> Mobject:
        """A new handle, and a new node with the same values, for this one and each of its
        family; identities are new (a copy is unkeyed) and the family's sharing is kept."""
        from .copying import copy_handle

        return copy_handle(self, {})

    def deepcopy(self) -> Mobject:
        return self.copy()

    def __deepcopy__(self, memo):
        from .copying import copy_handle

        return copy_handle(self, memo)

    # -- what reads reduce ---------------------------------------------------------------
    def _has_own_points(self) -> bool:
        if type(self)._point_groups is Mobject._point_groups:  # a wrapped node has geometry, the build's
            return True
        return bool(self._carries() and any(len(a) for a, _ in self._point_groups(False)))

    def _geometry_family(self) -> list:
        return mm.remove_list_redundancies([self] + [m for s in self._geometry_children()
                                                     for m in s._geometry_family()])

    def _carriers(self) -> list:
        return [m for m in self._geometry_family() if m._carries()]

    def _boundary_groups(self) -> list:
        if self._BOUNDARY_ANCHORS:  # a VMobject: the anchors of its family
            return [g for m in self._carriers() for g in m._point_groups(True)]
        return self._all_groups()

    def _all_groups(self) -> list:
        """Manim's `get_all_points`: own points, then each submobject's, a member reached
        twice counted twice (as `get_merged_array` counts it)."""
        own = self._point_groups(False) if self._carries() else []
        return own + [g for s in self._geometry_children() for g in s._all_groups()]

    def get_points_defining_boundary(self) -> np.ndarray:
        return _stack(self._boundary_groups())

    def get_all_points(self) -> np.ndarray:
        return _stack(self._all_groups())

    def get_num_points(self) -> int:
        return sum(len(a) for a, _ in self._point_groups(False)) if self._carries() else 0

    def has_points(self) -> bool:
        return self.get_num_points() > 0

    def has_no_points(self) -> bool:
        return not self.has_points()

    def _own_points(self) -> np.ndarray:
        return _stack(self._point_groups(False) if self._carries() else [])

    def throw_error_if_no_points(self) -> None:
        if self.has_no_points():
            raise Exception(f"Cannot call Mobject.{_caller()} for a Mobject with no points")

    # -- reads (the `read` family) -------------------------------------------------------
    def get_extremum_along_dim(self, points=None, dim: int = 0, key: float = 0):
        groups = self._boundary_groups() if points is None else [(np.asarray(points, dtype=float), (None,) * 3)]
        return _extremum(groups, dim, key).value()

    def get_critical_point(self, direction):
        direction = _direction(direction)
        groups = [g for g in self._boundary_groups() if len(g[0])]
        if not groups:
            return np.zeros(3)
        return point([_extremum(groups, d, direction[d]).value() for d in range(3)])

    def get_edge_center(self, direction):
        return self.get_critical_point(direction)

    def get_corner(self, direction):
        return self.get_critical_point(direction)

    def get_center(self):
        return self.get_critical_point(np.zeros(3))

    def get_center_of_mass(self):
        groups = [g for g in self._all_groups() if len(g[0])]
        n = sum(len(a) for a, _ in groups)
        if all(all(e is None for e in off) for _, off in groups):
            return np.apply_along_axis(np.mean, 0, _stack(groups))
        return point([sum((np.sum(a[:, d]) + (0 if off[d] is None else len(a) * off[d]) for a, off in groups)) / n
                      for d in range(3)])

    def get_boundary_point(self, direction):
        direction = _direction(direction)
        groups = [g for g in self._boundary_groups() if len(g[0])]
        offsets = {tuple(id(e) for e in off) for _, off in groups}
        if len(offsets) == 1:  # one translation: the choice is the constant points'
            allp = np.concatenate([a for a, _ in groups])
            off = groups[0][1]
            p = allp[np.argmax(np.dot(allp, direction))]
            return point([p[d] if off[d] is None else off[d] + p[d] for d in range(3)])
        pts = _stack(groups)
        dots = [constant(sum(p[d] * direction[d] for d in range(3)), "get_boundary_point") for p in pts]
        return point(list(pts[int(np.argmax(dots))]))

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

    def _reduce_across_dimension(self, take_min: bool, dim: int) -> Lin:
        own = [g for g in (self._point_groups(False) if self._carries() else []) if len(g[0])]
        kids = self._geometry_children()
        if not kids and not own:
            return Lin(0.0)
        rv = lin_reduce([_end(a, off, dim, take_min) for a, off in own], take_min) if own else None
        for k in kids:
            v = k._reduce_across_dimension(take_min, dim)
            rv = v if rv is None else lin_reduce([v, rv], take_min)
        return rv

    def reduce_across_dimension(self, reduce_func, dim: int):
        if reduce_func not in (min, max, np.min, np.max):
            raise TypeError("reduce_across_dimension takes min or max")
        return self._reduce_across_dimension(reduce_func in (min, np.min), dim).value()

    def length_over_dim(self, dim: int):
        return lin_sub(self._reduce_across_dimension(False, dim), self._reduce_across_dimension(True, dim)).value()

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

    def set_width(self, value) -> Mobject:
        self.width = value
        return self

    def set_height(self, value) -> Mobject:
        self.height = value
        return self

    def set_depth(self, value) -> Mobject:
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
        self.throw_error_if_no_points()
        return _row(self._point_groups(False), 0)

    def get_end(self):
        self.throw_error_if_no_points()
        return _row(self._point_groups(False), -1)

    def get_start_and_end(self):
        return self.get_start(), self.get_end()

    def point_from_proportion(self, alpha):
        raise NotImplementedError("Please override in a child class.")

    def proportion_from_point(self, point):
        raise NotImplementedError("Please override in a child class.")

    # -- base edits (the `place` family) -------------------------------------------------
    def shift(self, *vectors) -> Mobject:
        total = reduce(lambda a, b: a + b, [as_point(v, "shift") for v in vectors])
        for m in self._carriers():
            m._shift_own(total)
        return self

    def apply_points_function_about_point(self, func, about_point=None, about_edge=None, *, linear=None):
        """Applies `func` (of an n×3 array of points) about a point to the family's points.
        `linear` is its constant 3×3 linear part, which carries an expression translation."""
        if about_point is None:
            if about_edge is None:
                about_edge = C.ORIGIN
            about_point = self.get_critical_point(about_edge)
        about = as_point(about_point, "about_point")
        about = about.copy() if about.dtype != object else about
        L = np.asarray(linear, dtype=float) if linear is not None else None
        for m in self._carriers():
            m._affine_own(func, L, about)
        return self

    def scale(self, scale_factor, *, about_point=None, about_edge=None) -> Mobject:
        k = _linear_number(scale_factor, "scale")
        return self.apply_points_function_about_point(lambda points: k * points, about_point, about_edge,
                                                      linear=k * np.identity(3))

    def rotate_about_origin(self, angle, axis=C.OUT) -> Mobject:
        return self.rotate(angle, axis, about_point=C.ORIGIN)

    def rotate(self, angle, axis=C.OUT, *, about_point=None, about_edge=None) -> Mobject:
        rot_matrix = mm.rotation_matrix(_linear_number(angle, "rotate"), _direction(axis))
        return self.apply_points_function_about_point(lambda points: np.dot(points, rot_matrix.T), about_point,
                                                      about_edge, linear=rot_matrix)

    def flip(self, axis=C.UP, *, about_point=None, about_edge=None) -> Mobject:
        return self.rotate(C.TAU / 2, axis, about_point=about_point, about_edge=about_edge)

    def stretch(self, factor, dim: int, *, about_point=None, about_edge=None) -> Mobject:
        f = _linear_number(factor, "stretch")

        def func(points):
            points[:, dim] *= f
            return points

        L = np.identity(3)
        L[dim, dim] = f
        return self.apply_points_function_about_point(func, about_point, about_edge, linear=L)

    def apply_matrix(self, matrix, *, about_point=None, about_edge=None) -> Mobject:
        if about_point is None and about_edge is None:
            about_point = C.ORIGIN
        full_matrix = np.identity(3)
        matrix = np.array(matrix)
        if matrix.dtype == object:
            raise TypeError("apply_matrix: a matrix of expressions changes the points with time; write them as "
                            "expressions (an expression path, C3 AD6), which lands with V1's schema")
        full_matrix[: matrix.shape[0], : matrix.shape[1]] = matrix
        return self.apply_points_function_about_point(lambda points: np.dot(points, full_matrix.T), about_point,
                                                      about_edge, linear=full_matrix)

    def stretch_about_point(self, factor, dim: int, point) -> Mobject:
        return self.stretch(factor, dim, about_point=point)

    def center(self) -> Mobject:
        self.shift(-self.get_center())
        return self

    def align_on_border(self, direction, buff=C.DEFAULT_MOBJECT_TO_EDGE_BUFFER) -> Mobject:
        theme = current_theme()
        direction = _direction(direction)
        target_point = np.sign(direction) * (theme.frame_x_radius, theme.frame_y_radius, 0)
        point_to_align = self.get_critical_point(direction)
        shift_val = target_point - point_to_align - buff * np.array(direction)
        shift_val = shift_val * abs(np.sign(direction))
        self.shift(shift_val)
        return self

    def to_corner(self, corner=C.DL, buff=C.DEFAULT_MOBJECT_TO_EDGE_BUFFER) -> Mobject:
        return self.align_on_border(corner, buff)

    def to_edge(self, edge=C.LEFT, buff=C.DEFAULT_MOBJECT_TO_EDGE_BUFFER) -> Mobject:
        return self.align_on_border(edge, buff)

    def next_to(self, mobject_or_point, direction=C.RIGHT, buff=C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER,
                aligned_edge=C.ORIGIN, submobject_to_align=None, index_of_submobject_to_align=None,
                coor_mask=np.array([1, 1, 1])) -> Mobject:
        np_direction = _direction(direction)
        np_aligned_edge = _direction(aligned_edge)
        if isinstance(mobject_or_point, Mobject):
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
        point_to_align = aligner.get_critical_point(np_aligned_edge - np_direction)
        self.shift((target_point - point_to_align + buff * np_direction) * np.asarray(coor_mask))
        return self

    def rescale_to_fit(self, length, dim: int, stretch: bool = False, **kwargs) -> Mobject:
        old_length = self.length_over_dim(dim)
        if constant(old_length, "rescale_to_fit") == 0:
            return self
        if stretch:
            self.stretch(length / old_length, dim, **kwargs)
        else:
            self.scale(length / old_length, **kwargs)
        return self

    def scale_to_fit_width(self, width, **kwargs) -> Mobject:
        return self.rescale_to_fit(width, 0, stretch=False, **kwargs)

    def stretch_to_fit_width(self, width, **kwargs) -> Mobject:
        return self.rescale_to_fit(width, 0, stretch=True, **kwargs)

    def scale_to_fit_height(self, height, **kwargs) -> Mobject:
        return self.rescale_to_fit(height, 1, stretch=False, **kwargs)

    def stretch_to_fit_height(self, height, **kwargs) -> Mobject:
        return self.rescale_to_fit(height, 1, stretch=True, **kwargs)

    def scale_to_fit_depth(self, depth, **kwargs) -> Mobject:
        return self.rescale_to_fit(depth, 2, stretch=False, **kwargs)

    def stretch_to_fit_depth(self, depth, **kwargs) -> Mobject:
        return self.rescale_to_fit(depth, 2, stretch=True, **kwargs)

    def set_coord(self, value, dim: int, direction=C.ORIGIN) -> Mobject:
        curr = self.get_coord(dim, direction)
        shift_vect = [0.0, 0.0, 0.0]
        shift_vect[dim] = fold(value - curr)
        self.shift(point(shift_vect))
        return self

    def set_x(self, x, direction=C.ORIGIN) -> Mobject:
        return self.set_coord(x, 0, direction)

    def set_y(self, y, direction=C.ORIGIN) -> Mobject:
        return self.set_coord(y, 1, direction)

    def set_z(self, z, direction=C.ORIGIN) -> Mobject:
        return self.set_coord(z, 2, direction)

    def space_out_submobjects(self, factor: float = 1.5, **kwargs) -> Mobject:
        self.scale(factor, **kwargs)
        for s in self.submobjects:
            s.scale(1.0 / factor)
        return self

    def move_to(self, point_or_mobject, aligned_edge=C.ORIGIN, coor_mask=np.array([1, 1, 1])) -> Mobject:
        aligned_edge = _direction(aligned_edge)
        if isinstance(point_or_mobject, Mobject):
            target = point_or_mobject.get_critical_point(aligned_edge)
        else:
            target = as_point(point_or_mobject, "move_to")
        point_to_align = self.get_critical_point(aligned_edge)
        self.shift((target - point_to_align) * np.asarray(coor_mask))
        return self

    def replace(self, mobject, dim_to_match: int = 0, stretch: bool = False) -> Mobject:
        if not mobject.get_num_points() and not mobject.submobjects:
            raise Warning("Attempting to replace mobject with no points")
        if stretch:
            self.stretch_to_fit_width(mobject.width)
            self.stretch_to_fit_height(mobject.height)
        else:
            self.rescale_to_fit(mobject.length_over_dim(dim_to_match), dim_to_match, stretch=False)
        self.shift(mobject.get_center() - self.get_center())
        return self

    def surround(self, mobject, dim_to_match: int = 0, stretch: bool = False, buff=C.MED_SMALL_BUFF) -> Mobject:
        self.replace(mobject, dim_to_match, stretch)
        length = mobject.length_over_dim(dim_to_match)
        self.scale((length + buff) / length)
        return self

    def put_start_and_end_on(self, start, end) -> Mobject:
        curr_start, curr_end = self.get_start_and_end()
        curr_start, curr_end = _numbers(curr_start, "put_start_and_end_on"), _numbers(curr_end, "put_start_and_end_on")
        curr_vect = curr_end - curr_start
        if np.all(curr_vect == 0):
            raise ValueError("put_start_and_end_on: the start and the end coincide, so there is no direction "
                             "to turn (Manim collapses the points to the start)")
        start, end = as_point(start, "start"), as_point(end, "end")
        target_vect = _numbers(end - start, "put_start_and_end_on")
        axis = (mm.normalize(np.cross(curr_vect, target_vect))
                if np.linalg.norm(np.cross(curr_vect, target_vect)) != 0 else C.OUT)
        self.scale(np.linalg.norm(target_vect) / np.linalg.norm(curr_vect), about_point=curr_start)
        self.rotate(mm.angle_between_vectors(curr_vect, target_vect), about_point=curr_start, axis=axis)
        self.shift(start - curr_start)
        return self

    def match_dim_size(self, mobject, dim: int, **kwargs) -> Mobject:
        return self.rescale_to_fit(mobject.length_over_dim(dim), dim, **kwargs)

    def match_width(self, mobject, **kwargs) -> Mobject:
        return self.match_dim_size(mobject, 0, **kwargs)

    def match_height(self, mobject, **kwargs) -> Mobject:
        return self.match_dim_size(mobject, 1, **kwargs)

    def match_depth(self, mobject, **kwargs) -> Mobject:
        return self.match_dim_size(mobject, 2, **kwargs)

    def match_coord(self, mobject, dim: int, direction=C.ORIGIN) -> Mobject:
        return self.set_coord(mobject.get_coord(dim, direction), dim=dim, direction=direction)

    def match_x(self, mobject, direction=C.ORIGIN) -> Mobject:
        return self.match_coord(mobject, 0, direction)

    def match_y(self, mobject, direction=C.ORIGIN) -> Mobject:
        return self.match_coord(mobject, 1, direction)

    def match_z(self, mobject, direction=C.ORIGIN) -> Mobject:
        return self.match_coord(mobject, 2, direction)

    def align_to(self, mobject_or_point, direction=C.ORIGIN) -> Mobject:
        direction = _direction(direction)
        if isinstance(mobject_or_point, Mobject):
            p = mobject_or_point.get_critical_point(direction)
        else:
            p = as_point(mobject_or_point, "align_to")
        for dim in range(3):
            if direction[dim] != 0:
                self.set_coord(p[dim], dim, direction)
        return self

    def arrange(self, direction=C.RIGHT, buff=C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER, center: bool = True,
                **kwargs) -> Mobject:
        for m1, m2 in zip(self.submobjects[:-1], self.submobjects[1:], strict=True):
            m2.next_to(m1, direction, buff, **kwargs)
        if center:
            self.center()
        return self

    def arrange_in_grid(self, rows=None, cols=None, buff=C.MED_SMALL_BUFF, cell_alignment=C.ORIGIN,
                        row_alignments=None, col_alignments=None, row_heights=None, col_widths=None,
                        flow_order: str = "rd", **kwargs) -> Mobject:
        mobs = self.submobjects.copy()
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
        measured_heights = [max(_size(grid[r][c], 1) for c in range(cols)) for r in range(rows)]
        measured_widths = [max(_size(grid[r][c], 0) for r in range(rows)) for c in range(cols)]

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
                    corners = np.array([x * C.RIGHT + y * C.UP, (x + widths[c]) * C.RIGHT + (y + heights[r]) * C.UP])
                    target = point([_extremum([(corners, (None,) * 3)], d, alignment[d]).value() for d in range(3)])
                    grid[r][c].move_to(target, alignment)
                x += widths[c] + buff_x
            y += heights[r] + buff_y
        self.move_to(start_pos)
        return self

    def repeat(self, count: int) -> Mobject:
        for m in self.family_members_with_points():
            m._repeat_points(count)
        return self

    def _repeat_points(self, count: int) -> None:
        raise TypeError(f"{type(self).__name__} has no points to repeat")

    def reverse_points(self) -> Mobject:
        for m in self.family_members_with_points():
            m._reverse_points()
        return self

    def _reverse_points(self) -> None:
        raise TypeError(f"{type(self).__name__} has no points to reverse")

    def add_background_rectangle(self, color=None, opacity: float = 0.75, **kwargs):
        raise NotImplementedError("add_background_rectangle stands on BackgroundRectangle, which V4 builds")

    def set(self, **kwargs) -> Mobject:
        for attr, value in kwargs.items():
            setattr(self, attr, value)
        return self


def family_nodes(mobjects, what: str) -> list[Node]:
    """The nodes `mobjects` stand for, in order (`Mobject.family_nodes`); a TypeError at
    the author's line names that `what` takes handles."""
    out: list[Node] = []
    seen: set[int] = set()
    for m in mobjects:
        if not isinstance(m, Mobject):
            if isinstance(m, Node):
                raise TypeError(f"{what} takes handles, not core nodes: wrap it as Mobject(node)")
            raise TypeError(f"{what}: {type(m).__name__} is not a mobject")
        for n in m.family_nodes():
            if id(n) not in seen:
                seen.add(id(n))
                out.append(n)
    return out


def scene_nodes(mobjects, what: str) -> list[Node]:
    """What `scene.add` adds for `mobjects`: their nodes that are not an owner's members."""
    return [n for n in family_nodes(mobjects, what) if n.parent is None]


def node_of(mobject, what: str) -> Node:
    """The one node a handle stands for, or a TypeError at the author's line."""
    nodes = family_nodes([mobject], what)
    if mobject.node is None or len(nodes) != 1:
        raise TypeError(f"{what} acts on one node: {type(mobject).__name__} stands for {len(nodes)}")
    return mobject.node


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


def _numbers(p, what: str) -> np.ndarray:
    if isinstance(p, np.ndarray) and p.dtype != object:
        return p
    return np.array([constant(c, what) for c in p])


def _linear_number(v, what: str) -> float:
    """A factor or an angle of a base edit: it changes the points, so it is a number.
    An expression there is a path whose points vary: the expression path (AD6)."""
    v = fold(v)
    if isinstance(v, (int, float, np.integer, np.floating)):
        return float(v)
    if hasattr(v, "has_time"):
        raise TypeError(f"{what} by an expression ({v!r}) makes the points vary: write the points as expressions "
                        "(an expression path, C3 AD6), which lands with V1's schema, or animate it on the timeline")
    raise TypeError(f"{what}: a number, not {type(v).__name__}")


def _end(a: np.ndarray, off, dim: int, take_min: bool) -> Lin:
    col = a[:, dim]
    return Lin(np.min(col) if take_min else np.max(col), off[dim])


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
        return np.zeros((0, 3))
    if all(all(e is None for e in off) for _, off in groups):
        return np.concatenate([a for a, _ in groups]) if len(groups) > 1 else np.array(groups[0][0])
    rows = []
    for a, off in groups:
        for p in a:
            rows.append(point([p[d] if off[d] is None else off[d] + p[d] for d in range(3)]))
    out = np.empty((len(rows), 3), dtype=object)
    for i, r in enumerate(rows):
        out[i] = list(r)
    return out


def _row(groups, index: int):
    pts = _stack(groups)
    return point(list(pts[index])) if pts.dtype == object else np.array(pts[index])


__all__ = ["Mobject", "family_nodes", "scene_nodes", "node_of"]
