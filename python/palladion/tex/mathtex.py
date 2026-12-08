"""`MathTex`: an equation as one core node (C3 AD12; V6 owns the full mathematics text).

Manim compiles TeX at 10 pt, imports dvisvgm's SVG at 1 unit per big point and scales
by `font_size / 960`, so an em is `font_size · 72 / (96 · 72.27)` units (10 pt =
9.96264 bp), measured on the pinned Manim with `\\rule{1em}{1em}`. Filled at opacity
1 with no stroke, as Manim's. Until V2's glyph nodes, the equation is one node with no
parts. Its ink box comes from the measure provider (`palladion.mobject.typeset`), and
it is centred on it, as Manim centres an equation.
"""

from __future__ import annotations

from palladion.core import Equation, TextStyle
from palladion.mobject.typeset import Typeset
from palladion.mobject.style import apply_style
from palladion.theme.colors import WHITE

EM_PER_FONT_SIZE = 72 / (96 * 72.27)


class MathTex(Typeset):
    _KIND = "math"

    def __init__(self, *tex_strings: str, font_size: float = 48, color=WHITE, engine: str = "typst",
                 arg_separator: str = " ", key: str | None = None):
        if not tex_strings or not all(isinstance(t, str) for t in tex_strings):
            raise TypeError("MathTex takes one or more TeX strings")
        if not font_size > 0:
            raise ValueError("font_size must be greater than 0")
        node = Equation(arg_separator.join(tex_strings), style=TextStyle(font_size=font_size * EM_PER_FONT_SIZE),
                        engine=engine, key=key, type_name="MathTex")
        super().__init__(apply_style(node, color=color, fill_opacity=1.0, stroke_width=0.0))
        self.tex_strings = tex_strings
        self.tex_string = node.source
        self._font_size = font_size
