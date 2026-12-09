"""Manim CE 0.20.1's colour constants, by value (C3 AD12; the full theme is V3's M2).

Ported from `manim/utils/color/manim_colors.py` of Manim CE 0.20.1 (MIT: the licences of
3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file): the names and hex values only. A `Color`
is sRGB-encoded red, green and blue in [0, 1], a tuple where Manim's is a `ManimColor`
object, so it is a property value as it stands: 2D paint blends in sRGB-encoded values (root I4, Manim parity).
"""

from __future__ import annotations

import re

_HEX = re.compile(r"^#?([0-9a-fA-F]{6})$")


class Color(tuple):
    """An sRGB-encoded colour, `Color("#58C4DD")` or `Color((r, g, b))`."""

    def __new__(cls, value):
        if isinstance(value, str):
            m = _HEX.match(value)
            if not m:
                raise ValueError(f"a colour is '#RRGGBB', not {value!r}")
            h = m.group(1)
            rgb = tuple(int(h[i:i + 2], 16) / 255 for i in (0, 2, 4))
        else:
            rgb = tuple(float(c) for c in value)
            if len(rgb) != 3:
                raise ValueError(f"a colour has 3 components, got {len(rgb)}")
        return super().__new__(cls, rgb)

    @property
    def hex(self) -> str:
        return "#" + "".join(f"{round(c * 255):02X}" for c in self)

    def __repr__(self) -> str:
        return f"Color({self.hex!r})"


def color(value) -> Color:
    """A colour from a `Color`, a hex string or three numbers."""
    return value if isinstance(value, Color) else Color(value)


def srgb_to_linear(c: Color) -> tuple[float, float, float]:
    """The sRGB transfer function inverted: for scene-referred (lit) materials."""
    return tuple(x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c)


def linear_to_srgb(c) -> Color:
    """The sRGB transfer function: a lit material's linear reflectance as a colour."""
    return Color(tuple(12.92 * x if x <= 0.0031308 else 1.055 * x ** (1 / 2.4) - 0.055 for x in c))


WHITE = Color("#FFFFFF")
GRAY_A = Color("#DDDDDD")
GREY_A = Color("#DDDDDD")
GRAY_B = Color("#BBBBBB")
GREY_B = Color("#BBBBBB")
GRAY_C = Color("#888888")
GREY_C = Color("#888888")
GRAY_D = Color("#444444")
GREY_D = Color("#444444")
GRAY_E = Color("#222222")
GREY_E = Color("#222222")
BLACK = Color("#000000")
LIGHTER_GRAY = Color("#DDDDDD")
LIGHTER_GREY = Color("#DDDDDD")
LIGHT_GRAY = Color("#BBBBBB")
LIGHT_GREY = Color("#BBBBBB")
GRAY = Color("#888888")
GREY = Color("#888888")
DARK_GRAY = Color("#444444")
DARK_GREY = Color("#444444")
DARKER_GRAY = Color("#222222")
DARKER_GREY = Color("#222222")
PURE_RED = Color("#FF0000")
PURE_GREEN = Color("#00FF00")
PURE_BLUE = Color("#0000FF")
PURE_CYAN = Color("#00FFFF")
PURE_MAGENTA = Color("#FF00FF")
PURE_YELLOW = Color("#FFFF00")
BLUE_A = Color("#C7E9F1")
BLUE_B = Color("#9CDCEB")
BLUE_C = Color("#58C4DD")
BLUE_D = Color("#29ABCA")
BLUE_E = Color("#236B8E")
BLUE = Color("#58C4DD")
DARK_BLUE = Color("#236B8E")
TEAL_A = Color("#ACEAD7")
TEAL_B = Color("#76DDC0")
TEAL_C = Color("#5CD0B3")
TEAL_D = Color("#55C1A7")
TEAL_E = Color("#49A88F")
TEAL = Color("#5CD0B3")
GREEN_A = Color("#C9E2AE")
GREEN_B = Color("#A6CF8C")
GREEN_C = Color("#83C167")
GREEN_D = Color("#77B05D")
GREEN_E = Color("#699C52")
GREEN = Color("#83C167")
YELLOW_A = Color("#FFF1B6")
YELLOW_B = Color("#FFEA94")
YELLOW_C = Color("#F7D96F")
YELLOW_D = Color("#F4D345")
YELLOW_E = Color("#E8C11C")
YELLOW = Color("#F7D96F")
GOLD_A = Color("#F7C797")
GOLD_B = Color("#F9B775")
GOLD_C = Color("#F0AC5F")
GOLD_D = Color("#E1A158")
GOLD_E = Color("#C78D46")
GOLD = Color("#F0AC5F")
RED_A = Color("#F7A1A3")
RED_B = Color("#FF8080")
RED_C = Color("#FC6255")
RED_D = Color("#E65A4C")
RED_E = Color("#CF5044")
RED = Color("#FC6255")
MAROON_A = Color("#ECABC1")
MAROON_B = Color("#EC92AB")
MAROON_C = Color("#C55F73")
MAROON_D = Color("#A24D61")
MAROON_E = Color("#94424F")
MAROON = Color("#C55F73")
PURPLE_A = Color("#CAA3E8")
PURPLE_B = Color("#B189C6")
PURPLE_C = Color("#9A72AC")
PURPLE_D = Color("#715582")
PURPLE_E = Color("#644172")
PURPLE = Color("#9A72AC")
PINK = Color("#D147BD")
LIGHT_PINK = Color("#DC75CD")
ORANGE = Color("#FF862F")
LIGHT_BROWN = Color("#CD853F")
DARK_BROWN = Color("#8B4513")
GRAY_BROWN = Color("#736357")
GREY_BROWN = Color("#736357")
LOGO_WHITE = Color("#ECE7E2")
LOGO_GREEN = Color("#87C2A5")
LOGO_BLUE = Color("#525893")
LOGO_RED = Color("#E07A5F")
LOGO_BLACK = Color("#343434")

COLORS = {name: value for name, value in globals().items() if isinstance(value, Color)}
__all__ = ["Color", "color", "srgb_to_linear", "linear_to_srgb", "COLORS", *COLORS]
