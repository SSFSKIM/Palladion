"""An equation's source: its parts, the string the build typesets, and the map between them (C3 AD10; V6).

`MathTex` typesets the joined author string as written. `Tex` is text mode, which the
in-process engine sets as mathematics with each text run in `\\text{...}`: its typeset
source differs from the author's string, and `Source` maps the author's byte ranges
(a part's, a TeX substring's) to the typeset source's, which is where the structure's
ranges are.

`prepare_tex_strings` and `split_double_braces` are ported from `MathTex` of
`manim/mobject/text/tex_mobject.py` in Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file): numbers become strings, `{{ ... }}` splits a
string into parts, and empty strings are dropped.
"""

from __future__ import annotations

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


@dataclass(frozen=True)
class Span:
    start: int
    end: int

    def holds(self, r: tuple[int, int]) -> bool:
        return self.start <= r[0] and r[1] <= self.end and r[0] < r[1]


class _Writer:
    """Builds the typeset source from author bytes, recording where each copied author
    byte went. Text mode wraps each run of text in `\\text{...}`; `$`, `$$`, `\\(`, `\\)`,
    `\\[` and `\\]` switch to and from mathematics and are dropped; `\\\\` ends a run."""

    def __init__(self, text_mode: bool):
        self.text_mode = text_mode
        self.out = bytearray()
        self.pos: list[int] = []  # author byte -> source byte, or -1
        self.math = not text_mode
        self.run = False  # a \text{ run is open

    def _open(self) -> None:
        if self.text_mode and not self.math and not self.run:
            self.out += b"\\text{"
            self.run = True

    def _close(self) -> None:
        if self.run:
            self.out += b"}"
            self.run = False

    def raw(self, b: bytes) -> tuple[int, int]:
        """Inserts source bytes no author byte maps to; returns their span."""
        self._close()
        s = len(self.out)
        self.out += b
        return s, len(self.out)

    def feed(self, a: bytes) -> None:
        i = 0
        while i < len(a):
            if self.text_mode:
                two = a[i:i + 2]
                if two in (b"\\$", b"\\{", b"\\}", b"\\%", b"\\&", b"\\#", b"\\_") and not self.math:
                    self._open()
                    self._copy(a, i, 2)
                    i += 2
                    continue
                if two == b"\\\\" and not self.math:
                    self._close()
                    self._copy(a, i, 2)
                    i += 2
                    continue
                switch = 2 if two in (b"$$", b"\\(", b"\\)", b"\\[", b"\\]") else 1 if a[i:i + 1] == b"$" else 0
                if switch:
                    self._close()
                    self.math = not self.math
                    self.pos.extend([-1] * switch)
                    i += switch
                    continue
                self._open()
            self._copy(a, i, 1)
            i += 1

    def _copy(self, a: bytes, i: int, n: int) -> None:
        for k in range(n):
            self.pos.append(len(self.out))
            self.out.append(a[i + k])

    def finish(self) -> bytes:
        self._close()
        return bytes(self.out)


class Source:
    """The author's parts joined by `separator` (Manim's `tex_string`), the source the
    build typesets, each part's span there, and spans inserted before parts
    (`prefixes[i]`, source no author byte maps to: a bulleted list's dot)."""

    def __init__(self, parts: list[str], separator: str, *, text_mode: bool = False, prefixes=None):
        self.parts = list(parts)
        self.separator = separator
        self.author = separator.join(self.parts)
        w = _Writer(text_mode)
        self.inserted: list[Span | None] = []
        starts = []
        sep = separator.encode()
        for i, p in enumerate(self.parts):
            pre = prefixes[i] if prefixes else None
            self.inserted.append(Span(*w.raw(pre.encode())) if pre else None)
            starts.append(len(w.pos))
            w.feed(p.encode())
            w.raw(b"")  # a part's text is its own run, so its glyphs carry its range
            if i < len(self.parts) - 1:
                w.feed(sep)
        self.source = w.finish().decode()
        self._pos = w.pos
        ends = starts[1:] + [len(self._pos)]
        self.part_spans = [self.to_source(s, e) for s, e in zip(starts, ends, strict=True)]
        self.text_mode = text_mode

    def to_source(self, a0: int, a1: int) -> Span:
        """The source span of author bytes [a0, a1): from the first copied byte's place to
        just past the last's."""
        got = [self._pos[k] for k in range(a0, a1) if self._pos[k] >= 0]
        if not got:
            return Span(0, 0)
        return Span(min(got), max(got) + 1)

    def occurrences(self, tex: str) -> list[Span]:
        """Where `tex` occurs in the author's string, left to right and not overlapping, as
        source spans."""
        needle, hay = tex.encode(), self.author.encode()
        out, i = [], 0
        if not needle:
            return out
        while (k := hay.find(needle, i)) >= 0:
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


__all__ = ["Source", "Span", "prepare_tex_strings", "split_double_braces"]
