"""Matrices and brace labels as collections (C3 AD2, Z4; V6 M3): an entry is in its row and
its column at once, what they make is keyed from their key, the brackets are typeset by
the library from Manim's own bracket source, and `get_det_text` hands over. Placement
against Manim is `test_matrix_goldens.py`."""

from __future__ import annotations

import importlib.util
from pathlib import Path

import numpy as np
import pytest

from palladion.geometry import Brace, Circle, Square, Vector
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.tex import BraceLabel, BraceText, MathTex, Matrix, MobjectMatrix, get_det_text
from palladion.theme.constants import UP
from palladion.timeline import Scene

_spec = importlib.util.spec_from_file_location("v6_owners", Path(__file__).with_name("owners.py"))
OW = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(OW)


@pytest.fixture
def boxes():
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))) as provider:
        yield provider


def test_an_entry_is_in_its_row_and_its_column(boxes) -> None:
    m = Matrix([["a", "b", "c"], ["d", "e", "f"]])
    e = m.get_entries()[4]
    assert m.get_rows()[1][1] is e and m.get_columns()[1][1] is e and m.get_mob_matrix()[1][1] is e
    before = e.get_center()
    m.get_columns()[1].shift(UP)
    np.testing.assert_allclose(m.get_rows()[1][1].get_center(), before + UP, atol=1e-12)


def test_a_matrix_keys_what_it_makes_and_keeps_the_authors_keys(boxes) -> None:
    m = Matrix([["a", "b"], ["c", "d"]], key="m")
    assert [e.key for e in m.get_entries()] == ["m.entry.1.1", "m.entry.1.2", "m.entry.2.1", "m.entry.2.2"]
    assert [b.key for b in m.get_brackets()] == ["m.left_bracket", "m.right_bracket"]
    assert Matrix([["a"]]).get_entries()[0].key is None
    mine = Square(key="mine")
    plain = Square()
    assert [e.key for e in MobjectMatrix([[mine, plain]], key="mm").get_entries()] == ["mine", None]
    assert plain.key is None  # the author's, passed through: not the matrix's to key
    assert [e.key for e in Matrix([["a"]], element_to_mobject=lambda s: MathTex(s), key="x").get_entries()] == [None]
    assert [e.key for e in Matrix([["a"]], element_to_mobject=lambda s, **kw: MathTex(s, **kw),
                                  key="y").get_entries()] == ["y.entry.1.1"]


def test_a_brace_label_keys_its_brace_and_label_and_shift_brace_keeps_drawing_the_old_brace(boxes) -> None:
    s = Square()
    b = BraceLabel(s, "x", key="b")
    assert (b.brace.key, b.label.key) == ("b.brace", "b.label")
    assert BraceText(s, "side", key="t").label.key == "t.label"
    old = b.brace
    b.shift_brace(Circle(radius=2))
    assert isinstance(b.brace, Brace) and b.brace is not old and b.brace.key is None
    assert old in b.submobjects and b.brace not in b.submobjects  # Manim 0.20.1's, measured
    b.change_label("y")
    assert b.label.key == "b.label.2" and b.submobjects[-1] is b.label and len(b.submobjects) == 2


def test_get_det_text_is_new_unkeyed_equations_that_hand_over(boxes) -> None:
    m = Matrix([["a", "b"], ["c", "d"]], key="m")
    det = get_det_text(m, determinant=0)
    assert len(det) == 5 and all(isinstance(e, MathTex) and e.key is None for e in det)
    s = Scene()
    s.add(m, det)
    s.to_wire()
    l_paren, r_paren = det[1], det[2]
    assert l_paren.get_right()[0] < m.get_left()[0] < m.get_right()[0] < r_paren.get_left()[0]


@pytest.mark.parametrize("left, right", [("[", "]"), ("(", ")"), (r"\{", r"\}"), ("|", "|"), (r"\langle", r"\rangle")])
def test_the_library_sets_manims_bracket_source(tool, left, right) -> None:
    """The brackets are equations of the source Manim writes, typeset by the library: each
    is a delimiter of some width, and stretched together they reach `bracket_v_buff`
    beyond the entries, `bracket_h_buff` beside them."""
    m = Matrix([[r"\frac{1}{2}", "x"], ["y^2", r"\sqrt{3}"], ["-1", "0"]], left_bracket=left, right_bracket=right)
    entries, (lb, rb) = m.get_entries(), m.get_brackets()
    assert 0.01 < lb.width < 0.5 and 0.01 < rb.width < 0.5
    for b in (lb, rb):
        assert b.get_top()[1] == pytest.approx(entries.get_top()[1] + m.bracket_v_buff)
        assert b.get_bottom()[1] == pytest.approx(entries.get_bottom()[1] - m.bracket_v_buff)
    assert lb.get_right()[0] == pytest.approx(entries.get_left()[0] - m.bracket_h_buff)
    assert rb.get_left()[0] == pytest.approx(entries.get_right()[0] + m.bracket_h_buff)


def test_a_vectors_coordinate_label_is_a_matrix_of_its_coordinates(tool) -> None:
    label = Vector([2, -1]).coordinate_label()
    assert isinstance(label, Matrix) and [e.tex_string for e in label.get_entries()] == ["2", "-1"]
    assert label.get_left()[0] == pytest.approx(2 + 0.25)
    assert label.get_center()[1] == pytest.approx(-1)
    assert label.get_entries()[1].get_center()[1] < label.get_entries()[0].get_center()[1]


def _target(affine) -> Circle:
    """A circle of radius 2 at the origin, mapped by `affine`: where the reference's target
    is, seen through the placement."""
    A, b = affine
    c = Circle(radius=2)
    c.apply_matrix(A, about_point=(0, 0, 0))
    return c.shift(b)


@pytest.mark.parametrize("call", ["change_label", "shift_brace", "change_brace_label"])
@pytest.mark.parametrize("place", OW.PLACEMENTS)
def test_a_brace_labels_edits_are_where_manims_are_relative_to_it_under_any_placement(boxes, place, call) -> None:
    """Z4: `change_label`, `shift_brace` and `change_brace_label` on a placed brace label
    give the unowned one's result mapped by the placement (the target given in scene
    coordinates, where the reference's would be seen)."""
    ref, b = BraceLabel(Square(), "x"), BraceLabel(Square(), "x")
    affine = OW.PLACEMENTS[place](b, b.brace)
    if call == "change_label":
        ref.change_label("yy")
        b.change_label("yy")
    elif call == "shift_brace":
        ref.shift_brace(Circle(radius=2))
        b.shift_brace(_target(affine))
    else:
        ref.change_brace_label(Circle(radius=2), "w")
        b.change_brace_label(_target(affine), "w")
    np.testing.assert_allclose(OW.box(b.label), OW.mapped(OW.box(ref.label), affine), rtol=0, atol=1e-9)
    OW.assert_mapped(b.brace, ref.brace, affine, "brace")
    assert b.label in b.submobjects


def test_each_replaced_label_has_its_own_key(boxes) -> None:
    b = BraceLabel(Square(), "x", key="B")
    first = b.label
    b.change_label("y")
    second = b.label
    b.change_label("z")
    assert [first.key, second.key, b.label.key] == ["B.label", "B.label.2", "B.label.3"]
    s = Scene()
    s.add(first, second, b)
    s.to_wire()


def test_a_matrix_of_entries_under_a_scaled_owner_is_built_in_their_frame(boxes) -> None:
    """Z4: entries already drawn under an owner are arranged, bracketed and centred in the
    frame they share, so the matrix is the unowned one's mapped by the owner."""
    def squares():
        return [[Square(0.5), Circle(radius=0.3)], [Circle(radius=0.2), Square(0.8)]]

    ref = MobjectMatrix(squares())
    cells = squares()
    w = OW.InWorld(*[m for row in cells for m in row]).scale(2).shift((1.0, 0.0, 2.0))
    affine = OW._owner_affine(cells[0][0])
    m = MobjectMatrix(cells)
    for got, want in zip([*m.get_entries(), *m.get_brackets()], [*ref.get_entries(), *ref.get_brackets()],
                         strict=True):
        np.testing.assert_allclose(OW.box(got), OW.mapped(OW.box(want), affine), rtol=0, atol=1e-9)
    assert w is not None


def test_a_label_constructor_that_returns_the_authors_mobject_leaves_it_unkeyed(boxes) -> None:
    q = Square()
    b = BraceLabel(Square(), [q], label_constructor=lambda m, **kw: m, key="b")
    assert b.label is q and q.key is None
