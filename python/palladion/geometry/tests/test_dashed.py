"""A dashed shape hands the engine Manim's dash parameters (C3 V4, M2): the goldens
(`v4_dashed.json`) compare Manim's dashes with those placed from the node's own `dash`
and `dash_offset`, so what is checked here is what the goldens cannot see."""

from __future__ import annotations

import numpy as np
import pytest

import palladion.geometry as G
from palladion import expr as X
from palladion.core import Dash


def test_a_dashed_line_gives_its_node_manims_count_and_ratio() -> None:
    line = G.DashedLine((0, 0, 0), (3, 0, 0), dash_length=0.4, dashed_ratio=0.6)
    assert line.node.dash == Dash(count=5, ratio=0.6, equal_lengths=True)  # ceil(3 / 0.4 * 0.6)
    assert line.node.dash_offset == 0.0
    assert line.get_num_points() == 4 and line.get_family() == [line]


def test_a_dashed_shape_gives_its_node_the_offset_and_draws_no_dash_for_a_count_of_none() -> None:
    m = G.DashedVMobject(G.Circle(), num_dashes=0, dash_offset=1.7, equal_lengths=False)
    assert m.node.dash == Dash(count=0, ratio=0.5, equal_lengths=False)
    assert m.node.dash_offset == 1.7
    assert m.get_dash_pieces() == []


def test_a_dashed_arrow_keeps_its_tips_whole_and_keyed() -> None:
    m = G.DashedVMobject(G.DoubleArrow(key="src"), key="d")
    assert (m.tip.key, m.start_tip.key) == ("d.tip", "d.start_tip")
    assert m.get_family() == [m, m.tip, m.start_tip]
    assert m.tip.node.dash is None and m.start_tip.node.dash is None


def test_a_dash_read_with_an_offset_that_varies_names_the_reactive_form() -> None:
    m = G.DashedVMobject(G.Circle())
    m.node.dash_offset = X.time()
    with pytest.raises(Exception, match="TIME_VARYING_READ|varies"):
        m.get_dash_pieces()


@pytest.mark.parametrize("read", [lambda d: d[0], lambda d: len(d), lambda d: d.submobjects, lambda d: d.split(),
                                  lambda d: [x for x in d]])
@pytest.mark.parametrize("make", [lambda: G.DashedLine(), lambda: G.DashedVMobject(G.Arrow())])
def test_reading_the_dashes_as_members_refuses_at_the_authors_line(read, make) -> None:
    from palladion.ir.diagnostics import DiagnosticError

    dashed = make()
    with pytest.raises(DiagnosticError, match="drawn by|draws them") as e:
        read(dashed)
    assert e.value.code == "MANIM_IDIOM" and e.value.file == __file__


def test_the_sdk_still_walks_a_dashed_shapes_tips() -> None:
    from palladion.theme.colors import RED

    m = G.DashedVMobject(G.Arrow())
    m.set_color(RED)
    assert m.tip.get_fill_color() == RED and m.get_stroke_color() == RED


def test_dash_reads_place_the_dashes_before_the_nodes_own_transform_as_the_engine_does() -> None:
    from palladion.mobject import VMobject

    corner = G.DashedVMobject(VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)]),
                              num_dashes=2)
    corner.node.scale = (3.0, 1.0, 1.0)
    assert corner.get_dash_pieces()[0][-1] == pytest.approx([1.5, 0.0, 0.0])


def test_an_index_into_the_dashes_is_refused_from_a_placement_too() -> None:
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError, match="MANIM_IDIOM"):
        G.DashedLine().next_to((0, 0, 0), index_of_submobject_to_align=0)


def test_a_dash_read_under_an_expression_translation_keeps_the_expression_behaviour() -> None:
    import numpy as np

    from palladion.ir.diagnostics import DiagnosticError

    line = G.DashedLine().shift((X.time(), 0, 0))
    np.sin(line.get_start())
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        bool(line.get_start()[0] > 0)


def test_a_tips_end_is_read_without_the_dash_offset() -> None:
    line = G.DashedLine().add_tip()
    line.node.dash_offset = X.time()
    assert line.get_end() == pytest.approx(line.tip.get_end())


def test_a_dash_pattern_set_on_the_node_is_not_read_as_manims_dashes() -> None:
    line = G.DashedLine()
    line.node.dash = Dash(pattern=(1.0, 1.0))
    with pytest.raises(ValueError, match="pattern"):
        line.get_dash_pieces()


def test_the_sources_other_members_are_kept_whole_and_keyed_and_its_z_index_drawn() -> None:
    m = G.DashedVMobject(G.Rectangle(grid_xstep=1.0, key="r", z_index=4), num_dashes=2, key="d")
    lines = [x for x in m.get_family()[1:] if x.node is not None]
    assert [x.key for x in lines] == ["d.grid_x1", "d.grid_x2", "d.grid_x3"]
    assert all(x.node.dash is None and len(x.get_all_points()) == 4 for x in lines)
    assert m.z_index == 4


def test_repeated_tips_keep_distinct_keys_and_manims_paint_order() -> None:
    src = G.Line(key="l").add_tip(at_start=True).add_tip().add_tip()
    m = G.DashedVMobject(src, key="d")
    keys = [x.key for x in m.get_family()[1:]]
    assert len(keys) == len(set(keys)) == 3
    assert m.get_family()[-2:] == [m.tip, m.start_tip] and m.tip.key == "d.tip2"


def test_an_unkeyed_sources_members_are_keyed_by_role_and_dropped_with_no_dashes() -> None:
    m = G.DashedVMobject(G.Rectangle(grid_xstep=1.0), num_dashes=2, key="d")
    assert all(x.key is not None for x in m.get_family() if x.node is not None)
    assert len(G.DashedVMobject(G.Rectangle(grid_xstep=1.0), num_dashes=0).get_family()) == 1
    arrow = G.DashedVMobject(G.Arrow(), num_dashes=0)
    assert arrow.get_family() == [arrow, arrow.tip]


def test_a_role_key_never_takes_a_key_kept_from_the_source() -> None:
    from palladion.geometry.tips import ArrowTriangleFilledTip

    src = G.Line(key="l").add_tip()
    src.add_tip(tip=ArrowTriangleFilledTip())  # unkeyed: the older tip keeps `l.tip`
    m = G.DashedVMobject(src, key="d")
    keys = [x.key for x in m.get_family()[1:]]
    assert len(keys) == len(set(keys)) == 2 and "d.tip" in keys and m.tip.key == "d.tip2"


def test_a_dash_length_on_the_node_counts_the_dashes_from_the_chord_as_the_engine_does() -> None:
    line = G.DashedLine((0, 0, 0), (3, 0, 0))
    line.node.dash = Dash(dash_length=0.5)  # count 15 is not read: max(2, ceil(3 / 0.5 * 0.5)) = 3
    assert len(line.get_dash_pieces()) == 3
    line.node.dash = Dash(dash_length=0.5, ratio=0.0)  # below two
    assert len(line.get_dash_pieces()) == 2
    line.node.dash = Dash(dash_length=2.0**-40)  # past the engine's limit: none drawn
    assert line.get_dash_pieces() == []


def test_a_dashed_line_whose_ends_vary_gives_the_engine_its_dash_length() -> None:
    from palladion.ir.diagnostics import DiagnosticError

    line = G.DashedLine((0, 0, 0), (3 + X.time(), 0, 0), dash_length=0.4, dashed_ratio=0.6)
    assert (line.node.dash.dash_length, line.node.dash.ratio) == (0.4, 0.6)
    assert G.DashedLine((0, 0, 0), (3, 0, 0), dash_length=0.4).node.dash.dash_length == 0.0  # built as before
    with pytest.raises(DiagnosticError, match="points vary") as e:
        line.get_dash_pieces()
    assert e.value.code == "TIME_VARYING_READ" and e.value.file == __file__
    with pytest.raises(ValueError, match="above 0"):
        G.DashedLine((0, 0, 0), (3 + X.time(), 0, 0), dash_length=0.0)


def test_the_count_reads_the_ends_of_the_path_the_engine_is_given() -> None:
    from palladion.core import Path

    # Ends within the closing tolerance: the SDK states no Close, so the engine is given the
    # open line and its chord, 8e-7: Manim's count, max(2, ceil(8e-7 / 1e-7 * 0.5)) = 4.
    near = G.DashedLine((0, 0, 0), (8e-7, 0, 0))
    near.node.dash = Dash(dash_length=1e-7)
    assert isinstance(near.node, Path) and len(near.get_dash_pieces()) == 4
    # A path given with a Close (a core path an author or a plot writes) ends where its
    # subpath began: the chord the engine counts from.
    from palladion.geometry.dashed import emitted_ends
    from palladion.ir.schema_fb import PathVerb as Verb

    square = [0, 0, 1, 0, 1, 1, 0, 1]
    open_ = [Verb.MoveTo, Verb.LineTo, Verb.LineTo, Verb.LineTo]
    assert emitted_ends([*open_, Verb.Close], square) == ((0, 0), (0, 0))
    assert emitted_ends(open_, square) == ((0, 0), (0, 1))
    # A trailing start with no curve is not emitted: the count is the line's.
    line = G.DashedLine((0, 0, 0), (3, 0, 0))
    line.start_new_path((10, 0, 0))
    line.node.dash = Dash(dash_length=0.5)
    assert len(line.get_dash_pieces()) == 3


def test_the_dash_proportions_are_those_the_pieces_are_cut_at() -> None:
    from palladion.mobject import manim_math as mm

    circle = G.DashedVMobject(G.Circle(), num_dashes=7, dash_offset=0.6)
    spans = circle.get_dash_proportions()
    assert len(spans) == 7 and any(a > b for a, b in spans)  # one runs across the start
    line = G.DashedLine((0, 0, 0), (3, 1, 0))
    pts = np.asarray(line.points)
    for (a, b), piece in zip(line.get_dash_proportions(), line.get_dash_pieces(), strict=True):
        np.testing.assert_allclose(piece[0], mm.bezier(pts[:4])(a), atol=1e-12)
        np.testing.assert_allclose(piece[-1], mm.bezier(pts[:4])(b), atol=1e-12)


def test_the_dash_cut_is_manims_from_when_the_shape_was_made() -> None:
    made = G.DashedVMobject(G.Rectangle(), num_dashes=3)
    cut = made.manim_dash_cut()
    assert cut == made.get_dash_proportions()
    for edit in (lambda m: m.shift((2, 1, 0)), lambda m: m.rotate(0.7), lambda m: m.scale(1.3)):
        moved = edit(G.DashedVMobject(G.Rectangle(), num_dashes=3))
        assert moved.manim_dash_cut() == cut  # the pieces Manim cut, moved; not cut again
    changed = G.DashedVMobject(G.Rectangle(), num_dashes=3)
    changed.node.dash_offset = 0.25
    assert changed.manim_dash_cut() is None
    assert G.DashedLine((0, 0, 0), (3 + X.time(), 0, 0)).manim_dash_cut() is None  # counted by the engine
    copy = made.copy()
    assert copy.manim_dash_cut() == cut


def test_the_dash_cut_is_dropped_where_an_edit_re_places_the_dashes() -> None:
    from palladion.mobject import VMobject

    def corner(a, b):
        return VMobject().set_points_as_corners([(0, 0, 0), (a, 0, 0), (a, b, 0)])

    m = G.DashedVMobject(corner(3, 1), num_dashes=2)
    m.set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 3, 0)])  # points set anew
    assert m.manim_dash_cut() is None
    s = G.DashedVMobject(corner(1, 1), num_dashes=2)
    s.stretch(10, 0)  # equal lengths re-placed on the stretched path
    assert s.manim_dash_cut() is None
    z = G.DashedLine((0, 0, 0), (0, 0, 0))
    z.put_start_and_end_on((0, 0, 0), (3, 0, 0))
    assert z.manim_dash_cut() is None


def test_the_dash_cut_holds_for_numeric_points_of_an_expression_path() -> None:
    m = G.DashedVMobject(G.Rectangle().shift((X.time(), 0, 0)), num_dashes=3)
    cut = m.manim_dash_cut()
    assert cut is not None and m.rotate(0.7).manim_dash_cut() == cut


def test_an_offset_that_later_varies_drops_the_cut() -> None:
    m = G.DashedVMobject(G.Rectangle(), num_dashes=3, dash_offset=np.float64(0.25))
    m.node.dash_offset = X.time()
    assert m.manim_dash_cut() is None


def test_the_dash_cut_needs_the_same_shape_not_spans_that_round_alike() -> None:
    from palladion.mobject import VMobject

    m = G.DashedVMobject(G.Rectangle(), num_dashes=3)
    m.set_points_as_corners([(0, 0, 0), (4, 0, 0), (5.2, 1.6, 0), (1.2, 1.6, 0), (0, 0, 0)])
    assert m.manim_dash_cut() is None  # cut anew, a dash starts on another curve
    r = G.DashedVMobject(VMobject().set_points_as_corners([(0, 0, 0), (3, 0, 0), (3, 1, 0)]), num_dashes=2)
    r.reverse_points()
    assert r.manim_dash_cut() is None


def test_a_far_shift_keeps_the_cut() -> None:
    cut = G.DashedVMobject(G.Rectangle(), num_dashes=3).manim_dash_cut()
    far = G.DashedVMobject(G.Rectangle(), num_dashes=3)
    far.shift((3e8, 0, 0))
    assert far.manim_dash_cut() == cut


def test_no_cut_where_none_is_defined() -> None:
    nan = G.DashedVMobject(G.Rectangle(), num_dashes=3, dash_offset=0.3)
    nan.node.dash_offset = float("nan")
    assert nan.manim_dash_cut() is None
    flat = G.DashedVMobject(G.Line(), num_dashes=2, dashed_ratio=2)  # a dash period of zero
    assert flat.manim_dash_cut() is None
    many = G.DashedVMobject(G.Line(), num_dashes=(1 << 20) + 1)  # past the engine's limit, not expanded
    assert many.manim_dash_cut() is None


def test_a_plot_is_dashed_by_manims_control_points() -> None:
    """`DashedVMobject(ax.plot(...))`, `DashedVMobject(FunctionGraph(...))`: Manim cuts the dashes
    from the plot's control points (`get_subcurve` of them), so the dashed shape holds those
    points and the plot's style, and builds. (One that reads a value that varies:
    `animation/tests/test_creation_dashed.py`.)"""
    from palladion import Axes, DashedVMobject, FunctionGraph
    from palladion.animation import Create
    from palladion.timeline import Scene, Sequential

    ax = Axes(x_range=(0, 4, 1), y_range=(0, 2, 1))
    plot = ax.plot(lambda x: np.sqrt(x), x_range=(0, 4), color="#FFD43B")
    dashed = DashedVMobject(plot, num_dashes=260)
    assert np.array_equal(dashed.points, plot.points)
    assert dashed.node.dash.count == 260 and dashed.get_stroke_color() == plot.get_stroke_color()
    graph = DashedVMobject(FunctionGraph(lambda x: x * x, x_range=(-1, 1)), num_dashes=12)
    assert len(graph.get_dash_pieces()) == 12
    s = Scene(fps=30)
    s.add(ax, dashed, graph)
    s.timeline = Sequential(Create(dashed))
    s.to_wire()


def test_paint_given_to_the_dashes_is_theirs_and_the_rest_the_sources() -> None:
    import palladion as P

    ring = P.Circle(color=P.BLUE, stroke_width=3, stroke_opacity=.8)
    plain = P.DashedVMobject(ring)
    assert (plain.get_stroke_color(), plain.get_stroke_width(), plain.get_stroke_opacity()) == (P.BLUE, 3, .8)
    red = P.DashedVMobject(ring, color=P.RED, stroke_width=9, stroke_opacity=.5)
    assert (red.get_stroke_color(), red.get_stroke_width(), red.get_stroke_opacity()) == (P.RED, 9, .5)
    assert P.DashedVMobject(ring, 8, .5, 0, P.RED).get_stroke_color() == P.RED  # by place, as in Manim
    assert P.DashedVMobject(ring, color=P.WHITE).get_stroke_color() == P.WHITE  # said, though it is the default
    assert P.DashedVMobject(ring, stroke_color=P.GREEN).get_stroke_color() == P.GREEN
    filled = P.DashedVMobject(ring, fill_color=P.GREEN, fill_opacity=.4)
    assert (filled.get_fill_color(), filled.get_fill_opacity(), filled.get_stroke_color()) == (P.GREEN, .4, P.BLUE)
    arrow = P.DashedVMobject(P.Arrow(color=P.BLUE), color=P.RED)
    assert arrow.get_stroke_color() == arrow.tip.get_fill_color() == P.RED


@pytest.mark.parametrize("moving", [False, True])
def test_paint_given_to_the_dashes_of_a_plot(moving) -> None:
    import palladion as P

    k = P.ValueTracker(1)
    ax = P.Axes(x_range=(0, 2), y_range=(0, 2))
    curve = ax.plot((lambda x: k.value * x) if moving else (lambda x: x), color=P.BLUE)
    dashed = P.DashedVMobject(curve, color=P.RED, stroke_width=8)
    assert (dashed.get_stroke_color(), dashed.get_stroke_width()) == (P.RED, 8)
    assert P.DashedVMobject(curve).get_stroke_color() == P.BLUE == curve.get_stroke_color()
    with pytest.raises(TypeError, match="colour"):
        P.DashedVMobject(curve, colour=P.RED)
