"""Manim CE 0.20.1 geometry and paint after replacement into a plain owner."""

import json
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests import golden
from palladion.animation.tests.morph_golden import compare_paint

DATA = Path(__file__).with_name("scenelist_gen") / "owner_views.jsonl"
ROWS = [json.loads(line) for line in DATA.read_text().splitlines()]
SUMMARY = ROWS.pop()


@pytest.mark.parametrize("name", SUMMARY["cases"])
def test_evaluated_owner_view_after_list_write(name, pld_ir):
    # The recorder makes its second item after the first play returns. The
    # tree form has to get the same result from items authored ahead of time.
    assert SUMMARY["manim"] == "0.20.1"
    scene = P.Scene(fps=SUMMARY["fps"])
    p = P.Square().shift(2 * P.LEFT)
    r = P.Circle().shift(3 * P.RIGHT)
    target = P.Triangle().shift(P.LEFT + 2 * P.UP)
    owner = P.VGroup(p, r)
    dot = P.Dot(2 * P.DOWN)
    p.node.key, r.node.key, target.node.key, dot.node.key = "p", "r", "target", "dot"
    scene.add(owner, dot)
    if name == "live":
        dot.always.next_to(owner, P.UP)
    action = {
        "fade": lambda: P.FadeOut(owner),
        "indicate": lambda: P.Indicate(owner),
        "write": lambda: P.Write(owner),
        "placement": lambda: dot.animate.next_to(owner, P.UP),
        "morph": lambda: P.ReplacementTransform(owner, P.VGroup(P.Square(), P.Triangle()), key="again"),
        "live": lambda: target.animate.shift(P.UP),
    }[name]()
    scene.timeline = P.Sequential(P.ReplacementTransform(p, target), action)
    ev = golden.Evaluated(pld_ir.exe, scene, pld_ir.tmp)
    rows = [row for row in ROWS if row["case"] == name]
    assert [row["frame"] for row in rows] == list(range(0 if name == "live" else 10, 20))
    assert list(owner.submobjects) == [p, r]
    keys = {"morph": ["again.morph.0", "again.morph.1"], "placement": ["dot"], "live": ["dot"]}
    for row in rows:
        f = row["frame"]
        for key, expected in zip(keys.get(name, ["target", "r"]), row["members"], strict=True):
            at = f"{name}: {key} at frame {f}"
            points = ev.points(key, f)
            bounds = np.r_[points.min(axis=0)[:2], points.max(axis=0)[:2]]
            np.testing.assert_allclose(bounds, expected["bounds"], atol=8 / 1080, rtol=0, err_msg=at)
            compare_paint(ev.style(key, f), np.array(expected["style"]), at)
            assert ev.visible(key, f), at


def _centre(ev, key, frame):
    points = ev.points(key, frame)
    return (points.max(axis=0) + points.min(axis=0)) / 2


def test_live_lists_follow_opposite_sides_of_the_same_replacement(pld_ir):
    # The target already belongs to left. Scene.replace takes it out of
    # left before writing it into right. An absent slot is not a zero-sized
    # box at the origin, even though all remaining x coordinates are negative.
    p = P.Square().shift(P.RIGHT)
    t = P.Square().shift(4 * P.RIGHT)
    x = P.Square().shift(4 * P.LEFT)
    left, right = P.VGroup(t, x), P.VGroup(p)
    a, b = P.Dot(key="left"), P.Dot(key="right")
    a.always.move_to(left)
    b.always.move_to(right)
    scene = P.Scene(fps=10)
    scene.add(left, right, a, b)
    scene.timeline = P.Sequential(P.ReplacementTransform(p, t), t.animate.shift(P.UP))
    wire = scene.to_wire()
    ev = golden.Evaluated(pld_ir.exe, scene, pld_ir.tmp)
    assert wire == scene.to_wire()
    assert list(left.submobjects) == [t, x] and list(right.submobjects) == [p]
    for f in (0, 5, 9):
        np.testing.assert_allclose(_centre(ev, "left", f), P.ORIGIN, atol=1e-6)
    for f in (10, 15, 19):
        np.testing.assert_allclose(_centre(ev, "left", f), 4 * P.LEFT, atol=1e-6)
        expect = 4 * P.RIGHT + P.UP * P.rate.smooth((f - 10) / 10)
        np.testing.assert_allclose(_centre(ev, "right", f), expect, atol=1e-6)


def test_live_reader_of_an_edited_typeset_owner_needs_a_plain_group():
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    def build(owner):
        dot = P.Dot()
        dot.always.next_to(owner, P.UP)
        s = P.Scene(fps=10)
        s.add(owner, dot)
        s.timeline = P.Sequential(P.ReplacementTransform(owner[0], P.Triangle()), P.Wait(1))
        return s.to_wire()

    with using_measure_provider(FakeStructures()):
        with pytest.raises(NotImplementedError, match="LIVE_OWNER.*VGroup"):
            build(P.MathTex("a", "+", "b"))
        build(P.VGroup(P.MathTex("a"), P.MathTex("+"), P.MathTex("b")))


def test_deferred_setup_can_make_its_own_collection_but_not_edit_an_authored_one():
    p, r, t = P.Square(), P.Circle(), P.Triangle()
    group = P.VGroup(p, r)

    class CheckingFade(P.FadeOut):
        def _set_up(self):
            assert self.mobject is not group  # never a first, stale hand-over
            temp = P.VGroup(*self.mobject.submobjects)
            assert list(temp.submobjects) == [t, r]
            if self.attempt:
                group.add(P.Dot())
            return super()._set_up()

    scene = P.Scene(fps=10)
    scene.add(group)
    fade = CheckingFade(group)
    scene.timeline = P.Sequential(P.ReplacementTransform(p, t), fade)
    parents = dict(r._parents)
    fade.attempt = True
    with pytest.raises(RuntimeError, match="CheckingFade.*VGroup"):
        scene.to_wire()
    assert list(group.submobjects) == [p, r] and r._parents == parents
    fade.attempt = False
    assert scene.to_wire() == scene.to_wire()
    assert r._parents == parents


def test_matching_needs_its_declared_members_before_the_play():
    from palladion.timeline.owners import OwnerRefused

    def build(explicit):
        x, y, t = P.Square(), P.Circle(), P.Triangle()
        source = P.VGroup(x, y)
        target = P.VGroup(P.Triangle(), P.Circle())
        scene = P.Scene(fps=10)
        scene.add(source)
        scene.timeline = P.Sequential(P.ReplacementTransform(x, t),
                                      P.TransformMatchingShapes(P.VGroup(t, y) if explicit else source, target))
        scene.to_wire()

    with pytest.raises(OwnerRefused, match="TransformMatchingShapes"):
        build(False)
    build(True)
