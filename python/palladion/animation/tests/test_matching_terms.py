"""Identity of repeated equation terms across edits, on the evaluated package."""

import numpy as np
import pytest

import palladion as P
from palladion.rate import linear

from .test_transform_owned_build import _run
from .test_transform_typeset_build import daemon, release  # noqa: F401


def midpoint(points):
    return (points.min(0) + points.max(0)) / 2


@pytest.mark.parametrize("swap", [False, True])
def test_term_marker_and_brace_follow_the_chosen_occurrence(swap, release, pld_ir, tmp_path):
    a = P.MathTex("x", "+", "y", "+", "x").shift(2 * P.LEFT)
    b = P.MathTex("y", "+", "x", "+", "x").shift(2 * P.RIGHT)
    tag = P.Dot(key="tag").move_to(a[0].live.get_center())
    brace = P.Brace(a[0].live, P.DOWN, key="brace")
    start, end = a[0].get_center(), b[4 if swap else 2].get_center()
    s = P.Scene(fps=10)
    s.add(a, tag, brace)
    s.timeline = P.Sequential(
        P.TransformMatchingTex(a, b, term_pairs=[(0, 4)] if swap else (), rate_func=linear, key="rewrite"),
        a.animate(rate_func=linear).shift(P.UP), P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)
    for f in range(21):
        t = min(f / 10, 1.)
        p = start * (1. - t) + end * t + P.UP * max(0., f / 10 - 1.)
        np.testing.assert_allclose(midpoint(ev.points("tag", f)), p, atol=2e-5, err_msg=f"tag frame {f}")
        np.testing.assert_allclose(midpoint(ev.points("brace", f))[0], p[0], atol=2e-5, err_msg=f"brace frame {f}")


@pytest.mark.parametrize("split", [False, True])
def test_unisolated_x_split_or_merge_has_two_arms_and_only_one_extra_copy(split, release, pld_ir, tmp_path):
    a, b = P.MathTex("x+x"), P.MathTex("2x")
    if split:
        a, b = b, a
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(P.TransformMatchingTex(a, b, rate_func=linear, key="rewrite"), P.Wait(.1))
    ev = _run(s, tmp_path, pld_ir)
    paths = [k for k in ev.ids if k.startswith("rewrite.morph.")]
    # x→x, second x arm, '+' and '2'. Do not morph a plus into a digit.
    assert len(paths) == 4
    for f in range(11):
        opacity = sorted(float.fromhex(ev.node(k, f)["opacity"]) for k in paths)
        t = f / 10 if split else 1. - f / 10
        np.testing.assert_allclose(opacity, sorted([1., t, t, 1. - t]), atol=1e-6)


@pytest.mark.parametrize("pins", [[(-1, 0)], [(0, 1)], [(0, 0), (1, 0)], [(0, 0), (0, 0)], [(False, 0)]])
def test_a_pin_must_address_one_unused_part_on_each_side(pins):
    with pytest.raises(ValueError, match="term_pairs"):
        P.TransformMatchingTex(P.MathTex("x", "x"), P.MathTex("x"), term_pairs=pins)


def test_unmatched_target_glyphs_do_not_steal_the_source_selection(release, pld_ir, tmp_path):
    a = P.MathTex("x")
    b = P.MathTex("b", "+", "x").shift(P.RIGHT)
    tag = P.Dot(key="tag").move_to(a[0].live.get_center())
    s = P.Scene(fps=10)
    s.add(a, tag)
    start, end = a[0].get_center(), b[2].get_center()
    s.play(P.TransformMatchingTex(a, b, rate_func=linear))
    s.play(a.animate(rate_func=linear).shift(P.UP))
    s.wait(.2)
    ev = _run(s, tmp_path, pld_ir)
    for f in range(21):
        t = min(f / 10, 1.)
        p = start * (1. - t) + end * t + P.UP * max(0., f / 10 - 1.)
        np.testing.assert_allclose(midpoint(ev.points("tag", f)), p, atol=2e-5, err_msg=f"tag frame {f}")


def test_edited_equation_with_non_term_children_is_not_silently_dropped(release):
    a = P.MathTex("x")
    b = P.MathTex("x").add(P.Square())
    s = P.Scene()
    s.add(a)
    s.timeline = P.Sequential(P.TransformMatchingTex(a, b))
    with pytest.raises(ValueError, match="glyphs"):
        s.to_wire()


def test_next_rewrite_uses_the_new_formula_and_keeps_the_surviving_term(release, pld_ir, tmp_path):
    a = P.MathTex("x", "+", "y").shift(P.LEFT)
    b = P.MathTex("y", "+", "x", "+", "x")
    c = P.MathTex("2", "x", "+", "y").shift(P.RIGHT)
    tag = P.Dot(key="tag").move_to(a[2].live.get_center())
    s = P.Scene(fps=10)
    s.add(a, tag)
    points = [a[2].get_center(), b[0].get_center(), c[3].get_center()]
    s.timeline = P.Sequential(P.TransformMatchingTex(a, b, rate_func=linear),
                              P.TransformMatchingTex(a, c, rate_func=linear), P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)
    for i in range(2):
        for k in range(11):
            wanted = points[i] * (1. - k / 10) + points[i + 1] * k / 10
            np.testing.assert_allclose(midpoint(ev.points("tag", i * 10 + k)), wanted, atol=2e-5)
