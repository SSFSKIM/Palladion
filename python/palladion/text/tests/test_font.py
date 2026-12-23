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
from palladion.theme import BOLD, DEFAULT_THEME, ITALIC, Theme, current_theme, set_theme
from palladion.theme.fonts import FAMILIES, GENERIC
from palladion.theme.text import WEIGHTS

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
    assert family(Text("Area", font="noto serif")) == "Noto Serif", "whatever its capitals"
    for generic, name in GENERIC.items():
        assert family(Text("Area", font=generic)) == name
    for wrong in (None, 3, []):
        with pytest.raises(TypeError, match="font is a family's name, a font file or a folder"):
            Text("Area", font=wrong)


def test_a_project_sets_the_default_once_and_texts_built_before_keep_theirs(theme) -> None:
    before = Text("Area")
    set_theme(replace(current_theme(), font="Palladion Text"))
    assert family(Text("Area")) == "Palladion Text"
    assert family(Text("Area", font="Noto Serif")) == "Noto Serif"
    assert family(before) == "Noto Serif"
    with pytest.raises(TypeError, match="family's name"):
        Theme(font="")
    # the line an author writes: what is named changes, and the rest of the theme stays
    set_theme(font="sans-serif", frame_height=9)
    assert family(Text("Area")) == "Noto Sans" and current_theme().frame_height == 9
    set_theme(font="serif")
    assert family(Text("Area")) == "Noto Serif" and current_theme().frame_height == 9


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
    with pytest.raises(TypeError, match=r"MathTex\(font='serif'\): an equation has the faces of LaTeX.*P.Text"):
        MathTex("x", font="serif")


def test_a_family_of_the_machine_is_refused_where_it_is_written_with_what_to_write() -> None:
    said = r'no font family "Arial" here: .*"sans-serif".*Copy the file beside the script and write font="Arial.ttf"'
    for write in (lambda: Text("Area", font="Arial"), lambda: Theme(font="Arial"), lambda: set_theme(font="Arial")):
        with pytest.raises(ValueError, match=said):
            write()


def test_the_families_named_are_those_the_typesetting_library_has() -> None:
    faces = re.findall(r'postscript: "(\w+)-(\w+)"', (ROOT / "rust/palladion_typeset/src/world.rs").read_text())
    there = {}
    for name, style in faces:
        there.setdefault(re.sub(r"(?<=[a-z])(?=[A-Z])", " ", name), set()).add(style)
    lends = {"Noto Sans Symbols2", "Noto Sans Math"}  # characters, to the others
    assert lends < there.keys()
    styles = {(400, "NORMAL"): "Regular", (700, "NORMAL"): "Bold", (400, "ITALIC"): "Italic", (700, "ITALIC"): "BoldItalic"}
    assert {k: v for k, v in there.items() if k not in lends} == {
        name: {styles[f.weights[0], s] for f in faces for s in f.slants} for name, faces in FAMILIES.items()}


def test_a_slant_the_face_lacks_says_so() -> None:
    with pytest.warns(FontWeightWarning, match="^ITALIC is drawn upright: Noto Sans Mono has no slanted face") as given:
        t = Text("Area", font="monospace", slant=ITALIC)
    assert given[0].filename == __file__ and t.node.style.italic is False
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        assert Text("Area", font="sans-serif", slant=ITALIC).node.style.italic is True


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


def test_the_sans_and_the_typewriter_face_the_refusal_names_are_drawn(tool) -> None:
    sans, code = MathTex(r"\mathsf{your\ words}"), Tex(r"\texttt{iiwwii}")
    assert len(sans[0]) == 9 and sans.width != pytest.approx(MathTex(r"\mathrm{your\ words}").width, rel=.02)
    steps = [b.item.origin[0] - a.item.origin[0] for a, b in zip(code[0], code[0][1:])]
    assert steps == pytest.approx([steps[0]] * 5), "every letter as wide as the next"
