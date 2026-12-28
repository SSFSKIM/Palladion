"""Drawings on planes in the world (`mobject/planes.py`): where the record that an author's words come to has each place of a drawing,
by the arithmetic of docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, worked out here once more."""

from __future__ import annotations

import math
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.core.nodes import WorldLayer
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.planes import Planes, level
from palladion.mobject.values import fold

D = P.DEGREES
HATCH = P.ShaderPaint(Path(__file__).parents[2] / "shader/tests/look/hatch.slang", "Hatch")


def card(width=2.0, height=1.0, at=(0, 0), **how):
    return P.Rectangle(width=width, height=height, **{"fill_opacity": 1, "stroke_width": 0, **how}).move_to((*at, 0))


def scene(*things, **camera):
    s = P.Scene(fps=10)
    if camera:
        s.camera.set(**camera)
    s.add(*things)
    return s


def turned(q, v) -> np.ndarray:
    x, w = np.array(q[:3]), q[3]
    return v + 2 * np.cross(x, np.cross(x, v) + w * np.array(v))


class Record:
    """What the scene as it is handed over says of its first frame."""

    def __init__(self, s):
        s.to_wire(last=True)  # which leaves the record on the nodes
        camera = s.camera
        self.lens = 4 / math.tan(self.number(camera._values["fov"].base) / 2)
        self.shift = np.array([self.number(v) for v in camera.node.base("lens_shift")])
        self.zoom, self.middle = 1.0, np.zeros(2)
        if (view := s.__dict__.get("_view")) is not None:
            self.zoom = self.number(view.base("scale")[0])
            self.middle = -np.array([self.number(v) for v in view.base("translation")[:2]]) / self.zoom
        self.on = camera._plane() * (1 - 1 / self.zoom)

    @staticmethod
    def number(v) -> float:
        from palladion.three_d.camera import _at_start

        return _at_start(fold(v))

    def layer(self, h):
        n = h.node if h.node is not None else h.submobjects[0].node
        while not n.world:
            n = n.parent
        return n

    def _ground(self, h):
        n = self.layer(h)
        while n.world[0].lies:
            n = n.world[0].on
        return n, n.world[0], self.number(n.base("distance")), [self.number(v) for v in n.base("plane_turn")]

    def _ray(self, q) -> np.ndarray:
        return np.array([*(((np.array(q) - self.middle) * self.zoom - self.shift) / self.lens), 1.0])

    def place(self, h, p) -> np.ndarray:
        """Where the drawing's point `p` is before the first camera: right, up and ahead."""
        n = self.layer(h)
        assert isinstance(n.world[0], WorldLayer) and n.world[0].plane != "as_seen"
        x = np.array([self.number(v) for v in n.base("translation")[:2]]) + self.number(n.base("scale")[0]) * np.array(p, float)
        n, entry, far, turn = self._ground(h)
        unit = (far - self.on) / self.lens * self.zoom
        r, u, b = turned(turn, np.array([*(x - entry.anchor) * unit, 0.0]))
        return np.array([*self.middle, self.on]) + self._ray(entry.anchor) * (far - self.on) + (r, u, -b)

    def met(self, h, q) -> np.ndarray:
        """Where the ray through the layout's point `q` meets the plane of one drawn as seen."""
        n, entry, far, turn = self._ground(h)
        eye = np.array([*self.middle, self.on])
        at = self._ray(entry.anchor) * (far - self.on)
        normal = turned(turn, np.array([0, 0, 1.0])) * (1, 1, -1)
        return eye + self._ray(q) * np.dot(normal, at) / np.dot(normal, self._ray(q))


CAMERAS = [{}, {"fov": 40 * D}, {"lens_shift": (.4, -1.1)}, {"fov": 60 * D, "lens_shift": (0, 1.3)}]


# -- plans -----------------------------------------------------------------------------------------
@pytest.mark.parametrize("camera", CAMERAS)
def test_a_plan_lies_flat_in_true_size_and_all_on_it_counts_in_its_drawing(camera) -> None:
    square, cover, sign = card(6, 30, (1, 4)), card(1, 1, (3, 12)), card(.5, .5, (3, 12))
    heel = P.Dot((.15, 0, 0))
    boy, bird = card(.5, 1.4), card(.3, .1)
    square.lay_flat(below=1.6, near=2)
    cover.lay_on(square)
    sign.lay_on(cover)
    boy.stand_on(square, at=(3, 12))
    bird.stand_on(square, at=(3, 12), above=2.5, foot=heel)
    r = Record(scene(square, cover, sign, boy, bird, **camera))
    for x, y in ((-2, -11), (4, 19), (3, 12)):  # its lower edge is at -11
        for h in (square, cover, sign):
            assert r.place(h, (x, y)) == pytest.approx((x, -1.6, 2 + y + 11))
    for x, y in ((0, 0), (.25, .7), (-.25, 0)):
        assert r.place(boy, (x, y - .7)) == pytest.approx((3 + x, -1.6 + y, 25))
    assert r.place(bird, (0, 0)) == pytest.approx((3 - .15, .9, 25))
    assert [r.layer(h).world[0].plane for h in (square, cover, boy)] == ["in_plan", "in_plan", "upright"]
    assert r.layer(boy).world[0].on is r.layer(square) and not r.layer(boy).world[0].lies
    assert r.layer(sign).world[0].on is r.layer(cover)


def test_a_ground_without_a_drawing_and_a_ceiling() -> None:
    ground, boy, lamp = P.Ground(below=1.6), card(.5, 1.4), card(.4, .4)
    boy.stand_on(ground, at=(3, 12))
    lamp.lay_flat(above=3, near=5)
    s = scene(boy, lamp)
    s.play(boy.animate.stand_on(ground, at=(1, 15)))
    r = Record(s)
    assert r.place(boy, (0, -.7)) == pytest.approx((3, -1.6, 12))
    assert r.place(lamp, (.1, .2)) == pytest.approx((.1, 3, 5.4))


def test_what_moves_in_a_plan_moves_in_the_world_and_so_does_who_stands_there() -> None:
    def places(shifted: bool) -> list:
        square, cover, boy = card(6, 30).lay_flat(below=1), card(1, 1), card(1, 2)
        cover.lay_on(square)
        boy.stand_on(square, at=(0, 0))
        if shifted:
            square.shift((0, 5, 0)), cover.shift((1, 2, 0)), boy.shift((1, 2, 0))
        r = Record(scene(square, cover, boy))
        return [r.place(h, h.get_center()[:2]) for h in (square, cover, boy)]

    was, now = places(False), places(True)
    assert now[0] - was[0] == pytest.approx((0, 0, 5))
    assert now[1] - was[1] == pytest.approx((1, 0, 2)) and now[2] - was[2] == pytest.approx((1, 2, 0))


def test_a_paint_placed_by_hand_stays_in_the_drawing() -> None:
    """What places it counts where things stand before the first play, and that is where they were drawn."""
    boy = card(2, 2, (3, 1), fill_color=P.RadialGradient("#ffffff", "#000000", at=(3.5, 1), radius=1))
    boy.stand_on(P.Ground(below=1), at=(0, 9))
    s = scene(boy)
    r = Record(s)
    use = boy.node.fill_paint
    assert tuple(boy.get_center()[:2]) == (3, 1) and r.place(boy, (3.5, 0)) == pytest.approx((.5, -1, 9))
    alone = card(2, 2, (3, 1), fill_color=P.RadialGradient("#ffffff", "#000000", at=(3.5, 1), radius=1))
    scene(alone).to_wire()
    assert (use.unit, use.node.base("start"), use.node.base("end")) == (
        alone.node.fill_paint.unit, alone.node.fill_paint.node.base("start"), alone.node.fill_paint.node.base("end"))


def test_what_shows_of_a_clipped_layer_says_where_its_edges_are() -> None:
    def cut():
        return P.Layer(card(2, 2), card(40, 40), clip=card(2, 4, (1, 5)))

    ceiling = cut().lay_flat(above=2, near=.3)
    sign = cut().stand_on(P.Ground(below=1), at=(0, 9))
    r = Record(scene(ceiling, sign))
    assert r.place(ceiling, (1, 3)) == pytest.approx((1, 2, .3)) and r.place(sign, (1, 3)) == pytest.approx((0, -1, 9))


@pytest.mark.parametrize("elevation, roll", [(20 * D, 0), (50 * D, .3), (90 * D, 0), (-10 * D, 0)])
def test_level_is_level_in_the_world_whichever_way_the_camera_looks(elevation, roll) -> None:
    square = card(6, 30).lay_flat(below=3, near=1)
    boy = card(1, 2).stand_on(square, at=(1, 3))
    r = Record(scene(square, boy, elevation=elevation, roll=roll))
    from palladion.three_d.camera import _axes

    back, right, up = (np.array([float(fold(c)) for c in a]) for a in _axes(-90 * D, elevation, roll))
    for h, p, want in ((square, (0, -15), (0, 1, -3)), (square, (2, 5), (2, 21, -3)), (boy, (0, -1), (1, 19, -3))):
        x, y, ahead = r.place(h, p)
        assert x * right + y * up - ahead * back == pytest.approx(want, abs=1e-9), "right of, ahead of and over where it stands"


def test_the_cameras_own_frame_counts() -> None:
    square = card(6, 30).lay_flat(below=1.6)
    boy, man = card(.5, 1.4).stand_on(square, at=(1, -3)), card(.5, 1.4, (1, -2)).stand_on(square)
    s = scene(square, boy, man)
    s.camera.frame.set(width=7).move_to((1, .5, 0))
    r = Record(s)
    assert r.zoom == pytest.approx(128 / 9 / 7)
    assert r.place(square, (2, 5)) == pytest.approx((2, -1.6, 20)) and r.place(boy, (0, -.7)) == pytest.approx((1, -1.6, 12))
    assert r.place(man, (1, -2.7))[1] == pytest.approx(-1.6)


# -- as seen ---------------------------------------------------------------------------------------
@pytest.mark.parametrize("camera", CAMERAS)
def test_what_is_painted_in_perspective_stays_and_its_plane_is_found(camera) -> None:
    low = -camera.get("lens_shift", (0, 0))[1] - 2  # under the horizon, which goes down as the lens goes up
    wall, road = card(4, 3, (3, 1)).at_distance(left=6, right=60), card(8, 2, (0, low)).at_distance(bottom=3, top=80)
    floor, roof = card(8, 2, (0, low)).at_distance(below=1.6), card(8, 2, (0, low + 4)).at_distance(above=3)
    shadow, girl = card(1, .2, (1, low)).at_distance(on=floor), card(1, 2, (1, low + 1)).stand_on(floor)
    r = Record(scene(wall, road, floor, roof, shadow, girl, **camera))
    assert [r.met(wall, (x, 1))[2] for x in (1, 5)] == pytest.approx([6, 60]) and r.met(wall, (1, 2.5))[2] == pytest.approx(6)
    assert [r.met(road, (0, low + y))[2] for y in (-1, 1)] == pytest.approx([3, 80]) and r.met(road, (4, low - 1))[2] == pytest.approx(3)
    for x, y in ((-4, -1), (0, 1), (3, .5)):
        assert r.met(floor, (x, low + y))[1] == pytest.approx(-1.6) and r.met(shadow, (x, low + y))[1] == pytest.approx(-1.6)
        assert r.met(roof, (x, low + 4 - y))[1] == pytest.approx(3)
    assert r.place(girl, (1, low))[1:] == pytest.approx(r.met(floor, (1, low))[1:])
    for x in (wall, road, floor, roof, shadow, girl):  # nothing is moved
        assert r.layer(x) is x.node


# -- cards -----------------------------------------------------------------------------------------
def test_a_card_turns_in_the_world_about_its_edge() -> None:
    door = card(2, 4, (3, 0)).at_distance(12)
    door.rotate(60 * D, axis=P.UP, about_edge=P.LEFT).rotate(30 * D, axis=P.DOWN, about_edge=P.LEFT)
    r = Record(scene(door))
    left, right = r.place(door, (2, 0)), r.place(door, (4, 0))
    assert left == pytest.approx((1.2, 0, 12))  # where it was
    assert right - left == pytest.approx((1.2 * math.cos(30 * D), 0, 1.2 * math.sin(30 * D)))
    assert r.layer(door).world[0].plane == "in_plan" and door.width == pytest.approx(2)
    same = card(2, 4).at_distance(12).flip()
    assert Record(scene(same)).layer(same).world[0].plane == "upright"


def test_one_that_stands_at_a_place_turns_there_about_its_foot_in_true_size() -> None:
    sign = card(2, 3).stand_on(P.Ground(below=1), at=(1, 8), foot=(-.5, -1.5)).rotate(90 * D, axis=P.UP)
    r = Record(scene(sign))
    assert r.place(sign, (-.5, -1.5)) == pytest.approx((1, -1, 8)) and r.place(sign, (.5, 1.5)) == pytest.approx((1, 2, 9))


def test_a_door_opens_and_a_boy_walks_over_time() -> None:
    square, door, boy = card(20, 60).lay_flat(below=1.6), card(2, 4).at_distance(12), card(.5, 1.4)
    boy.stand_on(square, at=(3, -18))
    s = scene(square, door, boy)
    s.play(door.animate.rotate(-80 * D, axis=P.UP, about_edge=P.LEFT), boy.animate.stand_on(square, at=(5, -10)))
    boy.stand_on(square, at=(0, 0))
    s.wait(.2)
    r = Record(s)
    assert r.place(boy, (0, -.7)) == pytest.approx((3, -1.6, 12)) and r.place(door, (1, 0)) == pytest.approx((.6, 0, 12))
    said = boy._on_plane.at
    assert [[c.end[0] for c in t.node.clips()] for t in said[:2]] == [[5, 0], [-10, 0]]
    assert len(door._on_plane.turns[2].node.clips()) == 1
    assert r.layer(boy).world[0].blurred is False


def test_what_hangs_over_a_ground_is_no_part_of_it() -> None:
    ground = P.Ground(below=1)
    boy, bird = card().stand_on(ground, at=(0, 9)), card().stand_on(ground, at=(0, 9), above=0)
    r = Record(scene(boy, bird))
    assert r.layer(boy).world[0].on is not None and r.layer(bird).world[0].on is None
    assert r.place(boy, (.3, .2)) == pytest.approx(r.place(bird, (.3, .2)))


def test_scenes_of_a_film_may_share_a_ground() -> None:
    ground = P.Ground(below=1)
    for _ in range(2):
        a, b = card().stand_on(ground, at=(0, 9)), card().lay_on(ground)
        s = scene(a, b)
        s.play(a.animate.stand_on(ground, at=(1, 12)))
        r = Record(s)
        assert r.place(a, (0, -.5)) == pytest.approx((0, -1, 9)) and r.layer(a).world[0].on is r.layer(b).world[0].on


def test_one_who_stands_at_a_place_walks_along_a_path_on_the_ground() -> None:
    ground = P.Ground(below=1)
    boy, still = card().stand_on(ground, at=(0, 10)), card(at=(0, -2)).stand_on(ground)
    s = scene(boy, still)
    s.play(P.MoveAlongPath(boy, P.Circle(3).shift((0, 10, 0))))
    s.play(P.MoveAlongPath(boy, [(3, 10), (0, 14), (-3, 16)]), P.FadeOut(still))
    s.play(boy.animate.stand_on(ground, at=(0, 9)))
    s.to_wire(last=True)
    assert [len(t.node.clips()) for t in boy._on_plane.at] == [3, 3, 0]
    assert boy._on_plane.went[8][0] == pytest.approx((0, 13), abs=1e-3)  # a quarter of the way round
    with pytest.raises(NotImplementedError, match="at="):
        P.MoveAlongPath(still, P.Circle(1))
    boy = card().stand_on(ground, at=(0, 2))
    s = scene(boy)
    s.play(P.MoveAlongPath(boy, P.Circle(3)))
    with pytest.raises(DiagnosticError, match="behind where the camera first stands"):
        s.to_wire()


def test_a_copy_goes_its_own_way_and_a_copy_of_a_part_lies_with_the_whole() -> None:
    square = P.VGroup(card(6, 30), card(1, 1, (2, 3))).lay_flat(below=1.6)
    boy = card(1, 2).stand_on(square, at=(1, 1))
    girl, tile = boy.copy(), square[1].copy()
    s = scene(square, boy, girl, tile)
    s.play(girl.animate.stand_on(square, at=(2, 9)))
    r = Record(s)
    assert not boy._on_plane.at[1].node.clips() and girl._on_plane.at[1].node.clips()
    assert r.place(tile, (2, 3)) == pytest.approx(r.place(square, (2, 3)))


# -- what is refused, by name ----------------------------------------------------------------------
@pytest.mark.parametrize("line, says", [
    (lambda g, x: x.lay_flat(), "say one of the two"), (lambda g, x: x.lay_flat(below=1, above=2), "say one of the two"),
    (lambda g, x: x.lay_flat(below=-1), "above 0"), (lambda g, x: x.at_distance(left=3), "one of these"),
    (lambda g, x: x.at_distance(left=3, top=4), "one of these"), (lambda g, x: x.at_distance(5, below=2), "say one of the two"),
    (lambda g, x: x.at_distance(left=3, right=3), r"at_distance\(3\)"), (lambda g, x: x.at_distance(), "how far ahead"),
    (lambda g, x: x.lay_on(card()), "is no ground"), (lambda g, x: x.lay_on(card(at=(0, -2)).at_distance(below=1)), r"at_distance\(on=floor\)"),
    (lambda g, x: x.stand_on(card(at=(0, -2)).at_distance(below=1), at=(1, 2)), "P.Ground"), (lambda g, x: x.stand_on(g, above=1), "at="),
    (lambda g, x: x.lay_on(x), "is no ground"), (lambda g, x: x.stand_on(g, at=3), r"\(x, y\)"),
    (lambda g, x: x.stand_on(g, foot=((0, 0), (1, 0))), "one point"),
    (lambda g, x: x.lay_flat(below=1).rotate(1, axis=P.UP), "tips over"), (lambda g, x: x.stand_on(g).rotate(1, axis=P.UP), "at="),
    (lambda g, x: x.at_distance(9).rotate(1, axis=P.UP).rotate(1, axis=P.RIGHT), "about another line"),
    (lambda g, x: x.lay_flat(below=1).animate.move_to_distance(3), "lies on a plane"),
    (lambda g, x: x.stand_on(g, at=(1, 2)).animate.move_to_distance(3), "walks"), (lambda g, x: x.animate.lay_flat(below=1), "from the first frame on"),
    (lambda g, x: x.at_distance(9).point_at((1, 2)), "no plan"), (lambda g, x: P.Rotate(x.at_distance(9), 1, axis=P.UP), "animate.rotate")])
def test_what_makes_no_plane_is_refused_with_what_to_do(line, says) -> None:
    with pytest.raises((ValueError, TypeError, NotImplementedError), match=says):
        line(P.Ground(below=1), card(at=(0, -2)))


def test_what_the_compile_finds_is_refused_at_the_authors_line() -> None:
    absent = card(6, 30).lay_flat(below=1)
    for made, says in ((lambda: card().stand_on(absent, at=(0, 0)), "nowhere in the scene"), (lambda: card(at=(0, 3)).at_distance(below=1), "horizon"),
                       (lambda: card(at=(0, 3)).stand_on(P.Ground(below=1)), "horizon"),
                       (lambda: card().stand_on(P.Ground(below=1), at=(0, -2)), "ahead of the eye")):
        with pytest.raises(DiagnosticError, match=says) as e:
            scene(made()).to_wire()
        assert e.value.file.endswith("test_on_planes.py")


def test_what_a_plane_does_not_draw_yet_is_refused_at_its_line() -> None:
    with pytest.raises(DiagnosticError, match="a shader's paint, which is not drawn on a plane yet"):
        card(fill_color=HATCH).lay_flat(below=1)
    late = card().lay_flat(below=1).set_fill(HATCH)
    with pytest.raises(DiagnosticError, match="a shader's paint, which is not drawn on a plane yet"):
        scene(late).to_wire()
    scene(card(fill_color=HATCH).stand_on(P.Ground(below=1), at=(0, 5))).to_wire()


def test_pictures_gradients_soft_edges_and_shadows_lie_and_lean() -> None:
    pixels = np.zeros((4, 6, 4), np.uint8) + 255
    for make in (lambda: card(fill_color=P.LinearGradient("#000000", "#ffffff")), lambda: card(fill_color=P.RadialGradient("#000000", "#ffffff")),
                 lambda: P.ImageMobject(pixels), lambda: card().set_edge(.2), lambda: card().set_blur(.1), lambda: card().set_shadow(),
                 lambda: P.VGroup(card(fill_color=P.LinearGradient("#000000", "#ffffff")), card().set_edge(.1))):
        scene(make().lay_flat(below=1), make().lay_on(P.Ground(below=1)), make().at_distance(12).rotate(.5, axis=P.UP)).to_wire()


def test_before_the_camera_has_moved_or_not_at_all() -> None:
    s = scene(card())
    s.play(s.camera.animate.travel(3))
    with pytest.raises(NotImplementedError, match="has moved"):
        card(at=(0, -2)).at_distance(below=1)
    square = card(6, 30).lay_flat(below=1)  # a plan is no picture: it lies where it is said
    s.play(P.FadeIn(square))
    with pytest.raises(NotImplementedError, match="on the film already"):
        square.lay_flat(below=2)
    assert Record(s).place(square, (0, 0)) == pytest.approx((0, -1, 15))


def test_where_a_place_is_seen_and_what_is_sharp_there() -> None:
    square = card(6, 30).lay_flat(below=1.6)
    label = P.Dot()
    label.always.move_to(square.point_at((1, 3)))
    s = scene(square, label)
    s.camera.set(aperture=.1, focus=square.point_at((1, 3)))
    s.play(s.camera.animate.travel(4))
    s.to_wire()
    with pytest.raises(DiagnosticError, match="near at one side"):
        s.camera.focus = square


# -- among other words -----------------------------------------------------------------------------
def test_a_camera_zoomed_out_puts_nothing_behind_itself() -> None:
    far = card(6, 30).lay_flat(below=1, near=1)
    s = scene(far, fov=90 * D)
    s.camera.frame.scale(12)
    r = Record(s)
    assert r._ground(far)[2] > 0 and r.place(far, (2, -15)) == pytest.approx((2, -1, 1))
    for x in (card().stand_on(P.Ground(below=1), at=(0, -2)), card(at=(0, -30)).stand_on(P.Ground(below=1))):
        s = scene(x)
        s.camera.frame.scale(2)
        with pytest.raises(DiagnosticError, match="stand_on"):
            s.to_wire()


def test_a_label_named_before_the_card_turns_goes_with_it() -> None:
    def label(first: bool) -> list:
        door, mark = card(2, 4, (2, 0)).at_distance(12), P.Dot()
        if not first:
            door.rotate(0, axis=P.UP)
        s = scene(door, mark)
        mark.always.move_to(s.camera.project(door))
        s.play(door.animate.rotate(.5, axis=P.UP))
        s.to_wire(last=True)
        return [repr(v) for v in mark.node.base("translation")]

    assert label(True) == label(False) and "seen[9]" in label(True)[0]


def test_moves_of_the_frame_count_as_moves_of_the_camera() -> None:
    s = scene(card())
    s.play(s.camera.frame.animate.scale(.8))
    with pytest.raises(NotImplementedError, match="has moved"):
        card().at_distance(left=6, right=60)


def test_what_a_layer_holds_is_looked_at_and_its_blend_is_that_of_the_whole() -> None:
    hatched = P.Layer(card(fill_color=HATCH))
    with pytest.raises(DiagnosticError, match="a shader's paint"):
        hatched.lay_flat(below=1)
    shade = P.Layer(card(), blend="multiply").lay_flat(below=1)
    r = Record(scene(shade))
    held, node = shade.node, r.layer(shade)
    assert held is not node and (node.blend, held.blend) == (fb.BlendMode.Multiply, fb.BlendMode.Normal)
    with pytest.raises(DiagnosticError, match="blend"):
        scene(P.Layer(card(), blend="screen").lay_flat(below=1)).to_wire()
    pool = card().set_brightness(2.5).lay_flat(below=1)
    r = Record(scene(pool))
    assert (r.layer(pool).base("brightness"), pool.node.base("brightness")) == (2.5, 1)
    with pytest.raises(DiagnosticError, match="brighter than white"):
        P.VGroup(card(), card().set_brightness(2)).lay_flat(below=1)


def test_a_copy_of_a_part_begins_where_the_whole_has_come() -> None:
    ground, pair = P.Ground(below=1), P.VGroup(card(), card(at=(1, 0)))
    pair.stand_on(ground, at=(1, 3))
    s = scene(pair)
    s.play(pair.animate.stand_on(ground, at=(5, 10)))
    one = pair[0].copy()
    s.add(one)
    s.wait()
    r = Record(s)
    assert one._on_plane.at[0].base == 5 and r.place(one, (0, 0)) - r.place(pair, (0, 0)) == pytest.approx((4, 0, 7))


def test_lines_after_a_play_that_have_no_plane_say_so() -> None:
    x, y = card().at_distance(12), card()
    s = scene(x, y)
    s.wait()
    with pytest.raises(NotImplementedError, match="before a play shows it"):
        x.at_distance(left=6, right=60)
    y.at_distance(12)
    x.at_distance(20)
    for turns in (lambda: x.animate.rotate(1, axis=P.UP), lambda: y.rotate(1, axis=P.UP), lambda: P.Rotate(y, 1, axis=P.UP)):
        with pytest.raises(NotImplementedError, match="given its distance after a play|at one distance"):
            turns()


def test_a_turned_one_walks_straight_on_alone() -> None:
    def film(to):
        ground = P.Ground(below=1)
        x = card().stand_on(ground, at=(0, 12)).rotate(1, axis=P.UP)
        s = scene(x)
        s.play(x.animate.stand_on(ground, at=to))
        return s

    film((0, 20)).to_wire()
    with pytest.raises(DiagnosticError, match="goes only straight on"):
        film((2, 12)).to_wire()
    with pytest.raises(DiagnosticError, match="behind where the camera first stands"):
        film((0, -3)).to_wire()


def test_what_is_read_or_stood_on_is_in_the_scene_and_on_its_plane() -> None:
    label = P.Dot()
    label.always.move_to(P.Ground(below=1).point_at((1, 12)))
    with pytest.raises(DiagnosticError, match="nowhere in the scene"):
        scene(label).to_wire()
    ground = card()
    ground.lay_flat(below=1)
    s = scene(ground, card().lay_on(ground))
    ground.at_distance(None)
    with pytest.raises(DiagnosticError, match="taken off its plane"):
        s.to_wire()


@pytest.mark.parametrize("camera", [*CAMERAS, {"elevation": 20 * D, "roll": .2}])
def test_a_ground_of_the_world_as_its_painter_would_have_it(camera) -> None:
    """The space by which light finds a painted ground (`palladion/ground.py`), of one before the scene's camera."""
    ground = P.Ground(below=5)
    s = scene(card().stand_on(ground.level(1), at=(0, 40)), **camera)
    s.camera.frame.set(width=9).move_to((.5, 0, 0))
    s.to_wire()  # a camera of drawings with a distance looks level, unless it is told
    eye, space = Planes(s).eye, ground.space(s)
    flat, plane = Planes(s).flat(level(ground, "")), space.ground()
    for x, y in ((-2, -3.2), (1, -2.4)):
        p, far = np.array(plane.drawn(space.eye, x, y)), flat.meets(eye, (x, y))
        there = eye.place((x, y), far)
        assert p == pytest.approx((*(there[:2] - eye.middle + eye.horizon), eye.lens / eye.zoom - (far - eye.on)))
        assert space.eye.at(x, y, p[2]) == pytest.approx(p) and space.up @ space.front == pytest.approx(0)
    r = Record(scene(boy := card().stand_on(ground.level(1), at=(0, 9))))
    assert r.place(boy, (0, -.5)) == pytest.approx((0, -4, 9))


def test_a_painted_ground_is_for_flat_pictures() -> None:
    painted, x, y = P.Ground(-2.6, horizon=.9), card(), card()
    for wrong, says in ((lambda: x.lay_on(painted), "painter's eye"), (lambda: x.at_distance(on=painted), "painter's eye"), (lambda: painted.point_at((1, 2)), "painter's eye"),
                        (lambda: x.stand_on(painted, above=1), "no above="), (lambda: x.animate.stand_on(painted), "no above="),
                        (lambda: P.Ground(below=1).wall(-1), "is no picture"), (lambda: x.stand_on(P.Ground(below=1, horizon=1).wall(-1)), "on a wall")):
        with pytest.raises((ValueError, NotImplementedError), match=says):
            wrong()
    x.stand_on(painted)
    s = scene(x, y)
    s.play(x.animate.shift(P.RIGHT))
    with pytest.raises(NotImplementedError, match="after a play"):
        x.stand_on(painted)
    s.to_wire()
    y = card().stand_on(painted)
    assert "stood" in vars(y.node) and "stood" not in vars(y.stand_on(P.Ground(below=1), at=(0, 5)).node)


def test_a_label_named_before_the_drawing_is_laid_down_goes_with_it() -> None:
    def mark(first: bool) -> list:
        x, m = card(at=(1, 0)), P.Dot()
        s = scene(x, m)
        for step in (lambda: m.always.move_to(s.camera.project(x)), lambda: x.lay_flat(below=1, near=6))[::1 if first else -1]:
            step()
        s.to_wire(last=True)
        return [repr(v) for v in m.node.base("translation")]

    assert mark(True) == mark(False) and "seen[9]" in mark(True)[0]


def test_where_one_goes_is_judged_by_place_and_height_together() -> None:
    def film(*ways, height=6):
        ground = P.Ground(below=1)
        x = card().stand_on(ground, at=(0, 10), above=height)
        s = scene(x, elevation=30 * D)
        for way in ways:
            s.play(x.animate.stand_on(ground, **way))
        return s

    film(dict(at=(0, 2), above=0)).to_wire()
    for ways, height in (((dict(above=40),), 0), ((dict(at=(0, 2)),), 6), ((dict(at=(0, 60)), dict(above=40), dict(at=(0, 2))), 0)):
        with pytest.raises(DiagnosticError, match="behind where the camera first stands"):
            film(*ways, height=height).to_wire()


def test_a_ground_stays_while_something_lies_on_it() -> None:
    def film(*off):
        ground = card(6, 30).lay_flat(below=1)
        cover = card().lay_on(ground)
        s = scene(ground, cover)
        s.wait()
        for k in off:
            s.wait() if k == 2 else (ground, cover)[k].at_distance(None)
        s.wait()
        return s

    for off in ((1, 0), (0, 1), (1,), (1, 2, 0)):
        film(*off).to_wire()
    with pytest.raises(DiagnosticError, match="still lies on it"):
        film(0, 2, 1).to_wire()
    late = film(0)
    with pytest.raises(DiagnosticError, match="still lies on it") as e:
        late.to_wire()
    assert e.value.file.endswith("test_on_planes.py")
    shade = card(at=(0, -2)).at_distance(on=(ground := P.Ground(below=1)))
    with pytest.raises(ValueError, match="no plan to draw on"):
        card().lay_on(shade)
    tile, under = card(), card(6, 30).lay_flat(below=1)
    tile.lay_on(under)
    under.move_to((0, -3, 0)).at_distance(on=ground)
    with pytest.raises(DiagnosticError, match="as it is seen since"):
        scene(tile, under).to_wire()


def test_a_focus_pull_moves_no_camera_and_a_long_group_is_named_short() -> None:
    s = scene(card().at_distance(10))
    s.play(s.camera.animate.set(focus=8, aperture=.2))
    s.add(card().at_distance(left=3, right=20))
    s.play(s.camera.animate.set(focus=3, fov=1))
    with pytest.raises(NotImplementedError, match="has moved"):
        card().at_distance(left=3, right=20)
    s.to_wire()
    boards = P.VGroup(*(card() for _ in range(40)), card(fill_color=HATCH))
    with pytest.raises(DiagnosticError, match=r"<VGroup of 41 things>, by <Rectangle> in it, is drawn with a shader"):
        boards.lay_flat(below=1)


def test_the_guides_scene(monkeypatch) -> None:
    text = (Path(__file__).parents[4] / "docs/authoring.md").read_text().split("### Grounds to stand on")[1]
    seen = []
    monkeypatch.setattr(P, "run", lambda s: seen.append(s.to_wire()))
    exec(compile(text.split("```python\n")[1].split("```")[0], "guide.py", "exec"), {"__name__": "guide"})
    assert seen
