"""Morphs of a part drawn inside an owner (C3 V5 M3, on V3's inner replacement, #167):
`ReplacementTransform`, `TransformFromCopy`, `FadeTransform` and `FadeTransformPieces`
whose source is a member of a group on screen, against pinned Manim frame by frame
(`v5_transform_part`, `morph_golden.py`); the owner and its other members stay drawn.
Where the paint order differs from Manim's (Manim draws a replacement inside the owner,
in the part's place among its members; here the drawn node and the target take the
owner's slot, directly above it), what is drawn here is asserted."""

from __future__ import annotations

import pytest

from palladion.timeline import Scene, Sequential, Wait

from . import golden, morph_golden
from .test_transform_fade import _copied, _leaves, _pieces

CASES = golden.load("v5_transform_part")


def _objects(case: dict, drawn_inside: bool) -> dict:
    """The case's program on Palladion's classes; `drawn_inside`, its group `g` an owner
    with a node of its own (Manim's VGroup as `Axes` or an equation are here: its members
    drawn inside it) in place of a collection (whose members are the scene's own)."""
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner

    steps = case["steps"]
    if drawn_inside:
        steps = [st for st in steps if st[:2] != ["new", "g"]]
    objs = golden.PROGRAMS.run(steps, golden.Namespace(), golden.Color, lambda step, v: None)
    if drawn_inside:
        objs["g"] = Owner(CoreGroup(key="g"), objs["s"], objs["p"], objs["r"])
    return objs


@pytest.mark.parametrize("drawn_inside", [True, False], ids=["in an owner", "in a collection"])
@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, drawn_inside, pld_ir, tmp_path) -> None:
    cls = case["steps"][-1][2]
    objs = _objects(case, drawn_inside)
    if cls == "ReplacementTransform":
        morph_golden.compare(case, pld_ir, tmp_path, objs=objs, gone=["p"], stays=["s", "r"])
    elif cls == "TransformFromCopy":  # the part stays where it is, in its owner
        morph_golden.compare(case, pld_ir, tmp_path, objs=objs, stays=["p", "s", "r"])
    else:
        def drawers(objs):
            if cls == "FadeTransform":
                return _leaves(objs["p"]) + _copied(objs["t"])
            return _pieces(objs["p"], objs["t"])
        morph_golden.compare(case, pld_ir, tmp_path, objs=objs, drawers=drawers, gone_after=["p"],
                             stays=["s", "r"])


def _owner_and_above():
    """`g`, an owner (a square, the part `p`, a triangle) and `y`, a square added after it,
    overlapping the part; `t`, the target."""
    from palladion import Circle, Square, Triangle
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner

    s, p, r = Square(0.8).shift([-2.0, 0.0, 0.0]), Circle(0.5), Triangle().shift([2.0, 0.0, 0.0])
    g = Owner(CoreGroup(key="g"), s, p, r)
    y = Square(0.6).shift([0.2, 0.0, 0.0])
    y.node.key = "y"
    t = Square(0.7).shift([0.0, 0.3, 0.0])
    t.node.key = "t"
    return g, p, y, t


def test_a_replaced_part_and_its_target_paint_directly_above_the_owner(pld_ir, tmp_path) -> None:
    """The morph node and then the target take the owner's slot, directly above it, below
    what the scene draws above the owner: as Manim, which draws both inside the owner.
    (Among the owner's own members they are above its later ones, where Manim draws them
    in the part's place: the module's named difference.)"""
    from palladion import ReplacementTransform

    from .test_transform_fade import _drawn

    g, p, y, t = _owner_and_above()
    scene = Scene(fps=30)
    scene.add(g, y)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(p, t, key="play", run_time=0.5), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    ev.pld_ir = pld_ir
    assert _drawn(ev, 0) == ["g", "y"]
    assert _drawn(ev, 8) == ["g", "play.morph", "y"]
    assert _drawn(ev, 16) == ["g", "t", "y"]


def test_a_part_faded_into_a_target_stays_in_its_owners_place(pld_ir, tmp_path) -> None:
    """`FadeTransform` of a part: the part fades in its owner's place, and the owner is
    not lifted above what the scene draws above it (Manim's play draws the part on top;
    lifting it here would lift the owner's other members too, for good: named
    difference); the copy of the target is drawn on top, and the target at the end."""
    from palladion import FadeTransform

    from .test_transform_fade import _drawn

    g, p, y, t = _owner_and_above()
    scene = Scene(fps=30)
    scene.add(g, y)
    scene.timeline = Sequential(Wait(1 / 30), FadeTransform(p, t, key="play", run_time=0.5), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    ev.pld_ir = pld_ir
    assert _drawn(ev, 8) == ["g", "y", "play.target.0"]
    assert _drawn(ev, 16) == ["g", "y", "t"]


# -- refusals ------------------------------------------------------------------------------
def _translucent(cls_name: str, opacity: float):
    """A circle in an owner whose own node's opacity is `opacity` (a VGroup has no node
    of its own), morphed by `cls_name` into a square above."""
    import palladion
    from palladion import Circle, Square
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner

    p = Circle(0.5, fill_opacity=1.0)
    owner = Owner(CoreGroup(key="owner"), Square(0.8).shift([-2.0, 0.0, 0.0]), p)
    owner.node.opacity = opacity
    scene = Scene(fps=30)
    scene.add(owner)
    scene.timeline = Sequential(getattr(palladion, cls_name)(p, Square(0.7, fill_opacity=1.0).shift([0, 1.5, 0])))
    return scene


def test_a_part_of_a_translucent_owner_is_refused_and_a_copy_of_it_builds() -> None:
    """The morph's target would arrive among the scene's own objects without the owner's
    opacity, where Manim leaves it inside the owner: refused, naming the rewrites. The
    controls: an owner at opacity 1, and a copy of the part morphed instead
    (`TransformFromCopy`, whose target Manim adds on top as here)."""
    with pytest.raises(NotImplementedError, match=r"replaces <Circle>, drawn inside Group 'owner', whose opacity when "
                                                  r"it starts is 0.5: .*TransformFromCopy\(part, target\)"):
        _translucent("ReplacementTransform", 0.5).to_wire()
    _translucent("ReplacementTransform", 1.0).to_wire()
    _translucent("TransformFromCopy", 0.5).to_wire()


@pytest.mark.parametrize("cls_name", ["ReplacementTransform", "TransformFromCopy", "FadeTransform",
                                      "FadeTransformPieces"])
def test_a_part_on_an_in_world_card_is_refused_and_one_drawn_on_the_screen_builds(cls_name) -> None:
    """What a morph draws is drawn on the screen, and a camera places the card: refused,
    naming the rewrite. The control: the same part with its own screen embedding (the
    nearest embedding set decides where a node is drawn)."""
    import palladion
    from palladion import Circle, Square
    from palladion.core import Camera, Node
    from palladion.mobject import InWorld, Mobject

    for screen in (False, True):
        p, q = Square(0.8), Circle(0.4).shift([2.0, 0.0, 0.0])
        if screen:
            p.node.embedding = Node.EMBEDDINGS["screen"]
        card = InWorld(p, q, key="card")
        scene = Scene(fps=30)
        scene.add(Mobject(Camera(key="camera")), card)
        scene.timeline = Sequential(getattr(palladion, cls_name)(p, Square(0.6).shift([0.0, 1.5, 0.0])))
        if screen:
            scene.to_wire()
        else:
            with pytest.raises(NotImplementedError, match=r"its source <Square> is drawn on the in-world card "
                                                          r"InWorld 'card'.*Morph shapes drawn on the screen"):
                scene.to_wire()


def test_a_part_whose_owner_a_succession_brings_on_at_its_end_is_refused_and_a_sequential_builds() -> None:
    """The kernel's refusal, reached through a morph: the owner comes on with the part only
    at the Succession's cleanup, after the morph took the part off; it names the
    Sequential that plays the two as two plays do."""
    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.timeline import Succession

    for form in (Succession, Sequential):
        a, b = Square(0.8), Circle(0.4).shift([2.0, 0.0, 0.0])
        g, x = VGroup(a, b), Circle(0.3).shift([0.0, -1.5, 0.0])
        scene = Scene(fps=30)
        scene.add(x)
        scene.timeline = form(ReplacementTransform(x, g), ReplacementTransform(a, Square(0.6).shift([0.0, 1.5, 0.0])))
        if form is Succession:
            with pytest.raises(NotImplementedError, match=r"write the two in a Sequential, Sequential\("
                                                          r"ReplacementTransform\(\.\.\.\), ReplacementTransform"):
                scene.to_wire()
        else:
            scene.to_wire()
