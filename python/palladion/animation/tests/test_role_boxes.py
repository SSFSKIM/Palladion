"""What is placed by the live box of an object follows the drawing that is seen while a Transform changes it."""

from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.morph import Transform
from palladion.rate import linear, there_and_back

from .golden import drawers
from .ink import corners, ink, middle, run
from .test_transform_typeset_build import daemon, release  # noqa: F401 (fixtures)


def test_collection_tracks_new_members_but_another_list_keeps_its_own(release, pld_ir, tmp_path):
    member = P.Square()
    group = P.VGroup(member)
    other = P.VGroup(member, P.Square().shift(6 * P.RIGHT))
    marker = P.Dot(key="marker").move_to(group.live.get_center())
    separate = P.Dot(key="other").move_to(other.live.get_center())
    s = P.Scene(fps=10)
    s.add(group, other[1], marker, separate)
    target = P.VGroup(P.Square().shift(2 * P.LEFT), P.Square().shift(4 * P.RIGHT))
    s.timeline = P.Sequential(
        Transform(group, target, rate_func=linear),
        group.animate(rate_func=linear).shift(P.UP),
        P.Wait(.1))
    ev = run(s, tmp_path, pld_ir)
    for f in range(21):
        t, y = min(f / 10, 1.), max(0., f / 10 - 1.)
        for key, expected in (("marker", [t, y, 0.]), ("other", [3 - t, y / 2, 0.])):
            np.testing.assert_allclose(middle(ev, f, key), expected, atol=1e-6, err_msg=f"{key} frame {f}")


def test_collection_still_tracks_a_member_transformed_on_its_own(release, pld_ir, tmp_path):
    member = P.Square()
    group = P.VGroup(member, P.Square().shift(4 * P.RIGHT))
    marker = P.Dot(key="marker").move_to(group.live.get_center())
    s = P.Scene(fps=10)
    s.add(group, marker)
    s.timeline = P.Sequential(
        Transform(group, group.copy().shift(P.UP), rate_func=linear),
        Transform(member, P.Square().shift(P.UP + 2 * P.RIGHT), rate_func=linear),
        P.Wait(.1))
    ev = run(s, tmp_path, pld_ir)
    for f in range(21):
        expected = [2 + max(0., f / 10 - 1.), min(f / 10, 1.), 0.]
        np.testing.assert_allclose(middle(ev, f, "marker"), expected, atol=1e-6, err_msg=f"frame {f}")


def test_outer_collection_tracks_expansion_only_through_the_list_it_holds(release, pld_ir, tmp_path):
    member = P.Square()
    inner = P.VGroup(member)
    right = P.Square().shift(6 * P.RIGHT)
    outer, separate = P.VGroup(inner, right), P.VGroup(member, right)
    s = P.Scene(fps=10)
    s.add(outer, P.Dot(key="outer").move_to(outer.live.get_center()),
          P.Dot(key="separate").move_to(separate.live.get_center()))
    target = P.VGroup(P.Square().shift(2 * P.RIGHT), P.Square().shift(4 * P.LEFT))
    s.timeline = P.Sequential(Transform(inner, target, rate_func=linear), P.Wait(.1))
    ev = run(s, tmp_path, pld_ir)
    for f in range(11):
        for key, x in (("outer", 3 - 2 * f / 10), ("separate", 3 + f / 10)):
            assert middle(ev, f, key)[0] == pytest.approx(x, abs=1e-6), (key, f)


def test_expanded_collection_tracks_a_later_transform_of_a_sibling(release, pld_ir, tmp_path):
    left = P.Square()
    group = P.VGroup(left, P.VGroup(P.Square().shift(10 * P.RIGHT)))
    s = P.Scene(fps=10)
    s.add(group, P.Dot(key="marker").move_to(group.live.get_center()))
    target = P.VGroup(P.Square(), P.VGroup(P.Square().shift(10 * P.RIGHT), P.Square().shift(20 * P.RIGHT)))
    s.timeline = P.Sequential(
        Transform(group, target, rate_func=linear),
        Transform(left, P.Square().shift(4 * P.RIGHT), rate_func=linear),
        P.Wait(.1))
    ev = run(s, tmp_path, pld_ir)
    for f in range(21):
        x = 5 + 5 * min(f / 10, 1.) + 2 * max(0., f / 10 - 1.)
        assert middle(ev, f, "marker")[0] == pytest.approx(x, abs=1e-6), f


def test_an_empty_branch_contributes_only_from_its_own_first_drawing(release, pld_ir, tmp_path):
    empty = P.VGroup()
    group = P.VGroup(empty, P.Square().shift(6 * P.RIGHT))
    s = P.Scene(fps=10)
    s.add(group, P.Dot(key="marker").move_to(group.live.get_center()))
    s.timeline = P.Sequential(
        Transform(group, group.copy(), rate_func=linear),
        Transform(empty, P.VGroup(P.Square().shift(2 * P.RIGHT)), rate_func=linear),
        P.Wait(.1))
    ev = run(s, tmp_path, pld_ir)
    # The new square grows from a point at the origin; before its cut
    # there is no point there to bring into the collection's bounds.
    for f in range(21):
        expected = 6 if f < 10 else (7 + (f - 10) / 10) / 2
        assert middle(ev, f, "marker")[0] == pytest.approx(expected, abs=1e-6), f


def test_and_a_frame_alone_before_it_comes_knows_nothing_of_it(pld_ir, tmp_path) -> None:
    from palladion.core.tests.test_one_frame import keys

    empty = P.VGroup()
    group = P.VGroup(empty, P.Square())
    s = P.Scene(fps=10)
    s.add(group, P.Dot().move_to(group.live.get_center()))
    s.wait(.3)
    s.play(Transform(empty, P.VGroup(P.Square().shift(P.RIGHT))), run_time=.3)
    whole = keys(s.to_wire(), tmp_path)
    assert [f for f, want in enumerate(whole) if keys(s.to_wire(at=Fraction(f, 10)), tmp_path, "--frames", f"{f}:{f + 1}") != [want]] == []


def test_empty_collection_cannot_silently_freeze_a_live_attachment():
    with pytest.raises(NotImplementedError, match="TRANSFORM_LIVE.*empty"):
        P.Dot().move_to(P.VGroup().live.get_center())


@pytest.mark.parametrize("lag", [0., .5, 1.])
@pytest.mark.parametrize("second", [False, True])
def test_live_cell_tracks_each_glyph_through_a_row_move(second, lag, release, pld_ir, tmp_path):
    matrix = P.Matrix([[1, 4], [2, 5]], key="grid")
    cell = matrix.get_entries()[0]
    marker = P.Dot(key="marker").move_to(cell.live.get_center())
    target = P.MathTex("12").move_to(2 * P.RIGHT)
    row = matrix.get_rows()[0]
    s = P.Scene(fps=10)
    s.add(matrix, marker)
    steps = [Transform(cell, target, rate_func=linear, lag_ratio=lag),
             row.animate(rate_func=linear).shift(P.UP)]
    if second:
        steps += [Transform(cell, P.MathTex("3").move_to(2 * P.LEFT), rate_func=linear, lag_ratio=lag),
                  row.animate(rate_func=linear).shift(P.DOWN)]
    s.timeline = P.Sequential(*steps, P.Wait(.2))
    ev = run(s, tmp_path, pld_ir)

    def dot(f):
        return middle(ev, f, "marker")

    for f in range(10 * len(steps) + 1):
        assert ink(ev, f, cell)
        np.testing.assert_allclose(dot(f), middle(ev, f, cell), atol=2e-6, err_msg=f"frame {f}")
    np.testing.assert_allclose(dot(20) - dot(10), P.UP, atol=1e-6)
    if second:
        np.testing.assert_allclose(dot(40) - dot(30), P.DOWN, atol=1e-6)


@pytest.mark.parametrize("start, target, rate", [("12", "3", linear), ("1", "12", there_and_back)])
def test_alignment_glyphs_do_not_become_permanent_members(start, target, rate, release, pld_ir, tmp_path):
    cell = P.MathTex(start)
    follower = P.Dot(key="marker").move_to(cell.live.get_center())
    second = Transform(cell, P.MathTex("3").shift(P.DOWN), lag_ratio=1.)
    s = P.Scene(fps=10)
    s.add(cell, follower)
    s.timeline = P.Sequential(Transform(cell, P.MathTex(target).shift(P.UP), rate_func=rate), second, P.Wait(.1))
    ev = run(s, tmp_path, pld_ir)
    # The second change takes one glyph to one. If the glyph the first one left as nothing
    # stayed a part, what is held would grow for ever.
    assert len(drawers(second)) == 1
    [(_, _, look)] = ink(ev, 15, cell)
    assert look[3] == pytest.approx(1., abs=1e-7)


def test_path_alignment_is_not_a_permanent_extra_member(release, pld_ir, tmp_path):
    group = P.VGroup(P.Square().shift(P.LEFT), P.Square().shift(P.RIGHT))
    marker = P.Dot(key="marker").move_to(group.live.get_center())
    second = P.Transform(group, P.VGroup(P.Square().shift(P.UP)), lag_ratio=1., rate_func=linear)
    s = P.Scene(fps=10)
    s.add(group, marker)
    s.timeline = P.Sequential(P.Transform(group, P.VGroup(P.Square())), second, P.Wait(.1))
    ev = run(s, tmp_path, pld_ir)
    assert len(drawers(second)) == 1
    for f in range(10, 21):
        assert middle(ev, f, "marker")[1] == pytest.approx((f - 10) / 10, abs=1e-6)
    assert len(ink(ev, 15, group)) == 1


@pytest.fixture
def film(tmp_path, pld_ir):
    return lambda scene: run(scene, tmp_path, pld_ir)


def shapes(*x, y=0.):
    return P.VGroup(*(P.Square(1., fill_opacity=1).shift((k, y, 0)) for k in x))


def grown():
    a = shapes(-2)
    return a, [(a, shapes(-3, 0, 3))]


def of_a_group():
    a = P.VGroup(shapes(-2, 0), shapes(2))
    return a, [(a, shapes(0)), (a, shapes(-2, 0, 2, y=1))]


def of_one_that_grew_by_itself():
    a = shapes(-1, 1)
    return a, [(a[0], shapes(-1, 0)), (a, shapes(-2, 0, 2, y=1))]


@pytest.mark.parametrize("history", (grown, of_a_group, of_one_that_grew_by_itself))
@pytest.mark.parametrize("how", ("line", "play"))
@pytest.mark.parametrize("edit, to", ((lambda x: x.next_to(P.ORIGIN, P.UP, buff=0), lambda lo: (-.5, 0)), (lambda x: x.shift(P.RIGHT), lambda lo: lo + (1, 0))))
def test_an_edit_of_a_part_goes_by_its_own_box_and_not_by_what_the_whole_drew_beside_it(film, history, how, edit, to) -> None:
    def boxes(edits):
        a, changes = history()
        s = P.Scene(fps=10)
        s.add(a)
        for x, to in changes:
            s.play(P.Transform(x, to), run_time=.2)
        if edits and how == "line":
            edit(a[0])
        elif edits:
            s.play(edit(a[0].animate), run_time=.1)
        ends = P.Dot(radius=.01), P.Dot(radius=.01)
        s.add(*(d.move_to(a[0].live.get_corner(c)) for d, c in zip(ends, (P.DL, P.UR))))
        s.wait(.1)
        ev = film(s)
        f = len(ev.frames) - 1
        squares = [c for _, p, _ in ink(ev, f) if np.ptp(c := corners(p), axis=0)[0] > .5]  # all but the dots
        return sorted(np.round(c[0, :2], 6).tolist() for c in squares), [middle(ev, f, d)[:2] for d in ends]

    (was, (lo, hi)), (now, (low, high)) = boxes(False), boxes(True)
    assert np.allclose(hi - lo, 1, atol=1e-6) and np.allclose(high - low, 1, atol=1e-6)  # one square, the part's own
    assert np.allclose(low, to(lo), atol=1e-6)
    assert np.allclose([x for x in was if x not in now], [lo], atol=1e-5) and np.allclose([x for x in now if x not in was], [low], atol=1e-5)


def test_a_paint_reaches_what_was_drawn_beside_a_part_that_a_change_had_added(film) -> None:
    a, changes = of_one_that_grew_by_itself()
    s = P.Scene(fps=10)
    s.add(a)
    for x, to in changes:
        s.play(P.Transform(x, to), run_time=.2)
    a.set_color(P.RED)
    s.wait(.1)
    ev = film(s)
    drawn = [look[:3] for *_, look in ink(ev, len(ev.frames) - 1, a)]
    assert len(drawn) == 3 and np.allclose(drawn, P.RED.to_rgb(), atol=1e-6)
