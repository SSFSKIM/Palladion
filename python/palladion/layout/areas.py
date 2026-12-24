"""Areas of the frame that content is fitted to
(docs/doperpowers/specs/2026-12-22-c3-adaptive-layout-design.md)."""

from __future__ import annotations

import math
import numbers
from dataclasses import dataclass, field

import numpy as np

from palladion.core import GridTrack
from palladion.mobject.handle import is_view
from palladion import expr as X
from palladion.expr import Expr
from palladion.expr.containers import expressions
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.membership import to_scene
from palladion.mobject.frame import frame_of
from palladion.mobject.values import fold
from palladion.theme.constants import UL

from . import measure


@dataclass(eq=False)
class Area:
    """A rectangle in scene units: `x0 < x1` left to right, `y0 < y1` bottom to top.

    A snapshot of where the space is at the line that makes it. It draws nothing and owns
    nothing; what is placed in it stays an ordinary object. An edge that follows a value is
    where it is then: `P.Area(*ax.c2p(4, 0)[:2], *ax.c2p(9, 5)[:2])` on axes with a
    `LiveRange` is that part of the plot as the axes show it there, before the first play or
    after the last one written, and stays in its place when they show another.

    `type_scale` is how large type is set in it, of the size its author gave it: None until
    the first text or equation is placed there, which settles it for every later one."""

    x0: float
    y0: float
    x1: float
    y1: float
    name: str | None = None
    type_scale: float | None = None
    _settled_by: str | None = field(default=None, init=False, repr=False)  # what settled `type_scale`; None: its author

    def __post_init__(self) -> None:
        self.x0, self.y0, self.x1, self.y1 = edges = [_as_it_stands(v) for v in (self.x0, self.y0, self.x1, self.y1)]
        if not (all(map(_finite, edges)) and self.x0 < self.x1 and self.y0 < self.y1):
            raise ValueError(f"P.Area({', '.join(map(str, edges))}): the left, bottom, right and top edges of a "
                             "rectangle, as numbers with left < right and bottom < top")
        _check_type_scale(self.type_scale)

    @property
    def width(self) -> float:
        return self.x1 - self.x0

    @property
    def height(self) -> float:
        return self.y1 - self.y0

    def place(self, mob, align=UL, *, breaks=None):
        """Fits `mob` in the area, puts it against the side or corner `align` names
        (`P.ORIGIN`: the centre), and returns it, still an ordinary object to animate,
        morph, shift or take parts of.

            math = page.area("math")
            short = math.place(P.MathTex(r"y = a"))
            longer = math.place(P.MathTex(r"y = a + b + c = d"))   # replaces it later, at the same type size
            s.play(P.TransformMatchingTex(short, longer))

        **A text or an equation** keeps its size where it fits. Too wide, a text breaks
        between words, and an equation before a relation, then before a top-level + or −,
        each further line indented. Still too large, its type gets smaller, down to 85%.
        The first one placed settles the area's type scale for the rest, and a shrink is
        given as a warning. The build stops where a later one needs smaller type than that,
        or one fits at no scale allowed: its report lists every such object of the scene and
        names the scale that fits them all, to write as `page.area("math", type_scale=0.9)`.

        `breaks` states where an equation breaks, as the TeX each new line begins with, in
        order (`breaks=["= c", "+ d"]`); `breaks=False` keeps it on one line. Rows written
        with `\\\\` stay as they are.

        **A `P.Flex` or `P.Grid`** takes the area's width (unless it states its own), its
        texts and equations fit by the same rule, and one that still draws anything outside
        the area, or an item larger than the size it is given, stops the build. An
        equation breaks in a column, or where the container gives it a width
        (`row.layout(eq, width=3)`); in a row or a grid's cell it only gets smaller.

        **A group, table or drawing that holds type** is made smaller whole, at the area's
        type scale, by the same rule: its type stays readable. `P.Flex` sets several texts
        out in the room there is, and `P.Axes(within=area)` draws axes to its size.

        **A number that follows a value**, on its own or in such a group, keeps the room of the
        widest value its `value_range` allows, its digits of one width so that they stand still as
        it counts, and grows away from the edge it keeps (`edge_to_fix`, the left). A row or a
        stack with one in it is a group:

            row = area.place(P.VGroup(P.Text("left"), P.DecimalNumber(v.value, value_range=(0, 100))).arrange(P.RIGHT))

        **A shape or an image** larger than the area is made smaller until it is inside,
        with a warning, however much that takes; one that fits keeps its size.

        `scene.play(mob.animate.place_in(area))` does the same in motion, from where the object is."""
        from palladion.mobject import at_line

        from .fitting import place

        if at_line.plays(mob, lambda: mob.animate(run_time=0).place_in(self, align, breaks=breaks)):
            return mob
        return place(self, mob, align, breaks)

    @property
    def animate(self):
        raise AttributeError(f"{self._label()} does not move, and has no `animate`: to move an object into it as `place` would "
                             "put it there, `scene.play(mob.animate.place_in(area))`")

    def _label(self) -> str:
        return f"area {self.name!r}" if self.name is not None else f"the area {self.width:.2f} by {self.height:.2f}"

    def _call(self) -> str:
        """The author's call for this area with a type scale to fill in."""
        if self.name is not None:
            return f"page.area({self.name!r}, type_scale={{:g}})"
        return f"P.Area({self.x0:g}, {self.y0:g}, {self.x1:g}, {self.y1:g}, type_scale={{:g}})"


def _as_it_stands(edge):
    """An edge that follows a value: the number it is at the script's line."""
    from palladion.mobject import plain_reads
    from palladion.plot.regions import at_base

    if not isinstance(edge := fold(edge), Expr):
        return edge
    state, held = plain_reads.HOOK[0], edge

    def given(node, prop):  # what the script's plays do not know is where its author put it
        if state is not None and (state._updater_seen or id(node) in state.controls or state._reads_control(node)):
            raise ValueError("not known here")
        value = node.current(prop)
        if any(x.op == X.Op.Time for e in expressions(value, []) for x in X.leaves(e)):
            raise ValueError("it follows the time")
        return value

    try:
        if state is not None:
            held = fold(state.resolve_controls((edge,))[0])
        if isinstance(held, Expr) and all(x.op != X.Op.Time for x in X.leaves(held)):
            held = float(at_base(held, "P.Area", given))
    except (DiagnosticError, NotImplementedError, TypeError, ValueError):
        held = edge
    if isinstance(held, Expr):
        raise ValueError("P.Area(...): an edge follows a value that has no number known at this line, and an area is a "
                         "rectangle that stays: give its left, bottom, right and top edges as numbers. For part of a "
                         "plot, `P.Area(*ax.c2p(4, 0)[:2], *ax.c2p(9, 5)[:2])` before the play that moves it; the room "
                         "a page gave them is `page.area(name)`, with edges x0, y0, x1 and y1")
    return held


def _finite(v) -> bool:
    return isinstance(v, numbers.Real) and math.isfinite(v)


def _check_type_scale(v) -> None:
    if v is not None and not (_finite(v) and v > 0):
        raise ValueError(f"type_scale={v!r}: a number above 0, 1 for type at the size it was given")


def page_area(grid, name: str, type_scale) -> Area:
    """`Grid.area`."""
    _check_type_scale(type_scale)
    node = grid.node
    names = list(dict.fromkeys(n for row in node.areas or () for n in row.split() if n != "."))
    what = f"{measure.label(node)}.area({name!r})"
    if name not in names:
        raise ValueError(f"{what}: " + (f"its areas are {', '.join(map(repr, names))}" if names else
                                        "it names no areas: write them as `areas=[\"math plot\"]`, one string per row"))
    grid._guard(what)
    measure.check_flow(node, what)
    if not grid._submobjects and not is_view(grid):
        _share_equally(node)
    _refuse_content_sized(node, what)
    b = measure.solve_areas(grid, names)[name]
    corners = np.array([[b.x0, b.y0, 0.0], [b.x1, b.y0, 0.0], [b.x1, b.y1, 0.0], [b.x0, b.y1, 0.0]])
    (at, moving), = to_scene(grid, frame_of(grid).map_groups([(corners, (None, None, None))]))
    if at.dtype == object or any(v is not None for v in moving):
        raise ValueError(f"{what}: the grid stands where an expression puts it, and an area is a fixed rectangle: "
                         "place the grid with numbers")
    at = np.asarray(at, dtype=float)
    # The engine answers in single precision: 6.6 as 6.6, not 6.599999904.
    x0, y0, x1, y1 = (round(float(v), 6) for v in (*at[:, :2].min(axis=0), *at[:, :2].max(axis=0)))
    if np.any(np.abs(at[0] - [x0, y0, 0.0]) > 1e-5) or np.any(np.abs(at[2] - [x1, y1, 0.0]) > 1e-5):
        raise ValueError(f"{what}: the grid is turned or off the picture plane, and an area is an upright rectangle")
    if min(x1 - x0, y1 - y0) <= 0:
        raise ValueError(f"{what}: it is {x1 - x0:.2f} wide and {y1 - y0:.2f} high: the other tracks, the gaps and the "
                         f"padding take all of {measure.label(node)}: make them smaller, or it larger")
    areas = grid.__dict__.setdefault("_areas", {})
    area = areas.get(name)
    if area is None or max(abs(area.x0 - x0), abs(area.y0 - y0), abs(area.x1 - x1), abs(area.y1 - y1)) > 1e-5:
        area = areas[name] = Area(x0, y0, x1, y1, name, type_scale)
    elif type_scale is not None and type_scale != area.type_scale:
        if area.type_scale is not None:
            by = "stated before" if area._settled_by is None else f"settled by {area._settled_by}"
            raise ValueError(f"{what}: its type scale is {area.type_scale:g}, {by}: give type_scale={type_scale:g} "
                             "where the area is first asked for, before anything is placed in it")
        area.type_scale = type_scale
    return area


def _share_equally(node) -> None:
    """Gives the columns and rows of an empty grid that are only counted equal shares of its
    stated size: they hold nothing to be sized by, and its areas are asked for."""
    for size, count, tracks in (("width", node.columns, "column_tracks"),
                                ("height", node.rows or len(node.areas or ()), "row_tracks")):
        if getattr(node, size) is not None and getattr(node, tracks) is None and count > 1:
            setattr(node, tracks, (GridTrack("fraction", 1.0),) * count)


def _refuse_content_sized(node, what: str) -> None:
    """Refuses an area whose edges depend on what the grid holds: nothing is in it yet."""
    for size, track_name, count, tracks in (("width", "columns", node.columns, node.column_tracks),
                                            ("height", "rows", node.rows or len(node.areas), node.row_tracks)):
        sizing = [t.sizing for t in tracks] if tracks is not None else ["auto"] * count
        # One track alone takes the grid's whole stated size, whatever it is.
        content = [i for i, s in enumerate(sizing) if s not in ("fixed", "fraction")] if len(sizing) > 1 else []
        if content:
            raise ValueError(f"{what}: its {track_name} are sized by what they hold ({track_name[:-1]} {content[0] + 1} is "
                             f"\"{sizing[content[0]]}\"), so the area has no size of its own: give "
                             f"`{track_name}=` as lengths or shares, as (1.2, \"1fr\")")
        if getattr(node, size) is None and any(s != "fixed" for s in sizing):
            raise ValueError(f"{what}: the grid has no `{size}`, and its {track_name} share it: give the grid "
                             f"`{size}=`, in units")


__all__ = ["Area"]
