"""One thing goes along with another (`cup.attach_to(hand)`): what a line says of it, and what is refused. Where each then lies
is `test_attach_model`'s."""

import numpy as np
import pytest

import palladion as P
from palladion.animation import bake
from palladion.animation.attach import AttachRefused
from palladion.animation.tests.golden import Evaluated
from palladion.animation.tests.test_bake import baked
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline.presence import _subtree

UP, RIGHT = P.UP, P.RIGHT
SHAPE = np.array([[0., 0., 0.], [1., 0., 0.], [0., .6, 0.]])


def triangle(name, x, y):
    return P.Polygon(*(SHAPE + (x, y, 0.)), key=name)


@pytest.fixture
def stage():
    s = P.Scene(fps=10)
    hand, cup = triangle("hand", -2, 0), triangle("cup", -1, 1)
    s.add(hand, cup)
    return s, hand, cup


def middles(pld_ir, s, tmp_path, *names, bakes=False) -> list:
    """Where the middle of each lies at each frame."""
    if bakes:
        with bake.forced(s):
            baked(s)
            ev = Evaluated(pld_ir.exe, s, tmp_path)
    else:
        ev = Evaluated(pld_ir.exe, s, tmp_path)
    out = []
    for name in names:
        its = [ev.points(name, k)[:, :2] for k in range(len(ev.frames))]
        out.append(np.array([(p.min(0) + p.max(0)) / 2 for p in its]))
    return out


def test_it_goes_along_until_it_is_let_go_and_joins_nothing(stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    g = P.VGroup(cup)
    s.wait(.1)
    cup.attach_to(hand)
    s.play(hand.animate.shift(RIGHT), run_time=.2)
    cup.detach()
    s.play(hand.animate.shift(RIGHT), run_time=.2)
    assert [*g] == [cup] and cup not in hand.submobjects
    assert np.allclose(cup.get_center()[:2], [.5, 1.3])
    s.wait(.1)
    its, = middles(pld_ir, s, tmp_path, "cup")
    assert np.allclose(its[:, 0], [-.5, -.5, 0, .5, .5, .5, .5]) and np.allclose(its[:, 1], 1.3)


def test_it_goes_along_out_of_the_picture_as_well(stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    cup.attach_to(hand)
    s.wait(.1)
    s.play(hand.animate.rotate(1., axis=RIGHT), run_time=.2)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    turned = lambda p: np.array([p[0], .3 + (p[1] - .3) * np.cos(1.), (p[1] - .3) * np.sin(1.)])  # noqa: E731
    for p in SHAPE + (-1., 1., 0.):
        assert np.abs(ev.points("cup", 4) - turned(p)).max(1).min() < 1e-4


def test_the_order_of_what_is_drawn_stays(stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    over = triangle("over", 0, 0)
    s.add(over)
    s.wait(.1)
    hand.attach_to(over)
    s.play(over.animate.shift(UP), run_time=.2)
    s.wait(.1)
    s.to_wire()
    tops = [next(k for k, h in zip("hco", (hand, cup, over)) if h.node in _subtree(n)) for n in s.core.root.children]
    assert tops == ["h", "c", "o"]


def test_what_leaves_a_group_that_goes_along_goes_on_and_what_joins_it_stays(stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    a, b = triangle("a", 1, 1), triangle("b", 2, -1)
    g = P.VGroup(cup, a)
    s.add(g, b)
    s.wait(.1)
    g.attach_to(hand)
    g.remove(a)
    g.add(b)
    s.play(hand.animate.shift(UP), run_time=.2)
    s.wait(.1)
    assert [round(float(x.get_center()[1]), 3) for x in (cup, a, b)] == [2.3, 2.3, -.7]
    assert np.allclose([its[-1, 1] for its in middles(pld_ir, s, tmp_path, "cup", "a", "b")], [2.3, 2.3, -.7])


def test_a_copy_goes_along_with_nothing(stage) -> None:
    s, hand, cup = stage
    cup.attach_to(hand)
    other = cup.copy()
    s.add(other)
    s.wait(.1)
    hand.shift(UP)
    assert np.allclose([x.get_center()[1] for x in (cup, other)], [2.3, 1.3])


def test_with_what_an_updater_moves(stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    hand.add_updater(lambda m, dt: m.shift(RIGHT * dt))
    s.wait(.1)
    cup.attach_to(hand)
    s.wait(.3)
    with pytest.raises(DiagnosticError, match="goes along with .* which an updater moves"):
        cup.get_center()
    a, b = middles(pld_ir, s, tmp_path, "hand", "cup")
    assert np.allclose((b - a)[1:], (b - a)[1]) and np.allclose(b[-1] - b[1], [.3, 0])


def test_an_updater_goes_by_where_it_is_taken(stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    label = triangle("label", 3, 3)
    s.add(label)
    s.wait(.1)
    cup.attach_to(hand)
    label.add_updater(lambda m: m.next_to(cup, UP))
    s.play(hand.animate.shift(UP), run_time=.2)
    a, b = middles(pld_ir, s, tmp_path, "cup", "label")
    assert np.allclose((b - a)[2:], (b - a)[2])
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):  # a step in Python has numbers, and not that one
        middles(pld_ir, s, tmp_path, "cup", bakes=True)


def test_a_shadow_goes_with_it_and_falls_as_it_did(stage) -> None:
    s, hand, cup = stage
    cup.set_shadow(offset=(.2, -.1))
    s.wait(.1)
    cup.attach_to(hand)
    s.play(hand.animate.rotate(1.), run_time=.2)
    s.to_wire()  # and is drawn as one with it


# -- where the other changes its shape (each way of that is `test_attach_model`'s) -------------------------------------------
def fades(s, hand, new):
    s.play(P.FadeTransform(hand, new), run_time=.4)


def by_shapes(s, hand, new):
    s.play(P.TransformMatchingShapes(P.VGroup(hand), P.VGroup(new)), run_time=.4)


def along_an_arc(s, hand, new):
    s.play(P.ReplacementTransform(hand, new, path_arc=1.), run_time=.4)


@pytest.mark.parametrize("how", [fades, by_shapes, along_an_arc])
def test_it_goes_to_what_takes_the_place_of_the_other(how, stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    new = triangle("new", 1, 1)
    s.wait(.1)
    cup.attach_to(hand)
    how(s, hand, new)
    assert np.allclose(cup.get_center()[:2], [2.5, 2.3])
    s.play(new.animate.shift(UP), run_time=.1)
    s.wait(.1)
    its, = middles(pld_ir, s, tmp_path, "cup")
    half = np.array([1., 1.8]) + (np.array([.5, -1.5]) * np.tan(.25) if how is along_an_arc else 0.)
    assert np.allclose(its[[1, 3, 5, 6]], [[-.5, 1.3], half, [2.5, 2.3], [2.5, 3.3]], atol=1e-6)


def test_each_part_of_a_group_goes_there_by_itself(stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    foot = triangle("foot", -2, -2)
    g = P.VGroup(foot, hand)
    s.add(g)
    s.wait(.1)
    cup.attach_to(hand)
    s.play(P.Transform(g, P.VGroup(triangle("a", -2, -3), triangle("b", 1, 1)), lag_ratio=1., rate_func=P.linear), run_time=.4)
    s.wait(.1)
    its, = middles(pld_ir, s, tmp_path, "cup")
    assert np.allclose(its[1:6], [[-.5, 1.3]] * 3 + [[1., 1.8], [2.5, 2.3]], atol=1e-6)


def test_what_a_wave_bends_and_leaves_as_it_was(stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    s.wait(.1)
    cup.attach_to(hand)
    s.play(P.ApplyWave(hand), run_time=.2)
    its, = middles(pld_ir, s, tmp_path, "cup")
    assert np.allclose(its, its[0])


# -- what is refused ------------------------------------------------------------------------------------------------------
def follows(s, hand, cup):
    cup.always.next_to(hand, UP)
    cup.attach_to(hand)


def round_and_round(s, hand, cup):
    cup.attach_to(hand)
    s.wait(.1)
    cup.detach()
    hand.attach_to(cup)


def in_a_row(s, hand, cup):
    cup.attach_to(hand)
    s.play(P.VGroup(hand, cup).animate.arrange(RIGHT))


def item_of_a_layout(s, hand, cup):
    a, b = triangle("a", 0, 0), triangle("b", 0, 0)
    s.add(P.Flex(a, b))
    a.attach_to(hand)


def swap(s, hand, cup):
    cup.attach_to(hand)
    s.play(P.Swap(hand, cup))


def bent(s, hand, cup):
    cup.attach_to(hand)
    s.play(P.ApplyPointwiseFunction(lambda p: p * 2, hand))


def one_for_two(s, hand, cup):
    other = triangle("other", 0, -1)
    s.add(other)
    cup.attach_to(hand)
    s.play(P.ReplacementTransform(P.VGroup(cup, other), triangle("new", 2, 1)))


@pytest.mark.parametrize("what, why", [
    (follows, "it follows something else in this film"),
    (round_and_round, "only one can go along with the other"), (in_a_row, "each by a way of its own"), (swap, "each by a way of its own"),
    (item_of_a_layout, "its layout says where it is"), (bent, "a bend has no place, turn or size to go by"),
    (one_for_two, "goes along with .*, and of more that does not")],
    ids=lambda x: x.__name__ if callable(x) else "")
def test_what_the_build_refuses(what, why, stage) -> None:
    s, hand, cup = stage
    s.wait(.1)
    what(s, hand, cup)
    s.wait(.1)
    with pytest.raises(AttachRefused, match=why):
        s.to_wire()


def test_one_that_the_camera_moves_and_one_that_it_leaves() -> None:
    s = P.Scene(fps=10)
    hand, cup = triangle("hand", -2, 0), triangle("cup", -1, 1).fix_in_frame()
    s.add(hand, cup)
    s.wait(.1)
    cup.attach_to(hand)
    s.wait(.1)
    with pytest.raises(AttachRefused, match="each stands before the camera by itself"):
        s.to_wire()


def test_an_updater_moves_it_on(pld_ir, tmp_path) -> None:
    s, hand, cup = P.Scene(fps=10), triangle("hand", -2, 0), P.Square(key="cup")  # whose middle a turn leaves
    s.add(hand, cup)
    cup.attach_to(hand)
    s.wait(.1)
    cup.add_updater(lambda m, dt: m.shift(RIGHT * dt).rotate(dt))
    s.play(hand.animate.shift(UP), run_time=.2)
    s.wait(.1)
    its, = middles(pld_ir, s, tmp_path, "cup")
    assert np.allclose(its[1:4] - its[1], [[0, 0], [.1, .5], [.2, 1]], atol=1e-6)
    with pytest.raises(DiagnosticError, match="what .* goes along with"):  # a step in Python has numbers, and not that one
        middles(pld_ir, s, tmp_path, "cup", bakes=True)


def test_an_updater_may_not_say_where_it_is(stage) -> None:
    s, hand, cup = stage
    cup.attach_to(hand)
    s.wait(.1)
    cup.add_updater(lambda m: m.next_to(hand, UP))
    s.wait(.1)
    with pytest.raises(AttachRefused, match="an updater says where it is"):
        s.to_wire()


def test_what_the_line_refuses(stage) -> None:
    s, hand, cup = stage
    with pytest.raises(TypeError, match="fix_in_frame"):
        cup.attach_to(s.camera.frame)
    with pytest.raises(AttachRefused, match="draws nothing"):
        cup.attach_to(P.VGroup())
    with pytest.raises(AttachRefused, match="a part of the other"):
        cup.attach_to(P.VGroup(cup, hand))


@pytest.mark.parametrize("then", [lambda m: m.shift(UP), lambda m: m.rotate(1.), lambda m: m.scale(2.)])
def test_written_before_the_first_play_it_holds_from_the_start(then, stage) -> None:
    s, hand, cup = stage
    cup.attach_to(hand)
    then(hand)  # by which the cup would have gone along
    with pytest.raises(AttachRefused, match="Write that line once both stand in their places"):
        s.wait(.1)


def test_the_hand_follows_something_from_a_line(stage, pld_ir, tmp_path) -> None:
    """What a line gives something to go by is no clip of it, and it moves all the same."""
    s, hand, cup = stage
    dot = triangle("dot", 2, 0)
    s.add(dot)
    s.wait(.1)
    hand.always.move_to(dot)
    s.wait(.1)
    cup.attach_to(hand)
    s.play(dot.animate.shift(UP), run_time=.1)
    s.wait(.1)
    its, = middles(pld_ir, s, tmp_path, "cup")
    assert np.allclose(its[-1] - its[0], (0, 1))


@pytest.fixture
def beside():
    """`cup` goes along with a label, which an `always` keeps beside `hand`; `hand` and `third` are in a layer."""
    s, hand, cup = P.Scene(fps=10), triangle("hand", -2, 0), triangle("cup", -1, 1)
    label, third = triangle("label", 0, 0).next_to(hand, RIGHT), triangle("third", -2, -1)
    layer = P.Layer(hand, third)
    s.add(layer, cup, label)
    label.always.next_to(hand, RIGHT)
    s.wait(.1)
    cup.attach_to(label)
    return s, hand, cup, label, layer


def test_a_move_takes_what_goes_along_with_what_follows_once(beside, pld_ir, tmp_path) -> None:
    s, hand, cup, label, layer = beside
    s.play(P.VGroup(layer, label, cup).animate.shift(RIGHT), run_time=.2)
    P.VGroup(hand, label, cup).shift(RIGHT)
    s.wait(.1)
    its, those = middles(pld_ir, s, tmp_path, "cup", "hand")
    assert np.allclose(its[:, 0], [-.5, -.5, 0, 1.5, 1.5]) and np.allclose(its - those, its[0] - those[0])


@pytest.mark.parametrize("move", [lambda m: m.shift(RIGHT), lambda m: m.rotate(1.)])
def test_a_move_that_reaches_the_hand_only_by_what_that_follows_is_refused(move, beside) -> None:
    """How much of it comes to the hand is not said by who is named."""
    s, hand, cup, _, layer = beside
    s.play(move(P.VGroup(layer, cup).animate), run_time=.2)
    with pytest.raises(AttachRefused, match="moves .*'cup'.*, and .*'label'.*, with which it goes along, only through what that follows. "
                                            "Move <Layer>.* alone, or name .*'label'.* in the group too"):
        s.to_wire()


def test_the_second_of_a_move_takes_it_along_as_that_turns(beside, pld_ir, tmp_path) -> None:
    """The label, in the group that turns, goes beside the hand and turns there, and takes the cup along."""
    s, hand, cup, label, layer = beside
    s.play(P.VGroup(layer, cup, label).animate.rotate(1.), run_time=.2)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    (a, b), (c, d) = ([ev.points(x, k)[:, :2] for k in (0, len(ev.frames) - 1)] for x in ("label", "cup"))
    turn, place = np.linalg.lstsq(np.c_[a, np.ones(len(a))], b, rcond=None)[0][:2], b[0]
    assert np.allclose(turn, [[np.cos(1), np.sin(1)], [-np.sin(1), np.cos(1)]], atol=1e-4)
    assert np.allclose(d, (c - a[0]) @ turn + place, atol=1e-4)


def test_what_is_put_where_a_follower_is_as_what_that_follows_is_replaced(stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    label, new = triangle("label", 0, 0).next_to(hand, RIGHT), triangle("new", 1, 1)
    label.always.next_to(hand, RIGHT)
    s.add(label)
    s.wait(.1)
    cup.move_to(label)
    s.play(P.ReplacementTransform(hand, new), run_time=.2)
    its, those = middles(pld_ir, s, tmp_path, "cup", "label")
    assert np.allclose(its[1:], those[0]) and not np.allclose(those[-1], those[0])


@pytest.mark.parametrize("joins", [False, True])
def test_a_line_reads_what_a_layer_takes_along_while_that_moves(joins, pld_ir, tmp_path) -> None:
    """Also where one has joined the layer, whose members a move of it moves then."""
    s, layer, cup = P.Scene(fps=10), P.Layer(triangle("hand", -2, 0)), triangle("cup", -1, 1)
    s.add(layer, cup)
    s.wait(.1)
    cup.attach_to(layer)
    if joins:
        layer.add(triangle("third", -2, -1))
    s.play(layer.animate.scale(.5), cup.animate.shift(RIGHT), run_time=.2)
    said = cup.get_center()[:2]
    P.VGroup(layer, cup).shift(UP)
    also = cup.get_center()[:2]
    s.wait(.1)
    its, = middles(pld_ir, s, tmp_path, "cup")
    assert np.allclose(also, said + UP[:2]) and np.allclose(its[-1], also, atol=1e-5)


def test_it_goes_along_from_the_start_with_a_group_that_changes_later(stage, pld_ir, tmp_path) -> None:
    s, hand, cup = stage
    group = P.VGroup(hand)
    cup.attach_to(group)
    s.wait(.1)
    new = triangle("new", 0, 0)
    s.play(P.ReplacementTransform(hand, new), run_time=.2)
    group.add(triangle("third", 0, -1))
    s.play(new.animate.shift(RIGHT), run_time=.2)
    assert np.allclose(cup.get_center()[:2], [2.5, 1.3])
    s.wait(.1)
    its, = middles(pld_ir, s, tmp_path, "cup")
    assert np.allclose(its[-1], [2.5, 1.3])


@pytest.mark.parametrize("attached", [False, True])
@pytest.mark.parametrize("lasts", [0, .2])
def test_a_line_finds_a_follower_before_what_the_lines_after_it_do(attached, lasts, stage, pld_ir, tmp_path) -> None:
    """The label follows the hand, whose place another takes: that one is moved at the same frame, or takes it then."""
    s, hand, cup = stage
    label, new = triangle("label", 0, 0).next_to(hand, RIGHT), triangle("new", 1, 1)
    label.always.next_to(hand, RIGHT)
    s.add(label)
    s.wait(.1)
    goes = P.Polygon.attach_to if attached else P.Polygon.move_to
    if lasts:
        s.play(P.ReplacementTransform(hand, new), run_time=lasts)
        goes(cup, label)
        new.shift(RIGHT)
    else:
        goes(cup, label)
        s.play(P.ReplacementTransform(hand, new), run_time=0)
    s.wait(.1)
    its, those = middles(pld_ir, s, tmp_path, "cup", "label")
    then = those[-1] - (1, 0) if lasts else those[0]  # where the label was at the line
    assert not np.allclose(those[-1], then) and np.allclose(its[-1], its[0] + those[-1] - then if attached else then)


def test_a_line_does_not_say_where_it_is_once_what_the_other_follows_moves(stage) -> None:
    """The label follows the hand, whose place another takes; so does the other's cup, and where that is is known until then."""
    s, hand, cup = stage
    label, new, other = triangle("label", 0, 0).next_to(hand, RIGHT), triangle("new", 1, 1), triangle("other", 0, -1)
    label.always.next_to(hand, RIGHT)
    s.add(label)
    s.play(P.ReplacementTransform(hand, new), run_time=.2)
    cup.attach_to(label)
    s.add(other)
    s.play(P.ReplacementTransform(cup, other), run_time=.2)
    assert np.allclose(other.get_center()[:2], [.5, -.7])
    s.play(new.animate.shift(RIGHT), run_time=.2)
    with pytest.raises(DiagnosticError, match="to a place that is not known here"):
        other.get_center()


def test_what_moves_by_itself(monkeypatch) -> None:
    """One goes along with a thing that falls, to a place that no line knows; with cloth or a rope nothing does, and what falls doesn't go along."""
    from palladion.core import bakes
    from palladion.timeline import carried

    monkeypatch.setattr(bakes, "made", False)  # as it is again for the tests after these

    def built(make, at):
        s = P.Scene(fps=10)
        floor, thing = P.Box(4, 4, .1), P.Box(.1, .1, .1).shift((0, 0, 1.2))
        other = make(floor)
        s.add(floor, thing, other)
        thing.attach_to(at(other))
        s.play(P.Wait(.5))
        return s, thing

    s, flag = built(lambda floor: P.Loose(P.Sphere(radius=.1).shift((0, 0, 1)), touches=floor), lambda loose: loose[0])
    with pytest.raises(DiagnosticError, match="falls and rolls by itself"):
        flag.get_center()
    write, moved = carried.Carriers.write, []
    monkeypatch.setattr(carried.Carriers, "write", lambda self: (write(self), moved.extend([bool(n.clips(prop)) for prop in ("translation", "rotation")] for n in self.nodes()))[0])
    s.to_wire()
    assert moved == [[True, True]] * 2  # it is moved, and turned in space, though no clip moves the ball
    for make, why in ((lambda floor: P.Cloth(width=1, depth=1, spacing=.2).shift((0, 0, 1)), "every point goes its own way"),
                      (lambda floor: P.Loose(P.Rope((0, 0, 2), (0, 0, 1)), touches=floor), "a rope's rods")):
        with pytest.raises(AttachRefused, match=why):
            built(make, lambda other: other)[0].to_wire()
    s = P.Scene(fps=10)
    tray, cup = P.Box(1, 1, .05), P.Box(.1, .1, .1).shift((0, 0, .1))
    s.add(tray, P.Loose(cup, touches=tray))
    cup.attach_to(tray)
    s.play(tray.animate.shift(RIGHT))
    with pytest.raises(AttachRefused, match="as a thing of a P.Loose"):
        s.to_wire()
