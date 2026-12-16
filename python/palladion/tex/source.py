"""An equation's source: its parts, the string the build typesets, and the map between them (C3 AD10; V6).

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

`Tex` is text mode, which the in-process engine sets as mathematics with each text
run in `\\text{...}`: its typeset source differs from the author's string, and `Source`
maps the author's byte ranges (a part's, a TeX substring's) to the typeset source's,
which is where the structure's ranges are. An escaped `\\$` is a character in either mode; where `Tex` drops a
mathematics delimiter (`Tex(r"$\\pi$\\(x\\)")`) the same space keeps a control word from
the letter after it, as at a part seam (`Tex(r"$\\pi", "x$")`). A brace group or an
environment the text opens (`\\parbox{12cm}{... $x$ ...}`, `\\begin{minipage}...`) stays in
one run with its mathematics and `\\\\` as written, so the typesetter sets it as LaTeX does
(`_Writer`).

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


@dataclass(frozen=True)
class Span:
    start: int
    end: int

    def holds(self, r: tuple[int, int]) -> bool:
        return self.start <= r[0] and r[1] <= self.end and r[0] < r[1]


_CONTROL_WORD = re.compile(rb"\\[A-Za-z]+$")
_CONTROL_WORD_START = re.compile(rb"\\[A-Za-z]")
_ODD_CONTROL_WORD = re.compile(rb"(?<!\\)(\\+)[A-Za-z]+$")


def _ends_in_control_word(out: bytes) -> bool:
    """Whether `out` ends in a control word: a run of letters after an odd number of
    backslashes (`\\\\foo` is a line break, then letters)."""
    m = _ODD_CONTROL_WORD.search(out)
    return bool(m) and len(m.group(1)) % 2 == 1
_BEGIN = re.compile(rb"\\begin\s*\{")
_END = re.compile(rb"\\end\s*\{")


class _Writer:
    """Builds the typeset source from author bytes, recording where each copied author
    byte went. Text mode wraps each run of text in `\\text{...}`; `$`, `$$`, `\\(` and
    `\\[` open mathematics and the same delimiter closes it, all dropped; a backslash
    and the byte after it are copied together in either mode (so `\\$` is a dollar, not a
    delimiter); `\\\\` in text ends a run.

    Inside a brace group or an environment the text opened (`\\parbox{...}`,
    `\\textbf{...}`, `\\begin{minipage}...\\end{minipage}`) the run stays open: `$...$`,
    `\\(...\\)` and `\\\\` are copied into it as written, as LaTeX reads them there, so the
    group reaches the typesetter whole, and a part may end inside it at a space or at its
    mathematics. A comment (`%` to the line's end, across parts) opens and closes no group;
    inside a group it is copied as text, its delimiters without effect. What cannot be
    kept whole is refused by name (`ValueError`): display mathematics in such a group,
    mathematics opened in it that the group or the string ends before closing, a part
    ending inside that mathematics or inside a word (Manim's group marker there ends the
    word in TeX, which one run of text cannot), and a prefix (a list's bullet) inside a
    group."""

    def __init__(self, text_mode: bool):
        self.text_mode = text_mode
        self.out = bytearray()
        self.pos: list[int] = []  # author byte -> source byte, or -1
        self.closer: bytes | None = None  # what closes the open mathematics, in text mode
        self.run = False  # a \text{ run is open
        self.seam = False  # a part ended or a mathematics delimiter was dropped just before the next byte
        self.depth = 0  # brace groups the text opened and has not closed
        self.envs = 0  # environments the text began and has not ended
        self.inner: bytes | None = None  # what closes mathematics opened inside such a group
        self.inner_depth = 0  # the group depth that mathematics opened at
        self.comment = False  # inside a comment, until the line's end
        self.seam_prev: bytes | None = None  # the byte before a part seam inside a group, to check
        self.after_comment = False  # a comment in a group just ended, its line's end swallowed

    @property
    def grouped(self) -> bool:
        return self.depth > 0 or self.envs > 0

    def _open(self) -> None:
        if not self.run:
            self.out += b"\\text{"
            self.run = True

    def _close(self) -> None:
        if self.run:
            self.out += b"}"
            self.run = False

    def raw(self, b: bytes) -> tuple[int, int]:
        """Inserts source bytes no author byte maps to; returns their span. With none, the
        end of a part, which closes its run unless a group the text opened is still open."""
        if self.grouped:
            if b:
                raise ValueError(f"Tex: a part's prefix {b.decode()!r} would go inside a brace group or "
                                 f"environment its text opened; close the group in the part before")
            if self.inner is not None:
                raise ValueError("Tex: mathematics opened inside a brace group or environment of the text is "
                                 "not closed by the end of its part; close it in the same part")
            if self.comment or self.after_comment:
                raise ValueError("Tex: a part ends inside or just after a comment in a brace group or environment "
                                 "its text opened; end the part before the comment")
            if not _ends_in_control_word(bytes(self.out)):  # a control word is ended by `_join`
                self.seam_prev = bytes(self.out[-1:])
            return len(self.out), len(self.out)
        self._close()
        self._join(b[:1])
        s = len(self.out)
        self.out += b
        return s, len(self.out)

    def _join(self, nxt: bytes) -> None:
        """At a part seam or where text mode dropped a mathematics delimiter, a space no
        author byte maps to where a trailing control word would otherwise take the next
        letter; mathematics ignores it. Elsewhere the author's bytes are joined as written."""
        if not nxt:
            return
        if self.seam and nxt.isalpha() and _CONTROL_WORD.search(self.out):
            self.out += b" "
        self.seam = False

    def feed(self, a: bytes) -> None:
        if not self.text_mode:
            self._copy(a, 0, len(a))
            return
        i = 0
        while i < len(a):
            two = a[i:i + 2]
            if self.seam_prev is not None:
                self._check_seam(a, i)
            if self.after_comment and a[i:i + 1] not in (b" ", b"\t"):
                self.after_comment = False
            if self.closer is not None:  # mathematics
                if b"\n" in a[i:i + 2 if two[:1] == b"\\" else i + 1]:
                    self.comment = False
                if a.startswith(self.closer, i):
                    self.pos.extend([-1] * len(self.closer))
                    i += len(self.closer)
                    self.closer = None
                    self.seam = True
                elif two[:1] == b"\\" and len(two) == 2:
                    self._copy(a, i, 2)
                    i += 2
                else:
                    self._copy(a, i, 1)
                    i += 1
                continue
            if a[i:i + 1] == b"%":
                self.comment = True
            if self.comment and (self.grouped or self.inner is not None):
                # a comment in a group: copied as text, to the line's end
                self.comment = a[i:i + 1] != b"\n"
                self.after_comment = not self.comment
                self._copy(a, i, 1)
                i += 1
                continue
            if self.inner is not None:  # mathematics inside a group the text opened: copied
                if a.startswith(self.inner, i) and self.depth == self.inner_depth:
                    n = len(self.inner)
                    self.inner = None
                elif two[:1] == b"\\" and len(two) == 2:
                    n = 2
                else:
                    n = 1
                    if two[:1] == b"{":
                        self.depth += 1
                    elif two[:1] == b"}":
                        if self.depth == self.inner_depth:
                            raise ValueError(f"Tex: mathematics opened in a brace group of the text is not closed "
                                             f"before the group ends: {a.decode(errors='replace')!r}")
                        self.depth -= 1
                self._copy(a, i, n)
                i += n
                continue
            opener = next((d for d in (b"$$", b"$", b"\\(", b"\\[") if a.startswith(d, i)), None)
            if opener is not None and self.grouped:
                if opener in (b"$$", b"\\["):
                    raise ValueError(f"Tex: display mathematics ({opener.decode()}) inside a brace group or "
                                     f"environment of the text is not supported: {a.decode(errors='replace')!r}")
                self.inner = {b"$": b"$", b"\\(": b"\\)"}[opener]
                self.inner_depth = self.depth
                self._copy(a, i, len(opener))
                i += len(opener)
            elif opener is not None:
                self._close()
                self.seam = True
                self.closer = {b"$$": b"$$", b"$": b"$", b"\\(": b"\\)", b"\\[": b"\\]"}[opener]
                self.pos.extend([-1] * len(opener))
                i += len(opener)
            elif two == b"\\\\" and not self.grouped:
                self._close()
                self._copy(a, i, 2)
                i += 2
            else:
                self._open()
                n = 2 if two[:1] == b"\\" and len(two) == 2 else 1
                if self.comment:  # a comment opens and closes no group
                    self.comment = b"\n" not in a[i:i + n]
                elif _BEGIN.match(a, i):
                    self.envs += 1
                elif _END.match(a, i) and self.envs > 0:
                    self.envs -= 1
                elif n == 1 and two[:1] == b"{":
                    self.depth += 1
                elif n == 1 and two[:1] == b"}" and self.depth > 0:
                    self.depth -= 1
                self._copy(a, i, n)
                i += n

    def _check_seam(self, a: bytes, i: int) -> None:
        """A part seam inside a group the text opened stays in one run, so it may fall only
        where no glyph spans it: at white space, at the group's mathematics, or before a
        control word (`\\end{minipage}`)."""
        prev, nxt = self.seam_prev, a[i:i + 1]
        self.seam_prev = None
        quiet = (b" ", b"\t", b"\n", b"$")
        if (prev in quiet or nxt in quiet or a.startswith(b"\\(", i) or self.out.endswith(b"\\)")
                or _CONTROL_WORD_START.match(a, i)):
            return
        raise ValueError(f"Tex: a part ends inside a word of a brace group or environment its text opened "
                         f"(between {prev.decode(errors='replace')!r} and {nxt.decode(errors='replace')!r}); "
                         f"split the parts at a space or at mathematics")

    def _copy(self, a: bytes, i: int, n: int) -> None:
        self._join(a[i:i + 1])
        for k in range(n):
            self.pos.append(len(self.out))
            self.out.append(a[i + k])

    def finish(self) -> bytes:
        if self.inner is not None:
            raise ValueError("Tex: mathematics opened in a brace group or environment of the text is not closed")
        self._close()
        return bytes(self.out)


class Source:
    """The author's parts joined by `separator` (Manim's `tex_string`), the source the
    build typesets, each part's span there (`part_spans`) and in the author's bytes
    (`author_spans`), and spans inserted before parts (`prefixes[i]`, source no author
    byte maps to: a bulleted list's dot)."""

    def __init__(self, parts: list[str], separator: str, *, text_mode: bool = False, prefixes=None):
        self.parts = list(parts)
        self.separator = separator
        self.author = separator.join(self.parts)
        w = _Writer(text_mode)
        self.inserted: list[Span | None] = []
        self.author_spans: list[tuple[int, int]] = []
        sep = separator.encode()
        for i, p in enumerate(self.parts):
            pre = prefixes[i] if prefixes else None
            self.inserted.append(Span(*w.raw(pre.encode())) if pre else None)
            start = len(w.pos)
            w.feed(p.encode())
            self.author_spans.append((start, len(w.pos)))
            w.raw(b"")  # a part's text is its own run, so its glyphs carry its range
            if i < len(self.parts) - 1:
                w.feed(sep)  # Manim appends the separator inside the part, before its group marker
                w.seam = True  # the marker: a control word ending here never takes the next part's letters
        self.source = w.finish().decode()
        self._pos = w.pos
        starts = [a for a, _ in self.author_spans]
        ends = starts[1:] + [len(self._pos)] if starts else []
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

    def isolated(self, substrings) -> list[list[tuple[str, Span]]]:
        """Manim's isolated substrings, per part: each part's string is cut at the first
        match of any of `substrings` (the earliest; at one place the longest), then again
        in the rest (`MathTex._locate_first_match`, `_handle_match`); each match as its
        string and its source span."""
        out = []
        for p, (a0, _) in zip(self.parts, self.author_spans, strict=True):
            found, rest, consumed = [], p, 0
            while rest:
                best = None
                for sub in substrings:
                    m = re.match(f"(.*?)({re.escape(sub)})(.*)", rest)
                    if m and (best is None or len(m.group(1)) < len(best.group(1))
                              or (len(m.group(1)) == len(best.group(1)) and len(m.group(2)) > len(best.group(2)))):
                        best = m
                if best is None:
                    break
                at = consumed + len(best.group(1))
                b0 = a0 + len(p[:at].encode())
                found.append((best.group(2), self.to_source(b0, b0 + len(best.group(2).encode()))))
                consumed = at + len(best.group(2))
                rest = best.group(3)
            out.append(found)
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
