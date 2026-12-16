"""`Tex`'s brace groups and environments opened in text (`\\parbox{...}`, `\\mbox{...}`,
`\\begin{minipage}...\\end{minipage}`): the source keeps each whole, mathematics and `\\\\`
inside it as written, so the typesetter sets it as LaTeX does; what cannot be kept whole
is refused by name; selections inside such a group address the glyphs they name.

`owner_tex_sources.jsonl` holds the owner's own `Tex` arguments (every one the change
touches, and a sample of the rest, weighted to those with braces and mathematics) with
the source the SDK made of each before groups were kept whole."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

from palladion.tex import BulletedList, Tex
from palladion.tex.source import Source
from palladion.theme import BLUE, RED

OWNER = Path(__file__).with_name("owner_tex_sources.jsonl")


def grouped_math(s: str) -> bool:
    """Whether `s`, read as text, holds mathematics or `\\\\` inside a brace group or an
    environment its text opened: the strings whose source the change makes whole."""
    b, i, closer, depth, envs = s.encode(), 0, None, 0, 0
    while i < len(b):
        if closer is not None:
            if b.startswith(closer, i):
                i, closer = i + len(closer), None
            else:
                i += 2 if b[i:i + 1] == b"\\" else 1
            continue
        grouped = depth > 0 or envs > 0
        op = next((d for d in (b"$$", b"$", b"\\(", b"\\[") if b.startswith(d, i)), None)
        if op or b.startswith(b"\\\\", i):
            if grouped:
                return True
            if op:
                closer = {b"$$": b"$$", b"$": b"$", b"\\(": b"\\)", b"\\[": b"\\]"}[op]
            i += len(op or b"\\\\")
            continue
        envs += b.startswith(b"\\begin{", i)
        envs -= b.startswith(b"\\end{", i) and envs > 0
        if b[i:i + 1] == b"\\":
            i += 2
            continue
        depth += b[i:i + 1] == b"{"
        depth -= b[i:i + 1] == b"}" and depth > 0
        i += 1
    return False


def test_every_other_owner_tex_keeps_its_source_byte_for_byte() -> None:
    rows = [json.loads(line) for line in OWNER.read_text().splitlines()]
    changed = [r for r in rows if grouped_math("".join(r["parts"]))]
    assert len(rows) > 600 and len(changed) == 79
    for r in rows:
        now = Source(r["parts"], "", text_mode=True).source
        if r in changed:
            assert now != r["before"], r["parts"]
            body = now.encode().replace(b"\\\\", b"").replace(b"\\{", b"").replace(b"\\}", b"")
            assert body.count(b"{") == body.count(b"}"), now
        else:
            assert now == r["before"], r["parts"]


@pytest.mark.parametrize("parts, source", [
    ([r"\parbox{12cm}{\raggedright pairs $(x,y)$ of reals\\ system?}"],
     r"\text{\parbox{12cm}{\raggedright pairs $(x,y)$ of reals\\ system?}}"),
    ([r"\begin{minipage}{11em}\centering a $x$\\ b\end{minipage}"],
     r"\text{\begin{minipage}{11em}\centering a $x$\\ b\end{minipage}}"),
    # nested groups; an escaped dollar stays a character; \( \) is kept as written
    ([r"\text{a {b $x$ c} d} and $y$"], r"\text{\text{a {b $x$ c} d} and }y"),
    ([r"\mbox{cost \$5 for $n$ items}"], r"\text{\mbox{cost \$5 for $n$ items}}"),
    ([r"\textbf{\(x\)} then $y$"], r"\text{\textbf{\(x\)} then }y"),
    # a part may end inside a group at a space or at mathematics: the run stays open
    ([r"\parbox{3cm}{a ", "$x$", " b}"], r"\text{\parbox{3cm}{a $x$ b}}"),
    ([r"\parbox{3cm}{\bf", "x}"], r"\text{\parbox{3cm}{\bf x}}"),
    # a comment opens and closes no group; inside a group its delimiters do nothing; a space may precede an environment's name; mathematics in a group may
    # hold text with its own mathematics
    (["\\parbox{3cm}{a % }\n $x$ b}"], "\\text{\\parbox{3cm}{a % }\n $x$ b}}"),
    (["a % {\n$x$ b"], "\\text{a % {\n}x\\text{ b}"),
    ([r"\begin {minipage}{3cm}a $x$ b\end {minipage}"], r"\text{\begin {minipage}{3cm}a $x$ b\end {minipage}}"),
    ([r"\parbox{3cm}{a $x+\text{for $y$}$ b}"], r"\text{\parbox{3cm}{a $x+\text{for $y$}$ b}}"),
    # outside any group, as before
    (["Hello ", r"world $x^2$"], r"\text{Hello }\text{world }x^2"),
    ([r"a\\b"], r"\text{a}\\\text{b}"),
])
def test_a_group_opened_in_text_reaches_the_typesetter_whole(parts, source) -> None:
    assert Source(parts, "", text_mode=True).source == source


@pytest.mark.parametrize("parts, says", [
    ([r"\parbox{3cm}{$$x$$}"], "display mathematics"),
    ([r"\parbox{3cm}{\[x\]}"], "display mathematics"),
    ([r"\parbox{3cm}{a $x} b"], "not closed before the group ends"),
    ([r"\parbox{3cm}{a $x"], "not closed by the end of its part"),
    ([r"\parbox{3cm}{a $x", "$ b}"], "not closed by the end of its part"),
    # a seam inside a word: one run cannot end the word there as Manim's marker does
    ([r"\parbox{3cm}{f", "i}"], "inside a word"),
    ([r"\parbox{3cm}{{f}", "i}"], "inside a word"),
    ([r"\parbox{3cm}{a\~", "{n}b}"], "inside a word"),
    ([r"\parbox{3cm}{a\\", "[3pt]b}"], "inside a word"),
    ([r"\parbox{4cm}{a\\foo", "bar}"], "inside a word"),  # `\\` then letters: no control word
    (["\\parbox{4cm}{f%\n", "i}"], "comment"),  # the comment swallows the line's end: one word
    (["\\parbox{3cm}{a% ", "}\n$x$b}"], "comment"),
])
def test_what_cannot_be_kept_whole_is_refused_by_name(parts, says) -> None:
    with pytest.raises(ValueError, match=says):
        Source(parts, "", text_mode=True)


def test_a_bullet_inside_a_group_is_refused(fake) -> None:
    with pytest.raises(ValueError, match="prefix"):
        BulletedList(r"\textbf{first", "second}")


def picked(eq) -> list[tuple[str, object]]:
    """Each glyph's characters (its source bytes) and fill colour, sorted."""
    src = eq.node.source.encode()
    return sorted((src[g.item.source[0]:g.item.source[1]].decode(), str(g.get_fill_color())) for p in eq for g in p)


def chars(eq, sel) -> list[str]:
    src = eq.node.source.encode()
    return sorted(src[g.item.source[0]:g.item.source[1]].decode() for g in sel)


def test_selections_inside_a_group_name_the_glyphs_they_do_outside_one(tool) -> None:
    body = r"Let $x^2$ be a number and $y$ another"
    grouped, plain = r"\parbox{8cm}{\raggedright " + body + "}", body
    # tex_to_color_map and substrings_to_isolate keys
    keys = {"x^2": RED, "another": BLUE}
    a, b = Tex(grouped, tex_to_color_map=keys), Tex(plain, tex_to_color_map=keys)
    assert picked(a) == picked(b)
    assert chars(a, a.get_part_by_tex("x^2")) == ["2", "x"]
    iso = Tex(grouped, substrings_to_isolate=["y"])
    assert chars(iso, iso.get_part_by_tex("y")) == ["y"]
    # select_tex, across the mathematics' delimiters too
    for tex in ("x^2", "$x^2$", "a number and $y$"):
        assert chars(a, a.select_tex(tex)) == chars(b, b.select_tex(tex)), tex
    # parts split inside the group: each holds its own glyphs
    parts = Tex(r"\parbox{8cm}{Let ", "$x^2$", r" be}")
    assert [chars(parts, p) for p in parts] == [["L", "e", "t"], ["2", "x"], ["b", "e"]]
    # a comment ends at its line's end even after a backslash
    assert Source(["a % hi\\\n\\parbox{4cm}{a $x$ b}"], "", text_mode=True).source == \
        "\\text{a % hi\\\n\\parbox{4cm}{a $x$ b}}"
    # a commented delimiter outside any group keeps the source it had before
    assert Source(["a % $x$\nb"], "", text_mode=True).source == "\\text{a % }x\\text{\nb}"
