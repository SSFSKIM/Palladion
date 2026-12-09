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
and put `buff` below it, all in the frame turned so that `direction` points down.

Manim turns the target there and back; here a copy is turned, so the author's target
is left as it was. The `Line` that `BraceBetweenPoints` and `ArcBrace` measure is a
construction aid and is not keyed. `get_tex` returns a new, unkeyed equation, as a
copy is: it is the author's, not a piece of the brace, and may be asked for twice.
`BraceLabel` and `BraceText` are V6's.
"""

from __future__ import annotations

import re

import numpy as np

from palladion.mobject import VMobject
from palladion.theme.colors import BLACK
from palladion.theme.constants import DEFAULT_MOBJECT_TO_MOBJECT_BUFFER, DOWN, LEFT, ORIGIN, RIGHT, UP

from ._params import classified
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
        angle = -np.arctan2(*direction[:2]) + np.pi
        # Manim turns the target by -angle and back; a copy turned gives the same corners.
        turned = mobject.copy()
        turned.rotate(-angle, about_point=ORIGIN)
        left = turned.get_corner(DOWN + LEFT)
        right = turned.get_corner(DOWN + RIGHT)
        target_width = right[0] - left[0]
        linear_section_length = max(0, (target_width * sharpness - _DEFAULT_MIN_WIDTH) / 2)
        self._path_segments = _PathReader(_PATH_TEMPLATE.format(linear_section_length, -linear_section_length)).read()
        self.long_lines = long_lines
        self.should_subdivide_sharp_curves = should_subdivide_sharp_curves
        self.should_remove_null_curves = should_remove_null_curves
        super().__init__(stroke_width=stroke_width, fill_opacity=fill_opacity, **kwargs)
        self.set_stroke(background_stroke_color, background_stroke_width, background=True, family=False)
        self.flip(RIGHT)
        self.stretch_to_fit_width(target_width)
        self.shift(left - self.get_corner(UP + LEFT) + self.buff * DOWN)
        self.rotate(angle, about_point=ORIGIN)

    def generate_points(self) -> None:
        self._set_points(_svg_path_points(self._path_segments))

    def init_points(self) -> None:
        self.generate_points()

    def put_at_tip(self, mob, use_next_to: bool = True, **kwargs):
        """Puts `mob` beyond the brace's tip: `next_to` the tip in the rounded direction,
        or centred on the tip and moved out by half its width plus `buff`."""
        if use_next_to:
            mob.next_to(self.get_tip(), np.round(self.get_direction()), **kwargs)
        else:
            mob.move_to(self.get_tip())
            buff = kwargs.get("buff", DEFAULT_MOBJECT_TO_MOBJECT_BUFFER)
            shift_distance = mob.width / 2.0 + buff
            mob.shift(self.get_direction() * shift_distance)
        return self

    def get_text(self, *text: str, **kwargs):
        raise NotImplementedError("Brace.get_text is not available yet: it makes a Tex, which waits for V6; "
                                  "get_tex makes a MathTex")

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
        """The unit vector from the brace's centre to its tip."""
        vect = self.get_tip() - self.get_center()
        return vect / np.linalg.norm(vect)


class BraceBetweenPoints(Brace):
    """A brace as long as the segment from `point_1` to `point_2`; with no `direction`, on
    its right as one goes from `point_1` to `point_2`."""

    @classified(expression=("point_1", "point_2"), structural={"direction": "which side of the target the brace is on"})
    def __init__(self, point_1, point_2, direction=ORIGIN, **kwargs) -> None:
        if all(np.asarray(direction) == ORIGIN):
            line_vector = np.array(point_2) - np.array(point_1)
            direction = np.array([line_vector[1], -line_vector[0], 0])
        super().__init__(Line(point_1, point_2), direction=direction, **kwargs)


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
        self.shift(arc.get_arc_center())


__all__ = ["Brace", "BraceBetweenPoints", "ArcBrace"]
