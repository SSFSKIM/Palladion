"""What a program's words are, and the colours they have (C3): Pygments, run where the scene is built."""

from __future__ import annotations

import difflib
from functools import lru_cache
from typing import NamedTuple

from pygments.lexers import get_all_lexers, get_lexer_by_name, get_lexer_for_filename
from pygments.style import Style, StyleMeta
from pygments.styles import get_all_styles, get_style_by_name
from pygments.token import (Comment, Error, Escape, Generic, Keyword, Literal, Name, Number, Operator, Punctuation, String,
                            Token)
from pygments.util import ClassNotFound


class Palladion(Style):
    """The colours of our figures, on a dark card: `palladion.theme.colors`' blues, greens and yellows, lightened to be read
    as small type."""

    name = "palladion"
    background_color = "#1B1C20"
    line_number_color = "#6C6F78"
    styles = {
        Token: "#E3E4E8", Comment: "#83878F", Comment.Preproc: "#D7A1E0", Keyword: "#D7A1E0", Keyword.Constant: "#F0AC5F",
        Keyword.Type: "#6FD3C0", Operator: "#B9BDC9", Operator.Word: "#D7A1E0", Punctuation: "#B9BDC9",
        Name: "#E3E4E8", Name.Function: "#6CC9E8", Name.Class: "#F7D96F", Name.Builtin: "#6FD3C0", Name.Builtin.Pseudo: "#F0AC5F",
        Name.Decorator: "#F7D96F", Name.Exception: "#F7D96F", Name.Constant: "#F0AC5F", Name.Tag: "#6CC9E8",
        Name.Attribute: "#F7D96F", Name.Namespace: "#E3E4E8", Number: "#F0AC5F", Literal: "#F0AC5F", String: "#9BD17F",
        String.Escape: "#F0AC5F", String.Interpol: "#F0AC5F", String.Doc: "#83878F", Escape: "#F0AC5F",
        Generic.Deleted: "#FC7A6B", Generic.Inserted: "#9BD17F", Generic.Heading: "bold", Generic.Strong: "bold",
        Generic.Emph: "italic", Generic.Prompt: "#83878F", Error: "",
    }


class Word(NamedTuple):
    """Characters `a` to `b` of a program, which are one kind of thing."""

    a: int
    b: int
    kind: object


def _near(name: str, names) -> str:
    found = difflib.get_close_matches(str(name).lower(), names, 4, .5)
    return f": near it are {', '.join(found)}" if found else ""


@lru_cache(maxsize=1)
def _languages() -> tuple[str, ...]:
    return tuple(alias for _, aliases, _, _ in get_all_lexers() for alias in aliases)


def style_named(style) -> StyleMeta:
    if isinstance(style, StyleMeta):
        return style
    if style == Palladion.name:
        return Palladion
    try:
        return get_style_by_name(style)
    except (ClassNotFound, AttributeError, TypeError):
        raise ValueError(f"there is no formatter_style={style!r}{_near(style, styles())}; Code.get_styles_list() has all of them") \
            from None


def styles() -> list[str]:
    return [Palladion.name, *sorted(get_all_styles())]


def words(program: str, language: str | None, file: str | None) -> list[Word]:
    """The words of `program`, in its order, without the spaces between them."""
    if language is not None:
        try:
            lexer = get_lexer_by_name(language, stripnl=False, ensurenl=False)
        except (ClassNotFound, AttributeError):
            raise ValueError(f'there is no language={language!r}{_near(language, _languages())}; language="text" colours '
                             "nothing") from None
    elif file is None:
        raise TypeError('Code(code_string=...) needs language=, "python" say, by which its words are coloured; '
                        'language="text" colours nothing')
    else:
        try:
            lexer = get_lexer_for_filename(file, program, stripnl=False, ensurenl=False)
        except ClassNotFound:
            raise ValueError(f'Code({file!r}): its ending says no language that is known: give language=, "python" say, or '
                             '"text" to colour nothing') from None
    out: list[Word] = []
    for a, kind, said in lexer.get_tokens_unprocessed(program + "\n"):
        bare = said.strip()
        if not bare:
            continue
        a += len(said) - len(said.lstrip())
        if out and out[-1].b == a and out[-1].kind is kind and kind in String:
            out[-1] = out[-1]._replace(b=a + len(bare))  # "a string", which comes in pieces
        else:
            out.append(Word(a, a + len(bare), kind))
    return out


def language_of(file: str, program: str) -> str:
    """The language a file's ending says."""
    return get_lexer_for_filename(file, program).aliases[0]
