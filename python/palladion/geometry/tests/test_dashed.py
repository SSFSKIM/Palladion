"""A dashed shape hands the engine Manim's dash parameters (C3 V4, M2): the goldens
(`v4_dashed.json`) compare Manim's dashes with those placed from the node's own `dash`
and `dash_offset`, so what is checked here is what the goldens cannot see."""

from __future__ import annotations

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
