"""Planes: `NumberPlane` and `ComplexPlane` (C3 V7, M3).

Ported from `manim/mobject/graphing/coordinate_systems.py` of Manim CE 0.20.1 (MIT: the
licences of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; NOTICE.md): `NumberPlane` (axes with the
background lines and the faded lines behind them, `_get_lines_parallel_to_axis` operation
for operation) and `ComplexPlane` (its conversions of complex numbers and its labels).

**Two forms of the same lines.** A plane keeps Manim's structure in Python:
`background_lines` and `faded_lines` (each line a `Line` with Manim's points) and its
axes. Those lines are its placement points, and drawn as they are they are its *fixed*
form: Manim's picture, scaling with the camera. Where a plane can, it also holds three
`LatticeLines` nodes (`core.LatticeLines`; the schema's comment is their contract): its
grid and the line of each axis, generated for the camera's view by the engine, so a
zoom of any depth finds lines at Manim's spacing for that depth, fading in by the
ladder `LADDER`, sharp and still, and a plane with no ranges has lines without end. The
compile picks one form by the nodes' base visibility (`_settle_form`, after the clips are
written): the other form's nodes are hidden, constant, and draw nothing. No node is
swapped and no node is made at the compile.

**A plane with no ranges, placed, is Manim's.** A plane given neither range follows the
view only while it and every node that holds it stay at the constant identity (no
transform stated other than the default, and no clip of one: `_placed`). Placed (scaled,
moved, turned, animated so, by itself or by a group that holds it), it is the plane with
Manim's default ranges from then on: its lattice nodes stop following the view, so it
draws Manim's lines, cut where Manim's stop, as `NumberPlane(x_range=(-64/9, 64/9, 1),
y_range=(-4, 4, 1))` does, at any camera, and finer levels strictly inside them.

**Refused (`PLANE_LINES_END_IN_VIEW`):** a plane with no ranges, left at the identity, in
its fixed form for a cause below, seen at construction or at the compile (but
`NumberPlane(lines="manim")` and `Scene(plane_lines="manim")`), in a scene with a
camera call (`view.camera_written`: a frame set, even once, or a frame change played).
Its lines would stop at Manim's box where the lattice form runs on, and which one the
author sees would turn on the cause. The remedy is ranges: a ranged plane draws the same
lines in either form.

**The fixed form is chosen, without asking the author, for any of these causes.**
Seen at construction:
- `NumberPlane(lines="manim")`;
- `faded_line_ratio` other than 0 or 1 (the faded lines and a finer level would draw
  one line two ways);
- an x or y range that does not ascend, or a step that is not above 0;
- an axis with a scaling other than linear (`LinearBase`);
- an axis that does not run along the plane's x or y direction at construction;
- axes `within=` an area or with `numbers=`, whose ticks are not whole steps from where
  the axes cross: the lines stand at the ticks, whatever they are.
Seen when the scene is compiled:
- `Scene(plane_lines="manim")`;
- the plane drawn on an in-world card (`PlanarInWorld`);
- a line of the plane not where its lattice line is (an edit of one line's points, a
  warp of the plane's points);
- a warp clip on a line of the plane (`ApplyPointwiseFunction`, `Homotopy`);
- a clip on the stroke (colour, width or opacity) of the grid's lines or of an axis
  line: a lattice node draws the stroke its lines state, taken at the hand-over;
- a line of the grid whose style differs from line 0's, the first of
  `background_lines` (the rule below);
- a line of the grid or an axis line moved, turned, scaled or faded by an animation
  that does not animate the whole plane: per property (each of the transform's parts,
  the opacity, the stroke scale), the line's clips have not the spans of its lattice
  node's clips (the plane's own animations reach both, over the same span);
- a line of the grid whose opacity or stroke scale, stated, differs from line 0's;
- a line of the grid or an axis line revealed (`Create` and its kin) apart from the other
  lines of its set: a reveal of some of `background_lines`, not all;
- `background_lines` or an axis no longer the members the plane made.

**The style rule.** Line 0's style is the grid's. A line's style differs from it when a
paint value it states (`stroke_color`, `stroke_width`, `stroke_opacity`, the fill, the
dash offset, `z_index`, visibility) is not line 0's by exact value, or a clip on one of
those differs from line 0's: the same property, kind, span, ends, rate and expression,
each by exact value (an expression by identity, which is structural: they are interned).
So `plane.background_lines.set_color(RED)` keeps the lattice and
`plane.background_lines[3].set_color(RED)` does not.

**A morph** from or to the plane (`ReplacementTransform`) takes the fixed lines' points
and paint, which both forms hold, so it keeps the lattice.

**A reveal** (`Create`, `Uncreate`, `DrawBorderThenFill` and any reveal of the lines one
by one) shows the fixed lines, each revealed by Manim's rule, over its span, and the
lattice takes over at its end: over the span the lattice is hidden and the fixed lines
shown, each then back to its base (the reveal's changes end on the value they began on).

**Named differences from Manim** (beyond the fixed form, which is Manim's picture):
- At exactly 1x about the origin a plane with no ranges shows half a line along the
  frame's top and bottom rows (y = +-4).
- A plane with no ranges, unplaced, runs on without end under a camera that moves, where
  Manim's stops at its box.
- Under a camera below 1x, a plane's lines take the ladder's weights (the unit lines are
  the finer level: weight log(5z)/log 5, so 0.57 at 0.5x and 0 at 0.2x), where Manim's
  keep their full weight.
- `plane.get_right()`, `SurroundingRectangle(plane)` and `next_to(plane, ...)` answer
  Manim's box, however far the lines run.
- A reveal shows Manim's fixed lines, and ends in a cut when the camera is not at 1x.
- Lines of one direction closer than their width composite as one stroke.
- Beyond 4,096 lines a draw is thinned (every 2^j-th line by rank).
- Numbers, ticks and tips stay Manim's, at Manim's places, and scale with the picture.
- A plane among an avoider's obstacles under a moving camera is refused: the lines it
  draws depend on the view (V8's footprint refusal names the remedy).

**Identity (Z4).** A keyed plane keys its background lines `line<i>`, its faded lines
`faded<i>`, and its lattice nodes `lattice_grid`, `lattice_x` and `lattice_y`.
"""

from __future__ import annotations

import numbers

import numpy as np

from palladion import expr as X
from palladion.core import UNPLACED, LatticeLines
from palladion.core.properties import LINEAR
from palladion.geometry.line import Arrow, Line
from palladion.mobject import Mobject, VGroup
from palladion.mobject.frame import frame_of
from palladion.mobject.in_frame import keeping, keeps_with_it
from palladion.theme.colors import BLUE_D
from palladion.theme.constants import DR, SMALL_BUFF
from palladion.theme.default import current_theme

from .axes import Axes
from .number_line import NumberLine
from .scale import LinearBase

# The ladder of levels: each finer level divides the one before by the next ratio, in
# turn (1, 1/2, 1/10, 1/20, ...): Manim's step, then its halves, tenths, twentieths.
LADDER = (2, 5)

# The node properties a lattice line takes from its fixed lines, by role: paint is compared
# within a set (the grid's lines with line 0); what moves a line in the picture (its
# transform, the opacity and stroke scale its subtree carries) across every line the plane
# draws; a reveal's (the visible range, visibility) by which spans write it.
_PAINT = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width", "dash_offset", "z_index")
# What moves a line, each with its name; one map is written by a turn alone or by a turn, a lean and a size.
_MOVE = {"translation": ("translation",), "turn or size": LINEAR, "opacity": ("opacity",), "stroke_scale": ("stroke_scale",)}
_CARRIED = ("opacity", "stroke_scale")
_REVEAL = ("trim_start", "trim_end", "visible")
_COPIED = ("stroke_color", "stroke_width", "stroke_opacity", "stroke_scale", "opacity", "z_index")
_STROKE = ("stroke_color", "stroke_width", "stroke_opacity")


class _Lattice(Mobject):
    """A lattice node's handle: one of a plane's `LatticeLines` nodes, never a member of
    the plane's family (Manim's members are its fixed lines), placed by the plane's node
    beside them and edited with the plane. Its points for placement are its fixed lines'
    as the plane made them, under its node's transform."""

    def __init__(self, node: LatticeLines, twins: list, points: np.ndarray) -> None:
        super().__init__(node)
        self._twins = twins  # the fixed lines it draws: line 0 first, the last of its set last
        self._made = points  # (n, 3): each line's two ends, as the plane made them
        self._unheld = None  # why its transform could not follow an edit of the plane

    def _construction(self) -> np.ndarray:
        """Each line as a straight cubic (a VMobject's four control points)."""
        a, b = self._made[0::2], self._made[1::2]
        return np.stack([a, a + (b - a) / 3, a + 2 * (b - a) / 3, b], axis=1).reshape(-1, 3)

    def _point_groups(self, anchors: bool) -> list:
        pts = self._made if anchors else self._construction()
        return frame_of(self).map_groups([(pts, (None, None, None))])

    def _has_own_points(self) -> bool:
        return True

    def _affine_own(self, func, L, about) -> None:
        if L is None:
            self._unheld = "a map that is not linear: a warp of the plane's points"
            return
        try:
            super()._affine_own(func, L, about)
        except (TypeError, ValueError, NotImplementedError) as e:
            self._unheld = f"an edit its transform cannot hold: {e}"

    def _reveal(self, start, end) -> list:
        return []  # never a drawn member of a reveal: the fixed lines are (the module's docstring)

    def _ends_now(self) -> np.ndarray | None:
        """Its lines' ends where the plane draws them, in the plane's coordinates; None
        where an end is an expression."""
        (pts, off), = self._point_groups(True)
        return _with_offset(pts, off)


def _with_offset(pts, off) -> np.ndarray | None:
    if any(isinstance(o, X.Expr) for o in off):
        return None
    pts = np.asarray(pts, dtype=object)
    if pts.dtype == object and any(isinstance(v, X.Expr) for v in pts.reshape(-1)):
        return None
    out = np.asarray(pts, dtype=float).copy()
    for i, o in enumerate(off):
        if o is not None:
            out[:, i] += float(o)
    return out


class _Twin:
    """A fixed line of a plane that also has a lattice (its `_lattice`): the last of a set
    switches the forms over a reveal."""

    def _reveal(self, start, end) -> list:
        out = list(super()._reveal(start, end))
        lat = self.__dict__.get("_lattice")
        if lat is not None and lat._twins and lat._twins[-1] is self:
            out.extend(_switch(lat))
        return out


def _switch(lat: _Lattice) -> list:
    """Over a reveal of a set (keyed on the last line's own progress, which is below 1 from
    the reveal's start until it ends): the fixed lines shown and the lattice hidden, each
    ending on the value it began on."""
    from palladion.timeline.animation import Change

    def show(v):
        return lambda a, cur: (X.where(a < 1.0, v, cur[0]),)

    return ([Change(t.node, "visible", show(1.0)) for t in lat._twins]
            + [Change(lat.node, "visible", show(0.0))])


class _GridLine(_Twin, Line):
    """A line of a plane's background or faded lines (Manim's `Line`)."""


class _PlaneAxis(_Twin, NumberLine):
    """A plane's axis (Manim's `NumberLine`): its own line is a fixed line of the plane."""


# Manim's names, which the nodes' type names (their identity, FD5) and a repr take.
_GridLine.__name__ = _GridLine.__qualname__ = "Line"
_PlaneAxis.__name__ = _PlaneAxis.__qualname__ = "NumberLine"


@keeps_with_it
class NumberPlane(Axes):
    """Manim's `NumberPlane`: axes with lines behind them at every step of each range
    (the module's docstring: the two forms, and when the fixed one is chosen).

    `lines` is "lattice" (lines for the camera's view where the plane can have them) or
    "manim" (Manim's fixed lines). A plane given neither range follows the view, its
    lines without end, while it is not placed (the module's docstring). Given one range or both, it is a ranged plane: its lines stop
    where Manim's do, and finer levels hold lines strictly inside its ranges."""

    def __init__(self, x_range=None, y_range=None, x_length: float | None = None, y_length: float | None = None,
                 background_line_style: dict | None = None, faded_line_style: dict | None = None,
                 faded_line_ratio: int = 1, make_smooth_after_applying_functions: bool = True, *,
                 lines: str = "lattice", **kwargs):
        if lines not in ("lattice", "manim"):
            raise ValueError(f"NumberPlane(lines={lines!r}): lines is one of 'lattice', 'manim'")
        theme = current_theme()
        self._follows_view = x_range is None and y_range is None and kwargs.get("within") is None
        if x_range is None:
            x_range = (-theme.frame_x_radius, theme.frame_x_radius, 1)
        if y_range is None:
            y_range = (-theme.frame_y_radius, theme.frame_y_radius, 1)
        self.axis_config = {"stroke_width": 2, "include_ticks": False, "include_tip": False,
                            "line_to_number_buff": SMALL_BUFF, "label_direction": DR, "font_size": 24}
        self.y_axis_config = {"label_direction": DR}
        self.background_line_style = {"stroke_color": BLUE_D, "stroke_width": 2, "stroke_opacity": 1}
        self._update_default_configs((self.axis_config, self.y_axis_config, self.background_line_style),
                                     (kwargs.pop("axis_config", None), kwargs.pop("y_axis_config", None),
                                      background_line_style))
        self.faded_line_style = faded_line_style
        self.faded_line_ratio = faded_line_ratio
        self.make_smooth_after_applying_functions = make_smooth_after_applying_functions
        self.lines = lines
        super().__init__(x_range=x_range, y_range=y_range, x_length=x_length, y_length=y_length,
                         axis_config=self.axis_config, y_axis_config=self.y_axis_config, **kwargs)
        self._init_background_lines()

    _CROSSES = False
    _planned = (None, None)  # each axis's ticks, where a fit settled them

    def _settle_fit(self, *args):
        fit = super()._settle_fit(*args)
        self._planned = tuple(p.ticks if config.get("_plan") is p else None
                              for p, config in zip(fit.plans, (self.x_axis_config, self.y_axis_config)))
        return fit

    def _create_axis(self, range_terms, axis_config: dict, length, role: str) -> NumberLine:
        axis_config["length"] = length
        axis = _PlaneAxis(range_terms, **{"key": self._role_key(role), **axis_config})
        axis.shift(-axis.number_to_point(self._origin_shift([axis.x_min, axis.x_max])))
        return axis

    # -- Manim's lines ------------------------------------------------------------------
    def _init_background_lines(self) -> None:
        if self.faded_line_style is None:
            style = dict(self.background_line_style)
            for key in style:  # halve what is a number (the width and the opacity)
                if isinstance(style[key], numbers.Number):
                    style[key] *= 0.5
            self.faded_line_style = style
        self.background_lines, self.faded_lines = self._get_lines()
        self.background_lines.set_style(**self.background_line_style)
        self.faded_lines.set_style(**self.faded_line_style)
        self.add_to_back(self.faded_lines, self.background_lines)
        self._lattices = self._make_lattices()
        if self._lattices:
            self._members_changed()  # the lattice nodes go under the plane's node, beside their lines

    def _get_lines(self) -> tuple[VGroup, VGroup]:
        x_axis, y_axis = self.get_x_axis(), self.get_y_axis()
        x_lines1, x_lines2, self._x_counts = self._get_lines_parallel_to_axis(x_axis, y_axis, self.y_axis.x_range[2],
                                                                              self.faded_line_ratio)
        y_lines1, y_lines2, self._y_counts = self._get_lines_parallel_to_axis(y_axis, x_axis, self.x_axis.x_range[2],
                                                                              self.faded_line_ratio)
        self.x_lines, self.y_lines = x_lines1, y_lines1
        lines1, lines2 = VGroup(*x_lines1, *y_lines1), VGroup(*x_lines2, *y_lines2)
        for i, m in enumerate(lines1):
            m.node.key = self._role_key(f"line{i}")
        for i, m in enumerate(lines2):
            m.node.key = self._role_key(f"faded{i}")
        return lines1, lines2

    def _get_lines_parallel_to_axis(self, axis_parallel_to, axis_perpendicular_to, freq: float,
                                    ratio_faded_lines: int) -> tuple:
        """Manim's, operation for operation; also the count of lines on each side of the
        axis (the arange counts), which give the lattice's first and last."""
        line = _GridLine(axis_parallel_to.get_start(), axis_parallel_to.get_end())
        ticks = self._planned[0 if axis_perpendicular_to is self.x_axis else 1]
        if ticks is not None:
            return self._lines_at(line, axis_perpendicular_to, ticks, freq, ratio_faded_lines or 1)
        if ratio_faded_lines == 0:  # don't show faded lines
            ratio_faded_lines = 1  # i.e. set ratio to 1
        step = (1 / ratio_faded_lines) * freq
        lines1, lines2 = VGroup(), VGroup()
        unit_vector_axis_perp_to = axis_perpendicular_to.get_unit_vector()
        x_min, x_max, _ = axis_perpendicular_to.x_range
        if axis_perpendicular_to.x_min > 0 and x_min < 0:
            x_min, x_max = (0, np.abs(x_min) + np.abs(x_max))
        ranges = ([0], np.arange(step, min(x_max - x_min, x_max), step),
                  np.arange(-step, max(x_min - x_max, x_min), -step))
        for inputs in ranges:
            for k, x in enumerate(inputs):
                new_line = line.copy()
                new_line.shift(unit_vector_axis_perp_to * x)
                if (k + 1) % ratio_faded_lines == 0:
                    lines1.add(new_line)
                else:
                    lines2.add(new_line)
        return lines1, lines2, (len(ranges[1]), len(ranges[2]))

    def _lines_at(self, line, axis, ticks, freq: float, ratio: int) -> tuple:
        """The lines at the ticks a fit settled for `axis`, and `ratio - 1` faded ones between
        two of them. The counts are None where the ticks are not whole steps from the crossing."""
        linear, shown = axis.scaling.inverse_function, axis.scaling.function
        crossing = float(linear(self._origin_shift([axis.x_min, axis.x_max])))
        origin = axis.number_to_point(shown(crossing))

        def at(values):
            return VGroup(*(line.copy().shift(axis.number_to_point(shown(v)) - origin) for v in values))

        faded = [a + (b - a) * k / ratio for a, b in zip(ticks, ticks[1:]) for k in range(1, ratio)]
        steps = [(v - crossing) / freq for v in ticks]
        first, last = round(steps[0]), round(steps[-1])
        whole = first <= 0 <= last and len(steps) == last - first + 1 and \
            all(abs(s - i) < 1e-6 for s, i in zip(steps, range(first, last + 1)))
        return at(ticks), at(faded), (last, -first) if whole else None

    # -- the lattice ---------------------------------------------------------------------
    def _static_cause(self) -> str | None:
        """Why the plane has no lattice, seen at construction (the module's docstring), or None."""
        if self.lines == "manim":
            return 'NumberPlane(lines="manim")'
        if self.faded_line_ratio not in (0, 1):
            return f"faded_line_ratio={self.faded_line_ratio!r}"
        if self._x_counts is None or self._y_counts is None:
            return "its lines stand at ticks that are not whole steps from where its axes cross"
        for name, axis in (("x", self.x_axis), ("y", self.y_axis)):
            lo, hi, step = (float(v) for v in axis.x_range)
            if not (lo < hi and step > 0):
                return f"its {name} range {tuple(axis.x_range)} does not ascend by a step above 0"
            if type(axis.scaling) is not LinearBase:
                return f"its {name} axis's scaling is {type(axis.scaling).__name__}, not linear"
        ux, uy = self.x_axis.get_unit_vector(), self.y_axis.get_unit_vector()
        tol = 1e-12  # the turn of the y axis by 90 degrees leaves 2.2e-16 across it
        if isinstance(ux, X.Expr) or isinstance(uy, X.Expr) or not (
                ux[0] > 0 and abs(ux[1]) <= tol * ux[0] and ux[2] == 0
                and uy[1] > 0 and abs(uy[0]) <= tol * uy[1] and uy[2] == 0):
            return "an axis does not run along the plane's x or y direction"
        return None

    def _make_lattices(self) -> dict:
        """The grid's and each axis line's lattice node, as Manim's lines stand now (after
        the axes were placed), each beside its fixed lines; none where a static cause holds."""
        self._no_lattice = self._static_cause()
        if self._no_lattice is not None:
            if self._follows_view and len(self.background_lines):  # where `_placed` finds line 0 unmoved
                self._made_line0 = _line_ends(self.background_lines[0])
            return {}
        theme = current_theme()
        stroke = dict(join=theme.line_join, cap=theme.line_cap, miter_limit=theme.miter_limit)
        xa, ya = self.x_axis, self.y_axis
        ox, oy = self._origin_shift([xa.x_min, xa.x_max]), self._origin_shift([ya.x_min, ya.x_max])
        origin = np.asarray(self.coords_to_point(ox, oy), dtype=float)
        fx, fy = float(xa.x_range[2]), float(ya.x_range[2])
        step = (float(np.linalg.norm(xa.get_unit_vector())) * fx, float(np.linalg.norm(ya.get_unit_vector())) * fy)
        # Family 0 (x): the vertical lines, counted along x; family 1 (y): the horizontal ones.
        first = (-self._y_counts[1], -self._x_counts[1])
        last = (self._y_counts[0], self._x_counts[0])
        dmin = ((xa.x_min - ox) / fx, (ya.x_min - oy) / fy)
        dmax = ((xa.x_max - ox) / fx, (ya.x_max - oy) / fy)
        spec = dict(origin=tuple(origin[:2]), step=step, first=first, last=last, domain_min=dmin, domain_max=dmax,
                    follows_view=self._follows_view, ratios=LADDER, **stroke)

        def made(lines) -> np.ndarray:
            return np.array([p for m in lines for p in (m.get_start(), m.get_end())], dtype=float)

        out = {}
        for part, twins, role in (("grid", list(self.background_lines), "lattice_grid"),
                                  ("x_axis", [xa], "lattice_x"), ("y_axis", [ya], "lattice_y")):
            node = LatticeLines(part=part, key=self._role_key(role), **spec)
            pts = made(twins) if part == "grid" else np.array([twins[0].get_start(), twins[0].get_end()])
            lat = _Lattice(node, twins, pts)
            node.visible = 0.0  # the fixed form until the compile picks (`_settle_form`)
            node.fill_opacity = 0.0
            for t in twins:
                t._lattice = lat
            out[part] = lat
        return out

    def _placed_members(self) -> list:
        """Manim's members, with each lattice node beside its lines: the grid's after the
        background lines, each axis line's just before its axis (its ticks then paint above it)."""
        members = list(super()._placed_members())
        lats = self.__dict__.get("_lattices")
        if not lats:
            return members
        out = []
        for m in members:
            if m is self.__dict__.get("x_axis") and "x_axis" in lats:
                out.append(lats["x_axis"])
            if m is self.__dict__.get("y_axis") and "y_axis" in lats:
                out.append(lats["y_axis"])
            out.append(m)
            if m is self.__dict__.get("background_lines") and "grid" in lats:
                out.append(lats["grid"])
        return out

    def _geometry_children(self) -> list:
        """A base edit of the plane reaches its lattice nodes as it reaches its lines."""
        lats = self.__dict__.get("_lattices") or {}
        return [*super()._geometry_children(), *lats.values()]

    def _copy_companions(self) -> list:
        return [*super()._copy_companions(), *(self.__dict__.get("_lattices") or {}).values()]

    def _hand_over(self) -> None:
        """Each lattice node takes its lines' stroke as it stands (line 0's for the grid,
        the axis line's for an axis), and their stroke scale, opacity and `z_index`."""
        super()._hand_over()
        for lat in (self.__dict__.get("_lattices") or {}).values():
            src = lat._twins[0].node
            if src.stroke_paint is not None:
                raise NotImplementedError(f"{self!r}: a gradient on the lines of a plane, which are drawn as one lattice of "
                                          'one colour: make it `P.NumberPlane(lines="manim")`, whose lines each take one')
            for name in _COPIED:
                v = src.stored(name)
                if v is not None:
                    setattr(lat.node, name, v)
            lat.node.cap, lat.node.join = src.cap, src.join

    @keeping
    def get_vector(self, coords, **kwargs) -> Arrow:
        kwargs["buff"] = 0
        return Arrow(self.coords_to_point(0, 0), self.coords_to_point(*coords), **kwargs)

    def prepare_for_nonlinear_transform(self, num_inserted_curves: int = 50) -> NumberPlane:
        """Gives each path of the plane at least `num_inserted_curves` curves (Manim's); a
        warp then moves the fixed lines' points, and the plane draws them."""
        for mob in self.family_members_with_points():
            if not hasattr(mob, "get_num_curves"):
                continue
            num_curves = mob.get_num_curves()
            if num_inserted_curves > num_curves:
                mob.insert_n_curves(num_inserted_curves - num_curves)
        return self

    # -- the compile's choice --------------------------------------------------------------
    def _settle_form(self, compiler) -> None:
        """Picks the form (the module's docstring) once the clips are written, and sets the
        two forms' visibility: the fixed lines and the lattice nodes each hidden in the
        other's form (V3's `_settle_form` contract: base visibility of nodes the plane holds)."""
        lats = self.__dict__.get("_lattices") or {}
        if not lats:  # a cause seen at construction: the fixed form, and nothing to choose
            if self._no_lattice is not None:
                self._refuse_lines_end_in_view(compiler, self._no_lattice)
            return
        if self._follows_view and self._placed():  # Manim's default ranges bound it
            for lat in lats.values():
                lat.node.follows_view = False
        cause = self._fixed_cause(compiler)
        self._lowered = cause  # for tests: None in the lattice form
        if cause is not None:
            self._refuse_lines_end_in_view(compiler, cause)
            return
        for lat in lats.values():
            lat.node.visible = lat._twins[0].node.base("visible")
            for t in lat._twins:
                t.node.visible = 0.0

    def _placed(self) -> bool:
        """Whether the plane, or a node that holds it, is ever off the constant identity: a
        transform value other than the default stated on a lattice node or any node above
        it, or a clip of one (the plane's own animations write its members' clips). With no
        lattice node, line 0 stands for them, and its points moved since construction (an
        edit of the plane moves its lines' points) place it too."""
        starts = [lat.node for lat in self._lattices.values()]
        if not starts:
            line0 = self.background_lines[0] if len(self.background_lines) else None
            ends = None if line0 is None else _line_ends(line0)
            made = self.__dict__.get("_made_line0")
            if ends is None or made is None or not np.allclose(
                    ends, made, rtol=0, atol=1e-9 * max(1.0, float(np.max(np.abs(made))))):
                return True
            starts = [line0.node]
        seen: set[int] = set()
        for start in starts:
            n = start
            while n is not None and id(n) not in seen:
                seen.add(id(n))
                for name, default in UNPLACED.items():
                    if n.clips(name):
                        return True
                    v = n.stored(name)
                    if v is not None and (any(isinstance(x, X.Expr) for x in v)
                                          or tuple(float(x) for x in v) != default):
                        return True
                n = n.parent
        return False

    def _refuse_lines_end_in_view(self, compiler, cause: str) -> None:
        """PLANE_LINES_END_IN_VIEW: a plane with no ranges left at the identity, in its
        fixed form for `cause` (seen at construction or at the compile), in a scene with a
        camera call (the module's docstring)."""
        from palladion.ir.diagnostics import DiagnosticError
        from palladion.timeline.view import camera_written

        if self._lattices:
            follows = self._lattices["grid"].node.follows_view  # `_settle_form` ended it if placed
        else:
            follows = self._follows_view and cause != 'NumberPlane(lines="manim")' \
                and getattr(compiler.s, "plane_lines", "lattice") != "manim" and not self._placed()
        if not follows or cause == 'Scene(plane_lines="manim")' or not camera_written(compiler.s):
            return
        raise DiagnosticError(
            "PLANE_LINES_END_IN_VIEW",
            f"NumberPlane: a plane with no ranges runs on without end under the camera, but here it draws as Manim's "
            f"fixed lines ({cause}), which have ends, and the scene has a camera call, so its lines can end inside the "
            "view: give the plane x_range and y_range.", *self.node.site)

    def _fixed_cause(self, compiler) -> str | None:
        """Why the compiled scene draws the fixed lines, or None (the module's docstring)."""
        lats = self._lattices
        if getattr(compiler.s, "plane_lines", "lattice") == "manim":
            return 'Scene(plane_lines="manim")'
        from palladion.core.nodes import Node

        n = self.node
        while n is not None:
            if n.embedding == Node.EMBEDDINGS["planar_in_world"]:
                return "it is drawn on an in-world card"
            n = n.parent
        if list(self.background_lines) != lats["grid"]._twins or self.x_axis is not lats["x_axis"]._twins[0] \
                or self.y_axis is not lats["y_axis"]._twins[0]:
            return "its lines are no longer the members it made"
        lines = [t for lat in lats.values() for t in lat._twins]
        for lat in lats.values():
            if lat._unheld is not None:
                return lat._unheld
            ends = lat._ends_now()
            got = [_line_ends(t) for t in lat._twins]
            if ends is None or any(g is None for g in got):
                return "its lines are moved by an expression"
            got = np.concatenate(got)
            scale = max(1.0, float(np.max(np.abs(ends))))
            if got.shape != ends.shape or not np.allclose(got, ends, rtol=0, atol=1e-9 * scale):
                return "a line is not where its lattice line is: an edit of a line's points"
        for t in lines:
            if any(c.kind == "warp" for c in t.node.clips()):
                return "a warp clip on a line"
        for lat in lats.values():
            first = lat._twins[0].node
            for name in _STROKE:
                if first.clips(name):
                    return f"a clip on the lines' {name}: the lattice draws the stroke its lines state"
            for t in lat._twins:
                for name, props in _MOVE.items():  # what moves a line moves its lattice node: the plane's own edits
                    line, lattice = ({s for p in props for s in _spans(n.clips(p))} for n in (t.node, lat.node))
                    if line != lattice:
                        return f"a line's {name} is animated apart from the plane"
            for t in lat._twins[1:]:
                if (t.node.cap, t.node.join) != (first.cap, first.join):
                    return "a line's ends are drawn unlike line 0's"
                for name in (*_PAINT, *_CARRIED):
                    if not _same(t.node.stored(name), first.stored(name)) or \
                            not _same_clips(t.node.clips(name), first.clips(name)):
                        return f"a line's {name} differs from line 0's"
                for name in _REVEAL:
                    if name == "visible" and not _same(t.node.stored(name), first.stored(name)):
                        return "a line's visibility differs from line 0's"
                    if _spans(t.node.clips(name)) != _spans(first.clips(name)):
                        return "a reveal of some of its lines and not all"
        return None


def _line_ends(t) -> np.ndarray | None:
    """A fixed line's two ends in the plane's coordinates, or None where they are
    expressions."""
    groups = t._point_groups(True)
    if len(groups) != 1:
        return None
    got = _with_offset(*groups[0])
    return None if got is None else np.array([got[0], got[-1]])


def _same(a, b) -> bool:
    """Equal by exact value: numbers and tuples of them by `==`, an expression by identity
    (they are interned), FROM_CURRENT and None by identity."""
    if a is b:
        return True
    if isinstance(a, X.Expr) or isinstance(b, X.Expr):
        return False
    if isinstance(a, tuple) and isinstance(b, tuple):
        return len(a) == len(b) and all(_same(x, y) for x, y in zip(a, b, strict=True))
    if isinstance(a, numbers.Number) and isinstance(b, numbers.Number):
        return a == b
    return False


def _same_clips(a: tuple, b: tuple) -> bool:
    return len(a) == len(b) and all(
        x.kind == y.kind and x.interval is y.interval and _same(x.start, y.start) and _same(x.end, y.end)
        and x.rate is y.rate and len(x.expr) == len(y.expr) and all(p is q for p, q in zip(x.expr, y.expr, strict=True))
        and x.spring == y.spring and x.additive == y.additive and x.release == y.release
        for x, y in zip(a, b, strict=True))


def _spans(clips: tuple) -> list:
    return [(c.kind, id(c.interval)) for c in clips]


@keeps_with_it
class ComplexPlane(NumberPlane):
    """Manim's `ComplexPlane`: a `NumberPlane` whose points are complex numbers."""

    _UNITS = "", "i"

    def number_to_point(self, number):
        number = complex(number)
        return self.coords_to_point(number.real, number.imag)

    def n2p(self, number):
        return self.number_to_point(number)

    def point_to_number(self, point) -> complex:
        x, y = self.point_to_coords(point)
        return complex(x, y)

    def p2n(self, point) -> complex:
        return self.point_to_number(point)

    def _get_default_coordinate_values(self) -> list:
        x_numbers = self.get_x_axis().get_tick_range()
        y_numbers = self.get_y_axis().get_tick_range()
        y_numbers = [complex(0, y) for y in y_numbers if y != 0]
        return [*x_numbers, *y_numbers]

    def get_coordinate_labels(self, *numbers_, **kwargs) -> VGroup:
        if len(numbers_) == 0:
            numbers_ = self._get_default_coordinate_values()
        self.coordinate_labels = VGroup()
        for number in numbers_:
            z = complex(number)
            if abs(z.imag) > abs(z.real):
                axis = self.get_y_axis()
                value = z.imag
                kwargs["unit"] = "i"
            else:
                axis = self.get_x_axis()
                value = z.real
            number_mob = axis.get_number_mobject(value, **kwargs)
            self.coordinate_labels.add(number_mob)
        return self.coordinate_labels

    def add_coordinates(self, *numbers_, **kwargs):
        self._refuse_late("add_coordinates", "numbers=True")
        self.add(self.get_coordinate_labels(*numbers_, **kwargs))
        return self


__all__ = ["NumberPlane", "ComplexPlane", "LADDER"]
