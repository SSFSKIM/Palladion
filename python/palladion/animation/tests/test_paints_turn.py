"""A gradient and a picture turn with the shape they lie on: an edit before the timeline takes them where a play that makes the
same edit does."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.test_tilted_by_numbers import keyed
from palladion.mobject.tests.test_figures_as_classes import evaluated
from palladion.tex.tests.conftest import PldIr

RIGHT, UP, OUT = np.eye(3)
G = P.LinearGradient(P.RED, P.BLUE)


def picture(**kw):
    return P.ImagePaint(np.full((4, 8, 4), 200, np.uint8), **kw)


def lies(ev, node, frame, part="fill") -> np.ndarray:
    """Where the corners of what the paint of `node` counts in, (0, 0) to (1, 1), are seen."""
    use, W = getattr(node, f"{part}_paint"), np.reshape([float.fromhex(v) for v in ev.node(node.key, frame)["world"]], (4, 4)).T
    a, b, c, d, e, f = use.placed(node) or (1, 0, 0, 1, 0, 0)
    p = np.array([(a * x + c * y + e, b * x + d * y + f) for x, y in ((0, 0), (1, 0), (0, 1), (1, 1))])
    if use.unit == "box":
        own = np.linalg.solve(W[:2, :2], (ev.points(node.key, frame)[:, :2] - W[:2, 3]).T).T
        size = np.ptp(own, axis=0)
        size = np.where(size < 1e-9 * size.max(), size.max(), size)
        p = (own.min(0) + own.max(0)) / 2 + (p - .5) * size
    return p @ W[:2, :2].T + W[:2, 3]


def seen(tmp_path, pld_ir, x, *plays, part="fill"):
    """Where its paint lies at the first frame, and once `plays` are over."""
    s = P.Scene(fps=10)
    s.add(x)
    s.wait(.1)
    for item in plays:
        s.play(item(x), run_time=.2)
    s.wait(.1)
    (at := tmp_path / f"{len(list(tmp_path.iterdir()))}").mkdir()
    ev = evaluated(PldIr(pld_ir, at), s)
    return [lies(ev, m.node, f, part) for f in (0, len(ev.frames) - 1) for m in x.get_family() if getattr(m.node, f"{part}_paint", None) is not None]


def chain(edits):
    """The edits as a play each: an animation of `x` for each of them."""
    return [lambda x, e=e: e(x.animate) for e in edits]


EDITS = {
    "a turn": [lambda x: x.rotate(.5)],
    "about a point": [lambda x: x.rotate(2., about_point=(1, 1, 0))],
    "a quarter": [lambda x: x.rotate(P.PI / 2)],
    "a turn and back": [lambda x: x.rotate(.5), lambda x: x.rotate(-.5)],
    "a turn and a size": [lambda x: x.rotate(.5), lambda x: x.scale(2)],
    "a turn and a stretch": [lambda x: x.rotate(.5), lambda x: x.stretch(2, 0)],
    "a stretch and a turn": [lambda x: x.stretch(2, 0), lambda x: x.rotate(.5), lambda x: x.stretch(.5, 1)],
    "a flip": [lambda x: x.flip()],
    "a flip about a slope": [lambda x: x.flip(RIGHT + 2 * UP)],
    "a matrix": [lambda x: x.apply_matrix([[1, .5], [-.2, 1]])],
    "a tilt": [lambda x: x.rotate(1., axis=RIGHT)],
    "a tilt between": [lambda x: x.rotate(1., axis=RIGHT + UP)],
    "a turn, a tilt and a turn": [lambda x: x.rotate(.5), lambda x: x.rotate(1., axis=UP), lambda x: x.rotate(.7)],
}
KINDS = {
    "a square": lambda paint: P.Square(1.1, fill_color=paint, fill_opacity=1).shift((1, .5, 0)),
    "a rectangle": lambda paint: P.Rectangle(width=2, height=1, fill_color=paint, fill_opacity=1).shift((1, .5, 0)),
    "a group": lambda paint: P.VGroup(P.Square(1.1), P.Triangle().shift(2 * RIGHT)).set_fill(paint, 1),
    "a layer": lambda paint: P.Layer(P.Square(1.1), P.Triangle().shift(2 * RIGHT)).set_fill(paint, 1),
}


@pytest.mark.parametrize("edits", list(EDITS))
@pytest.mark.parametrize("kind", list(KINDS))
@pytest.mark.parametrize("paint", [G, picture()], ids=["a gradient", "a picture"])
def test_an_edit_before_the_timeline_takes_it_where_a_play_does(tmp_path, pld_ir, kind, edits, paint) -> None:
    x, y = keyed(KINDS[kind](paint)), keyed(KINDS[kind](paint))
    for e in EDITS[edits]:
        e(y)
    *_, want = np.split(np.array(seen(tmp_path, pld_ir, x, *chain(EDITS[edits]))), 2)
    got, still = np.split(np.array(seen(tmp_path, pld_ir, y)), 2)
    np.testing.assert_allclose(got, want, atol=1e-5)
    np.testing.assert_allclose(still, want, atol=1e-5)


def test_a_number_and_a_value_turn_it_alike(tmp_path, pld_ir) -> None:
    for paint in (G, picture(), picture(width=.4)):
        by = [keyed(P.Rectangle(width=2, height=1, fill_color=paint, fill_opacity=1)).rotate(angle)
              for angle in (30 * P.DEGREES, P.ValueTracker(30 * P.DEGREES).value)]
        np.testing.assert_allclose(*(seen(tmp_path, pld_ir, x) for x in by), atol=1e-6)


@pytest.mark.parametrize("tilt", [None, RIGHT, RIGHT + UP], ids=["in the picture", "tilted", "tilted between"])
@pytest.mark.parametrize("paint", [G, picture(), picture(width=.4)], ids=["a gradient", "a picture", "a picture with a size"])
def test_a_shape_that_is_painted_after_its_turn_has_it_upright(tmp_path, pld_ir, paint, tilt) -> None:
    x = keyed(P.Square(1.1, fill_color=paint, fill_opacity=1).rotate(.5))
    if tilt is not None:
        x.rotate(1., axis=tilt)
    y, z = (keyed(P.VMobject(fill_color=paint, fill_opacity=1).set_points(x.points)) for _ in range(2))
    x.set_fill(paint)
    anew = x.copy().set_points_as_corners([P.LEFT, P.RIGHT, P.UP, P.LEFT])
    assert anew.node.fill_paint.placed(anew.node) == P.VMobject(fill_color=paint, fill_opacity=1).set_points(
        anew.points).node.fill_paint.placed(anew.node)
    want, *_ = np.split(np.array(seen(tmp_path, pld_ir, y)), 2)
    got, turned = np.split(np.array(seen(tmp_path, pld_ir, x, lambda x: x.animate.rotate(.7, axis=UP))), 2)
    np.testing.assert_allclose(got, want, atol=1e-5)
    np.testing.assert_allclose(turned, np.split(np.array(seen(tmp_path, pld_ir, z.rotate(.7, axis=UP))), 2)[0], atol=1e-5)


def test_a_picture_with_a_size_has_it_when_it_is_given_and_goes_with_its_shape(tmp_path, pld_ir) -> None:
    for held in (False, True):
        for given in (False, True):  # it is given once the shape is as large as it gets before the timeline
            x = P.Square(1.1, fill_color=picture(width=.4), fill_opacity=1).rotate(.5).scale(3)
            x = keyed(P.Layer(x).rotate(.7).scale(.3) if held else x)
            if given:
                x.set_fill(picture(width=.4))
            first, last = seen(tmp_path, pld_ir, x, lambda x: x.animate.scale(2))
            turn, unit = (.7 * held, 1.) if given else (.5 + .7 * held, .9 if held else 3.)  # a layer keeps its own way up
            side = unit * np.array([np.cos(turn), np.sin(turn)])
            np.testing.assert_allclose((first[1] - first[0], first[2] - first[0]), (side, (-side[1], side[0])), atol=1e-6)
            np.testing.assert_allclose(last[1] - last[0], 2 * side, atol=1e-6)


def test_what_stays_upright() -> None:
    """A list of colours, which has a direction of its own that a turn turns; and what a shape is made with, however it is made."""
    x = P.Square(1.1, color=[P.RED, P.BLUE], fill_opacity=1).rotate(P.PI / 2)
    assert x.node.fill_paint.place is None and np.allclose(x.sheen_direction, (-1, -1, 0))
    brace = P.Brace(P.Square(), P.LEFT, color=G)
    axis = P.NumberLine((0, 2), rotation=P.PI / 2, color=G)
    arrow = P.Arrow(P.ORIGIN, P.UR, color=G)
    bent, corner = P.CurvedArrow(P.ORIGIN, P.UR, color=G), P.Elbow(angle=1., color=G)
    for x in (brace, axis, corner, *arrow.get_family(), *bent.get_family()):
        for use in (x.node.fill_paint, x.node.stroke_paint):
            assert use is None or use.place is None
    arrow.rotate(1.)
    assert all(m.node.stroke_paint.place is not None for m in arrow.get_family())
    assert P.Square(fill_color=G).rotate(1.).rotate(-1.).scale(2).stretch(2, 0).node.fill_paint.place is None


def test_a_paint_with_a_place_in_the_scene_goes_with_its_shape_from_there(tmp_path, pld_ir) -> None:
    x, y = (keyed(P.Square(1.1, fill_color=P.LinearGradient(P.RED, P.BLUE, start=P.LEFT, end=P.RIGHT), fill_opacity=1)) for _ in range(2))
    y.rotate(1.)
    np.testing.assert_allclose(y.node.fill_paint.placed(y.node), (np.cos(1), np.sin(1), -np.sin(1), np.cos(1), 0, 0), atol=1e-9)
    _, played = seen(tmp_path, pld_ir, x, lambda x: x.animate.rotate(1.))
    np.testing.assert_allclose(seen(tmp_path, pld_ir, y)[0], played, atol=1e-5)


def middle_of(paint) -> list:
    return [c.hex for c in (s.color for s in paint.stops)]


def test_a_shape_that_fades_keeps_the_way_its_gradient_lies() -> None:
    x = P.Rectangle(width=2, height=1, fill_color=G, stroke_color=G, fill_opacity=1).rotate(1.)
    y = x.copy().fade_to(P.BLACK, .5)
    assert middle_of(y.get_fill_color()) != middle_of(G)
    for part in ("fill_paint", "stroke_paint"):
        one, other = (getattr(m.node, part).placed(m.node) for m in (x, y))
        assert one == other


def shade(node, part="fill", at=None) -> np.ndarray:
    """How far along its colours a linear gradient of `node` is at two points of its own coordinates and one more."""
    use = getattr(node, f"{part}_paint")
    a, b, c, d, e, f = use.placed(node) or (1, 0, 0, 1, 0, 0)
    own = np.reshape(node.points, (-1, 2))
    points = own[:3] if at is None else at
    unit = (points - own.min(0)) / np.ptp(own, axis=0)
    unit = np.linalg.solve(np.array([[a, c], [b, d]]), (unit - (e, f)).T).T
    s, t = np.array(use.node.start[:2]), np.array(use.node.end[:2])
    return (unit - s) @ (t - s) / ((t - s) @ (t - s))


@pytest.mark.parametrize("edit", [lambda x: x.rotate(.5), lambda x: x.rotate(.5).stretch(2, 0), lambda x: x.flip()])
def test_a_turned_shape_that_turns_into_another_begins_as_it_was(edit) -> None:
    from palladion.paint.node import _as_seen, read

    x = P.Rectangle(width=2, height=1, fill_color=P.LinearGradient(P.RED, P.BLUE, direction=P.UR), fill_opacity=1)
    edit(x)
    upright = P.VMobject(fill_color=_as_seen(x.node, "fill", read(x.node, "fill")), fill_opacity=1).set_points(x.points)
    assert upright.node.fill_paint.place is None
    np.testing.assert_allclose(shade(upright.node), shade(x.node), atol=1e-9)


@pytest.mark.parametrize("play, start, end", [
    (lambda x: x.animate.flip(), (1, 0), (0, 1)), (lambda x: x.animate.flip(RIGHT), (0, 1), (1, 0)),
    (lambda x: x.animate.stretch(-1, 0), (1, 0), (0, 1)), (lambda x: P.Rotate(x, P.PI / 2), (1, 0), (0, 1)),
    (lambda x: P.Rotate(x, P.PI), (1, 1), (0, 0))], ids=["a flip", "a flip upside down", "a mirror", "a quarter", "a half"])
def test_a_shape_that_a_play_turned_turns_into_another_from_how_it_lies(tmp_path, pld_ir, play, start, end) -> None:
    """And ends as the other one lies, though its node stays turned."""
    s, x = P.Scene(fps=10), P.Square(fill_color=P.LinearGradient(P.RED, P.BLUE, direction=P.UR), fill_opacity=1, key="x")
    s.add(x)
    s.play(play(x), run_time=.2)
    s.play(P.Transform(x, P.Triangle(fill_color=G, fill_opacity=1)), run_time=.2)
    s.wait(.1)
    ev = evaluated(PldIr(pld_ir, tmp_path), s)
    drawn = next(i for i, n in enumerate(ev.nodes) if n.get("key") == "x")
    paint = next(str(n["id"]) for n in ev.nodes if n["parent"] == drawn)
    for frame, ends in ((2, (start, end)), (4, ((.5, 1), (.5, 0)))):
        have = np.array([[float.fromhex(v) for v in ev.frames[frame][paint]["properties"][k]][:2] for k in ("gradient_from", "gradient_to")])
        W = np.reshape([float.fromhex(v) for v in ev.node("x", frame)["world"]], (4, 4)).T
        seen = ev.points("x", frame)[:, :2]
        own = np.linalg.solve(W[:2, :2], (seen - W[:2, 3]).T).T
        at = (own.min(0) + have * np.ptp(own, axis=0)) @ W[:2, :2].T + W[:2, 3]
        np.testing.assert_allclose((at - seen.min(0)) / np.ptp(seen, axis=0), ends, atol=1e-6)


# -- on points that follow values -------------------------------------------------------------------
def followed(at=0., **kw):
    """Three corners, one of them where a value has it."""
    v = P.ValueTracker(at)
    x = P.VMobject(fill_color=G, fill_opacity=1, **kw).set_points_as_corners([(0, 0, 0), (2, 0, 0), (v.value, 1, 0), (0, 0, 0)])
    return v, x


AT = {"about_point": (1, 0, 0)}  # where its middle is goes by the value too
FOLLOWED = {
    "a turn": [lambda x: x.rotate(.5, **AT)],
    "a turn and a size": [lambda x: x.rotate(.5, **AT), lambda x: x.scale(2, **AT), lambda x: x.shift(UP)],
    "a turn and a stretch": [lambda x: x.rotate(.5, **AT), lambda x: x.stretch(2, 0, **AT), lambda x: x.rotate(.5, **AT)],
    "a flip": [lambda x: x.flip(**AT)],
    "a turn and back": [lambda x: x.rotate(.5, **AT), lambda x: x.rotate(-.5, **AT)],
    "a tilt": [lambda x: x.rotate(1., axis=RIGHT, **AT)],
}


@pytest.mark.parametrize("edits", list(FOLLOWED))
def test_it_turns_on_points_that_follow_a_value(tmp_path, pld_ir, edits) -> None:
    (v, x), (w, y) = followed(), followed()
    keyed(x), keyed(y)
    for e in FOLLOWED[edits]:
        e(y)
    want = np.split(np.array(seen(tmp_path, pld_ir, x, *chain(FOLLOWED[edits]), lambda x: v.animate.set_value(3.))), 2)[1]
    got = np.split(np.array(seen(tmp_path, pld_ir, y, lambda y: w.animate.set_value(3.))), 2)[1]
    np.testing.assert_allclose(got, want, atol=1e-5)


def test_a_paint_on_points_that_follow_a_value_lies_anew_after_a_turn(tmp_path, pld_ir) -> None:
    (_, x), (w, y) = followed(3.), followed(3.)
    keyed(x).rotate(.5, **AT).set_fill(G)
    keyed(y).rotate(.5, **AT)
    y = keyed(P.VMobject(fill_color=G, fill_opacity=1).set_points(y.points))
    np.testing.assert_allclose(seen(tmp_path, pld_ir, x), seen(tmp_path, pld_ir, y), atol=1e-6)
    _, tilted = followed()
    with pytest.raises(NotImplementedError, match="turn it by a value"):
        P.Scene().add(tilted.rotate(1., axis=RIGHT + UP)).to_wire()
    _, plain = followed()
    P.Scene().add(plain.rotate(1., axis=RIGHT + UP).set_fill(G)).to_wire()
