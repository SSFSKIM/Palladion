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

**A wrapped text** (agreed with V8). The build sets a text again at its solved width where
a layout width can reach it (`palladion.layout.reach.width_reaches`, the layout stage's own
rule), so its letters are drawn on lines Python does not know: a letter's geometry here is
the unwrapped line's. A read of a letter's geometry (its extent, its centre, a placement
relative to it) is refused where a width reaches the text: at the read, when one reaches it
by then; at the hand-over, naming the read's line, when one reaches it afterwards; and at
the compile, through `_width_reached` (which the layout stage's record of a pose calls),
when a pose declared there gives the width. Declaring the letters is not refused, so a
per-glyph animation of a wrapped text works; the build draws each letter where the lines
put it.

Differences from Manim 0.20.1, named. The count at a ligature follows the face, as it
does in Manim (`Text("office")` is 4 members in the bundled face, measured in both;
Manim's default face gives 5). Manim's `text` attribute drops spaces and line breaks
after construction; here it is the string given.
"""

from __future__ import annotations

from palladion.core import Text as CoreText
from palladion.core import TextStyle
from palladion.expr import call_site
from palladion.glyphs.parts import GlyphSelection, Ref, TypesetGlyph, copy_ran
from palladion.glyphs.typeset import GlyphTypeset
from palladion.mobject.style import apply_style
from palladion.theme.colors import WHITE
from palladion.theme.text import ITALIC, NORMAL, OBLIQUE, SLANTS, WEIGHTS

EM_PER_FONT_SIZE = 1 / 72


class TextGlyph(TypesetGlyph):
    """One letter of a text (a shaped glyph: a ligature is one), as a node (AD9)."""

    def _point_groups(self, anchors: bool) -> list:
        """A read of the letter's geometry: refused where a layout width reaches its text
        (`Text._letter_read`)."""
        self._equation._letter_read()
        return super()._point_groups(anchors)


_REMEDY = ("remove or change what gives the width (named above), or read the letter of a text no layout width "
           "reaches")

# Manim's `Text(line_spacing=s)` (`mobject/text/text_mobject.py` of Manim CE 0.20.1): Pango sets line k at
# `START_Y + k * (font_size + font_size * s) / 4.8`, the font at `font_size / 4.8` points (96 dpi), so its
# baselines are (1 + s) · 0.75 em apart; `-1`, the default, is s = 0.3 (`DEFAULT_LINE_SPACING_SCALE`), 0.975 em.
# The typesetter takes no other spacing, and sets a text's lines near that default, not at it: Typst's paragraph
# leading of 0.3 em (`rust/palladion_typeset/src/math.rs`, `page_setup`) runs from one line's baseline to the
# next line's cap height, so the baselines are 0.3 em plus the face's cap height apart: about 0.983 em in the
# bundled regular face (cap height 683/1000) and 0.986 em in the bold (686/1000).
_MANIM_DEFAULT_LINE_SPACING = 0.3


def _refuse_line_spacing(text: str, line_spacing) -> None:
    """`line_spacing` other than Manim's default, on a text of more than one line, is refused by
    name: the typesetter sets lines near the default gap only. On one line it moves nothing,
    whatever it is, a value that varies included."""
    if "\n" not in text:
        return
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject.values import fold, is_expr

    lines = text.count("\n") + 1
    s = fold(line_spacing)  # a constant expression is the number it is
    file, line = call_site()
    if is_expr(s):
        raise DiagnosticError(
            "MANIM_FORM_UNSUPPORTED",
            f"Text(..., line_spacing=<an expression: {s._shown()}>) of a text of {lines} lines: a spacing that varies "
            "would move its lines at each frame, and the typesetter sets a text's lines once, near Manim's default "
            "gap, line_spacing 0.3, and at no other. Write the text without `line_spacing`, which sets its lines "
            "about that default gap apart", file, line)
    if s in (-1, _MANIM_DEFAULT_LINE_SPACING):
        return
    s = float(s)
    raise DiagnosticError(
        "MANIM_FORM_UNSUPPORTED",
        f"Text(..., line_spacing={line_spacing!r}) of a text of {lines} lines: Manim sets its lines "
        f"(1 + line_spacing) x 0.75 em apart, baseline to baseline ({(1 + s) * 0.75:.4g} em here), and the typesetter "
        "sets a text's lines only near Manim's default gap, line_spacing 0.3 (0.975 em in Manim; about 0.98 em "
        "here). Write the text without `line_spacing`, which sets its lines about that default gap apart", file, line)

def _where(site) -> str:
    return f"{site[0]}:{site[1]}"


class Text(GlyphTypeset):
    _KIND = "text"
    _GLYPH = TextGlyph
    _NOUN = "text"
    _A_NOUN = "a text"
    _KEEP_ALL = ("and a text draws all of its letters or none (C3 AD9): to hide one, set_opacity(0) on it; to leave it "
                 "out of what a later animation acts on, use a VGroup of the letters wanted")

    def __init__(self, text: str, *, font_size: float = 48, color=WHITE, font: str = "", weight=NORMAL,
                 slant=NORMAL, line_spacing: float = -1, key: str | None = None):
        _refuse_line_spacing(text, line_spacing)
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
        self._self_ref = Ref(self)

    # -- the lazy base's seams (`palladion.glyphs.typeset`) ------------------------------------
    def _typeset_source(self) -> str:
        return self.text

    def _has_source_glyphs(self) -> bool:
        return not self.text.isspace() and bool(self.text)

    # -- a wrapped text (the module docstring) ----------------------------------------------
    def _letter_read(self) -> None:
        """A letter's geometry is read: refused if a layout width reaches the text now,
        else the first such read's line is kept for the hand-over and the compile."""
        from palladion.layout.reach import width_reaches

        site = call_site()
        texts = self._read_for()
        for text in texts:
            giver = width_reaches(text)
            if giver is not None:
                of = "" if text is self else " (a copy of it is read)"
                raise ValueError(f"{_where(site)}: a letter of {text._typeset_label()} is read here{of}, and "
                                 f"{giver} reaches the text, so the build sets it on lines of that width, where its "
                                 f"letters are not where Python's single line has them: {_REMEDY}")
        for text in texts:
            text.__dict__.setdefault("_letter_read_at", site)

    def _read_for(self) -> list:
        """The texts a read of its letters reads for: itself, and, for the copy made inside
        a copy of one of its letters or a selection of them (the copy a brace measures),
        the text that letter is of, transitively."""
        out, t = [self], self
        while (t := t.__dict__.get("_reach_source", Ref())()) is not None and all(t is not o for o in out):
            out.append(t)
        return out

    def _copied(self) -> None:
        """A copy starts with no read of its own. Only a copy made inside a copy of a
        letter or a selection of this text is linked to it, weakly, and reads for it: it
        is the copy a measurement takes of the original's letter. A copy of the whole text
        (`t.copy()`, `deepcopy`, a group copy holding the text) has no link; such a copy
        copies the text first, so every letter and selection it holds has run its copy
        hook by now, where in a copy of a letter that letter's hook has not run yet."""
        super()._copied()
        source = self.__dict__.get("_self_ref", Ref())()
        members = [*(self.__dict__.get("_glyphs") or ()), *([c] if (c := self.__dict__.get("_chars")) is not None else [])]
        if source is not None and any(not copy_ran(m) for m in members):
            self.__dict__["_reach_source"] = Ref(source)
        else:
            self.__dict__.pop("_reach_source", None)
        self.__dict__.pop("_letter_read_at", None)
        self._self_ref = Ref(self)

    def __setstate__(self, state) -> None:
        """Read back from a pickle: its own text, linked to none (a pickle drops a `Ref`)."""
        super().__setstate__(state)
        self._self_ref = Ref(self)

    def _refuse_reached(self, giver: str, when: str) -> None:
        site = self.__dict__.get("_letter_read_at")
        if site is not None:
            raise ValueError(f"{self._typeset_label()}: a letter of it was read at {_where(site)}, and {giver} "
                             f"reaches the text {when}, so the build sets it on lines of that width, where its "
                             f"letters are not where Python's single line had them: {_REMEDY}")

    def _hand_over(self) -> None:
        super()._hand_over()
        from palladion.layout.reach import width_reaches

        giver = width_reaches(self)
        if giver is not None:
            self._refuse_reached(giver, "by the hand-over")

    def _width_reached(self, giver: str) -> None:
        """Called by the layout stage's record of a pose declared at the compile
        (`palladion.layout.reach.record_pose`) when that pose lets a width reach the text."""
        self._refuse_reached(giver, "in a pose declared at the compile")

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
