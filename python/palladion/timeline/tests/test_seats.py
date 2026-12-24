"""What takes the place of a part of an object drawn as one is in that object from there on (`timeline/seats.py`), read
from the built frames: here a face, whose node holds what it is made of, as an equation's holds its letters."""

from __future__ import annotations

import struct

import numpy as np
import pytest

import palladion as P
from palladion import timeline as TL
from palladion.core import Group as Node
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.owner import Owner
from palladion.mobject.typeset import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures

from palladion.layout.tests.test_item_animations import Films, same_picture
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

from .test_members import FPS, Film, film

R = P.ReplacementTransform


def numbers(its) -> list[float]:
    return [struct.unpack(">f", bytes.fromhex(v[4:]))[0] for v in its]


class Face(Owner):
    def __init__(self, *members):
        super().__init__(Node(type_name="Face", key="face"), *members)


class Cast:
    def __init__(self, shown: bool = True):
        self.head, self.mouth = P.Circle(key="head", radius=2.), P.Line(P.LEFT, P.RIGHT, key="mouth").shift(P.DOWN)
        self.smile = P.Square(key="smile").scale(.5).shift(P.DOWN + P.RIGHT)
        self.face = Face(self.head, self.mouth)
        self.s = TL.Scene(fps=FPS)
        if shown:
            self.s.add(self.face)


def placed(f: Film, key: str, frame: int) -> np.ndarray:
    """The matrix that `key`'s node is drawn by, in the picture."""
    frame = frame if frame >= 0 else f.last + 1 + frame
    node = next(n for n in f._ask("dump", f.pkg)["composition"]["nodes"] if n.get("key") == key)
    world = f._ask("evaluate", f.pkg, "--frames", f"{frame}:{frame + 1}")["nodes"][str(node["id"])]["world"]
    return np.array([float.fromhex(v) for v in world]).reshape(4, 4).T


def even(f, **k):
    return f.animate(rate_func=lambda t: t, **k)


MOVES = {"moves": lambda f, **k: even(f, **k).shift(P.UP + P.RIGHT),
         "turns": lambda f, **k: P.Rotate(f, .7, rate_func=lambda t: t, **k),
         "shrinks": lambda f, **k: even(f, **k).scale(.4), "is stretched": lambda f, **k: even(f, **k).stretch(2, 0),
         "is mirrored": lambda f, **k: even(f, **k).stretch(-.5, 0)}


def goes_with(f: Film, came: int) -> None:
    """Once the change of shape is over, the smile is where the face has carried its own place since `came`."""
    there = np.linalg.inv(placed(f, "face", came))
    for frame in range(came + FPS, f.last, 4):
        np.testing.assert_allclose(placed(f, "smile", frame), placed(f, "face", frame) @ there, atol=1e-6)


@pytest.mark.parametrize("firsts", [[], *[[k] for k in MOVES], ["turns", "shrinks", "moves"]], ids=" then ".join)
def test_what_comes_goes_with_the_whole_from_where_it_is_seen(firsts, pld_ir) -> None:
    x = Cast()
    f = film(pld_ir, x.s, *(MOVES[k](x.face) for k in firsts), R(x.mouth, x.smile), P.Rotate(x.face, 1.),
             x.face.animate.shift(P.DOWN), x.face.animate.scale(1.5))
    came = FPS * len(firsts)
    goes_with(f, came)
    assert set(f.at(came)) == set(f.at(-1)) == {"head", "smile"}
    assert np.abs(placed(f, "smile", -1) - np.eye(4)).max() > .1


def test_in_a_face_that_leans(pld_ir) -> None:
    """It is turned in an outer one that is stretched, before and while the smile is there."""
    x = Cast(shown=False)
    x.face.rotate(.5)
    outer = Owner(Node(type_name="Outer", key="outer"), x.face)
    x.s.add(outer)
    f = film(pld_ir, x.s, even(outer).stretch(2, 0), R(x.mouth, x.smile), even(outer).stretch(.7, 1), even(outer).shift(P.UP))
    goes_with(f, FPS)
    assert abs(placed(f, "face", FPS)[:2, 0] @ placed(f, "face", FPS)[:2, 1]) > .1


@pytest.mark.parametrize("move", MOVES)
def test_it_comes_while_the_whole_changes(move, pld_ir) -> None:
    x = Cast()
    f = film(pld_ir, x.s, TL.Parallel(MOVES[move](x.face, run_time=2), TL.Sequential(TL.Wait(1), R(x.mouth, x.smile))))
    goes_with(f, FPS)
    assert set(f.at(FPS - 1)) == {"head", "mouth"} and set(f.at(FPS)) == {"head", "smile"}
    # it starts as the outline it takes the place of, where the face has carried that by then
    ends = placed(f, "face", FPS) @ np.array([[-1., -1., 0., 1.], [1., -1., 0., 1.]]).T
    first = next(d for d in f.drawn(FPS) if d["entity"] == "smile")
    m = np.array(numbers(first["transform"]["m"])).reshape(3, 2).T
    drawn = np.array([[*numbers((q["x"], q["y"])), 1.] for q in first["geometry"]["value"]["points"]]) @ m.T
    assert min(np.abs(drawn - ends[:2, 0]).max(1)) < 1e-4 and min(np.abs(drawn - ends[:2, 1]).max(1)) < 1e-4


def test_a_face_that_follows_a_value_takes_it_along(pld_ir) -> None:
    x, t = Cast(), P.ValueTracker(0.)
    x.face.always.set_x(t.live.get_value())
    x.s.add(t)
    f = film(pld_ir, x.s, R(x.mouth, x.smile), t.animate.set_value(2.))
    goes_with(f, FPS)
    assert placed(f, "smile", -1)[0, 3] == pytest.approx(2.)


def test_nothing_changes_where_nothing_reaches_the_face(pld_ir) -> None:
    x = Cast()
    f = film(pld_ir, x.s, R(x.mouth, x.smile), x.smile.animate.shift(P.UP))
    assert not any(n["type_name"] == "Seat" for n in f._ask("dump", f.pkg)["composition"]["nodes"])


def test_it_leaves_and_comes_back_with_the_whole_and_the_part_it_took_over_does_not(pld_ir) -> None:
    x = Cast()
    third = P.Triangle(key="third")
    f = film(pld_ir, x.s, P.FadeOut(x.face), P.FadeIn(x.face), R(x.mouth, x.smile), P.FadeOut(x.face), P.FadeIn(x.face),
             R(x.mouth, third), x.face.animate.shift(P.UP), P.FadeOut(x.face))
    assert [sorted(f.at(k)) for k in (5, 15, 25, 35, 39, 45, 55)] == [
        ["head", "mouth"], ["head", "mouth"], ["head", "smile"], ["head", "smile"], ["head", "smile"], ["head", "smile"],
        ["head", "third"]]
    assert f.at(70)["third"] == (0., 1.) and f.at(-1) == {}


def test_the_part_comes_back_into_the_whole(pld_ir) -> None:
    x = Cast()
    f = film(pld_ir, x.s, R(x.mouth, x.smile), x.face.animate.shift(P.UP), R(x.smile, x.mouth), x.face.animate.shift(P.UP))
    assert f.at(-1) == {"head": (0., 2.), "mouth": (0., 2.)}


def test_named_beside_the_whole_it_is_reached_once(pld_ir) -> None:
    x = Cast()
    f = film(pld_ir, x.s, R(x.mouth, x.smile), x.face.animate.shift(P.UP), P.Group(x.face, x.smile).animate.shift(P.UP),
             x.smile.animate.shift(P.RIGHT))
    assert f.at(-1) == {"head": (0., 2.), "smile": (1., 2.)}


def test_a_colour_reaches_it_as_a_part(pld_ir) -> None:
    x = Cast()
    f = film(pld_ir, x.s, R(x.mouth, x.smile), x.face.animate.set_color("#ff0000"))
    colour = {d["entity"]: numbers(d["paint"]["value"]["color"].values()) for d in f.drawn(f.last) if d.get("stroke")}
    assert colour["smile"] == colour["head"] == [1., 0., 0., 1.]


def test_the_film_ends_with_both_taken_off(pld_ir) -> None:
    x = Cast()
    x.s.play(R(x.mouth, x.smile))
    x.s.play(P.FadeOut(x.face), P.FadeOut(x.smile))
    x.s.wait(.5)
    assert Film(pld_ir, x.s).at(-1) == {}
    x = Cast()
    x.s.play(R(x.mouth, x.smile))
    x.s.clear()
    x.s.wait(.5)
    assert Film(pld_ir, x.s).at(-1) == {}


# -- what a line gives it, and takes out of it ---------------------------------------------------------
def on(pld_ir, s, *items) -> Film:
    for item in items:
        s.play(item)
    s.wait(1)
    return Film(pld_ir, s)


@pytest.mark.parametrize("firsts", [[], ["turns", "shrinks", "moves"], ["is stretched"]], ids=" then ".join)
def test_what_a_line_gives_the_whole_goes_with_it_from_where_it_was_made(firsts, pld_ir) -> None:
    x = Cast()
    for k in firsts:
        x.s.play(MOVES[k](x.face))
    x.face.add(x.smile)
    f = on(pld_ir, x.s, P.Rotate(x.face, 1.), x.face.animate.scale(1.5))
    came = FPS * len(firsts)
    np.testing.assert_allclose(placed(f, "smile", came), np.eye(4), atol=1e-6)  # as it was made, whatever the face went through
    goes_with(f, came)
    assert set(f.at(came - 1)) == {"head", "mouth"} or not came
    assert set(f.at(came)) == set(f.at(-1)) == {"head", "mouth", "smile"}


def test_what_joins_a_whole_that_is_not_shown_comes_on_with_it(pld_ir) -> None:
    x = Cast(shown=False)
    x.s.wait(1)
    x.face.add(x.smile)
    f = on(pld_ir, x.s, P.FadeIn(x.face), P.FadeOut(x.face))
    assert f.at(FPS) == {} == f.at(-1) and set(f.at(2 * FPS)) == {"head", "mouth", "smile"}


def test_what_leaves_the_whole_is_off_and_the_whole_goes_on_without_it(pld_ir) -> None:
    x = Cast()
    x.s.play(R(x.mouth, x.smile))
    x.face.remove(x.mouth)  # the smile stands for it
    f = on(pld_ir, x.s, x.face.animate.shift(P.UP))
    assert set(f.at(FPS - 1)) == {"head", "smile"} and f.at(-1) == {"head": (0., 1.)}


def test_the_whole_turns_about_the_middle_of_what_is_in_it_now(pld_ir) -> None:
    x = Cast()
    x.face.remove(x.mouth)
    x.s.wait(1)
    x.face.add(x.smile.shift(6 * P.RIGHT))  # the box of the two: from -2 to 7.5 or so
    middle = x.face.get_center()
    f = on(pld_ir, x.s, P.Rotate(x.face, np.pi))
    np.testing.assert_allclose(f.at(-1)["head"], 2 * middle[:2], atol=1e-6)
    assert middle[0] == pytest.approx(2.75)


def test_what_goes_by_the_box_of_the_whole_goes_by_what_joined_it_and_left_it(pld_ir) -> None:
    x, dot = Cast(), P.Square(key="dot", side_length=.2)
    dot.always.next_to(x.face, P.RIGHT, buff=0)
    x.s.add(dot)
    x.s.wait(1)
    x.face.add(x.smile.shift(3 * P.RIGHT))
    x.s.wait(1)
    x.face.remove(x.smile)
    f = on(pld_ir, x.s)
    assert [f.at(k)["dot"][0] for k in (FPS - 1, 2 * FPS - 1, -1)] == pytest.approx([2., 4.5, 2.])


def test_a_line_that_moves_the_whole_beside_what_joins_it_comes_in_the_order_of_the_lines(pld_ir) -> None:
    x = Cast()
    x.s.play(P.Rotate(x.face, 1.))
    x.face.shift(P.UP)
    x.face.add(x.smile)
    x.face.shift(P.UP)
    f = on(pld_ir, x.s)
    assert f.at(-1)["head"] == (0., 2.) and f.at(-1)["smile"] == (0., 1.)


def test_what_the_film_showed_before_that_cannot_go_with_the_face(pld_ir) -> None:
    def build(*after):
        x = Cast()
        return film(pld_ir, x.s, P.FadeIn(x.smile), R(x.mouth, x.smile), *(f(x) for f in after))

    with pytest.raises(DiagnosticError, match=r"can't go with it: the film showed it before that, by itself.*y\.copy\(\)") as e:
        build(lambda x: x.face.animate.shift(P.UP))
    assert e.value.code == "MANIM_FORM_UNSUPPORTED"
    assert build(lambda x: x.smile.animate.shift(P.UP)).at(-1) == {"head": (0., 0.), "smile": (0., 1.)}
    together = build(lambda x: TL.Parallel(x.face.animate.shift(P.UP), x.smile.animate.shift(P.UP)))
    assert together.at(-1) == {"head": (0., 1.), "smile": (0., 1.)}


def test_a_face_that_has_no_size_is_refused(pld_ir) -> None:
    x = Cast()
    with pytest.raises(DiagnosticError, match="has no size then"):
        film(pld_ir, x.s, x.face.animate.scale(0), R(x.mouth, x.smile), x.face.animate.shift(P.UP))


def test_a_face_that_a_value_turns_out_of_the_picture_is_refused(pld_ir) -> None:
    x = Cast()
    with pytest.raises(DiagnosticError, match="turned out of the plane of the picture by a value"):
        film(pld_ir, x.s, TL.Parallel(P.Rotate(x.face, 1., axis=P.UP, run_time=2),
                                      TL.Sequential(TL.Wait(1), R(x.mouth, x.smile))))


@pytest.mark.parametrize("change", [P.FadeTransform, P.TransformMatchingShapes])
def test_a_change_that_draws_copies_brings_it_into_the_whole(change, pld_ir) -> None:
    x = Cast()
    f = film(pld_ir, x.s, change(x.mouth, x.smile), x.face.animate.shift(P.UP))
    assert f.at(-1) == {"head": (0., 1.), "smile": (0., 1.)}


# -- an equation ------------------------------------------------------------------------------------------
THEN = {
    "moves": lambda m: m.animate.shift(P.UP), "grows": lambda m: m.animate.scale(1.5), "turns": lambda m: P.Rotate(m, .6),
    "goes to": lambda m: m.animate.to_edge(P.LEFT), "is coloured": lambda m: m.animate.set_color(P.RED),
    "fades": lambda m: P.FadeOut(m), "fades away": lambda m: P.FadeOut(m, shift=P.UP, scale=.5),
    "lagged": lambda m: P.FadeOut(m, lag_ratio=.3), "Indicate": lambda m: P.Indicate(m), "Unwrite": lambda m: P.Unwrite(m),
    "Circumscribe": lambda m: P.Circumscribe(m), "becomes": lambda m: R(m, P.MathTex("d", "-", "c")),
    "matched": lambda m: P.TransformMatchingShapes(m, P.MathTex("b", "-", "c").shift(P.UP))}


@needs_daemon
@pytest.mark.parametrize("then", THEN)
def test_an_equation_and_its_new_part_are_acted_on_as_its_parts_one_by_one(then, pld_ir, tmp_path, measured) -> None:  # noqa: F811
    films = Films(tmp_path, pld_ir.exe)

    def film(named: bool):
        eq, b = P.MathTex("a", "+", "c"), P.MathTex("b" if then == "lagged" else "b^2")  # a lag goes over letters
        eq.scale(1.4).shift(P.LEFT)
        b.move_to(eq[0])
        whole = eq if named else P.VGroup(b, eq[1], eq[2])
        return films(P.Sequential(R(eq[0], b), THEN[then](whole)), eq)

    same_picture(film(True), film(False))


def test_an_equation_goes_with_all_that_is_on_the_scene() -> None:
    with using_measure_provider(FakeStructures()):
        for goes in (lambda s, eq: s.remove(eq), lambda s, eq: s.clear()):
            eq = P.MathTex("a", "+", "c")
            s = TL.Scene(fps=FPS)
            s.add(eq)
            s.play(R(eq[0], P.MathTex("b")))
            goes(s, eq)
            s.wait(.5)
            s.to_wire()
