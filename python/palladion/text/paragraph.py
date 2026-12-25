"""`Paragraph`: lines of text, each an object of its own (C3; Manim's `Paragraph`)."""

from __future__ import annotations

from bisect import bisect_right
from functools import partial

from palladion.glyphs.parts import GlyphSelection
from palladion.mobject.collection import VGroup

from .ranges import Bytes
from .text import Text


class Line(GlyphSelection):
    """A line of a paragraph: its letters. `text` is what it says."""

    def __init__(self, paragraph: Paragraph, number: int, a: int, b: int):
        self.text = paragraph.text[a:b]
        super().__init__(paragraph, partial(_line_items, number), what=f"line {number} {self.text!r}")

    def select(self, words: str, occurrence: int | None = None) -> GlyphSelection:
        """The letters of `words` in this line, as `Text.select` has them in a text."""
        eq = self._equation
        a, b = eq._lines_at[next(i for i, p in enumerate(eq._parts) if p is self)]
        return eq._selected(words, occurrence, a, b, f"line {self.text!r} of {eq._typeset_label()}")


class Paragraph(Text):
    """Lines of text, one above the other.

        words = P.Paragraph("Ask what a number means", "before you ask", "whether it is large", alignment="center")
        words[1].set_color(P.YELLOW)                  # the second line
        scene.play(P.LaggedStart(*(P.FadeIn(line) for line in words), lag_ratio=.4))

    Each string is a line, or more where it holds line ends; `words[1]` is a line, an empty one too, and
    `words[1][0]` its first letter. `alignment` is "left", "center" or "right"; the rest is as in `P.Text`, of
    which this is one: it breaks into an area's width, takes `t2c`, and `select("a number")` finds words in it."""

    _TYPE_NAME = "Paragraph"
    _PARTS = True

    def __init__(self, *text: str, line_spacing: float = -1, alignment: str | None = None, **kwargs):
        if len(text) == 1 and isinstance(text[0], (list, tuple)):
            raise TypeError("Paragraph takes its lines one by one: P.Paragraph(*lines)")
        if wrong := [t for t in text if not isinstance(t, str)]:
            raise TypeError(f"a line of a Paragraph is a string, not {wrong[0]!r}")
        if "align" in kwargs:
            if alignment is not None:
                raise TypeError("Paragraph: alignment= and align= are the same: give one")
            alignment = kwargs.pop("align")
        self.alignment = alignment
        super().__init__("\n".join(text), line_spacing=line_spacing, align=alignment, **kwargs)

    def _own_parts(self) -> list:
        self._lines_at, at = [], 0
        for line in self.text.split("\n"):
            self._lines_at.append((at, at + len(line)))
            at += len(line) + 1
        return [Line(self, i, a, b) for i, (a, b) in enumerate(self._lines_at)]

    def _assign_parts(self, structure) -> list[list[int]]:
        """Each line's items: those of its characters. A line under words of two is the first's."""
        src = Bytes(self.node.source)
        starts = [src.starts[a] for a, _ in self._lines_at]
        out = [[] for _ in self._parts]
        for i, it in enumerate(structure.items):
            out[0 if it.source is None else bisect_right(starts, it.source[0]) - 1].append(i)
        return out

    @property
    def chars(self) -> VGroup:
        """Its lines, as a group (Manim's)."""
        return VGroup(*self._parts)

    @property
    def lines(self) -> list:
        """Manim's: its lines, and how each stands to the others."""
        return [list(self._parts), [self.alignment] * len(self._parts)]


def _line_items(number: int, paragraph) -> list[int]:
    return paragraph._parts[number].__dict__["_part_items"]
