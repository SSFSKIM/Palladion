"""Matrices and brace labels as collections (C3 AD2, Z4; V6 M3): an entry is in its row and
its column at once, what they make is keyed from their key, the brackets are typeset by
the library from Manim's own bracket source, and `get_det_text` hands over. Placement
against Manim is `test_matrix_goldens.py`."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.geometry import Brace, Circle, Square, Vector
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.tex import BraceLabel, BraceText, MathTex, Matrix, MobjectMatrix, get_det_text
from palladion.theme.constants import UP
from palladion.timeline import Scene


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
    assert [e.key for e in MobjectMatrix([[mine, Square()]], key="mm").get_entries()] == ["mine", None]
    assert [e.key for e in Matrix([["a"]], element_to_mobject=lambda s: MathTex(s), key="x").get_entries()] == [None]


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
    assert b.label.key == "b.label" and b.submobjects[-1] is b.label and len(b.submobjects) == 2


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
