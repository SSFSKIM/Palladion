"""What gives a lamp's light a shape: a window, leaves, the rim of a hollow; and a thing that throws its own outline."""

import warnings

import numpy as np
import pytest

import palladion as P
from palladion import light as module
from palladion.core import FormCaster
from palladion.core.scene import SceneInvalid
from palladion.rig.reads import as_it_begins
from palladion.rig.tests.test_head import PLACES


WAS: dict = {}  # what a picture's place, size and blur were
TAKES: dict = {}  # and how much of a light it took


@pytest.fixture
def shaded(monkeypatch):
    """What stands between the lamps and each of some shapes, as the package is written."""
    def of(scene, *shapes) -> list[tuple[FormCaster, ...]]:
        seen, settle = [], module.settle
        def also(*a) -> None:
            settle(*a)
            for h in shapes:
                seen.append(h.node.fill_paint.node.casters)
                for by in seen[-1]:
                    if by.picture is not None:  # before the scene is put back as the script left it
                        WAS[id(by.picture)] = tuple(by.picture.base(name) for name in ("translation", "scale", "blur_sigma"))
                        TAKES[id(by.picture)] = by.node.base("opacity")

        monkeypatch.setattr(module, "settle", also)
        scene.to_wire()
        return seen
    return of


def pane(w: float = 2, h: float = 1) -> P.Rectangle:
    return P.Rectangle(width=w, height=h, fill_opacity=1, stroke_width=0)


def throws(by: FormCaster, lamp: tuple, far: bool, at: tuple) -> np.ndarray:
    """Which place of the drawing a caster's picture has between a place of the page and the lamp."""
    toward = np.array(lamp[:2]) - (0 if far else np.array(at))
    way = np.array(at) + toward * by.height / lamp[2]
    (x, y, _), (w, h, *_), _ = WAS[id(by.picture)]
    return (way - (x, y)) / (w, h)


def test_a_window_is_drawn_where_its_light_falls(shaded) -> None:
    man, wall = pane(), pane(9, 9)
    far = P.Lamp(direction=(-3, 0, 4), through=pane().shift(P.RIGHT))
    near = P.Lamp((2, 1), front=2, behind=P.VGroup(pane(.5, 3), pane(.5, 3).shift(P.RIGHT)), away=.5, soft=.4)
    man.set_light(far, near)
    wall.set_light(far, form=P.Flat(-1.5))
    scene = P.Scene()
    scene.add(wall, man)
    (window, bars), (again,) = shaded(scene, man, wall)
    assert window.inverse and not bars.inverse and window.lamp is far._lamp and bars.lamp is near._lamp and again.node is window.node
    assert window.height == 2 and bars.height == .5  # as far as it is wide; as it was said
    for at in ((0, 0), (1.3, -.4), (-5, 2)):
        assert np.allclose(throws(window, (-.6, 0, .8), True, at), at) and np.allclose(throws(bars, (2, 1, 2), False, at), at)
    on_man, on_wall = (as_it_begins(WAS[id(by.picture)][2][0]) for by in (window, again))
    assert on_man < module.through.SOFT * module.through._thick(np.zeros((0, 2)), far._screens[0]) / 2 < on_wall and .8 < on_wall / on_man * 2 / 3.5 < 1.2
    assert far.through.get_center()[0] == 1 and far.behind is None and len(near.behind) == 2


def test_what_a_lamp_shines_through_moves_and_is_not_seen(shaded) -> None:
    leaf, man = pane(), pane()
    sun = P.Lamp(direction=(0, 1, 1), behind=leaf)
    man.set_light(sun)
    scene = P.Scene()
    scene.add(man)
    scene.play(leaf.animate.shift(P.UP))
    scene.play(sun.behind.animate.rotate(1))
    (by,), = shaded(scene, man)
    assert by.node.group_part == module.through.fb.Part.Source and as_it_begins(leaf.node.read("translation", 1)) == 0


def test_a_lamp_says_what_it_cannot_shine_through() -> None:
    seen = pane()
    P.Scene().add(seen)
    with pytest.raises(ValueError, match="give the lamp a copy, `behind=shape.copy\\(\\)`"):
        P.Lamp((0, 0), behind=seen)
    with pytest.raises(TypeError, match="something drawn"):
        P.Lamp((0, 0), through="window")
    behind, man = P.Scene(), pane()
    behind.add(man.set_light(P.Lamp(direction=(1, 0, -.2), through=pane())))
    with pytest.raises(SceneInvalid, match="light may come from behind"):  # which it does in a room
        behind.to_wire()
    with pytest.raises(ValueError, match="is said of what a lamp shines"):
        P.Lamp((0, 0), away=.2)
    with pytest.warns(UserWarning, match="nothing here has a fill"):
        P.Lamp((0, 0), through=P.Square())
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        P.Lamp((0, 0), through=P.VGroup(pane(), pane()), behind=P.NumberPlane())


def test_glass_gives_the_light_its_colours(shaded) -> None:
    man, turns, t = pane(), pane(), P.ValueTracker(0)
    lead = P.Square(1, fill_opacity=1, color=P.BLACK, stroke_width=0)
    drawings = {"white": (pane(), True), "black": (P.VGroup(lead.copy(), lead.copy().shift(P.UP)), True), "red": (pane().set_fill("#a02020"), False),
                "leaded": (P.VGroup(pane(3, 3), lead), False), "turning": (turns, False), "blended": (pane().set_fill((P.RED, P.BLUE)), False),
                "following": (pane().set_fill(P.interpolate_color(P.WHITE, P.RED, t.value)), False), "lines": (pane().set_stroke(P.BLUE, 4), False)}
    lamps = {name: P.Lamp((0, 2), through=what) for name, (what, _) in drawings.items()}
    leaves = P.Lamp((0, 2), behind=pane().set_fill(P.GREEN))
    man.set_light(*lamps.values(), leaves)
    scene = P.Scene()
    scene.add(man)
    scene.play(turns.animate.set_fill(P.RED), t.animate.set_value(1))
    casters, = shaded(scene, man)
    by_lamp = {id(c.lamp): c.picture.tinted for c in casters}
    assert {name: by_lamp[id(lamp._lamp)] for name, lamp in lamps.items()} == {name: plain for name, (_, plain) in drawings.items()}
    assert by_lamp[id(leaves._lamp)]  # what is in the way takes all colours alike


def test_a_hollow_is_as_dark_as_it_is_deep() -> None:
    lamp = P.Lamp((0, 3))
    pot, hole, spoon, by_hand = P.Circle(3, fill_opacity=1), P.Circle(1, color=P.BLUE, fill_opacity=1), P.Circle(.2, fill_opacity=1), P.Circle(.2, fill_opacity=1)
    group = P.VGroup(pot, hole, spoon, by_hand)
    by_hand.set_light(share=.9)
    group.set_light(lamp, form={P.BLUE: P.Hollow(1.0)})
    body = hole.node.lit.body
    assert abs(module._share_of(hole.node) - .5) < .03  # w^2 / (w^2 + depth^2)
    assert .5 < module._share_of(spoon.node) < .75 and module._share_of(by_hand.node) == .9 and module._share_of(pot.node) is None
    grid, z, low, high = body.sunk(1, 1, 1.0)
    z = module.F.DEPTH * (low + z * ((high - low) / 65535))
    assert abs(z.min() + 1) < .02 and abs(grid.seen(z, np.array(1.0), np.array(0.0))) < .15
    with pytest.raises(NotImplementedError, match="a hollow's depth doesn't change yet"):
        P.Hollow(P.ValueTracker(1).value)


def test_the_rim_of_a_hollow_shades_what_is_in_it(shaded) -> None:
    lamp, moon = P.Lamp((0, 3)), P.Lamp(direction=(1, 0, .3))
    niche, bust = P.Square(2, color=P.BLUE, fill_opacity=1), P.Circle(.5, fill_opacity=1)
    P.VGroup(niche, bust).set_light(lamp, moon, form={P.BLUE: P.Hollow(.8)}, shadow=0)
    scene = P.Scene()
    scene.add(niche, bust)
    own, inside = shaded(scene, niche, bust)
    assert [c.lamp for c in own] == [lamp._lamp, moon._lamp] and own == inside and all(c.inverse and c.height == 0 for c in own)


def test_what_capsules_cannot_fill_throws_its_outline(shaded) -> None:
    lamp = P.Lamp((3, 3))
    coat = P.Rectangle(width=6, height=6, fill_opacity=1)
    ball, star = P.Circle(.6, fill_opacity=1), P.Star(12, outer_radius=1, inner_radius=.3, fill_opacity=1)
    ball.shift(2.6 * P.LEFT + P.UP)
    P.VGroup(coat, ball).set_light(lamp, casts=[ball, star])  # the star is not lit with it, and in a layer that is cut
    scene = P.Scene()
    scene.add(coat, ball, P.Layer(star, clip=P.Square(1.8)).scale(2))
    (casters,) = shaded(scene, coat)
    assert sorted(c.picture is not None for c in casters) == [False, True]
    flat = next(c for c in casters if c.picture is not None)
    assert flat.lies and flat.lamp is None and abs(flat.height / (module.SHEET_LIES * 4) - 1) < .1


def test_a_level_form_is_level() -> None:
    wall = P.Rectangle(width=14, height=8, fill_opacity=1).shift(3 * P.UP)
    wall.set_light(P.Lamp((0, 0)), form=P.Flat(-1.5))
    form = wall.node.lit.form._on(wall.node, wall.node.lit.place, wall.node.lit.body, 0)
    (piece,), (x, y, z, r) = form.pieces, (float(v.value) if hasattr(v, "value") else float(v) for v in form.components)
    for at in (0, 7, 20):
        assert abs(z + piece.flat * (r * r - at * at) ** .5 + 1.5) < 1e-3


def test_the_lips_shade_what_is_in_a_mouth(shaded) -> None:
    face = P.Face(**PLACES, round=((0, 0), 2, 2.6))
    lamp = P.Lamp((0, 3))
    face.set_light(lamp)
    face["teeth"].set_light(share=1)
    face["tongue"].set_light(share=P.ValueTracker(.5).value)
    scene = P.Scene()
    scene.add(face)
    inside, tongue, teeth = ([c for c in casters if c.inverse] for casters in shaded(scene, face["mouth inside"], face["tongue"], face["teeth"]))
    assert len(inside) == len(tongue) == 1 and not teeth and inside[0].height > tongue[0].height > 0 and inside[0].lies and inside[0].lamp is lamp._lamp
    # Light falls in from all of the opening: the lips take a share of it, and their shadow has no edge that one sees on a tooth.
    assert TAKES[id(inside[0].picture)] == module.LIPS_TAKE and tongue[0].picture is inside[0].picture
    assert .3 < WAS[id(inside[0].picture)][2][0] / inside[0].height < .5


def test_a_copied_lamp_has_a_window_of_its_own(shaded) -> None:
    lamp = P.Lamp((0, 0), through=pane())
    man = pane()
    man.set_light(lamp)
    twin = P.VGroup(man, lamp).copy()
    twin[1].through.shift(P.UP)
    scene = P.Scene()
    scene.add(P.VGroup(man, lamp), twin)
    (one,), (other,) = shaded(scene, man, twin[0])
    assert one.lamp is lamp._lamp and other.lamp is twin[1]._lamp is not one.lamp and one.node is not other.node
    assert lamp.through.get_center()[1] == 0 and twin[1].through.get_center()[1] == 1


def test_a_window_stands_before_a_lamp_that_lies_in_a_group(shaded) -> None:
    near, far = P.Lamp((1, 0), front=1, through=pane()), P.Lamp(direction=(1, 0, 1), through=pane())
    man = pane()
    man.set_light(near, far)
    scene = P.Scene()
    scene.add(man, P.Layer(near).scale(2, about_point=(0, 0, 0)), P.Layer(far).rotate(P.PI / 2, about_point=(0, 0, 0)))
    (a, b), = shaded(scene, man)
    for at in ((0, 0), (1.3, -.4)):
        assert np.allclose(throws(a, (2, 0, 2), False, at), at) and np.allclose(throws(b, (0, 1, 1), True, at), at)


def test_how_soft_its_edge_is_follows_a_value() -> None:
    much, man = P.ValueTracker(.3), pane()  # which nothing else brings
    sun = P.Lamp(direction=(0, 1, 1), behind=pane(), soft=much.value)
    man.set_light(sun)
    scene = P.Scene()
    scene.add(man)
    scene.play(sun.soft.animate.set_value(1), run_time=1)
    scene.play(much.animate.set_value(1), run_time=1)
    for wire in (scene.to_wire(), scene.to_wire(at=.5), scene.to_wire(at=1.5), scene.to_wire()):
        assert len(wire) > 1000


def test_what_is_painted_over_a_hollow_is_in_it(shaded) -> None:
    lamp = P.Lamp((0, 3))
    spoon, niche = P.Circle(.3, fill_opacity=1, z_index=2), P.Square(2, color=P.BLUE, fill_opacity=1)
    P.VGroup(spoon, niche).set_light(lamp, form={P.BLUE: P.Hollow(.8)}, shadow=0)
    scene = P.Scene()
    scene.add(P.Layer(spoon, niche, clip=P.Square(1.9)))
    own, inside = shaded(scene, niche, spoon)
    assert len(own) == 1 and own == inside


def test_a_windows_light_on_a_figure_stays_when_the_rug_is_pulled_away(monkeypatch) -> None:
    ground, man, rug = P.Ground(-2.6, horizon=.9), pane(.6, 1.8).move_to((-2, -1.5, 0)), pane(3, .6).move_to((0, -2.4, 0))
    floor, sun = pane(14, 3.2).move_to((0, -2.7, 0)), P.Lamp(direction=(-.5, .6, .5), through=pane(2, 2).move_to((-1, -2, 0)))
    P.VGroup(floor, rug).set_light(sun, form=ground)
    man.set_light(sun)
    scene, room = P.Scene(), P.VGroup(floor, rug, man)
    scene.add(room)
    scene.play(rug.animate.shift(3 * P.RIGHT))
    scene.play(room.animate.shift(P.UP))
    settle, held = module.settle, []
    monkeypatch.setattr(module, "settle", lambda *a: (settle(*a), held.extend(h.node.fill_paint.node.casters[0].stands.parent for h in (man, rug)), None)[-1])
    scene.to_wire()
    assert held == [floor.node, rug.node]
