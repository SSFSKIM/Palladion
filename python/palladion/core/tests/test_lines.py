"""Lines in space and points of light (`core/tables.py` Lines): what a wire says of them, that the build takes it, and that a
scene brings what they need."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as Pl
from palladion.core import Copies, Group, Lines, Scene, Strands, Table, Tracker
from palladion.core import nodes as N
from palladion.core.tests.test_paints import kind_of, nodes_of
from palladion.core.tests.test_reach import _reached, _scene
from palladion.core.tests.test_tables import build
from palladion.ir import schema_fb as fb
from palladion.theme.colors import color, srgb_to_linear

NONE = 0xFFFFFFFF


def points(rows: int = 4) -> Table:
    t = Table(rows)
    t.constant("at", np.arange(rows * 3, dtype=np.float32).reshape(rows, 3), "place")
    t.constant("arc", np.arange(rows) // 2, "whole")
    t.constant("wide", np.ones(rows))
    t.constant("tint", np.ones((rows, 4)), "color")
    t.constant("share", np.arange(rows) % 2)
    return t


def styled(node: Lines, **values) -> Lines:
    for name, value in values.items():
        setattr(node, name, value)
    return node


def scene(*nodes) -> Scene:
    s = Scene(fps=10)
    s.beat(1)
    s.add(N.Camera(), *nodes)
    return s


def test_each_argument_is_written_as_the_schema_names_it(tmp_path) -> None:
    t = points()
    plain, full = Lines(t, place="at"), Lines(
        t, place="at", line="arc", width="wide", color="tint", light="wide", shown="arc", start="share", end="wide", along="share",
        closed=True, width_in="space", cap="square", covers=False, most_smear=3)
    s = scene(t, plain, full, Lines(t, place="at", dots=True))
    a, b, c = (kind_of(n, fb.Lines) for n in nodes_of(s) if n.KindType() == fb.NodeKind.Lines)
    table = next(i for i, n in enumerate(nodes_of(s)) if n.KindType() == fb.NodeKind.Table)

    def columns(x: fb.Lines) -> tuple:
        return (x.Place(), x.Line(), x.Width(), x.Color(), x.Light(), x.Shown(), x.Start(), x.End(), x.Along())

    def held(x: fb.Lines) -> tuple:
        return (x.Dots(), x.Closed(), x.WidthIn(), x.Cap(), x.Covers(), x.CastsShadows(), x.MostSmear())

    assert (a.Table(), columns(a)) == (table, (0, *[NONE] * 8))
    assert held(a) == (False, False, fb.LineWidth.Frame, fb.LineCap.Round, True, False, 0)
    assert columns(b) == (0, 1, 2, 3, 2, 1, 4, 2, 4)
    assert held(b) == (False, True, fb.LineWidth.Space, fb.LineCap.Square, False, False, 3)
    assert held(c)[0] is True
    assert build(s, tmp_path) == ""


def test_what_it_shows_is_animated_as_any_nodes(tmp_path) -> None:
    t = points()
    n = styled(Lines(t, place="at"), emission="#58C4DD", stroke_width=.02, motion_blur=.5)
    assert n.base("emission") == pytest.approx(srgb_to_linear(color("#58C4DD"))), "a colour of the SDK's, in linear light"
    s = scene(t, n)
    beat = s.beat(1)
    s.timeline = beat
    for name in ("trim_end", "motion_blur", "stroke_width", "opacity"):
        n.tween(name, start=0., to=1., during=beat)
    n.tween("emission", start=(0., 0., 0.), to=(4., 2., 1.), during=beat)
    assert build(s, tmp_path) == ""


def test_what_cannot_be_is_refused_as_it_is_written() -> None:
    t = points()
    with pytest.raises(ValueError, match="width_in='metres'.*'frame', 'space'"):
        Lines(t, place="at", width_in="metres")
    with pytest.raises(ValueError, match="cap='pointed'"):
        Lines(t, place="at", cap="pointed")
    with pytest.raises(ValueError, match="no line to close"):
        Lines(t, place="at", dots=True, closed=True)
    for smear in (-1, np.nan, np.inf):
        with pytest.raises(ValueError, match="most_smear"):
            Lines(t, place="at", most_smear=smear)
    with pytest.raises(ValueError, match="the table has no column 'colour': it has at, arc, wide, tint, share"):
        scene(t, Lines(t, place="at", color="colour")).to_wire()


def test_a_copy_of_both_draws_the_copied_table() -> None:
    t = points()
    n = Lines(t, place="at")
    assert n.copy().table is t
    both = Group(t, n).copy()
    assert both.children[1].table is both.children[0] is not t


def test_a_frame_needs_what_its_rows_are_worked_out_from() -> None:
    wind, other = Tracker(), Tracker()
    t = Table(2)
    t.formula("at", (wind.read("value"), t.row(), 0), "place")
    hidden = Group(t, wind, other)
    hidden.visible = 0.0
    n = Lines(t, place="at")
    s, _ = _scene(1, N.Camera(), n, hidden)
    kept = _reached(s, 0).nodes
    assert [id(x) in kept for x in (n, t, wind, other)] == [True, True, True, False]


def test_a_scene_brings_the_table_and_a_camera() -> None:
    t = points()
    s = Pl.Scene()
    s.add(Pl.Mobject(styled(Lines(t, place="at"), emission=(1, 1, 1))))
    s.wait(1)
    kinds = [n.KindType() for n in nodes_of(s)]
    assert [kinds.count(k) for k in (fb.NodeKind.Lines, fb.NodeKind.Table, fb.NodeKind.Camera)] == [1, 1, 1]


def test_they_may_be_copied(tmp_path) -> None:
    t, rows = points(), Table(3)
    rows.constant("place", np.zeros((3, 3)), "place")
    field = Copies(rows, Lines(t, place="at"), place="place")
    assert build(scene(t, rows, field), tmp_path) == ""


def test_strands_are_lines_with_what_strands_have(tmp_path) -> None:
    t = points()
    t.constant("rgb", np.ones((4, 3)), "color")
    t.constant("out", np.ones((4, 3)), "place")
    s = scene(t, Strands(t, strand=2, place="at"), Strands(t, strand=4, place="at", width="wide", color="rgb", ground="out", scale_tilt=.1,
                                                         casts_shadows=False))
    a, b = (kind_of(n, fb.Lines) for n in nodes_of(s) if n.KindType() == fb.NodeKind.Lines)
    assert (a.Strand(), a.ScaleTilt(), a.Ground(), a.WidthIn(), a.CastsShadows()) == (2, .035, NONE, fb.LineWidth.Space, True)
    assert (b.Strand(), b.ScaleTilt(), b.Ground(), b.Color(), b.Width(), b.CastsShadows()) == (4, .1, 6, 5, 2, False)
    assert build(s, tmp_path) == ""
    for strand in (0, 1, 2.0, True):
        with pytest.raises(ValueError, match="how many rows each has"):
            Strands(t, strand=strand, place="at")
    odd = points()
    assert "not a whole number of them" in build(scene(odd, Strands(odd, strand=3, place="at")), tmp_path)
