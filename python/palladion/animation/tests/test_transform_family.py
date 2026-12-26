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


def _scene(*adds, fps: int = 30):
    from palladion.timeline import Scene

    scene = Scene(fps=fps)
    scene.add(*adds)
    return scene


def _keyed(**handles) -> None:
    for key, h in handles.items():
        h.node.key = key


def test_a_new_selection_for_a_morph_does_not_move_its_paint_slot(pld_ir, tmp_path) -> None:
    from palladion import Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.timeline import Sequential, Wait

    under, over = Square(), Triangle()
    a0, a1, b0, b1, b2 = Square(1.0), Circle(), Triangle(), Circle(0.3), Square(0.4)
    _keyed(under=under, over=over, a0=a0, a1=a1, b0=b0, b1=b1, b2=b2)
    scene = _scene(under, VGroup(a0, a1), over)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(VGroup(a0, a1), VGroup(b0, b1, b2)), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert ev.drawn(0) == ["under", "a0", "a1", "over"]
    for k in (1, 15, 30, 31):
        assert ev.drawn(k) == ["under", "b0", "b1", "b2", "over"], k


def test_a_repeated_member_comes_in_from_nothing_in_fill_and_stroke_alike(pld_ir, tmp_path) -> None:
    """Manim's repeat starts at opacity 0 in fill and stroke alike, whatever the member itself is drawn at."""
    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.rate import smooth
    from palladion.timeline import Sequential

    a, b = VGroup(Square(fill_opacity=0.5)), VGroup(Circle(fill_opacity=1.0), Circle(fill_opacity=1.0))
    _keyed(b0=b[0], b1=b[1])
    scene = _scene(a)
    scene.timeline = Sequential(ReplacementTransform(a, b))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for k in range(30):
        r = float(smooth(k / 30))
        assert ev.style("b0", k)[[3, 7]] == pytest.approx([0.5 + 0.5 * r, 1.0], abs=golden.TOL), k
        assert ev.style("b1", k)[[3, 7]] == pytest.approx([r, r], abs=golden.TOL), k


def test_a_faded_copys_paint_changed_before_the_morph_draws_the_morph_of_that_paint(pld_ir, tmp_path) -> None:
    """The morph starts from the stroke opacity the `.animate` chain left (0.5), as Manim's
    does: its frames are those of the morph of a square authored at that opacity."""
    import numpy as np

    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.timeline import Sequential, Wait

    def evaluated(animated: bool):
        s = Square() if animated else Square().set_stroke(opacity=0.5)
        a, b = VGroup(s), VGroup(Circle(), Circle())
        _keyed(b0=b[0], b1=b[1])
        scene = _scene(a)
        first = s.animate.set_stroke(opacity=0.5) if animated else Wait(1)
        scene.timeline = Sequential(first, ReplacementTransform(a, b), Wait(1 / 30))
        return golden.Evaluated(pld_ir, scene, tmp_path, name=f"animated{animated}")

    got, want = evaluated(True), evaluated(False)
    for f in range(30, 60):  # the morph's frames
        assert got.drawn(f) == want.drawn(f) == ["b0", "b1"], f
        for k in ("b0", "b1"):
            np.testing.assert_allclose(got.points(k, f), want.points(k, f), rtol=0, atol=golden.TOL, err_msg=f"{k} {f}")
            np.testing.assert_allclose(got.style(k, f), want.style(k, f), rtol=0, atol=golden.TOL, err_msg=f"{k} {f}")
    assert got.style("b1", 45)[7] > 0  # the faded copy comes in: its stroke is drawn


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


def test_nothing_of_a_morph_is_left_in_a_package_that_does_not_play_it() -> None:
    """A morph that a compile played gives its nodes drawings; once taken off the timeline, the
    package is the one built without it."""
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
    from palladion.timeline import Sequential, Wait

    from .golden import Owned

    def scene(owned: bool):
        a, b = (Owned if owned else VGroup)(Square(), Circle()), VGroup(Triangle(), Square(0.5))
        _keyed(b0=b[0], b1=b[1])
        sc = _scene(a)
        sc.timeline = Sequential(ReplacementTransform(a, b), Wait(1 / 30))
        return sc

    with pytest.raises(NotImplementedError, match=r"through its own node.*fade it into the target \(FadeTransform\)"):
        scene(owned=True).to_wire()
    assert golden.Evaluated(pld_ir, scene(owned=False), tmp_path).drawn(15) == ["b0", "b1"]


@pytest.mark.parametrize("z0, z1, order", [(0, 0, "xyo"), (2, 0, "yox")])
def test_each_member_of_a_family_keeps_the_z_index_band_of_the_one_it_comes_from(z0, z1, order, pld_ir, tmp_path) -> None:
    """Members at `z0` and `z1` beside an object at 1, morphing into two that say no band of their own."""
    from palladion import Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.timeline import Sequential, Wait

    a0, a1, over = Square().set_z_index(z0), Circle().set_z_index(z1), Triangle().set_z_index(1)
    b = VGroup(Triangle(), Square(0.5))
    _keyed(x=b[0], y=b[1], o=over)
    scene = _scene(VGroup(a0, a1), over)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(VGroup(a0, a1), b), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for k in (1, 15, 30, 31):
        assert ev.drawn(k) == list(order), k


@pytest.mark.parametrize("between, order", [(True, "xcy"), (False, "xyc")])
def test_what_lies_between_two_members_stays_between_what_they_turn_into(between, order, pld_ir, tmp_path) -> None:
    """Two objects of the scene with a circle added between them, or after them, morphing as one family."""
    from palladion import Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.timeline import Sequential, Wait

    a, b, c, into = Square(), Triangle(), Circle(radius=1.5), VGroup(Circle(), Square(0.5))
    _keyed(a=a, b=b, c=c, x=into[0], y=into[1])
    scene = _scene(*((a, c, b) if between else (a, b, c)))
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(VGroup(a, b), into), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for k in (1, 15, 30, 31):
        assert ev.drawn(k) == list(order), k


def test_an_unmatched_part_fades_between_the_parts_that_morph(pld_ir, tmp_path) -> None:
    from palladion import Circle, Square, TransformMatchingShapes, Triangle, VGroup
    from palladion.timeline import Sequential, Wait

    a, b = VGroup(Square(), Triangle(), Circle()), VGroup(Square(2.0), Circle(radius=2.0))
    _keyed(s=a[0], t=a[1], c=a[2], x=b[0], y=b[1])
    scene = _scene(a)
    scene.timeline = Sequential(TransformMatchingShapes(a, b), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert sorted(ev.drawn(15)) == ["t", "x", "y"] and ev.drawn(30) == ["x", "y"]
