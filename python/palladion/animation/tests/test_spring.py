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

from palladion import Square, Triangle, ValueTracker, VGroup
from palladion import expr as X
from palladion.animation import SpringTo
from palladion.timeline import Parallel, Scene, Sequential, Wait

from . import golden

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


def built(pld_ir, scene, tmp_path, name="scene") -> subprocess.CompletedProcess:
    wire = tmp_path / f"{name}.wire"
    wire.write_bytes(scene.to_wire())
    return subprocess.run([pld_ir, "build", str(wire), "-o", str(tmp_path / f"{name}.pldn")], capture_output=True,
                          text=True)


@pytest.mark.parametrize("target", [lambda t: (X.time(), 1.0), lambda t: (t.get_value(), 1.0)],
                         ids=["of time", "a tracker's value"])
def test_a_collections_target_that_varies_is_refused(target) -> None:
    """The members move by the unit response of one spring times the displacement to the
    target, which is a spring toward the target only while the target holds still."""
    t = ValueTracker(1.0)
    g = VGroup(Square(), Triangle())
    scene = Scene()
    scene.add(g)
    scene.timeline = Sequential(SpringTo(g, target(t), **SPRING))
    with pytest.raises(NotImplementedError, match=r"takes a target of constant numbers.*only while the target holds "
                                                  r"still"):
        scene.to_wire()


def test_a_single_nodes_target_that_varies(pld_ir, tmp_path) -> None:
    """Unchanged, and recorded: one node follows a target of time (the engine's spring
    toward a moving target), and a target that reads another node is refused by the
    build, which does not bake a spring's reads yet."""
    a = Square(key="a")
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(SpringTo(a, (X.time(), 1.0), **SPRING))
    assert built(pld_ir, scene, tmp_path).returncode == 0
    t = ValueTracker(1.0)
    scene.timeline = Sequential(SpringTo(a, (t.get_value(), 1.0), **SPRING))
    p = built(pld_ir, scene, tmp_path, "read")
    assert p.returncode == 1 and '"code":"SCHEMA_MEMBER_UNIMPLEMENTED"' in p.stderr
    assert "Spring.target is baked at build" in p.stderr and "reads another node" in p.stderr


def test_the_spring_number_is_keyed_from_the_animation(pld_ir, tmp_path) -> None:
    """The number a collection's spring runs is a made node: `<key>.spring` (Z4's
    `child_key`), unkeyed when the animation is."""
    a, b = Square(key="a").shift((-2.0, 0, 0)), Triangle(key="b").shift((2.0, 0, 0))
    scene = Scene(fps=30)
    scene.add(VGroup(a, b))
    scene.timeline = Sequential(SpringTo(VGroup(a, b), TARGET, key="hop", **SPRING),
                                SpringTo(VGroup(a, b), (0.0, 0.0), **SPRING))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                     check=True).stdout)
    trackers = [n.get("key") for n in dump["composition"]["nodes"] if n["kind"]["type"] == "Tracker"]
    assert len(trackers) == 2 and set(trackers) == {"hop.spring", None}


@pytest.mark.parametrize("node_first", [True, False], ids=["node, then collection", "collection, then node"])
def test_a_node_spring_and_a_collection_spring_on_one_node_are_refused(node_first) -> None:
    """A limitation of the engine, refused at the spring's check: the collection's form
    puts a read on each member's translation track, and the build bakes a spring only on
    a track whose values read no other node (`cpp/eval/src/validate.cpp`,
    `refuse_spring_reads`), in either order. Spring the collection both times instead
    (the next test)."""
    a, b = Square(key="a").shift((-2.0, 0, 0)), Triangle(key="b").shift((2.0, 0, 0))
    scene = Scene(fps=30)
    scene.add(VGroup(a, b))
    one, both = SpringTo(a, (0.0, 1.0), **SPRING), SpringTo(VGroup(a, b), TARGET, **SPRING)
    scene.timeline = Sequential(one, both) if node_first else Sequential(both, one)
    with pytest.raises(NotImplementedError, match=r"Square 'a' is sprung alone \(the SpringTo at .*\) and moved by a "
                                                  r"collection's spring .*Spring it as a collection both times"):
        scene.to_wire()


def test_springing_the_collection_both_times_builds_and_starts_where_the_first_left(pld_ir, tmp_path) -> None:
    """The rewrite of the case above: `a` alone is the collection `VGroup(a)`. The second
    spring starts from where the first left (its value, held), and from rest: its motion
    is the unit response of a spring from rest times one displacement, so the first's
    velocity is not carried over, as a node's second spring does not carry it either (the
    engine's bake starts every spring at velocity 0)."""
    def pair():
        return Square(key="a").shift((-2.0, 0, 0)), Triangle(key="b").shift((2.0, 0, 0))

    a, b = pair()
    unit = Square(side_length=0.25, key="unit")  # the unit response, from rest
    scene = Scene(fps=30)
    scene.add(VGroup(a, b), unit)
    first = SpringTo(VGroup(a), (0.0, 1.0), **SPRING)
    scene.timeline = Parallel(Sequential(first, SpringTo(VGroup(a, b), TARGET, **SPRING)),
                              Sequential(Wait(1.5), SpringTo(unit, (1.0, 0.0), **SPRING)))
    ev = golden.Evaluated(pld_ir, scene, tmp_path, "both")
    a2, b2 = pair()  # the first spring alone
    alone = Scene(fps=30)
    alone.add(VGroup(a2, b2))
    alone.timeline = Sequential(SpringTo(VGroup(a2), (0.0, 1.0), **SPRING))
    left = golden.Evaluated(pld_ir, alone, tmp_path, "alone")
    assert ev.prop("a", "translation", 45) == left.prop("a", "translation", 45)  # where the first left it
    ta = np.array([ev.prop("a", "translation", f) for f in range(45, 91)])
    tb = np.array([ev.prop("b", "translation", f) for f in range(45, 91)])
    s = np.array([ev.prop("unit", "translation", f)[0] for f in range(45, 91)])
    da, db = ta - ta[0], tb - tb[0]
    np.testing.assert_allclose(da, db, rtol=0, atol=1e-12)
    assert np.linalg.norm(ta[0] - np.array([ev.prop("a", "translation", 44)])) > 1e-4  # it was moving at the hand-off
    np.testing.assert_allclose(np.outer(s, da[-1]), da * s[-1], rtol=0, atol=1e-9)  # from rest


def _owned_pair():
    """`a` a member of an owner placed, scaled and turned, `b` at the scene's root."""
    a = Square(side_length=1.0, key="a").shift((-2.0, 0.5, 0))
    b = Triangle(key="b").shift((1.0, -1.5, 0))
    box = golden.Owned(VGroup(a), key="box")
    box.scale(1.5).rotate(0.4).shift((-0.5, 0.25, 0.0))
    return a, b, box


def test_a_member_under_an_owner_moves_by_the_shared_displacement_in_the_scene(pld_ir, tmp_path) -> None:
    """A collection's member drawn inside an owner moves through the owner's frame: its
    points in the scene move by the same displacement as a member at the root, the
    centre's spring."""
    a, b, box = _owned_pair()
    group = VGroup(a, b)
    centre = group.get_center()
    ref, d = reference(centre)
    scene = Scene(fps=30)
    scene.add(box, b, ref)
    scene.timeline = Parallel(SpringTo(group, TARGET, **SPRING), SpringTo(ref, d, **SPRING))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    n = 46
    tr = translations(ev, "ref", n)
    pa0, pb0 = ev.points("a", 0), ev.points("b", 0)
    for k in range(n):
        np.testing.assert_allclose(ev.points("a", k) - pa0, np.broadcast_to(tr[k], pa0.shape), rtol=0, atol=1e-9)
        np.testing.assert_allclose(ev.points("b", k) - pb0, np.broadcast_to(tr[k], pb0.shape), rtol=0, atol=1e-9)
    assert np.abs(tr[-1, :2] - (np.array(TARGET) - centre[:2])).max() < 0.05 and np.abs(tr[:, 0]).max() > 0.5


def test_a_single_node_under_an_owner_is_refused_naming_the_collection() -> None:
    """Its translation is in the owner's coordinates, and the bake takes no reads to take
    the target there."""
    a, _, box = _owned_pair()
    scene = Scene()
    scene.add(box)
    scene.timeline = Sequential(SpringTo(a, TARGET, **SPRING))
    with pytest.raises(NotImplementedError, match=r"SpringTo of .*drawn inside an owner.*SpringTo\(VGroup\(m\), "
                                                  r"target\)` with a target of constant numbers"):
        scene.to_wire()


@pytest.mark.parametrize("owner_moves", ["beside", "after"])
def test_a_member_under_an_owner_that_may_move_during_the_spring_is_refused(owner_moves, pld_ir, tmp_path) -> None:
    """The member moves in its owner's coordinates as they stand when the spring starts:
    an owner turned beside the spring would carry the centre away from the target, and is
    refused when the spring is planned; turned after the spring, it builds."""
    from palladion.timeline import Parallel

    a, b, box = _owned_pair()
    group = VGroup(a, b)
    scene = Scene(fps=30)
    scene.add(box, b)
    spring, turn = SpringTo(group, TARGET, **SPRING), box.animate(run_time=1.0).rotate(0.5)
    if owner_moves == "beside":
        scene.timeline = Parallel(spring, turn)
        with pytest.raises(NotImplementedError, match=r"SpringTo at .* whose member is drawn inside Owned, which may "
                                                      r"move while it plays.*Move the owner before or after the "
                                                      r"spring, or take the member out of the owner"):
            scene.to_wire()
    else:
        scene.timeline = Sequential(spring, turn)
        scene.to_wire()


def test_a_member_under_an_owner_whose_paint_changes_beside_the_spring_builds() -> None:
    """The control of the refusal above: a change of the owner's paint moves nothing."""
    from palladion import FadeToColor
    from palladion.timeline import Parallel

    a, b, box = _owned_pair()
    scene = Scene(fps=30)
    scene.add(box, b)
    scene.timeline = Parallel(SpringTo(VGroup(a, b), TARGET, **SPRING), FadeToColor(box, "#FC6255"))
    scene.to_wire()


@pytest.mark.parametrize("by", [0.0, 0.5])
def test_a_member_under_an_owner_collapsed_before_the_spring_is_refused(by) -> None:
    """The direct forms' collapsed-owner check (`_direct.uncollapsed`) reaches SpringTo:
    after the owner is scaled to 0 the spring is refused; scaled to 0.5, it builds."""
    a, b, box = _owned_pair()
    scene = Scene(fps=30)
    scene.add(box, b)
    scene.timeline = Sequential(box.animate.scale(by), SpringTo(VGroup(a, b), TARGET, **SPRING))
    if by:
        scene.to_wire()
    else:
        with pytest.raises(NotImplementedError, match=r"SpringTo at .* moves .* inside Owned box, collapsed to a "
                                                      r"scale of 0 before it"):
            scene.to_wire()


VALUES = {"placed": lambda x, v: x.shift((v, 0, 0)), "turned": lambda x, v: x.rotate(v, about_point=(2, 0, 0))}


@pytest.mark.parametrize("follow", VALUES)
def test_an_object_that_follows_a_value_springs_as_a_group_and_goes_on_with_the_value(follow, pld_ir, tmp_path) -> None:
    """Held to numbers: what the value does after the spring is added to where the spring brought the centre."""
    def film(live):
        k = ValueTracker(.7)
        x = VALUES[follow](Triangle(key="x"), k.value if live else .7)
        scene = Scene(fps=20)
        scene.add(k, x)
        scene.play(SpringTo(VGroup(x), TARGET, **SPRING))
        scene.wait(.2)
        if live:
            scene.play(k.animate.set_value(1.5), run_time=.2)
        scene.wait(.1)
        ev = golden.Evaluated(pld_ir, scene, tmp_path)
        return [np.asarray(ev.points("x", f))[:, :2] for f in range(len(ev.frames))]

    live, still = film(True), film(False)
    for a, b in zip(live[:20], still[:20], strict=True):
        np.testing.assert_allclose(a, b, atol=1e-6)
    from_, to = (VALUES[follow](Triangle(), v).get_center()[:2] for v in (.7, 1.5))
    ends = [(p.min(0) + p.max(0)) / 2 for p in (live[-1], still[-1])]
    if follow == "placed":
        np.testing.assert_allclose(ends[0] - ends[1], to - from_, atol=1e-6)
    assert np.abs(ends[1] - np.array(TARGET)).max() < .05


@pytest.mark.parametrize("follow", VALUES)
def test_a_lone_spring_of_an_object_whose_place_follows_a_value_names_the_group(follow) -> None:
    k = ValueTracker(.7)
    x = VALUES[follow](Triangle(), k.value)
    scene = Scene()
    scene.add(k, x)
    scene.play(SpringTo(x, TARGET, **SPRING))
    with pytest.raises(NotImplementedError, match=r"(?s)SpringTo of <Triangle.*test_spring\.py.*follows a value.*"
                                                  r"SpringTo\(VGroup\(x\), target\)"):
        scene.to_wire()
