"""Parts of a text set, painted or underlined otherwise than the rest: what `P.Text`'s `t2w` and its kin say,
and what `P.MarkupText` reads from its tags.

A part is the characters of the string from the first to before the last, `(a, b)`: Unicode characters, spaces
and line ends among them. The typesetting library counts the same (`include/palladion_typeset.h`, Fonts), so a
part keeps its place whatever lines the text is set on and whatever its letters are drawn as.

A part's style, its line or how the lines stand to one another goes into the text's font string, by which Python
measures the text and the build sets it. Its colour is paint, on its letters."""

from __future__ import annotations

import re
from bisect import bisect_left, bisect_right
from itertools import accumulate
from typing import NamedTuple

from palladion.theme.colors import color_gradient
from palladion.theme.fonts import Font

ALIGNMENTS = ("left", "center", "right")
_SLICE = re.compile(r"\[(-?\d*):(-?\d*)\]")
_SPACE = re.compile(r"\s")


class Style(NamedTuple):
    """How letters are set: `size` in the text's own, `rise` over the line in the text's em, and `spacing` between two of
    them in their own."""

    font: Font
    weight: float
    slant: str
    size: float = 1.0
    rise: float = 0.0
    spacing: float = 0.0


class Mark(NamedTuple):
    """A line along characters: "underline", "overline" or "line-through", with " double" or " wavy" after it.
    `color` None: its letters'."""

    a: int
    b: int
    line: str
    color: object = None


class Paint(NamedTuple):
    a: int
    b: int
    color: object = None
    opacity: float | None = None
    gradient: tuple | None = None  # spread over its characters


def spans(words: str, text: str) -> list[tuple[int, int]]:
    """Where `words` stands in `text`, each time; or the characters `"[3:7]"` names, as Python slices. A space
    is found where the text is broken into lines."""
    if not isinstance(words, str) or not words:
        raise TypeError(f'a part of a text is named by its words, or by its characters as "[3:7]", not {words!r}')
    if (said := _SLICE.fullmatch(words)) is not None:
        a, b, _ = slice(*(int(v) if v else None for v in said.groups())).indices(len(text))
        return [(a, b)] if a < b else []
    pattern = re.compile(re.escape(_SPACE.sub(" ", words)))
    return [m.span() for m in pattern.finditer(_SPACE.sub(" ", text))]


class Cut(ValueError):
    """Characters that begin or end within one glyph: a ligature."""


class Bytes:
    """A text's characters and the bytes of its UTF-8, in which the typesetter gives a letter's source."""

    __slots__ = ("text", "starts")

    def __init__(self, text: str):
        self.text, self.starts = text, list(accumulate((len(c.encode()) for c in text), initial=0))

    def of(self, a: int, b: int) -> tuple[int, int]:
        return self.starts[a], self.starts[b]

    def char(self, byte: int) -> int:
        """The character that `byte` is in."""
        return bisect_right(self.starts, byte) - 1

    def held(self, items, a: int, b: int) -> list[int]:
        """The items within characters `a` to `b`, and the lines that run along nothing else."""
        first, last = self.of(a, b)
        out = []
        for i, it in enumerate(items):
            if it.source is None:
                continue
            x, y = it.source
            if first <= x and y <= last:
                out.append(i)
            elif x < last and first < y and not it.rule:
                raise Cut(self.text[self.char(x):self.char(y - 1) + 1])
        return out


# -- what the font string says -------------------------------------------------------------------
def _setting(s: Style, font_size: float) -> tuple[str, int, bool, str]:
    return s.font.setting(s.weight, s.slant, font_size * s.size)


def _declared(family: str) -> str:
    """A family's name as CSS says it; what holds a colon is so already."""
    return family if ":" in family else f'font-family: "{family}"'


def run_text(s: Style, base: Style, font_size: float) -> tuple[str, str]:
    """What the run string says of a part set in `s` in a text set in `base`; and what its face lacks."""
    own, weight, italic, _ = _setting(base, font_size)
    family, w, i, lacks = _setting(s, font_size)
    says = []
    if family != own:
        says.append(_declared(family).replace("'", "’").replace('"', "'"))
    if w != weight:
        says.append(f"font-weight: {w}")
    if i != italic:
        says.append(f"font-style: {'italic' if i else 'normal'}")
    if s.size != 1:
        says.append(f"font-size: {s.size:.6g}")
    if s.spacing != base.spacing:
        says.append(f"letter-spacing: {s.spacing:.6g}")
    if s.rise:
        says.append(f"baseline-shift: {s.rise:.6g}")
    return "; ".join(says), lacks


def declarations(family: str, align: str | None, runs, marks) -> str:
    """`family` (`TextStyle.font_family`) with how the lines stand to one another, `runs` of `(a, b, style)`
    and `marks`; `family` itself where there is none of them."""
    says = []
    if align is not None:
        says.append(f"text-align: {align}")
    if runs:
        says.append("text-runs: " + ", ".join(f'"{style}" {a} {b}' for a, b, style in runs))
    if marks:
        says.append("text-decoration: " + ", ".join(f'"{m.line}" {m.a} {m.b}' for m in marks))
    return "; ".join([_declared(family), *says]) if says else family


class Parts:
    """The parts of `text`: `styles`, of `(a, b, change)` where `change` takes the style that was there and gives
    another, and `paints`, each over what came before it."""

    def __init__(self, text: str, base: Style, styles=(), paints=(), marks=()):
        n = len(text)
        self.base, self.painted = base, bool(paints) or any(m.color is not None for m in marks)
        style = [base] * n
        for a, b, change in styles:
            for i in range(a, b):
                style[i] = change(style[i])
        self.style = style
        # Each character's colour, opacity, and the gradient they are of, whose letters no change of colour parts.
        paint = [(None, None, None)] * n
        for k, p in enumerate(paints):
            along = color_gradient(p.gradient, p.b - p.a) if p.gradient is not None else None
            for i in range(p.a, p.b):
                color, opacity, of = paint[i]
                if along is not None:
                    color, of = along[i - p.a], k
                elif p.color is not None:
                    color, of = p.color, None
                paint[i] = (color, opacity if p.opacity is None else p.opacity, of)
        self.paint = paint
        self.marks = [part for m in marks for part in self._in_its_colors(m, text)]

    def _in_its_colors(self, m: Mark, text: str) -> list[Mark]:
        """A line with no colour of its own, in a piece for each colour of the letters it runs along."""
        if m.color is not None:
            return [m]
        cuts = [i for i in range(m.a + 1, m.b) if self.paint[i][:2] != self.paint[i - 1][:2] and not text[i].isspace()]
        return [m._replace(a=a, b=b) for a, b in zip([m.a, *cuts], [*cuts, m.b], strict=True)]

    def _cuts(self) -> list[int]:
        """Where a letter of one paint stands beside one of another."""
        p = self.paint
        return [i for i in range(1, len(p)) if p[i] != p[i - 1] and (p[i][2] is None or p[i][2] != p[i - 1][2])]

    def runs(self, font_size: float, apart=()) -> tuple[list[tuple[int, int, str]], list[str]]:
        """`(a, b, style)` for each part not set as the text is, and what the faces lack. `apart`: characters
        no glyph may be shared across."""
        out, lacks, style, n, a = [], {}, self.style, len(self.style), 0
        said: dict[Style, str] = {self.base: ""}
        ends = set(apart)
        while a < n:
            b = a + 1
            while b < n and style[b] == style[a] and b not in ends:
                b += 1
            if style[a] not in said:
                said[style[a]], lack = run_text(style[a], self.base, font_size)
                if lack:
                    lacks[lack] = None
            if said[style[a]] or a in ends:
                out.append((a, b, said[style[a]]))
            a = b
        return out, list(lacks)

    def ligatures(self, items, src: Bytes) -> set[int]:
        """The changes of paint that fall within one glyph."""
        cuts = [src.starts[c] for c in self._cuts()]
        out = set()
        for it in items if cuts else ():
            if it.source is not None and not it.rule:
                out.update(cuts[bisect_right(cuts, it.source[0]):bisect_left(cuts, it.source[1])])
        return {src.char(c) for c in out}

    def colors(self, items, src: Bytes) -> list[tuple]:
        """The colour and opacity of each item, None where the text's own holds. A line along letters has the
        colour of its mark, or of the letter it begins under."""
        marks, out = iter(self.marks), []
        for it in items:
            color, opacity, _ = (None,) * 3 if it.source is None else self.paint[src.char(it.source[0])]
            if it.rule and it.source is not None:
                mark = next((m for m in marks if src.of(m.a, m.b) == it.source), None)
                if mark is not None and mark.color is not None:
                    color = mark.color
            out.append((color, opacity))
        return out
