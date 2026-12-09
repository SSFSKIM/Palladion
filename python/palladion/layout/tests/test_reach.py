"""Whether a layout width can reach a text (C3 AD11; V8): `palladion.layout.reach`, the
build's rule (cpp/daemon/jobs/src/layout_text.cpp) asked in Python, on the base and over
the poses declared at the compile."""

from __future__ import annotations

import math

from palladion import timeline as TL
from palladion.layout import Flex, Grid
from palladion.layout.reach import width_reaches
from palladion.tex import MathTex
from palladion.text import Text

from .test_vocabulary import rect


def test_a_text_in_a_container_that_gives_no_width_is_not_reached() -> None:
    t = Text("label", key="t")
    Flex(t, rect(), wrap=True, height=2.0, key="row")  # wrap and a height give no width
    assert width_reaches(t) is None
    assert width_reaches(Text("loose")) is None  # no container
    e = MathTex("x^2")
    Flex(e, width=5.0)
    assert width_reaches(e) is None  # an equation is never set again


def test_its_own_width_anywhere_and_its_flex_members_in_a_row() -> None:
    a, b = Text("a"), Text("b")
    row = Flex(a, b, key="row")
    row.layout(a, width=2.0)
    assert width_reaches(a) == "its own `width`"
    row.layout(b, grow=1)
    assert width_reaches(b) == "its own `grow` in row Flex 'row'"
    c = Text("c")
    col = Flex(c, direction="column", key="col")
    col.layout(c, grow=1, basis=1.0)  # in a column they size its height
    assert width_reaches(c) is None
    col.layout(c, width=1.0)
    assert width_reaches(c) == "its own `width`"


def test_a_container_above_with_a_width_or_column_tracks() -> None:
    t = Text("t")
    inner = Flex(t, direction="column", key="inner")
    Flex(inner, width=6.0, key="outer")
    assert width_reaches(t) == "the `width` of Flex 'outer'"
    u, v = Text("u"), Text("v")
    Grid(u, columns=("1fr", "auto"), key="g")
    Grid(v, columns=2, key="h")  # a count states no tracks
    assert width_reaches(u) == "the column tracks of Grid 'g'"
    assert width_reaches(v) is None


def test_a_nested_container_a_row_gives_a_width() -> None:
    t = Text("t")
    inner = Flex(t, direction="column", key="inner")
    outer = Flex(inner, rect(), key="outer")
    assert width_reaches(t) is None
    outer.layout(inner, grow=1)
    assert width_reaches(t) == "the `grow` in row Flex 'outer' of Flex 'inner'"


def test_a_turned_text_is_reached_by_its_own_width_only() -> None:
    t = Text("t")
    t.node.angle = math.pi / 2  # a base turn, as the stage measures it (no ink read)
    row = Flex(t, width=6.0, key="row")
    row.layout(t, grow=1)
    assert width_reaches(t) is None
    row.layout(t, width=2.0)
    assert width_reaches(t) == "its own `width`"
    s = Text("s")
    s.node.scale = (2.0, 2.0, 2.0)  # a uniform scale keeps it upright
    Flex(s, width=6.0, key="row2")
    assert width_reaches(s) == "the `width` of Flex 'row2'"
    m = Text("m")
    m.node.scale = (-1.0, 1.0, 1.0)  # a mirror is not
    Flex(m, width=6.0)
    assert width_reaches(m) is None


def test_a_text_out_of_the_flow_is_reached_only_where_a_pose_puts_it_in() -> None:
    t = Text("t", key="t")
    row = Flex(t, rect(), width=6.0, key="row")
    row.layout(t, in_flow=False)
    assert width_reaches(t) is None
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.layout(t, in_flow=True))
    s.to_wire()
    assert width_reaches(t) == "the `width` of Flex 'row'"


class _Reading(Text):
    """A text that records what a declared pose tells it (V6's hook)."""

    def _width_reached(self, giver: str) -> None:
        self.told = [*getattr(self, "told", []), giver]


def test_a_pose_declared_at_the_compile_reaches_a_text_and_tells_it() -> None:
    t = _Reading("t", key="t")
    other = _Reading("o", key="o")
    row = Flex(t, rect(), key="row")
    elsewhere = Flex(other, key="elsewhere")
    s = TL.Scene(fps=30)
    s.add(row, elsewhere)
    s.timeline = TL.Sequential(row.animate.layout(width=4.0))
    assert width_reaches(t) is None  # the pose is declared at the compile
    s.to_wire()
    assert width_reaches(t) == "the `width` of Flex 'row'"
    assert t.told == ["the `width` of Flex 'row'"] and not hasattr(other, "told")


def built(*handles, timeline) -> TL.Scene:
    s = TL.Scene(fps=30)
    s.add(*handles)
    s.timeline = timeline
    s.to_wire()
    return s


def test_reach_is_asked_of_each_state_not_of_each_member_alone() -> None:
    t = Text("t", key="t")
    row = Flex(t, rect(), key="row")
    built(row, timeline=TL.Sequential(row.animate.layout(direction="column").layout(t, grow=1)))
    assert width_reaches(t) is None  # the row never grows it: the pose that grows it makes a column
    u = Text("u", key="u")
    panel = Flex(u, rect(), key="panel")
    built(panel, timeline=TL.Sequential(panel.animate.layout(width=4.0).layout(u, in_flow=False)))
    assert width_reaches(u) is None  # it leaves the flow in the pose that gives the width
    v = Text("v", key="v")
    col = Flex(v, direction="column", key="col")
    col.layout(v, grow=1)
    built(col, timeline=TL.Sequential(col.animate(run_time=0).layout(direction="row")))
    assert width_reaches(v) == "its own `grow` in row Flex 'col'"  # once a row, its grow gives it one


def test_the_poses_counted_are_the_last_builds_as_the_package_stores_them() -> None:
    t = Text("t", key="t")
    row = Flex(t, rect(), key="row")
    s = built(row, timeline=TL.Sequential(row.animate.layout(t, grow="0")))
    assert width_reaches(t) is None  # the package's grow is the number 0
    s.timeline = TL.Sequential(row.animate.layout(width=4.0))
    s.to_wire()
    assert width_reaches(t) == "the `width` of Flex 'row'"
    s.timeline = TL.Sequential(TL.Wait(1))
    s.to_wire()
    assert width_reaches(t) is None  # a rebuild without the pose drops it
