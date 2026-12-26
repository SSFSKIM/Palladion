"""Braces: a curly brace under a mobject, between two points, or along an arc (C3 V4; AD4).

Ported from `manim/mobject/svg/brace.py` of Manim CE 0.20.1 (MIT; licences in this
directory, NOTICE.md), with the path conversion of `VMobjectFromSVGPath`
(`manim/mobject/svg/svg_mobject.py`), operation for operation. A `Brace`'s points come
from Manim's SVG path template, whose two straight runs are set to the length that
makes the brace as wide as its target times `sharpness`; the path is read here by a
parser of the commands the template uses, ported from `svgelements` 1.9.6 (the parser
Manim reads it with; MIT, its licence beside this file as `SVGELEMENTS-LICENSE.txt`,
NOTICE.md): relative coordinates become absolute by adding the current
point, as it adds them. Each segment becomes one cubic curve as Manim converts it
(a straight segment with its handles at thirds, and a closing line where the path
does not end at its start). The brace is then flipped, stretched to the target's width
and put `buff` below it, all in the frame turned so that `direction` points down. Where a
sloped brace's label goes is ours, not Manim's (`put_at_tip`).

Manim turns the target there and back; here a copy is turned, so the author's target
is left as it was (an expression path's copy too). A live view takes no turn: with
`direction` along an axis its box's corners are read and turned by quarter turns
exactly; another direction is refused. The runs'
length, where it varies, enters the template's points, which are affine in it, as the
points at 0 plus it times their change to 1. A `BraceBetweenPoints` whose points vary
and that is given no direction is turned by the segment's own direction, so it stays on
the segment's right as Manim's is, whichever way the segment points.

The `Line` that `BraceBetweenPoints` and `ArcBrace` measure is a construction aid and
is not keyed. `get_tex` returns a new, unkeyed equation, as a copy is: it is the
author's, not a piece of the brace, and may be asked for twice. `BraceLabel` and
`BraceText` are V6's.
"""

from __future__ import annotations

import re

import numpy as np

from palladion import expr as X
from palladion.mobject import VMobject
from palladion.mobject.in_frame import goes_with
from palladion.mobject.values import Vector, as_point, split_constant
from palladion.mobject.values import point as point_of
from palladion.paint.node import making
from palladion.theme.colors import BLACK
from palladion.theme.constants import DEFAULT_MOBJECT_TO_MOBJECT_BUFFER, DOWN, LEFT, ORIGIN, RIGHT, UP

from ._params import classified
from ._space import norm, varies
from .arc import Arc
from .line import Line

# Manim's template (brace.py), a path whose "h{0}"/"h{1}" runs are the linear sections.
_PATH_TEMPLATE = (
    "m0.01216 0c-0.01152 0-0.01216 6.103e-4 -0.01216 0.01311v0.007762c0.06776 0.122 0.1799 0.1455 0.2307 "
    "0.1455h{0}c0.03046 3.899e-4 0.07964 0.00449 0.1246 0.02636 0.0537 0.02695 0.07418 0.05816 0.08648 0.07769 "
    "0.001562 0.002538 0.004539 0.002563 0.01098 0.002563 0.006444-2e-8 0.009421-2.47e-5 0.01098-0.002563 "
    "0.0123-0.01953 0.03278-0.05074 0.08648-0.07769 0.04491-0.02187 0.09409-0.02597 0.1246-0.02636h{0}c0.05077 "
    "0 0.1629-0.02346 0.2307-0.1455v-0.007762c-1.78e-6 -0.0125-6.365e-4 -0.01311-0.01216-0.01311-0.006444-3.919e-8 "
    "-0.009348 2.448e-5 -0.01091 0.002563-0.0123 0.01953-0.03278 0.05074-0.08648 0.07769-0.04491 0.02187-0.09416 "
    "0.02597-0.1246 0.02636h{1}c-0.04786 0-0.1502 0.02094-0.2185 0.1256-0.06833-0.1046-0.1706-0.1256-0.2185-0.1256h{1}"
    "c-0.03046-3.899e-4 -0.07972-0.004491-0.1246-0.02636-0.0537-0.02695-0.07418-0.05816-0.08648-0.07769-0.001562"
    "-0.002538-0.004467-0.002563-0.01091-0.002563z"
)
_DEFAULT_MIN_WIDTH = 0.90552
_SHOULDERS = 19, 35  # the points of a brace as far to one side of its tip (28) as to the other, where the cusp starts

# svgelements' lexical patterns: a command, and a number, a close or a separator.
_FLOAT = r"[-+]?[0-9]*\.?[0-9]+(?:[eE][-+]?[0-9]+)?"
_COMMAWSP = r"[ ,\t\n\x09\x0A\x0C\x0D]+"
_COMMAND_RE = re.compile(rf"(?P<COMMAND>[MmZzLlHhVvCcSsQqTtAa])|(?P<SKIP>{_COMMAWSP})")
_SVG_NUMBER = re.compile(rf"(?P<FLOAT>{_FLOAT})|(?P<CLOSE>[Zz])|(?P<SKIP>{_COMMAWSP})")


class _PathReader:
    """svgelements' `SVGLexicalParser` and `Path` building, for the relative `m`, `c`,
    `h`, `v` and `z` the template uses: a list of segments `(kind, points)`, each point
    an `(x, y)` pair, `kind` one of "move", "line", "cubic" and "close"."""

    def __init__(self, d: str) -> None:
        self.d = d
        self.pos = 0
        self.segments: list[tuple[str, tuple]] = []
        self.current: tuple[float, float] | None = None
        self.z_point: tuple[float, float] | None = None

    def _command(self) -> str | None:
        while self.pos < len(self.d):
            match = _COMMAND_RE.match(self.d, self.pos)
            if match is None:
                return None
            self.pos = match.end()
            if match.lastgroup == "SKIP":
                continue
            return match.group()
        return None

    def _more(self) -> bool:
        while self.pos < len(self.d):
            match = _SVG_NUMBER.match(self.d, self.pos)
            if match is None or match.lastgroup == "CLOSE":
                return False
            if match.lastgroup == "SKIP":
                self.pos = match.end()
                continue
            return True
        return False

    def _number(self) -> float:
        while self.pos < len(self.d):
            match = _SVG_NUMBER.match(self.d, self.pos)
            if match is None or match.lastgroup == "CLOSE":
                break
            self.pos = match.end()
            if match.lastgroup == "SKIP":
                continue
            return float(match.group())
        raise ValueError(f"a number expected at {self.pos} of the path")

    def _rcoord(self) -> tuple[float, float]:
        x = self._number()
        y = self._number()
        if self.current is None:
            return x, y
        return x + self.current[0], y + self.current[1]

    def _append(self, kind: str, *points) -> None:
        self.segments.append((kind, points))
        self.current = points[-1]

    def read(self) -> list[tuple[str, tuple]]:
        while (cmd := self._command()) is not None:
            if cmd == "z":
                if self._more():
                    raise ValueError("numbers after a close")
                self._append("close", self.z_point)
            elif cmd == "m":
                self.z_point = self._rcoord()
                self._append("move", self.z_point)
                while self._more():
                    self._append("line", self._rcoord())
            elif cmd == "c":
                while True:
                    c1, c2, end = self._rcoord(), self._rcoord(), self._rcoord()
                    self._append("cubic", c1, c2, end)
                    if not self._more():
                        break
            elif cmd in ("h", "v"):
                while True:
                    value = self._number()
                    x, y = self.current
                    self._append("line", (x + value, y) if cmd == "h" else (x, y + value))
                    if not self._more():
                        break
            else:
                raise ValueError(f"the brace's path reader reads m, c, h, v and z, not {cmd!r}")
        return self.segments


def _svg_path_points(segments) -> np.ndarray:
    """`VMobjectFromSVGPath.handle_commands` for cubic curves (Cairo's four points each)."""
    all_points: list[np.ndarray] = []
    last_move = None
    last_true_move = None

    def p3(xy) -> np.ndarray:
        return np.array([xy[0], xy[1], 0.0])

    def add_cubic(start, cp1, cp2, end) -> None:
        nonlocal last_move
        all_points.extend([start, cp1, cp2, end])
        last_move = end

    def add_line(start, end) -> None:
        add_cubic(start, (start + start + end) / 3, (start + end + end) / 3, end)

    for kind, points in segments:
        if kind == "move":
            last_move = last_true_move = p3(points[0])
        elif kind == "line":
            add_line(last_move, p3(points[0]))
        elif kind == "cubic":
            add_cubic(last_move, p3(points[0]), p3(points[1]), p3(points[2]))
        else:  # close: a closing line unless the path already ends at its start
            if abs(np.linalg.norm(last_move - last_true_move)) > 0.0001:
                add_line(last_move, last_true_move)
    return np.array(all_points, ndmin=2, dtype="float64").reshape(-1, 3)


def _quarter(point, k: int):
    """`point` turned by `k` quarter turns about the origin (counter-clockwise), exactly."""
    x, y, z = point
    for _ in range(k % 4):
        x, y = -y, x
    return point_of([x, y, z])


def _difference(a, b):
    """`a - b`, a number where the two differ by a number (an expression they share
    cancels: a target moved by an expression keeps its width)."""
    (ea, ca), (eb, cb) = split_constant(a), split_constant(b)
    return ca - cb if ea is eb else a - b


class Brace(VMobject):
    """A curly brace on the `direction` side of `mobject`, `buff` from it, as wide as it;
    `sharpness` lengthens the straight runs (the tips stay the template's size).

    `long_lines`, `should_subdivide_sharp_curves` and `should_remove_null_curves` are
    `VMobjectFromSVGPath`'s, kept as attributes: Manim acts on them only in its OpenGL
    renderer, so the points do not depend on them."""

    @classified(
        expression=("buff", "sharpness"),
        structural={"direction": "which side of the target the brace is on"},
        targets=("mobject",),
        inert=(
            "stroke_width",
            "fill_opacity",
            "background_stroke_width",
            "background_stroke_color",
            "long_lines",
            "should_subdivide_sharp_curves",
            "should_remove_null_curves",
        ),
    )
    def __init__(self, mobject, direction=DOWN, buff: float = 0.2, sharpness: float = 2, stroke_width: float = 0,
                 fill_opacity: float = 1.0, background_stroke_width: float = 0, background_stroke_color=BLACK,
                 long_lines: bool = False, should_subdivide_sharp_curves: bool = False,
                 should_remove_null_curves: bool = False, **kwargs) -> None:
        self.buff = buff
        left, target_width, angle = self._measure(mobject, direction)
        if varies(target_width) or varies(sharpness):
            # The runs' length `L` that varies: the template's points are affine in it, so
            # they are those at 0 plus `L` times the change to those at 1.
            linear_section_length = np.maximum(0.0, (target_width * sharpness - _DEFAULT_MIN_WIDTH) / 2)
            at_0, at_1 = (_svg_path_points(_PathReader(_PATH_TEMPLATE.format(x, -x)).read()).astype(object).view(Vector)
                          for x in (0.0, 1.0))
            self._template_points = at_0 + (at_1 - at_0) * linear_section_length
        else:
            linear_section_length = max(0, (target_width * sharpness - _DEFAULT_MIN_WIDTH) / 2)
            self._template_points = _svg_path_points(
                _PathReader(_PATH_TEMPLATE.format(linear_section_length, -linear_section_length)).read())
        self.long_lines = long_lines
        self.should_subdivide_sharp_curves = should_subdivide_sharp_curves
        self.should_remove_null_curves = should_remove_null_curves
        super().__init__(stroke_width=stroke_width, fill_opacity=fill_opacity, **kwargs)
        self.set_stroke(background_stroke_color, background_stroke_width, background=True, family=False)
        with making():
            self._stand(target_width, left, buff, angle)
        self._built_pts = self._pts

    def _stand(self, target_width, left, buff, angle) -> None:
        """From the template to its side of the target."""
        self.flip(RIGHT)
        self.stretch_to_fit_width(target_width)
        self.shift(left - self.get_corner(UP + LEFT) + (Vector(DOWN) * buff if varies(buff) else buff * DOWN))
        if isinstance(angle, np.ndarray):  # a turn given by its matrix
            self.apply_matrix(angle, about_point=ORIGIN)
            self._built_axis = None
        else:
            self.rotate(angle, about_point=ORIGIN)
            # Built along an axis, the tip points straight out from the centre whatever the
            # brace's width (the template is symmetric about its cusp): Manim's rounded
            # direction is that axis while the brace keeps the shape it was built with.
            axis = np.round(np.array([np.sin(angle), -np.cos(angle), 0.0]), 12)
            self._built_axis = axis if np.count_nonzero(axis) == 1 else None

    def _measure(self, mobject, direction):
        """The lower left corner and the width of the target turned by `-angle` about the
        origin, and `angle`, which turns `direction` to DOWN.

        Manim turns the target there and back; a copy turned gives the same corners (an
        expression path's too). A live view takes no turn: for a direction along an axis,
        its corners are read from its box and turned by the quarter turns, exactly."""
        angle = -np.arctan2(*direction[:2]) + np.pi
        if getattr(mobject, "_real", None) is None:
            turned = mobject.copy()
            turned.rotate(-angle, about_point=ORIGIN)
            left = turned.get_corner(DOWN + LEFT)
            right = turned.get_corner(DOWN + RIGHT)
            return left, _difference(right[0], left[0]), angle
        if direction[0] != 0 and direction[1] != 0:
            raise TypeError(f"{type(self).__name__}: a brace on a live view is measured along the view's box (a view "
                            "takes no turn), which is turned by quarter turns only, so its direction is UP, DOWN, LEFT "
                            "or RIGHT; for another direction, brace the mobject itself (an expression path follows "
                            "what it is built from) or a copy turned to one of those directions, and turn the brace")
        k = int(round(angle / (np.pi / 2))) % 4  # quarter turns that take `direction` to DOWN
        left = _quarter(mobject.get_corner(_quarter(DOWN + LEFT, k)), -k)
        right = _quarter(mobject.get_corner(_quarter(DOWN + RIGHT, k)), -k)
        return left, _difference(right[0], left[0]), angle

    def generate_points(self) -> None:
        self._set_points(self._template_points)

    def init_points(self) -> None:
        self.generate_points()

    def put_at_tip(self, mob, use_next_to: bool = True, **kwargs):
        """Puts `mob` beyond the brace's tip, straight out from it, with `buff` between; where the
        brace turns or grows, `mob` follows. With `use_next_to=False` it is centred on the tip and
        moved out by half its width plus `buff`.

        Differs from Manim, named: Manim puts `mob` `next_to` the tip in the rounded direction, so
        beside a sloped brace it stands above, below or cornerwise from the tip, off the middle."""
        if use_next_to:
            at = None if kwargs.keys() - {"buff"} else self._beyond(
                [mob.length_over_dim(i) / 2 for i in range(3)], kwargs.get("buff", DEFAULT_MOBJECT_TO_MOBJECT_BUFFER))
            if at is None:
                mob.next_to(self.get_tip(), self._rounded_direction(), **kwargs)
            else:
                mob.move_to(at)
        else:
            mob.move_to(self.get_tip())
            buff = kwargs.get("buff", DEFAULT_MOBJECT_TO_MOBJECT_BUFFER)
            shift_distance = mob.width / 2.0 + buff
            mob.shift(self.get_direction() * shift_distance)
        goes_with(mob, self)
        return self

    def _beyond(self, half, buff):
        """Where the middle of a box of half sizes `half` is, straight out from the tip and as far as
        Manim's `next_to` would put it; None for a brace along an axis, where that is Manim's place."""
        if self._along_an_axis():
            return None
        points = self.points
        tip = points[28]
        out = point_of([(_difference(t, a) + _difference(t, b)) / 2 for t, a, b in zip(
            tip, points[_SHOULDERS[0]], points[_SHOULDERS[1]], strict=True)])  # from between two points on either side
        out = out / norm(out)
        if not varies(out) and np.count_nonzero(np.abs(out) > 1e-9) == 1:
            return None
        far = sum(np.abs(o) * (h + buff) for o, h in zip(out, half) if varies(o) or o)
        return tip + point_of([o * far for o in out])

    def _along_an_axis(self) -> bool:
        """Whether the brace was built along an axis, and only its size and place can vary."""
        from palladion.mobject.membership import owner_of
        from palladion.mobject.vmobject import _identity

        return (self._built_axis is not None and self._pts is self._built_pts and _identity(self.node)
                and not self._submobjects and owner_of(self) is None
                and type(self).generate_points is Brace.generate_points)

    def _rounded_direction(self) -> np.ndarray:
        """Manim's `np.round(get_direction())`, which picks the side of a mobject put at
        the tip, so it is a number. Where only a translation varies it is the direction read
        without it, unless a component is within 1e-9 of a half, where the translation's own
        rounding decides Manim's side. Where the direction is an expression, it is the axis a
        standard brace (Brace's own template) was built along while it keeps that shape, with
        no owner. Otherwise it is refused, naming the form that follows the tip. Parity ends
        where the coordinates no longer resolve the cusp's depth (a brace about 1e16 wide)."""
        tip, center = self.get_tip(), self.get_center()
        vect = tip - center
        if not isinstance(vect, Vector) or vect.dtype != object:
            return np.round(vect / np.linalg.norm(vect))
        translated = self._translated_direction(tip, center)
        if translated is not None:
            d = translated / np.linalg.norm(translated)
            if not np.any(np.abs(np.abs(d) - 0.5) < 1e-9):
                return np.round(d)
        else:
            if self._along_an_axis():
                return self._built_axis.copy()
        raise TypeError(f"{type(self).__name__}.put_at_tip: the brace's direction varies here, and its rounding "
                        "decides which side of the mobject meets the tip, which is fixed when the scene is written; "
                        "use `put_at_tip(mob, use_next_to=False)`, which follows the tip along the direction")

    def get_text(self, *text: str, **kwargs):
        """A new `Tex` of `text` put at the tip (`put_at_tip`'s keywords)."""
        from palladion.tex import Tex

        text_mob = Tex(*text)
        self.put_at_tip(text_mob, **kwargs)
        return text_mob

    def get_tex(self, *tex: str, **kwargs):
        """A new `MathTex` of `tex` put at the tip (`put_at_tip`'s keywords)."""
        from palladion.tex import MathTex

        tex_mob = MathTex(*tex)
        self.put_at_tip(tex_mob, **kwargs)
        return tex_mob

    def get_tip(self) -> np.ndarray:
        """The point of the brace's middle cusp (Cairo's point 28)."""
        return self.points[28]

    def get_direction(self) -> np.ndarray:
        """The unit vector from the brace's centre to its tip: numbers where a translation
        that varies (a `buff`, a target's place) moves the tip and the centre alike, else an
        expression."""
        tip, center = self.get_tip(), self.get_center()
        vect = tip - center
        if isinstance(vect, Vector) and vect.dtype == object:
            vect = self._translated_direction(tip, center)
            if vect is None:
                vect = tip - center
                return vect / norm(vect)
        return vect / np.linalg.norm(vect)

    def _translated_direction(self, tip, center):
        """`tip - center` as numbers where only a translation varies, else None: each
        component's expression cancels, or the brace's own points are numbers and nothing
        but a translation stands between them and the scene (no turn of its own or of an
        owner), so the difference is read where the brace stands untranslated."""
        parts = []
        for t, c in zip(tip, center, strict=True):
            (et, ct), (ec, cc) = split_constant(t), split_constant(c)
            if et is not ec:
                break
            parts.append(ct - cc)
        else:
            return np.array(parts)
        from palladion.mobject.membership import owner_of
        from palladion.mobject.vmobject import _identity

        if self._pts.dtype == object or not _identity(self.node) or self._submobjects or owner_of(self) is not None:
            return None
        local = VMobject()
        local._set_points(self._pts)
        return self._pts[28] - np.asarray(local.get_center(), dtype=float)


class BraceBetweenPoints(Brace):
    """A brace as long as the segment from `point_1` to `point_2`; with no `direction`, on
    its right as one goes from `point_1` to `point_2`."""

    @classified(expression=("point_1", "point_2"), structural={"direction": "which side of the target the brace is on"})
    def __init__(self, point_1, point_2, direction=ORIGIN, **kwargs) -> None:
        self._along = None
        if all(np.asarray(direction) == ORIGIN):
            if varies(point_1) or varies(point_2):
                # The side is the segment's right, which a direction that varies would not
                # say: the brace is turned by the segment's own direction (`_measure`).
                self._along = as_point(point_1), as_point(point_2)
                direction = DOWN
            else:
                line_vector = np.array(point_2) - np.array(point_1)
                direction = np.array([line_vector[1], -line_vector[0], 0])
        super().__init__(Line(point_1, point_2), direction=direction, **kwargs)

    def _measure(self, mobject, direction):
        """With points that vary and no direction: the turn that takes the segment's
        direction `u` to RIGHT (so its right side down), as its matrix `[[ux, -uy], [uy, ux]]`
        (Manim's turn by `π` where the points coincide), and the start turned back by it,
        which is the turned segment's lower left corner, its z the middle of the segment's
        (Manim's corner takes the middle of the z bounds); the width is the segment's length."""
        if self._along is None:
            return super()._measure(mobject, direction)
        p1, p2 = self._along
        v = p2 - p1
        n = norm([v[0], v[1]])
        coincide = X.eq(n, 0.0)
        ux, uy = X.where(coincide, -1.0, v[0] / n), X.where(coincide, 0.0, v[1] / n)
        z = (np.maximum(p1[2], p2[2]) + np.minimum(p1[2], p2[2])) / 2 if varies([p1[2], p2[2]]) else \
            (max(p1[2], p2[2]) + min(p1[2], p2[2])) / 2
        left = point_of([ux * p1[0] + uy * p1[1], ux * p1[1] - uy * p1[0], z])
        return left, n, np.array([[ux, -uy], [uy, ux]], dtype=object)


class ArcBrace(Brace):
    """A brace along `arc` (by default a unit arc of 2 radians about the x axis), outside
    it for `direction=RIGHT` and inside for `LEFT`: a straight brace on the arc's angle
    span, mapped through the complex exponential. Arcs of radius under 0.3 get the brace
    of radius 0.3, shifted to their centre."""

    @classified(
        structural={
            "arc": "the brace's size (Manim's construction branches on the arc's radius against 1 and 0.3)",
            "direction": "which side of the arc the brace is on",
        },
    )
    def __init__(self, arc: Arc | None = None, direction=RIGHT, **kwargs) -> None:
        if arc is None:
            arc = Arc(start_angle=-1, angle=2, radius=1)
        arc_end_angle = arc.start_angle + arc.angle
        line = Line(UP * arc.start_angle, UP * arc_end_angle)
        scale_shift = RIGHT * np.log(arc.radius)

        if arc.radius >= 1:
            line.scale(arc.radius, about_point=ORIGIN)
            super().__init__(line, direction=direction, **kwargs)
            self.scale(1 / arc.radius, about_point=ORIGIN)
        else:
            super().__init__(line, direction=direction, **kwargs)

        if arc.radius >= 0.3:
            self.shift(scale_shift)
        else:
            self.shift(RIGHT * np.log(0.3))

        self.apply_complex_function(np.exp)
        self._built_axis = None  # mapped through exp: no longer the direction it was built with
        self.shift(arc.get_arc_center())


__all__ = ["Brace", "BraceBetweenPoints", "ArcBrace"]
