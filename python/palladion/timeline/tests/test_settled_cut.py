"""A play's Python pose and the package at the cut must agree, including on retry."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads


@pytest.fixture(autouse=True)
def reset_reads():
    yield
    plain_reads.HOOK[0] = None


def center(ev, key, frame=-1):
    pts = ev.points(key, frame)
    return (pts.min(0) + pts.max(0)) / 2


def answers(a):
    values = []
    for read in (a.get_y, lambda: a.copy().get_y(), lambda: a.get_center()[1],
                 lambda: P.Dot().next_to(a, P.UP, buff=0).get_y() - (a.height + .16) / 2):
        try:
            values.append(read())
        except DiagnosticError as e:
            assert e.code == "PLAY_READ_UNKNOWN" and "next_to" in str(e)
    return values


@pytest.mark.parametrize("action", ["shift", "skip", "pivot", "group", "lag", "succession"])
def test_a_bound_translation_keeps_its_map_unless_suppressed(pld_ir, action):
    s = P.Scene(fps=10)
    t = P.ValueTracker(0)
    a, mate = P.Dot((t.value, 0, 0), key="a"), P.Dot(P.RIGHT, key="mate")
    g = P.VGroup(a, mate)
    s.add(g, t)
    if action == "pivot":
        move = a.animate.scale(2, about_edge=P.UP)
    elif action == "skip":
        move = a.animate(suspend_mobject_updating=False).shift(P.UP)
    elif action in ("lag", "succession"):
        cls = P.LaggedStart if action == "lag" else P.Succession
        move = cls(a.animate.shift(P.UP), mate.animate.shift(P.UP))
    else:
        move = (g if action == "group" else a).animate.shift(P.UP)
    s.play(move)
    values = answers(a)
    if action != "pivot":
        assert len(values) == 4 and a.width == pytest.approx(.16)
    mate_y = mate.get_y()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert mate_y == pytest.approx(center(ev, "mate")[1])
    assert center(ev, "a")[1] == pytest.approx({"pivot": -.08, "skip": 0}.get(action, 1))
    for value in values:
        assert float(value) == pytest.approx(center(ev, "a")[1])


@pytest.mark.parametrize("suspend", [True, False])
def test_bound_paint_resumes_but_the_other_channels_persist(pld_ir, suspend):
    s = P.Scene(fps=10)
    t = P.ValueTracker(.25)
    a = P.Dot(key="a").set_fill(opacity=t.value).set_stroke(width=t.value)
    a.node.stroke_color = (t.value, 0., 0.)
    s.add(a, t)
    s.play(a.animate(suspend_mobject_updating=suspend).shift(P.UP).set_fill(opacity=.8, color=P.BLUE)
           .set_stroke(width=3, opacity=.2, color=P.YELLOW))
    assert a.get_y() == pytest.approx(1)
    assert a.get_stroke_opacity() == pytest.approx(.2)
    saved = a.copy()
    saved.node.key = "saved"
    s.play(P.Add(saved))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(ev.style("saved", -1), ev.style("a", -1), atol=1e-9)
    assert ev.style("a", -1)[3] == pytest.approx(.25)


def test_bound_pivot_cannot_leave_a_copy_at_the_unreleased_position(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(.25)
    a = P.Square(key="a").shift((t.value, 0., 0.))
    s.add(a, t)
    s.play(P.Rotate(a, angle=np.pi / 2, about_point=P.RIGHT))
    try:
        saved = a.copy()
    except DiagnosticError as e:
        assert e.code == "PLAY_READ_UNKNOWN" and "next_to" in str(e)
        saved = None
    if saved is not None:
        saved.node.key = "saved"
        s.play(P.Add(saved))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    if saved is not None:
        np.testing.assert_allclose(ev.points("saved", -1), ev.points("a", -1), atol=1e-9)


@pytest.mark.parametrize("action", ["simple", "nested", "group", "chain", "succession"])
def test_the_owner_moves_its_current_occupant(pld_ir, action):
    s = P.Scene(fps=10)
    old, mate, new = P.Dot(), P.Dot(P.RIGHT), P.Dot(key="new")
    row = P.VGroup(old, mate)
    owner = P.VGroup(row, P.Dot(P.LEFT)) if action == "nested" else row
    target = P.VGroup(new, P.Dot(P.DOWN)) if action == "group" else new
    s.add(owner)
    if action == "chain":
        middle = P.Dot()
        s.play(P.ReplacementTransform(old, middle))
        old = middle
    swap = P.ReplacementTransform(old, target)
    if action == "succession":
        s.play(P.Succession(swap, owner.animate.shift(P.UP)))
    else:
        s.play(swap)
        s.play(owner.animate.shift(P.UP))
    values = answers(new)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "new")[1] == pytest.approx(1)
    for value in values:
        assert value == pytest.approx(center(ev, "new")[1])


def test_owner_reads_cannot_keep_the_first_pose_of_a_changed_slot(pld_ir):
    old, mate, new = P.Dot(), P.Dot(P.RIGHT, key="mate"), P.Dot(key="new")
    row = P.VGroup(old, mate)
    s = P.Scene(fps=10)
    s.add(row)
    s.play(P.ReplacementTransform(old, new))
    s.play(new.animate.shift(2 * P.UP))
    values = answers(row)
    assert new.get_y() == pytest.approx(2)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for value in values:
        assert value == pytest.approx((center(ev, "new")[1] + center(ev, "mate")[1]) / 2)


@pytest.mark.parametrize("kind", ["matrix", "chart"])
def test_a_slot_reached_by_a_composite_moves_the_replacement(kind):
    from palladion.chart import RankedBars
    from palladion.ir.schema_fb import PropertyId
    from palladion.mobject import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    from .test_animate import Played

    with using_measure_provider(FakeStructures()):
        s = P.Scene(fps=10)
        new = P.Dot(key="new")
        if kind == "matrix":
            old = P.Dot()
            owner = P.MobjectMatrix([[old, P.Dot(P.RIGHT)]])
        else:
            owner = RankedBars({"A": 1, "B": 2})
            old = owner.bars["A"]
        s.add(owner)
        s.play(P.ReplacementTransform(old, new, key="swap"))
        s.play(owner.animate(key="move").shift(P.UP))
        values = answers(new)
        s.wait(.1)
        # The two fixed one-second leaves need no solve. Evaluate the wire
        # directly so this check doesn't require a native typesetter.
        ev = Played(s, "swap", "move")
        y = ev.model.value(ev.model.node("new"), PropertyId.Translation, 20, ev.spans, unset=(0, 0, 0))[1]
        assert y == pytest.approx(1)
        for value in values:
            assert value == pytest.approx(y)


@pytest.mark.parametrize("kind", ["place", "paint"])
def test_the_copy_of_a_capture_does_not_follow_later_changes(pld_ir, kind):
    s = P.Scene(fps=10)
    t = P.ValueTracker(.25)
    a = P.Dot((t.value, 0, 0))
    b = P.Dot(key="b")
    s.add(a, b, t)
    s.play(b.animate.next_to(a, P.RIGHT) if kind == "place" else b.animate.set_fill(opacity=t.value))
    try:
        saved = b.copy()
    except DiagnosticError as e:
        assert e.code == "PLAY_READ_UNKNOWN" and "next_to" in str(e)
        saved = None
    if saved is not None:
        saved.node.key = "saved"
        s.play(P.Add(saved))
    s.play(t.animate.set_value(.75))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "b")[0] == pytest.approx(.66 if kind == "place" else 0.)
    assert ev.style("b", -1)[3] == pytest.approx(.25 if kind == "paint" else 1.)
    if saved is not None:
        np.testing.assert_allclose(center(ev, "saved"), center(ev, "b"), atol=1e-9)
        np.testing.assert_allclose(ev.style("saved", -1), ev.style("b", -1), atol=1e-9)


@pytest.mark.parametrize("method", ["set_y", "move_to", "next_to"])
def test_placement_of_a_bound_translation_keeps_the_pose(pld_ir, method):
    s = P.Scene(fps=10)
    t = P.ValueTracker(.25)
    a = P.Dot((t.value, 0, 0), key="a")
    s.add(a, t)
    s.play(getattr(a.animate, method)(1. if method == "set_y" else P.RIGHT))
    y, width = a.get_y(), a.width
    assert a.copy().get_y() == pytest.approx(y)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert y == pytest.approx(center(ev, "a")[1])
    assert width == pytest.approx(np.ptp(ev.points("a", -1)[:, 0]))


@pytest.mark.parametrize("which", ["paint", "placement"])
def test_an_unknown_input_does_not_poison_unrelated_writes(pld_ir, which):
    s = P.Scene(fps=10)
    t = P.ValueTracker(P.expr.time() * .1 + .25)
    a = P.Dot(key="a")
    s.add(a, t)
    if which == "paint":
        s.play(a.animate.set_fill(opacity=t.value))
        s.play(a.animate.shift(P.UP))
        known, unknown = (a.get_y(), a.width), a.get_fill_opacity
    else:
        s.play(a.animate.shift((t.value, 0., 0.)))
        s.play(a.animate.set_fill(opacity=.65))
        known, unknown = a.get_fill_opacity(), a.get_x
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        unknown()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    if which == "paint":
        assert known == pytest.approx((center(ev, "a")[1], np.ptp(ev.points("a", -1)[:, 0])))
    else:
        assert known == pytest.approx(ev.style("a", -1)[3])


@pytest.mark.parametrize("method", ["scale", "stretch", "scale_to_fit_width", "apply_matrix", "ScaleInPlace"])
def test_expression_path_cannot_bake_a_live_capture_into_its_copied_points(pld_ir, method):
    a = P.Line(P.LEFT, P.RIGHT, expression_points=True, key="a")
    s = P.Scene(fps=10)
    t = P.ValueTracker(2.)
    s.add(a, t)
    args = {"ScaleInPlace": (t.value,), "scale": (t.value,), "stretch": (t.value, 0), "scale_to_fit_width": (2 * t.value,),
            "apply_matrix": ([[t.value, 0], [0, 1]],)}[method]
    s.play(P.ScaleInPlace(a, *args) if method == "ScaleInPlace" else getattr(a.animate, method)(*args))
    try:
        saved = a.copy()
    except DiagnosticError as e:
        assert e.code == "PLAY_READ_UNKNOWN" and "next_to" in str(e)
        saved = None
    if saved is not None:
        saved.node.key = "saved"
        s.play(P.Add(saved))
    s.play(t.animate.set_value(4))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert ev.points("a", -1)[-1, 0] == pytest.approx(2)
    if saved is not None:
        np.testing.assert_allclose(ev.points("saved", -1), ev.points("a", -1), atol=1e-9)


@pytest.mark.parametrize("turn", [True, False])
def test_a_copied_constant_endpoint_keeps_its_local_coordinates_and_its_proof(pld_ir, turn):
    line = P.Line(P.ORIGIN, P.RIGHT)
    g = P.VGroup(line, P.Dot().move_to(line.live.get_end()))
    s = P.Scene(fps=10)
    s.add(g)
    s.play(P.Rotate(line, angle=np.pi / 2) if turn else g.animate.shift(P.UP))
    copy = g.copy()
    copy[0].node.key, copy[1].node.key = "line", "end"
    s.play(P.Add(copy))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(center(ev, "end"), ev.points("line", -1)[-1], atol=1e-12)


def test_a_copied_live_endpoint_is_still_protected_against_a_base_edit():
    line = P.Line(P.ORIGIN, P.RIGHT)
    copy = P.VGroup(line, P.Dot().move_to(line.live.get_end())).copy()
    s = P.Scene(fps=10)
    s.add(copy)
    copy[0].shift(P.UP)
    s.wait(.1)
    with pytest.raises(DiagnosticError, match="get_end.*constant geometry"):
        s.to_wire()


def test_an_offstage_selection_holding_the_target_is_not_a_replacement_owner(pld_ir):
    old, new = P.Dot(), P.Dot(key="new")
    mate = P.Dot(P.RIGHT, key="mate")
    selection = P.VGroup(new, mate)
    s = P.Scene(fps=10)
    s.add(old, mate)
    s.play(P.ReplacementTransform(old, new))
    np.testing.assert_allclose(selection.get_center(), .5 * P.RIGHT, atol=1e-9)
    s.play(selection.animate.shift(P.UP))
    positions = new.get_center(), mate.get_center()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for key, pose in zip(("new", "mate"), positions):
        np.testing.assert_allclose(pose, center(ev, key), atol=1e-9)


@pytest.mark.parametrize("kind", ["group", "matrix", "matrix-late"])
def test_replace_an_entry_move_the_row_then_read_row_mate_and_occupant(pld_ir, kind):
    from palladion.ir.schema_fb import PropertyId
    from palladion.mobject import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    from .test_animate import Played

    with using_measure_provider(FakeStructures()):
        old, mate = P.Dot(P.LEFT), P.Dot(P.RIGHT, key="mate")
        new = P.Dot(P.DOWN, key="new")
        owner = P.VGroup(old, mate) if kind == "group" else P.MobjectMatrix([[old, mate]])
        initial = mate.get_center()
        row = owner if kind == "group" else owner.get_rows()[0]
        s = P.Scene(fps=10)
        s.add(owner)
        s.play(P.ReplacementTransform(old, new, key="swap"))
        if kind == "matrix-late":
            row = owner.get_rows()[0]
        s.play(row.animate(key="move").shift(P.UP))
        positions = row.get_center(), mate.get_center(), new.get_center(), row.copy().get_center()
        s.wait(.1)
        if kind == "group":
            ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
            left, right = center(ev, "new"), center(ev, "mate")
        else:
            ev = Played(s, "swap", "move")

            def move(key):
                return np.array(ev.model.value(ev.model.node(key), PropertyId.Translation, 20, ev.spans,
                                                unset=(0, 0, 0)))

            left, right = P.DOWN + move("new"), initial + move("mate")
        np.testing.assert_allclose(left, P.ORIGIN, atol=1e-9)
        np.testing.assert_allclose(right, initial + P.UP, atol=1e-9)
        np.testing.assert_allclose(positions, [(left + right) / 2, right, left, (left + right) / 2], atol=1e-9)


def test_replace_a_typeset_matrix_entry_then_move_its_row_and_column():
    from palladion.ir.schema_fb import PropertyId
    from palladion.mobject import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    from .test_animate import Played

    with using_measure_provider(FakeStructures()):
        owner = P.Matrix([[1, 2], [3, 4]], key="m")
        old, mate, below, other = owner.get_entries()
        row, column = owner.get_rows()[0], owner.get_columns()[0]
        new = P.MathTex("5", key="new").move_to(old)
        members = new, mate, below, other
        centers = np.array([m.get_center() for m in members])
        starts = np.array([m.node.translation for m in members])
        s = P.Scene(fps=10)
        s.add(owner)
        s.play(P.ReplacementTransform(old, new, key="swap"))
        s.play(row.animate(key="row").shift(P.UP))
        s.play(column.animate(key="column").shift(P.RIGHT))
        positions = np.array([m.get_center() for m in members])
        row_center = row.get_center()
        s.wait(.1)
        ev = Played(s, "swap", "row", "column")
        ends = [ev.model.value(ev.model.node(m.key), PropertyId.Translation, 30, ev.spans) for m in members]
        motion = np.array(ends) - starts
        np.testing.assert_allclose(motion, [P.UP + P.RIGHT, P.UP, P.RIGHT, P.ORIGIN], atol=1e-9)
        np.testing.assert_allclose(positions, centers + motion, atol=1e-9)
        np.testing.assert_allclose(row_center, positions[:2].mean(0), atol=1e-9)


def test_repeated_path_reads_do_not_freeze_later_cuts(pld_ir):
    a = P.Line(P.ORIGIN, P.RIGHT, key="a")
    s = P.Scene(fps=10)
    s.add(a)
    ends = []
    for move in (a.animate.shift(P.UP), P.Rotate(a, angle=np.pi / 2), a.animate.shift(P.RIGHT)):
        s.play(move)
        ends.append(a.get_end())
        np.testing.assert_allclose(a.get_end(), ends[-1], atol=1e-9)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for frame, end in enumerate(ends, 1):
        np.testing.assert_allclose(end, ev.points("a", 10 * frame)[-1], atol=1e-9)


def test_a_known_stroke_and_a_later_overwrite_survive_unknown_fill(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(P.expr.time() * .1 + .25)
    a = P.Dot(key="a")
    g = P.VGroup(a)
    s.add(g, t)
    s.play(a.animate.set_fill(opacity=t.value))
    s.play(a.animate.set_stroke(color=P.BLUE))
    stroke = a.get_stroke_color()
    s.play(g.animate.set_fill(opacity=.45))
    assert a.get_fill_opacity() == pytest.approx(.45)
    assert g.copy().get_fill_opacity() == pytest.approx(.45)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(stroke, ev.prop("a", "stroke_color", -1))
    assert ev.prop("a", "fill_opacity", -1) == [.45]


def test_an_unplayed_selection_can_change_after_reading_a_projected_row():
    s = P.Scene(fps=10)
    old = P.Dot()
    row = P.VGroup(old, P.Dot(P.RIGHT))
    s.add(row)
    s.play(P.ReplacementTransform(old, P.Dot(P.UP)))
    outer = P.VGroup(row)
    assert outer.get_y() == pytest.approx(.5)
    outer.add(P.Dot(5 * P.UP))
    assert outer.get_y() == pytest.approx(2.5)


def test_a_partial_paint_mark_cannot_hide_a_later_unresolved_write(pld_ir):
    s = P.Scene(fps=10)
    a, t = P.Dot(key="a"), P.ValueTracker(P.expr.time() * .1 + 2.)
    s.add(a, t)
    s.play(a.animate.set_stroke(width=t.value))
    s.play(a.animate.set_fill(opacity=.4), a.animate.set_stroke(opacity=.6))
    fill, stroke = a.get_fill_opacity(), a.get_stroke_opacity()
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        a.get_stroke_width()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert fill == pytest.approx(ev.prop("a", "fill_opacity", -1)[0])
    assert stroke == pytest.approx(ev.prop("a", "stroke_opacity", -1)[0])


@pytest.mark.parametrize("order", [False, True])
def test_parallel_cut_composes_disjoint_writes_on_a_carrier(pld_ir, order):
    a, b = P.Dot(key="a"), P.Dot(P.RIGHT, key="b")
    s = P.Scene(fps=10)
    s.add(a, b)
    edits = (a.animate.set_stroke(width=2.), P.VGroup(a, b).animate.shift(P.UP), P.FadeToColor(a, P.RED))
    s.play(*(edits[::-1] if order else edits))
    saved = a.copy()
    saved.node.key = "saved"
    s.play(P.Add(saved))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(center(ev, "saved"), center(ev, "a"), atol=1e-9)
    np.testing.assert_allclose(ev.style("saved", -1), ev.style("a", -1), atol=1e-9)


@pytest.mark.parametrize("kind", ["set_angle", "put_start_and_end_on"])
def test_a_line_captures_its_world_endpoints_after_a_move(pld_ir, kind):
    s = P.Scene(fps=10)
    line = P.Line(P.ORIGIN, P.RIGHT, key="line")
    s.add(line)
    s.play(line.animate.shift(P.UP))
    s.play(line.animate.set_angle(np.pi / 2) if kind == "set_angle" else
           line.animate.put_start_and_end_on(P.RIGHT, P.UP))
    pose = line.get_start(), line.copy().get_end()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(pose, ev.points("line", -1)[[0, -1]], atol=1e-9)


@pytest.mark.parametrize("kind", ["rotate", "color", "scale"])
def test_a_recorded_animation_does_not_read_an_unrelated_fill(pld_ir, kind):
    s = P.Scene(fps=10)
    a, t = P.Dot(P.UP, key="a"), P.ValueTracker(.25)
    s.add(a, t)
    s.play(a.animate.set_fill(opacity=t.value))
    s.play({"rotate": P.Rotate(a, about_point=P.ORIGIN), "color": P.FadeToColor(a, P.BLUE),
            "scale": P.ScaleInPlace(a, 2)}[kind])
    y = a.get_y()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert y == pytest.approx(center(ev, "a")[1])


def test_a_translation_capture_can_only_change_one_coordinate(pld_ir):
    s = P.Scene(fps=10)
    a, t = P.Dot(key="a"), P.ValueTracker(P.expr.time() * .1 + 2.)
    s.add(a, t)
    s.play(a.animate.shift((t.value, 1, 0)))
    s.play(a.animate.shift(P.UP))
    width, y = a.width, a.get_y()
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        a.get_x()
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        P.VGroup(a, P.Dot(P.LEFT)).get_width()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert width == pytest.approx(np.ptp(ev.points("a", -1)[:, 0]))
    assert y == pytest.approx(center(ev, "a")[1])


@pytest.mark.parametrize("kind", ["set_y", "move_to", "next_to", "shift"])
def test_a_typeset_keeps_its_size_when_its_binding_moves(kind):
    from palladion.mobject import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        a, t = P.MathTex("x"), P.ValueTracker(.25)
        width = a.width
        a.shift((t.value, 0, 0))
        s = P.Scene(fps=10)
        s.add(a, t)
        s.play(getattr(a.animate, kind)(1. if kind == "set_y" else P.RIGHT))
        assert a.width == pytest.approx(width)
        assert a.copy().get_y() == pytest.approx(1. if kind == "set_y" else 0.)
        s.wait(.1)
        assert s.to_wire()


def test_a_fade_captures_the_collections_previous_paint(pld_ir):
    s = P.Scene(fps=10)
    row = P.VGroup(P.Dot(key="a"))
    s.add(row)
    fade = row.animate.fade(.5)
    s.play(row.animate.set_fill(opacity=.6))
    s.play(fade)
    value = row.get_fill_opacity()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert ev.prop("a", "fill_opacity", -1) == pytest.approx([.3])
    assert value == pytest.approx(.3)


def test_a_selection_does_not_bake_away_its_members_rotated_frame(pld_ir):
    from palladion.core import Camera

    a = P.Square(key="a")
    owner = P.InWorld(a).rotate(np.pi / 2)
    s = P.Scene(fps=10)
    s.add(owner, P.Mobject(Camera()))
    s.play(P.VGroup(a).animate.shift(P.RIGHT))
    at, saved = a.get_center(), owner.copy().get_center()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(center(ev, "a"), P.RIGHT, atol=1e-9)
    for position in (at, saved):
        np.testing.assert_allclose(position, P.RIGHT, atol=1e-9)


@pytest.mark.parametrize("kind", ["matrix", "dict", "group"])
def test_copy_of_a_changed_slot_keeps_its_collection_and_paint(kind):
    from palladion.mobject import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        old, new = P.Dot(), P.Dot(P.UP)
        owner = (P.MobjectMatrix([[old]]) if kind == "matrix" else
                 P.VDict({"x": old}) if kind == "dict" else P.VGroup(old))
        s = P.Scene(fps=10)
        s.add(owner)
        s.play(owner.animate.set_fill(opacity=.45))
        s.play(P.ReplacementTransform(old, new))
        saved = owner.copy()
        assert type(saved) is type(owner)
        assert saved.get_fill_opacity() == pytest.approx(.45)
        assert owner.get_fill_opacity() == pytest.approx(.45)
        if kind == "matrix":
            assert saved.get_rows()[0][0] is saved.get_entries()[0]
            member = saved.get_entries()[0]
        else:
            member = saved["x"] if kind == "dict" else saved[0]
        assert member.get_y() == pytest.approx(1.)
        assert member is not new
        s.play(owner.animate.fade(.5))
        s.play(P.ReplacementTransform(new, P.Dot(P.DOWN)))
        assert owner.copy().get_fill_opacity() == pytest.approx(.225)
        assert member.get_y() == pytest.approx(1.)
        assert s.to_wire()


@pytest.mark.parametrize("declared", [False, True])
def test_capture_sees_the_typesets_automatic_centering(declared):
    from palladion.mobject import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        a = P.MathTex("x")
        if declared:
            a.declare_glyphs()
        s = P.Scene(fps=10)
        s.add(a)
        s.play(a.animate.move_to(P.RIGHT))
        np.testing.assert_allclose(a.get_center(), P.RIGHT, atol=1e-9)
        s.play(a.animate.scale(.7))
        np.testing.assert_allclose(a.copy().get_center(), P.RIGHT, atol=1e-9)


@pytest.mark.parametrize("action", ["ends", "size"])
def test_a_moved_binding_does_not_hide_a_constant_extent(pld_ir, action):
    a, t = P.Line(P.LEFT, P.RIGHT, key="a"), P.ValueTracker(.25)
    a.shift((t.value, 0, 0))
    s = P.Scene(fps=10)
    s.add(a, t)
    s.play(a.animate.put_start_and_end_on(P.ORIGIN, (.65, 1., 0)) if action == "ends" else
           a.animate.scale_to_fit_width(.65))
    size = a.width, a.height
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(size, np.ptp(ev.points("a", -1), axis=0)[:2], atol=1e-9)


def test_a_held_tracker_literal_is_not_a_live_snapshot(pld_ir):
    a, t = P.Dot(key="a"), P.ValueTracker(.25)
    s = P.Scene(fps=10)
    s.add(a, t)
    s.play(t.animate.increment_value(.1))
    s.play(a.animate.shift((t.value, 1., 0.)).set_fill(opacity=t.value))
    pose, saved = a.get_x(), a.copy()
    saved.node.key = "saved"
    s.play(P.Add(saved))
    s.play(t.animate.set_value(.8))
    s.wait(.1)
    # The control itself is still live and cannot be forced.
    with pytest.raises(DiagnosticError):
        float(t.value)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for name in ("a", "saved"):
        assert center(ev, name)[0] == pytest.approx(.35)
        assert pose == pytest.approx(center(ev, name)[0])
        assert ev.prop(name, "fill_opacity", -1) == pytest.approx([.35])


@pytest.mark.parametrize("order", [False, True])
def test_a_simultaneous_tracker_writer_never_supplies_an_arbitrary_prefix(pld_ir, order):
    a, t = P.Dot(key="a"), P.ValueTracker(.25)
    s = P.Scene(fps=10)
    s.add(a, t)
    moves = [a.animate.shift((t.value, 0., 0.)), t.animate.set_value(.85)]
    s.play(*(moves[::-1] if order else moves))
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        a.get_x()
    assert a.width == pytest.approx(.16)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "a")[0] == pytest.approx(.85)


def test_a_chain_paints_glyphs_declared_between_recording_and_play():
    from palladion.ir.schema_fb import PropertyId
    from palladion.mobject import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    from .test_animate import Played

    with using_measure_provider(FakeStructures()):
        a = P.MathTex("x", key="eq")
        paint = a.animate(key="paint").set_fill(opacity=.35)
        glyph = a.declare_glyphs()[0]
        glyph.node.key = "glyph"
        s = P.Scene(fps=10)
        s.add(a)
        s.play(paint)
        pose = glyph.get_fill_opacity(), a.copy().declare_glyphs()[0].get_fill_opacity()
        s.wait(.1)
        ev = Played(s, "paint")
        opacity = ev.model.value(ev.model.node("glyph"), PropertyId.FillOpacity, 10, ev.spans, unset=(1.,))[0]
        assert opacity == pytest.approx(.35)
        assert pose == pytest.approx((opacity, opacity))


def test_plain_values_at_a_cut_are_stable_even_when_the_binding_resumes(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(.25)
    a = P.Dot((t.value, 0, 0), key="a").set_fill(opacity=t.value)
    follower = P.Dot((t.value, 1., 0.), key="follower")
    s.add(a, follower, t)
    s.play(a.animate.shift(P.UP).set_fill(opacity=.6))
    first = follower.get_x()
    pos, opacity, points = a.get_center(), a.get_fill_opacity(), a.points
    assert isinstance(a.base.get_x(), P.expr.Expr) and isinstance(a.live.get_x(), P.expr.Expr)
    assert not isinstance(opacity, P.expr.Expr)
    s.play(t.animate.set_value(.85))
    later = a.get_x()
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(pos, center(ev, "a", 10), atol=1e-9)
    np.testing.assert_allclose(points, ev.points("a", 10), atol=1e-9)
    assert opacity == pytest.approx(ev.prop("a", "fill_opacity", 10)[0])
    assert later == pytest.approx(center(ev, "a")[0])
    assert first == pytest.approx(center(ev, "follower", 10)[0])


@pytest.mark.parametrize("driver", ["clock", "cycle"])
def test_unprovable_vector_keeps_every_symbolic_coordinate(driver):
    s = P.Scene(fps=10)
    a = P.ValueTracker(.25)
    b = P.ValueTracker(P.expr.time())
    if driver == "cycle":
        c = P.ValueTracker(b.value)
        b.set_value(c.value)
        s.add(c)
    dot = P.Dot((a.value, b.value, 0))
    s.add(dot, a, b)
    s.wait(.5)
    assert all(isinstance(v, P.expr.Expr) for v in dot.get_center()[:2])
    assert dot.get_x() == pytest.approx(.25)


def test_a_captured_control_follows_its_driver_only_until_the_cut(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(.25)
    u = P.ValueTracker(2 * t.value)
    v = P.ValueTracker(u.value + .1)
    a = P.Dot(key="a")
    s.add(a, t, u, v)
    s.play(t.animate.set_value(.4))
    s.play(a.animate.shift((v.value, 0., 0.)))
    pose = a.copy().get_x()
    s.play(t.animate.set_value(.9))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert pose == pytest.approx(center(ev, "a")[0])
    assert pose == pytest.approx(.9)


def test_an_implicit_control_set_at_a_line_leaves_the_film_before_it():
    t = P.ValueTracker(.25)
    a = P.Dot((t.value, 0, 0))
    s = P.Scene(fps=10)
    s.add(a)
    s.wait(.5)
    assert a.get_x() == pytest.approx(.25)
    t.set_value(.8)
    assert a.get_x() == pytest.approx(.8) and t.node.base("value")[0] == .25


def test_unknown_background_paint_refuses_only_its_own_opacity():
    a = P.Dot().set_stroke(opacity=.65)
    s = P.Scene(fps=10)
    s.add(a)
    s.play(a.animate.set_background_stroke(opacity=.2 * P.expr.time()))
    assert a.get_stroke_opacity() == pytest.approx(.65)
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        a.get_stroke_opacity(background=True)
    s.play(a.animate.set_background_stroke(opacity=1.).fade(.5))
    assert a.copy().get_stroke_opacity(True) == pytest.approx(.5)


def test_slot_projection_rebinds_companion_selections_without_reparenting():
    old, new = P.Dot(), P.Dot(P.RIGHT)
    row = P.VGroup(old)
    companion = P.VGroup(old)
    row.by_name = {"pair": ([P.VGroup(companion), companion],)}
    row.columns = np.empty(1, dtype=object)
    row.columns[0] = P.VGroup(old)
    s = P.Scene(fps=10)
    s.add(row)
    s.play(P.ReplacementTransform(old, new))
    s.play(new.animate.shift(P.UP))
    saved = row.copy()
    nested, same = saved.by_name["pair"][0]
    assert nested[0] is same and same[0] is saved[0]
    assert saved.columns[0][0] is saved[0]
    assert same[0] is not new and companion[0] is old
    np.testing.assert_allclose(same[0].get_center(), P.UR)
    assert not new._parents
    assert s.to_wire()


def test_cut_proves_fill_before_python_selects_the_visible_paint():
    t = P.ValueTracker(.25)
    a = P.Dot().set_fill(P.BLACK, opacity=t.value).set_stroke(P.RED, width=1, opacity=.7)
    s = P.Scene(fps=10)
    s.add(a, t)
    s.play(t.animate.set_value(0))
    assert a.get_color() == a.color == P.RED
    assert a.get_opacity() == pytest.approx(.7)
    assert a.get_fill_color() is a.fill_color is None
    assert a.get_style(simple=True)["fill_color"] is None
    assert a.get_style()["fill_color"] == [None]
    s.play(t.animate.set_value(.4))
    assert a.get_color() == P.BLACK
    assert a.get_opacity() == pytest.approx(.4)


@pytest.mark.parametrize("width", [False, True])
def test_cut_proves_stroke_before_width_opacity_and_black_checks(width):
    t = P.ValueTracker(.25)
    a = P.Dot().set_fill(P.RED, opacity=.7).set_stroke(P.BLACK, width=t.value if width else 2, opacity=t.value)
    a.set_background_stroke(color=P.BLACK, opacity=t.value)
    s = P.Scene(fps=10)
    s.add(a, t)
    s.play(t.animate.set_value(0))
    assert a.get_colors() == [P.RED]
    assert a.get_stroke_color() is a.stroke_color is None
    assert a.get_stroke_color(background=True) is None
    style = a.get_style()
    assert style["background_stroke_color"] == style["stroke_color"] == [None]
    assert style["stroke_opacity"] == style["background_stroke_opacity"] == 0
    s.play(t.animate.set_value(.4))
    assert a.get_colors() == [P.BLACK]


def test_unproved_style_keeps_its_symbolic_components():
    t = P.ValueTracker(.25)
    a = P.Dot().set_fill(P.RED, opacity=t.value).set_stroke(P.BLACK, opacity=P.expr.time())
    s = P.Scene(fps=10)
    s.add(a, t)
    s.play(t.animate.set_value(.45))
    style = a.get_style(simple=True)
    assert isinstance(style["stroke_opacity"], P.expr.Expr)
    assert isinstance(style["fill_opacity"], P.expr.Expr)
    assert a.get_fill_opacity() == pytest.approx(.45)


def test_nested_numeric_line_read_consumes_the_proved_angle():
    t = P.ValueTracker(.25)
    a = P.Line(P.ORIGIN, (1, t.value, 0), expression_points=True)
    s = P.Scene(fps=10)
    s.add(a, t)
    s.play(t.animate.set_value(.7))
    assert a.get_slope() == pytest.approx(.7)
    np.testing.assert_allclose(a.get_gradient_start_and_end_points(), [[1, 0, 0], [0, .7, 0]], atol=1e-9)


@pytest.mark.parametrize("moved", [False, True])
def test_a_mixed_selection_does_not_take_an_offstage_control(moved):
    s = P.Scene(fps=10)
    a = P.Dot()
    s.add(a)
    if moved:
        s.play(a.animate.shift(P.UP))
    else:
        s.wait(.5)
    t = P.ValueTracker(2)
    b = P.Dot((t.value, 0, 0))
    point = P.VGroup(a, b).get_center()
    t.set_value(3)
    assert isinstance(point[0], P.expr.Expr)
    s.play(P.Add(b))
    assert b.get_x() == pytest.approx(3)
    t.set_value(4)  # the film's now, and set at this line
    assert b.get_x() == pytest.approx(4) and t.node.base("value")[0] == 3


def test_implicit_dependency_follows_the_scene_not_other_selection_members():
    s = P.Scene(fps=10)
    t = P.ValueTracker(.25)
    u = P.ValueTracker(2 * t.value)
    a = P.Dot((u.value, 0, 0))
    s.add(a)
    s.wait(.5)
    extra = P.ValueTracker(3)
    b = P.Dot((0, extra.value, 0))
    point = P.VGroup(a, b).get_center()
    assert all(isinstance(v, P.expr.Expr) for v in point[:2])
    extra.set_value(4)
    assert a.get_x() == pytest.approx(.5)
    assert extra.node.base("value")[0] == 4  # the film does not read it
    t.set_value(.4)
    assert a.get_x() == pytest.approx(.8) and t.node.base("value")[0] == .25
