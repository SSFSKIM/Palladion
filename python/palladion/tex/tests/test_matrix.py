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
from palladion.mobject import InWorld, RecordedBoxes, VGroup, VMobject, using_measure_provider
from palladion.tex import BraceLabel, BraceText, MathTex, Matrix, MobjectMatrix, get_det_text
from palladion.text import Text
from palladion.theme.constants import RIGHT, UP
from palladion.timeline import Scene

_spec = importlib.util.spec_from_file_location("v6_owners", Path(__file__).with_name("owners.py"))
OW = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(OW)
_gspec = importlib.util.spec_from_file_location("v6_golden_boxes", Path(__file__).with_name("golden_boxes.py"))
GB = importlib.util.module_from_spec(_gspec)
_gspec.loader.exec_module(GB)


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


def test_a_brace_labels_colour_is_its_labels(boxes) -> None:
    from palladion.theme.colors import RED, WHITE

    for made in (BraceLabel, BraceText):
        b = made(Square(), "x", color=RED)
        assert (b.label.get_color(), b.brace.get_color()) == (RED, WHITE)
        assert b.change_label("y").label.get_color() == RED


def test_brace_text_takes_its_direction_where_brace_label_does(boxes) -> None:
    from palladion.theme.constants import LEFT

    s = Square()
    for made in (BraceLabel, BraceText):
        b, named = made(s, "x", LEFT), made(s, "x", brace_direction=LEFT)
        assert b.brace.get_right()[0] < s.get_left()[0] and b.label.get_right()[0] < b.brace.get_left()[0]
        assert np.allclose(b.label.get_center(), named.label.get_center())
        assert type(b.label) is (MathTex if made is BraceLabel else Text)
    as_manim = BraceText(s, "x", MathTex)  # Manim's third argument, the label's constructor
    assert type(as_manim.label) is MathTex and as_manim.brace.get_top()[1] < s.get_bottom()[1]
    assert type(BraceText(s, "x", MathTex, brace_direction=LEFT).label) is MathTex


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


def test_an_authors_explicit_key_is_passed_once_and_wins(boxes) -> None:
    assert Matrix([["a"]], element_to_mobject_config={"key": "a"}, key="m").get_entries()[0].key == "a"
    b = BraceLabel(Square(), "x", key="B")
    b.change_label("y", key="mine")
    assert b.label.key == "mine"


def test_add_background_to_entries_refused_by_one_entry_leaves_every_entry_as_it_was(boxes) -> None:
    """The entry refused is a typeset whose ink is one node (the kernel's own refusal of a
    background, `Typeset.add_background_rectangle`): the square before it loses its
    rectangle again."""
    from palladion.core import Text as CoreText
    from palladion.core import TextStyle
    from palladion.mobject import Typeset

    m = MobjectMatrix([[Square(), Typeset(CoreText("b", style=TextStyle(font_size=48 / 72)))]])
    a, b = m.get_entries()
    with pytest.raises(NotImplementedError, match="add_background_rectangle"):
        m.add_background_to_entries()
    assert (list(a._submobjects), list(b._submobjects)) == ([], [])
    assert not hasattr(a, "background_rectangle") and not hasattr(b, "background_rectangle")


def test_a_refused_shift_brace_keeps_the_brace_it_had(fake) -> None:
    from palladion.theme import ORIGIN, PI

    s = Square()
    b = BraceLabel(s, "O")
    brace = b.brace
    b.label[0][0].rotate(PI / 4, about_point=ORIGIN)
    with pytest.raises(NotImplementedError, match="not by a quarter turn"):
        b.shift_brace(s.copy().shift(3 * RIGHT))
    assert b.brace is brace and b.brace in b.submobjects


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


@pytest.mark.parametrize("move", [None, 3 * RIGHT, 2.0])
def test_an_empty_entry_counts_in_the_bracket_height_as_manims_length_over_dim_counts_it(boxes, move) -> None:
    """Manim's `length_over_dim` counts a mobject with no points and no members as 0, so
    the brackets of `[[VMobject()], [Square(0.1)]]` span from 0 to the square: 1.3 high
    (with the bracket's growth), owned or not."""
    def entries():
        return [[VMobject()], [Square(0.1)]]

    ref = MobjectMatrix(entries())
    cells = entries()
    w = InWorld(*[m for row in cells for m in row])
    if isinstance(move, float):
        w.scale(move)
    elif move is not None:
        w.shift(move)
    m = MobjectMatrix(cells)
    scale = 1.0 if move is None or not isinstance(move, float) else move
    assert ref.get_brackets()[0].height == pytest.approx(1.3)
    for got, want in zip(m.get_brackets(), ref.get_brackets(), strict=True):
        assert got.height == pytest.approx(scale * want.height, abs=1e-9)


def _brace_label_with_a_group():
    return BraceLabel(Square(), "x", label_constructor=lambda *a, **kw: VGroup(Square(0.5)))


@pytest.mark.parametrize("make", ["matrix", "brace label", "brace label, change_label", "brace label, shift_brace"])
def test_under_an_identity_owner_every_accessor_is_the_unowned_ones_exactly(boxes, make) -> None:
    def build():
        if make == "matrix":
            return MobjectMatrix([[Square(0.5), Circle(radius=0.3)], [Circle(radius=0.2), Square(0.8)]])
        return BraceLabel(Square(), "x")

    ref, got = build(), build()
    InWorld(got)
    for o in (ref, got):
        if make.endswith("change_label"):
            o.change_label("yy")
        elif make.endswith("shift_brace"):
            o.shift_brace(Circle(radius=2))
    if make == "matrix":
        pairs = zip([*got.get_brackets(), *got.get_rows(), *got.get_columns(), got],
                    [*ref.get_brackets(), *ref.get_rows(), *ref.get_columns(), ref], strict=True)
    else:
        pairs = [(got.brace, ref.brace), (got, ref)]
        np.testing.assert_array_equal(OW.box(got.label), OW.box(ref.label))
    for g, r in pairs:
        np.testing.assert_array_equal(g.get_all_points(), r.get_all_points())


def test_a_label_the_author_builds_as_a_group_stays_where_change_label_puts_it(boxes) -> None:
    """`add_as_drawn`: a collection label (no node of its own) is added where it was drawn,
    so under a shifted owner it stays at the owner's x."""
    b = _brace_label_with_a_group()
    InWorld(b).shift(3 * RIGHT)
    b.change_label("x")
    assert b.label.get_center()[0] == pytest.approx(3.0, abs=1e-9)
    assert b.label in b.submobjects


def test_a_brace_label_under_a_scaled_lifted_owner_against_manims_change_label() -> None:
    """The frame rule's figures against Manim's (golden "BraceLabel scaled and lifted,
    change_label", same boxes): Manim's `change_label` after `b.scale(2)` makes the new
    label at the default size (0.3223 high, centre y -2.0328) the unscaled buff from the
    scaled brace's tip; under a scaled owner the label is made in the owner's frame, so it
    is drawn twice the size, twice the buff from the tip (0.6446 high, centre y -2.4439).
    Unowned, the same calls give Manim's figures (the golden). Named in `brace_label.py`."""
    case = next(c for c in GB.golden("v6_matrices") if c["name"] == "BraceLabel scaled and lifted, change_label")
    manim = case["results"][-1]["shape"]["list"][0]
    with using_measure_provider(GB.GoldenBoxes(case)):
        b = BraceLabel(Square(), "x")
        InWorld(b).scale(2).shift((0.5, -0.25, 2.0))
        b.change_label("y")
        height, centre, top, tip = b.label.height, b.label.get_center(), b.label.get_top(), b.brace.get_tip()
    assert GB.decode(manim["height"])[0] == pytest.approx(0.3223, abs=1e-4)
    assert GB.decode(manim["center"])[1] == pytest.approx(-2.0328, abs=1e-4)
    assert height == pytest.approx(2 * GB.decode(manim["height"])[0], abs=1e-9)
    assert top[1] == pytest.approx(tip[1] - 2 * 0.25, abs=1e-9)
    np.testing.assert_allclose(centre, [0.5, -2.4439, 2.0], rtol=0, atol=1e-4)


def test_an_entry_of_members_without_ink_counts_in_the_frame_as_the_kernel_counts_it(fakes) -> None:
    """An owner entry whose members draw nothing (a declared `MathTex(r"\\quad")`) counts
    as the kernel's own read counts it on the scene path, so under `InWorld(...).scale(2)`
    the brackets are the unowned ones twice over (1.3 high unowned)."""
    from palladion.tex.structure import Item, Structure, SyntaxNode

    src = r"\quad"
    quad = Structure((Item(source=(0, len(src)), node=1, ink=None, origin=(0.0, 0.0), glyph=None, font="Fake"),),
                     (SyntaxNode(None, 0, len(src), "ScopeRoot"), SyntaxNode(0, 0, len(src), "Char")))

    def entries():
        e = MathTex(src)
        assert e.submobjects  # declared: its member draws nothing
        return [[e], [Square(0.1)]]

    with using_measure_provider(fakes({src: quad})):
        ref = MobjectMatrix(entries())
        cells = entries()
        InWorld(*[m for row in cells for m in row]).scale(2)
        m = MobjectMatrix(cells)
        assert ref.get_brackets()[0].height == pytest.approx(1.3)
        for got, want in zip(m.get_brackets(), ref.get_brackets(), strict=True):
            assert got.height == pytest.approx(2 * want.height, abs=1e-9)


def test_constructors_whose_positional_parameter_is_named_key_are_called_as_manims(boxes) -> None:
    """`key_for` binds the call it is for, positional arguments included: a converter or a
    label constructor that takes `key` positionally gets the item there and no key."""
    icons = {1: Square(0.5), 2: Circle(radius=0.3)}
    m = MobjectMatrix([[1, 2]], element_to_mobject=lambda key: icons[key], key="m")
    assert list(m.get_entries()) == [icons[1], icons[2]] and icons[1].key is None
    parts = []

    def label(first, key, **kw):
        parts.append((first, key, sorted(kw)))
        return VGroup(Square(0.25))

    b = BraceLabel(Square(), ["x", "y"], label_constructor=label, key="b")
    b.change_label("u", "v")
    assert parts == [("x", "y", ["font_size"]), ("u", "v", [])] and b.label.key is None


def test_a_refused_change_label_leaves_the_label_it_had(boxes) -> None:
    def label(text, **kw):
        if text == "bad":
            raise ValueError("refused")
        return MathTex(text, **kw)

    b = BraceLabel(Square(), "x", label_constructor=label, key="b")
    old = b.label
    with pytest.raises(ValueError, match="refused"):
        b.change_label("bad")
    assert b.label is old and old in b.submobjects
    b.change_label("y")
    assert old not in b.submobjects and b.label.key == "b.label.2"


def test_a_matrix_put_under_its_entries_owner_with_add_as_drawn_keeps_its_brackets(boxes) -> None:
    """What the docstring names: a matrix of an entry drawn in a shifted `InWorld`, put
    under that owner with `add_as_drawn`, keeps both brackets where they were drawn and
    the entry where the owner draws it (a plain `w.add(m)` would move the brackets by the
    owner's shift)."""
    from palladion.mobject.membership import add_as_drawn

    c = Circle(radius=0.3)
    w = InWorld(c).shift(3 * RIGHT)
    m = MobjectMatrix([[c]])
    before = [br.get_center().copy() for br in m.get_brackets()]
    add_as_drawn(w, m)
    for br, at in zip(m.get_brackets(), before, strict=True):
        np.testing.assert_allclose(br.get_center(), at, rtol=0, atol=1e-9)
    assert c.get_center()[0] == pytest.approx(3.0, abs=1e-9)


@pytest.mark.parametrize("taken", [lambda b: b.label, lambda b: b.label[0]], ids=["the label", "a part of it"])
def test_a_label_the_timeline_took_is_not_replaced(fake, taken) -> None:
    """`change_label` would take the old label off the screen it is animated on: refused
    before a new label is made, naming what the timeline took."""
    from palladion.timeline import Sequential
    from palladion.timeline.animation import Animation

    b = BraceLabel(Square(), "x", key="b")
    old, n = b.label, len(b.submobjects)
    s = Scene(fps=30)
    s.add(b)
    s.timeline = Sequential(Animation(taken(b)))
    brace, at = b.brace, old.get_center().copy()
    for edit in (lambda: b.change_label("y"), lambda: b.change_brace_label(Square().shift(3 * RIGHT), "y")):
        with pytest.raises(ValueError, match="change_label replaces the label.*timeline has taken"):
            edit()
    assert b.label is old and len(b.submobjects) == n and b.brace is brace
    np.testing.assert_allclose(old.get_center(), at, atol=1e-12)
    s.to_wire()


@pytest.mark.parametrize("call", [lambda v: v.change_label("y"), lambda v: v.shift_brace(Circle()),
                                  lambda v: v.change_brace_label(Circle(), "y")],
                         ids=["change_label", "shift_brace", "change_brace_label"])
def test_a_brace_labels_change_through_a_view_is_refused_naming_the_rewrite(boxes, call) -> None:
    """A new label or a brace measured for a label is a change of members, which no view
    records as a value of progress: refused at the call, naming the rewrite."""
    b = BraceLabel(Square(), "x")
    brace, label = b.brace, b.label
    for view in (b.animate, b.live):
        with pytest.raises(TypeError, match=r"through a view of .*record no edit, and `\.animate` records no "
                                            r".*: (change|shift) it before the timeline names the brace label"):
            call(view)
    assert (b.brace, b.label) == (brace, label) and b.submobjects == [brace, label]


def test_a_matrixs_backgrounds_through_a_view_are_refused_naming_the_rewrite(boxes) -> None:
    m = Matrix([["a", "b"]])
    with pytest.raises(TypeError, match=r"`add_background_to_entries` through .*`BackgroundRectangle\(entry\)`"):
        m.animate.add_background_to_entries()
    assert all("background_rectangle" not in e.__dict__ for e in m.get_entries())
