"""Manim CE 0.20.1's colour type and constants, by value (C3 AD12; the full theme is V3's M2).

Ported from `manim/utils/color/manim_colors.py` and `manim/utils/color/core.py` of Manim
CE 0.20.1 (MIT: the licences of 3Blue1Brown and of the Manim Community developers,
MANIM-LICENSE.txt and MANIM-LICENSE.community.txt beside this file): the constants' names
and hex values, and `ManimColor` with its conversions. A `Color` is sRGB-encoded red,
green and blue in [0, 1], a tuple, so it is a property value as it stands: 2D paint
blends in sRGB-encoded values (root I4, Manim parity).

`ManimColor` is a `Color` carrying Manim's parsing, an alpha, and the methods Manim's
scenes call on a colour; every constant here is one, and so is what `color()` returns,
so a style keyword takes either as it takes a tuple. Its alpha is not paint: Manim's
style reads a colour's red, green and blue and takes opacity from its own keywords, as
here. Its methods compute in encoded sRGB as Manim's do (interpolation included), with
Manim's rounding (`to_hex` truncates). Its equality is exact over red, green, blue and
alpha where Manim's is numpy's allclose, so a colour keys a dict or a set as a tuple does. A method of Manim's colour that scenes do not
call is not carried: reaching it raises, naming the tuple form to write.
"""

from __future__ import annotations

import colorsys
import random
import re
from collections.abc import Iterator

import numpy as np

_FLOAT = frozenset((float,))
_HEX = re.compile(r"^#?([0-9a-fA-F]{6})$")
_MANIM_HEX = re.compile("((?<=#)|(?<=0x))[A-F0-9]{3,8}", re.IGNORECASE)  # Manim's `re_hex`


_RANGE = ('a colour written as numbers is red, green and blue as floats in [0, 1]; got {rgb}. Write "#FF8000", '
          'floats in [0, 1] such as (1.0, 0.5, 0.0), or ManimColor((255, 128, 0)) for Manim\'s 0-255 integers')


def _refuse_other(value):
    """Refuses what is no colour in any form."""
    from palladion.shader.effects import refuse_as_colour

    refuse_as_colour(value)
    raise TypeError("a colour is one of P's, `P.BLUE`, a string, \"#58C4DD\", or red, green and blue from 0 to 1, "
                    f"`(.35, .77, .87)`, not {type(value).__name__}")


def _triple(values) -> tuple:
    try:
        rgb = tuple(float(c) for c in values)
    except TypeError:
        _refuse_other(values)
    if len(rgb) != 3:
        raise ValueError(f"a colour has 3 components, got {len(rgb)}")
    return rgb


class Color(tuple):
    """An sRGB-encoded colour, `Color("#58C4DD")` or `Color((r, g, b))` with floats in [0, 1].

    Numbers outside [0, 1] are refused: Manim reads `(255, 128, 0)` as 0-255 integers (and
    `(1, 0, 0)` as 1/255 red), so a tuple written the Manim way would otherwise draw wrong
    in silence. `ManimColor(...)` reads a tuple as Manim does. A colour the SDK computes
    (a blend, a decoded material, a read paint) is built without this check."""

    def __new__(cls, value):
        if isinstance(value, str):
            m = _HEX.match(value)
            if not m:
                raise ValueError(f"a colour is '#RRGGBB', not {value!r}")
            h = m.group(1)
            rgb = tuple(int(h[i:i + 2], 16) / 255 for i in (0, 2, 4))
        else:
            rgb = _triple(value)
            if not isinstance(value, Color) and not all(0.0 <= c <= 1.0 for c in rgb):
                raise ValueError(_RANGE.format(rgb=tuple(c.item() if isinstance(c, np.generic) else c for c in value)))
        return super().__new__(cls, rgb)

    @property
    def hex(self) -> str:
        return "#" + "".join(f"{round(c * 255):02X}" for c in self)

    def __repr__(self) -> str:
        return f"Color({self.hex!r})"


class LiveColor(tuple):
    """A colour that follows a value: red, green and blue, sRGB-encoded, at least one of them an
    expression. `interpolate_color(a, b, x.value)` and `expr.where(x.value > 0, a, b)` give one, and
    every colour setter takes it. It mixes as a fixed colour does (`interpolate`, `darker`, `lighter`, `invert`), and has no hex form
    and no colour arithmetic, which are of numbers."""

    def __new__(cls, value):
        rgb = tuple(value)
        if len(rgb) != 3:
            raise ValueError(f"a colour has 3 components, got {len(rgb)}")
        return super().__new__(cls, rgb)

    def interpolate(self, other, alpha) -> LiveColor:
        return _mixed(self, other, alpha)

    def darker(self, blend: float = 0.2) -> LiveColor:
        return _mixed(self, BLACK, blend)

    def lighter(self, blend: float = 0.2) -> LiveColor:
        return _mixed(self, WHITE, blend)

    def invert(self) -> LiveColor:
        return LiveColor(1.0 - c for c in self)

    def __getattr__(self, name: str):
        if hasattr(ManimColor, name):
            from palladion.expr import call_site
            from palladion.ir.diagnostics import DiagnosticError

            raise DiagnosticError(
                "TIME_VARYING_READ", f"a colour that follows a value has no .{name}: it is three expressions, not the "
                "numbers of one colour. Compute from the fixed colours first and mix them last, with "
                "interpolate_color(a, b, value) or expr.where(condition, a, b)", *call_site())
        raise AttributeError(f"'LiveColor' object has no attribute {name!r}")

    def __repr__(self) -> str:
        return "LiveColor(...)"


def _live(value) -> bool:
    """Whether `value` is three components of which one is an expression."""
    if isinstance(value, LiveColor):
        return True
    if isinstance(value, (ManimColor, str)) or not isinstance(value, (tuple, list, np.ndarray)) or len(value) != 3:
        return False
    if _FLOAT.issuperset(map(type, value)):
        return False
    from palladion.expr import Expr

    return any(isinstance(c, Expr) for c in value)


def color(value) -> ManimColor:
    """A colour from a `Color`, a string ('#RRGGBB' or 'RRGGBB', Manim's other hex forms, a
    colour name) or three numbers in [0, 1] (others are refused: `Color`), as a `ManimColor`; three of
    which one is an expression are a `LiveColor`."""
    if isinstance(value, ManimColor):
        return value
    if getattr(value, "stops", None) is not None:
        _refuse_gradient(value)
    if isinstance(value, LiveColor):
        return value
    if _live(value):
        return LiveColor(value)
    if isinstance(value, Color):
        return ManimColor._of(value, 1.0)
    if isinstance(value, str):
        return ManimColor._of(Color(value), 1.0) if _HEX.match(value) else ManimColor(value) if is_color(value) else _of_token(value)
    return ManimColor._of(Color(value), 1.0)


def is_color(word: str) -> bool:
    """Whether a word is a colour by itself: a hex form or a colour's name."""
    return _HEX.match(word) is not None or word.upper() in COLORS or bool(re.search(_MANIM_HEX, word))


def _of_token(word: str):
    """The colour that a word names in the scene's theme (`theme.tokens`), which follows the theme."""
    from .tokens import has, named, unknown

    if not has(word):
        raise ValueError(f"Color {word} not found: {unknown(word, colors=True)}")
    return named(word, "a colour", "colour")


def _refuse_gradient(value):
    raise TypeError(f"one colour is needed here, and {value!r} is a gradient: give one of its colours, "
                    "`gradient.stops[0].color`, or write the gradient you want with other colours")


def _computed(values) -> ManimColor:
    """An opaque colour the SDK computed (a blend, a decoded material, a paint read back):
    three numbers, which may lie outside [0, 1] (Manim's unclamped arithmetic). Not for an
    author's input, which `color()` checks."""
    values = tuple(values)
    return LiveColor(values) if _live(values) else ManimColor._of(_triple(values), 1.0)


def srgb_to_linear(c: Color) -> tuple[float, float, float]:
    """The sRGB transfer function inverted: for scene-referred (lit) materials."""
    if isinstance(c, LiveColor):
        from palladion import expr as X

        return tuple(X.where(x <= 0.04045, x / 12.92, X.maximum((x + 0.055) / 1.055, 0.0) ** 2.4) for x in map(X.lift, c))
    return tuple(x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c)


def linear_to_srgb(c) -> ManimColor:
    """The sRGB transfer function: a lit material's linear reflectance as a colour."""
    if _live(c):
        from palladion import expr as X

        return LiveColor(X.where(x <= 0.0031308, 12.92 * x, 1.055 * X.maximum(x, 0.0) ** (1 / 2.4) - 0.055) for x in map(X.lift, c))
    return _computed([12.92 * x if x <= 0.0031308 else 1.055 * x ** (1 / 2.4) - 0.055 for x in _triple(c)])


def exact_srgb(c) -> ManimColor:
    """`linear_to_srgb`, but a colour of 8 bits where that decodes to `c` exactly: the one it was made from."""
    out = linear_to_srgb(c)
    if isinstance(out, LiveColor) or not all(0.0 <= x <= 1.0 for x in out):  # a linear value above 1 has no 8-bit colour
        return out
    return color(out.hex) if srgb_to_linear(Color(out.hex)) == tuple(c) else out


# Manim's colour methods Palladion does not carry (no scene calls them): reaching one says
# what to write instead.
_NOT_CARRIED = frozenset({
    "_internal_value", "_internal_space", "_construct_from_space", "_internal_from_integer",
    "_internal_from_hex_string", "_internal_from_int_rgb", "_internal_from_rgb", "_internal_from_int_rgba",
    "_internal_from_rgba", "_internal_from_string", "get_hex", "get_rgb",
})


def _floats(value) -> bool:
    return all(isinstance(x, float) for x in value)


class ManimColor(Color):
    """Manim's colour: `ManimColor("#FC6255")`, `ManimColor(RED)`, `ManimColor((r, g, b))`
    (floats in [0, 1], or integers in [0, 255] when any item is not a float, as Manim
    reads a sequence), a 4-sequence with alpha, an integer `0xRRGGBB`, Manim's colour
    names, or `None` (black); `alpha` is its opacity, 1 by default."""

    def __new__(cls, value=None, alpha: float = 1.0):
        if value is None:
            rgba = (0.0, 0.0, 0.0, alpha)
        elif isinstance(value, ManimColor):
            rgba = (*value, value._alpha)
        elif isinstance(value, Color):
            rgba = (*value, alpha)  # a plain colour has no alpha to keep
        elif isinstance(value, (int, np.integer)) and not isinstance(value, bool):
            v = int(value)
            rgba = (((v >> 16) & 0xFF) / 255, ((v >> 8) & 0xFF) / 255, (v & 0xFF) / 255, alpha)
        elif isinstance(value, Iterator):
            return cls(tuple(value), alpha)  # how dataclasses.asdict and copy rebuild a tuple
        elif isinstance(value, str):
            m = _MANIM_HEX.search(value)
            rgba = _from_hex(m.group(), alpha) if m is not None else _from_name(value, alpha)
        elif isinstance(value, (list, tuple, np.ndarray)):
            n = len(value)
            if n not in (3, 4):
                raise ValueError(f"ManimColor only accepts lists/tuples/arrays of length 3 or 4, not {n}")
            if _floats(value):
                rgba = (*(float(x) for x in value[:3]), float(value[3]) if n == 4 else alpha)
            else:
                ints = np.asarray(value, dtype=np.float64) / 255
                rgba = (*(float(x) for x in ints[:3]), float(ints[3]) if n == 4 else alpha)
        elif callable(getattr(value, "get_hex", None)):
            m = _MANIM_HEX.search(value.get_hex())
            if m is None:
                raise ValueError(f"Failed to parse a color from {value}")
            rgba = _from_hex(m.group(), alpha)
        else:
            if getattr(value, "stops", None) is not None:
                _refuse_gradient(value)
            from palladion.shader.effects import refuse_as_colour

            refuse_as_colour(value)
            raise TypeError("ManimColor only accepts int, str, list[int, int, int], list[int, int, int, int], "
                            f"list[float, float, float], list[float, float, float, float], not {type(value)}")
        return cls._of(rgba[:3], rgba[3])

    @classmethod
    def _of(cls, rgb, alpha) -> ManimColor:
        self = tuple.__new__(cls, tuple(float(x) for x in rgb))
        self._alpha = float(alpha)
        return self

    @classmethod
    def _from_internal(cls, rgba) -> ManimColor:
        return cls._of(rgba[:3], rgba[3])

    def _rgba(self) -> np.ndarray:
        return np.array((*self, self._alpha), dtype=np.float64)

    def __getattr__(self, name: str):
        if name in _NOT_CARRIED:
            raise AttributeError(f"ManimColor.{name} is Manim's, not carried by Palladion: a colour is its sRGB tuple "
                                 "(r, g, b) in [0, 1]; read it with tuple(c), c.to_rgb() or c.to_rgba(), and make one "
                                 "with ManimColor.from_rgb(...) or ManimColor.from_rgba(...)")
        raise AttributeError(f"'{type(self).__name__}' object has no attribute {name!r}")

    # -- conversions -------------------------------------------------------------------------
    def to_integer(self) -> int:
        return int.from_bytes((np.array(self) * 255).astype(dtype=np.byte).tobytes(), "big")

    def to_rgb(self) -> np.ndarray:
        return np.array(self, dtype=np.float64)

    def to_int_rgb(self) -> np.ndarray:
        return (np.array(self, dtype=np.float64) * 255).astype(int)

    def to_rgba(self) -> np.ndarray:
        return self._rgba()

    def to_int_rgba(self) -> np.ndarray:
        return (self._rgba() * 255).astype(int)

    def to_rgba_with_alpha(self, alpha: float) -> np.ndarray:
        return np.array((*self, alpha), dtype=np.float64)

    def to_int_rgba_with_alpha(self, alpha: float) -> np.ndarray:
        tmp = self._rgba() * 255
        tmp[3] = alpha * 255
        return tmp.astype(int)

    def to_hex(self, with_alpha: bool = False) -> str:
        r, g, b = self
        out = f"#{int(r * 255):02X}{int(g * 255):02X}{int(b * 255):02X}"
        return out + f"{int(self._alpha * 255):02X}" if with_alpha else out

    def to_hsv(self) -> np.ndarray:
        return np.array(colorsys.rgb_to_hsv(*self.to_rgb()))

    def to_hsl(self) -> np.ndarray:
        hls = colorsys.rgb_to_hls(*self.to_rgb())
        return np.array([hls[0], hls[2], hls[1]])

    # -- new colours ---------------------------------------------------------------------------
    def invert(self, with_alpha: bool = False) -> ManimColor:
        new = 1.0 - self._rgba()
        if not with_alpha:
            new[-1] = self._alpha
        return self._from_internal(new)

    def interpolate(self, other: ManimColor, alpha: float) -> ManimColor:
        """The colour `alpha` of the way to `other`, over red, green, blue and alpha in encoded sRGB."""
        if _varies(alpha) or isinstance(other, LiveColor):
            return _mixed(self, other, alpha)
        alpha = float(alpha)
        return self._from_internal(self._rgba() * (1 - alpha) + ManimColor(other)._rgba() * alpha)

    def darker(self, blend: float = 0.2) -> ManimColor:
        return self.interpolate(ManimColor("#000000"), blend).opacity(self._alpha)

    def lighter(self, blend: float = 0.2) -> ManimColor:
        return self.interpolate(ManimColor("#FFFFFF"), blend).opacity(self._alpha)

    def contrasting(self, threshold: float = 0.5, light=None, dark=None) -> ManimColor:
        luminance, _, _ = colorsys.rgb_to_yiq(*self.to_rgb())
        if luminance < threshold:
            return light if light is not None else ManimColor("#FFFFFF")
        return dark if dark is not None else ManimColor("#000000")

    def opacity(self, opacity: float) -> ManimColor:
        return self._of(self, opacity)

    def into(self, class_type):
        return class_type._from_internal(self._rgba())

    @classmethod
    def from_rgb(cls, rgb, alpha: float = 1.0) -> ManimColor:
        return cls._from_internal(ManimColor(rgb, alpha)._rgba())

    @classmethod
    def from_rgba(cls, rgba) -> ManimColor:
        return cls(rgba)

    @classmethod
    def from_hex(cls, hex_str: str, alpha: float = 1.0) -> ManimColor:
        return cls._from_internal(ManimColor(hex_str, alpha)._rgba())

    @classmethod
    def from_hsv(cls, hsv, alpha: float = 1.0) -> ManimColor:
        return cls._from_internal(ManimColor(colorsys.hsv_to_rgb(*hsv), alpha)._rgba())

    @classmethod
    def from_hsl(cls, hsl, alpha: float = 1.0) -> ManimColor:
        return cls._from_internal(ManimColor(colorsys.hls_to_rgb(hsl[0], hsl[2], hsl[1]), alpha)._rgba())

    @classmethod
    def parse(cls, color, alpha: float = 1.0):
        """One colour, or a list of colours from a list or tuple of them."""
        if isinstance(color, (list, tuple)) and not isinstance(color, Color):
            return [cls._from_internal(ManimColor(c, alpha)._rgba()) for c in color]
        return cls._from_internal(ManimColor(color, alpha)._rgba())

    @staticmethod
    def gradient(colors, length):
        raise NotImplementedError("ManimColor.gradient is not implemented in Manim either: use color_gradient")

    # -- Manim's dunders -----------------------------------------------------------------------
    def __repr__(self) -> str:
        return f"{type(self).__name__}('{self.to_hex()}')"

    def __str__(self) -> str:
        return self.to_hex()

    def __eq__(self, other) -> bool:
        # Exact over red, green, blue and alpha; a plain colour or tuple is opaque. Manim's is
        # numpy's allclose, which is not transitive and which no hash can agree with: a
        # named difference, so a colour keys a dict and a set as a tuple does.
        if isinstance(other, ManimColor):
            return tuple.__eq__(self, other) and self._alpha == other._alpha
        if isinstance(other, tuple):
            return tuple.__eq__(self, other) and self._alpha == 1.0
        return tuple.__eq__(self, other)

    def __ne__(self, other) -> bool:
        eq = self.__eq__(other)
        return eq if eq is NotImplemented else not eq

    __hash__ = tuple.__hash__

    def _arith(self, other, op) -> ManimColor:
        if isinstance(other, (int, float, np.integer, np.floating)) and not isinstance(other, bool):
            return self._from_internal(op(self._rgba(), float(other)))
        if isinstance(other, Color):
            return self._from_internal(op(self._rgba(), ManimColor(other)._rgba()))
        return NotImplemented

    def __add__(self, other): return self._arith(other, np.add)
    def __radd__(self, other): return self + other
    def __sub__(self, other): return self._arith(other, np.subtract)
    def __rsub__(self, other): return self - other  # Manim's own (it is not other - self)
    def __mul__(self, other): return self._arith(other, np.multiply)
    def __rmul__(self, other): return self * other
    def __truediv__(self, other): return self._arith(other, np.true_divide)
    def __rtruediv__(self, other): return self / other  # Manim's own, as __rsub__

    def _not_carried(self, *_):
        raise TypeError("this operator of Manim's colour is not carried by Palladion: compute on c.to_rgba() and make "
                        "the colour with ManimColor.from_rgba(...)")

    __floordiv__ = __rfloordiv__ = __mod__ = __rmod__ = __pow__ = __rpow__ = _not_carried
    __and__ = __or__ = __xor__ = _not_carried

    def __invert__(self) -> ManimColor:
        return self.invert()

    def __int__(self) -> int:
        return self.to_integer()

    def __getitem__(self, index):
        if isinstance(index, (int, np.integer)) and index == 3:
            return self._alpha  # Manim's index 3 is the alpha
        return tuple.__getitem__(self, index)

    def __getnewargs__(self):
        return ((*self, self._alpha),)


def _from_hex(hex_: str, alpha: float) -> tuple:
    if len(hex_) in (3, 4):
        hex_ = "".join(x * 2 for x in hex_)
    if len(hex_) == 6:
        hex_ += "FF"
    elif len(hex_) == 8:
        alpha = (int(hex_, 16) & 0xFF) / 255
    else:
        raise ValueError("Hex colors must be specified with either 0x or # as prefix and contain 6 or 8 hexadecimal "
                         "numbers")
    tmp = int(hex_, 16)
    return (((tmp >> 24) & 0xFF) / 255, ((tmp >> 16) & 0xFF) / 255, ((tmp >> 8) & 0xFF) / 255, alpha)


def _from_name(name: str, alpha: float) -> tuple:
    c = COLORS.get(name.upper())
    if c is None:
        raise ValueError(f"Color {name} not found")
    return (*c, alpha)


ParsableManimColor = ManimColor | int | str | tuple | list | np.ndarray
"""What Manim's colour arguments accept (a type alias, as Manim's)."""


# -- Manim's colour functions (`manim/utils/color/core.py`) --------------------------------

def color_to_rgb(color: ParsableManimColor) -> np.ndarray:
    return ManimColor(color).to_rgb()


def color_to_rgba(color: ParsableManimColor, alpha: float = 1.0) -> np.ndarray:
    return ManimColor(color).to_rgba_with_alpha(alpha)


def color_to_int_rgb(color: ParsableManimColor) -> np.ndarray:
    return ManimColor(color).to_int_rgb()


def color_to_int_rgba(color: ParsableManimColor, alpha: float = 1.0) -> np.ndarray:
    return ManimColor(color).to_int_rgba_with_alpha(alpha)


def rgb_to_color(rgb) -> ManimColor:
    return ManimColor.from_rgb(rgb)


def rgba_to_color(rgba) -> ManimColor:
    return ManimColor.from_rgba(rgba)


def rgb_to_hex(rgb) -> str:
    return ManimColor.from_rgb(rgb).to_hex()


def hex_to_rgb(hex_code: str) -> np.ndarray:
    return ManimColor(hex_code).to_rgb()


def color_gradient(reference_colors, length_of_output: int) -> list[ManimColor]:
    """`length_of_output` colours spread evenly over `reference_colors`, in encoded sRGB."""
    if length_of_output == 0:
        return []
    parsed = [ManimColor(c) for c in reference_colors]
    num_colors = len(parsed)
    if num_colors == 0:
        raise ValueError("Expected 1 or more reference colors. Got 0 colors.")
    if num_colors == 1:
        return parsed * length_of_output
    rgbs = [c.to_rgb() for c in parsed]
    alphas = np.linspace(0, (num_colors - 1), length_of_output)
    floors = alphas.astype("int")
    alphas_mod1 = alphas % 1
    alphas_mod1[-1] = 1
    floors[-1] = num_colors - 2
    return [rgb_to_color((rgbs[i] * (1 - alpha)) + (rgbs[i + 1] * alpha))
            for i, alpha in zip(floors, alphas_mod1, strict=True)]


def _varies(alpha) -> bool:
    from palladion.expr import Expr

    return isinstance(alpha, Expr) and (alpha.has_time or alpha.has_param or alpha.has_loop)


def _mixed(a, b, alpha) -> LiveColor:
    """The colour `alpha` of the way from `a` to `b`, one of the three an expression."""
    return LiveColor(x * (1 - alpha) + y * alpha for x, y in zip(color(a), color(b), strict=True))


def interpolate_color(color1: ParsableManimColor, color2: ParsableManimColor, alpha: float) -> ManimColor:
    """`color1.interpolate(color2, alpha)`: over red, green, blue and alpha in encoded sRGB. An `alpha`
    that follows a value gives a colour that follows it (`LiveColor`); outside 0 to 1 it goes past
    the two colours, as numbers do."""
    color1, color2 = (color(c) if isinstance(c, str) else c for c in (color1, color2))
    if _varies(alpha) or isinstance(color1, LiveColor):
        return _mixed(color1, color2, alpha)
    return ManimColor(color1).interpolate(color2, alpha)


def random_bright_color() -> ManimColor:
    """One of Manim's colours drawn with Python's `random`, averaged with white."""
    curr_rgb = color_to_rgb(random.choice(_ALL))
    return ManimColor(0.5 * (curr_rgb + np.ones(3)))


WHITE = ManimColor("#FFFFFF")
GRAY_A = ManimColor("#DDDDDD")
GREY_A = ManimColor("#DDDDDD")
GRAY_B = ManimColor("#BBBBBB")
GREY_B = ManimColor("#BBBBBB")
GRAY_C = ManimColor("#888888")
GREY_C = ManimColor("#888888")
GRAY_D = ManimColor("#444444")
GREY_D = ManimColor("#444444")
GRAY_E = ManimColor("#222222")
GREY_E = ManimColor("#222222")
BLACK = ManimColor("#000000")
LIGHTER_GRAY = ManimColor("#DDDDDD")
LIGHTER_GREY = ManimColor("#DDDDDD")
LIGHT_GRAY = ManimColor("#BBBBBB")
LIGHT_GREY = ManimColor("#BBBBBB")
GRAY = ManimColor("#888888")
GREY = ManimColor("#888888")
DARK_GRAY = ManimColor("#444444")
DARK_GREY = ManimColor("#444444")
DARKER_GRAY = ManimColor("#222222")
DARKER_GREY = ManimColor("#222222")
PURE_RED = ManimColor("#FF0000")
PURE_GREEN = ManimColor("#00FF00")
PURE_BLUE = ManimColor("#0000FF")
PURE_CYAN = ManimColor("#00FFFF")
PURE_MAGENTA = ManimColor("#FF00FF")
PURE_YELLOW = ManimColor("#FFFF00")
BLUE_A = ManimColor("#C7E9F1")
BLUE_B = ManimColor("#9CDCEB")
BLUE_C = ManimColor("#58C4DD")
BLUE_D = ManimColor("#29ABCA")
BLUE_E = ManimColor("#236B8E")
BLUE = ManimColor("#58C4DD")
DARK_BLUE = ManimColor("#236B8E")
TEAL_A = ManimColor("#ACEAD7")
TEAL_B = ManimColor("#76DDC0")
TEAL_C = ManimColor("#5CD0B3")
TEAL_D = ManimColor("#55C1A7")
TEAL_E = ManimColor("#49A88F")
TEAL = ManimColor("#5CD0B3")
GREEN_A = ManimColor("#C9E2AE")
GREEN_B = ManimColor("#A6CF8C")
GREEN_C = ManimColor("#83C167")
GREEN_D = ManimColor("#77B05D")
GREEN_E = ManimColor("#699C52")
GREEN = ManimColor("#83C167")
YELLOW_A = ManimColor("#FFF1B6")
YELLOW_B = ManimColor("#FFEA94")
YELLOW_C = ManimColor("#F7D96F")
YELLOW_D = ManimColor("#F4D345")
YELLOW_E = ManimColor("#E8C11C")
YELLOW = ManimColor("#F7D96F")
GOLD_A = ManimColor("#F7C797")
GOLD_B = ManimColor("#F9B775")
GOLD_C = ManimColor("#F0AC5F")
GOLD_D = ManimColor("#E1A158")
GOLD_E = ManimColor("#C78D46")
GOLD = ManimColor("#F0AC5F")
RED_A = ManimColor("#F7A1A3")
RED_B = ManimColor("#FF8080")
RED_C = ManimColor("#FC6255")
RED_D = ManimColor("#E65A4C")
RED_E = ManimColor("#CF5044")
RED = ManimColor("#FC6255")
MAROON_A = ManimColor("#ECABC1")
MAROON_B = ManimColor("#EC92AB")
MAROON_C = ManimColor("#C55F73")
MAROON_D = ManimColor("#A24D61")
MAROON_E = ManimColor("#94424F")
MAROON = ManimColor("#C55F73")
PURPLE_A = ManimColor("#CAA3E8")
PURPLE_B = ManimColor("#B189C6")
PURPLE_C = ManimColor("#9A72AC")
PURPLE_D = ManimColor("#715582")
PURPLE_E = ManimColor("#644172")
PURPLE = ManimColor("#9A72AC")
PINK = ManimColor("#D147BD")
LIGHT_PINK = ManimColor("#DC75CD")
ORANGE = ManimColor("#FF862F")
LIGHT_BROWN = ManimColor("#CD853F")
DARK_BROWN = ManimColor("#8B4513")
GRAY_BROWN = ManimColor("#736357")
GREY_BROWN = ManimColor("#736357")
LOGO_WHITE = ManimColor("#ECE7E2")
LOGO_GREEN = ManimColor("#87C2A5")
LOGO_BLUE = ManimColor("#525893")
LOGO_RED = ManimColor("#E07A5F")
LOGO_BLACK = ManimColor("#343434")

COLORS = {name: value for name, value in globals().items() if isinstance(value, ManimColor)}
_ALL = list(COLORS.values())  # Manim's `_all_manim_colors`, in its order
__all__ = ["Color", "color", "srgb_to_linear", "linear_to_srgb", "COLORS", *COLORS, "ManimColor", "ParsableManimColor",
           "color_to_rgb", "color_to_rgba", "color_to_int_rgb", "color_to_int_rgba", "rgb_to_color", "rgba_to_color",
           "rgb_to_hex", "hex_to_rgb", "color_gradient", "interpolate_color", "random_bright_color"]
