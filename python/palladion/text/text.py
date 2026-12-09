"""`Text`: a string as one core text node, whose letters are its members (C3 AD9, AD12; V6 M6).

Manim renders text through Pango at `font_size / 4.8` points at 96 dpi and scales by
0.05, so an em is `font_size / 72` units (measured on the pinned Manim from a
monospaced face's advance). Filled at opacity 1 with no stroke, as Manim's. Its ink
box comes from the measure provider (`palladion.mobject.typeset`), and it is centred
on it, as Manim centres a text.

**Its letters are members**, as Manim's are, by the lazy base an equation has
(`palladion.glyphs.typeset`): a `Text` is one path until a member is used (`t[1]`,
iteration, `len`, `t.chars`' members, a per-glyph animation through `declare_glyphs`,
a gradient across its letters, a background behind them), and then declares a glyph
node per typeset item at once, from the structure the provider gives for the text
(the typesetting library's text request, with no wrap). Its members are the
typesetter's items in the typesetter's order, which is Manim's own rule: ligatures are
on, so a member is a shaped glyph and not a character, and whitespace is no member
(`Text("a b")` has 2). `t.chars` is a lazy collection of the same glyphs, as Manim's
`chars` is a group of its submobjects. A text has no syntax tree: no selection by term;
selection by substring and the options that style ranges of letters are C2's.

Differences from Manim 0.20.1, named. The count at a ligature follows the face, as it
does in Manim (`Text("office")` is 4 members in the bundled face, measured in both;
Manim's default face gives 5). Manim's `text` attribute drops spaces and line breaks
after construction; here it is the string given.
"""

from __future__ import annotations

from palladion.core import Text as CoreText
from palladion.core import TextStyle
from palladion.glyphs.parts import GlyphSelection, TypesetGlyph
from palladion.glyphs.typeset import GlyphTypeset
from palladion.mobject.style import apply_style
from palladion.theme.colors import WHITE
from palladion.theme.text import ITALIC, NORMAL, OBLIQUE, SLANTS, WEIGHTS

EM_PER_FONT_SIZE = 1 / 72


class TextGlyph(TypesetGlyph):
    """One letter of a text (a shaped glyph: a ligature is one), as a node (AD9)."""


class Text(GlyphTypeset):
    _KIND = "text"
    _GLYPH = TextGlyph
    _NOUN = "text"
    _A_NOUN = "a text"
    _KEEP_ALL = ("and a text draws all of its letters or none (C3 AD9): to hide one, set_opacity(0) on it; to leave it "
                 "out of what a later animation acts on, use a VGroup of the letters wanted")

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
        self._init_glyph_typeset(apply_style(node, color=color, fill_opacity=1.0, stroke_width=0.0))
        self.text, self._font_size = text, font_size
        self._parts = []
        self._selections_hear = True

    # -- the lazy base's seams (`palladion.glyphs.typeset`) ------------------------------------
    def _typeset_source(self) -> str:
        return self.text

    def _has_source_glyphs(self) -> bool:
        return not self.text.isspace() and bool(self.text)

    @property
    def chars(self) -> GlyphSelection:
        """Its letters, as one collection (Manim's `chars`): resolved when its members are
        first needed, so reading `chars` declares nothing."""
        chars = self.__dict__.get("_chars")
        if chars is None or chars._equation is not self:  # a copy's names the copy
            chars = self.__dict__["_chars"] = GlyphSelection(self, _every_item, what="chars")
        return chars


def _every_item(text) -> list[int]:
    return list(range(len(text._structure.items)))
