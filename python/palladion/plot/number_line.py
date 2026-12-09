"""`NumberLine` and `UnitInterval` (C3 V7, M1; the `coords` family).

Ported from `manim/mobject/graphing/number_line.py` of Manim CE 0.20.1 (MIT: the
licences of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; NOTICE.md), operation for operation: a
number line is a `Line` (V4's port) drawn over its range, scaled to its length or unit
size, centred, given a tip, ticks and numbers, and turned; its ticks are `Line`s, its
numbers typeset nodes placed by Manim's arithmetic from their boxes.

**Values.** A conversion of an expression is an expression (C3 AD3):
`number_to_point(tracker.value)` is a point that follows the tracker, and
`point_to_number` of a point that varies with time is never a number. The line's own
geometry is constant (V3 refuses an expression in a linear edit), so only the value
converted, or a translation an expression gave the line, brings an expression in.

**Numbers** are made by `plot.numbers.decimal_number`, Manim's `DecimalNumber`
formatter and parameters on one typeset node, until V6's class takes its place. A
negative number under a line labelled straight below or above is shifted by half its
minus sign's width, as Manim aligns it: read as the first character's width when the
number has parts, else as the width of that character typeset alone at the number's
size.

**Identity (Z4).** The parts a number line makes are keyed from its key: its tip
`child_key("tip")` (V4's `add_tip`), each tick `"tick<i>"`, each number `"number<i>"`
and each label `"label<i>"`, counted over the line's life so a second `add_numbers`
takes new keys. A label the author passes in keeps its own key.
"""

from __future__ import annotations

import numpy as np

from palladion.expr import Expr
from palladion.geometry.line import Line
from palladion.mobject import Mobject, Typeset, VGroup, as_point
from palladion.theme.constants import DEFAULT_ARROW_TIP_LENGTH, DOWN, LEFT, MED_SMALL_BUFF, OUT, RIGHT, UP
from palladion.theme.default import current_theme

from ._values import (contains_expr, difference, dot, expr_batch, has_expr, interpolate, merge_dicts_recursively,
                      normalize)
from .numbers import decimal_number
from .scale import LinearBase


def _math_tex():
    from palladion.tex import MathTex

    return MathTex


class NumberLine(Line):
    """A number line with ticks, an optional tip and numbers (Manim's `NumberLine`)."""

    def __init__(self, x_range=None, length: float | None = None, unit_size: float = 1, include_ticks: bool = True,
                 tick_size: float = 0.1, numbers_with_elongated_ticks=None, longer_tick_multiple: int = 2,
                 exclude_origin_tick: bool = False, rotation: float = 0, stroke_width: float = 2.0,
                 include_tip: bool = False, tip_width: float = DEFAULT_ARROW_TIP_LENGTH,
                 tip_height: float = DEFAULT_ARROW_TIP_LENGTH, tip_shape=None, include_numbers: bool = False,
                 font_size: float = 36, label_direction=DOWN, label_constructor=None, scaling=None,
                 line_to_number_buff: float = MED_SMALL_BUFF, decimal_number_config: dict | None = None,
                 numbers_to_exclude=None, numbers_to_include=None, **kwargs):
        if numbers_to_exclude is None:
            numbers_to_exclude = []
        if numbers_with_elongated_ticks is None:
            numbers_with_elongated_ticks = []
        if label_constructor is None:
            label_constructor = _math_tex()
        if scaling is None:
            scaling = LinearBase()
        if x_range is None:
            r = current_theme().frame_x_radius
            x_range = [round(-r), round(r), 1]
        elif len(x_range) == 2:
            x_range = [*x_range, 1]
        if decimal_number_config is None:
            decimal_number_config = {"num_decimal_places": self._decimal_places_from_step(x_range[2])}

        self.x_range = np.array(x_range, dtype=float)
        self.x_min, self.x_max, self.x_step = scaling.function(self.x_range)
        self.length = length
        self.unit_size = unit_size
        self.include_ticks = include_ticks
        self.tick_size = tick_size
        self.numbers_with_elongated_ticks = numbers_with_elongated_ticks
        self.longer_tick_multiple = longer_tick_multiple
        self.exclude_origin_tick = exclude_origin_tick
        self.rotation = rotation
        self.include_tip = include_tip
        self.tip_width = tip_width
        self.tip_height = tip_height
        self.font_size = font_size
        self.include_numbers = include_numbers
        self.label_direction = label_direction
        self.label_constructor = label_constructor
        self.line_to_number_buff = line_to_number_buff
        self.decimal_number_config = decimal_number_config
        self.numbers_to_exclude = numbers_to_exclude
        self.numbers_to_include = numbers_to_include
        self.scaling = scaling
        self._made: dict[str, int] = {}
        super().__init__(self.x_range[0] * RIGHT, self.x_range[1] * RIGHT, stroke_width=stroke_width, **kwargs)

        if self.length:
            self.set_length(self.length)
            self.unit_size = self.get_unit_size()
        else:
            self.scale(self.unit_size)
        self.center()

        if self.include_tip:
            self.add_tip(tip_length=self.tip_height, tip_width=self.tip_width, tip_shape=tip_shape)
            self.tip.set_stroke(self.stroke_color, self.stroke_width)

        if self.include_ticks:
            self.add_ticks()

        self.rotate(self.rotation)
        if self.include_numbers or self.numbers_to_include is not None:
            if self.scaling.custom_labels:
                tick_range = self.get_tick_range()
                custom_labels = self._custom_labels(
                    tick_range, unit_decimal_places=decimal_number_config["num_decimal_places"])
                self.add_labels(dict(zip(tick_range, custom_labels, strict=True)))
            else:
                self.add_numbers(x_values=self.numbers_to_include, excluding=self.numbers_to_exclude,
                                 font_size=self.font_size)

    def _custom_labels(self, tick_range, **kwargs) -> list:
        """The scaling's own labels for `tick_range`, each keyed as this line's next label."""
        labels = list(self.scaling.get_custom_labels(tick_range, **kwargs))
        for label in labels:
            label.node.key = self._part_key("label")
        return labels

    def _part_key(self, role: str) -> str | None:
        """The key of the next part in `role` this line makes: `<key>.<role><i>`."""
        i = self._made.get(role, 0)
        self._made[role] = i + 1
        return self.child_key(f"{role}{i}")

    # -- turning ------------------------------------------------------------------------
    def rotate_about_zero(self, angle: float, axis=OUT, **kwargs) -> NumberLine:
        return self.rotate_about_number(0, angle, axis, **kwargs)

    def rotate_about_number(self, number: float, angle: float, axis=OUT, **kwargs) -> NumberLine:
        return self.rotate(angle, axis, about_point=self.n2p(number), **kwargs)

    # -- ticks --------------------------------------------------------------------------
    def add_ticks(self) -> None:
        """Adds the ticks, as `self.ticks`."""
        made = []
        elongated_tick_size = self.tick_size * self.longer_tick_multiple
        elongated_tick_offsets = np.array(self.numbers_with_elongated_ticks) - self.x_min
        for x in self.get_tick_range():
            size = self.tick_size
            if np.any(np.isclose(x - self.x_min, elongated_tick_offsets)):
                size = elongated_tick_size
            made.append(self._tick(x, size, self._part_key("tick")))
        ticks = VGroup(*made)  # one membership change, not one per tick
        self.add(ticks)
        self.ticks = ticks

    def get_tick(self, x: float, size: float | None = None) -> Line:
        """A tick at `x`, of half-length `size` (the line's `tick_size` by default)."""
        return self._tick(x, size, None)

    def _tick(self, x, size, key) -> Line:
        if size is None:
            size = self.tick_size
        result = Line(size * DOWN, size * UP, key=key)
        result.rotate(self.get_angle())
        result.move_to(self.number_to_point(x))
        result.match_style(self)
        return result

    def get_tick_marks(self) -> VGroup:
        return self.ticks

    def get_tick_range(self) -> np.ndarray:
        """The values the ticks (and by default the numbers) stand at: from zero outward
        when the range holds zero, else from its lower end, by its step."""
        x_min, x_max, x_step = self.x_range
        if not self.include_tip:
            x_max += 1e-6
        if x_min < x_max < 0 or x_max > x_min > 0:
            tick_range = np.arange(x_min, x_max, x_step)
        else:
            start_point = 0
            if self.exclude_origin_tick:
                start_point += x_step
            x_min_segment = np.arange(start_point, np.abs(x_min) + 1e-6, x_step) * -1
            x_max_segment = np.arange(start_point, x_max, x_step)
            tick_range = np.unique(np.concatenate((x_min_segment, x_max_segment)))
        return self.scaling.function(tick_range)

    # -- conversions --------------------------------------------------------------------
    def number_to_point(self, number):
        """The scene point of `number` (or a column of points for a list of numbers), on
        the line wherever it now is; an expression gives a point that follows it."""
        if isinstance(number, Expr):
            number = self.scaling.inverse_function(number)
            alpha = (number - self.x_range[0]) / (self.x_range[1] - self.x_range[0])
            return interpolate(self.get_start(), self.get_end(), alpha)
        if np.ndim(number) > 0 and (contains_expr(number) or self._moved_by_expr()):
            # Manim's shape, a row per number, each converted alone.
            return expr_batch([list(self.number_to_point(n if isinstance(n, Expr) else float(n)))
                               for n in np.asarray(number, dtype=object).reshape(-1)])
        number = np.asarray(number)
        scalar = number.ndim == 0
        number = self.scaling.inverse_function(number)
        alphas = (number - self.x_range[0]) / (self.x_range[1] - self.x_range[0])
        alphas = float(alphas) if scalar else np.vstack(alphas)
        return interpolate(self.get_start(), self.get_end(), alphas)

    def point_to_number(self, point):
        """The number at the projection of `point` on the line; an expression where the
        point holds one."""
        if np.ndim(point) == 2 and (contains_expr(point) or self._moved_by_expr()):
            # Manim's shape, a number per point, each converted alone.
            return expr_batch([self.point_to_number(as_point(row, "p2n")) for row in point])
        if not has_expr(point):
            point = np.asarray(point)
        start, end = self.get_start_and_end()
        along = difference(end, start)
        unit_vect = normalize(along)
        offset = difference(point, start) if has_expr(point) or has_expr(start) else point - start
        proportion = dot(offset, unit_vect) / np.dot(along, unit_vect)
        if isinstance(self.scaling, LinearBase):
            return interpolate(self.x_min, self.x_max, proportion)
        # A scaled axis: the value drawn at that proportion, so p2n inverts n2p. (The
        # pinned Manim interpolates between the scaled ends, which on a logarithmic
        # axis is not the number drawn there.)
        return self.scaling.function(interpolate(self.x_range[0], self.x_range[1], proportion))

    def n2p(self, number):
        return self.number_to_point(number)

    def p2n(self, point):
        return self.point_to_number(point)

    def _moved_by_expr(self) -> bool:
        return has_expr(self.get_start()) or has_expr(self.get_end())

    def get_vector(self) -> np.ndarray:
        """End minus start: constant however an expression moved the line."""
        return difference(self.get_end(), self.get_start())

    def get_length(self) -> float:
        start, end = self.get_start_and_end()
        return float(np.linalg.norm(difference(start, end)))

    def get_unit_size(self) -> float:
        return self.get_length() / (self.x_range[1] - self.x_range[0])

    def get_unit_vector(self) -> np.ndarray:
        return super().get_unit_vector() * self.unit_size

    def __matmul__(self, other):
        return self.n2p(other)

    def __rmatmul__(self, other):
        if isinstance(other, Mobject):
            other = other.get_center()
        return self.p2n(other)

    # -- numbers and labels -------------------------------------------------------------
    def get_number_mobject(self, x: float, direction=None, buff: float | None = None, font_size: float | None = None,
                           label_constructor=None, **number_config):
        """The number `x` placed beside the line at `x` (Manim's `DecimalNumber`, as
        `plot.numbers.decimal_number` makes it)."""
        return self._number_mobject(x, direction, buff, font_size, label_constructor, None, **number_config)

    def _number_mobject(self, x, direction, buff, font_size, label_constructor, key, **number_config):
        number_config_merged = merge_dicts_recursively(self.decimal_number_config, number_config)
        if direction is None:
            direction = self.label_direction
        if buff is None:
            buff = self.line_to_number_buff
        if font_size is None:
            font_size = self.font_size
        if label_constructor is None:
            label_constructor = self.label_constructor
        num_mob = decimal_number(x, font_size=font_size, mob_class=label_constructor, key=key,
                                 **number_config_merged)
        num_mob.next_to(self.number_to_point(x), direction=direction, buff=buff)
        if x < 0 and self.label_direction[0] == 0:
            # Align without the minus sign
            num_mob.shift(_leading_width(num_mob, label_constructor, font_size) * LEFT / 2)
        return num_mob

    def get_number_mobjects(self, *numbers: float, **kwargs) -> VGroup:
        if len(numbers) == 0:
            numbers = self.default_numbers_to_display()
        return VGroup([self.get_number_mobject(number, **kwargs) for number in numbers])

    def default_numbers_to_display(self) -> list:
        """The numbers shown when none are named: the tick values less `numbers_to_exclude`.
        (The pinned Manim calls this method and defines it nowhere, so its
        `get_number_mobjects()` and `get_labels()` raise AttributeError; this is the
        set `add_numbers` shows by default.)"""
        return [x for x in self.get_tick_range() if x not in self.numbers_to_exclude]

    def get_labels(self) -> VGroup:
        return self.get_number_mobjects()

    def add_numbers(self, x_values=None, excluding=None, font_size: float | None = None, label_constructor=None,
                    **kwargs) -> NumberLine:
        """Adds a number at each of `x_values` (the tick values by default) less
        `excluding`, as `self.numbers`."""
        if x_values is None:
            x_values = self.get_tick_range()
        if excluding is None:
            excluding = self.numbers_to_exclude
        if font_size is None:
            font_size = self.font_size
        if label_constructor is None:
            label_constructor = self.label_constructor
        kwargs = dict(kwargs)
        direction, buff = kwargs.pop("direction", None), kwargs.pop("buff", None)
        made = [self._number_mobject(x, direction, buff, font_size, label_constructor, self._part_key("number"),
                                     **kwargs) for x in x_values if x not in excluding]
        numbers = VGroup(*made)
        self.add(numbers)
        self.numbers = numbers
        return self

    def add_labels(self, dict_values: dict, direction=None, buff: float | None = None, font_size: float | None = None,
                   label_constructor=None) -> NumberLine:
        """Adds the label of each value of `dict_values` at its key, as `self.labels`: a
        mobject as it is, else made by `label_constructor` from the value's string."""
        direction = self.label_direction if direction is None else direction
        buff = self.line_to_number_buff if buff is None else buff
        font_size = self.font_size if font_size is None else font_size
        if label_constructor is None:
            label_constructor = self.label_constructor
        labels = VGroup()
        for x, label in dict_values.items():
            if isinstance(label, str) and label_constructor is _math_tex():
                label = _tex(label, self._part_key("label"))
            elif not (isinstance(label, Mobject) and label._VECTOR):
                label = self._create_label_tex(label, label_constructor, key=self._part_key("label"))
            if hasattr(label, "font_size"):
                assert isinstance(label, Typeset), label
                label.font_size = font_size
            else:
                raise AttributeError(f"{label} is not compatible with add_labels.")
            label.next_to(self.number_to_point(x), direction=direction, buff=buff)
            labels.add(label)
        self.labels = labels
        self.add(labels)
        return self

    def _create_label_tex(self, label_tex, label_constructor=None, **kwargs):
        """`label_tex` if it is already a mobject, else `label_constructor` of its string."""
        if isinstance(label_tex, Mobject) and label_tex._VECTOR:
            return label_tex
        if label_constructor is None:
            label_constructor = self.label_constructor
        if isinstance(label_tex, str):
            return label_constructor(label_tex, **kwargs)
        if isinstance(label_tex, Expr):
            # A value's number, never its printed tree: a varying one raises its
            # diagnostic here, as formatting it would (C3 AD3).
            label_tex = float(label_tex)
        return label_constructor(str(label_tex), **kwargs)

    @staticmethod
    def _decimal_places_from_step(step) -> int:
        step_str = str(step)
        if "." not in step_str:
            return 0
        return len(step_str.split(".")[-1])


def _tex(text: str, key: str | None):
    """Manim's `Tex(text)`, which `add_labels` makes of a string: V6's class."""
    from palladion import vocabulary

    Tex = getattr(vocabulary, "Tex", None)
    if Tex is None:
        raise NotImplementedError("NumberLine.add_labels of a string makes a Tex, which waits for V6: pass a MathTex "
                                  "or Text of it instead")
    return Tex(text, key=key)


def _leading_width(num_mob, mob_class, font_size: float) -> float:
    """The width of a number's first character (its minus sign), as Manim reads
    `num_mob[0].width`.

    A typeset handle (V3's `Typeset`) is never asked for its members: reading them
    (`submobjects`, `len`, `bool`, `[0]`) makes a lazy equation ask the provider for its
    structure and declare its glyphs. Its first character is typeset alone, with the
    same class at the same size, which asks only for an ink box, as any placement of a
    typeset handle does; that width equals the first glyph's (the goldens pin it). The
    first character is read from the string as written: `tex_string` where the handle
    has it (a `Tex` node's source is the composed TeX, whose first character is not the
    sign), else the node's source. Anything else is a group whose members exist: its
    first member's width, as Manim's.

    When V6's `DecimalNumber` is what `plot.numbers.decimal_number` returns, its members
    exist from construction and `num_mob[0].width` is Manim's own read again: this branch
    must then ask whether the handle's members already exist (V6's `glyphs_declared`, or
    what its number class answers) before taking the typeset-alone route; that test may
    be V3's `palladion.mobject.membership.members_now(h)` once it is on this base."""
    if isinstance(num_mob, Typeset):
        written = getattr(num_mob, "tex_string", None) or num_mob.node.source
        return mob_class(written[0], font_size=font_size).width
    return num_mob[0].width


class UnitInterval(NumberLine):
    """The interval from 0 to 1 in tenths, its ends' ticks longer (Manim's `UnitInterval`)."""

    def __init__(self, unit_size: float = 10, numbers_with_elongated_ticks: list | None = None,
                 decimal_number_config: dict | None = None, **kwargs):
        numbers_with_elongated_ticks = [0, 1] if numbers_with_elongated_ticks is None else numbers_with_elongated_ticks
        decimal_number_config = ({"num_decimal_places": 1} if decimal_number_config is None
                                 else decimal_number_config)
        super().__init__(x_range=(0, 1, 0.1), unit_size=unit_size,
                         numbers_with_elongated_ticks=numbers_with_elongated_ticks,
                         decimal_number_config=decimal_number_config, **kwargs)


__all__ = ["NumberLine", "UnitInterval"]
