"""A `Text`'s face: the theme's `font` when it names none (Noto Serif by default, the face
Manim's own `Text` draws in where the owner's videos were rendered), its own `font=` when
it does; written into the node, so the face is part of what is built. Equations keep the
LaTeX faces whatever the theme says."""

from __future__ import annotations

from dataclasses import replace

import pytest

from palladion.mobject.typeset import TypesetRequest
from palladion.tex import MathTex, Tex
from palladion.text import Text
from palladion.theme import BOLD, DEFAULT_THEME, Theme, current_theme, set_theme


@pytest.fixture
def theme():
    """Restores the theme a test sets."""
    previous = current_theme()
    yield
    set_theme(previous)


def family(t) -> str:
    return t.node.style.font_family


def test_a_text_that_names_no_face_is_set_in_noto_serif() -> None:
    assert DEFAULT_THEME.font == "Noto Serif"
    assert family(Text("Area under a curve")) == "Noto Serif"
    assert family(Text("Area", font="")) == "Noto Serif", "an empty font is Manim's: the default"
    # what a measurement asks is the face the build sets
    t = Text("Area", weight=BOLD)
    assert t._request() == TypesetRequest("text", "Area", "typst", "Noto Serif", 700, False)


def test_a_texts_own_font_wins() -> None:
    assert family(Text("Area", font="Palladion Text")) == "Palladion Text"
    with pytest.raises(TypeError, match="family's name"):
        Text("Area", font=None)


def test_a_project_sets_the_default_once_and_texts_built_before_keep_theirs(theme) -> None:
    before = Text("Area")
    set_theme(replace(current_theme(), font="Palladion Text"))
    assert family(Text("Area")) == "Palladion Text"
    assert family(Text("Area", font="Noto Serif")) == "Noto Serif"
    assert family(before) == "Noto Serif"
    with pytest.raises(ValueError, match="family's name"):
        Theme(font="")


def test_manims_set_default_reaches_the_face_too() -> None:
    Text.set_default(font="Palladion Text")
    try:
        assert family(Text("Area")) == "Palladion Text"
    finally:
        Text.set_default()
    assert family(Text("Area")) == "Noto Serif"


def test_equations_keep_the_latex_faces(theme) -> None:
    set_theme(replace(current_theme(), font="Palladion Text"))
    for eq in (MathTex(r"\text{area} = x^2"), Tex(r"area under $f$")):
        assert eq.node.style.font_family == ""
        assert eq._request().font_family == ""
