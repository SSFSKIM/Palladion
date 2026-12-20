"""Later edits must not change the presence or layer order of an earlier play."""

import pytest

import palladion as P

from .golden import Evaluated, paint_key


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


def test_an_explicit_add_restores_the_subject_at_the_chosen_cut(pld_ir, tmp_path):
    scene = P.Scene(fps=10)
    a, b = P.Square(key="a"), P.Circle(key="b")
    scene.add(a, b)
    scene.timeline = P.Sequential(P.FadeOut(a), P.Wait(.2), P.Add(a), P.Indicate(a))
    ev = Evaluated(pld_ir, scene, tmp_path)
    for f in range(10, 22):
        order = sorted(ev.drawn(f), key=lambda key: paint_key(ev.node(key, f)))
        assert order == (["b"] if f < 12 else ["b", "a"])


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
