"""A curve or a line in space that is drawn as a line, `core.Lines`, and not as a tube of triangles: what it looks like, the
rows it is made of, and how much of it there is (C5; `curve.py` and `solids.py` say when it is one).

It is one of two things: a drawing, whose colour is shown as it is written, or light of its own (`emission.py`). Its paint is a
stroke's, so that every word for a stroke is its own too (`mobject/style.py`, `LINE_PAINT`).

**A part of it.** What a `Create` shows of it runs between two values from the start of what is there to its end; what is there
runs between two shares of the whole curve, a `SharePart` below the node from when an author says so. So each may be animated,
or follow a value, by itself, and a curve that is there in part is drawn on to the end of that part."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import PLACING, Table
from palladion.core import Lines as LinesNode
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import stepping
from palladion.mobject.frame import add, is_live, mul
from palladion.mobject.handle import Mobject
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.mobject.values import fold, is_expr
from palladion.paint.node import SharePart, share_part

from .coloring import SurfaceHandle, grid_points
from .images import uncover

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
stepping.register(globals())

# What an axis, its ticks and a curve in space are where nobody says how wide: lines, or as yet round tubes and rods. The owner's
# word is lines (26 Dec 2026). It is to be turned on, with the guide's lines on both and the docstrings of `Curve3D` and
# `ThreeDAxes`, once both renderers draw lines and a blurred frame with one in it is drawn once; it changes nothing that says
# `stroke_width=` or `thickness=`, and the tests of both forms run with it either way.
DRAWN = False
STROKE_WIDTH = 4  # Manim's, and every stroke's here
_SHAPE = ("place", "line", "shown", "start", "end", "along")  # the columns that say where its points are, and not how it looks
PIECES = 32  # the fewest that a line is made of: where two lines cross, the piece whose middle is nearer lies over the other


def _refuse(message: str, fix: str, code: str = "SOLID_INVALID"):
    raise DiagnosticError(code, message, *call_site(), fix=fix)


def refuse_of_a_tube(what: str, name: str) -> None:
    _refuse(f"{what}({name}=...): it is drawn as a line, as wide on the screen wherever it stands, and no lamp shines on it, so "
            f"{name} is nothing of its", "Give it thickness=, the radius of a round tube, in place of stroke_width=: that is lit, "
            "throws a shadow and has the look of every solid.")


def refuse_of_a_line(what: str, **given) -> None:
    """Refuses the words of `given` that are stated, on a tube."""
    if stated := [name for name, value in given.items() if value is not None]:
        _refuse(f"{what}({stated[0]}=...): it is a round tube, and {stated[0]} is of what is drawn as a line",
                "Give it stroke_width= in place of thickness=.")


def refuse_two_widths(what: str) -> None:
    _refuse(f"{what}(thickness=..., stroke_width=...): two widths", "thickness= is the radius of a round tube, in units of the "
            "scene; stroke_width= makes a line as wide on the screen wherever it stands. Give one.")


# -- the rows ------------------------------------------------------------------------------------------------------------------
def table_of(place, *, along=None, rows: int | None = None) -> Table:
    """The rows of one line: `place` its points, n x 3, or three expressions of the row, of which there are `rows`."""
    formula = rows is not None
    table = Table(rows if formula else len(place))
    (table.formula if formula else table.constant)("place", place, "place")
    if along is not None:
        table.constant("along", along)
    return table


def fine(points: np.ndarray, along: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """`points`, and the share each stands at, with more between them where a piece is long."""
    size = np.linalg.norm(np.diff(points, axis=0), axis=1)
    cuts = np.ceil(np.maximum(size * PIECES / size.sum(), 1.0)).astype(int)
    at = np.concatenate([*(i + np.arange(n) / n for i, n in enumerate(cuts)), [len(cuts)]])
    given = np.arange(len(points))
    return np.stack([np.interp(at, given, points[:, k]) for k in range(3)], 1), np.interp(at, given, along)


# -- how much of it there is -----------------------------------------------------------------------------------------------------
def divide(node) -> SharePart:
    """The two shares of the whole curve between which `node` is there, made where there are none."""
    held = share_part(node)
    if held is None:
        held = SharePart(type_name="Part")
        held.value = 0.0, 1.0
        node.add(held)
        bind(node)
    return held


def bind(node, shown=(0.0, 1.0)) -> tuple:
    """Has `node` drawn between two shares of what is there of it; gives them as shares of the whole."""
    held = share_part(node)
    first, last = (0.0, 1.0) if held is None else (held.read("value", i) for i in range(2))

    def at(s):
        if not is_expr(s) and s in (0.0, 1.0):
            return last if s else first
        return add(first, mul(s, add(last, mul(-1.0, first))))

    start, end = map(at, shown)
    if isinstance(node, LinesNode):
        node.trim_start, node.trim_end = start, end
    else:
        node.components = X.trace(node.tube(start, end), 2)
    return start, end


def _share(value, name: str):
    v = fold(value)
    if is_expr(v):
        return X.minimum(X.maximum(v, 0.0), 1.0)
    if isinstance(v, bool) or not isinstance(v, (int, float)) or math.isnan(v):
        _refuse(f"pointwise_become_partial(..., {name}={value!r}): a share of the curve, from 0, its start, to 1, its end",
                "Give a number, or one that follows a value: share.value.")
    return min(max(float(v), 0.0), 1.0)


class LineHandle(SurfaceHandle):
    """A curve or a line in space, whichever it is drawn as."""

    def _draw(self, table: Table, *, color, default, columns=None, closed: bool = False, stroke_width=None, opacity=None, emission=None,
              emission_strength=1, unlit=None, blend=None, motion_blur=None, smears: bool | None = None, cap_style=None, casts_shadows=None,
              key: str | None = None, **of_a_tube) -> None:
        """Makes this a line through the rows of `table`."""
        from .emission import give, smear

        what = type(self).__name__
        if casts_shadows:
            of_a_tube = {"casts_shadows": True, **of_a_tube}
        if stated := [name for name, value in of_a_tube.items() if value is not None]:
            refuse_of_a_tube(what, stated[0])
        if columns is None:
            columns = {"place": "place", **{n: n for n in ("along", "line") if any(c.name == n for c in table.columns)}}
        Mobject.__init__(self, LinesNode(table, **columns, closed=closed, domain="display", key=key, type_name=what))
        self.node.smears = None if smears is None else bool(smears)
        self.node.most_smear = smear(self.node, False)
        width = fold(STROKE_WIDTH if stroke_width is None else stroke_width)
        if not is_expr(width) and (isinstance(width, bool) or not isinstance(width, (int, float)) or not 0 <= width < math.inf):
            _refuse(f"{what}(stroke_width={stroke_width!r}): how wide it is on the screen, from 0", "4 is what every stroke has, .04 of "
                    "a frame 8 units high.")
        self.node.stroke_width = width * STROKE_WIDTH_UNIT
        said = {name: value for name, value, usual in (("emission", emission, None), ("unlit", unlit, None)) if value is not usual}
        if is_expr(fold(emission_strength)) or emission_strength != 1:
            said["emission_strength"] = emission_strength
        self._set_paint("stroke_color", default)  # which a light keeps, to be drawn in
        if said:
            give(self.node, what, **said)
        if color is not None:
            self._set_paint("stroke_color", color)
        if opacity is not None:
            self.node.opacity = opacity
        if blend is not None:
            self.set_blend(blend)
        if motion_blur is not None:
            self.motion_blur = motion_blur
        if cap_style is not None:
            self.set_cap_style(cap_style)

    def _of_a_surface(self, name: str) -> None:
        if self._is_line():
            refuse_of_a_tube(type(getattr(self, "_real", self)).__name__, name)

    def _free(self, name: str) -> None:
        self._of_a_surface(name)
        super()._free(name)

    def _shine(self, name: str):
        self._of_a_surface(name)
        return super()._shine(name)

    @property
    def motion_blur(self):
        """The share of the shutter that it is seen for, about its middle: 1, as filmed, to 0, sharp however fast it goes. It sends
        as much light either way."""
        self._of_a_line("motion_blur")
        return self._get_number("motion_blur")

    @motion_blur.setter
    def motion_blur(self, value) -> None:
        self._of_a_line("motion_blur")
        v = fold(value)
        if not is_expr(v) and (isinstance(v, bool) or not isinstance(v, (int, float)) or not 0 <= v <= 1):
            _refuse(f"{type(getattr(self, '_real', self)).__name__}(motion_blur={value!r}): the share of the shutter it is seen for, "
                    "from 0, sharp, to 1, as filmed", "Give a number between the two, or one that follows a value.")
        self._set_number("motion_blur", v)

    def _of_a_line(self, name: str) -> None:
        if not self._is_line():
            refuse_of_a_line(type(getattr(self, "_real", self)).__name__, **{name: True})

    # -- where it is ------------------------------------------------------------------------------------------------------------
    def _place_column(self):
        name = self.node.by["place"]
        c = next(c for c in self.node.table.columns if c.name == name)
        if c.maker is not None:
            raise TypeError(f"{self!r}: column {name!r} is made by a shader. Only the frame knows its points; place things by numbers")
        return c

    def _points(self) -> np.ndarray:
        held = share_part(self.node)
        first, last = (0.0, 1.0) if held is None else map(fold, held.base("value"))
        if is_live(first, last):
            raise TypeError(f"{self!r} is there from one share of it to another that changes, so it has no one place or size: read "
                            "the curve itself where it is whole, or place things by numbers")
        if not self._is_line():
            return super()._points() if held is None else grid_points(self.node, X.trace(self.node.tube(first, last), 2))
        points = self._place_column().values
        if points is None:
            raise TypeError(f"{self!r} changes shape as the scene plays, so it has no one place or size: read it at each "
                            "moment, `curve.live.get_center()`, or place things by numbers")
        rows, begin, count = self._strips()
        if not len(rows):
            raise TypeError(f"{self!r}: none of its points is shown, so it has no place or size")
        points = points[rows]
        return points if (first, last) == (0.0, 1.0) else self._part_of(points, rows, begin, count, first, max(first, last))

    def _still(self, use: str, what: str):
        """The numbers of the column that the node reads as `use`, or None where no column says it."""
        c = next((c for c in self.node.table.columns if c.name == self.node.by[use]), None)
        if c is not None and c.values is None:
            raise TypeError(f"{self!r}: {what} ({c.name!r}) changes as the scene plays, so it has no one place or size: read it at "
                            "each moment, `lines.live.get_center()`, or place things by numbers")
        return None if c is None else c.values[:, 0]

    def _strips(self) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """The rows that show, and of each line without a gap where among those it begins and how many it has."""
        table = self.node.table
        if any(s.rows is not None for s in table.samples):
            raise TypeError(f"{self!r}: which of its points are there changes from sample to sample, so it has no one place or size: "
                            "read it at each moment, `lines.live.get_center()`, or place things by numbers")
        shown, line = self._still("shown", "which of its points show"), self._still("line", "which line a point is of")
        rows = np.arange(table.rows) if shown is None else np.flatnonzero(shown)
        parted = np.diff(rows) > 1
        if line is not None:
            parted |= np.diff(line[rows]) != 0
        begin = np.concatenate([[0], np.flatnonzero(parted) + 1]) if len(rows) else np.zeros(0, int)
        return rows, begin, np.diff(begin, append=len(rows))

    def _part_of(self, points, rows, begin, count, first: float, last: float) -> np.ndarray:
        """Of each line that shows, its two ends and the points between, where all are there between two shares (as the engine has it,
        `eval::line_points`). One of a single point is there whole."""
        along, closed = self._still("along", "how far along a point is"), self.node.closed
        strip = np.repeat(np.arange(len(begin)), count)
        k, pieces = np.arange(len(points)) - begin[strip], np.maximum(count if closed else count - 1, 1)
        at = k / pieces[strip] if along is None else along[rows].astype(float)
        piece = (k > 0) & (k < (count if closed and along is None else count - 1)[strip])  # where one begins, past the first
        long = np.flatnonzero(count > 1)

        def end(s: float) -> np.ndarray:
            i = np.add.reduceat(piece & (at <= s), begin, dtype=int)[long]
            a, b = begin[long] + i, begin[long] + (i + 1) % count[long]
            to = np.where(i + 1 < count[long], at[b], 1.0)
            size = to - at[a]
            f = np.clip(np.divide(s - at[a], size, out=np.zeros(len(a)), where=size > 0), 0, 1)
            return points[a] + (points[b] - points[a]) * f[:, None]

        inside = (at > first) & (at < last) | (count == 1)[strip]
        order = np.concatenate([3 * long, 3 * strip[inside] + 1, 3 * long + 2])  # each line's start, what is between, its end
        return np.concatenate([end(first), points[inside], end(last)])[np.argsort(order, kind="stable")]

    def _at_share(self, share: int) -> np.ndarray:
        """The point where the part that is there starts (`share` 0) or ends (1), in its own coordinates."""
        held, points = share_part(self.node), self._place_column().values
        along = next((c.values for c in self.node.table.columns if c.name == self.node.by["along"]), None)
        at = float(share) if held is None else fold(held.base("value")[share])
        if points is not None and self.node.closed:
            points = np.vstack([points, points[:1]])
        if points is not None and not is_expr(at):
            return np.array([np.interp(at, np.linspace(0, 1, len(points)) if along is None else along[:, 0], c) for c in points.T])
        if points is not None and np.abs(np.diff(points, 2, axis=0)).max(initial=0.0) < 1e-9:  # straight, its rows one step apart
            return np.array([add(a, mul(b - a, at)) for a, b in zip(points[0], points[-1])], object)
        raise TypeError(f"{self!r} is a part of a curve, and the curve or how much of it there is changes: where the part ends is no "
                        "value yet. Say the place by the curve's own function, at the number that the share is of, `f(6 * share.value)`")

    def _middle(self) -> tuple:
        """The point half way along the whole of a line, in its own coordinates; of several, of the one that has most points."""
        place = self._place_column()
        if place.formula is not None:
            return tuple(fold(v) for v in X.substitute(tuple(map(X.lift, place.formula)), {0: X.const((self.node.table.rows - 1) / 2)}))
        if place.values is None:
            raise TypeError(f"{self!r}: its points are samples along time, so it has no one middle. Name the place by one of its rows, "
                            f"`rows[{self.node.table.rows // 2}].{place.name}`")
        rows, begin, count = self._strips()
        if not len(rows):
            raise TypeError(f"{self!r}: none of its points is shown, so it has no middle")
        points, at = place.values[rows], begin[np.argmax(count)] + (count.max() - 1) / 2
        return tuple(float(v) for v in (points[math.floor(at)] + points[math.ceil(at)]) / 2)

    def _copied(self) -> None:
        super()._copied()
        if share_part(self.node) is not None:
            bind(self.node)

    # -- drawing it on, and a part of it ----------------------------------------------------------------------------------------
    def _uncovers(self, start, end) -> None:
        if share_part(self.node) is None and not self._is_line():
            super()._uncovers(start, end)
            return
        start, end = bind(self.node, (start, end))
        if not self._is_line():
            uncover(self.node, repr(self), start, end)

    def _reveal(self, start, end) -> list:
        return SurfaceHandle._reveal(self, start, end) if self._is_line() else super()._reveal(start, end)

    def pointwise_become_partial(self, other, a, b):
        """Leaves of it what lies between the shares `a` and `b` of the curve `other`, itself or a copy of it:
        `track.pointwise_become_partial(track, 0, share.value)` is there as far as the ship that stands at that share. Shares are
        of the whole curve, however much of it is there now, even in its parameter as `Create` draws it on: half of a curve by
        `f` over (0, 1) ends at `f(.5)`. Of another curve it takes the shape and the place too, and keeps its own look."""
        self._say_part(other, a, b)  # nothing is asked here of what an updater's own view stands for
        return self

    def _say_part(self, other, a, b) -> None:
        from palladion.mobject.handle import _guard_edit

        of, same, part = part_said(self, other, a, b)
        if _IN_CALL and (call := stepping.CALL.get()) is not None:
            call.refuse_edit(self, "how much of it there is", "Say it once, by a value: track.pointwise_become_partial(track, 0, "
                             "share.value) with `share = P.ValueTracker(0)`, and change that.")
        _guard_edit(self)
        if of is not self:
            self._take_shape(of, same)
        divide(self.node).value = part

    def _take_shape(self, of, same: bool) -> None:
        ours, theirs, what = self.node, of.node, _of_a_part(self)
        if not same and not (self._is_line() and of._is_line()):
            _refuse(f"{what} of {of!r}: a round tube (thickness=) takes no part of another curve", "Make it a copy of that one, "
                    "which has the same shape, and give the copy its look.")
        if ours.parent is not theirs.parent:
            _refuse(f"{what} of {of!r}, which is in a group that holds this one not", "Make it a copy of that one, track.copy(), "
                    "which lies where it lies.")
        if not same:
            ours.table, ours.by, ours.closed = theirs.table, dict(theirs.by), theirs.closed
            if "rows" in vars(self) or "rows" in vars(of):
                self.__dict__["rows"] = vars(of).get("rows")
            self.__dict__.pop("_HULL", None)
        for prop in PLACING:
            setattr(ours, prop, theirs.base(prop))


def _of_a_part(h) -> str:
    return f"{type(h).__name__}.pointwise_become_partial(...)"


def part_said(h, other, a, b) -> tuple:
    """What `h`, a curve or a view of one, becomes a part of: that curve, whether it is of the shape that `h` has, and the shares."""
    real, of = (vars(x).get("_real", x) if isinstance(x, Mobject) else x for x in (h, other))
    what = _of_a_part(real)
    if not isinstance(of, LineHandle):
        _refuse(f"{what} of {other!r}", "It is of another curve in space, or of itself.")
    for x in (real, of):
        if not x._is_line() and "tube" not in vars(x.node):
            _refuse(f"{what} of {x!r}, a round tube that is one mesh", "Give it stroke_width= in place of thickness=, or the curve as a "
                    "function: a part of either may be there.")
        if not x._is_line() and x.node.maps:
            _refuse(f"{what} of {x!r}, which wears an image", "Give the tube one colour, or draw it as a line, stroke_width=.")
    ours, theirs = real.node, of.node
    if real._is_line() and of._is_line():
        same = ours.table is theirs.table and ours.closed == theirs.closed and all(ours.by[n] == theirs.by[n] for n in _SHAPE)
    else:
        same = vars(ours).get("tube") is vars(theirs).get("tube")
    return of, same, (_share(a, "a"), _share(b, "b"))


def record_part(view, other, a, b) -> None:
    """What `.animate` has the part end at."""
    of, same, part = part_said(view, other, a, b)
    if not same:
        _refuse(f"{_of_a_part(view._real)} of {of!r}, which is another curve, while the scene plays", "Make it a copy of that one: part = "
                "track.copy(), and then part.animate.pointwise_become_partial(track, 0, 1).")
    held = divide(view._real.node)
    vars(view).setdefault("_cast_ends", {})[id(held), "value"] = held, "value", part


def _with_opacity(table: Table, color, opacity) -> str:
    """The name of the column of `table` that has the opacity of each point beside its colour, white where it has none."""
    if opacity.kind not in ("number", "whole") or opacity.width != 1:
        raise ValueError("Lines: 'opacity' is one number per point, from 0 to 1")
    name = "color and opacity"
    if any(c.name == name for c in table.columns):  # of other lines of the same rows
        return name
    if opacity.values is not None and (color is None or color.values is not None):
        rgb = np.ones((table.rows, 3)) if color is None else color.values
        table.constant(name, np.column_stack([rgb, opacity.values]), "color")
    else:
        rgb = [1.0] * 3 if color is None else [table.cell("color", k) for k in range(3)]
        table.formula(name, (*rgb, table.cell("opacity")), "color")
    return name


class Lines(LineHandle):
    """Draw successive points of Rows or ShaderRows, with the stroke and light options of Curve3D.

    Of `P.Rows` it reads the column that `place` names, three numbers a row, and `line`, `shown` and `along` where there are such;
    of `P.ShaderRows` the output that `place` names, `there`, and the constant `line`. Rows with the same `line` that follow one
    another are one line; one whose `shown` or `there` is 0 parts it. With `closed=True` only lines without a gap close.

    Either can give each point its own `width`, a number that multiplies `stroke_width=`, and `color`, which multiplies the
    stroke's colour or emission. With this column the stroke starts white, not yellow. `P.Rows` takes colours, and `opacity`, a
    number from 0 to 1, beside or without them. A shader's `color` has three components (RGB) or four (RGB and opacity), encoded
    unless `kinds={"color": "light"}` says linear light.

    Lines of a shader that works in the space of a thing (`P.ShaderRows(..., frame=actor)`) go along with it, wherever it goes and
    whatever it lies in, and are an object of their own: they come, fade and leave by themselves, also while the thing isn't seen.
    It has to be in the scene. Give nothing its place a second time: `P.Group(actor, ink).shift(P.UP)` moves both once. The lines'
    own place, turn and size are inside of the thing's: `ink.shift(P.UP)` moves them along its up.

    That the thing needn't be seen is so of `frame=` alone. A mesh whose points the shader reads, `skin=actor.mesh("face")`, has to be
    drawn for as long as the lines are: hidden or at opacity 0 it is refused, also where it is a part of the frame.

    `ink.copy()` goes along with the same thing by the same values. `P.Group(actor, ink).copy()` holds a copy of each, the lines
    made from the copy of the actor by values of their own, `lines.rows.animate.set(smile=1)`; `lines.rows` is what they are of.
    """

    _FOLLOWS = ("rows",)

    def __init__(self, rows, *, place: str = "place", color=None, stroke_width=None, closed: bool = False, opacity=None,
                 emission=None, emission_strength=1, unlit=None, blend=None, motion_blur=None, smears=None, cap_style=None,
                 casts_shadows=None, key: str | None = None):
        from palladion.rows import Rows
        from palladion.shader import ShaderRows
        from palladion.theme.colors import PURE_YELLOW, WHITE

        self.__dict__["rows"] = rows
        if isinstance(rows, ShaderRows):
            rows = rows.rows
        elif isinstance(rows, Rows) and rows.table.makers():
            raise TypeError("Lines: this is the table inside of a P.ShaderRows. Give that itself, P.Lines(ink) and not "
                            "P.Lines(ink.rows): it has the shader's values, which the lines are drawn and copied with")
        if not isinstance(rows, Rows):
            raise TypeError(f"Lines: give P.Rows or P.ShaderRows, not {type(rows).__name__}")
        columns = {c.name: c for c in rows.table.columns}
        if not isinstance(place, str) or place not in columns or (columns[place].kind, columns[place].width) != ("place", 3):
            raise ValueError(f"Lines(place={place!r}): name a 'place' column of three numbers; these rows have {', '.join(columns)}")
        named = {"place": place}
        if "line" in columns:
            c = columns["line"]
            if c.kind != "whole" or c.width != 1 or c.values is None:
                raise ValueError("Lines: 'line' is a constant whole number for each row")
            named["line"] = "line"
        if "width" in columns and place != "width":
            c = columns["width"]
            if c.kind != "number" or c.width != 1:
                raise ValueError("Lines: 'width' is one number per point, multiplying stroke_width=")
            named["width"] = "width"
        if "color" in columns and place != "color":
            c = columns["color"]
            if c.kind not in ("color", "light") or c.width not in (3, 4):
                raise ValueError("Lines: 'color' is a colour per point: P.Rows(color=[P.RED, P.BLUE, ...]) or a shader's float3 or float4")
            named["color"] = "color"
        default = WHITE if "color" in named else PURE_YELLOW
        if "stroke_width" in columns and place != "stroke_width":
            raise ValueError("Lines: give stroke_width= to Lines, and call the column of the rows 'width': it multiplies that at each point")
        if rows.table.makers():
            for name in ("opacity", "shown", "along"):
                if name == place or name not in columns or columns[name].maker is None:
                    continue
                if name == "shown":
                    raise ValueError("Lines: for a shader's 'shown', use 'uint there' with range (0, 1)")
                if name == "along":
                    raise ValueError("Lines: 'along' cannot come from a shader; give the points in stroke order")
                raise ValueError("Lines: a shader's 'opacity' is the fourth component of its 'float4 color'; opacity= of Lines is the whole stroke's")
            if "there" in columns:
                named["shown"] = "there"
        else:
            named.update({n: n for n in ("shown", "along") if n in columns})
            if "opacity" in columns and place != "opacity":
                named["color"] = _with_opacity(rows.table, columns.get(named.get("color")), columns["opacity"])
            if holes := [n for n in ("width", "opacity") if n in getattr(rows.table, "holes", ()) and n != place]:
                raise ValueError(f"Lines: {holes[0]!r} is nan at some points: give a number there, and leave points out by 'shown'")
        self._draw(rows.table, columns=named, closed=closed, color=color, default=default, stroke_width=stroke_width,
                   opacity=opacity, emission=emission, emission_strength=emission_strength, unlit=unlit, blend=blend,
                   motion_blur=motion_blur, smears=smears, cap_style=cap_style, casts_shadows=casts_shadows, key=key)


__all__ = ["LineHandle", "Lines", "table_of"]
