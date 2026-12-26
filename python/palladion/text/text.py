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
`chars` is a group of its submobjects. A text has no syntax tree: no selection by term.
`t.select("words")` is the letters of those words.

**Parts of it** in a weight, slant, face or colour of their own (`t2w`, `t2s`, `t2f`, `t2c`, `t2g`), and how its
lines stand to one another (`align`), are `palladion.text.ranges`: one node with one font string, so a text with a
bold word breaks into lines as any text does. A part is characters of the string.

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

**Its face.** `font` is a linked family's name, a font file or a folder of them beside the
script, or `P.Font(...)` (`palladion.theme.fonts`); left empty, the text takes the current
theme's `font` when it is built (`palladion.theme.default`), Noto Serif unless a project set
another: the face Manim's own default resolves to where the owner's videos were rendered.
The face, by the file's digest, its features and the distance of its lines are written into
the node, so they are part of its value, and the build sets a text's lines as they are
measured here. `MathTex` is not set in it: its text keeps the LaTeX face.

Differences from Manim 0.20.1, named. The count at a ligature follows the face, as it
does in Manim (`Text("office")` is 4 members in Noto Serif and in Palladion Text, whose
"ffi" is one glyph; measured in both; a face without that ligature gives 5). Manim's
`text` attribute drops spaces and line breaks after construction; here it is the string
given.
"""

from __future__ import annotations

import math
import warnings
from dataclasses import replace
from functools import partial
from numbers import Real

from palladion.core import Text as CoreText
from palladion.core import TextStyle
from palladion.expr import call_site
from palladion.glyphs.parts import GlyphSelection, Ref, TypesetGlyph, copy_ran
from palladion.glyphs.typeset import GlyphTypeset
from palladion.mobject.style import apply_style
from palladion.mobject.values import is_expr
from palladion.theme.colors import Color
from palladion.theme.default import current_theme
from palladion.theme.fonts import Font, font_of, weight_number
from palladion.theme.text import NORMAL, SLANTS
from palladion.theme.tokens import has, named, number_now

from .ranges import ALIGNMENTS, Bytes, Cut, Paint, Parts, Style, declarations, spans

EM_PER_FONT_SIZE = 1 / 72
# Manim counts `line_spacing` in a size of `font_size / 4.8` points where an em is `font_size / 3.6`
# (`MANIM_LINE_GAP`, rust/palladion_typeset/src/text.rs, is its .3).
_SIZE_PER_EM = 3.6 / 4.8
_STYLE = frozenset(("fill_color", "fill_opacity", "stroke_color", "stroke_width", "stroke_opacity"))


class FontWeightWarning(UserWarning):
    """A text asks for a weight or a slant its face does not have, and is drawn in the nearest one."""


def text_style(font_size: float, font="", weight=NORMAL, slant: str = NORMAL, line_spacing: float = -1, *,
               letter_spacing: float = 0, features: dict[str, int] | None = None) -> TextStyle:
    """The face a text is set in, from what its author gives; no `font` is the theme's. An author's own font
    takes those of `features` that it has and says nothing of."""
    weight = weight_number(weight)
    if slant not in SLANTS:
        raise ValueError(f"slant is one of {', '.join(SLANTS)}, not {slant!r}")
    if not font_size > 0:
        raise ValueError("font_size must be greater than 0")
    face = _typeface(font)
    if features and not face.is_linked:
        face = face.with_features(features)
    family, weight, italic, lacks = face.setting(
        weight, slant, font_size, None if line_spacing in (-1, .3) else (1 + line_spacing) * _SIZE_PER_EM,
        spacing_of(letter_spacing))
    if lacks:
        warnings.warn_explicit(FontWeightWarning(lacks), FontWeightWarning, *call_site())
    return TextStyle(font_family=family, font_size=font_size * EM_PER_FONT_SIZE, weight=weight, italic=italic)


_RESPACED = ": the letters of a text are set once: P.Transform(text, P.Text(words, letter_spacing=.2)) moves them apart on screen"


def spacing_of(value) -> float:
    """`letter_spacing` as an author gives it."""
    if isinstance(value, bool) or not isinstance(value, Real) or not (value > -1 and math.isfinite(value)):
        raise ValueError("letter_spacing is what is added between two letters, in em of its size: .05 sets them a little further "
                         f"apart, -.02 nearer, and 0 is as the face has them, not {value!r}" + (_RESPACED if is_expr(value) else ""))
    return float(value)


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
_MANIM_ARGUMENTS = {
    "alignment": 'align="center" (left, center or right: how the lines stand to one another)',
    "justify": 'align="left"; no text is stretched to fill its lines here',
    "height": "`Text(...).set(height=...)`, or font_size=", "width": "`Text(...).set(width=...)`, or font_size=",
    "should_center": "`Text(...).move_to(point)`; a text is made centred",
    "opacity": "fill_opacity=",
}
_LONG = {"text2color": "t2c", "text2font": "t2f", "text2gradient": "t2g", "text2slant": "t2s", "text2weight": "t2w"}
_NO_LIGATURES = dict.fromkeys(("liga", "clig", "calt", "dlig"), 0)


class Text(GlyphTypeset):
    """Words, on as many lines as they have line ends.

        P.Text("Twelve days\\nin the ice", weight=P.BOLD, line_spacing=.6, align="center")
        P.Text("Twelve days", font="fonts/Recoleta.otf")   # a font file beside the script
        P.Text("a cold, cold night", t2w={"cold": P.BOLD}, t2c={"cold,": P.BLUE, "[-5:]": P.YELLOW})

    `font` is "serif", "sans-serif" or "monospace", a font file, a folder of one typeface's files, or
    `P.Font(...)`; `P.set_theme(font=...)` gives every text one. `weight` is a name or, of a variable font,
    any number: P.BOLD is 700. `line_spacing` is Manim's: how much further than the type's size the next line stands, of that
    size; .3 where it is left out. `letter_spacing` is what is added between letters, in em of the type's size: .05 for small or
    all-capital type, -.02 for large. Kerning stays; letters so set are not joined (an "ffi" is three).
    `align` says how the lines stand to one another: "left", "center" or "right".

    `t2c`, `t2w`, `t2s`, `t2f` and `t2g` give parts of the text a colour, a weight, a slant, a font or a gradient: by
    their words, wherever they stand in it, or by their characters, spaces counted, as a slice. `gradient=` runs over the whole text.
    `text.select("cold")` is those letters afterwards, to move, indicate or colour; `text[0]` is the first letter.
    `P.MarkupText` writes the same as tags, with sizes, underlines and scripts.

    For reveals, glyph_trim_mode measures progress by curve count
    ("proportion") or distance along each letter ("arc_length")."""

    _KIND = "text"
    _TYPE_NAME = "Text"
    _GLYPH = TextGlyph
    _NOUN = "text"
    _A_NOUN = "a text"
    _KEEP_ALL = ("and a text draws all of its letters or none (C3 AD9): to hide one, set_opacity(0) on it; to leave it "
                 "out of what a later animation acts on, use a VGroup of the letters wanted")

    def __init__(self, text: str, *, font_size: float = 48, color=None, font="", weight=NORMAL, slant=NORMAL,
                 line_spacing: float = -1, letter_spacing: float = 0, align: str | None = None, t2c=None, t2w=None, t2s=None,
                 t2f=None, t2g=None, gradient=None, disable_ligatures: bool = False, tab_width: int = 4, z_index: float = 0,
                 key: str | None = None, glyph_trim_mode: str = "proportion", shadow=None, glow=None, blend: str = "normal",
                 brightness=1, **manim):
        for name in _LONG.keys() & manim.keys():
            asked = {"t2c": t2c, "t2w": t2w, "t2s": t2s, "t2f": t2f, "t2g": t2g}[_LONG[name]]
            if asked is not None:
                raise TypeError(f"{type(self).__name__}: {name}= and {_LONG[name]}= are the same: give one")
        t2c, t2w, t2s = manim.pop("text2color", t2c), manim.pop("text2weight", t2w), manim.pop("text2slant", t2s)
        t2f, t2g = manim.pop("text2font", t2f), manim.pop("text2gradient", t2g)
        text = _expanded(text, tab_width)
        styles, paints = map(list, manim.pop("_said", ((), ())))  # a program's words (`palladion.listing`)
        if gradient is not None:
            paints.append(Paint(0, len(text), gradient=_gradient("gradient", gradient)))
        said = (
            ("t2f", t2f, lambda v: (lambda s, f=_face_of(v, disable_ligatures): s._replace(font=f))),
            ("t2w", t2w, lambda v: (lambda s, w=weight_number(v): s._replace(weight=w))),
            ("t2s", t2s, lambda v: (lambda s, k=_slant(v): s._replace(slant=k))))
        for name, given, change in said:
            for words, value in _pairs(name, given):
                do = change(value)
                styles += [(a, b, do) for a, b in spans(words, text)]
        for words, colors in _pairs("t2g", t2g):
            paints += [Paint(a, b, gradient=_gradient("t2g", colors)) for a, b in spans(words, text)]
        for words, one in _pairs("t2c", t2c):
            paints += [Paint(a, b, color=one) for a, b in spans(words, text)]
        self._make(text, styles, paints, font_size=font_size, color=color, font=font, weight=weight, slant=slant,
                   line_spacing=line_spacing, letter_spacing=letter_spacing, align=align,
                   disable_ligatures=disable_ligatures, z_index=z_index, key=key, glyph_trim_mode=glyph_trim_mode,
                   effects=(shadow, glow, blend, brightness), manim=manim)

    def _make(self, text: str, styles=(), paints=(), marks=(), *, font_size, color, font, weight, slant, line_spacing,
              letter_spacing, align, disable_ligatures, z_index, key, glyph_trim_mode, effects, manim) -> None:
        """Its node, and what its parts say (`palladion.text.ranges`)."""
        noun = type(self).__name__
        style = {name: manim.pop(name) for name in _STYLE & manim.keys()}
        for name in manim:  # Manim's other arguments: refused, by the form here where there is one
            form = f": write {_MANIM_ARGUMENTS[name]}" if name in _MANIM_ARGUMENTS else ""
            raise TypeError(f"{noun} takes no {name}={form}")
        if not isinstance(line_spacing, (int, float)) or line_spacing != -1 and not line_spacing > -1:
            raise ValueError("line_spacing is how much further than the type's size the next line stands, of that size: "
                             f".3 is as Manim sets it, 1 two sizes from line to line, not {line_spacing!r}")
        font_size = number_now(font_size, "a text's size")
        if align is not None and not (isinstance(align, str) and align in ALIGNMENTS):
            raise ValueError(f'{noun}(align={align!r}): how its lines stand to one another is "left", "center" or "right"'
                             + (": no line is stretched to fill its width" if isinstance(align, str) and align.startswith("just") else ""))
        if disable_ligatures:
            font = _face_of(font, True)
        spacing = spacing_of(letter_spacing)
        face = text_style(font_size, font, weight, slant, line_spacing, letter_spacing=spacing)
        own, said = face.font_family, None
        if styles or paints or marks or align is not None:
            said = Parts(text, Style(_face_of(font, False), weight_number(weight), slant, spacing=spacing), styles, paints, marks)
            runs, lacks = said.runs(font_size)
            for lack in lacks:
                warnings.warn_explicit(FontWeightWarning(lack), FontWeightWarning, *call_site())
            face = replace(face, font_family=declarations(own, align, runs, said.marks))
        node = CoreText(text, style=face, key=key, type_name=self._TYPE_NAME)
        self._init_glyph_typeset(apply_style(node, color=current_theme().color if color is None else color, fill_opacity=1.0, stroke_width=0.0),
                                 glyph_trim_mode=glyph_trim_mode)
        self.text, self._font_size = text, font_size
        self._face_given = dict(font=font, weight=weight, slant=slant)  # as given: a number beside it in a line has it too
        self._parts = self._own_parts()
        self._selections_hear = True
        self._self_ref = Ref(self)
        if style:
            self.set_style(**style)
        if z_index:
            self.z_index = z_index
        self.line_spacing, self._letter_spacing = line_spacing, spacing
        if said is not None and said.painted and self._has_source_glyphs():
            src, items = Bytes(text), self._ask_structure().items
            if apart := said.ligatures(items, src):  # a glyph over letters of two colours is set as two
                node.style = replace(face, font_family=declarations(own, align, said.runs(font_size, apart)[0], said.marks))
                items = self._ask_structure().items
            colors = said.colors(items, src)
            self._declare()
            for letter, (color, opacity) in zip(self._glyphs, colors, strict=True):
                if color is not None:
                    letter.set_color(color)
                if opacity is not None:
                    letter.set_opacity(opacity)
        self._first_effects(*effects)

    @property
    def letter_spacing(self) -> float:
        """What stands between its letters more than their face puts there, in em."""
        return self._letter_spacing

    @letter_spacing.setter
    def letter_spacing(self, value) -> None:
        raise AttributeError(f"{self._typeset_label()}.letter_spacing = {value!r}{_RESPACED}")

    def _own_parts(self) -> list:
        """Its members, where they are not its letters (`_PARTS`)."""
        return []

    def select(self, words: str, occurrence: int | None = None) -> GlyphSelection:
        """The letters of `words` wherever they stand in the text, or only at the `occurrence`-th place, from 1; or
        the characters a slice names, `"[4:9]"`, spaces counted. A line under them alone goes with them.

            text.select("cold").set_color(P.BLUE)
            scene.play(P.Indicate(text.select("night")))"""
        return self._selected(words, occurrence, 0, len(self.text), self._typeset_label())

    def _selected(self, words: str, occurrence, a: int, b: int, of: str) -> GlyphSelection:
        """`words` within its characters `a` to `b`, which a message calls `of`."""
        found = [(a + x, a + y) for x, y in spans(words, self.node.source[a:b])]
        if not found:
            raise ValueError(f"{words!r} is not in {of}")
        if occurrence is not None:
            if isinstance(occurrence, bool) or not isinstance(occurrence, int) or not 1 <= occurrence <= len(found):
                raise ValueError(f"{words!r} is in {of} {len(found)} time{'s' * (len(found) > 1)}, so there is no "
                                 f"occurrence={occurrence!r}")
            found = [found[occurrence - 1]]
        return GlyphSelection(self, partial(_letters_of, tuple(found)), what=repr(words))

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
    return [i for i, it in enumerate(text._structure.items) if not it.rule]  # a line along them is no letter


def _letters_of(found: tuple, text) -> list[int]:
    src, items = Bytes(text.node.source), text._structure.items
    try:
        return sorted({i for a, b in found for i in src.held(items, a, b)})
    except Cut as e:
        a, b = found[0]
        raise ValueError(f"{src.text[a:b]!r} is a part of one glyph of {text._typeset_label()}, {str(e)!r}, whose letters "
                         "are joined: make the text with disable_ligatures=True to have them apart") from None


# -- what an author gives ------------------------------------------------------------------------
def _expanded(text, tab_width: int) -> str:
    if not isinstance(text, str):
        raise TypeError(f"a text is made of a string, not {text!r}" + (
            ": P.Text(str(x)), or P.DecimalNumber(x) for a number that changes" if isinstance(text, (int, float)) else ""))
    if isinstance(tab_width, bool) or not isinstance(tab_width, int) or tab_width < 1:
        raise ValueError(f"tab_width is how many characters apart the tab stops are, not {tab_width!r}")
    return text.expandtabs(tab_width) if "\t" in text else text


def _pairs(name: str, given) -> list:
    if given is None:
        return []
    if not isinstance(given, dict):
        raise TypeError(f'{name}= names parts of the text and what each has, {name}={{"words": ...}}, not {given!r}')
    return list(given.items())


def _gradient(name: str, colors) -> tuple:
    if isinstance(colors, (str, Color)) or not isinstance(colors, (list, tuple)) or not colors:
        raise TypeError(f"{name}= takes the colours a gradient runs through, (P.BLUE, P.GREEN), not {colors!r}")
    return tuple(colors)


def _slant(slant):
    if slant not in SLANTS:
        raise ValueError(f"slant is one of {', '.join(SLANTS)}, not {slant!r}")
    return slant


def _face_of(font, apart: bool) -> Font:
    """The typeface `font` names, the theme's where it is "", with its ligatures or with none."""
    face = _typeface(font)
    return face.with_features(_NO_LIGATURES) if apart else face


def _typeface(font) -> Font:
    """That of a file, a family or a token of the theme, and the theme's own for ""."""
    if font == "":
        return font_of(current_theme().font)
    return font_of(named(font, "a text's font") if has(font) else font)
