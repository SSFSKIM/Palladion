"""Tables as collections (C3 AD2, AD5, Z4; V6 M3): an entry is in its row and its column at
once, an edit through either is the entry's own in scene coordinates, a table whose rows
appear one at a time keeps every slot from the start, and what a table makes is keyed
from its key. Placement against Manim is `test_table_goldens.py`."""

from __future__ import annotations

import importlib.util
import itertools as it
from pathlib import Path

import numpy as np
import pytest

from palladion import expr as X
from palladion.animation import FadeIn
from palladion.core import Node
from palladion.geometry import Rectangle, Square
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import InWorld, RecordedBoxes, VGroup, using_measure_provider
from palladion.table import MathTable, MobjectTable, Table
from palladion.text import Text
from palladion.text.tests.conftest import tool  # noqa: F401
from palladion.tex import MathTex
from palladion.theme.colors import BLUE, RED
from palladion.theme.constants import RIGHT, UP
from palladion.timeline import Scene, Sequential

_spec = importlib.util.spec_from_file_location("v6_owners", Path(__file__).resolve().parents[2] / "tex" / "tests" /
                                               "owners.py")
OW = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(OW)
_gspec = importlib.util.spec_from_file_location("v6_golden_boxes", Path(__file__).resolve().parents[2] / "tex" /
                                                "tests" / "golden_boxes.py")
GB = importlib.util.module_from_spec(_gspec)
_gspec.loader.exec_module(GB)
_cspec = importlib.util.spec_from_file_location("v6_tex_conftest", Path(__file__).resolve().parents[2] / "tex" /
                                                "tests" / "conftest.py")
TC = importlib.util.module_from_spec(_cspec)  # the tex tests' fake structures, for an equation's glyphs
_cspec.loader.exec_module(TC)


@pytest.fixture(autouse=True)
def boxes():
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))) as provider:
        yield provider


def test_an_entry_is_in_its_row_and_its_column_and_an_edit_through_either_is_its_own() -> None:
    t = Table([["a", "b", "c"], ["d", "e", "f"]], row_labels=[Text("R1"), Text("R2")],
              col_labels=[Text("C1"), Text("C2"), Text("C3")])
    t.shift(2 * RIGHT)
    rows, columns = t.get_rows(), t.get_columns()
    e = t.get_entries_without_labels((2, 3))
    assert rows[2][3] is e and columns[3][2] is e and t.get_entries((3, 4)) is e
    label = t.get_row_labels()[1]
    assert rows[2][0] is label and columns[0][2] is label
    before, col_before = e.get_center(), columns[3].get_center()
    rows[2].shift(UP)  # through the row: the column holding the entry sees it moved
    np.testing.assert_allclose(columns[3][2].get_center(), before + UP, atol=1e-12)
    # e stays the column's lowest member (rows are more than 1 apart): its bottom rose by 1
    columns[3].scale(2)  # through the column, about the column's centre in scene coordinates
    np.testing.assert_allclose(columns[3].get_center(), col_before + UP / 2, atol=1e-12)
    assert e.width == pytest.approx(2 * t.get_entries_without_labels((1, 1)).width)


def test_a_table_keys_what_it_makes_and_keeps_the_authors_keys() -> None:
    t = Table([["a", "b"], ["c", "d"]], col_labels=[Text("x", key="cx"), Text("y")], include_outer_lines=True,
              key="t")
    assert [m.key for m in t.get_entries_without_labels()] == ["t.entry.1.1", "t.entry.1.2", "t.entry.2.1",
                                                              "t.entry.2.2"]
    assert [m.key for m in t.get_col_labels()] == ["cx", None]
    assert [m.key for m in t.get_horizontal_lines()] == [f"t.horizontal_line.{n}" for n in range(4)]
    assert [m.key for m in t.get_vertical_lines()] == [f"t.vertical_line.{n}" for n in range(3)]
    t.add_highlighted_cell((2, 1)).add_highlighted_cell((2, 1))
    assert [m.key for m in t.submobjects[:2]] == ["t.highlight.2.1.2", "t.highlight.2.1"]
    assert t.get_entries((2, 1)).background_rectangle is t.submobjects[0]
    assert t.get_cell((1, 1)).key is None and t.get_highlighted_cell((1, 1)).key is None
    plain = Table([["a"]])
    assert plain.get_entries()[0].key is None
    squares = [[Square(key="mine"), Square()]]
    assert [m.key for m in MobjectTable(squares, key="m").get_entries()] == ["mine", None]


def test_an_authors_explicit_key_is_passed_once_and_wins() -> None:
    """An author's `key` in the converter's config or `add_highlighted_cell`'s keywords is
    the made piece's, in place of the one the table would derive."""
    t = MathTable([["a"]], element_to_mobject_config={"key": "a"}, key="t")
    assert t.get_entries()[0].key == "a"
    assert MathTable([["a"]], element_to_mobject_config={"key": "a"}).get_entries()[0].key == "a"
    m = MobjectTable([[Square()]], key="m").add_highlighted_cell((1, 1), key="h")
    assert m.submobjects[0].key == "h" and m.get_entries((1, 1)).background_rectangle is m.submobjects[0]
    assert MobjectTable([[Square()]]).add_highlighted_cell((1, 1), key="h").submobjects[0].key == "h"


def _whole(text: str):
    """A typeset whose ink is one node, as no SDK class is since `Text`'s letters are members."""
    from palladion.core import Text as CoreText
    from palladion.core import TextStyle
    from palladion.mobject import Typeset

    return Typeset(CoreText(text, style=TextStyle(font_size=48 / 72)))


def test_add_background_to_entries_refused_by_one_entry_leaves_every_entry_as_it_was() -> None:
    """The kernel's refusal of one entry is raised unchanged, and the entries before it
    lose the rectangle they were given: no member, no `background_rectangle`. The entry
    refused is a typeset whose ink is one node (`_whole`: the kernel refuses a background
    behind it, `Typeset.add_background_rectangle`)."""
    t = MobjectTable([[Square(), _whole("b")]])
    a, b = t.get_entries()
    before = [list(e._submobjects) for e in (a, b)]
    with pytest.raises(NotImplementedError, match="add_background_rectangle"):
        t.add_background_to_entries()
    assert [list(e._submobjects) for e in (a, b)] == before
    assert not hasattr(a, "background_rectangle") and not hasattr(b, "background_rectangle")
    kept = MobjectTable([[Square(), _whole("b")]])
    first = kept.get_entries()[0]
    rect = first.add_background_rectangle().background_rectangle
    with pytest.raises(NotImplementedError):
        kept.add_background_to_entries()
    assert first.background_rectangle is rect and list(first._submobjects) == [rect]


def test_a_refused_scale_leaves_the_buffers_as_they_were() -> None:
    from palladion.theme import ORIGIN, PI

    with using_measure_provider(TC.FakeStructures()):
        t = MathTable([["O"]])
        width = t.get_cell((1, 1)).width
        glyph = t.get_entries()[0][0][0]
        glyph.rotate(PI / 4, about_point=ORIGIN)
        with pytest.raises(NotImplementedError, match="not by a quarter turn"):
            t.scale(2)  # the default pivot reads the turned glyph
        assert (t.h_buff, t.v_buff) == (1.3, 0.8)
        glyph.rotate(-PI / 4, about_point=ORIGIN)
        assert t.get_cell((1, 1)).width == pytest.approx(width, abs=1e-9)


def test_a_converter_is_given_the_entry_key_only_when_it_takes_one() -> None:
    """D: keys are given at construction or not at all. A converter whose signature takes
    `key` (by name or `**kwargs`) is passed the entry's derived key, so what it makes keys
    its own pieces from it; any other is called as Manim calls it and what it returns
    stays as it is: a collection, an author's subclass taking only the source, an existing
    mobject a converter returns, an author's mobject passed through."""
    from palladion.geometry import Vector
    from palladion.mobject import VGroup
    from palladion.tex import MathTex

    vectors = Table([[RIGHT]], element_to_mobject=Vector, key="t")
    v = vectors.get_entries()[0]
    assert (v.key, v.tip.key) == ("t.entry.1.1", "t.entry.1.1.tip")

    class Plain(MathTex):
        def __init__(self, source):
            super().__init__(source)

    t = MobjectTable([[Square()]], element_to_mobject=VGroup, key="t")
    assert isinstance(t.get_entries()[0], VGroup) and t.get_entries()[0].key is None
    assert Table([["a", "b"]], element_to_mobject=Plain, key="p").get_entries()[1].key is None
    q = Square()
    assert Table([["a"]], element_to_mobject=lambda _: q, key="r").get_entries()[0] is q and q.key is None
    MobjectTable([[q]], key="a")
    MobjectTable([[q]], key="b")
    assert q.key is None
    assert MobjectTable([[q]], element_to_mobject=lambda m, **kw: m, key="c").get_entries()[0] is q
    assert q.key is None


def test_style_keywords_are_the_kernels_own_setters() -> None:
    t = Table([["a"]], background_stroke_opacity=0.25, color="#FF0000", z_index=2)
    assert t.z_index == 2
    with pytest.raises(TypeError):
        Table([["a"]], not_a_style=1)


def _copies():
    from palladion.mobject import VGroup

    t = Table([["a", "b"]], key="T")
    return t, t.copy(), VGroup(t).copy()[0]


def test_a_copy_of_a_keyed_table_is_unkeyed_alone_and_inside_a_copied_group() -> None:
    """The kernel calls `KeyedGroup._copied` on every copy (`copying.copy_handle`)."""
    t, alone, grouped = _copies()
    assert (t.key, alone.key, grouped.key) == ("T", None, None)
    alone.add_highlighted_cell((1, 1))
    assert alone.submobjects[0].key is None


def test_a_keyed_table_and_its_copies_build_together(pld_ir) -> None:
    t, alone, grouped = _copies()
    for table in (t, alone, grouped):
        table.add_highlighted_cell((1, 1))
    s = Scene(fps=30)
    s.add(t, alone, grouped)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


def test_create_draws_lines_entries_labels_and_then_the_cells_under_them(tool) -> None:  # noqa: F811
    t = Table([["a", "b"], ["c", ""]], row_labels=[Text("x"), Text("y")], add_background_rectangles_to_entries=True)
    t.add_highlighted_cell((1, 2))
    cell = t.submobjects[0]
    s = Scene(fps=10)
    s.play(t.create(run_time=2))
    plays = s._plays[0].animations
    assert [type(p).__name__ for p in plays] == ["Create", "Create", "Write", "FadeIn"]
    assert [p.mobjects[0] for p in plays[1:]] == [t.elements_without_labels, plays[2].mobjects[0], cell]
    assert list(plays[2].mobjects[0]) == list(t.row_labels) and [m.z_index for m in (cell, *t.elements)] == [0, 2, 2, 2, 2, 2, 2]
    assert len(s.to_wire()) and sum(p.run_time for p in plays) == 8
    bare = Table([["a"]])
    assert len(bare.create(lag_ratio=0, line_animation=FadeIn).animations) == 1 and bare.elements[0].z_index == 0


def _rows_one_at_a_time(table) -> Scene:
    s = Scene(fps=30)
    s.add(*table.get_horizontal_lines(), *table.get_vertical_lines())
    rows = table.get_rows()
    s.timeline = Sequential(FadeIn(rows[0], run_time=1, key="row0"),
                            *(FadeIn(r, run_time=1, key=f"row{k}").at(2.0 * k) for k, r in enumerate(rows[1:], start=1)))
    return s


def test_rows_introduced_at_cues_keep_every_slot_from_the_start(monkeypatch) -> None:
    """AD5: presence is per node. Each entry is hidden until its introduction (one
    presence step each; when it falls is read off the built timeline in the next test),
    the lines are on screen from the start, and no entry is placed again: every slot is
    the one the table had when it was made."""
    t = MathTable([["a", "b"], ["c", "d"], ["e", "f"]], include_outer_lines=True, key="t")
    slots = {e.key: e.get_center().copy() for e in t.get_entries()}
    steps: dict[str, list] = {}
    tween = Node.tween

    def record(node, prop, **kw):
        if prop == "visible":
            steps.setdefault(node.key, []).append(kw["to"])
        return tween(node, prop, **kw)

    monkeypatch.setattr(Node, "tween", record)
    _rows_one_at_a_time(t).to_wire()
    assert steps.keys() == {f"t.entry.{i}.{j}" for i in (1, 2, 3) for j in (1, 2)}  # lines: none
    assert all(len(v) == 1 and v[0] for v in steps.values())  # one step each, to present
    for e in t.get_entries():
        np.testing.assert_array_equal(e.get_center(), slots[e.key])
    rows = t.get_rows()
    assert [r.get_center()[1] for r in rows] == sorted((r.get_center()[1] for r in rows), reverse=True)


def test_rows_introduced_at_cues_on_the_built_timeline(pld_ir) -> None:
    """The same on what `pld-ir` builds and evaluates: before the second row's cue only
    the lines and the top row are drawn; after it the second row too, each entry drawn
    in the slot it had from the start, and nothing already drawn drawn anywhere else."""
    cells = [[Square(0.5, key=f"s{i}{j}") for j in range(2)] for i in range(2)]
    t = MobjectTable(cells, include_outer_lines=True, key="t")
    top, second = {"s00", "s01"}, {"s10", "s11"}
    assert cells[0][0].get_center()[1] > cells[1][0].get_center()[1]  # row 0 is the top row
    p = pld_ir.build(_rows_one_at_a_time(t))
    assert p.returncode == 0, p.stderr
    lines = {f"t.horizontal_line.{n}" for n in range(3)} | {f"t.vertical_line.{n}" for n in range(3)}
    at = {k: pld_ir.draws(k) for k in (0, 15, 30, 59, 61, 75, 90)}
    assert at[0].keys() == lines  # the top row fades in from opacity 0
    assert at[15].keys() == at[30].keys() == at[59].keys() == lines | top
    assert at[61].keys() == at[75].keys() == at[90].keys() == lines | top | second
    for a, b in it.combinations(at, 2):
        for key in at[a].keys() & at[b].keys():
            assert at[a][key] == at[b][key], f"{key} is drawn differently at frames {a} and {b}"


def _squares() -> MobjectTable:
    return MobjectTable([[Square(1.0), Square(0.5)], [Square(0.7), Square(1.2)]], include_outer_lines=True,
                        key="t")


@pytest.mark.parametrize("place", OW.PLACEMENTS)
def test_cells_and_lines_are_where_manims_are_relative_to_the_entries_under_any_placement(place) -> None:
    """Z4: an accessor builds from the members in the frame they share, so under an owner a
    cell, a highlighted cell and the lines are the unowned table's, mapped by the owner."""
    ref, t = _squares(), _squares()
    affine = OW.PLACEMENTS[place](t, t.get_entries()[0])
    for pos in ((1, 1), (2, 2), (1, 2)):
        OW.assert_mapped(t.get_cell(pos), ref.get_cell(pos), affine, f"cell {pos}")
        OW.assert_mapped(t.get_highlighted_cell(pos), ref.get_highlighted_cell(pos), affine, f"highlight {pos}")
    for got, want in zip([*t.get_horizontal_lines(), *t.get_vertical_lines()],
                         [*ref.get_horizontal_lines(), *ref.get_vertical_lines()], strict=True):
        OW.assert_mapped(got, want, affine, "line")


@pytest.mark.parametrize("place", OW.PLACEMENTS)
def test_an_added_highlight_draws_where_the_detached_one_reads(place) -> None:
    ref, t = _squares(), _squares()
    affine = OW.PLACEMENTS[place](t, t.get_entries()[0])
    detached = t.get_highlighted_cell((2, 1))
    t.add_highlighted_cell((2, 1))
    ref.add_highlighted_cell((2, 1))
    np.testing.assert_allclose(t.submobjects[0].get_all_points(), detached.get_all_points(), rtol=0, atol=1e-9)
    OW.assert_mapped(t.submobjects[0], ref.submobjects[0], affine)


def _manim_points(result) -> np.ndarray:
    """The points of every mobject in a golden result's record, in record order."""
    return np.concatenate([GB.decode(m["points"]) for m in result["shape"]["list"] if "points" in m])


def _accessors(t) -> list:
    return [t.get_cell((1, 1)), t.get_cell((2, 2)), t.get_highlighted_cell((1, 1)), t.get_horizontal_lines(),
            t.get_vertical_lines()]


def test_under_a_scaled_lifted_owner_the_accessors_are_manims_in_the_plane_and_lie_in_the_tables() -> None:
    """The frame rule against Manim: `InWorld(t).scale(2).shift(...)` gives, in x and y,
    what Manim's `t.scale(2).shift(...)` gives (golden "Table scaled and lifted", whose
    unowned run equals Manim's in z too, z = 0 for a cell): `Table.scale` scales the
    buffs, so a cell is 4.6 wide either way. In z each accessor lies in the table's plane
    (z = 2), where Manim builds a cell at z = 0 (the one named difference)."""
    case = next(c for c in GB.golden("v6_tables") if c["name"] == "Table scaled and lifted")
    t = _squares()
    InWorld(t).scale(2).shift((0.5, -0.25, 2.0))
    got = [np.asarray(m.get_all_points(), dtype=float) for m in _accessors(t)]
    want = [_manim_points(r) for r in case["results"][2:7]]
    for name, g, w in zip(["cell (1, 1)", "cell (2, 2)", "highlight (1, 1)", "horizontal lines",
                           "vertical lines"], got, want, strict=True):
        np.testing.assert_allclose(g[:, :2], w[:, :2], rtol=0, atol=1e-9, err_msg=name)
        np.testing.assert_allclose(g[:, 2], 2.0, rtol=0, atol=1e-9, err_msg=name)
    assert np.ptp(want[0][:, 0]) == pytest.approx(4.6) and not want[0][:, 2].any()  # Manim's cell: z = 0
    t.add_highlighted_cell((1, 1))
    added = np.asarray(t.submobjects[0].get_all_points(), dtype=float)
    np.testing.assert_allclose(added[:, :2], want[2][:, :2], rtol=0, atol=1e-9)
    np.testing.assert_allclose(added[:, 2], 2.0, rtol=0, atol=1e-9)


def test_a_table_shifted_by_an_expression_answers_get_cell() -> None:
    """Unowned, an accessor reads only the coordinates it uses: x and y stay numbers when
    the table's z is an expression."""
    z = X.time()
    ref, t = _squares(), _squares()
    t.shift([0, 0, z])
    for pos in ((1, 1), (2, 2)):
        got, want = np.asarray(t.get_cell(pos).get_all_points()), ref.get_cell(pos).get_all_points()
        np.testing.assert_array_equal(got[:, :2].astype(float), want[:, :2])


@pytest.mark.parametrize("make", ["table", "highlighted"])
def test_under_an_identity_owner_every_accessor_is_the_unowned_ones_exactly(make) -> None:
    ref, t = _squares(), _squares()
    InWorld(t)
    if make == "highlighted":
        ref.add_highlighted_cell((2, 1))
        t.add_highlighted_cell((2, 1))
    for got, want in zip([*_accessors(t), *t.get_rows(), *t.get_columns(), t],
                         [*_accessors(ref), *ref.get_rows(), *ref.get_columns(), ref], strict=True):
        np.testing.assert_array_equal(got.get_all_points(), want.get_all_points())


def test_add_highlighted_cell_goes_through_get_highlighted_cell_and_get_cell_as_manims_does() -> None:
    """Manim's chain: `add_highlighted_cell` calls `get_highlighted_cell`, which calls
    `get_cell`, so an author's override of either is what is drawn."""
    class Narrow(MobjectTable):
        def get_cell(self, pos=(1, 1), **kwargs):
            return super().get_cell(pos, **kwargs).stretch(0.5, 0)

    ref, t = _squares(), Narrow([[Square(1.0), Square(0.5)], [Square(0.7), Square(1.2)]], include_outer_lines=True)
    assert t.get_highlighted_cell((1, 1)).width == pytest.approx(ref.get_highlighted_cell((1, 1)).width / 2)
    t.add_highlighted_cell((1, 1))
    assert t.submobjects[0].width == pytest.approx(ref.get_highlighted_cell((1, 1)).width / 2)

    class Own(MobjectTable):
        def get_highlighted_cell(self, pos=(1, 1), color=None):
            return super().get_highlighted_cell(pos).set_fill(opacity=0.5)

    own = Own([[Square()]], key="o").add_highlighted_cell()
    assert own.submobjects[0].key is None  # an override that takes no key is called as Manim calls it


def test_a_table_of_entries_already_under_an_owner_is_refused_naming_the_rewrite() -> None:
    cells = [[Square(1.0), Square(0.5)]]
    InWorld(*cells[0]).scale(2)
    with pytest.raises(ValueError, match=r"owner\.add\(table\)"):
        MobjectTable(cells)


def test_a_highlight_added_to_a_table_inside_an_equation_draws_where_the_detached_one_reads() -> None:
    """`add_as_drawn` through an owner that keeps its members placed (an equation): the
    equation converts the cell itself, and it reads where `get_highlighted_cell` says."""
    eq, t = MathTex("a"), MobjectTable([[Square(1)]])
    eq.add(t).shift(3 * RIGHT)
    detached = t.get_highlighted_cell()
    t.add_highlighted_cell()
    np.testing.assert_allclose(t.submobjects[0].get_all_points(), detached.get_all_points(), rtol=0, atol=1e-9)


def test_a_small_uniform_scale_is_a_frame_and_only_a_flattening_owner_is_refused() -> None:
    """`_affine_of`'s criterion is relative to the transform's own scale: `scale(1e-5)` is
    invertible, so the table's accessors are the unowned ones mapped by it; an owner
    that flattens the plane has no inverse and is refused."""
    ref, t = _squares(), _squares()
    affine = OW.small_inworld(t, t.get_entries()[0])
    OW.assert_mapped(t.get_cell((1, 1)), ref.get_cell((1, 1)), affine, "cell")
    flat = _squares()
    InWorld(flat).stretch(1e-14, 1)  # the kernel refuses a scale by 0 itself; this one flattens in all but name
    with pytest.raises(ValueError, match="flattens"):
        flat.get_cell((1, 1))


def test_a_converter_whose_positional_parameter_is_named_key_is_called_as_manims() -> None:
    """`key_for` binds the call it is for: a converter whose one positional parameter is
    named `key` is given the item there, and no entry key."""
    icons = {"a": Square(0.5), "b": Square(0.7)}
    t = Table([["a", "b"]], element_to_mobject=lambda key: icons[key], key="t")
    assert list(t.get_entries()) == [icons["a"], icons["b"]] and icons["a"].key is None


def test_add_highlighted_cell_forwards_the_colour_as_manims_does() -> None:
    """An override of `get_highlighted_cell` that maps its own colour names is reached with
    the name: the default converts at the point of use."""
    from palladion.theme.colors import RED

    class Named(MobjectTable):
        def get_highlighted_cell(self, pos=(1, 1), color="warning", **kwargs):
            return super().get_highlighted_cell(pos, color={"warning": RED}.get(color, color), **kwargs)

    t = Named([[Square()]]).add_highlighted_cell((1, 1), color="warning")
    assert t.submobjects[0].get_fill_color() == RED


def test_a_table_handed_whole_to_a_scaling_owner_stays_consistent() -> None:
    """What the refusal names, `owner.add(table)`: the whole table is mapped by the owner,
    so its entries, its lines and a cell made afterwards are the unowned table's mapped."""
    ref, t = _squares(), _squares()
    w = InWorld(Square()).scale(2).shift(3 * RIGHT)
    w.add(t)
    affine = OW._owner_affine(t.get_entries()[0])
    for got, want in zip([*t.get_entries(), *t.get_horizontal_lines(), *t.get_vertical_lines(), t.get_cell((2, 1))],
                         [*ref.get_entries(), *ref.get_horizontal_lines(), *ref.get_vertical_lines(),
                          ref.get_cell((2, 1))], strict=True):
        OW.assert_mapped(got, want, affine)


@pytest.mark.parametrize("chain", [lambda t: t.animate.set_row_colors(RED, BLUE),
                                   lambda t: t.animate.set_column_colors(RED, BLUE),
                                   lambda t: t.animate.scale(2, True)],
                         ids=["row colours", "column colours", "scale"])
def test_a_labelled_table_with_an_empty_corner_is_coloured_and_scaled_on_the_timeline(chain) -> None:
    """The corner of a table with both labels and no `top_left_entry` is in the first row
    and column, as Manim's dummy is, and never on screen: the row and column colours
    pass it by, on the table and on the timeline. `scale` takes the vector handle's
    positional stroke flag, as a view passes it."""
    t = MathTable([["a", "b"], ["c", "d"]], row_labels=[MathTex("r"), MathTex("s")],
                  col_labels=[MathTex("p"), MathTex("q")])
    assert len(t.get_rows()[0]) == 3 and len(t.get_columns()[0]) == 3  # Manim's indices
    buffs = (t.h_buff, t.v_buff)
    s = Scene(fps=30)
    s.add(t)
    s.timeline = Sequential(chain(t))
    s.to_wire()
    assert (t.h_buff, t.v_buff) == buffs  # a view's scale is not the table's


def test_row_colours_colour_a_row_as_one_group(monkeypatch) -> None:
    """A row is coloured through its family, as `get_rows()[i].set_color` does: a cell's
    own `set_color` is not what is called, with or without an empty corner, and a corner
    an author passed is coloured like any entry."""
    class First(VGroup):
        def set_color(self, color, *args, **kwargs):
            self[0].set_color(color)
            return self

    cell = First(Square(0.5), Square(0.5))
    t = MobjectTable([[cell, Square(0.5)]], row_labels=[Square(0.3)], col_labels=[Square(0.3), Square(0.3)])
    t.set_row_colors(RED, BLUE)
    assert [m.get_color() for m in cell] == [t.get_rows()[1][0].get_color()] * 2
    given = Square(0.2)
    u = MobjectTable([[Square(0.5)]], row_labels=[Square(0.3)], col_labels=[Square(0.3)], top_left_entry=given)
    u.set_column_colors(RED)
    assert given.get_color() == u.get_columns()[0][1].get_color() != Square().get_color()


@pytest.mark.parametrize("call", [lambda v: v.add_highlighted_cell((2, 2)), lambda v: v.add_background_to_entries()],
                         ids=["highlighted cell", "backgrounds"])
@pytest.mark.parametrize("view", ["animate", "live"])
def test_a_change_of_a_tables_members_through_a_view_is_refused_naming_the_rewrite(call, view) -> None:
    """A highlighted cell or the entries' backgrounds are new members, which no view
    records as a value of progress: refused at the call with the rewrite, nothing changed."""
    t = MathTable([["a", "b"], ["c", "d"]])
    before = list(t.submobjects)
    with pytest.raises(TypeError, match=r"through a view of .*record no edit, and `\.animate` records no change of "
                                        r"members .*(`get_highlighted_cell\(pos\)`|"
                                        r"`BackgroundRectangle\(entry, color='.*'\)`).*`FadeIn`$"):
        call(getattr(t, view))
    assert t.submobjects == before and not t._highlights
    assert all("background_rectangle" not in e.__dict__ for e in t.get_entries())


def test_the_first_row_of_a_table_with_an_empty_corner_animates() -> None:
    """The first row and column hold Manim's dummy corner, which draws nothing and holds
    nothing: an animation of the row itself records nothing for it (the kernel's rule)."""
    t = MathTable([["a", "b"], ["c", "d"]], row_labels=[MathTex("r"), MathTex("s")],
                  col_labels=[MathTex("p"), MathTex("q")])
    s = Scene(fps=30)
    s.add(t)
    s.timeline = Sequential(t.get_rows()[0].animate.set_color(RED), t.get_columns()[0].animate.shift(UP))
    s.to_wire()


def test_a_row_read_through_a_live_view_answers_as_the_rows_own_live_read() -> None:
    """`t.live.get_rows()[0]` is a group of live views; its box combines theirs, so its
    centre is an expression, as `t.get_rows()[0].live.get_center()` is."""
    t = MathTable([["a", "b"], ["c", "d"]])
    got, want = t.live.get_rows()[0].get_center(), t.get_rows()[0].live.get_center()
    assert _nodes_read(got) == _nodes_read(want) != _nodes_read(t.get_rows()[1].live.get_center())


def _nodes_read(v) -> set:
    """The nodes a vector of expressions reads, by identity."""
    out, stack = set(), list(v)
    while stack:
        e = stack.pop()
        if e.args:
            stack.extend(e.args)
        elif hasattr(e.owner, "node"):  # a read leaf: its owner is what it reads
            out.add(id(e.owner.node))
    return out


def test_ruling_a_table_does_not_snapshot_all_entries_for_each_divider(monkeypatch):
    """Count actual cell snapshots, not time: a line-by-line add makes
    building an n by n grid copy n² cell states O(n) times."""
    from palladion.mobject import membership

    copied = []
    original = membership._Undo.__init__

    def observe(self, collection, pieces):
        original(self, collection, pieces)
        copied.extend(id(h) for h, _ in self.handles if isinstance(h, Text))

    monkeypatch.setattr(membership._Undo, "__init__", observe)
    table = Table([["a", "b", "c", "d"]] * 6, include_outer_lines=True, key="t")
    cells = {id(entry) for entry in table.get_entries()}
    assert len(cells) == 24
    lines = [*table.get_horizontal_lines(), *table.get_vertical_lines()]
    assert len(lines) == 12
    assert [id(m) for m in table.submobjects[1:]] == [id(m) for m in lines]
    assert sum(k in cells for k in copied) <= 2 * len(cells)


@pytest.mark.parametrize("up", [0, 1, -1])
def test_even_rows_are_all_as_tall_as_the_tallest_of_the_table(up) -> None:
    def table(**more) -> MobjectTable:
        sizes = [[(1, .4), (.5, .4)], [(.6, 2.), (1, .7)], [(.4, .3), (.4, .3)]]
        return MobjectTable([[Rectangle(width=w, height=h) for w, h in row] for row in sizes],
                            arrange_in_grid_config={"cell_alignment": up * UP}, **more)

    assert np.ptp([table().get_cell((i, 1)).height for i in (1, 2, 3)]) > 1  # Manim's
    t = table(even_rows=True, include_outer_lines=True)
    lines = sorted(float(line.get_y()) for line in t.get_horizontal_lines())
    assert np.allclose(np.diff(lines), 2. + .8)
    assert np.allclose(t.get_center(), 0, atol=1e-9)
    t.scale(.5).shift(RIGHT)
    for i, j in ((1, 1), (2, 1), (3, 2)):
        cell, entry = t.get_cell((i, j)), t.get_entries((i, j))
        assert cell.height == pytest.approx(1.4)
        by = (cell.get_top() - entry.get_top())[1], (entry.get_bottom() - cell.get_bottom())[1]
        assert by[0] == pytest.approx(by[1] if up == 0 else .2 if up > 0 else 1.4 - .2 - entry.height)


def test_even_rows_leave_an_empty_corner_out_and_refuse_heights_of_the_authors() -> None:
    labels = dict(row_labels=[Square(.5), Square(.5)], col_labels=[Square(.5), Square(.5)])
    t = MobjectTable([[Square(1), Square(.3)], [Square(.3), Square(.3)]], even_rows=True, **labels)
    assert np.allclose(np.diff(sorted(float(line.get_y()) for line in t.get_horizontal_lines())), 1.8)
    assert np.allclose(sorted(float(line.get_x()) for line in t.get_vertical_lines()),
                       [t.get_columns()[0][1].get_right()[0] + .65, t.get_columns()[1].get_right()[0] + .65])
    with pytest.raises(TypeError, match="row_heights"):
        MobjectTable([[Square()]], even_rows=True, arrange_in_grid_config={"row_heights": [2]})
