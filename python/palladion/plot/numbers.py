"""The numbers an axis shows (C3 V7, M1): one function that returns the handle for a
formatted number.

Ported from `manim/mobject/text/numbers.py` of Manim CE 0.20.1 (MIT: the licences of
3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; NOTICE.md): `DecimalNumber`'s formatter,
its handling of a negative zero, and the parameters it takes. Manim builds a number of
one typeset string per character, arranged in a row; until V6's `DecimalNumber` is in
the SDK, the number is one whole typeset node of the string Manim's formatter gives
(`MathTex` by default, or the `mob_class` given), measured by the measure provider like
any typeset node. V6 then returns its own class from `decimal_number`, which every
caller in `plot/` goes through, so no constructor here changes.

The parameters that only arrange the characters (`digit_buff_per_font_unit`,
`unit_buff_per_font_unit`, `edge_to_fix`) are accepted and have nothing to act on in one
node: the box of the whole string is the typesetter's.
"""

from __future__ import annotations

import numpy as np

from palladion.theme.constants import DEFAULT_FONT_SIZE, LEFT


def _formatter(include_sign: bool, group_with_commas: bool, num_decimal_places: int, field_name: str = "") -> str:
    return "".join(["{", field_name, ":", "+" if include_sign else "", "," if group_with_commas else "", ".",
                    str(num_decimal_places), "f", "}"])


def num_string(number, num_decimal_places: int = 2, include_sign: bool = False, group_with_commas: bool = True) -> str:
    """The string Manim's `DecimalNumber` shows for `number` (`_get_num_string`): its
    formatter, and a negative number that rounds to zero shown without its sign."""
    if isinstance(number, complex):
        formatter = (_formatter(include_sign, group_with_commas, num_decimal_places, "0.real")
                     + _formatter(True, group_with_commas, num_decimal_places, "0.imag") + "i")
    else:
        formatter = _formatter(include_sign, group_with_commas, num_decimal_places)
    s = formatter.format(number)
    rounded_num = np.round(number, num_decimal_places)
    if s.startswith("-") and rounded_num == 0:
        s = "+" + s[1:] if include_sign else s[1:]
    return s


def decimal_number(number: float = 0, num_decimal_places: int = 2, mob_class=None, include_sign: bool = False,
                   group_with_commas: bool = True, digit_buff_per_font_unit: float = 0.001,
                   show_ellipsis: bool = False, unit: str | None = None, unit_buff_per_font_unit: float = 0,
                   include_background_rectangle: bool = False, edge_to_fix=LEFT,
                   font_size: float = DEFAULT_FONT_SIZE, stroke_width: float = 0, fill_opacity: float = 1.0,
                   *, key: str | None = None, **kwargs):
    """The handle for `number` formatted as Manim's `DecimalNumber(number, ...)` formats
    it: one typeset node of `mob_class` (default `MathTex`) at `font_size`, of the
    number's string, then `\\dots` when `show_ellipsis`, then `unit`. Style keywords
    (`color`, ...) go to the node."""
    from palladion.tex import MathTex

    if mob_class is None:
        mob_class = MathTex
    s = num_string(number, num_decimal_places, include_sign, group_with_commas)
    if show_ellipsis:
        s += "\\dots"
    if unit is not None:
        s += r"\ " + unit.lstrip() if mob_class is MathTex and unit[:1].isspace() else unit
    mob = mob_class(s, font_size=font_size, key=key, **kwargs)
    if stroke_width != 0:
        mob.set_stroke(width=stroke_width)
    if fill_opacity != 1.0:
        mob.set_fill(opacity=fill_opacity)
    if include_background_rectangle:
        mob.add_background_rectangle()
        mob.background_rectangle.z_index = mob.z_index  # over what the number is over, or it backs nothing there
    return mob


def integer(number: float = 0, num_decimal_places: int = 0, **kwargs):
    """Manim's `Integer(number, ...)`: `decimal_number` with no decimal places."""
    return decimal_number(number, num_decimal_places=num_decimal_places, **kwargs)


__all__ = ["decimal_number", "integer", "num_string"]
