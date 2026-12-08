"""`Text`: a string as one core text node (C3 AD12; C2 builds the full text mobjects).

Manim renders text through Pango at `font_size / 4.8` points at 96 dpi and scales by
0.05, so an em is `font_size / 72` units (measured on the pinned Manim from a
monospaced face's advance). Filled at opacity 1 with no stroke, as Manim's. Its ink
box comes from the measure provider (`palladion.mobject.typeset`), and it is centred
on it, as Manim centres a text.
"""

from __future__ import annotations

from palladion.core import Text as CoreText
from palladion.core import TextStyle
from palladion.mobject.typeset import Typeset
from palladion.mobject.style import apply_style
from palladion.theme.colors import WHITE
from palladion.theme.text import ITALIC, NORMAL, OBLIQUE, SLANTS, WEIGHTS

EM_PER_FONT_SIZE = 1 / 72


class Text(Typeset):
    _KIND = "text"

    def __init__(self, text: str, *, font_size: float = 48, color=WHITE, font: str = "", weight=NORMAL,
                 slant=NORMAL, key: str | None = None):
        if weight not in WEIGHTS:
            raise ValueError(f"weight is one of {', '.join(WEIGHTS)}, not {weight!r}")
        if slant not in SLANTS:
            raise ValueError(f"slant is one of {', '.join(SLANTS)}, not {slant!r}")
        if not font_size > 0:
            raise ValueError("font_size must be greater than 0")
        style = TextStyle(font_family=font, font_size=font_size * EM_PER_FONT_SIZE, weight=WEIGHTS[weight],
                          italic=slant in (ITALIC, OBLIQUE))
        node = CoreText(text, style=style, key=key, type_name="Text")
        super().__init__(apply_style(node, color=color, fill_opacity=1.0, stroke_width=0.0))
        self.text, self._font_size = text, font_size
