"""The ruled author's form (C3 V8, M3): the three scenes of the design session's ruling, as
written, compile to wire packages through V3's `.animate` builder."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import timeline as TL
from palladion.animation import FadeIn
from palladion.ir import schema_fb as fb
from palladion.layout import Flex, Grid
from palladion.layout.measure import RecordedLayout, layout_request
from palladion.mobject import using_measure_provider
from palladion.rate import ease_out_back, smooth
from palladion.theme.colors import BLUE, GREEN, RED, YELLOW
from palladion.theme.constants import RIGHT
from palladion.timeline.tests.wiremodel import Model

from .test_relayout import FadeOut, seconds
from .test_vocabulary import rect
from .wire import NONE, Package

P = fb.PropertyId
T = fb.TrackSizing


def test_scene_1_a_table_that_fills_row_by_row_needs_no_pose(narration) -> None:
    from palladion.tex import MathTex
    from palladion.text import Text

    scene = TL.Scene(fps=30)
    say = narration(scene)
    rows = [Flex(Text(name, key=name), MathTex(formula), gap=0.6, align="baseline", key=f"row {name}")
            for name, formula in [("inputs", "x_1, \\dots, x_n"), ("model", "f_\\theta"), ("output", "\\hat y")]]
    table = Flex(*rows, direction="column", gap=0.4, key="table")
    scene.timeline = TL.Parallel(
        say,
        FadeIn(rows[0]).at(say.cue("curve")),
        FadeIn(rows[1]).at(say.cue("area")),
        FadeIn(rows[2]).at(say.cue("strips")),
    )
    p = Package(scene.to_wire())
    assert p.poses() == [] and p.children("table") == ["row inputs", "row model", "row output"]
    assert all(p.item(f"row {k}") is None for k in ("inputs", "model", "output"))
    assert table.submobjects == rows


def test_scene_1_the_same_table_growing(narration) -> None:
    from palladion.tex import MathTex
    from palladion.text import Text

    scene = TL.Scene(fps=30)
    say = narration(scene)
    rows = [Flex(Text(name, key=name), MathTex(formula), gap=0.6, align="baseline", key=f"row {name}")
            for name, formula in [("inputs", "x_1, \\dots, x_n"), ("model", "f_\\theta"), ("output", "\\hat y")]]
    table = Flex(rows[0], direction="column", gap=0.4, key="table")  # one row in the flow
    scene.timeline = TL.Parallel(
        say,
        FadeIn(rows[0]).at(say.cue("curve")),
        TL.Parallel(table.animate(run_time=0.5).add(rows[1]), FadeIn(rows[1])).at(say.cue("area")),
        TL.Parallel(table.animate(run_time=0.5).add(rows[2]), FadeIn(rows[2])).at(say.cue("strips")),
    )
    w = scene.to_wire()
    p, model = Package(w), Model(w)
    # Every row is an item of the table for the whole scene; the two added are out of the flow on the base.
    assert sorted(p.children("table")) == ["row inputs", "row model", "row output"]
    assert (p.item("row model"), p.item("row output")) == ({"in_flow": False},) * 2
    one, two = p.poses()
    assert (one.container, seconds(p, one.interval), two.container, seconds(p, two.interval)) == (
        "table", 0.5, "table", 0.5)
    assert one.sets["row model"]["in_flow"] is True and two.sets["row output"]["in_flow"] is True
    assert [p.flow("table", k) for k in (0, 1, 2)] == [["row inputs"], ["row inputs", "row model"],
                                                       ["row inputs", "row model", "row output"]]
    # The FadeIn shows each row from its start, at the slot it is about to take; the pose
    # introduces it again at its end, which changes nothing then.
    for row in ("row model", "row output"):
        steps = model.clips(model.node(row), P.Visible)
        assert model.base[(model.node(row), P.Visible)] == (0.0,) and {c.end for c in steps} == {(1.0,)}
        assert sorted(p.anchor(c.interval)[0] for c in steps) == ["end", "start"]


def test_scene_1_growing_without_a_fade_shows_a_row_once_room_is_made() -> None:
    """Without the FadeIn beside it, an added row appears at the pose's end only."""
    rows = [Flex(rect(key=f"x{i}"), key=f"row {i}") for i in range(2)]
    table = Flex(rows[0], direction="column", gap=0.4, key="table")
    scene = TL.Scene(fps=30)
    scene.add(table)
    scene.timeline = TL.Sequential(TL.Wait(1), table.animate(run_time=0.5, key="grow").add(rows[1]))
    w = scene.to_wire()
    p, model = Package(w), Model(w)
    (step,) = model.clips(model.node("row 1"), P.Visible)
    assert p.anchor(step.interval) == ("end", "grow") and step.end == (1.0,)


def scene_2(*, shift: bool):
    a, b, c, d = (rect(key=k).set_color(col) for k, col in zip("abcd", (RED, GREEN, BLUE, YELLOW), strict=True))
    row = Flex(a, b, c, d, gap=0.3, width=6.0, wrap=True, key="row")

    scene = TL.Scene(fps=30)
    scene.add(row)
    scene.timeline = TL.Sequential(
        row.animate.layout(gap=0.8),                                            # 1 s, smooth: the items spread
        row.animate(run_time=1.5, rate_func=ease_out_back).layout(width=3.0),  # the row narrows; c and d wrap
        TL.Parallel(FadeOut(b), row.animate.remove(b)),                         # b fades where it was; the others close up
        row.animate(run_time=0.5).reorder(d, a, c),
        TL.Parallel(                                                            # the two motions add
            row.animate(run_time=1).layout(direction="column"),
            *([a.animate(run_time=2).shift(0.5 * RIGHT)] if shift else []),   # runs through the pose at 1 s
        ),
        row.animate(run_time=0).layout(gap=0.3),                                # a pose that steps
        row.animate.remove(c).layout(gap=0.2),                                  # chained methods are one pose
    )
    return scene


def test_scene_2_a_row_that_re_flows() -> None:
    w = scene_2(shift=False).to_wire()
    p = Package(w)
    poses = p.poses()
    assert [seconds(p, q.interval) for q in poses] == [1.0, 1.5, 1.0, 0.5, 1.0, 0.0, 1.0]
    assert [q.sets for q in poses] == [
        {"row": {"gap": 0.8}},
        {"row": {"width": 3.0}},
        {"b": {"in_flow": False}},
        {"d": {"order": 0}, "b": {"order": 1}, "a": {"order": 2}, "c": {"order": 3}},  # b, out, keeps its place
        {"row": {"direction": fb.FlexDirection.Column}},
        {"row": {"gap": 0.3}},
        {"row": {"gap": 0.2}, "c": {"in_flow": False}},
    ]
    assert poses[1].rate != NONE and poses[5].rate == NONE
    assert p.children("row") == ["a", "b", "c", "d"]
    model = Model(w)
    assert {c.end for c in model.clips(model.node("b"), P.Visible)} == {(0.0,)}  # off from the removal's end


def test_scene_2_as_written_with_an_authored_shift_through_a_pose() -> None:
    """M3's acceptance fixture: `a`'s authored shift runs through the column pose's
    boundary. On the wire it is `a`'s own translation clip over the shift's own interval,
    in the container's coordinates (V3 converts the scene vector by the row's world map,
    read when the shift starts), beside the poses and never folded into them: the poses are
    exactly the scene's without the shift, and nothing else gains a track."""
    w, w0 = scene_2(shift=True).to_wire(), scene_2(shift=False).to_wire()
    p, p0, model, model0 = Package(w), Package(w0), Model(w), Model(w0)
    poses = p.poses()
    assert [q.sets for q in poses] == [q.sets for q in p0.poses()]
    assert [seconds(p, q.interval) for q in poses] == [seconds(p0, q.interval) for q in p0.poses()]
    a, row = model.node("a"), model.node("row")
    tracks, tracks0 = ({(m.keys[n], k) for n, k in m.tracks} for m in (model, model0))
    assert tracks - tracks0 == {("a", P.Translation)} and tracks0 <= tracks
    (clip,) = model.clips(a, P.Translation)
    assert clip.kind == "progress" and seconds(p, clip.interval) == 2.0
    assert clip.interval not in {q.interval for q in poses}
    column = poses[4]  # the pose the shift runs through
    assert column.sets == {"row": {"direction": fb.FlexDirection.Column}}
    times = p.times()
    (s0, s1), (c0, c1) = times[clip.interval], times[column.interval]
    assert s0 < c1 < s1 and (s0, c0, c1, s1) == (4.0, 4.0, 5.0, 6.0)  # the shift starts with the pose, ends 1 s after

    def reads(node, channel, prop, comp, captured):  # the row's world map when the shift starts
        assert (node, channel, captured) == (row, fb.ReadChannel.World, True)
        return np.identity(4)[comp % 4, comp // 4]

    for progress in (0.0, 0.25, 0.5, 1.0):  # the slot's origin is the layout's: the clip adds to what `a` has
        np.testing.assert_allclose(model.clip_value(clip, progress, (1.0, 2.0, 0.0), reads),
                                   (1.0 + 0.5 * smooth(progress), 2.0, 0.0), atol=1e-12)


def test_scene_3_a_grid_with_named_areas_item_members_and_a_nested_container() -> None:
    from palladion.tex import MathTex
    from palladion.text import Text

    title, eq, note, caption = Text("Gradient descent", key="title"), \
        MathTex("\\theta \\leftarrow \\theta - \\eta \\nabla L", key="eq"), \
        Text("the step is against the gradient", key="note"), Text("eta is the learning rate", key="caption")
    card = Grid(title, eq, note, caption,
                columns=("auto", "1fr"),
                areas=["title title", "eq note", "eq caption"],
                column_gap=0.4, row_gap=0.2, width=7.0, padding=0.3, key="card")
    card.layout(title, area="title").layout(eq, area="eq", align="center")
    card.layout(note, area="note", width=3.0).layout(caption, area="caption")

    legend = Flex(rect(0.16, 0.16, "dot").set_color(RED), Text("loss", key="loss"), gap=0.15, align="center",
                  key="legend")
    page = Flex(card, legend, direction="column", gap=0.5, align="center", key="page")

    scene = TL.Scene(fps=30)
    scene.add(page)
    scene.timeline = TL.Sequential(
        TL.Wait(1),
        card.animate.layout(width=5.0),
        page.animate.layout(legend, align="end"),
    )
    provider = RecordedLayout(ink_default=(0.0, -0.25, 2.0, 0.75))
    with using_measure_provider(provider):
        request = layout_request(page)
        provider.record(request, [(-3.5, -2.0, 3.5, 2.0, 0.0, 0.0, -2.0)] * len(request.nodes))
        assert np.all(np.isfinite(eq.get_center())) and provider.asked == [request]  # AD3's control: numbers
    p = Package(scene.to_wire())
    g = p.container("card")
    assert g["column_tracks"] == ((T.Auto, 0.0), (T.Fraction, 1.0)) and g["areas"][0] == "title title"
    assert (g["width"], g["padding"]) == (7.0, 0.3)
    assert p.item("note") == {"area": "note", "width": 3.0}
    assert p.item("eq") == {"area": "eq", "align_self": fb.ItemAlign.Center}
    assert [(q.container, q.sets) for q in p.poses()] == [
        ("card", {"card": {"width": 5.0}}),
        ("page", {"legend": {"align_self": fb.ItemAlign.End}}),
    ]
