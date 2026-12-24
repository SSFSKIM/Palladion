"""Later edits must not change the presence or layer order of an earlier play."""

import pytest

import palladion as P

from .golden import Evaluated, Owned, paint_key


def _prefix(pld_ir, tmp_path, append):
    scene = P.Scene(fps=10)
    a, b = P.Square(key="a"), P.Circle(key="b")
    scene.add(a, b)
    actions = [P.FadeOut(a), P.Indicate(a), P.Wait(.2)]
    if append:
        actions.append(P.Parallel(P.Sequential(P.Wait(.3), P.Wait(.3)), P.Wait(1)))
    scene.timeline = P.Sequential(*actions)
    ev = Evaluated(pld_ir, scene, tmp_path, "extended" if append else "original")
    return [sorted(ev.drawn(f), key=lambda key: paint_key(ev.node(key, f))) for f in range(22)]


def test_appending_parallel_waits_cannot_change_an_earlier_picture(pld_ir, tmp_path):
    original = _prefix(pld_ir, tmp_path, False)
    extended = _prefix(pld_ir, tmp_path, True)
    assert original == extended
    assert original[10:] == [["b"]] * 12


@pytest.mark.parametrize("append", [False, True])
def test_an_effect_does_not_add_its_own_subject(append):
    from palladion.timeline.presence import NeverOnScreen

    scene = P.Scene(fps=10)
    actions = [P.Indicate(P.Square(key="missing"))]
    if append:
        actions.append(P.Parallel(P.Sequential(P.Wait(.3), P.Wait(.3)), P.Wait(1)))
    scene.timeline = P.Sequential(*actions)
    with pytest.raises(NeverOnScreen, match="missing") as exc:
        scene.to_wire()
    assert "scene.add" in str(exc.value) and "Manim" not in str(exc.value)


def test_an_explicit_add_brings_the_subject_back_to_its_place_at_the_chosen_cut(pld_ir, tmp_path):
    scene = P.Scene(fps=10)
    a, b = P.Square(key="a"), P.Circle(key="b")
    scene.add(a, b)
    scene.timeline = P.Sequential(P.FadeOut(a), P.Wait(.2), P.Add(a), P.Indicate(a))
    ev = Evaluated(pld_ir, scene, tmp_path)
    for f in range(10, 22):
        order = sorted(ev.drawn(f), key=lambda key: paint_key(ev.node(key, f)))
        assert order == (["b"] if f < 12 else ["a", "b"])


@pytest.mark.parametrize("prior", ["absent", "visible", "retired"])
def test_copy_takes_an_existing_target_slot_or_a_new_one_at_its_own_start(prior, pld_ir, tmp_path):
    scene = P.Scene(fps=10)
    src, target, mid, last = (P.Square(key=k) for k in ("src", "target", "mid", "last"))
    if prior != "absent":
        scene.add(target)
    scene.add(src, mid)
    scene.timeline = P.Sequential(P.FadeOut(target) if prior == "retired" else P.Wait(1),
                                  P.TransformFromCopy(src, target, key="copy"), P.Add(last), P.Wait(.2))
    ev = Evaluated(pld_ir, scene, tmp_path)
    for f in range(10, 22):
        drawn = sorted(ev.drawn(f), key=lambda key: paint_key(ev.node(key, f)))
        name = "copy.morph" if f < 20 else "target"
        expected = [name, "src", "mid"] if prior == "visible" else ["src", "mid", name]
        if f >= 20:
            expected.append("last")
        assert drawn == expected, f


def _painted(ev, frame):
    """The top-level drawings, excluding an empty owner and unkeyed trackers."""
    keys = [k for k in ev.drawn(frame) if k not in (None, "owner")]
    return sorted(keys, key=lambda k: paint_key(ev.node(k, frame)))


@pytest.mark.parametrize("member", ["a", "b"])
def test_replacing_one_member_preserves_the_family_slot_before_during_and_after(member, pld_ir, tmp_path):
    scene = P.Scene(fps=10)
    src, x, a, b = (P.Square(key=k) for k in ("src", "x", "a", "b"))
    scene.add(src, x)
    scene.timeline = P.Sequential(P.ReplacementTransform(x, P.VGroup(a, b)), P.Wait(1),
                                  P.TransformFromCopy(src, a if member == "a" else b, key="copy"), P.Wait(.2))
    ev = Evaluated(pld_ir, scene, tmp_path)
    for f in range(10, 32):
        expected = ["copy.morph" if k == member and 20 <= f < 30 else k for k in ("src", "a", "b")]
        assert _painted(ev, f) == expected, f


@pytest.mark.parametrize("reverse", [False, True])
def test_another_branch_can_occupy_the_destination_before_the_copy(reverse, pld_ir, tmp_path):
    scene = P.Scene(fps=10)
    src, a, b = (P.Square(key=k) for k in ("src", "a", "b"))
    scene.add(src)
    place = P.Sequential(P.Add(a, run_time=1), P.FadeIn(b))
    copy = P.Sequential(P.Wait(3), P.TransformFromCopy(src, a, key="copy"))
    scene.timeline = P.Sequential(P.Parallel(copy, place) if reverse else P.Parallel(place, copy), P.Wait(.2))
    ev = Evaluated(pld_ir, scene, tmp_path)
    for f in range(20, 42):
        target = "copy.morph" if 30 <= f < 40 else "a"
        assert _painted(ev, f) == ["src", target, "b"], f


@pytest.mark.parametrize("copy", [False, True])
def test_foreground_slot_survives_the_stand_in_with_or_without_reranking(copy, pld_ir, tmp_path):
    scene = P.Scene(fps=10)
    a, b, d = (P.Square(key=k) for k in ("a", "b", "d"))
    scene.add_foreground_mobjects(a)
    play = P.TransformFromCopy(b, a, key="swap") if copy else P.ReplacementTransform(a, b, key="swap")
    scene.timeline = P.Sequential(P.Parallel(play, P.FadeIn(d)), P.Wait(.2))
    ev = Evaluated(pld_ir, scene, tmp_path)
    for f in range(1, 12):
        target = "swap.morph" if f < 10 else ("a" if copy else "b")
        assert _painted(ev, f) == ["d", target], f


def test_retired_top_level_target_no_longer_occupies_its_previous_owners_slot(pld_ir, tmp_path):
    scene = P.Scene(fps=10)
    a, c, d = (P.Square(key=k) for k in ("a", "c", "d"))
    scene.add(Owned(a, key="owner"), d)
    scene.timeline = P.Sequential(P.ReplacementTransform(a, c), P.FadeOut(c), P.Wait(1),
                                  P.TransformFromCopy(d, c, key="copy"), P.Wait(.2))
    ev = Evaluated(pld_ir, scene, tmp_path)
    for f in range(10, 42):
        expected = (["c", "d"] if f < 20 else ["d"] if f < 30
                    else ["d", "copy.morph" if f < 40 else "c"])
        assert _painted(ev, f) == expected, f


@pytest.mark.parametrize("band", ["z", "foreground"])
def test_borrowing_an_owners_band_does_not_change_the_targets_other_appearances(band, pld_ir, tmp_path):
    scene = P.Scene(fps=10)
    a, c, d = (P.Square(key=k) for k in ("a", "c", "d"))
    owner = Owned(a, key="owner")
    scene.add(c, d)
    if band == "z":
        c.node.z_index = -1
        owner.node.z_index = 5
        scene.add(owner)
    else:
        scene.add_foreground_mobjects(owner)
    scene.timeline = P.Sequential(P.FadeOut(c), P.ReplacementTransform(a, c, key="swap"), P.Wait(1),
                                  P.FadeOut(c), P.Add(c), P.FadeIn(P.Square(key="last")))
    ev = Evaluated(pld_ir, scene, tmp_path)
    for f in range(50):
        if f < 10:
            expected = ["c", "d"]
        elif f < 40:
            expected = ["d", "swap.morph" if f < 20 else "c"]
        else:
            expected = ["c", "d", "last"] if band == "z" else ["d", "c", "last"]
        assert _painted(ev, f) == expected, f
        if band == "z" and ev.visible("c", f):
            assert ev.prop("c", "z_index", f) == ([5] if 20 <= f < 40 else [-1]), f


def test_other_branch_releases_a_slot_before_a_copy_starting_on_the_same_frame(pld_ir, tmp_path):
    from palladion.timeline import Animation

    class RemoveAtEnd(Animation):
        def removes(self):
            return self.mobjects

    scene = P.Scene(fps=10)
    src, a, b = (P.Square(key=k) for k in ("src", "a", "b"))
    scene.add(src, a, b)
    scene.timeline = P.Sequential(P.Parallel(P.Sequential(P.Wait(1), P.TransformFromCopy(src, a, key="copy")),
                                             RemoveAtEnd(a, run_time=1)), P.Wait(.2))
    ev = Evaluated(pld_ir, scene, tmp_path)
    for f in range(22):
        expected = ["src", "a", "b"] if f < 10 else ["src", "b", "copy.morph" if f < 20 else "a"]
        assert _painted(ev, f) == expected, f


def test_an_owner_slot_and_the_original_band_both_follow_live_z(pld_ir, tmp_path):
    scene = P.Scene(fps=10)
    a, c = P.Square(key="a"), P.Square(key="c")
    owner = Owned(a, key="owner")
    z = P.ValueTracker(1)
    c.node.z_index, owner.node.z_index = -z.value, z.value
    scene.add(c, owner)
    scene.timeline = P.Parallel(P.Sequential(P.FadeOut(c), P.ReplacementTransform(a, c, key="swap"),
                                            P.Wait(1), P.FadeOut(c), P.Add(c), P.Wait(1)),
                                z.animate(run_time=5).set_value(6))
    ev = Evaluated(pld_ir, scene, tmp_path)
    assert ev.prop("owner", "z_index", 5) != ev.prop("owner", "z_index", 45)
    for f in range(50):
        current = ev.prop("owner", "z_index", f)[0]
        key = "swap.morph" if 10 <= f < 20 else "c"
        assert ev.prop(key, "z_index", f) == [current if 10 <= f < 40 else -current], f


def test_an_instant_placement_precedes_the_parallel_morph_start(pld_ir, tmp_path):
    scene = P.Scene(fps=10)
    src, a, b = (P.Square(key=k) for k in ("src", "a", "b"))
    scene.add(src)
    scene.timeline = P.Sequential(
        P.Parallel(P.Sequential(P.Wait(1), P.TransformFromCopy(src, a, key="copy")),
                   P.Sequential(P.Wait(1), P.Add(a, b))),
        P.Wait(.2))
    ev = Evaluated(pld_ir, scene, tmp_path)
    for f in range(10, 22):
        target = "copy.morph" if f < 20 else "a"
        assert _painted(ev, f) == ["src", target, "b"], f
