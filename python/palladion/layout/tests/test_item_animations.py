"""Animations of the items of `Flex` and `Grid`, read from built packages.

`Drawn` gives the points each shape draws at a frame; what they should be is worked out here
from the points of the first frame. For the rest of the vocabulary, and for type, the film of
an item is compared with the film of the same objects standing at the same places in a group.
"""

import contextlib
import io
import json
import math
import re
import warnings

import numpy as np
import pytest

import palladion as P
from palladion import runner
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.film_check import Film
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.rate import linear, smooth, there_and_back
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.timeline.owners import OwnerRefused

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]
LAST = 10


def shape(key="it"):
    return P.Polygon((0, 0, 0), (1.2, 0, 0), (.4, .7, 0), key=key)


def others():
    return P.Square(.5, key="a"), P.Rectangle(width=1.4, height=.3, key="b")


def row(it):
    a, b = others()
    return P.Flex(a, it, b, gap=.3).shift((.4, -.5, 0))


def column(it):
    a, b = others()
    return P.Flex(a, it, b, direction="column", align="center", gap=.2)


def grid(it):
    a, b = others()
    return P.Grid(a, it, b, columns=2, column_gap=.4, row_gap=.3).shift(P.LEFT)


def nested(it):
    a, b = others()
    return P.Flex(a, P.Flex(it, b, direction="column", gap=.1), gap=.3).shift(P.UP)


def turned_and_small(it):
    return row(it).scale(.6, about_point=P.ORIGIN).rotate(.7, about_point=P.ORIGIN)


HOLDERS = [row, column, grid, nested, turned_and_small]


def play(box, act, pld_ir, tmp_path, *, before=.2):  # noqa: F811
    s = P.Scene(fps=LAST)
    s.add(box)
    s.timeline = P.Sequential(P.Wait(before), act, P.Wait(.2)) if before else act
    return _run(s, tmp_path, pld_ir)


def middle(points):
    return (points.min(axis=0) + points.max(axis=0)) / 2


def spun(points, centre, angle=0., size=1.):
    c, s = math.cos(angle), math.sin(angle)
    return (points - centre) @ np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]).T * size + centre


@pytest.mark.parametrize("holder", HOLDERS)
@pytest.mark.parametrize("ready", ["plain", "moved", "sized and turned"])
def test_a_size_and_a_turn_are_about_the_items_own_centre(holder, ready, pld_ir, tmp_path) -> None:  # noqa: F811
    it = shape()
    if ready == "sized and turned":
        it.scale(1.3).rotate(.4)
    box = holder(it)
    if ready == "moved":
        it.shift((.2, .1, 0))
    ev = play(box, P.Succession(it.animate(rate_func=linear).scale(1.5), it.animate(rate_func=linear).rotate(1.2)),
              pld_ir, tmp_path)
    start = ev.points("it", 0)
    centre = middle(start)
    for k in (1, 4, 7, LAST):
        np.testing.assert_allclose(ev.points("it", 2 + k), spun(start, centre, size=1 + .5 * k / LAST), atol=1e-6)
    grown = spun(start, centre, size=1.5)
    for k in (3, 6, LAST):
        np.testing.assert_allclose(ev.points("it", 2 + LAST + k), spun(grown, middle(grown), 1.2 * k / LAST), atol=1e-6)
    for other in "ab":  # nothing else moves to make room
        np.testing.assert_allclose(ev.points(other, 2 + LAST), ev.points(other, 0), atol=1e-9)


@pytest.mark.parametrize("holder", HOLDERS)
def test_a_given_point_and_an_edge_are_held(holder, pld_ir, tmp_path) -> None:  # noqa: F811
    it = shape()
    box, pivot = holder(it), np.array([1., 2., 0.])
    ev = play(box, P.Succession(it.animate(rate_func=linear).rotate(.9, about_point=pivot),
                                it.animate(rate_func=linear).scale(.5, about_edge=P.LEFT)), pld_ir, tmp_path)
    start = ev.points("it", 0)
    for k in (2, 5, LAST):
        np.testing.assert_allclose(ev.points("it", 2 + k), spun(start, pivot, .9 * k / LAST), atol=1e-6)
    at = ev.points("it", 2 + LAST)
    edge = np.array([at[:, 0].min(), middle(at)[1], 0])
    for k in (4, LAST):
        np.testing.assert_allclose(ev.points("it", 2 + LAST + k), spun(at, edge, size=1 - .5 * k / LAST), atol=1e-6)


@pytest.mark.parametrize("holder", [row, column, grid, nested])
def test_a_stretch_is_along_the_scenes_axes(holder, pld_ir, tmp_path) -> None:  # noqa: F811
    it = shape()
    ev = play(holder(it), it.animate(rate_func=linear).stretch(2, 0), pld_ir, tmp_path)
    start = ev.points("it", 0)
    for k in (3, LAST):
        want = start.copy()
        want[:, 0] = middle(start)[0] + (1 + k / LAST) * (start[:, 0] - middle(start)[0])
        np.testing.assert_allclose(ev.points("it", 2 + k), want, atol=1e-6)


@pytest.mark.parametrize("holder", HOLDERS)
@pytest.mark.parametrize("act, size", [
    (lambda it: P.Indicate(it, scale_factor=1.4), lambda t: 1 + .4 * there_and_back(t)),
    (lambda it: P.GrowFromCenter(it), smooth),
    (lambda it: P.FadeIn(it, scale=.3), lambda t: .3 + .7 * smooth(t)),
    (lambda it: P.ScaleInPlace(it, 2), lambda t: 1 + smooth(t))], ids=["Indicate", "Grow", "FadeIn", "ScaleInPlace"])
def test_the_named_animations_keep_the_centre(holder, act, size, pld_ir, tmp_path) -> None:  # noqa: F811
    it = shape()
    still = play(holder(it), P.Wait(.1), pld_ir, tmp_path / "still").points("it", 0)
    it = shape()
    ev = play(holder(it), act(it), pld_ir, tmp_path)
    for k in (2, 5, 8, LAST):
        want = spun(still, middle(still), size=float(size(k / LAST)))
        np.testing.assert_allclose(ev.points("it", 2 + k), want, atol=1e-6)


def test_an_item_that_turns_while_its_container_moves_is_carried(pld_ir, tmp_path) -> None:  # noqa: F811
    it = shape()
    box = row(it)
    ev = play(box, P.Parallel(it.animate(rate_func=linear).rotate(1.), box.animate(rate_func=linear).shift(2 * P.UP)),
              pld_ir, tmp_path)
    start = ev.points("it", 0)
    for k in (4, LAST):
        want = spun(start, middle(start), k / LAST) + 2 * k / LAST * P.UP
        np.testing.assert_allclose(ev.points("it", 2 + k), want, atol=1e-6)


def test_an_item_grows_while_a_pose_takes_it_to_another_slot(pld_ir, tmp_path) -> None:  # noqa: F811
    it = shape()
    box = row(it)
    ev = play(box, P.Parallel(it.animate(rate_func=linear).scale(2), box.animate(rate_func=linear).layout(gap=1.)),
              pld_ir, tmp_path)
    size = np.ptp(ev.points("it", 0), axis=0)
    slots = [middle(ev.points(k, f))[0] for f in (0, 2 + LAST) for k in ("a", "b")]
    np.testing.assert_allclose(np.ptp(ev.points("it", 2 + LAST), axis=0), 2 * size, atol=1e-6)
    # two gaps of .7 more, shared by the ends of a centred row
    np.testing.assert_allclose(slots[2] - slots[0], -.7, atol=1e-6)
    np.testing.assert_allclose(slots[3] - slots[1], .7, atol=1e-6)
    np.testing.assert_allclose(middle(ev.points("it", 2 + LAST)), middle(ev.points("it", 0)), atol=1e-6)


def test_an_items_line_is_put_on_new_ends(pld_ir, tmp_path) -> None:  # noqa: F811
    line = P.Line((0, 0, 0), (1, .4, 0), key="it")
    a, b = np.array([-1., 1., 0.]), np.array([2., 1.5, 0.])
    ev = play(turned_and_small(line), line.animate(rate_func=linear).put_start_and_end_on(a, b), pld_ir, tmp_path)
    first = ev.points("it", 0)[[0, -1]]
    for k in (3, 7, LAST):
        t = k / LAST
        np.testing.assert_allclose(ev.points("it", 2 + k)[[0, -1]], (1 - t) * first + t * np.array([a, b]), atol=1e-6)


@pytest.mark.parametrize("small", [1., .5])
def test_an_item_turns_over_about_an_axis_in_the_plane(small, pld_ir, tmp_path) -> None:  # noqa: F811
    it = shape()
    box = nested(it).scale(small, about_point=P.ORIGIN)
    ev = play(box, P.Rotate(it, P.PI, axis=P.UP, rate_func=linear), pld_ir, tmp_path)
    start = ev.points("it", 0)
    for k in (2, 5, LAST):
        want = start.copy()
        x = start[:, 0] - middle(start)[0]
        want[:, 0], want[:, 2] = middle(start)[0] + x * math.cos(P.PI * k / LAST), -x * math.sin(P.PI * k / LAST)
        np.testing.assert_allclose(ev.points("it", 2 + k), want, atol=1e-6)


def test_an_item_turned_over_in_a_container_that_has_turned_turns_in_the_scenes_directions(pld_ir, tmp_path) -> None:  # noqa: F811
    it = shape()
    box = row(it)
    ev = play(box, P.Sequential(box.animate.rotate(1.), P.Rotate(it, P.PI, axis=P.UP)), pld_ir, tmp_path)
    start, end = ev.points("it", 2 + LAST), ev.points("it", 2 + 2 * LAST)
    np.testing.assert_allclose(end, middle(start) + (start - middle(start)) * (-1, 1, -1), atol=1e-6)


def test_an_item_moves_along_an_arc(pld_ir, tmp_path) -> None:  # noqa: F811
    it = shape()
    ev = play(turned_and_small(it), it.animate(rate_func=linear, path_arc=P.PI).shift(2 * P.RIGHT), pld_ir, tmp_path)
    start = middle(ev.points("it", 0))
    np.testing.assert_allclose(middle(ev.points("it", 2 + LAST // 2)), start + P.RIGHT + P.DOWN, atol=1e-6)
    np.testing.assert_allclose(middle(ev.points("it", 2 + LAST)), start + 2 * P.RIGHT, atol=1e-6)


# -- type, and the rest of the vocabulary: against the same objects in a group --------------------

class Films:
    def __init__(self, tmp_path, pld_ir):  # noqa: F811
        self.dir, self.pld_ir, self.made = tmp_path, pld_ir, 0

    def __call__(self, act, *shown) -> Film:
        s = P.Scene(fps=8)
        s.add(*shown)
        s.timeline = P.Sequential(P.Wait(.25), act, P.Wait(.25))
        return self.of(s)

    def of(self, s) -> Film:
        self.made += 1
        out = self.dir / f"f{self.made}"
        with contextlib.redirect_stdout(io.StringIO()):
            code = runner.run(s, ["--build", "--out", str(out)], script=out / "film.py")
        assert code == runner.EXIT_OK, json.loads((out / "report.json").read_text())
        return Film.read(out / "film.pldn", pld_ir=self.pld_ir, jobs=1)


@pytest.fixture
def films(tmp_path, pld_ir, measured):  # noqa: F811
    return Films(tmp_path, pld_ir)


def drawn(film, frame) -> np.ndarray:
    return np.array([(*film.boxes[it.ink], it.alpha, it.line) for it in film.frames[frame].items]).reshape(-1, 6)


def same_picture(one: Film, two: Film, tol=2e-3) -> None:
    assert len(one.frames) == len(two.frames)
    for k in range(len(one.frames)):
        p, q = drawn(one, k), drawn(two, k)
        assert len(p) == len(q), f"frame {k}: {len(p)} outlines and {len(q)}"
        if len(p):
            far = np.abs(p[:, None] - q[None]).max(axis=-1)
            assert max(far.min(axis=0).max(), far.min(axis=1).max()) < tol, f"frame {k}"


THINGS = {
    "text": lambda: P.Text("a line", font_size=40),
    "equation": lambda: P.MathTex("a^2", "+b", "=c", font_size=48),
    "matrix": lambda: P.Matrix([[1, 2], [3, 4]]),
    "arrow": lambda: P.Arrow(P.LEFT, P.RIGHT, buff=0),
    "group": lambda: P.VGroup(P.Text("a line", font_size=40), P.VGroup(P.Square(.5), P.MathTex("x"))).arrange(P.DOWN),
}
ACTS = {
    "scale": lambda m, o: m.animate.scale(1.5),
    "turn and move": lambda m, o: m.animate.rotate(.6).shift(P.UP).set_color(P.RED),
    "a part": lambda m, o: P.Succession(m[1].animate.scale(1.6), P.Wiggle(m[1])),
    "beside another": lambda m, o: m.animate.scale(1.2).next_to(o, P.RIGHT),
    "Indicate": lambda m, o: P.Indicate(m),
    "Circumscribe": lambda m, o: P.Circumscribe(m),
    "Wiggle": lambda m, o: P.Wiggle(m),
    "GrowFromCenter": lambda m, o: P.GrowFromCenter(m),
    "GrowFromEdge": lambda m, o: P.GrowFromEdge(m, P.LEFT),
    "SpinInFromNothing": lambda m, o: P.SpinInFromNothing(m),
    "FadeIn": lambda m, o: P.FadeIn(m, scale=.3, shift=P.UP),
    "FadeOut": lambda m, o: P.FadeOut(m, scale=2, target_position=o),
    "Rotate": lambda m, o: P.Rotate(m, 1., about_point=(1, 1, 0)),
    "Rotate out of the plane": lambda m, o: P.Rotate(m, 2., axis=P.UP + P.RIGHT),
    "ShrinkToCenter": lambda m, o: P.ShrinkToCenter(m),
    "Write": lambda m, o: P.Write(m),
    "Transform": lambda m, o: P.Transform(m, m.copy().scale(1.4).shift(2 * P.UP)),
    "ReplacementTransform": lambda m, o: P.ReplacementTransform(m, m.copy().scale(1.4).shift(2 * P.UP)),
    "TransformFromCopy": lambda m, o: P.TransformFromCopy(m, m.copy().shift(2 * P.UP)),
    "FadeTransform": lambda m, o: P.FadeTransform(m, P.Circle(.5).shift(2 * P.UP)),
}
# An arrow's own `scale` keeps its tip, which these forms do not draw, in a container or out of it.
NOT_AN_ARROWS = {"scale", "turn and move", "a part", "beside another", "Wiggle", "FadeIn", "FadeOut", "ShrinkToCenter",
                 "Transform", "ReplacementTransform", "FadeTransform", "GrowFromEdge", "SpinInFromNothing"}


@pytest.mark.parametrize("name", ACTS)
@pytest.mark.parametrize("thing", THINGS)
def test_an_item_plays_as_the_same_object_in_a_group(name, thing, films) -> None:
    if thing == "arrow" and name in NOT_AN_ARROWS or thing == "matrix" and name == "a part":
        pytest.skip("not a form of this object")

    def cast():
        return P.Text("first", font_size=36), THINGS[thing](), P.Rectangle(width=1.5, height=.5)

    a, m, b = cast()
    stack = P.Flex(a, m, b, direction="column", gap=.3).shift((-1.5, .3, 0))
    at = [np.array(x.get_center(), dtype=float) for x in (a, m, b)]
    free = [x.move_to(p) for x, p in zip(cast(), at, strict=True)]
    same_picture(films(ACTS[name](m, b), stack), films(ACTS[name](free[1], free[2]), P.VGroup(*free)))


def test_a_stack_fades_into_another_piece_by_piece(films) -> None:
    def cast(up):
        return [P.Square(.5 + up / 4), P.Text("a line", font_size=30 + 10 * up)]

    stacks = [P.Flex(*cast(up), gap=.3).shift(2 * up * P.UP) for up in (0, 1)]
    groups = [P.VGroup(*[x.move_to(centre(m)) for x, m in zip(cast(up), stacks[up], strict=True)]) for up in (0, 1)]
    same_picture(films(P.FadeTransformPieces(*stacks), stacks[0]), films(P.FadeTransformPieces(*groups), groups[0]),
                 tol=.03)  # a stack's own box is of its lines, a group's of their ink


# -- copies ---------------------------------------------------------------------------------------

COPIED = {
    "arrow": lambda: P.Arrow((0, 0, 0), (1, .5, 0), buff=0),
    "text": lambda: P.Text("abc"), "equation": lambda: P.MathTex("a+b"), "number": lambda: P.DecimalNumber(2.5),
    "shape": lambda: P.Square(.5), "stack": lambda: P.Flex(P.Text("k")), "matrix": lambda: P.Matrix([[1, 2]]),
    "group": lambda: P.VGroup(P.Square(.3), P.Text("u"))}


def centre(mob):
    return np.array(mob.get_center(), dtype=float)


@pytest.mark.parametrize("make", COPIED.values(), ids=list(COPIED))
def test_a_copy_of_an_item_stands_on_it_and_joins_another_stack_in_its_slot(make) -> None:
    def stack(item):
        return P.Flex(P.Text("other"), item, direction="column", gap=.2)

    slot = centre(stack(make())[1])
    first = stack(make()).shift(3 * P.UP)
    copy = first[1].copy()
    np.testing.assert_allclose(centre(copy), centre(first[1]), atol=1e-6)
    np.testing.assert_allclose(centre(stack(copy)[1]), slot, atol=1e-6)

    placed = P.Area(1, 1, 5, 3).place(make())
    np.testing.assert_allclose(centre(placed.copy()), centre(placed), atol=1e-6)
    x, y, _ = centre(stack(placed.copy())[1])
    assert abs(y - slot[1]) < 1e-5 and abs(x) < 3  # a stack keeps the width the area gave it


def test_a_move_the_author_makes_is_still_an_offset_from_the_slot() -> None:
    slot = centre(P.Flex(P.Text("other"), P.Text("abc"), direction="column")[1])
    stack = P.Flex(P.Text("other"), P.Text("abc"), direction="column")
    copy = stack[1].shift(P.RIGHT).copy()
    np.testing.assert_allclose(centre(stack[1]), slot + P.RIGHT, atol=1e-6)
    np.testing.assert_allclose(centre(P.Flex(P.Text("other"), copy, direction="column")[1]), slot + P.RIGHT, atol=1e-6)


@pytest.mark.parametrize("make", COPIED.values(), ids=list(COPIED))
def test_a_shift_of_any_item_offsets_it_from_its_slot_and_a_copy_stands_there(make) -> None:
    stack = P.Flex(P.Text("other"), make(), direction="column").scale(.5, about_point=P.ORIGIN)
    item = stack[1]
    slot = centre(item)
    item.shift(P.RIGHT)
    np.testing.assert_allclose(centre(item), slot + P.RIGHT, atol=1e-6)
    item.move_to((2, 1, 0))
    np.testing.assert_allclose(centre(item), (2, 1, 0), atol=1e-6)
    np.testing.assert_allclose(centre(item.copy()), (2, 1, 0), atol=1e-6)


def test_a_copy_of_the_whole_stack_keeps_its_items_in_their_slots() -> None:
    import copy

    stack = P.Flex(P.Text("other"), P.Text("abc"), direction="column").shift(P.UP)
    for twin in (stack.copy(), copy.deepcopy((stack[1], stack))[1]):
        np.testing.assert_allclose(centre(twin[1]), centre(stack[1]), atol=1e-6)


# -- the letters of a text in a stack with a width -------------------------------------------------

SAID = "a caption long enough to need three lines of it, no fewer"


@pytest.mark.parametrize("more", [{}, {"align": "center"}, {"align": "stretch"}, {"direction": "row"}])
def test_letters_are_drawn_on_the_lines_the_stack_gives_them(more, films) -> None:
    def cast():
        text, other = P.Text(SAID, font_size=40), P.Text("under", font_size=30)
        return text, P.Flex(text, other, **{"direction": "column", "gap": .3, "width": 5., **more}).shift(P.LEFT)

    text, stack = cast()
    alone = films(P.Wait(1), stack)
    text, stack = cast()
    written = films(P.Write(text), stack)
    def edges(film):
        return drawn(film, -1)[:, :4]

    np.testing.assert_allclose([edges(written).min(0)[:2], edges(written).max(0)[2:]],
                               [edges(alone).min(0)[:2], edges(alone).max(0)[2:]], atol=2e-3)
    assert text.node.source == SAID  # the author's text is as it was


def test_two_texts_of_one_stack_are_written(films) -> None:
    first, second = P.Text(SAID, font_size=40), P.Text(SAID, font_size=30)
    stack = P.Flex(first, P.Flex(second, direction="column", width=4), direction="column", gap=.3, width=5.)
    film = films(P.Sequential(P.Write(first), P.Write(second)), stack)
    last = drawn(film, -1)[:, :4]
    still = drawn(films(P.Wait(1), stack.copy()), -1)[:, :4]
    np.testing.assert_allclose([last.min(0)[:2], last.max(0)[2:]], [still.min(0)[:2], still.max(0)[2:]], atol=2e-3)


def test_a_line_of_a_stack_in_an_area_is_a_morphs_target(films) -> None:
    source, target = P.Text("before").shift(2 * P.UP), P.Text(SAID, font_size=40, key="target")
    other = P.Text("under")
    stack = P.Area(-3, -3, 2, 1).place(P.Flex(target, other, direction="column", gap=.3))
    film = films(P.Sequential(P.ReplacementTransform(source, target), P.FadeIn(other), P.FadeOut(stack)), source)
    boxes = drawn(film, 11)[:, :4]
    assert len(film.frames[-1].items) == 0
    assert boxes[:, 0].min() > -3.01 and boxes[:, 2].max() < 2.01 and np.ptp(boxes[:, 1]) > 1


def test_letters_whose_lines_are_not_known_name_the_text_and_what_to_write(tmp_path) -> None:
    text = P.Text(SAID, font_size=40)
    text[3].shift(.1 * P.UP)
    s = P.Scene()
    s.add(P.Flex(text, width=5))
    s.timeline = P.Wait(1)
    with pytest.raises(P.DiagnosticError if hasattr(P, "DiagnosticError") else Exception,
                       match=r"Text 'a caption.*` of Flex sets its lines.*move that letter with `.animate`"):
        s.to_wire()
    assert text.node.parent.type_name == "Flex" and text.node.source == SAID


# -- an item replaced, and the stack after it ------------------------------------------------------

@pytest.mark.parametrize("morph", [P.Transform, P.ReplacementTransform, P.TransformMatchingTex])
def test_a_line_is_rewritten_and_the_stack_then_moves_and_fades_whole(morph, films) -> None:
    def cast():
        return P.MathTex("a+b", font_size=50), P.Text("under", font_size=36)

    def acts(line, new, whole):
        return P.Sequential(morph(line, new), whole.animate.shift(2 * P.RIGHT).scale(.5), P.FadeOut(whole))

    line, under = cast()
    stack = P.Flex(line, under, direction="column", gap=.3).shift((-1.5, .3, 0))
    at = [centre(line), centre(under)]
    group = P.VGroup(*[x.move_to(p) for x, p in zip(cast(), at, strict=True)])
    new = [P.MathTex("a+c", font_size=50).move_to(at[0]) for _ in range(2)]
    one, two = films(acts(line, new[0], stack), stack), films(acts(group[0], new[1], group), group)
    assert not one.frames[-1].items
    same_picture(one, two)


@pytest.mark.parametrize("morph", [P.Transform, P.ReplacementTransform])
def test_a_pose_after_an_items_morph_says_what_to_write(morph) -> None:
    it = shape()
    box = row(it)
    s = P.Scene(fps=8)
    s.add(box)
    s.timeline = P.Sequential(morph(it, P.Circle(.4)), box.animate.layout(gap=1))
    with pytest.raises((NotImplementedError, OwnerRefused), match=re.escape("`item.animate.shift(...)`")):
        s.to_wire()


def pair():
    """The same three objects at the same places, held by a stack and by a group."""
    def cast():
        text = P.Text("under", font_size=36)
        text[0]  # drawn letter by letter in both
        return P.MathTex("a+b", font_size=50, key="line"), text, P.Square(.5)

    stack = P.Flex(*cast(), direction="column", gap=.3).shift((-1.5, .3, 0))
    return stack, P.VGroup(*[x.move_to(centre(m)) for x, m in zip(cast(), stack, strict=True)])


def test_what_follows_a_stack_follows_the_new_shape_of_its_item(films) -> None:
    def film(whole):
        dot = P.Dot()
        dot.always.next_to(whole, P.RIGHT)
        wide = P.MathTex("a+b+c+d+e", font_size=50).move_to(centre(whole[0]))
        return films(P.Sequential(P.Transform(whole[0], wide), whole.animate.shift(P.UP)), whole, dot)

    same_picture(*[film(w) for w in pair()])


# -- a line of the script after a play -------------------------------------------------------------

READS = {
    "a size": lambda s, w: s.play(w[1].animate.scale(1.5)),
    "a turn": lambda s, w: s.play(P.Rotate(w[1], P.PI / 2)),
    "a part": lambda s, w: s.play(w[1][0].animate.shift(P.UP)),
    "the whole": lambda s, w: s.play(w.animate.scale(1.4)),
    "a neighbour's morph": lambda s, w: s.play(P.Transform(w[0], P.MathTex("a+c", font_size=60).move_to(w[0]))),
    "a neighbour replaced": lambda s, w: s.play(P.ReplacementTransform(w[0], P.MathTex("a-b").move_to(w[0]))),
    "both": lambda s, w: (s.play(w[2].animate.scale(2)), s.play(w.animate.shift(P.UP)), s.play(w[1].animate.scale(.5))),
}


@pytest.mark.parametrize("play", READS.values(), ids=list(READS))
def test_a_read_after_a_play_finds_the_item_where_it_is_drawn(play, tmp_path, pld_ir) -> None:  # noqa: F811
    found = []
    for k, whole in enumerate(pair()):
        s = P.Scene(fps=8)
        s.add(whole)
        play(s, whole)
        twin = whole[1].copy()
        s.play(P.FadeIn(P.Dot().next_to(whole[1], P.RIGHT)), P.FadeIn(twin.shift(2 * P.RIGHT)))
        out = tmp_path / str(k)
        with contextlib.redirect_stdout(io.StringIO()):
            assert runner.run(s, ["--build", "--out", str(out)], script=out / "film.py") == runner.EXIT_OK
        found.append(Film.read(out / "film.pldn", pld_ir=pld_ir, jobs=1))
    same_picture(*found)


# -- an object of several parts is one item --------------------------------------------------------

def test_an_arrow_is_one_item_with_its_tip(pld_ir, tmp_path) -> None:  # noqa: F811
    arrow = P.Arrow((0, 0, 0), (2, .5, 0), buff=0, key="it")
    free = [np.array(p) for p in (arrow.get_all_points(), arrow.tip.get_all_points())]
    arrow.tip.node.key = "tip"
    box = P.Flex(P.Square(.5, key="a"), arrow, direction="column", gap=.2)
    ev = play(box, P.Rotate(arrow, 1., rate_func=linear), pld_ir, tmp_path)
    line, tip = ev.points("it", 0), ev.points("tip", 0)
    np.testing.assert_allclose(tip[0] - line[0], free[1][0] - free[0][0], atol=1e-6)
    both = middle(np.vstack([line, tip]))
    np.testing.assert_allclose(ev.points("tip", 2 + LAST), spun(tip, both, 1.), atol=1e-5)


def test_a_moved_matrix_is_drawn_where_it_was_put(films) -> None:
    matrix = P.Matrix([[1, 2], [3, 4]])
    stack = P.Flex(P.Square(.5), matrix, gap=.3)
    matrix.move_to((3, 2, 0))
    boxes = drawn(films(P.Indicate(matrix), stack), 0)[1:, :4]
    np.testing.assert_allclose((boxes[:, :2].min(axis=0) + boxes[:, 2:].max(axis=0)) / 2, (3, 2), atol=2e-3)


@pytest.fixture(autouse=True)
def _quiet():
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        yield
