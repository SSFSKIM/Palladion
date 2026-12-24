"""Identity of repeated equation terms across edits, on the evaluated package."""

import numpy as np
import pytest

import palladion as P
from palladion.rate import ease_in_sine, linear, not_quite_there, there_and_back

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


@pytest.mark.parametrize("pins", [[(-1, 0)], [(0, -1)], [(0, 0), (0, 0)], [(False, 0)], [(None, None)], [(0, None), (0, 0)],
                                  [(0, 0), (None, 0)], [(0, 0), (1, 1), (0, 1)]])
def test_a_pin_must_address_a_part_on_each_side_and_add_something(pins):
    with pytest.raises(ValueError, match="term_pairs"):
        P.TransformMatchingTex(P.MathTex("x", "x"), P.MathTex("x", "x"), term_pairs=pins)


@pytest.mark.parametrize("split", [False, True])
def test_one_part_may_go_to_several_and_several_to_one(split, release, pld_ir, tmp_path):
    one, two = P.MathTex("k"), P.MathTex("x", "+", "y").shift(2 * P.UP)
    pairs, places = [(0, 0), (0, 2)], [two[0].get_center(), two[2].get_center()]
    a, b = (one, two) if split else (two, one)
    s = P.Scene(fps=10)
    s.add(a)
    s.play(P.TransformMatchingTex(a, b, term_pairs=pairs if split else [(j, i) for i, j in pairs], rate_func=linear, key="edit"))
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir)
    paths = [k for k in ev.ids if k.startswith("edit.morph.")]
    assert len(paths) == 3  # the two arms, and the plus that comes or goes
    still = 9 if split else 1  # nearly there, or nearly not begun
    for place in places:
        assert min(np.abs(midpoint(ev.points(k, still)) - place)[1] for k in paths) < .3
    shown = [float.fromhex(ev.node(k, 9 if split else 1)["opacity"]) for k in paths]
    assert min(shown) == pytest.approx(.9)


def test_a_part_kept_out_of_the_match_fades_in_place(release, pld_ir, tmp_path):
    """`(0, None)`: the source's `a` fades out where it is, and the target's comes in where it stands."""
    a, b = P.MathTex("a", "+", "b").shift(2 * P.LEFT), P.MathTex("b", "+", "a").shift(2 * P.RIGHT)
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(P.TransformMatchingTex(a, b, term_pairs=[(0, None)], rate_func=linear, key="rewrite"),
                              P.Wait(.1))
    ev = _run(s, tmp_path, pld_ir)
    paths = [k for k in ev.ids if k.startswith("rewrite.morph.")]
    still = [k for k in paths if abs(midpoint(ev.points(k, 1)) - midpoint(ev.points(k, 9)))[0] < 1e-6]
    assert len(paths) == 4 and len(still) == 2  # a out, a in; + and b travel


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


@pytest.mark.parametrize("effect", [P.Indicate, P.FadeIn])
def test_selection_uses_only_surviving_ink_after_the_join(effect, release, pld_ir, tmp_path):
    a = P.MathTex("x+y")
    sel = a.select_tex("x+y")
    b = P.MathTex("y").shift(P.RIGHT)
    tag = P.Dot(key="tag").move_to(sel.live.get_center())
    s = P.Scene(fps=10)
    s.add(a, tag)
    s.timeline = P.Sequential(P.TransformMatchingTex(a, b, key="edit", rate_func=linear),
                              effect(sel), P.FadeOut(sel), P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)
    paths = [k for k in ev.ids if k.startswith("edit.morph.")]
    # The disintegrating selection still spans all three paths during the morph.
    moving = np.concatenate([ev.points(k, 5) for k in paths])
    np.testing.assert_allclose(midpoint(ev.points("tag", 5)), midpoint(moving), atol=2e-5)
    survivor, = [k for k in paths if float.fromhex(ev.node(k, 9)["opacity"]) == 1.]
    np.testing.assert_allclose(midpoint(ev.points(survivor, 15)), b.get_center(), atol=2e-5)
    for k in paths:
        assert not ev.visible(k, 30)  # physical removal includes retired arms
        if k != survivor:
            assert all(float.fromhex(ev.node(k, f)["opacity"]) == 0. for f in range(10, 21))


@pytest.mark.parametrize("pinned", [False, True])
def test_survivor_is_still_an_action_target_after_an_insertion(pinned, release, pld_ir, tmp_path):
    a = P.MathTex("x")
    b = P.MathTex("b", "+", "x").shift(P.RIGHT)
    edit = P.TransformMatchingTex(a, b, term_pairs=[(0, 0)] if pinned else (), key="edit")
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(edit, P.Indicate(a[0]), a[0].animate.shift(P.UP), P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)
    end = b[0 if pinned else 2].get_center()
    original = ev.points("edit.morph.0", 10)
    np.testing.assert_allclose(ev.points("edit.morph.0", 15), end + 1.2 * (original - end), atol=2e-5)
    np.testing.assert_allclose(midpoint(ev.points("edit.morph.0", 30)), end + P.UP, atol=2e-5)
    for k in ("edit.morph.1", "edit.morph.2"):
        np.testing.assert_allclose(ev.points(k, 30), ev.points(k, 10), atol=2e-5)


@pytest.mark.parametrize("rate,lag", [(linear, .2), (ease_in_sine, 0.)])
@pytest.mark.parametrize("chain", [False, True])
def test_roundoff_at_completion_does_not_leave_a_partial_drawing(rate, lag, chain, release, pld_ir, tmp_path):
    a = P.MathTex("y", "+", "x").shift(P.LEFT)
    b = P.MathTex("y").shift(P.RIGHT)
    s = P.Scene(fps=10)
    s.add(a, P.Dot(key="tag").move_to(a.live.get_center()))
    s.play(P.TransformMatchingTex(a, b, key="edit", rate_func=rate, lag_ratio=lag))
    s.wait(.2)
    if chain:
        s.play(P.TransformMatchingTex(a, P.MathTex("y").shift(P.UP)))
        s.wait(.2)
    ev = _run(s, tmp_path, pld_ir)
    assert float.fromhex(ev.node("edit.morph.2", 10)["opacity"]) == 0.
    np.testing.assert_allclose(midpoint(ev.points("tag", 10)), b.get_center(), atol=2e-5)
    if chain:
        np.testing.assert_allclose(midpoint(ev.points("tag", 22)), P.UP, atol=2e-5)


@pytest.mark.parametrize("rate", [not_quite_there(linear), there_and_back])
def test_unfinished_formula_is_not_a_matching_template(rate, release):
    a = P.MathTex("x")
    s = P.Scene()
    s.add(a)
    s.timeline = P.Sequential(P.TransformMatchingTex(a, P.MathTex("y"), term_pairs=[(0, 0)], rate_func=rate),
                              P.TransformMatchingTex(a, P.MathTex("z")))
    with pytest.raises(NotImplementedError, match="finished equation"):
        s.to_wire()


def test_rewritten_template_supplies_current_syntax_and_held_paths_for_later_edits(release, pld_ir, tmp_path):
    a, b = P.MathTex("x", "+", "x"), P.MathTex("y")
    c = P.MathTex("y", "+", "x", "+", "x").shift(P.RIGHT)
    d = P.MathTex("x", "+", "x").shift(P.LEFT)
    s = P.Scene(fps=10)
    s.add(a, b, P.Dot(key="tag").move_to(a[0].live.get_center()),
          P.Dot(key="template").move_to(b.live.get_center()))
    s.timeline = P.Sequential(
        P.TransformMatchingTex(b, c), b.animate.shift(P.UP),
        P.TransformMatchingTex(a, b, term_pairs=[(0, 4)]),
        P.TransformMatchingTex(a, d, term_pairs=[(4, 0)]), P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)
    np.testing.assert_allclose(midpoint(ev.points("tag", 30)), c[4].get_center() + P.UP, atol=2e-5)
    np.testing.assert_allclose(midpoint(ev.points("tag", 40)), d[0].get_center(), atol=2e-5)
    np.testing.assert_allclose(midpoint(ev.points("template", 40)), c.get_center() + P.UP, atol=2e-5)


@pytest.mark.parametrize("pin", [(1, 0), (0, 1)])
def test_pin_upper_bounds_checked_against_both_held_formulas(pin, release):
    a, b = P.MathTex("x", "y"), P.MathTex("x", "y")
    s = P.Scene()
    s.add(a, b)
    s.timeline = P.Sequential(P.TransformMatchingTex(a, P.MathTex("x")),
                              P.TransformMatchingTex(b, P.MathTex("y")),
                              P.TransformMatchingTex(a, b, term_pairs=[pin]))
    with pytest.raises(ValueError, match="term_pairs"):
        s.to_wire()


@pytest.mark.parametrize("make", [lambda: P.MathTex("a=", "10")[1], lambda: P.Text("10"),
                                  lambda: P.DecimalNumber(10, num_decimal_places=0)], ids=["a part", "a text", "a number"])
@pytest.mark.parametrize("back", [False, True])
def test_a_run_of_glyphs_and_a_whole_equation_pair_glyph_by_glyph(make, back, release):
    """Not one glyph into both of the other's, as a group of one part would align in Manim."""
    from palladion.morph.family import align, tree

    run, whole = make(), P.MathTex("10")
    for x in (run, whole):
        getattr(x, "_declare", lambda: None)()
    a, b = (whole, run) if back else (run, whole)
    pairs = align(tree(a), tree(b), "a test")
    assert len(pairs) == 2 and not any(e.faded or e.point for pair in pairs for e in pair)


@pytest.mark.parametrize("plated", [(True, True), (True, False), (False, True)], ids=["both", "the source", "the target"])
def test_a_background_rectangle_is_never_paired_with_a_letter(plated, release):
    """It turns into the other's rectangle, or fades where it stands."""
    from palladion.geometry import BackgroundRectangle
    from palladion.morph.family import align, tree

    a, b = P.Text("ab"), P.Text("cdefg")
    for x, plate in zip((a, b), plated):
        x._declare()
        if plate:
            x.add_background_rectangle()
    pairs = align(tree(a), tree(b), "a test")
    plates = [p for p in pairs if any(isinstance(e.handle, BackgroundRectangle) for e in p)]
    assert plates == pairs[:1] and len(pairs) == 6
    s, t = plates[0]
    assert all(isinstance(e.handle, BackgroundRectangle) for e in (s, t)) and (s.faded, t.faded) == (not plated[0], not plated[1])
