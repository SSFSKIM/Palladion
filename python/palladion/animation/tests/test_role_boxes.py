"""Existing live attachments follow the displayed drawing, not the hidden endpoints."""

import numpy as np
import pytest

import palladion as P
from palladion.morph import Transform
from palladion.rate import linear, there_and_back

from .test_transform_owned_build import _run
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
    ev = _run(s, tmp_path, pld_ir)
    for f in range(21):
        t, y = min(f / 10, 1.), max(0., f / 10 - 1.)
        for key, expected in (("marker", [t, y, 0.]), ("other", [3 - t, y / 2, 0.])):
            pts = ev.points(key, f)
            np.testing.assert_allclose((pts.min(0) + pts.max(0)) / 2, expected, atol=1e-6,
                                       err_msg=f"{key} frame {f}")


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
    ev = _run(s, tmp_path, pld_ir)
    for f in range(21):
        pts = ev.points("marker", f)
        expected = [2 + max(0., f / 10 - 1.), min(f / 10, 1.), 0.]
        np.testing.assert_allclose((pts.min(0) + pts.max(0)) / 2, expected, atol=1e-6, err_msg=f"frame {f}")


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
    ev = _run(s, tmp_path, pld_ir)
    for f in range(11):
        for key, x in (("outer", 3 - 2 * f / 10), ("separate", 3 + f / 10)):
            pts = ev.points(key, f)
            assert (pts[:, 0].min() + pts[:, 0].max()) / 2 == pytest.approx(x, abs=1e-6), (key, f)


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
    ev = _run(s, tmp_path, pld_ir)
    for f in range(21):
        pts = ev.points("marker", f)
        x = 5 + 5 * min(f / 10, 1.) + 2 * max(0., f / 10 - 1.)
        assert (pts[:, 0].min() + pts[:, 0].max()) / 2 == pytest.approx(x, abs=1e-6), f


def test_an_empty_branch_contributes_only_from_its_own_first_drawing(release, pld_ir, tmp_path):
    empty = P.VGroup()
    group = P.VGroup(empty, P.Square().shift(6 * P.RIGHT))
    s = P.Scene(fps=10)
    s.add(group, P.Dot(key="marker").move_to(group.live.get_center()))
    s.timeline = P.Sequential(
        Transform(group, group.copy(), rate_func=linear),
        Transform(empty, P.VGroup(P.Square().shift(2 * P.RIGHT)), rate_func=linear),
        P.Wait(.1))
    ev = _run(s, tmp_path, pld_ir)
    # The new square grows from a point at the origin; before its cut
    # there is no point there to bring into the collection's bounds.
    for f in range(21):
        pts = ev.points("marker", f)
        expected = 6 if f < 10 else (7 + (f - 10) / 10) / 2
        assert (pts[:, 0].min() + pts[:, 0].max()) / 2 == pytest.approx(expected, abs=1e-6), f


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
    steps = [Transform(cell, target, rate_func=linear, lag_ratio=lag, key="expand"),
             row.animate(rate_func=linear).shift(P.UP)]
    if second:
        steps += [Transform(cell, P.MathTex("3").move_to(2 * P.LEFT), rate_func=linear,
                            lag_ratio=lag, key="shrink"),
                  row.animate(rate_func=linear).shift(P.DOWN)]
    s.timeline = P.Sequential(*steps, P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)

    def midpoint(pts):
        return (pts.min(0) + pts.max(0)) / 2

    def dot(f):
        return midpoint(ev.points("marker", f))

    for f in range(10 * len(steps) + 1):
        prefix = "expand" if f < 20 or not second else "shrink"
        drawn = [ev.points(k, f) for k in ev.ids if k.startswith(prefix + ".morph.")
                 and ev.visible(k, f) and float.fromhex(ev.node(k, f)["opacity"]) > 0]
        assert drawn
        points = np.vstack(drawn).reshape(-1, 4, 3)[:, [0, 3], :].reshape(-1, 3)
        np.testing.assert_allclose(dot(f), midpoint(points), atol=2e-6, err_msg=f"frame {f}")
    np.testing.assert_allclose(dot(20) - dot(10), P.UP, atol=1e-6)
    if second:
        np.testing.assert_allclose(dot(40) - dot(30), P.DOWN, atol=1e-6)


@pytest.mark.parametrize("start, target, rate", [("12", "3", linear), ("1", "12", there_and_back)])
def test_alignment_glyphs_do_not_become_permanent_members(start, target, rate, release, pld_ir, tmp_path):
    cell = P.MathTex(start)
    follower = P.Dot(key="marker").move_to(cell.live.get_center())
    s = P.Scene(fps=10)
    s.add(cell, follower)
    s.timeline = P.Sequential(
        Transform(cell, P.MathTex(target).shift(P.UP), rate_func=rate, key="first"),
        Transform(cell, P.MathTex("3").shift(P.DOWN), lag_ratio=1., key="next"),
        P.Wait(.1))
    ev = _run(s, tmp_path, pld_ir)
    # At the next cut one glyph should morph to one. Retaining the
    # transparent extra pair causes the held family to grow forever.
    assert [n["key"] for n in ev.nodes if n.get("key", "").startswith("next.morph")
            and n["kind"]["type"] == "Path2D"] == ["next.morph"]
    assert ev.visible("next.morph", 15)
    np.testing.assert_allclose(ev.prop("next.morph", "opacity", 15), [1.], atol=1e-7)


def test_path_alignment_is_not_a_permanent_extra_member(release, pld_ir, tmp_path):
    group = P.VGroup(P.Square().shift(P.LEFT), P.Square().shift(P.RIGHT))
    marker = P.Dot(key="marker").move_to(group.live.get_center())
    s = P.Scene(fps=10)
    s.add(group, marker)
    s.timeline = P.Sequential(
        P.Transform(group, P.VGroup(P.Square()), key="first"),
        P.Transform(group, P.VGroup(P.Square().shift(P.UP)), lag_ratio=1., rate_func=linear, key="next"),
        P.Wait(.1))
    ev = _run(s, tmp_path, pld_ir)
    assert [n["key"] for n in ev.nodes if n.get("key", "").startswith("next.morph")
            and n["kind"]["type"] == "Path2D"] == ["next.morph"]
    for f in range(10, 21):
        pts = ev.points("marker", f)
        assert (pts[:, 1].min() + pts[:, 1].max()) / 2 == pytest.approx((f - 10) / 10, abs=1e-6)
    assert ev.visible("next.morph", 15)
