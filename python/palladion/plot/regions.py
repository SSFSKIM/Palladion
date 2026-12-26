"""Regions that follow a value: an area or a Riemann rectangle whose bounds or graph read
a tracker (C3 V7, the M2 follow-up). Each is a closed core `ExprPath`, a polygon whose
vertices are expressions, which the engine evaluates at every frame on which a value it
reads moves (V1's expression paths).

**Its box for placement is its vertices at their base values; offsets of the region and
its owners follow as for any shape.** `next_to`, `get_center`, `width` and the reads built
on them take the box of the region's finite vertices with every value its vertices read at
its base value (the value authored for it, the scene's start for time): a box of vertices
that are expressions has no cheap expression form, so a tracker that moves the vertices
does not move a plain placement, as Manim places beside an area where it is when placed.
The region's transform and its owners' are mapped as for any handle, so a shift by an
expression is followed. To follow the vertices too, read `region.live` (or place with
`.always`), which reads the engine's box of the drawn points (`node.read_box`) at every
frame. `get_start` and `get_end` are the polygon's first vertex (where Manim's closed
polygon starts and ends) as an expression of what it reads, so a point placed there
follows. A read of the points themselves (`points`, `get_all_points`,
`point_from_proportion`, ..., on the region or on a group that holds it) is refused: they
are the engine's at each frame, not numbers in Python.

Placement reaches the box through V3's hooks (`_base_box`, `_placed_local_groups`,
`_refuses_point_reads`), so a group and a rigid owner (`InWorld(VGroup(region))`) place by
it and refuse a read of its points the same way.

**Not clipped.** A constant region is clipped to the engine's box at build
(`graphing.clip_to_box`); a moving region reaches the renderer whole, as a filled plot
does. A vertex that is not finite (a pole inside the interval) is left out by the
engine's rule for expression paths: the segments that touch it are dropped and the
closed outline that lost it is drawn open, its fill closing across the pole's two
neighbours, where Manim's polygon runs out along the pole and back. A finite vertex far
outside the view stays where it is.
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import ExprPath
from palladion.core.nodes import FromCurrent, Prop
from palladion.expr import Expr
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.ir.schema_fb import PathVerb
from palladion.mobject import Mobject, VMobject, at_line
from palladion.mobject.frame import Placed, frame_of
from palladion.mobject.handle import _authored_method
from palladion.mobject.membership import member_read, to_scene
from palladion.mobject.placement import _row
from palladion.mobject import stepping as _stepping
from palladion.mobject.stepping import CALL
from palladion.theme.colors import Color
from palladion.theme.default import current_theme

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


_NONE3 = (None, None, None)
_TIMED = Op.Time, *X.MOMENTS


def _prop_named(node, pid: int) -> Prop:
    for cls in type(node).__mro__:
        for p in vars(cls).values():
            if isinstance(p, Prop) and p.pid == pid:
                return p
    raise KeyError(pid)


class _AtBase(X._Eval):
    """An expression's value with every read at its base value (the value authored for
    the property it reads, itself evaluated so) and time at the scene's start."""

    def __init__(self, who: str, held=None, when=None) -> None:
        super().__init__()
        self.who, self.other, self.when = who, held, when
        self.reading: set = set()
        self.held: list = []

    def value(self, e: Expr, frame) -> np.float64:
        if e.op == Op.Read:
            v = self.memo.get(id(e))
            if v is None:
                v = self.memo[id(e)] = self._read(e.owner, frame)
            return v
        if self.when is not None and e.op in _TIMED:
            return np.float64(self.when(e))
        if e.op == Op.Time:
            return np.float64(0.0)
        return super().value(e, frame)

    def _read(self, target, frame) -> np.float64:
        if target.channel != "property" or target.captured:
            raise NotImplementedError(f"{self.who}: its box at the base values reads the geometry of another node "
                                      f"({target!r}), which Python does not evaluate: read its box as the engine has "
                                      "it, from `.live`")
        if target in self.reading:
            raise ValueError(f"{self.who}: the base value of {target!r} reads itself")
        p = _prop_named(target.node, target.property)
        if _IN_CALL and (call := CALL.get()) is not None:  # in a baked call, an unserved value: its refusal
            call.refuse_unserved(target.node, p.name)
        v = target.node.current(p.name) if self.other is None else self.other(target.node, p.name)  # the frame's, in a baked call
        if isinstance(v, FromCurrent):
            raise ValueError(f"{self.who}: {target!r} has no base value (FROM_CURRENT)")
        c = v if p.components == 1 else v[target.component]
        if not isinstance(c, Expr):  # a number is its value: no expression made for it (the memo keys on ids)
            return np.float64(c)
        self.held.append(c)  # held while the memo keys on its id
        self.reading.add(target)
        try:
            return self.value(c, frame)
        finally:
            self.reading.discard(target)


def at_base(values, who: str, held=None, when=None) -> np.ndarray:
    """`values` (numbers and expressions, any shape) with every read at its base value, or at the
    one `held(node, property)` gives, at the scene's start, or at the time `when(expression)` gives."""
    ev = _AtBase(who, held, when)
    a = np.asarray(values, dtype=object)
    with np.errstate(all="ignore"):
        out = [float(ev.value(v, None)) if isinstance(v, Expr) else float(v) for v in a.reshape(-1)]
    return np.array(out, dtype=float).reshape(a.shape)


def at_script(values, other=None):
    """`values` as the plays before this line of the script leave them, numbers; `other` where only the build knows."""
    from palladion.timeline.script_state import _ValueUnknown

    state = at_line.script()
    try:
        return at_base(values, "") if state is None else at_base(values, "", state._left_at, state._when)
    except (_ValueUnknown, DiagnosticError, NotImplementedError, ValueError):
        return other


class MovingRegion(Mobject):
    """A closed polygon whose vertices are expressions (a core `ExprPath`: a move to the
    first, a line to each next, a close), styled as a `VMobject`; what `get_area` and
    `get_riemann_rectangles` give where a bound or a graph reads a value that varies
    (module docstring)."""

    _VECTOR = True
    _BOUNDARY_ANCHORS = True

    def __init__(self, vertices, *, type_name: str = "Polygon", key: str | None = None,
                 expression_points: bool | None = None, **style) -> None:
        from .functions import ParametricFunction

        # expression_points= (a VMobject's): a region's points are expressions whatever it says
        theme = current_theme()
        rows = [tuple(np.asarray(p, dtype=object).reshape(-1)[:2]) for p in vertices]
        verbs = [PathVerb.MoveTo] + [PathVerb.LineTo] * (len(rows) - 1) + [PathVerb.Close]
        super().__init__(ExprPath(verbs, rows, join=theme.line_join, cap=theme.line_cap,
                                  miter_limit=theme.miter_limit, key=key, type_name=type_name))
        self._vertices = np.empty((len(rows), 3), dtype=object)
        for i, r in enumerate(rows):
            self._vertices[i] = [*r, 0.0]
        ParametricFunction._init_style(self, **style)

    _edges = None  # how an area's vertices are made (`_area_edge.Edges`), where it may need others

    def _settle_form(self, compiler) -> None:
        """The vertices the edge of an area needs to be the curve drawn, at every value the clips take it
        to. Its box for placement stays that of the vertices it was made with."""
        from ._area_edge import MITER

        if self._edges is None or not isinstance(self.node, ExprPath) or len(self.node.points) != 2 * len(self._vertices):
            return
        points = self._edges.settled(compiler)
        if points is not None:
            self.node.verbs = np.array([PathVerb.MoveTo] + [PathVerb.LineTo] * (len(points) - 1) + [PathVerb.Close], dtype=np.uint8)
            self.node.points = tuple(X.lift(c) for p in points for c in p[:2])
            self.node.miter_limit = min(self.node.miter_limit, MITER)

    # -- the base state ------------------------------------------------------------------
    def _base_vertices(self) -> np.ndarray:
        """Every vertex in the node's coordinates, every value read at its base value (a
        pole's vertex is not finite)."""
        return at_base(self._vertices, type(self).__name__)

    # -- placement: V3's box hooks -------------------------------------------------------
    # The contract with V3's kernel (python/palladion/mobject/placement.py):
    # (a) `_base_box` gates the box path: it is never None for a region, since the kernel's
    #     `_reads_own`, `_gives_boxes`, `replace` and the refusal walk ask only whether it is.
    # (b) At base values `_base_box(which)` is the box of `_placed_local_groups(anchors)`; of a region that a value turns
    #     or sizes, that of its own vertices.
    # (c) The groups are in the region's own coordinates: where its node is drawn.
    # (d) An expression offset in the groups stays one.
    def _placed_local_groups(self, anchors: bool) -> list:
        """What placement reduces, its own and an owner's that holds it (`get_center`,
        `next_to`, `width`, ...): the finite vertices at their base values (a pole's
        vertex, not drawn, is not placed either) mapped through the node's transform, as
        one point group whose offset, an expression where the transform's is, stays one.
        These are the vertices, not the eight corners of `_base_box`, so a turn takes the
        box of the turned polygon, as Manim's points give it. A polygon's anchors are its
        points: `anchors` names the same group."""
        pts = self._base_vertices()
        pts = pts[np.all(np.isfinite(pts), axis=1)]
        return frame_of(self).map_groups([(pts, _NONE3)]) if len(pts) else []

    def _base_box(self, which: str = "points"):
        """The box (lo, hi) of `_placed_local_groups` with the group's offset at its base
        value (contract (b)). A component of the offset whose base value Python does not
        hold (it reads another node's geometry, `marker.live`) is
        taken at its constant part (the expression's core at 0): that box serves only as
        the gate (contract (a)), since every number a placement read gives comes from the
        groups, where the offset stays an expression. Building the gate needs no number
        of such an offset."""
        groups = self._placed_local_groups(which == "anchor")
        if not groups:
            return [0.0] * 3, [0.0] * 3
        pts, off = groups[0]
        if isinstance(pts, Placed):
            pts = pts.points
        pts = pts + [self._offset_at_base(o) for o in off]
        return list(pts.min(axis=0)), list(pts.max(axis=0))

    def _offset_at_base(self, o) -> float:
        if o is None:
            return 0.0
        try:
            return float(at_base([o], type(self).__name__)[0])
        except (NotImplementedError, ValueError):  # no base value Python holds: the core at 0
            return 0.0

    def _refuses_point_reads(self) -> str:
        """V3's hook: a read that hands points out, on the region or on a group holding it,
        is refused (they are the engine's at each frame); box reads take `_base_box`."""
        return (f"{type(self).__name__}: {_authored_method()} reads its points, which follow a value that "
                "varies: they are the engine's at each frame, not numbers in Python. Placement reads its box "
                "at the base values (get_center, get_critical_point, width, next_to), and get_start and "
                "get_end its first vertex as an expression; to follow its box, read it from `.live` "
                "(node.read_box, the engine's box of the drawn points)")

    def get_start(self):
        """Manim's first point of the polygon, its first vertex: an expression of what the
        region reads, through the node and its owners (a closed polygon ends where it
        starts, so `get_end` is the same point)."""
        return self._vertex(0)

    def _vertex(self, index):
        return self._placed_point(self._vertices[index])

    def _placed_point(self, p):
        """A point of the region's own coordinates in the scene's."""
        member_read(self)
        return _row(to_scene(self, frame_of(self).map_groups([(p.reshape(1, 3), _NONE3)])), 0)

    def get_end(self):
        return self.get_start()

    def _has_own_points(self) -> bool:
        return True

    def get_num_points(self) -> int:
        """The control points a VMobject polygon through these corners holds: four per edge,
        the closing edge counted."""
        return 4 * len(self._vertices)

    def _point_groups(self, anchors: bool) -> list:
        raise TypeError(self._refuses_point_reads())

    def get_all_points(self):
        return self._point_groups(False)

    def get_points_defining_boundary(self):
        return self._point_groups(True)

    def get_center_of_mass(self):
        return self._point_groups(False)

    def get_boundary_point(self, direction):
        return self._point_groups(True)

    def point_from_proportion(self, alpha: float):
        return self._point_groups(False)

    @property
    def points(self):
        return self._point_groups(False)

    @points.setter
    def points(self, value) -> None:
        Mobject._assign_points(self, value)

    # -- a reveal --------------------------------------------------------------------------
    def _reveal(self, start, end) -> list:
        """A path's: the node's trim by proportion (`VMobject._reveal`), the closing edge
        counted as Manim's polygon counts it."""
        return VMobject._reveal(self, start, end)

    # -- paint ---------------------------------------------------------------------------
    def _get_paint(self, name: str):
        """A colour that is an expression (a Riemann rectangle's colour by the sign of its
        height) reads as its value at the base values."""
        if name.endswith("color"):
            if _IN_CALL and (call := CALL.get()) is not None and not call.served_paint(self, name):
                return super()._get_paint(name)  # the call's: what it set, or a value the source does not serve
            v = self.node.current(name)  # the frame's, in a baked call
            if any(isinstance(c, Expr) for c in v):
                return Color(tuple(at_base(list(v), type(self).__name__)))
        return super()._get_paint(name)


__all__: list[str] = []
