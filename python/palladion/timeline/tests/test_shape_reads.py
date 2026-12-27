"""What a line reads of an object after a play in which it changed its shape while other animations moved, turned, sized
or painted it: where the film has it, or a refusal."""

import random

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.plot.regions import at_script


class Cast:
    """Random objects, each outline with a key of its own."""

    def __init__(self, rng):
        self.rng, self.n = rng, 0

    def outline(self):
        r = self.rng
        self.n += 1
        make = r.choice([lambda k: P.Square(r.uniform(.3, 1.5), key=k), lambda k: P.Triangle(key=k), lambda k: P.Star(key=k),
                         lambda k: P.Rectangle(width=r.uniform(.3, 2), height=.5, key=k)])
        return make(f"k{self.n}").shift((r.uniform(-2, 2), r.uniform(-2, 2), 0)).rotate(r.choice([0, r.uniform(-2, 2)]))

    def thing(self):
        return self.outline() if self.rng.random() < .6 else P.VGroup(*[self.outline() for _ in range(self.rng.randint(1, 3))])


def edit(r, x):
    kw = {"run_time": r.choice([.5, 1.]), "rate_func": r.choice([R.linear, R.smooth])}
    p, s = (r.uniform(-2, 2), r.uniform(-2, 2), 0), r.uniform(.5, 2)
    return r.choice([
        lambda: x.animate(**kw).shift(p), lambda: x.animate(**kw).scale(s), lambda: x.animate(**kw).rotate(s),
        lambda: P.Rotate(x, s, **kw), lambda: x.animate(**kw).scale(s, about_point=p),
        lambda: P.Rotate(x, s, about_point=p, **kw), lambda: x.animate(**kw).move_to(p),
        lambda: x.animate(**kw).to_edge(P.UP), lambda: x.animate(**kw).shift(p).scale(s), lambda: x.animate(**kw).set_width(s),
        lambda: x.animate(**kw).set_color(P.RED)])()


def drawn_box(ev, handles) -> np.ndarray:
    """The box of what the last frame draws of `handles`, by the ends of its curves."""
    keys = {m.node.key for h in handles for m in h.get_family() if m.node is not None}
    mine, up, ends = set(), {-1: True}, []
    for i, n in enumerate(ev.nodes):
        if n.get("key") in keys or n["parent"] in mine:
            mine.add(i)
        f = ev.frames[len(ev.frames) - 1][str(n["id"])]
        up[i] = f["visible"] and up[n["parent"]]
        g = f.get("geometry", {})
        if i in mine and up[i] and g.get("kind") in ("Path", "PathResource") and (g["kind"] != "Path" or g["verbs"]):
            ends.append(ev.points_of(f).reshape(-1, 4, 3)[:, [0, 3], :2].reshape(-1, 2))
    z = np.concatenate(ends)
    return np.array([*z.min(0), *z.max(0)])


def box(h) -> np.ndarray:
    return np.array([*h.get_corner(P.DL)[:2], *h.get_corner(P.UR)[:2]], float)


@pytest.mark.parametrize("change", [P.Transform, P.ReplacementTransform])
def test_a_read_after_a_shape_changed_beside_other_plays_is_what_is_drawn(change, pld_ir, tmp_path) -> None:  # noqa: F811
    answered = 0
    for seed in range(40):
        rng = random.Random(seed)
        cast, s = Cast(rng), P.Scene(fps=10)
        a, b, c = cast.thing(), cast.thing(), cast.outline()
        whole = P.VGroup(a, c) if rng.random() < .5 else None
        s.add(whole or a)
        plays = [change(a, b, run_time=rng.choice([.5, 1.])),
                 *[edit(rng, rng.choice([a, whole or a])) for _ in range(rng.choice([1, 1, 2]))]]
        rng.shuffle(plays)
        s.play(*plays)
        now, said = b if change is P.ReplacementTransform else a, []
        for asked, holds in ((now, [now]), *(((whole, [now, c]), (c, [c])) if whole else ())):
            try:
                said.append((box(asked), holds))
            except DiagnosticError:  # it reads what nothing here knows, and says so
                continue
        s.wait(.2)
        try:
            ev = Evaluated(pld_ir, s, tmp_path, name=f"s{seed}")
        except DiagnosticError:  # two plays that take one thing to two places
            continue
        for at, holds in said:
            np.testing.assert_allclose(at, drawn_box(ev, holds), atol=1e-6, err_msg=f"seed {seed}")
        answered += len(said)
    assert answered >= 12


def test_a_label_put_beside_what_moved_as_it_changed_shape_is_there(pld_ir, tmp_path) -> None:  # noqa: F811
    """The plainest of these: the read is the target's place and the shift."""
    for change in (P.Transform, P.ReplacementTransform):
        s = P.Scene(fps=10)
        a, b = P.Square(1.), P.Circle(1.).shift(2 * P.RIGHT)
        s.add(a)
        s.play(change(a, b), a.animate.shift(P.UP))
        np.testing.assert_allclose((a if change is P.Transform else b).get_center(), (2, 1, 0), atol=1e-9)


@pytest.mark.parametrize("change", [P.ReplacementTransform, P.FadeTransform, P.TransformMatchingShapes, P.TransformFromCopy, P.Transform])
@pytest.mark.parametrize("arc, start", [(0, 0.), (0, .4), (2., .4)])
def test_a_label_goes_to_where_a_target_will_stand_from_the_start_or_later(change, arc, start, pld_ir, tmp_path) -> None:  # noqa: F811
    if arc and change is not P.ReplacementTransform:
        return
    s = P.Scene(fps=10)
    a, label = P.Circle(1.).shift(2 * P.LEFT), P.Triangle(key="label").scale(.2)
    b = P.VGroup(P.Square(.5), P.Circle(.3).next_to((.4, 0, 0), P.RIGHT)).move_to((3, 1, 0))
    s.add(a, label)
    shape = change(a, b, **({"path_arc": arc} if arc else {}))
    s.play(shape, label.animate.next_to(b, P.UP).at(shape.start + start))
    s.wait(.2)
    at = drawn_box(Evaluated(pld_ir, s, tmp_path), [label])
    np.testing.assert_allclose(((at[0] + at[2]) / 2, at[1]), (3, 1.3 + P.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER), atol=1e-9)


def test_a_group_sized_between_two_changes_on_one_line_goes_by_the_first(pld_ir, tmp_path) -> None:  # noqa: F811
    a, b, s = P.Square(1., key="a").shift(2 * P.LEFT), P.Square(1., key="b").shift(P.RIGHT), P.Scene(fps=10)
    g = P.VGroup(a, b)
    s.add(g)
    s.wait(.1)
    b.become(P.Square(1.).shift(3 * P.RIGHT))
    g.scale(2)  # about (.5, 0)
    b.become(P.Square(1.).shift(5 * P.RIGHT))
    s.wait(.1)
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose(drawn_box(ev, [a]), (-5.5, -1, -3.5, 1), atol=1e-6)
    np.testing.assert_allclose(drawn_box(ev, [b]), (4.5, -.5, 5.5, .5), atol=1e-6)


def triangle(name, x, y):
    return P.Polygon((x, y, 0), (x + 1, y, 0), (x, y + .6, 0), key=name)


def middle(p) -> np.ndarray:
    return (p[:, :2].min(0) + p[:, :2].max(0)) / 2


@pytest.mark.parametrize("layer", [False, True])
def test_a_line_after_a_change_of_shape_on_its_frame_finds_the_new_one(layer, pld_ir, tmp_path) -> None:  # noqa: F811
    """`become`, a turn and another change, all on one frame: the turn is about the middle that the first gave."""
    s, a, b = P.Scene(fps=10), triangle("a", -2, 0), triangle("b", 1, 1)
    whole = P.Layer(a, b) if layer else a
    s.add(whole)
    s.wait(.1)
    a.become(a.copy().shift(P.RIGHT))
    whole.rotate(1.)
    at = [np.asarray(x.get_center())[:2] for x in (a, b)]
    s.play(P.Transform(a, a.copy().shift(P.UP)), run_time=.2)
    s.wait(.1)
    ev = Evaluated(pld_ir, s, tmp_path)
    assert np.allclose(middle(ev.points("a", 1)), at[0], atol=1e-3)
    assert np.allclose(middle(ev.points("a", 3)), at[0] + [0, 1], atol=1e-3)
    if layer:
        assert np.allclose(middle(ev.points("b", 3)), at[1], atol=1e-3)


@pytest.mark.parametrize("change", ["become", "Transform", "another outline"])
def test_a_part_that_changed_its_shape_goes_on_with_its_layer(change, pld_ir, tmp_path) -> None:  # noqa: F811
    s, a, b = P.Scene(fps=10), triangle("a", -2, 0), triangle("b", 1, 1)
    whole = P.Layer(a, b)
    s.add(whole)
    s.wait(.1)
    whole.scale(.5)  # the layer was moved before
    if change == "become":
        a.become(triangle("n", 2, 1.5))
    else:
        s.play(P.Transform(a, triangle("n", 2, 1.5) if change == "Transform" else P.Circle(.4).shift((2, 1, 0))), run_time=.1)
    whole.rotate(1.).shift(P.UP)
    s.wait(.1)
    whole.scale(2.)
    s.wait(.1)
    said = [np.asarray(x.get_center())[:2] for x in (a, b)]
    ev = Evaluated(pld_ir, s, tmp_path)
    for x, at in zip("ab", said):
        assert np.allclose(at, middle(ev.points(x, len(ev.frames) - 1)), atol=2e-3)


# -- where the script and the film would have to work out the same twice -------------------------------
LAYERS = {
    "moved": lambda a: P.Layer(a).shift(2 * P.UP),
    "turned": lambda a: P.Layer(a).rotate(P.PI / 2),
    "sized": lambda a: P.Layer(a).scale(2).shift(P.RIGHT),
    "leant": lambda a: P.Layer(a).rotate(.6, axis=P.RIGHT).shift(P.UP),
    "in another": lambda a: P.Layer(P.Layer(a).rotate(.5)).shift(P.UP).scale(1.5),
    "in a group": lambda a: P.Layer(P.VGroup(a, P.Dot().shift(P.DOWN))).rotate(.3).shift(P.UP),
    "stretched": lambda a: P.Layer(a).stretch(2, 0).rotate(.3)}


@pytest.mark.parametrize("made", LAYERS)
@pytest.mark.parametrize("target", ("free", "in a layer"))
def test_a_part_of_a_layer_is_read_and_edited_after_a_change_where_the_film_has_it(tmp_path, pld_ir, made, target) -> None:
    from palladion.animation.tests.ink import middle, run

    s, a, b = P.Scene(fps=10), P.Square().shift(.5 * P.LEFT), P.Circle().shift(2 * P.RIGHT)
    s.add(w := LAYERS[made](a))
    if target != "free":
        P.Layer(b).shift(P.DOWN).rotate(.4)
    s.play(P.Transform(a, b), run_time=.2)
    assert np.allclose(a.get_center(), b.get_center(), atol=1e-9)
    a.shift(P.RIGHT)
    read = [a.get_center(), w.get_center()]
    s.wait(.1)
    ev = run(s, tmp_path, pld_ir)
    assert np.allclose([middle(ev, len(ev.frames) - 1, x) for x in (a, w)], read, atol=1e-5)
    assert np.allclose(read[0], b.get_center() + P.RIGHT, atol=1e-9)


def of_values():
    k = P.stops({0: .2, 2: .8})
    free, lit = P.Square().shift((k, 0, 0)), P.Square()
    lit.set_brightness(k)
    yield free, P.Circle()
    yield lit, P.Circle()
    yield P.Square(fill_opacity=k), P.Circle()
    yield P.Square(), P.Circle().shift((k, 0, 0))


@pytest.mark.parametrize("case, at", enumerate((.5, 0, 0, .2)))  # the source goes on by its value, the target is taken as it begins
def test_an_end_that_follows_a_value_is_read_as_it_is_drawn(case, at) -> None:
    a, b = [*of_values()][case]
    s = P.Scene(fps=10)
    s.add(a, b)
    s.play(P.Transform(a, b))
    np.testing.assert_allclose(at_script(a.get_center()), (at, 0, 0), atol=1e-9)
    s.to_wire()


def test_a_change_in_a_layer_with_a_time_of_its_own_leaves_it_unread() -> None:
    s = P.Scene(fps=10)
    s.add(w := P.Layer(a := P.Square(), delay=.5))
    s.play(P.Transform(a, P.Circle().shift(2 * P.RIGHT)))
    for x in (a, w):
        with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
            x.get_center()


def test_a_paint_that_goes_by_the_one_before_leaves_it_unread_beside_a_change() -> None:
    for edit, known in ((lambda a: a.animate.scale(2, scale_stroke=True), False), (lambda a: a.animate.fade(.5), False),
                        (lambda a: a.animate.fade_to(P.GREEN, .5), False), (lambda a: a.animate.scale(2), True),
                        (lambda a: a.animate.set_color(P.GREEN), True)):
        s = P.Scene(fps=10)
        s.add(a := P.Square(stroke_width=2))
        s.play(P.Transform(a, P.Circle(stroke_width=10)), edit(a))
        if known:
            assert a.get_stroke_width() == 10
        else:
            with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
                a.get_stroke_width()


def test_a_part_that_became_nothing_is_not_known_until_a_change_takes_it_up_again(tmp_path, pld_ir) -> None:
    from palladion.animation.tests.ink import ink, middle, run

    a, b = P.Square().shift(P.LEFT), P.Square().shift(P.RIGHT)
    s, h = P.Scene(fps=10), P.VGroup(a, b)
    s.add(h)
    s.play(P.Transform(h, P.VGroup(P.Circle())), run_time=.2)
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN.*leaves nothing of"):
        b.get_center()
    s.play(P.Transform(h, P.VGroup(P.Square().shift(3 * P.LEFT), P.Square().shift(4 * P.RIGHT))), run_time=.2)
    assert np.allclose(h.get_center(), [.5, 0, 0]) and np.allclose(b.get_center(), [4, 0, 0])
    s.play(b.animate.shift(P.UP), run_time=.2)
    assert np.allclose(h.get_center(), [.5, .5, 0]) and np.allclose(b.get_center(), [4, 1, 0])
    s.wait(.1)
    ev = run(s, tmp_path, pld_ir)
    assert [len(ink(ev, f, b)) for f in (0, 1, 2, 3)] == [1, 1, 0, 1]
    assert np.allclose(middle(ev, 6, b)[:2], [4, 1]) and np.allclose(middle(ev, 6, a)[:2], [-3, 0])


@pytest.mark.parametrize("n", (1, 2))
def test_an_object_that_became_a_group_is_painted_at_a_line(tmp_path, pld_ir, n) -> None:
    from palladion.animation.tests.ink import ink, run

    s, a = P.Scene(fps=10), P.Square(fill_opacity=1)
    s.add(a)
    s.play(P.Transform(a, P.VGroup(*(P.Circle(fill_opacity=1).shift(k * P.RIGHT) for k in range(n)))), run_time=.2)
    a.set_color(P.RED)
    s.wait(.1)
    ev = run(s, tmp_path, pld_ir)
    seen = ink(ev, len(ev.frames) - 1, a)
    want = [int(P.RED.to_hex()[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    assert len(seen) == n and all(np.allclose([look[:3], look[4:7]], [want, want], atol=1e-6) for _, _, look in seen)


def test_a_group_with_a_member_in_a_layer_of_another_time_is_unread() -> None:
    s, h = P.Scene(fps=10), P.VGroup(P.Square(), P.Square().shift(P.RIGHT))
    s.add(P.Layer(h, delay=.2))
    s.play(P.Transform(h, P.Circle().shift(P.UP)))
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        h.get_center()
