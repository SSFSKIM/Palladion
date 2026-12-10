"""Morphs of a part drawn inside an owner (C3 V5 M3, on V3's inner replacement, #167):
`ReplacementTransform`, `TransformFromCopy`, `FadeTransform` and `FadeTransformPieces`
whose source is a member of a group on screen, against pinned Manim frame by frame
(`v5_transform_part`, `morph_golden.py`), everything the scene draws at each frame
included (the owner's other members' points and paint, the target only once it is on
screen in Manim, the copy of a fade's target only while it plays).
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
        ev, objs = morph_golden.compare(case, pld_ir, tmp_path, objs=objs, gone=["p"], stays=["s", "r"])
    elif cls == "TransformFromCopy":  # the part stays where it is, in its owner
        ev, objs = morph_golden.compare(case, pld_ir, tmp_path, objs=objs, stays=["p", "s", "r"])
    else:
        def drawers(objs):
            if cls == "FadeTransform":
                return _leaves(objs["p"]) + _copied(objs["t"])
            return _pieces(objs["p"], objs["t"])
        ev, objs = morph_golden.compare(case, pld_ir, tmp_path, objs=objs, drawers=drawers, gone_after=["p"],
                                        stays=["s", "r"])
        frames = case["frames"]
        for m in objs["t"].family_members_with_points():  # the real target only from the clean-up on
            assert all(not ev.visible(m.node.key, k) for k in range(frames + 1)), "the target is drawn during the fade"
        for i in range(len(objs["t"].family_members_with_points())):  # the copy only while the play runs
            assert not ev.visible(f"play.target.{i}", frames + 1), "the copy of the target stays after the play"
    morph_golden.compare_cast(case, ev)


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


def test_what_of_a_faded_source_is_drawn_outside_an_owner_still_comes_to_the_front(pld_ir, tmp_path) -> None:
    """`FadeTransform` (and its pieces) of a group holding a part and a shape of the
    scene's own: Manim's play draws both on top; here the shape comes to the front, above
    `y`, added after it, and only the part stays in its owner's place (named difference)."""
    from palladion import Circle, FadeTransform, FadeTransformPieces, Square, VGroup

    from .test_transform_fade import _drawn

    for cls in (FadeTransform, FadeTransformPieces):
        g, p, y, t = _owner_and_above()
        z = Circle(0.3).shift([0.0, -1.5, 0.0])
        z.node.key = "z"
        scene = Scene(fps=30)
        scene.add(g, z, y)
        target = VGroup(t, Square(0.3).shift([1.0, 1.0, 0.0])) if cls is FadeTransformPieces else t
        scene.timeline = Sequential(Wait(1 / 30), cls(VGroup(p, z), target, key="play", run_time=0.5), Wait(1 / 30))
        ev = golden.Evaluated(pld_ir, scene, tmp_path, name=cls.__name__)
        ev.pld_ir = pld_ir
        assert _drawn(ev, 0) == ["g", "z", "y"]
        during = _drawn(ev, 8)
        assert during[:3] == ["g", "y", "z"], (cls.__name__, during)


# -- refusals, each with its remedy applied as worded ---------------------------------------
def _built(scene, pld_ir, tmp, name="scene"):
    """The scene built to a package and evaluated (a refusal's remedy builds)."""
    ev = golden.Evaluated(pld_ir, scene, tmp, name=name)
    ev.pld_ir = pld_ir
    return ev


def _part_then(*later, form=Sequential, opacity: float = 1.0):
    """`g` (an owner: a square, the part `p`, a triangle) on screen at `opacity`;
    `ReplacementTransform(p, t)`, then `later(g, p, t)`'s animations, in `form`."""
    from palladion import ReplacementTransform

    g, p, _, t = _owner_and_above()
    g.node.opacity = opacity
    scene = Scene(fps=30)
    scene.add(g)
    scene.timeline = form(ReplacementTransform(p, t, key="play"), *[f(g, p, t) for f in later])
    return scene, g, t


_LATER = {  # a later animation of the owner, and the same with the target named beside the owner
    "FadeOut": (lambda g, p, t: __import__("palladion").FadeOut(g),
                lambda g, p, t: __import__("palladion").FadeOut(__import__("palladion").Group(g, t))),
    ".animate": (lambda g, p, t: g.animate.shift([1.0, 0.0, 0.0]),
                 lambda g, p, t: __import__("palladion").Group(g, t).animate.shift([1.0, 0.0, 0.0])),
    "Indicate": (lambda g, p, t: __import__("palladion").Indicate(g),
                 lambda g, p, t: __import__("palladion").Indicate(__import__("palladion").Group(g, t))),
}
_AFTER = (r"acts on <Owner key='g'>, inside which ReplacementTransform at .* put <Square key='t'> in the place of "
          r"its part: Manim's clean-up \(Scene.replace\) makes <Square key='t'> one of the owner's members.*Name it "
          r"with the owner, Group\(owner, target\) in place of the owner, in an animation played after "
          r"ReplacementTransform in a Sequential \(a group cleans its members up at its own end, after its later "
          r"members begin\)$")


@pytest.mark.parametrize("shape", list(_LATER))
def test_an_animation_of_the_owner_after_its_part_is_replaced_is_refused_and_one_naming_the_target_builds(
        shape, pld_ir, tmp_path) -> None:
    """Manim's clean-up puts the target among the owner's members, so a later animation of
    the owner acts on it too; here the target is drawn apart from the owner and would stay
    behind (a `FadeOut` would leave it on screen). Refused; the remedy, `Group(owner,
    target)` after the morph, builds, and a FadeOut of it leaves nothing behind."""
    bare, named = _LATER[shape]
    with pytest.raises(NotImplementedError, match=_AFTER):
        _part_then(bare)[0].to_wire()
    scene, g, t = _part_then(named)
    ev = _built(scene, pld_ir, tmp_path)
    if shape == "FadeOut":
        last = len(ev.frames) - 1
        assert not ev.visible("t", last) and not ev.visible("g", last), "the target stays behind"


@pytest.mark.parametrize("form", ["AnimationGroup", "Succession"])
def test_an_owners_fade_in_a_group_with_its_parts_replacement_is_refused_and_played_after_it_builds(
        form, pld_ir, tmp_path) -> None:
    """A `FadeOut` of the owner in a group with the replacement, beside it or after it in
    a Succession: Manim's group cleans its members up at its own end, the replacement first,
    so the owner's removal takes the target with it, and the morph's result fades with the
    owner. Refused, even with the target named (here the clean-up's target comes on only at
    the group's end); the remedy as worded, the fade of both after the morph in a
    Sequential, builds."""
    from palladion import FadeOut, Group
    from palladion.timeline import composition

    for named in (False, True):
        with pytest.raises(NotImplementedError, match=_AFTER):
            _part_then(lambda g, p, t: FadeOut(Group(g, t) if named else g),
                       form=getattr(composition, form))[0].to_wire()
    _built(_part_then(lambda g, p, t: FadeOut(Group(g, t)))[0], pld_ir, tmp_path)


def test_after_a_chain_of_replacements_the_owner_is_named_with_what_holds_the_parts_place(pld_ir, tmp_path) -> None:
    """`p` into `t`, then `t` into `u`: Manim's `u` is the owner's member now. The refusal
    names `u`, and naming it with the owner builds; a target faded out before the owner's
    animation holds nothing in the part's place, so that builds as it is."""
    from palladion import Circle, FadeOut, Group, ReplacementTransform

    u = Circle(0.3).shift([0.0, -1.5, 0.0])
    with pytest.raises(NotImplementedError, match=r"put <Circle> in the place of its part"):
        _part_then(lambda g, p, t: ReplacementTransform(t, u), lambda g, p, t: FadeOut(Group(g, t)))[0].to_wire()
    _built(_part_then(lambda g, p, t: ReplacementTransform(t, u), lambda g, p, t: FadeOut(Group(g, u)))[0], pld_ir,
           tmp_path, "chain")
    _built(_part_then(lambda g, p, t: FadeOut(t), lambda g, p, t: FadeOut(g))[0], pld_ir, tmp_path, "gone")
    _built(_part_then(lambda g, p, t: FadeOut(g.submobjects[0]))[0], pld_ir, tmp_path, "member")  # not the owner


def _translucent(cls_name: str, opacity: float, *, into_part: bool = False, detached: bool = False,
                 form=Sequential, fade_in: bool = False):
    """A circle `p` in an owner whose own node's opacity is `opacity` (a VGroup has no node
    of its own), morphed by `cls_name` into a square above; `into_part`, a square morphed
    into `p` instead (TransformFromCopy into a part), `detached` into a square of the
    scene's own; `fade_in`, the owner faded in by `FadeIn` in `form` with the morph."""
    import palladion
    from palladion import Circle, FadeIn, Square
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner

    p = Circle(0.5, fill_opacity=1.0)
    owner = Owner(CoreGroup(key="owner"), Square(0.8).shift([-2.0, 0.0, 0.0]), p)
    owner.node.opacity = opacity
    other = Square(0.7, fill_opacity=1.0).shift([0, 1.5, 0])
    scene = Scene(fps=30)
    if not fade_in:
        scene.add(owner)
    cls = getattr(palladion, cls_name)
    if into_part:
        scene.add(other)
        morph = cls(other, Square(0.5, fill_opacity=1.0).shift([2.0, -1.5, 0.0]) if detached else p)
    else:
        morph = cls(p, other)
    scene.timeline = form(FadeIn(owner), morph) if fade_in else Sequential(morph)
    return scene


_BRING = (r"whose opacity when it starts is {}: .* Bring Group 'owner' to opacity 1 before {} starts \(author it at 1, "
          r"or start {} after a fade-in of Group 'owner' ends, in a Sequential\)")


def test_a_part_of_a_translucent_owner_is_refused_and_each_remedy_named_builds(pld_ir, tmp_path) -> None:
    """The morph's target would arrive among the scene's own objects without the owner's
    opacity, where Manim leaves it inside the owner: refused, naming the rewrites, each of
    which builds: the owner at opacity 1 (authored, or the morph after its fade-in), and a
    copy of the part morphed instead (`TransformFromCopy`, whose target Manim adds on top as
    here). A grouping owner's node has no points, so morphing it is not offered."""
    from palladion.timeline.composition import AnimationGroup

    rt = "ReplacementTransform"
    message = (r"ReplacementTransform at .* replaces <Circle>, drawn inside Group 'owner', "
               + _BRING.format("0.5", rt, rt) + r", or keep the part and morph a copy of it: "
               r"TransformFromCopy\(part, target\)$")
    with pytest.raises(NotImplementedError, match=message):
        _translucent(rt, 0.5).to_wire()
    with pytest.raises(NotImplementedError, match=_BRING.format("not a number known at compile", rt, rt)):
        _translucent(rt, 1.0, fade_in=True, form=AnimationGroup).to_wire()
    _built(_translucent(rt, 1.0), pld_ir, tmp_path, "opaque")
    _built(_translucent(rt, 1.0, fade_in=True), pld_ir, tmp_path, "after its fade-in")
    _built(_translucent("TransformFromCopy", 0.5), pld_ir, tmp_path, "a copy")


def test_transform_from_copy_into_a_part_of_a_translucent_owner_names_the_target_and_its_remedies_build(
        pld_ir, tmp_path) -> None:
    """`TransformFromCopy(x, part)` animates the part, its target, in its place inside the
    owner, and the morph is drawn without the owner's opacity: refused as the target's,
    naming an opaque owner or a target drawn on its own, each of which builds."""
    tfc = "TransformFromCopy"
    with pytest.raises(NotImplementedError, match=r"TransformFromCopy at .* morphs into <Circle>, drawn inside Group "
                                                  r"'owner', " + _BRING.format("0.5", tfc, tfc) +
                                                  r", or morph into a target not drawn inside an owner$"):
        _translucent(tfc, 0.5, into_part=True).to_wire()
    _built(_translucent(tfc, 1.0, into_part=True), pld_ir, tmp_path, "opaque")
    _built(_translucent(tfc, 0.5, into_part=True, detached=True), pld_ir, tmp_path, "detached")


def test_matching_parts_of_a_translucent_owner_is_refused_and_its_remedies_build(pld_ir, tmp_path) -> None:
    """`TransformMatchingShapes` of the parts of an owner at opacity 0.5: its morph is drawn
    without the owner's opacity. Refused, naming an owner at opacity 1, authored or after
    its fade-in, each of which builds."""
    from palladion import Circle, FadeIn, Square, TransformMatchingShapes, VGroup
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner

    def scene_of(opacity: float, fade_in: bool = False):
        c, sq = Circle(0.5), Square(0.8).shift([2.0, 0.0, 0.0])
        owner = Owner(CoreGroup(key="owner"), c, sq)
        owner.node.opacity = opacity
        scene = Scene(fps=30)
        if not fade_in:
            scene.add(owner)
        play = TransformMatchingShapes(VGroup(c, sq), VGroup(Circle(0.5).shift([0.0, 1.5, 0.0])))
        scene.timeline = Sequential(FadeIn(owner), play) if fade_in else Sequential(play)
        return scene

    tms = "TransformMatchingShapes"
    with pytest.raises(NotImplementedError, match=r"TransformMatchingShapes at .* morphs VGroup\(<Circle>\), drawn "
                                                  r"inside Group 'owner', " + _BRING.format("0.5", tms, tms) + "$"):
        scene_of(0.5).to_wire()
    _built(scene_of(1.0), pld_ir, tmp_path, "opaque")
    _built(scene_of(1.0, fade_in=True), pld_ir, tmp_path, "after its fade-in")


def _on_card(cls_name: str, *, screen: bool = False, role: str = "source", remedy: bool = False):
    """A square `p` on an in-world card (with a circle) morphed by `cls_name` into a square
    on the screen (`role` "target": a screen square into `p`); `screen`, `p` setting its
    own screen embedding; `remedy`, the message's rewrite: FadeOut of the source and FadeIn
    of the target, in a Sequential."""
    import palladion
    from palladion import Circle, FadeIn, FadeOut, Square
    from palladion.core import Camera, Node
    from palladion.mobject import InWorld, Mobject

    p, q = Square(0.8), Circle(0.4).shift([2.0, 0.0, 0.0])
    if screen:
        p.node.embedding = Node.EMBEDDINGS["screen"]
    card = InWorld(p, q, key="card")
    other = Square(0.6).shift([0.0, 1.5, 0.0])
    scene = Scene(fps=30)
    scene.add(Mobject(Camera(key="camera")), card if role == "source" else other)
    a, b = (p, other) if role == "source" else (other, p)
    if remedy:
        scene.timeline = Sequential(FadeOut(a), FadeIn(b))
    else:
        scene.timeline = Sequential(getattr(palladion, cls_name)(a, b))
    return scene


_CLASSES = ["ReplacementTransform", "TransformFromCopy", "FadeTransform", "FadeTransformPieces"]


@pytest.mark.parametrize("role", ["source", "target"])
@pytest.mark.parametrize("cls_name", _CLASSES)
def test_a_part_on_an_in_world_card_is_refused_and_its_remedies_build(cls_name, role, pld_ir, tmp_path) -> None:
    """What a morph draws is drawn on the screen, and a camera places the card (a fade
    moves each end onto the other's place and draws a copy of its target on the screen):
    refused, naming the rewrites, which build: the same part setting its own screen
    embedding (the nearest embedding set decides where a node is drawn), and FadeOut of the
    source and FadeIn of the target, in a Sequential."""
    with pytest.raises(NotImplementedError, match=rf"its {role} <Square> is drawn on the in-world card InWorld "
                                                  r"'card', .*Morph shapes drawn on the screen, or fade instead: "
                                                  r"FadeOut of the source and FadeIn of the target, in a Sequential, "
                                                  r"each drawn where it is$"):
        _on_card(cls_name, role=role).to_wire()
    _built(_on_card(cls_name, role=role, screen=True), pld_ir, tmp_path, "screen")
    _built(_on_card(cls_name, role=role, remedy=True), pld_ir, tmp_path, "faded")


def _grouped_3d(cls_name: str):
    """A grouping owner `q` (a square and a circle that sets 3D content itself), a member of
    `g` on screen, morphed by `cls_name` into a square."""
    import palladion
    from palladion import Circle, Square
    from palladion.core import Group as CoreGroup
    from palladion.core import Node
    from palladion.mobject import Owner

    a, b = Square(0.5), Circle(0.3).shift([1.0, 0.0, 0.0])
    b.node.embedding = Node.EMBEDDINGS["curve_3d"]
    q = Owner(CoreGroup(key="q"), a, b)
    g = Owner(CoreGroup(key="g"), Square(0.8).shift([-2.0, 0.0, 0.0]), q)
    scene = Scene(fps=30)
    scene.add(g)
    scene.timeline = Sequential(getattr(palladion, cls_name)(q, Square(0.6).shift([0.0, 1.5, 0.0])))
    return scene


@pytest.mark.parametrize("cls_name", ["ReplacementTransform", "TransformFromCopy"])
def test_a_morph_of_a_grouping_owner_reads_the_embedding_of_each_leaf_it_draws(cls_name) -> None:
    """A grouping owner's members come with its node, so its leaves are read through it: a
    circle it draws as 3D content is refused, though the owner's node sets nothing."""
    with pytest.raises(NotImplementedError, match=r"its source <Owner key='q'> draws Circle as 3D content, "):
        _grouped_3d(cls_name).to_wire()


def _planar_pair(cls_name: str):
    """Two paths of the scene's own, each setting its own in-world embedding (one plane),
    `cls_name` from one to the other."""
    import palladion
    from palladion import Circle, Square
    from palladion.core import Camera, Node
    from palladion.mobject import Mobject

    a, b = Square(1.0), Circle(0.5).shift([2.0, 0.0, 0.0])
    for h in (a, b):
        h.node.embedding = Node.EMBEDDINGS["planar_in_world"]
    scene = Scene(fps=30)
    scene.add(Mobject(Camera(key="camera")), a)
    scene.timeline = Sequential(getattr(palladion, cls_name)(a, b))
    return scene


@pytest.mark.parametrize("cls_name", ["FadeTransform", "FadeTransformPieces"])
def test_a_fade_of_objects_that_set_their_own_embedding_builds(cls_name, pld_ir, tmp_path) -> None:
    """A fade draws its source's own nodes and a copy of its target, which keep the
    embedding they set themselves: only a part placed by an owner's card is refused (the
    card test above)."""
    _built(_planar_pair(cls_name), pld_ir, tmp_path)


def test_transform_matching_shapes_reads_the_embedding_of_what_it_morphs_only(pld_ir, tmp_path) -> None:
    """A screen circle and an unmatched square on an in-world plane, matched to a screen
    circle: the circles morph, the square fades out where it is drawn, and the scene builds;
    matching circles drawn on the plane is refused."""
    from palladion import Circle, Square, TransformMatchingShapes, VGroup
    from palladion.core import Camera, Node
    from palladion.mobject import Mobject

    def scene_of(planar_circle: bool):
        c, sq = Circle(0.5), Square(0.8).shift([2.0, 0.0, 0.0])
        for h in (sq, c) if planar_circle else (sq,):
            h.node.embedding = Node.EMBEDDINGS["planar_in_world"]
        scene = Scene(fps=30)
        scene.add(Mobject(Camera(key="camera")), c, sq)
        scene.timeline = Sequential(TransformMatchingShapes(VGroup(c, sq), VGroup(Circle(0.5).shift([0, 1.5, 0]))))
        return scene

    _built(scene_of(False), pld_ir, tmp_path)
    with pytest.raises(NotImplementedError, match=r"its source <Circle> is drawn on an in-world card of its own"):
        scene_of(True).to_wire()


def test_a_part_whose_owner_a_succession_brings_on_at_its_end_is_refused_and_a_sequential_builds(
        pld_ir, tmp_path) -> None:
    """The kernel's refusal, reached through a morph: the owner comes on with the part only
    at the Succession's cleanup, after the morph took the part off; it names the
    Sequential that plays the two as two plays do, which builds."""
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
            _built(scene, pld_ir, tmp_path)
