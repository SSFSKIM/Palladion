"""An equation's source: its parts, the string the build typesets, and the map between them (C3 AD10; V6; K3 2b).

`MathTex` typesets the author's strings joined by `arg_separator` (AD12), with one
exception: where a part with its separator appended ends in a control word and the
next part begins with a letter (`MathTex(r"\\pi", "x", arg_separator="")`,
`MathTex("a", "b", arg_separator=r"\\quad")`), a space no author byte maps to goes
between the separator and the next part. Manim appends the separator inside the
preceding part and then its group marker, so a control word never runs into the next
part, while the separator itself joins the part as written: measured on the pinned
release, both cases above compile to two parts, `r"\\sin"`, `"x"` with separator
`"h "` typesets `\\sinh x`, and `MathTex(r"\\sq", "rt{x}", arg_separator="")` fails as
`\\sq` undefined (here `\\sq rt{x}` reaches the typesetter, which fails alike).

A `Tex` is a paragraph (`paragraph=True`): its source is the author's string exactly as
Manim compiles it, the parts joined by the separator and nothing rewritten, and the
typesetting library sets it as LaTeX's paragraph, with Manim's group markers sent beside
it (`palladion.tex.resolution`). Its map is the identity.

`prepare_tex_strings` and `split_double_braces` are ported from `MathTex` of
`manim/mobject/text/tex_mobject.py` in Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file): numbers become strings, `{{ ... }}` splits a
string into parts, and empty strings are dropped.
"""

from __future__ import annotations

import re
from dataclasses import dataclass


def split_double_braces(tex_string: str) -> list[str]:
    """Manim's split on `{{ ... }}`: `{{` opens a group only at the start or after
    whitespace; inside it real braces nest; `\\\\`, `\\{` and `\\}` are atomic."""
    segments: list[str] = []
    current = ""
    i = 0
    inside = False
    depth = 0
    while i < len(tex_string):
        if tex_string[i] == "\\" and i + 1 < len(tex_string) and tex_string[i + 1] in "\\{}":
            current += tex_string[i:i + 2]
            i += 2
            continue
        if not inside:
            if tex_string[i:i + 2] == "{{" and (i == 0 or tex_string[i - 1].isspace()):
                segments.append(current)
                current, inside, depth = "", True, 0
                i += 2
            else:
                current += tex_string[i]
                i += 1
        elif tex_string[i] == "{":
            depth += 1
            current += "{"
            i += 1
        elif tex_string[i] == "}" and depth == 0 and tex_string[i:i + 2] == "}}":
            segments.append(current)
            current, inside = "", False
            i += 2
        elif tex_string[i] == "}":
            depth -= 1
            current += "}"
            i += 1
        else:
            current += tex_string[i]
            i += 1
    segments.append(current)
    return segments


def prepare_tex_strings(tex_strings) -> list[str]:
    out: list[str] = []
    for s in tex_strings:
        out.extend(split_double_braces(s if isinstance(s, str) else str(s)))
    return [s for s in out if len(s) > 0]


# LaTeX's own commands for its name and TeX's, in what the typesetting library sets (latex.ltx: the A is
# script size with its top at the T's, the E half an ex low). \raisebox counts in ems of what it raises.
_TEX = r"\mathrm{T}\kern-.1667em\raisebox{-.2155em}{$\mathrm{E}$}\kern-.125em\mathrm{X}"
_LOGOS = {"TeX": "{" + _TEX + "}",
          "LaTeX": r"{\mathrm{L}\kern-.36em\raisebox{.26em}{$\scriptstyle\mathrm{A}$}\kern-.15em" + _TEX + "}"}
_LOGO = re.compile(r"(\\[^A-Za-z])|(\$)|\\(LaTeX|TeX)(?![A-Za-z])\s*")


def spell_logos(tex: str, paragraph: bool = False) -> str:
    """`tex` with `\\TeX` and `\\LaTeX` spelled out, in mathematics or in a paragraph's words."""
    words = paragraph

    def spelled(m) -> str:
        nonlocal words
        if m[3]:
            return f"${_LOGOS[m[3]]}$" if words else _LOGOS[m[3]]
        if paragraph and (m[2] or m[0] in (r"\(", r"\)", r"\[", r"\]")):
            words = not words
        return m[0]

    return _LOGO.sub(spelled, tex) if "TeX" in tex else tex


@dataclass(frozen=True)
class Span:
    start: int
    end: int

    def holds(self, r: tuple[int, int]) -> bool:
        return self.start <= r[0] and r[1] <= self.end and r[0] < r[1]


_CONTROL_WORD = re.compile(rb"\\[A-Za-z]+$")


class _Writer:
    """Builds a math source from author bytes, recording where each author byte went: the
    bytes as written, and at a part seam a space no author byte maps to where a trailing
    control word would otherwise take the next part's letters."""

    def __init__(self):
        self.out = bytearray()
        self.pos: list[int] = []  # author byte -> source byte
        self.seam = False  # a part ended just before the next byte

    def feed(self, a: bytes) -> None:
        if a and self.seam and a[:1].isalpha() and _CONTROL_WORD.search(self.out):
            self.out += b" "
        if a:
            self.seam = False
        for b in a:
            self.pos.append(len(self.out))
            self.out.append(b)


class Source:
    """The author's parts joined by `separator` (Manim's `tex_string`), the source the
    build typesets, and each part's span there (`part_spans`, the separator after it
    included, as Manim's group holds it) and in the author's bytes (`author_spans`). A
    paragraph's source is the author's string (`paragraph=True`)."""

    def __init__(self, parts: list[str], separator: str, *, paragraph: bool = False, external: bool = False):
        self.parts = list(parts)
        self.separator = separator
        self.author = separator.join(self.parts)
        self.paragraph = paragraph
        w = _Writer()
        self.author_spans: list[tuple[int, int]] = []
        sep = separator.encode()
        for i, p in enumerate(self.parts):
            start = len(w.pos)
            w.feed(p.encode())
            self.author_spans.append((start, len(w.pos)))
            if i < len(self.parts) - 1:
                w.feed(sep)  # Manim appends the separator inside the part, before its group marker
                w.seam = not paragraph  # in a paragraph the marker itself ends a control word
        self.source = w.out.decode()
        assert not paragraph or self.source == self.author
        self._pos = w.pos
        starts = [a for a, _ in self.author_spans]
        ends = starts[1:] + [len(self._pos)] if starts else []
        self.part_spans = [self.to_source(s, e) if e > s else Span(self._at(s), self._at(s))
                           for s, e in zip(starts, ends, strict=True)]

        # Real TeX receives specials around parts and selections. A marker
        # ends a control word even with no separator. Within each part,
        # don't split a command (e.g. the a in \frac is not an atom).
        self._author_bytes = self.author.encode()
        self._interior = set()
        if external:
            control = re.compile(rb"\\(?:[a-zA-Z]+|.)")
            for part in self.part_spans:
                for token in control.finditer(w.out, part.start, part.end):
                    self._interior.update(range(token.start() + 1, token.end()))

    def _at(self, a: int) -> int:
        return self._pos[a] if a < len(self._pos) else len(self.source.encode())

    def to_source(self, a0: int, a1: int) -> Span:
        """The source span of author bytes [a0, a1): from the first byte's place to just
        past the last's."""
        if a1 <= a0:
            return Span(0, 0)
        return Span(self._pos[a0], self._pos[a1 - 1] + 1)

    def find(self, needle: bytes, start: int, end: int) -> int:
        """Next whole match in author bytes; external markers must fall between tokens."""
        while needle and (at := self._author_bytes.find(needle, start, end)) >= 0:
            if not self._interior or (self._at(at) not in self._interior and
                                      self._at(at + len(needle) - 1) + 1 not in self._interior):
                return at
            start = at + 1
        return -1

    def occurrences(self, tex: str) -> list[Span]:
        """Where `tex` occurs in the author's string, left to right and not overlapping, as
        source spans."""
        needle = spell_logos(tex).encode()
        out, i = [], 0
        if not needle:
            return out
        while (k := self.find(needle, i, len(self._author_bytes))) >= 0:
            out.append(self.to_source(k, k + len(needle)))
            i = k + len(needle)
        return out

    def part_of(self, start: int) -> int:
        """The part a source byte belongs to: the last part starting at or before it (a
        separator goes with the part before it, as Manim's group holds it)."""
        best = 0
        for i, sp in enumerate(self.part_spans):
            if sp.end > sp.start and sp.start <= start:
                best = i
        return best


__all__ = ["Source", "Span", "prepare_tex_strings", "spell_logos", "split_double_braces"]
