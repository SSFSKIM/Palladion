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
when a pose declared there gives the width. Declaring the letters is not refused: the
hand-over writes such a text on the lines the build gives it (`palladion.layout.lettered`),
so its letters are written, morphed and animated where those lines put them.

**Its face.** `font` names a linked family ("Noto Serif", "Noto Sans", "Noto Sans Mono",
"Palladion Text"; "serif", "sans-serif" and "monospace" mean the first three, and another
name is refused at its line with the list of those there are); left empty,
the text takes the current theme's `font` when it is built (`palladion.theme.default`),
Noto Serif unless a project set another: the face Manim's own default resolves to where
the owner's videos were rendered. The family is written into the node, so a text's face
is part of its value. `MathTex` is not set in it: its text keeps the LaTeX face.

Differences from Manim 0.20.1, named. The count at a ligature follows the face, as it
does in Manim (`Text("office")` is 4 members in Noto Serif and in Palladion Text, whose
"ffi" is one glyph; measured in both; a face without that ligature gives 5). Manim's
`text` attribute drops spaces and line breaks after construction; here it is the string
given.
"""

from __future__ import annotations

import warnings

import numpy as np

from palladion.core import Text as CoreText
from palladion.core import TextStyle
from palladion.expr import call_site
from palladion.glyphs.parts import GlyphSelection, Ref, TypesetGlyph, copy_ran
from palladion.glyphs.typeset import GlyphTypeset
from palladion.mobject.frame import frame_of
from palladion.mobject.handle import settling
from palladion.mobject.style import apply_style
from palladion.theme.colors import WHITE
from palladion.theme.default import current_theme
from palladion.theme.text import ITALIC, ITALICS, NORMAL, OBLIQUE, SLANTS, WEIGHTS, drawn_weight, family_of, weights_of

EM_PER_FONT_SIZE = 1 / 72
# Manim's default `line_spacing`, which the typesetting library sets lines at, and the size Manim counts it
# in, `font_size / 4.8` points where an em is `font_size / 3.6` (`MANIM_LINE_GAP`, text.rs).
_LINE_SPACING, _SIZE_PER_EM = .3, 3.6 / 4.8
_STYLE = frozenset(("fill_color", "fill_opacity", "stroke_color", "stroke_width", "stroke_opacity"))


class FontWeightWarning(UserWarning):
    """A text asks for a weight or a slant its face does not have, and is drawn in the nearest one."""


def text_style(font_size: float, font: str = "", weight: str = NORMAL, slant: str = NORMAL) -> TextStyle:
    """The face a text is set in, from what its author gives; no `font` is the theme's."""
    if weight not in WEIGHTS:
        raise ValueError(f"weight is one of {', '.join(WEIGHTS)}, not {weight!r}")
    if slant not in SLANTS:
        raise ValueError(f"slant is one of {', '.join(SLANTS)}, not {slant!r}")
    if not font_size > 0:
        raise ValueError("font_size must be greater than 0")
    if not isinstance(font, str):
        raise TypeError(f"font is a family's name, not {font!r}")
    family = font or current_theme().font
    if (drawn := drawn_weight(family, weight)) != weight:
        warnings.warn_explicit(FontWeightWarning(
            f"{weight} is drawn as {drawn}: {family} is there in {' and '.join(weights_of(family))} only"),
            FontWeightWarning, *call_site())
    if slant != NORMAL and family_of(family) not in ITALICS:
        warnings.warn_explicit(FontWeightWarning(f"{slant} is drawn upright: {family} has no italic"), FontWeightWarning, *call_site())
    # the typesetting library takes weights up to 900
    return TextStyle(font_family=family, font_size=font_size * EM_PER_FONT_SIZE, weight=min(WEIGHTS[weight], 900),
                     italic=slant in (ITALIC, OBLIQUE))


class TextGlyph(TypesetGlyph):
    """One letter of a text (a shaped glyph: a ligature is one), as a node (AD9)."""

    def _point_groups(self, anchors: bool) -> list:
        """A read of the letter's geometry: refused where a layout width reaches its text
        (`Text._letter_read`)."""
        self._equation._letter_read()
        return super()._point_groups(anchors)


_REMEDY = ("remove or change what gives the width (named above), or read the letter of a text no layout width "
           "reaches")

def _where(site) -> str:
    return f"{site[0]}:{site[1]}"


# Arguments of Manim's `Text` that this one does not take, and what to write instead.
_PART = "the part after the text is made: `text = Text(...)`, then `text.chars[i:j].{}`, i and j counting letters without spaces"
_MANIM_ARGUMENTS = {
    "gradient": "`Text(...).set_color_by_gradient(a, b)`",
    "t2g": _PART.format("set_color_by_gradient(a, b)"), "text2gradient": _PART.format("set_color_by_gradient(a, b)"),
    "t2c": _PART.format("set_color(...)"), "text2color": _PART.format("set_color(...)"),
}


class Text(GlyphTypeset):
    """Words in one face, one colour and as many lines as they have line ends.

        P.Text("Twelve days\\nin the ice", weight=P.BOLD, line_spacing=.6)

    `line_spacing` is Manim's: how much further than the type's size the next line stands, of that
    size; .3 where it is left out. For reveals, glyph_trim_mode measures progress by curve count
    ("proportion") or distance along each letter ("arc_length")."""

    _KIND = "text"
    _GLYPH = TextGlyph
    _NOUN = "text"
    _A_NOUN = "a text"
    _KEEP_ALL = ("and a text draws all of its letters or none (C3 AD9): to hide one, set_opacity(0) on it; to leave it "
                 "out of what a later animation acts on, use a VGroup of the letters wanted")

    def __init__(self, text: str, *, font_size: float = 48, color=WHITE, font: str = "", weight=NORMAL,
                 slant=NORMAL, line_spacing: float = -1, z_index: float = 0, key: str | None = None,
                 glyph_trim_mode: str = "proportion", shadow=None, glow=None, blend: str = "normal", **manim):
        style = {name: manim.pop(name) for name in _STYLE & manim.keys()}
        for name in manim:  # Manim's other arguments: refused, by the form here where there is one
            form = f": write {_MANIM_ARGUMENTS[name]}" if name in _MANIM_ARGUMENTS else ""
            raise TypeError(f"Text takes no {name}={form}")
        if not isinstance(line_spacing, (int, float)) or line_spacing != -1 and not line_spacing > -1:
            raise ValueError("line_spacing is how much further than the type's size the next line stands, of that size: "
                             f".3 is as Manim sets it, 1 two sizes from line to line, not {line_spacing!r}")
        node = CoreText(text, style=text_style(font_size, font, weight, slant), key=key, type_name="Text")
        self._init_glyph_typeset(apply_style(node, color=color, fill_opacity=1.0, stroke_width=0.0),
                                 glyph_trim_mode=glyph_trim_mode)
        self.text, self._font_size = text, font_size
        self._parts = []
        self._selections_hear = True
        self._self_ref = Ref(self)
        if style:
            self.set_style(**style)
        if z_index:
            self.z_index = z_index
        self.line_spacing = line_spacing
        self._space_lines()
        if "\n" in text and self._further():
            with settling():
                self.center()
        self._first_effects(shadow, glow, blend)

    # -- the distance between lines ---------------------------------------------------------
    # The build sets every text's lines at Manim's default distance. Where the author gives another, the
    # letters of each line stand lower or higher by what it is more, `_dropped` on each letter.
    def _further(self) -> float:
        """How much further each line stands from the one before than the build sets it, in its own units."""
        return 0.0 if self.line_spacing == -1 else \
            (self.line_spacing - _LINE_SPACING) * _SIZE_PER_EM * self.node.style.font_size

    def _taller(self, source: str) -> float:
        """How much taller that makes it on the lines of `source`."""
        return self._further() * source.strip().count("\n")

    def _space_lines(self) -> None:
        """Puts each letter where its line stands."""
        further = self._further()
        if not further or "\n" not in self.text and self._glyphs is None:
            return
        source = self.text.encode()
        glyphs = self.declare_glyphs()
        with settling():  # its construction, as the centring is
            for g in glyphs:
                drop = -further * source[:g.item.source[0]].count(b"\n")
                if by := drop - g.__dict__.get("_dropped", 0.0):
                    frame_of(g).edit(np.identity(3), None, (0.0, by, 0.0))
                    g._dropped = drop

    def _refuse_spaced(self, giver: str) -> None:
        """Its lines are set `line_spacing` apart here, and in a container that gives it a width by the build."""
        from palladion.layout.lettered import wrapped

        if self._further() and "\n" in (wrapped(self) or "\n"):
            raise ValueError(f"{self._typeset_label()}: {giver} sets the lines of this text, which the build puts at "
                             f"Manim's default distance, so line_spacing={self.line_spacing} is not kept there: place "
                             "it in an area (`page.area(\"text\").place(text)`), which breaks it into lines too, or in "
                             "a container with no width, its line ends written (\\n)")

    # -- the lazy base's seams (`palladion.glyphs.typeset`) ------------------------------------
    def _typeset_source(self) -> str:
        return self.text

    def _has_source_glyphs(self) -> bool:
        return not self.text.isspace() and bool(self.text)

    # -- a wrapped text (the module docstring) ----------------------------------------------
    def _placement_ink(self):
        if self._in_container():
            from palladion.layout.measure import placed_ink
            ink = placed_ink(self)
            if ink is not None:
                return ink
        return super()._placement_ink()

    def _leave_container(self, item) -> None:
        """A copy of a wrapped item keeps the lines the item is drawn on."""
        from palladion.layout.lettered import wrapped

        source = wrapped(item)
        if source is not None and source != self.text:
            self._item_text = self.text
            self._set_lines(source)
        super()._leave_container(item)

    def _join_container(self):
        text, now = self.__dict__.pop("_item_text", None), self.text
        if text is None:
            return None
        self._set_lines(text)

        def undo() -> None:
            self._set_lines(now)
            self._item_text = text

        return undo

    def _set_lines(self, source: str) -> None:
        from palladion.layout.fitting import _set_source

        _set_source(self, source)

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
            self._refuse_spaced(giver)
            self._refuse_reached(giver, "by the hand-over")

    def _width_reached(self, giver: str) -> None:
        """Called by the layout stage's record of a pose declared at the compile
        (`palladion.layout.reach.record_pose`) when that pose lets a width reach the text."""
        self._refuse_spaced(giver)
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
