"""Manim's `ReplacementTransform` of families against evaluation of the built package
(`morph_golden.py`; V5 M3): Manim's family alignment decides which member morphs into
which, null and repeated members included, and the build aligns each pair's points."""

from __future__ import annotations

import pytest

from . import golden, morph_golden

CASES = golden.load("v5_transform_family")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    morph_golden.compare(case, pld_ir, tmp_path, gone=["a"])


def _slots(pld_ir, tmp_path):
    """Paint order of `under`, a family morphing into three, `over`: a function of the frame."""
    import json
    import subprocess

    from palladion import Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.timeline import Scene, Sequential, Wait

    under, over = Square(), Triangle()
    a0, a1, b0, b1, b2 = Square(1.0), Circle(), Triangle(), Circle(0.3), Square(0.4)
    for h, k in ((under, "under"), (over, "over"), (a0, "a0"), (a1, "a1"), (b0, "b0"), (b1, "b1"), (b2, "b2")):
        h.node.key = k
    scene = Scene(fps=30)
    scene.add(under, VGroup(a0, a1), over)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(VGroup(a0, a1), VGroup(b0, b1, b2), key="m"),
                                Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    nodes = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                      check=True).stdout)["composition"]["nodes"]

    def drawn(frame: int) -> list:
        fr = ev.frames[frame]
        top = [n for n in nodes if n["parent"] == 0 and fr[str(n["id"])]["visible"]]
        top.sort(key=lambda n: golden.paint_key(fr[str(n["id"])]))
        return [n.get("key") for n in top]

    return drawn


def test_the_family_morph_draws_above_what_was_on_screen(pld_ir, tmp_path) -> None:
    """The transform's group (a `VGroup` of the two, not the one on the scene) is new to the
    scene, so Manim's play adds it at the top, its members with it (C3 AD17's release fact
    L3): the pinned Manim draws `under, over` then the morphing members at frames 1, 15 and 29
    (docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-lift/family_slot.out)."""
    drawn = _slots(pld_ir, tmp_path)
    assert drawn(0) == ["under", "a0", "a1", "over"]
    for k in (1, 15, 30):
        assert drawn(k) == ["under", "over", "m.morph"], k
    assert set(drawn(31)) == {"under", "b0", "b1", "b2", "over"}


def test_the_target_family_comes_on_above_in_its_own_order(pld_ir, tmp_path) -> None:
    """After the play: `under, over, b0, b1, b2` (the same run)."""
    drawn = _slots(pld_ir, tmp_path)
    assert drawn(31) == ["under", "over", "b0", "b1", "b2"]


def test_a_faded_copy_whose_fill_and_stroke_keep_no_one_ratio_is_refused(pld_ir, tmp_path) -> None:
    """Manim's repeat starts at opacity 0 in fill and stroke alike; the morph node's one
    opacity can take both there only where they keep one ratio between the two ends."""
    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.timeline import Scene, Sequential

    a = VGroup(Square(fill_opacity=0.5))
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(ReplacementTransform(a, VGroup(Circle(fill_opacity=1.0), Circle(fill_opacity=1.0))))
    with pytest.raises(NotImplementedError, match=r"keep no one ratio \(fill 0\.5 to 1\.0, stroke 1\.0 to 1\.0\)"):
        scene.to_wire()
    a = VGroup(Square(fill_opacity=0.5).set_stroke(opacity=0.5))  # in one ratio with the circles' 1 and 1: builds
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(ReplacementTransform(a, VGroup(Circle(fill_opacity=1.0), Circle(fill_opacity=1.0)),
                                                     key="m"))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert ev.visible("m.morph.1", 15)


def test_a_faded_copys_paint_changed_before_the_morph_draws_the_morph_of_that_paint(pld_ir, tmp_path) -> None:
    """The morph starts from the stroke opacity the `.animate` chain left (0.5), as Manim's
    does: its frames are those of the morph of a square authored at that opacity."""
    import numpy as np

    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.timeline import Scene, Sequential, Wait

    def evaluated(animated: bool):
        s = Square() if animated else Square().set_stroke(opacity=0.5)
        a, b = VGroup(s), VGroup(Circle(), Circle())
        scene = Scene(fps=30)
        scene.add(a)
        first = s.animate.set_stroke(opacity=0.5) if animated else Wait(1)
        scene.timeline = Sequential(first, ReplacementTransform(a, b, key="m"), Wait(1 / 30))
        return golden.Evaluated(pld_ir, scene, tmp_path, name=f"animated{animated}")

    got, want = evaluated(True), evaluated(False)
    keys = ["m.morph.0", "m.morph.1"]
    for f in range(30, 60):  # the morph's frames
        for k in keys:
            assert got.visible(k, f) and want.visible(k, f), (k, f)
            np.testing.assert_allclose(got.points(k, f), want.points(k, f), rtol=0, atol=golden.TOL, err_msg=f"{k} {f}")
            np.testing.assert_allclose(got.style(k, f), want.style(k, f), rtol=0, atol=golden.TOL, err_msg=f"{k} {f}")
    assert got.style("m.morph.1", 45)[7] > 0  # the faded copy comes in: its stroke is drawn


@pytest.mark.parametrize("how", ["a Rotate before the morph", "a turn in its base state"])
def test_a_point_of_a_turned_owner_equals_manim(how, pld_ir, tmp_path) -> None:
    """Manim grows the arrow's tip from the middle of the turned line's box: the point is
    the middle of its owner's anchor box as the engine evaluates it, whatever turned it
    (a `Rotate` on the timeline, or a turn in the base state as the golden's)."""
    from palladion import Rotate
    from palladion.timeline import Sequential, Wait

    case = next(c for c in CASES if c["name"].startswith("a turned line into an arrow"))
    if how == "a turn in its base state":
        morph_golden.compare(case, pld_ir, tmp_path, gone=["a"])
        return
    steps = [s for s in case["steps"] if s[:3] != ["do", "a", "rotate"]]
    assert len(steps) == len(case["steps"]) - 1
    objs = golden.PROGRAMS.run(steps, golden.Namespace(), golden.Color, lambda step, v: None)
    morph_golden.compare(case, pld_ir, tmp_path, objs=objs, first=15, gone=[],
                         timeline=lambda objs, anim: Sequential(Rotate(objs["a"], 0.6, run_time=0.5), anim,
                                                                Wait(1 / 30)))


def test_nothing_of_a_morph_with_points_is_left_in_a_package_that_does_not_play_it() -> None:
    """A morph whose ends include Manim's points makes hidden nodes of its own for them;
    once taken off the timeline, the package is the one built without it."""
    from palladion import Arrow, Line, ReplacementTransform
    from palladion.timeline import Scene, Sequential, Wait

    def wire(played_before: bool) -> bytes:
        line = Line()
        line.node.key = "a"
        scene = Scene(fps=30)
        scene.add(line)
        if played_before:
            scene.timeline = Sequential(ReplacementTransform(line, Arrow(), key="m"))
            scene.to_wire()
        scene.timeline = Sequential(Wait(1))
        return scene.to_wire()

    assert wire(True) == wire(False)


def test_an_owner_that_carries_its_members_is_refused_as_an_end_and_a_group_of_them_builds(
        pld_ir, tmp_path) -> None:
    """A rigid owner's node carries its members' geometry (Manim's points of its own),
    and a group node has no control points to morph, which the build would refuse late:
    refused at the hand-over, naming the forms that play. The same members as a VGroup
    morph member by member."""
    from palladion import Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.timeline import Scene, Sequential, Wait

    from .golden import Owned

    def scene(owned: bool) -> Scene:
        a = (Owned if owned else VGroup)(Square(), Circle())
        sc = Scene(fps=30)
        sc.add(a)
        sc.timeline = Sequential(ReplacementTransform(a, VGroup(Triangle(), Square(0.5)), key="m"), Wait(1 / 30))
        return sc

    with pytest.raises(NotImplementedError, match=r"through its own node .*fade it into the target \(FadeTransform\)"):
        scene(owned=True).to_wire()
    ev = golden.Evaluated(pld_ir, scene(owned=False), tmp_path)
    assert ev.visible("m.morph.0", 15) and ev.visible("m.morph.1", 15)


def _straddled(z0: float, z1: float):
    """A family of two scene objects at `z0` and `z1` beside an object at 1, morphing."""
    from palladion import Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.timeline import Scene, Sequential, Wait

    a0, a1, over = Square(), Circle(), Triangle()
    a0.set_z_index(z0)
    a1.set_z_index(z1)
    over.set_z_index(1)
    over.node.key = "over"
    scene = Scene(fps=30)
    scene.add(VGroup(a0, a1), over)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(VGroup(a0, a1), VGroup(Triangle(), Square(0.5)),
                                                                   key="m"), Wait(1 / 30))
    return scene


def test_a_family_of_scene_objects_in_two_bands_is_refused_and_one_band_beside_another_object_builds(
        pld_ir, tmp_path) -> None:
    """The morph's drawn node paints in one band among the scene's objects: members of the
    scene at 2 and 0 on either side of an object at 1 would both move to one side of it.
    A family in one band beside that object keeps its side."""
    with pytest.raises(NotImplementedError, match=r"in 2 z_index bands .*morph each band separately"):
        _straddled(2, 0).to_wire()
    ev = golden.Evaluated(pld_ir, _straddled(0, 0), tmp_path)
    for k in (1, 15, 30):
        assert (ev.prop("m.morph", "z_index", k)[0], ev.prop("m.morph", "paint_rank", k)[0]) \
            < (ev.prop("over", "z_index", k)[0], ev.prop("over", "paint_rank", k)[0]), k


def _interleaved(between: bool, faded: bool = False):
    """A family of two scene objects `a` and `b`, with a circle `c` that overlaps them
    added between them (`between`) or after them, morphing into two others (after `c`
    fades out, where `faded`)."""
    from palladion import Circle, FadeOut, ReplacementTransform, Square, Triangle, VGroup
    from palladion.timeline import Scene, Sequential, Wait

    a, b, c = Square(), Triangle(), Circle(radius=1.5)
    c.node.key = "c"
    scene = Scene(fps=30)
    scene.add(*((a, c, b) if between else (a, b, c)))
    first = FadeOut(c, run_time=1 / 30) if faded else Wait(1 / 30)
    scene.timeline = Sequential(first, ReplacementTransform(VGroup(a, b), VGroup(Circle(), Square(0.5)), key="m"),
                                Wait(1 / 30))
    return scene


def test_a_family_with_another_object_between_its_members_is_refused_and_adjacent_members_build(
        pld_ir, tmp_path) -> None:
    """The morph's drawn node paints in one slot: members with another object of their
    band between them in the paint order would both move below it. Members added next to
    each other build, the circle drawn above the morph."""
    with pytest.raises(NotImplementedError, match=r"with c between them in the paint order.*morph each run of "
                                                  r"adjacent members separately"):
        _interleaved(between=True).to_wire()
    ev = golden.Evaluated(pld_ir, _interleaved(between=False), tmp_path)
    assert ev.visible("m.morph.0", 15) and ev.visible("m.morph.1", 15) and ev.visible("c", 15)


def test_what_is_between_the_members_but_not_drawn_there_is_not_refused(pld_ir, tmp_path) -> None:
    """The refusal above counts only what is drawn between the members when the morph
    starts: not a part the same animation fades (a matching's unmatched triangle, which
    Manim fades separately), nor an object faded out before it."""
    from palladion import Circle, Square, TransformMatchingShapes, Triangle, VGroup
    from palladion.timeline import Scene, Sequential, Wait

    s, t, c = Square(), Triangle(), Circle()
    t.node.key = "t"
    scene = Scene(fps=30)
    scene.add(VGroup(s, t, c))
    scene.timeline = Sequential(TransformMatchingShapes(VGroup(s, t, c), VGroup(Square(2.0), Circle(radius=2.0)),
                                                        key="m"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path, name="matching")
    assert ev.visible("m.morph.0", 15) and not ev.visible("t", 31)
    ev = golden.Evaluated(pld_ir, _interleaved(between=True, faded=True), tmp_path, name="faded")
    assert ev.visible("m.morph.0", 15) and not ev.visible("c", 15)
