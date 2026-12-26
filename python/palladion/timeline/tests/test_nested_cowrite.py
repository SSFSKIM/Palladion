"""Two writers of one object at once in one play, at least one of them nested in a group or a
branch of the play (C3 V3; the native contract's joins and relationships,
docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md): each
writer keeps its own channel, whichever is listed first, and the scene builds without a
warning. Expected frames are each writer's own motion,
evaluated in the package at 30 fps."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion import timeline as TL
from palladion.animation.tests.golden import Evaluated

ORDERS = pytest.mark.parametrize("reverse", [False, True], ids=["listed", "reversed"])


def _quiet(make):
    """`make()` run with every warning recorded: a legal composition builds without one."""
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        out = make()
    assert not got, [str(w.message) for w in got]
    return out


def _box(ev, key, f):
    pts = ev.points(key, f)[:, :2]
    lo, hi = pts.min(axis=0), pts.max(axis=0)
    return [*(lo + hi) / 2, *(hi - lo)]


def _channels(ev):
    """Per frame: visibility, then (when visible) the box and the drawn style, for every keyed node."""
    return [[(ev.visible(k, f), *((_box(ev, k, f), ev.style(k, f).tolist()) if ev.visible(k, f) else ()))
             for k in sorted(ev.ids)] for f in range(len(ev.frames))]


def _both_orders(pld_ir, tmp_path, make):
    """The scene `make(reverse)` builds, listed and reversed, evaluated without a warning; the two
    draw the same frames. Returns the listed one."""
    runs = [_quiet(lambda r=r: Evaluated(pld_ir.exe, make(r), tmp_path, name=f"r{r}")) for r in (False, True)]
    assert _channels(runs[0]) == _channels(runs[1])
    return runs[0]


def _cells():
    return P.VGroup(*[P.Square(side_length=0.5, stroke_width=1.5, fill_color=P.BLUE, fill_opacity=0.0, key=f"c{3 * i + j}")
                      .move_to([0.5 * i, 0.5 * j, 0]) for i in range(3) for j in range(3)])


def _fill(g):
    return P.LaggedStart(*[c.animate.set_fill(opacity=0.35) for c in g], lag_ratio=0.15, run_time=1.3)


def _scene(timeline, *added):
    s = TL.Scene(fps=30)
    s.add(*added)
    s.timeline = timeline
    return s


def _triples(reverse):
    g = _cells()
    lag, fade = _fill(g), P.FadeIn(g, run_time=1.3)
    return _scene(TL.Sequential(TL.Parallel(fade, lag) if reverse else TL.Parallel(lag, fade), TL.Wait(0.5)), g)


def test_s03_triples_shape_fills_each_cell_under_the_fade_in_either_order(pld_ir, tmp_path) -> None:
    """Nine cells, a LaggedStart of `.animate.set_fill(opacity=0.35)` beside a FadeIn of the cells,
    both 1.3 s: each cell's fill rises to 0.35 in its own lagged window (0.5909 s, starting 0.15 of
    that apart) and the fade multiplies the whole cell, so the drawn fill is their product and the
    stroke the fade's alone; every cell ends filled to 0.35 and opaque."""
    ev = _both_orders(pld_ir, tmp_path, _triples)
    assert len(ev.frames) == 55
    d = 1.3 / (1 + 0.15 * 8)
    for f in range(54):
        t = f / 30
        fade = P.smooth(min(t / 1.3, 1))
        for m in range(9):
            own = P.smooth(min(max((t - 0.15 * d * m) / d, 0), 1))
            assert ev.visible(f"c{m}", f)
            np.testing.assert_allclose(ev.style(f"c{m}", f)[[3, 7]], [0.35 * own * fade, fade], atol=1e-9,
                                       err_msg=f"cell {m}, frame {f}")


def _indicate(t):
    """The drawn size of a radius-1 circle under a default Indicate at progress `t`."""
    return 2 * (1 + 0.2 * R.there_and_back(min(max(t, 0), 1)))


def _check_circle(ev, size, alpha, gone):
    for f in range(len(ev.frames)):
        if f >= gone:
            assert not ev.visible("b", f), f
            continue
        assert ev.visible("b", f), f
        np.testing.assert_allclose(_box(ev, "b", f), [0, 0, size(f), size(f)], atol=1e-9, err_msg=f)
        assert ev.style("b", f)[7] == pytest.approx(alpha(f), abs=1e-9), f


def _remover(reverse):
    a, b = P.Square(key="a"), P.Circle(key="b")
    items = (P.Succession(P.FadeOut(b), TL.Wait(1)), P.Indicate(b, run_time=2))
    return _scene(TL.Sequential(P.AnimationGroup(*(items[::-1] if reverse else items))), a, b)


def test_a_fade_out_in_a_succession_beside_a_longer_indication_composes_while_it_fades(pld_ir, tmp_path) -> None:
    """The Indicate scales the circle over its 2 s while the FadeOut, the Succession's first 1 s,
    takes its opacity to 0; the circle is off the screen after the group."""
    ev = _both_orders(pld_ir, tmp_path, _remover)
    assert len(ev.frames) == 61
    for f in range(30):
        np.testing.assert_allclose(_box(ev, "b", f), [0, 0, _indicate(f / 60), _indicate(f / 60)], atol=1e-9)
        assert ev.style("b", f)[7] == pytest.approx(1 - P.smooth(f / 30), abs=1e-9), f
    assert not ev.visible("b", 60)


def test_a_faded_out_object_stays_off_while_another_writer_runs_on(pld_ir, tmp_path) -> None:
    """A nested member's end edge is its own end: the FadeOut's circle is
    off from 1 s while the Indicate runs on to 2 s, as the same two drawn as branches of a
    Parallel."""
    ev = _both_orders(pld_ir, tmp_path, _remover)
    assert [f for f in range(30, 61) if ev.visible("b", f)] == []
    a, b = P.Square(key="a"), P.Circle(key="b")
    branches = Evaluated(pld_ir.exe, _scene(TL.Sequential(TL.Parallel(TL.Sequential(P.FadeOut(b), TL.Wait(1)),
                                                                      P.Indicate(b, run_time=2))), a, b),
                         tmp_path, name="branches")
    assert _channels(ev) == _channels(branches)


def test_a_return_after_a_nested_removal_is_not_undone_at_the_groups_end(pld_ir, tmp_path) -> None:
    """FadeOut then FadeIn of the circle in a Succession beside a 3 s Indicate of it: the circle
    fades out over 1 s, back in over the next, and stays on to the end, the FadeOut's removal
    standing at its own end rather than at the group's, after the FadeIn brought it back."""
    def make(reverse):
        a, b = P.Square(key="a"), P.Circle(key="b")
        items = (P.Succession(P.FadeOut(b), P.FadeIn(b)), P.Indicate(b, run_time=3))
        return _scene(TL.Sequential(P.AnimationGroup(*(items[::-1] if reverse else items)), TL.Wait(0.5)), a, b)

    ev = _both_orders(pld_ir, tmp_path, make)
    assert len(ev.frames) == 106
    for f in range(len(ev.frames)):
        alpha = 1 - P.smooth(f / 30) if f < 30 else P.smooth(min((f - 30) / 30, 1))
        assert ev.visible("b", f) or alpha == 0, f
        assert ev.style("b", f)[7] == pytest.approx(alpha, abs=1e-9), f


@pytest.mark.parametrize("change, first", [(P.ReplacementTransform, ["t"]), (P.FadeTransform, ["a", None]),
                                           (P.TransformMatchingShapes, ["a", "t"])], ids=lambda v: getattr(v, "__name__", ""))
@pytest.mark.parametrize("nested", [True, False], ids=["succession", "group"])
def test_a_replacement_in_a_group_hands_over_with_no_frame_between(pld_ir, tmp_path, change, first, nested) -> None:
    """The square turns into the circle over 1 s beside a 2 s Indicate. The circle of a
    ReplacementTransform is seen from the first frame, the square never; the other two fade the
    square (a FadeTransform a stand-in with it) while the circle comes, and leave the circle alone
    at the change's own end in a Succession, at the group's end as its direct member (Manim's
    cleanup)."""
    a, t = P.Square(key="a"), P.Circle(key="t").shift(P.RIGHT * 2)
    c = P.Triangle(key="c").shift(P.LEFT * 3)
    m = change(a, t)
    group = P.AnimationGroup(P.Succession(m, TL.Wait(1)) if nested else m, P.Indicate(c, run_time=2))
    ev = Evaluated(pld_ir.exe, _scene(TL.Sequential(group, TL.Wait(0.5)), a, c), tmp_path)
    for f in range(len(ev.frames)):
        assert ev.drawn(f) == [*(first if f < (30 if nested else 60) else ["t"]), "c"], f


@ORDERS
@pytest.mark.parametrize("change", [P.ReplacementTransform, P.TransformFromCopy, P.FadeTransform,
                                    P.TransformMatchingShapes], ids=lambda c: c.__name__)
def test_an_object_leaves_its_place_as_another_arrives_in_it(pld_ir, tmp_path, change, reverse) -> None:
    """The square turns into the circle while the star turns into the square: the circle goes from
    the square's place to its own, and at the end the square stands where it stood."""
    a, b, x = P.Square(key="a").shift(3 * P.LEFT), P.Circle(key="b").shift(3 * P.RIGHT), P.Star(key="x").shift(P.UP)
    changes = [P.ReplacementTransform(a, b), change(x, a)]
    ev = _quiet(lambda: Evaluated(pld_ir.exe, _scene(TL.Sequential(
        TL.Parallel(*(changes[::-1] if reverse else changes)), TL.Wait(0.5)), a, x), tmp_path))
    for f in range(len(ev.frames)):
        assert _box(ev, "b", f)[:2] == pytest.approx([-3 + 6 * P.smooth(min(f / 30, 1)), 0], abs=1e-6), f
        if f >= 30:
            assert ev.visible("a", f) and ev.visible("x", f) == (change is P.TransformFromCopy), f
            assert _box(ev, "a", f) == pytest.approx([-3, 0, 2, 2]), f


@pytest.mark.parametrize("form", ["group", "parallel", "flat"])
def test_an_indication_and_a_fade_of_one_object_compose_whether_apart_or_together(pld_ir, tmp_path, form) -> None:
    """Indicate for 1 s with a FadeOut of the same circle after it (in a Succession or a branch
    Sequential) or beside it at the play's own level: the size follows the Indicate, the
    opacity the fade, and the circle is off after the fade."""
    def make(reverse):
        a, b = P.Square(key="a"), P.Circle(key="b")
        if form == "group":
            items = (P.Succession(TL.Wait(1), P.FadeOut(b)), P.Indicate(b, run_time=1))
        elif form == "parallel":
            items = (TL.Sequential(TL.Wait(1), P.FadeOut(b)), P.Indicate(b, run_time=1))
        else:
            items = (P.FadeOut(b), P.Indicate(b))
        items = items[::-1] if reverse else items
        return _scene(TL.Sequential(P.AnimationGroup(*items) if form == "group" else TL.Parallel(*items)), a, b)

    ev = _both_orders(pld_ir, tmp_path, make)
    start = 0 if form == "flat" else 30
    assert len(ev.frames) == start + 31
    _check_circle(ev, lambda f: _indicate(f / 30), lambda f: 1 - P.smooth(min(max((f - start) / 30, 0), 1)),
                  gone=start + 30)


@ORDERS
def test_a_member_and_its_collection_moved_at_once_each_move_it(pld_ir, tmp_path, reverse) -> None:
    """Indicating each member (in a LaggedStart) while the group holding them shifts: each swells about
    where the shift has it, in either order."""
    a, b = P.Square(key="a"), P.Circle(key="b")
    g = P.VGroup(a, b)
    items = (P.LaggedStart(P.Indicate(a), P.Indicate(b)), g.animate.shift(P.UP))
    ev = Evaluated(pld_ir.exe, _scene(TL.Sequential(TL.Parallel(*(items[::-1] if reverse else items))), g), tmp_path)
    for f in range(31):
        for key in ("a", "b"):
            assert ev.prop(key, "translation", f)[:2] == pytest.approx([0, P.smooth(f / 30)], abs=1e-6), (key, f)
    assert ev.prop("a", "scale", 15)[0] == pytest.approx(1.2, abs=.01)


def _mp(reverse: bool):
    sq = P.Square(side_length=1.0, key="sq")
    path = P.Line(P.LEFT * 2, P.RIGHT * 2)
    fade, move = P.FadeIn(sq, run_time=1), P.MoveAlongPath(sq, path, run_time=1)
    play = TL.Parallel(P.LaggedStart(move), fade) if reverse else TL.Parallel(P.LaggedStart(fade), move)
    return _scene(TL.Sequential(play, TL.Wait(0.5)))


def test_a_nested_fade_and_a_move_along_a_path_compose_whichever_is_nested(pld_ir, tmp_path) -> None:
    """A FadeIn nested in a LaggedStart beside a MoveAlongPath of the same square, or the move
    nested beside the fade: the square crosses the path with `smooth` while it fades in."""
    ev = _both_orders(pld_ir, tmp_path, _mp)
    assert len(ev.frames) == 46
    for f in range(45):
        p = P.smooth(min(f / 30, 1))
        np.testing.assert_allclose(_box(ev, "sq", f), [-2 + 4 * p, 0, 1, 1], atol=1e-9, err_msg=f)
        assert ev.style("sq", f)[7] == pytest.approx(p, abs=1e-9), f


def test_a_flash_beside_a_fade_of_another_object_leaves_the_fade_alone(pld_ir, tmp_path) -> None:
    def make(reverse):
        sq = P.Square(key="sq")
        items = (P.Flash(P.ORIGIN), P.FadeIn(sq))
        return _scene(TL.Sequential(P.AnimationGroup(*(items[::-1] if reverse else items)), TL.Wait(0.5)), sq)

    ev = _both_orders(pld_ir, tmp_path, make)
    for f in range(len(ev.frames)):
        np.testing.assert_allclose(_box(ev, "sq", f), [0, 0, 2, 2], atol=1e-9)
        assert ev.style("sq", f)[7] == pytest.approx(P.smooth(min(f / 30, 1)), abs=1e-9), f


def test_rebuilding_a_group_holding_a_change_of_speed_is_the_same_build_each_time(monkeypatch) -> None:
    """A group holding a ChangeSpeed (a fresh stand-in each build) built three times: the same
    wire each time, nothing added to the authored group, and no earlier compile kept alive."""
    import gc
    import weakref

    from palladion.timeline.compile import Compiler

    made: list = []
    init = Compiler.__init__

    def record(self, *args, **kwargs):
        made.append(weakref.ref(self))
        init(self, *args, **kwargs)

    monkeypatch.setattr(Compiler, "__init__", record)
    a, b = P.Square(), P.Circle()
    group = P.AnimationGroup(P.ChangeSpeed(a.animate.shift(P.UP), speedinfo={.5: 2.}), P.FadeIn(b))
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(group)
    wires, keys = [], []
    for _ in range(3):
        wires.append(s.to_wire())
        keys.append(set(vars(group)))
    gc.collect()
    assert len(set(wires)) == 1 and keys[0] == keys[-1]
    assert len(made) >= 3 and all(r() is None for r in made[:-1]), [r() is None for r in made]
