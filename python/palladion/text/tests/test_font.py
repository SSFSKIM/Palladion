"""A `Text`'s face: the theme's `font` when it names none (Noto Serif by default, the face
Manim's own `Text` draws in where the owner's videos were rendered), its own `font=` when
it does; written into the node, so the face is part of what is built. Equations keep the
LaTeX faces whatever the theme says."""

from __future__ import annotations

import re
import warnings
from dataclasses import replace

import pytest

from palladion.mobject.typeset import TypesetRequest
from palladion.tex import MathTex, Tex
from palladion.text import Text
from palladion.text.text import FontWeightWarning
from palladion.theme import BOLD, DEFAULT_THEME, Theme, current_theme, set_theme
from palladion.theme.text import FAMILIES, GENERIC, ITALICS, WEIGHTS

from .conftest import ROOT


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


def test_a_family_that_is_not_bundled_is_refused_where_it_is_written_with_those_there_are() -> None:
    said = r'no bundled font family "Arial": there are "Noto Serif", .*"Noto Sans", "Noto Sans Mono" .*"Palladion Text"'
    for write in (lambda: Text("Area", font="Arial"), lambda: Theme(font="Arial")):
        with pytest.raises(ValueError, match=said):
            write()
    assert family(Text("Area", font="noto serif")) == "noto serif", "the typesetting library reads it so"


def test_the_families_named_are_those_the_typesetting_library_has() -> None:
    faces = re.findall(r'postscript: "(\w+)-(\w+)"', (ROOT / "rust/palladion_typeset/src/world.rs").read_text())
    there = {}
    for name, style in faces:
        there.setdefault(re.sub(r"(?<=[a-z])(?=[A-Z0-9])", " ", name), set()).add(style)
    assert there == {name: {"Regular"} | ({"Bold"} if BOLD in weights else set()) | (
        {"Italic", "BoldItalic"} if name in ITALICS else set()) for name, weights in FAMILIES.items()}


@pytest.mark.parametrize(("name", "means"), GENERIC.items())
def test_csss_names_mean_the_families_the_library_reads_them_as(tool, name, means) -> None:
    assert f'("{name}", ' in (ROOT / "rust/palladion_typeset/src/world.rs").read_text()
    assert Text("Waving", font=name).width == Text("Waving", font=means).width
    assert replace(current_theme(), font=name).font == name


def test_a_slant_the_face_lacks_says_that_it_is_drawn_upright(tool) -> None:
    with pytest.warns(FontWeightWarning, match="^ITALIC is drawn upright: monospace has no italic"):
        t = Text("fig", font="monospace", slant="ITALIC")
    assert t.width == Text("fig", font="Noto Sans Mono").width


@pytest.mark.parametrize("weight", [w for w in WEIGHTS if w not in ("NORMAL", "BOLD")])
def test_a_weight_the_face_lacks_says_what_it_is_drawn_as(tool, weight) -> None:
    """Each was drawn as one of the two without a word, and ULTRAHEAVY was refused by a number."""
    drawn = "NORMAL" if WEIGHTS[weight] < 550 else "BOLD"
    with pytest.warns(FontWeightWarning, match=f"^{weight} is drawn as {drawn}: Noto Serif is there in NORMAL and "
                                               "BOLD only") as given:
        t = Text("Area", weight=weight)
    assert given[0].filename == __file__
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        assert t.width == Text("Area", weight=drawn).width != Text("Area", weight={"NORMAL": BOLD}.get(drawn, "NORMAL")).width


def test_the_sans_and_the_typewriter_face_of_latex_are_drawn(tool) -> None:
    sans, code = MathTex(r"\mathsf{your\ words}"), Tex(r"\texttt{iiwwii}")
    assert len(sans[0]) == 9 and sans.width != pytest.approx(MathTex(r"\mathrm{your\ words}").width, rel=.02)
    steps = [b.item.origin[0] - a.item.origin[0] for a, b in zip(code[0], code[0][1:])]
    assert steps == pytest.approx([steps[0]] * 5), "every letter as wide as the next"
