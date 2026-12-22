"""An action addressed to a group reaches its current slots, not a stale selection."""

import numpy as np
import pytest

import palladion as P
from palladion.rate import linear

from .golden import Evaluated, paint_key


@pytest.mark.parametrize("play", [True, False])
def test_the_next_group_action_reaches_the_new_occupant(play, pld_ir, tmp_path):
    old = P.Square(key="old")
    mate = P.Circle(key="mate").shift(3 * P.RIGHT)
    new = P.Triangle(key="new").shift(P.LEFT)
    row = P.VGroup(old, mate)
    selection = P.VGroup(old)
    s = P.Scene(fps=10)
    s.add(row)
    actions = [P.ReplacementTransform(old, new), row.animate(rate_func=linear).shift(P.UP),
               P.FadeOut(row, rate_func=linear), P.Wait(.2)]
    if play:
        for action in actions:
            s.play(action)
    else:
        s.timeline = P.Sequential(*actions)
    ev = Evaluated(pld_ir, s, tmp_path)
    assert row[0] is old and selection[0] is old
    for f in range(10, 32):
        assert not ev.visible("old", f)
        for key in ("new", "mate"):
            assert ev.visible(key, f) == (f < 30)
            delta = min((f - 10) / 10, 1.)
            if f < 30:
                np.testing.assert_allclose(ev.points(key, f), ev.points(key, 10) + P.UP * delta, atol=1e-6)
                assert ev.prop(key, "opacity", f)[0] == pytest.approx(min(1., (30 - f) / 10))


@pytest.mark.parametrize("case", ["plain", "nested", "chain", "read_after", "moved_after",
                                  "row3", "row9", "row17", "variadic", "both", "group_target"])
def test_projected_action_matches_explicit_current_members(case, pld_ir, tmp_path):
    """Compare actual evaluation, including fade interiors, with naming the new members."""
    from palladion.timeline.tests.test_owners import MAKERS, REFUSED

    make = MAKERS[case]
    s, handles, _ = make()
    native = Evaluated(pld_ir, s, tmp_path)
    assert s.to_wire() == s.to_wire()
    explicit = Evaluated(pld_ir, make(REFUSED[case][3])[0], tmp_path, "explicit")
    assert len(native.frames) == len(explicit.frames)
    keys = {h.node.key for h in handles.values() if h.node is not None and h.node.key}
    assert keys
    for f in range(len(native.frames)):
        assert native.drawn(f) == explicit.drawn(f)
        for key in keys:
            assert native.visible(key, f) == explicit.visible(key, f)
            if native.visible(key, f):
                for attr in ("world", "opacity"):
                    assert native.node(key, f)[attr] == explicit.node(key, f)[attr]


def test_an_owner_that_draws_itself_still_requires_restructuring():
    from palladion.timeline.owners import OwnerRefused

    a = P.Square()
    inner = P.VGroup(a, P.Dot())
    outer = P.Square().add(inner)
    s = P.Scene()
    s.add(outer)
    s.timeline = P.Sequential(P.ReplacementTransform(a, P.Circle()), P.FadeOut(outer))
    with pytest.raises(OwnerRefused) as error:
        s.to_wire()
    assert error.value.kind == "restructure" and outer in error.value.drawn


def _order(ev, f):
    return sorted(ev.drawn(f), key=lambda key: paint_key(ev.node(key, f)))


def test_a_selection_neither_claims_an_owners_slot_nor_places_its_members(pld_ir, tmp_path):
    a, b, c, d = (P.Square(key=key) for key in "abcd")
    row, selection = P.VGroup(a, b), P.VGroup(a, d)
    s = P.Scene(fps=10)
    s.add(row, d)
    s.timeline = P.Sequential(P.Indicate(selection), P.ReplacementTransform(a, c),
                              selection.animate(rate_func=linear).shift(P.UP), P.FadeOut(row), P.Wait(.2))
    ev = Evaluated(pld_ir, s, tmp_path)
    assert row[0] is selection[0] is a
    for f in range(10):
        assert _order(ev, f) == ["a", "b", "d"]
    for f in range(20, 40):
        assert _order(ev, f) == ["c", "b", "d"]
        np.testing.assert_allclose(ev.points("c", f), ev.points("c", 20), atol=1e-6)
        np.testing.assert_allclose(ev.points("d", f), ev.points("d", 20) + P.UP * min(1., (f - 20) / 10), atol=1e-6)
    assert ev.drawn(40) == ["d"]


@pytest.mark.parametrize("hide_before", [False, True])
def test_a_hidden_member_does_not_dissolve_or_restack_the_owner(hide_before, pld_ir, tmp_path):
    a, b, c, d = (P.Square(key=key) for key in "abcd")
    row = P.VGroup(a, b)
    s = P.Scene(fps=10)
    s.add(row, d)
    replace = P.ReplacementTransform(a, c)
    actions = [P.FadeOut(b), replace] if hide_before else [replace, P.FadeOut(c)]
    s.timeline = P.Sequential(*actions, P.Indicate(row), P.FadeOut(row), P.Wait(.2))
    ev = Evaluated(pld_ir, s, tmp_path)
    visible = "c" if hide_before else "b"
    for f in range(20, 40):
        assert _order(ev, f) == [visible, "d"]
    assert ev.prop(visible, "scale", 25)[0] == pytest.approx(1.2)
    assert ev.drawn(40) == ["d"]


@pytest.mark.parametrize("effect", [
    lambda g: P.FadeOut(g, suspend_mobject_updating=True),
    lambda g: g.animate(suspend_mobject_updating=True).set_fill(opacity=.5),
    lambda g: P.AnimationGroup(P.FadeOut(g), suspend_mobject_updating=True),
    lambda g: P.AnimationGroup(g.animate(suspend_mobject_updating=True).set_fill(opacity=.5)),
    lambda g: P.AnimationGroup(P.Wait(1), group=g, suspend_mobject_updating=True),
], ids=["fade", "builder", "held group", "held member", "explicit group"])
def test_an_explicit_hold_and_release_use_the_projected_subjects(effect, pld_ir, tmp_path):
    a, b, c, d = (P.Square(key=key) for key in "abcd")
    c.move_to(d.live.get_center())
    row = P.VGroup(a, b)
    s = P.Scene(fps=10)
    s.add(row, d)
    s.timeline = P.Sequential(P.ReplacementTransform(a, c),
                              P.Parallel(effect(row), d.animate(rate_func=linear).shift(P.RIGHT)), P.Wait(.2))
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in range(10, 21):
        assert ev.prop("d", "translation", f)[0] == pytest.approx((f - 10) / 10)
        assert ev.prop("c", "translation", f)[0] == pytest.approx(0 if f < 20 else 1)


@pytest.mark.parametrize("nested", [True, False], ids=["replacement subgroup", "back to original"])
@pytest.mark.parametrize("unrelated", [False, True])
def test_a_remover_cannot_clean_up_a_different_slot_version(nested, unrelated):
    from palladion.timeline.owners import OwnerRefused

    a, b, c, d, e, x = (P.Square(key=key) for key in "abcdex")
    g = P.VGroup(a, b)
    target = P.VGroup(c, d) if nested else c
    s = P.Scene(fps=10)
    s.add(g, x)
    actions = [P.ReplacementTransform(a, target), P.Parallel(
        P.ReplacementTransform(c, e if nested else a), P.Indicate(g, remover=True))]
    if unrelated:
        actions.append(P.Transform(x, P.Circle()))
    s.timeline = P.Sequential(*actions)
    with pytest.raises(OwnerRefused) as error:
        s.to_wire()
    assert error.value.kind == "in_play"
    assert error.value.owner is (target if nested else g)


@pytest.mark.parametrize("grouped", [False, True])
def test_a_detached_effect_is_not_a_placement_even_without_a_replacement(grouped, pld_ir, tmp_path):
    a, b, d = (P.Square(key=key) for key in "abd")
    s = P.Scene(fps=10)
    s.add(a, b, d)
    effect = P.Indicate(P.VGroup(a, b))
    s.timeline = P.Sequential(P.FadeOut(a), P.AnimationGroup(effect) if grouped else effect, P.Wait(.2))
    ev = Evaluated(pld_ir, s, tmp_path)
    assert _order(ev, 15) == ["b", "d"]


@pytest.mark.parametrize("case", ["hidden", "grouped", "lagged", "introduced"])
def test_structural_slots_survive_grouping_and_visibility_changes(case, pld_ir, tmp_path):
    a, b, c, d = (P.Square(key=key) for key in "abcd")
    row = P.VGroup(a, b)
    s = P.Scene(fps=10)
    actions = []
    if case == "introduced":
        actions += [P.FadeIn(row), P.FadeOut(b)]
    else:
        s.add(row)
    replace = P.ReplacementTransform(a, c)
    if case == "hidden":
        actions += [P.FadeOut(row), replace, P.FadeIn(row)]
    elif case == "grouped":
        actions.append(P.AnimationGroup(replace))
    elif case == "lagged":
        actions.append(P.LaggedStart(replace, P.ReplacementTransform(b, d)))
    else:
        actions.append(replace)
    s.timeline = P.Sequential(*actions, P.FadeOut(row, rate_func=linear), P.Wait(.2))
    ev = Evaluated(pld_ir, s, tmp_path)
    mid = len(ev.frames) - 8  # five frames before the wait (two frames plus the final sample)
    assert ev.visible("c", mid) and not ev.visible("a", mid)
    assert ev.prop("c", "opacity", mid)[0] == pytest.approx(.5)
    assert not ev.drawn(-1)


def test_a_hidden_owner_still_cannot_be_its_own_replacement_member():
    from palladion.timeline.owners import OwnerRefused

    a = P.Square()
    g = P.VGroup(a, P.Circle())
    s = P.Scene()
    s.add(g)
    s.timeline = P.Sequential(P.FadeOut(g), P.ReplacementTransform(a, g))
    with pytest.raises(OwnerRefused, match="itself"):
        s.to_wire()


def test_the_end_of_a_parallel_and_next_start_are_one_presence_cut(pld_ir, tmp_path):
    a = P.Triangle(key="a")
    target = P.Circle(key="target")
    s = P.Scene(fps=10)
    s.add(a)
    # A matching target contains a, so it arrives at the end of
    # the first play and departs again at the start of the second.
    s.timeline = P.Sequential(
        P.Parallel(P.TransformMatchingShapes(a, P.VGroup(a)), P.Wait(1)),
        P.Parallel(P.ReplacementTransform(a, target, key="next"), P.Wait(1)),
        P.Wait(.2))
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in range(10, 22):
        assert not ev.visible("a", f)
        assert ev.visible("target", f) == (f >= 20)
