"""`SpringTo` of a collection (C3 V5; AD12's constructor): every member moves by one shared
displacement, the spring of the collection's centre as it stands when the spring starts,
so the centre arrives at the target; a single node is unchanged. There is no Manim
reference: the evidence is evaluation of the built package against a single node
sprung from that centre (`golden.Evaluated`, in doubles)."""

from __future__ import annotations

import json
import subprocess

import numpy as np
import pytest

from palladion import Square, Triangle, VGroup
from palladion.animation import SpringTo
from palladion.timeline import Parallel, Scene, Sequential, Wait

from . import golden
from .hand_over import hand_over

SPRING = dict(stiffness=60.0, damping=6.0, run_time=1.5)
TARGET = (2.0, 1.0)


def translations(ev, key: str, frames: int) -> np.ndarray:
    return np.array([ev.prop(key, "translation", k) for k in range(frames)])


def reference(centre) -> tuple:
    """A node at the origin (its translation 0), and the target that gives its spring the
    displacement of a spring from `centre` to `TARGET`: the motion the collection's
    centre should make."""
    d = np.array([*TARGET, 0.0]) - np.asarray(centre, dtype=float)
    return Square(side_length=0.25, key="ref"), tuple(d)


def test_a_collections_members_move_by_the_spring_of_its_centre(pld_ir, tmp_path) -> None:
    a = Square(side_length=1.0, key="a").shift((-2.0, 0.5, 0))
    b = Triangle(key="b").shift((1.0, -1.5, 0))
    group = VGroup(a, b)
    centre = group.get_center()
    ref, d = reference(centre)
    scene = Scene(fps=30)
    scene.add(group, ref)
    scene.timeline = Parallel(SpringTo(group, TARGET, **SPRING), SpringTo(ref, d, **SPRING))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    n = 46  # 1.5 s and the frame after
    ta, tb, tr = (translations(ev, k, n) for k in ("a", "b", "ref"))
    da, db = ta - ta[0], tb - tb[0]
    np.testing.assert_allclose(da, db, rtol=0, atol=1e-12)  # one displacement
    np.testing.assert_allclose(da, tr, rtol=0, atol=1e-9)  # the centre's spring
    assert np.abs(centre[:2] + da[-1, :2] - np.array(TARGET)).max() < 0.05  # the centre settling onto the target
    assert np.abs(np.diff(da[:, 0])).max() > 0.01  # and it moves


def test_the_centre_is_the_one_when_the_spring_starts(pld_ir, tmp_path) -> None:
    """A move before the spring: the centre is read when the spring starts (a captured
    read), not the base's."""
    a = Square(side_length=1.0, key="a").shift((-2.0, 0.5, 0))
    b = Triangle(key="b").shift((1.0, -1.5, 0))
    group = VGroup(a, b)
    shift = np.array([0.5, 1.0, 0.0])
    ref, d = reference(group.get_center() + shift)
    scene = Scene(fps=30)
    scene.add(group, ref)
    scene.timeline = Parallel(Sequential(group.animate(run_time=0.5).shift(shift), SpringTo(group, TARGET, **SPRING)),
                              Sequential(Wait(0.5), SpringTo(ref, d, **SPRING)))
    hand_over(scene)
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    frames = range(15, 61)
    ta, tb, tr = (np.array([ev.prop(k, "translation", f) for f in frames]) for k in ("a", "b", "ref"))
    np.testing.assert_allclose(ta - ta[0], tb - tb[0], rtol=0, atol=1e-12)
    np.testing.assert_allclose(ta - ta[0], tr, rtol=0, atol=1e-9)


def test_a_handle_whose_members_are_drawn_inside_its_node_moves_that_node(pld_ir, tmp_path) -> None:
    """Members drawn inside the handle's node move with it: the node carries the shared
    displacement, from the centre of the whole family."""
    a = Square(side_length=1.0, key="a").shift((-2.0, 0.5, 0))
    b = Triangle(key="b").shift((1.0, -1.5, 0))
    a.add(b)
    ref, d = reference(a.get_center())
    scene = Scene(fps=30)
    scene.add(a, ref)
    scene.timeline = Parallel(SpringTo(a, TARGET, **SPRING), SpringTo(ref, d, **SPRING))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    ta, tr = translations(ev, "a", 46), translations(ev, "ref", 46)
    np.testing.assert_allclose(ta - ta[0], tr, rtol=0, atol=1e-9)


def test_a_single_node_springs_its_translation_to_the_target(pld_ir, tmp_path) -> None:
    """Unchanged: one spring clip on the node's own translation (AD12), and nothing else.
    Its translation, not its centre, arrives at the target: a shape's points edited in
    its base (`shift`) keep their offset from it."""
    a = Square(side_length=1.0, key="a").shift((-2.0, 0.5, 0))
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(SpringTo(a, TARGET, **SPRING))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                     check=True).stdout)
    kinds = [n["kind"]["type"] for n in dump["composition"]["nodes"]]
    assert kinds == ["Group", "Path2D"], kinds
    t = translations(ev, "a", 46)
    assert np.all(t[0] == 0) and np.abs(t[-1, :2] - np.array(TARGET)).max() < 0.05


@pytest.mark.parametrize("make", [lambda: VGroup(), lambda: VGroup(VGroup())], ids=["empty", "no drawn member"])
def test_a_collection_with_nothing_to_move_is_refused(make) -> None:
    g = make()
    scene = Scene()
    scene.add(g)
    scene.timeline = Sequential(SpringTo(g, TARGET, **SPRING))
    with pytest.raises(ValueError, match="SpringTo.*nothing"):
        scene.to_wire()
