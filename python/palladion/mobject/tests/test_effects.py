"""Shadows, glows and blurs of an object."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core import nodes as N
from palladion.ir import schema_fb as fb
from palladion.mobject import effects
from palladion.three_d.tests.gltf_maker import png


def card(**kw):
    return P.RoundedRectangle(corner_radius=.2, width=4, height=2, fill_color="#1c2740", fill_opacity=1, stroke_width=0, **kw)


def casts(m, kind):
    return m._casts[kind]


def test_one_word_gives_a_shadow_and_a_glow() -> None:
    scene = P.Scene()
    a = card(shadow=True, glow=True)
    scene.add(a)
    under = a._laid_under
    assert all(isinstance(n, N.WholePicture) for n in under) and scene.core.root.children[-len(under) - 1:] == [*under, a.node]
    assert [n.blend for n in under] == [fb.BlendMode.Normal] * 2 + [fb.BlendMode.Plus] * 5
    assert a.width == 4 and a.get_family() == [a]
    assert scene.to_wire() and scene.to_wire(at=0)
    wide, near = casts(a, "shadow")
    assert wide.draws[0].base("fill_opacity") == .34 and near.offset.base("value") == (0.0, -.037)


def test_what_is_said_changes_and_the_rest_stays() -> None:
    a = card(shadow=[P.Shadow(blur=.3, color=P.RED)])
    a.set_shadow(opacity=.5)
    (one,), (cast,) = a._said_casts["shadow"][0], casts(a, "shadow")
    assert (one.blur, one.opacity, one.color) == (.3, .5, P.RED) and cast.lengths.base("value") == (.3, 0.0)
    a.set_shadow(True).set_shadow(blur=.44)
    assert [round(s.blur, 3) for s in a._said_casts["shadow"][0]] == [.44, .088]
    a.set_shadow(False)
    assert not a._laid_under
    a.set_glow(P.GREEN).set_glow(strength=.5)
    assert [len(c.draws) for c in casts(a, "glow")] == [2, 1] and all(c.fixed == (True, "srgb") for c in casts(a, "glow"))


@pytest.mark.parametrize("kind", ["shadow", "glow", "blur", "a shadow on a wall"])
@pytest.mark.parametrize("how", ["at a line", "by plays", "in a layout"])
def test_what_leans_is_blurred_as_wide_every_way(kind, how, pld_ir) -> None:
    from palladion.mobject.tests.test_figures_as_classes import evaluated

    a, scene, width = P.Layer(P.Square(fill_opacity=1)), P.Scene(fps=10), .1
    if kind == "a shadow on a wall":
        scene.add(wall := P.CastShadow(a, P.ORIGIN, size=1, blur=width / .4))  # which says within how much its edge goes from light to dark
        paint = wall[0].node.fill_paint.node
    else:
        said = {"shadow": [P.Shadow(blur=width)], "glow": P.Glow(size=width), "blur": width}
        getattr(a, "set_" + kind)(said[kind])
        paint = effects._all(a._casts)[0].draws[0].fill_paint.node
    paint.key = "paint"
    if how == "at a line":
        a.rotate(.7).stretch(3, 0)
    scene.add(P.Flex(a, P.Dot()) if how == "in a layout" else a)
    if how != "at a line":
        scene.play(a.animate.rotate(.7), run_time=.2)
        scene.play(a.animate.stretch(3, 0), run_time=.2)
    scene.wait(.1)
    ev = evaluated(pld_ir, scene)
    of = [n for n in ev.nodes if n.get("type_name") == "Upright"]
    assert len(of) == 1 and scene.to_wire() == scene.to_wire()
    for f in range(len(ev.frames)):
        assert ev.prop("paint", "blur_sigma", f) == pytest.approx([width] * 2)
        world = [float.fromhex(v) for v in ev.frames[f][str(of[0]["id"])]["world"]]
        assert world[:12] == [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0]


STANDS = [
    lambda box: box.rotate(.4).stretch(2, 0), lambda box: box.flip(), lambda box: box.apply_matrix([[1, .8], [0, 1]]),
    lambda box: P.Layer(box.rotate(1).stretch(.4, 0)).flip(P.RIGHT)]


@pytest.mark.parametrize("stands", [*STANDS, None], ids=["leaned", "flipped", "a matrix", "two of them", "by plays"])
def test_a_shadow_falls_to_its_side_of_the_scene_whatever_its_layer_does(stands, pld_ir) -> None:
    from palladion.mobject.tests.test_figures_as_classes import evaluated

    a = P.Square(fill_opacity=1, shadow=[P.Shadow(offset=(.5, -.5))]).rotate(.3)
    (cast,), scene = casts(a, "shadow"), P.Scene(fps=10)
    cast.draws[0].key = "cast"
    if stands is None:
        scene.add(box := P.Layer(a))
        for play in box.animate.rotate(.4), box.animate.stretch(2, 0), P.AnimationGroup(box.animate.flip(), a.animate.rotate(1)):
            scene.play(play, run_time=.2)
    else:
        scene.add(stands(P.Layer(a)))
    scene.wait(.1)
    ev = evaluated(pld_ir, scene)
    for f in range(len(ev.frames)):  # its picture moves one to the right in the coordinates of its path
        x, y = (float.fromhex(v) for v in ev.node("cast", f)["world"][:2])
        assert x > 0 and y == pytest.approx(-x)  # as long as its layer is large: next to nothing as that is seen from its edge


def test_one_number_makes_a_shadow_darker_or_lighter() -> None:
    shown = lambda m: [round(c.draws[0].base("fill_opacity"), 4) for c in casts(m, "shadow")]  # noqa: E731
    assert shown(card(shadow=P.Shadow(strength=2))) == shown(card(shadow=True).set_shadow(strength=2)) == [.68, .5]
    assert shown(card(shadow=P.Shadow(strength=9))) == [1, 1] and shown(card(shadow=P.Shadow(opacity=.68))) == [.68, .5]
    a = card(shadow=P.Shadow(blur=.44, offset=(.19, 0), color=P.RED))
    wide, near = a._said_casts["shadow"][0]
    assert near.blur == pytest.approx(.088) and near.offset == pytest.approx((.037, 0)) and near.color == P.RED
    assert len(casts(card(shadow=[P.Shadow()]), "shadow")) == len(casts(card(shadow=P.Shadow(inner=True)), "shadow")) == 1
    scene, t = P.Scene(), P.ValueTracker(1)
    scene.add(a, t, card(shadow=P.Shadow(strength=t.value)))
    scene.play(a.animate.set_shadow(strength=.5), t.animate.set_value(3))
    assert [x.strength for x in a._said_casts["shadow"][0]] == [.5, .5] and scene.to_wire() and scene.to_wire(at=1)


def test_a_neon_tubes_middle_is_nearly_white() -> None:
    scene = P.Scene()
    a, b = P.Circle(1, color=P.BLUE, glow=P.Glow(white=.65)), P.Square(glow=True)
    scene.add(a, b)
    *_, core = casts(a, "glow")
    assert a._laid_over == [core.draws[0]] and core.draws[0].blend == fb.BlendMode.Atop and len(casts(b, "glow")) == 2
    assert scene.core.root.children.index(core.draws[0]) == scene.core.root.children.index(a.node) + 1
    scene.play(a.animate.set_glow(white=0), b.animate.set_glow(white=.5, strength=2))
    scene.play(P.Transform(a, b.copy().shift(P.UP)), b.animate.set_glow(False))
    assert scene.to_wire() and all(scene.to_wire(at=t) for t in (.5, 1.5, 2))
    with pytest.raises(ValueError, match="from 0 to 1"):
        P.Glow(white=2)


def test_a_shadow_that_comes_with_a_strength_that_follows_stays() -> None:
    scene, a, t = P.Scene(), card(), P.ValueTracker(1)
    scene.add(a, t)
    scene.play(a.animate.set_shadow(P.Shadow(strength=t.value)))
    assert [c.draws[0].base("fill_opacity") for c in casts(a, "shadow")] == [0, 0]
    scene.play(t.animate.set_value(2))
    assert scene.to_wire()


def test_glows_of_a_list_keep_their_proportions_and_whiten_once() -> None:
    a = P.Circle(1, glow=[P.Glow(strength=2), P.Glow(color=P.RED, strength=.5, white=.5)]).set_glow(strength=1)
    whites = lambda: [c.lengths.base("value")[1] for c in casts(a, "glow") if c.share == 2]  # noqa: E731
    assert [s.strength for s in a._said_casts["glow"][0]] == [1, .25] and whites() == [.5]
    a.set_glow(white=.8)
    assert whites() == [.8]


def test_a_glow_changes_its_kind_again_and_again() -> None:
    scene, a = P.Scene(), P.Circle(1, glow=True)
    scene.add(a)
    for given in (P.RED, False, P.Glow(mix="linear"), P.BLUE):
        scene.play(a.animate.set_glow(given))
    assert scene.to_wire()


def test_an_animation_brings_one_and_takes_it_away() -> None:
    scene = P.Scene()
    a, b = card(), card(glow=True)
    scene.add(a, b)
    scene.play(a.animate.set_shadow(blur=.5), b.animate.set_glow(strength=2, size=.4))
    scene.play(a.animate.set_shadow(False), b.animate.set_glow(P.RED))
    scene.play(a.animate.set_blur(.2))
    assert casts(a, "shadow")[0].draws[0].base("fill_opacity") == 0.0 and a.node.base("opacity") == 1.0
    assert scene.to_wire() and scene.to_wire(at=1.5) and scene.to_wire(at=2.5)


def test_a_layer_has_them_and_a_group_says_so(tmp_path) -> None:
    scene = P.Scene()
    a, b = card(shadow=True), P.Circle(1, glow=True)
    layer = P.Layer(a, b, shadow=True, glow=P.BLUE, blur=.1)
    assert [n for n in layer.node.children if isinstance(n, N.WholePicture)] == [*a._laid_under, *b._laid_under]
    scene.play(P.FadeIn(layer))
    scene.play(P.Rotate(layer, 1), layer.animate.set_blur(0))
    assert scene.to_wire()
    with pytest.raises(ValueError, match="P.Layer"):
        P.VGroup(card(), card()).set_shadow()


def test_copies_have_their_own() -> None:
    scene = P.Scene()
    a = card(shadow=True, glow=True)
    b = a.copy().shift(P.RIGHT)
    b.set_shadow(opacity=.2)
    assert casts(b, "shadow")[0].draws[0].fill_paint.node.source is b.node and casts(a, "shadow")[0].draws[0].base("fill_opacity") == .34
    scene.add(a, b)
    assert scene.to_wire()
    assert casts(b, "glow")[0].draws[0].base("fill_opacity") is not casts(a, "glow")[0].draws[0].base("fill_opacity")


def test_numbers_may_follow_a_value() -> None:
    scene, t = P.Scene(), P.ValueTracker(1)
    lamp = P.Circle(.3, glow=P.Glow(strength=1 + .1 * t.get_value()), shadow=P.Shadow(blur=t.get_value()))
    assert [len(c.draws) for c in casts(lamp, "glow")] == [8, 8]
    scene.add(lamp)
    scene.play(t.animate.set_value(2))
    assert scene.to_wire()


def test_what_cannot_be_is_named() -> None:
    with pytest.raises(ValueError, match="up to 3.3"):
        P.Glow(strength=9)
    with pytest.raises(ValueError, match="offset is"):
        P.Shadow(offset=(1,))
    with pytest.raises(TypeError, match="Shadow"):
        card().set_shadow(3)
    clip = card()
    P.Layer(card(), clip=clip)
    with pytest.raises(ValueError, match="mask="):
        clip.set_blur(.2)


def compiled(scene, seen) -> None:
    """Calls `seen` with the core scene as its package is written."""
    from palladion.core import Scene

    write = Scene.to_wire

    def to_wire(core, *a, **kw):
        seen(core)
        return write(core, *a, **kw)

    Scene.to_wire = to_wire
    try:
        scene.to_wire()
    finally:
        Scene.to_wire = write


def test_it_fades_with_what_it_casts() -> None:
    scene = P.Scene()
    a, b = card(shadow=True), card()
    b.set_blur(.1)
    layer = P.Layer(b, mask=P.Circle(1, fill_opacity=1).set_blur(.2))
    scene.play(P.FadeIn(a, shift=P.UP, scale=.5), P.FadeIn(layer))
    scene.play(P.FadeOut(a), layer.mask.animate.shift(P.UP))

    def seen(core):
        whole = a.node.parent
        assert whole.type_name == "Whole" and whole.isolate and whole.children == [*a._laid_under, a.node]
        assert len(whole.clips("opacity")) == 2 and not a.node.clips("opacity") and a.node.clips("scale")
        assert {c.prop.name for n in a._laid_under for c in n.clips()} == {"visible"}
        assert b.node.group_part == fb.Part.Source and b.node.parent.group_part == fb.Part.Content
        assert layer.mask.node.parent.group_part == fb.Part.Mask and layer.mask.node.parent.parent is layer.node

    compiled(scene, seen)
    assert a.node.parent is not None and a.node.parent.type_name == "Scene" or a.node.parent is None
    assert b.node.group_part == fb.Part.Content


def test_what_turns_into_another_casts_what_both_do() -> None:
    scene = P.Scene()
    a, b, c = card(shadow=True), P.Circle(1, fill_opacity=1, glow=P.RED).shift(P.UP), P.Star(5, fill_opacity=1, glow=True)
    scene.add(a)
    scene.play(P.ReplacementTransform(a, b))
    scene.play(P.ReplacementTransform(b, c))
    scene.play(P.FadeOut(c))

    def seen(core):
        kinds = [k.kind for k in effects.cast_by(b)]
        assert sorted(kinds) == ["glow", "glow", "shadow", "shadow"] and b.node.parent.type_name == "Whole"
        assert all(k.lengths.clips("value") for k in b._casts["glow"])
        assert all(n.base("fill_opacity") == 0 and n.clips("fill_opacity") for k in b._casts["shadow"] for n in k.draws)
        assert "shadow" not in c._casts  # which `b` had only on its way

    compiled(scene, seen)
    assert [k.kind for k in effects.cast_by(b)] == ["glow", "glow"]  # what the change gave it goes with the compile
    assert scene.to_wire(at=.5) and scene.to_wire(at=1.5) and scene.to_wire() == scene.to_wire()


def test_what_a_transform_left_casts_what_the_other_did() -> None:
    scene = P.Scene()
    a, b = card(), P.Circle(1, fill_opacity=1, shadow=P.Shadow(blur=.4), glow=P.RED)
    scene.add(a)
    scene.play(P.Transform(a, b))
    copy = a.copy()
    assert [c.lengths.base("value")[0] for c in copy._casts["shadow"]] == pytest.approx([.4, .08])
    scene.play(a.animate.set_shadow(strength=2))
    assert [c.draws[0].base("fill_opacity") for c in a.copy()._casts["shadow"]] == pytest.approx([.68, .5])
    a.set_shadow(False)
    a.set_glow(P.BLUE)
    assert not a.copy()._casts["shadow"] and scene.to_wire()


def test_an_inner_shadow_lies_on_the_object_alone(monkeypatch) -> None:
    scene = P.Scene()
    a = P.Square(fill_opacity=1, shadow=[P.Shadow(), P.Shadow(inner=True)])
    scene.add(a)
    (under,), (over,) = a._laid_under, a._laid_over
    assert scene.core.root.children[-3:] == [under, a.node, over]
    assert over.fill_paint.node.inverse and over.blend == fb.BlendMode.Atop and over.fill_paint.node.source is a.node
    seen, was = [], effects._together

    def together(*args):
        whole = was(*args)
        seen.append([whole.isolate, *([c.isolate, *c.children] if type(c) is N.Group else c for c in whole.children)])
        return whole

    monkeypatch.setattr(effects, "_together", together)
    assert scene.to_wire() and seen == [[True, under, [True, a.node, over]]]  # not on what the object throws beneath itself
    a.set_shadow(False)
    assert not a._laid_over and scene.core.root.children[-1] is a.node


def test_a_shadow_atop_falls_on_what_the_layer_has_drawn_below() -> None:
    """It stands right under its object, whether or not that has a group for what else it casts, and fades with it."""
    seen_order = []
    scene = P.Scene()
    coat, plain, both = (card(z_index=k) for k in (1, 2, 3))
    plain.set_shadow([P.Shadow(atop=True)])
    both.set_shadow([P.Shadow(atop=True), P.Shadow()])
    scene.add(man := P.Layer(both, plain, coat))
    scene.play(P.FadeOut(both), P.FadeOut(plain))

    def seen(core):
        up = next(n for n in core.root.children if n.key == man.node.key)
        z = lambda n: n.base("z_index")  # noqa: E731
        shadows = [n for n in up.children if n.casts == "shadow"]
        assert [(n.blend, z(n)) for n in shadows] == [(fb.BlendMode.Atop, 3.0), (fb.BlendMode.Atop, 2.0)]
        after = [up.children[up.children.index(n) + 1] for n in shadows]
        assert [n.type_name for n in after] == ["Whole", plain.node.type_name] and [n.casts for n in after[0].children] == ["shadow", None]
        assert not isinstance(shadows[0].base("opacity"), float) and shadows[1].base("opacity") == 1 and not shadows[1].clips("opacity")  # the engine brings a plain object's own

    compiled(scene, seen)
    assert scene.to_wire(at=.5)
    wide, near = card(shadow=P.Shadow(atop=True, blur=.3))._said_casts["shadow"][0]
    assert wide.atop and near.atop and not wide.inner
    a, b, scene = card(), card(shadow=[P.Shadow(atop=True)]), P.Scene()
    scene.add(b, a)
    b.node.paint_order = b.node.beside(a.node)  # and it goes where its object is drawn
    compiled(scene, lambda core: seen_order.append([(n.order_by[0][0] is a.node, n.base("paint_order")) for n in core.root.children if n.order_by]))
    assert seen_order == [[(True, 1.0)] * 2]


def test_what_an_animation_left_is_read_and_copied_after_it() -> None:
    scene = P.Scene()
    a = P.Square(fill_opacity=1, shadow=True)
    scene.add(a)
    scene.play(a.animate.shift(P.UP).set_shadow(blur=.9))
    assert tuple(a.get_center()) == (0, 1, 0)
    b = a.copy()
    assert [c.lengths.base("value")[0] for c in b._casts["shadow"]] == pytest.approx([.9, .18])
    scene.play(a.animate.set_glow(P.RED))
    assert a.copy()._casts["glow"][0].lengths.base("value")[1] == 1


def test_a_shadow_of_several_keeps_its_proportions() -> None:
    a = P.Square(shadow=True).set_shadow(offset=(.3, -.3)).set_shadow(opacity=0).set_shadow(opacity=.34)
    wide, narrow = a._said_casts["shadow"][0]
    assert narrow.offset == pytest.approx((.3*.037/.19, -.3*.037/.19)) and (wide.opacity, narrow.opacity) == pytest.approx((.34, .25))


def test_members_that_turn_into_one_shape_keep_their_shadows() -> None:
    scene, k = P.Scene(), dict(fill_opacity=1, shadow=P.Shadow())
    two, one = P.VGroup(P.Square(**k), P.Square(**k).shift(P.RIGHT)), P.Circle(**k)
    scene.add(two)
    scene.play(P.ReplacementTransform(two, one))

    def seen(core):  # the second one is drawn inside the shape, whose shadows are of all it draws
        assert len(one.node.drawings) == 1 and [type(n) for n in one.node.children] == [N.PathSwitch]
        assert all(d.fill_paint.node.source is one.node for c in one._casts["shadow"] for d in c.draws)
        assert not any(d.clips(p) for c in one._casts["shadow"] for d in c.draws for p in ("fill_opacity", "fill_color"))

    compiled(scene, seen)


def test_what_has_no_picture_of_its_own_is_refused() -> None:
    for make in (lambda: P.Arrow(P.LEFT, P.RIGHT).set_glow(), lambda: P.VGroup(P.Square()).set_shadow(),
                 lambda: P.Square().add(P.Circle()).set_blur(.1), lambda: P.Layer(P.Square(), clip=P.Circle().set_blur(.1)),
                 lambda: P.Layer(P.Square(), clip=P.Circle()).clip.set_shadow()):
        with pytest.raises((NotImplementedError, ValueError), match="ayer"):
            make()
    assert not P.Layer(P.Square(), clip=P.Circle(shadow=True)).clip._laid_under  # a clip is not drawn, nor what it casts


def as_advised(told, tmp_path):
    """What the code in a message makes, in a script beside a picture of the name it has there."""
    (tmp_path / "soft.png").write_bytes(png(np.full((9, 16, 4), 128, np.uint8)))
    return eval(compile(str(told.value).split("`")[1], str(tmp_path / "scene.py"), "eval"), {"P": P})


def test_on_a_card_in_the_world_a_shadow_falls_as_on_the_flat_drawing() -> None:
    a, flat = (card(shadow=True, glow=True).set_blur(.1) for _ in range(2))
    scene = P.Scene(camera=P.Camera(look_at=(0, 0, 0), distance=9))
    sheet = P.InWorld(P.VGroup(a, P.Square(1)))
    sheet.rotate(1.2, axis=P.RIGHT).rotate(.7, axis=P.OUT).shift((3, 1, 2))
    scene.add(sheet)
    scene.play(sheet.animate.rotate(1, axis=P.OUT))
    assert len(a._laid_under) == len(flat._laid_under) and scene.to_wire() and scene.to_wire(at=.5)
    assert effects._above(a.node) is None  # how the sheet stands does not count


def test_a_card_says_that_it_takes_no_blur_at_the_line_that_asks() -> None:
    """Of the card itself it was refused only as the run began, for a group nobody had made; what lies on it takes one."""
    def shape():
        return P.Rectangle(fill_opacity=1)

    for ask in (lambda: P.InWorld(shape()).set_blur(.3), lambda: P.InWorld(P.Layer(shape())).set_blur(.3),
                lambda: P.InWorld(shape()).animate.set_blur(.3), lambda: P.InWorld(shape()).set_shadow()):
        with pytest.raises(NotImplementedError, match=r"a card in the 3D world.*`P.InWorld\(P.Layer\(shape, (blur|shadow)="):
            ask()
    P.InWorld(P.VGroup(shape(), shape()))[0][1].set_blur(.3)
    scene = P.Scene(camera=P.Camera(look_at=(0, 0, 0), distance=9))
    scene.add(P.InWorld(shape().set_blur(.3)), P.InWorld(P.Layer(shape(), blur=.3)))
    assert scene.to_wire()


def test_solids_say_what_to_write_in_place_of_a_blur_and_it_works(pld_ir, tmp_path) -> None:
    """A group of them named a layer, which refuses solids too. What is advised is built by the engine, which refuses more than
    the SDK does: a gradient on a card in the world was advised once."""
    ball, box = P.Sphere(), P.Cube()
    group = P.Group(ball, P.Group(box))
    for solid in (ball, group):
        with pytest.raises(NotImplementedError, match=r"solids have no lens yet.*Paint what lies behind the others soft") as told:
            solid.set_blur(.2)
        with pytest.raises(NotImplementedError, match="thrown by the scene's lamps"):
            solid.set_shadow()
    with pytest.raises(ValueError, match="for solid in group: solid.set_glow()"):
        P.Group(ball, box).set_glow()
    for solid in P.Group(ball, box):
        solid.set_glow()
    with pytest.raises(NotImplementedError, match="solids have no lens yet") as told:
        group.set_blur(.2)
    scene = P.Scene()
    scene.add(group, as_advised(told, tmp_path).shift(6 * P.UP), P.Cube(casts_shadows=False).shift(3 * P.RIGHT))
    scene.wait(1)
    built = pld_ir.build(scene)
    assert built.returncode == 0, built.stderr
