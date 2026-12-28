"""What stands for an object after changes of its shape is one answer: what a line of the script reads of it and of its parts,
what a copy looks like, and where an edit of it goes are what the film draws. Each history below, and random ones, is asked
everything a script may ask, and the film is the measure."""

import random

import numpy as np
import pytest

import palladion as P
from palladion import DOWN, LEFT, RIGHT, UP
from palladion.ir.diagnostics import DiagnosticError

from .ink import ink, middle, run
from .test_transform_typeset_build import daemon, release  # noqa: F401 (fixtures)

REFUSED = (DiagnosticError, NotImplementedError)


def sq(s=1., **k):
    return P.Square(s, **{"fill_opacity": 1, **k})


def ci(s=.5, **k):
    return P.Circle(s, **{"fill_opacity": 1, **k})


def three():
    return P.VGroup(sq(color=P.RED).shift(2 * LEFT), sq(color=P.GREEN), sq(color=P.BLUE).shift(2 * RIGHT))


def two():
    return P.VGroup(ci(color=P.YELLOW).shift(LEFT + UP), ci(color=P.PURPLE).shift(RIGHT + UP))


def labelled(at=RIGHT):
    box = sq(color=P.YELLOW).shift(at)
    return box.add(ci(.2, color=P.WHITE).shift(at))


class Film:
    """A scene that counts its frames."""

    def __init__(self):
        self.scene, self.at = P.Scene(fps=10), 0

    def to(self, x, y, *beside, **kw):
        self.play(P.Transform(x, y, **kw), *beside)

    def play(self, *items):
        self.scene.play(*items, run_time=.3)
        self.at += 3

    def rest(self):
        self.scene.wait(.1)
        self.at += 1


HISTORIES = {}


def history(f):
    HISTORIES[f.__name__] = f
    return f


@history
def three_to_two(s):
    s.scene.add(g := three())
    s.to(g, two())
    return g, g[0], g[2]


@history
def two_to_three(s):
    s.scene.add(g := two())
    s.to(g, three())
    return g, g[0], g[1]


@history
def two_to_one_and_a_part_of_it_to_another(s):
    s.scene.add(g := two())
    s.to(g, ci(color=P.YELLOW))
    s.to(g[0], three().shift(UP))
    return g, g[0]


@history
def a_part_that_became_nothing_is_taken_up_again(s):
    s.scene.add(g := three())
    s.to(g, two())
    s.to(g, three().shift(UP))
    s.play(g[1].animate.shift(DOWN))
    return g, *g


@history
def an_edit_of_a_part_that_has_become_nothing(s):
    s.scene.add(g := three())
    s.to(g, two())
    g[1].shift(DOWN).set_color(P.PINK)
    s.play(g[1].animate.shift(3 * RIGHT))
    s.to(g, three().shift(UP))
    s.to(g, two())
    s.play(g[1].animate.shift(3 * RIGHT))
    return g, g[0], g[2]


@history
def a_part_of_which_a_part_became_nothing_by_another(s):
    s.scene.add(g := P.VGroup(sq(color=P.RED).shift(2 * LEFT), two()))
    s.to(g, P.VGroup(sq(color=P.WHITE).shift(2 * LEFT)))
    s.to(g, P.VGroup(sq(), P.Triangle(fill_opacity=1).shift(2 * RIGHT), ci()))
    s.to(g[1], P.VGroup(ci(.3).shift(2 * LEFT + UP)))
    return g, *g


@history
def five_changes(s):
    s.scene.add(g := three())
    for other in (two(), three(), ci(), two(), three().shift(UP)):
        s.to(g, other)
    g[2].shift(DOWN)
    s.rest()
    return g, *g


@history
def a_group_in_a_group(s):
    s.scene.add(g := P.VGroup(three(), two()))
    s.to(g, sq(color=P.WHITE))
    s.to(g, P.VGroup(two(), three().shift(UP)))
    s.play(g[1][0].animate.shift(DOWN))
    return g, *g, g[1][0]


@history
def a_part_of_a_part_that_changed(s):
    s.scene.add(g := two())
    s.to(g[0], two())
    s.to(g, P.VGroup(three(), sq().shift(3 * UP)))
    return g, *g


@history
def to_one_with_a_label(s):
    s.scene.add(g := three())
    s.to(g, labelled())
    g[1].shift(DOWN)
    s.play(g[0].animate.shift(UP))
    return g, g[0]


@history
def one_with_a_label_to_three_and_back(s):
    s.scene.add(a := labelled())
    s.to(a, three())
    s.to(a, labelled(LEFT))
    return a, a[0]


@history
def an_arrow_beside_a_square(s):
    s.scene.add(g := P.VGroup(sq(.7), P.Arrow(LEFT, RIGHT)))
    s.to(g[1], sq(1.2, color=P.BLUE))
    g.shift(UP + RIGHT)
    s.rest()
    return g, g[0]


@history
def three_to_letters_and_back(s):
    s.scene.add(g := three())
    s.to(g, P.Text("xyzw"))
    s.to(g, two().shift(UP))
    return g, g[0], g[1]


@history
def letters_to_a_group(s):
    s.scene.add(g := P.VGroup(P.Text("ab"), sq().shift(2 * UP)))
    s.to(g[0], three())
    s.to(g[0], two())
    return g, *g


@history
def a_part_in_a_play_of_its_own_shape_and_size(s):
    s.scene.add(g := three())
    s.to(g, two())
    s.to(g[0], three().shift(3 * RIGHT), g[0].animate.scale(2))
    return g, g[0], g[2]


@history
def the_whole_turned_beside(s):
    s.scene.add(g := three())
    s.to(g, two(), g.animate.scale(2).shift(UP))
    return g, g[0]


@history
def in_a_layer_that_is_moved_and_turned(s):
    g = three()
    s.scene.add(P.Layer(g).shift(UP).rotate(.5))
    s.to(g, two())
    s.play(g.animate.shift(RIGHT))
    return g, g[0]


def squares(*xs):
    return P.VGroup(*(sq().shift(x * RIGHT) for x in xs))


@history
def an_empty_part_that_is_filled(s):
    u = P.VGroup()
    s.scene.add(g := P.VGroup(u, sq().shift(2 * RIGHT)))
    s.to(g, P.VGroup(squares(0, 1), sq().shift(2 * RIGHT)))
    s.play(u.animate.shift(3 * UP))
    return g, u, g[1]


@history
def an_empty_part_after_another_that_is_filled(s):
    u = P.VGroup()
    s.scene.add(g := P.VGroup(sq().shift(2 * RIGHT), u))
    s.to(g, P.VGroup(sq().shift(2 * RIGHT), squares(0, 1)))
    s.play(u.animate.shift(3 * UP))
    return g, u, g[0]


@history
def a_member_that_joins_what_was_reshaped(s):
    s.scene.add(g := squares(0, 1))
    s.to(g, squares(0, 4, 1))
    g.add(sq().shift(LEFT))
    s.rest()
    return g, *g


@history
def a_member_that_joins_and_another_change(s):
    s.scene.add(g := squares(0, 1))
    s.to(g, squares(0, 4, 1))
    g.insert(1, sq().shift(LEFT))
    s.rest()
    s.to(g, squares(5, 6, 7, 8))
    return g, *g


@history
def a_member_that_leaves_what_was_reshaped(s):
    s.scene.add(g := squares(0, 1))
    s.to(g, squares(0, 4, 1))
    g.remove(g[0])
    s.rest()
    return g, g[0]


@history
def a_member_that_leaves_and_another_change(s):
    s.scene.add(g := squares(0, 1))
    s.to(g, squares(0, 4, 1))
    g.remove(g[0])
    s.rest()
    s.to(g, squares(5, 7))
    return g, g[0]


@history
def a_member_of_a_member_joins(s):
    s.scene.add(g := P.VGroup(squares(0, 1), squares(3)))
    s.to(g, P.VGroup(squares(0, 4, 1), squares(3, 6)))
    g[0].add(sq().shift(LEFT))
    s.rest()
    return g, *g


@history
def a_part_that_another_takes_the_place_of(s):
    s.scene.add(g := squares(0, 1))
    s.to(g, squares(0, 4, 1))
    s.play(P.ReplacementTransform(g[0], sq().shift(LEFT)))
    return g, g[1]


@history
def a_part_that_another_takes_the_place_of_and_another_change(s):
    s.scene.add(g := squares(0, 1))
    s.to(g, squares(0, 4, 1))
    s.play(P.ReplacementTransform(g[0], sq().shift(LEFT)))
    s.to(g, squares(5, 6, 7))
    return g, g[1]


def _run(scene, tmp_path, pld_ir):
    scene.to_wire()  # what is refused by name raises here
    return run(scene, tmp_path, pld_ir)


def _box(ev, frame, x):
    points = np.concatenate([p for _, p, _ in ink(ev, frame, x)])
    return np.array([points[:, :2].min(0), points[:, :2].max(0)])


def _looks(ev, frame, *marks) -> list:
    """How each outline is painted, from the back, but those of `marks`; what a text draws of one paint, a run or its letters, once."""
    others = {i for m in marks for i, *_ in ink(ev, frame, m)}
    looks = [np.round(np.array(look[:9], float), 3).tolist() for i, _, look in ink(ev, frame) if i not in others]
    return [v for k, v in enumerate(looks) if not k or v != looks[k - 1] or v[8]]


def _marked(ev, frame, marks) -> np.ndarray:
    return np.array([middle(ev, frame, m)[:2] for m in marks])


def _shown(tmp_path, pld_ir, make, k: int, edit=None):
    """`(its box as its corners are read live, as a line reads them, what draws it)` of thing `k` of a history, after `edit`."""
    s = Film()
    x = make(s)[k]
    if edit is not None:
        edit(x)
    said = np.array([x.get_corner(c)[:2] for c in (P.DL, P.UR)])
    s.scene.add(*(marks := [P.Dot(radius=.01).move_to(x.live.get_corner(c)) for c in (P.DL, P.UR)]))
    s.scene.wait(.3)
    ev = _run(s.scene, tmp_path, pld_ir)
    return _marked(ev, s.at + 1, marks), said, ev, s.at + 1, marks


EDITS = {
    "shift": (lambda x: x.shift(RIGHT), lambda b: b + [1, 0]),
    "scale": (lambda x: x.scale(2), lambda b: b.mean(0) + 2 * (b - b.mean(0))),
    "next_to": (lambda x: x.next_to(P.ORIGIN, UP, buff=0), lambda b: b - [b.mean(0)[0], b[0, 1]]),
}


def _asked(tmp_path, pld_ir, make, k: int) -> int:
    """Asks all of thing `k`, and how many of that is refused."""
    refused = 0
    try:
        box, said, ev, frame, marks = _shown(tmp_path, pld_ir, make, k)
    except REFUSED:
        return 1 + len(EDITS)
    np.testing.assert_allclose(said, box, atol=.12)  # (a circle's box goes by its points, of which the film has more)
    for name, (edit, to) in EDITS.items():
        try:
            got, now, *_ = _shown(tmp_path, pld_ir, make, k, edit)
        except REFUSED:
            refused += 1
            continue
        np.testing.assert_allclose(got, to(box), atol=.12, err_msg=name)
        np.testing.assert_allclose(now, got, atol=.12, err_msg=name)
    if k == 0:  # the whole, which nothing of another object hangs on
        s = Film()
        whole = make(s)[0]
        copy = whole.copy()
        s.scene.remove(whole)
        s.scene.add(copy)
        s.scene.wait(.2)
        there = _run(s.scene, tmp_path, pld_ir)
        np.testing.assert_allclose(_box(there, s.at + 1, copy), box, atol=.12)
        assert _looks(there, s.at + 1) == _looks(ev, frame, *marks)
    return refused


@pytest.mark.parametrize("name", HISTORIES)
def test_a_line_and_a_copy_and_an_edit_say_what_the_film_draws(name, release, tmp_path, pld_ir):
    for k in range(len(HISTORIES[name](Film()))):
        refused = _asked(tmp_path, pld_ir, HISTORIES[name], k)
        empty = "empty_part" in name and k == 1  # of what holds nothing in the script no box is read live
        assert refused == 0 or empty, f"thing {k}"


def _random(seed: int):
    def leaf(r):
        x = r.choice([lambda: sq(r.uniform(.4, 1.2)), lambda: ci(r.uniform(.2, .6)), lambda: P.Triangle(fill_opacity=1)])()
        return x.set_color(r.choice([P.RED, P.GREEN, P.BLUE, P.YELLOW])).shift((r.uniform(-2, 2), r.uniform(-1.5, 1.5), 0))

    def thing(r, depth=0, first=False):
        return leaf(r) if depth == 2 or r.random() < .5 - .4 * (not depth) else P.VGroup(
            *(thing(r, depth + 1) for _ in range(r.randint(not first, 3))))

    def make(s):
        r = random.Random(seed)
        s.scene.add(a := thing(r, first=True))

        def one():
            return a[r.randrange(len(a))] if isinstance(a, P.VGroup) and len(a) and r.random() < .4 else a

        def regroup():
            """Takes a part out, or puts one in."""
            if len(a) and r.random() < .5:
                a.remove(a[r.randrange(len(a))])
            else:
                a.insert(r.randint(0, len(a)), thing(r, 1))
            s.rest()

        for _ in range(r.randint(2, 4)):
            x = one()
            s.to(x, thing(r), *([x.animate.shift(UP)] if r.random() < .2 else ()))
            if isinstance(a, P.VGroup) and r.random() < .3:
                regroup()
            for _ in range(r.choice([0, 1, 1, 2])):
                edit = r.choice([lambda b: b.shift(RIGHT), lambda b: b.move_to((1, 1, 0)), lambda b: b.next_to(P.ORIGIN, UP), lambda b: b.scale(.8)])
                if r.random() < .5:
                    s.play(edit(one().animate))
                else:
                    edit(one())
                    s.rest()
        return (a, *a) if isinstance(a, P.VGroup) else (a,)

    return make


@pytest.mark.parametrize("seed", range(40))
def test_random_histories(seed, tmp_path, pld_ir):
    try:
        n = len(_random(seed)(Film()))
    except REFUSED:
        pytest.skip("a line of it is refused by name")
    for k in range(min(n, 3)):
        _asked(tmp_path, pld_ir, _random(seed), k)


ALONE = {
    "remove": lambda s, x: s.scene.remove(x),
    "FadeOut": lambda s, x: s.play(P.FadeOut(x)),
    "Uncreate": lambda s, x: s.play(P.Uncreate(x)),
    "ReplacementTransform": lambda s, x: s.play(P.ReplacementTransform(x, sq().shift(5 * UP))),
    "Indicate": lambda s, x: s.play(P.Indicate(x)),
    "scale": lambda s, x: s.play(x.animate.scale(2)),
    "Rotate": lambda s, x: s.play(P.Rotate(x, 1)),
    "set_opacity": lambda s, x: s.play(x.animate.set_opacity(.3)),
    "z_index": lambda s, x: x.set_z_index(5),
    "a line": lambda s, x: x.shift(UP).scale(.5),
}


@pytest.mark.parametrize("where", ["scene", "layer", "group"])
@pytest.mark.parametrize("act", ALONE)
def test_what_a_change_drew_more_stays_where_one_part_alone_is_acted_on(act, where, release, tmp_path, pld_ir):
    """The square in the middle came out of the first circle, and is the whole's."""
    s, g = Film(), two()
    s.scene.add(P.Layer(g) if where == "layer" else P.VGroup(sq().shift(5 * DOWN), g) if where == "group" else g)
    s.to(g, three())
    ALONE[act](s, g[0])
    s.scene.wait(.3)
    ev = _run(s.scene, tmp_path, pld_ir)
    want = [np.round([m.get_corner(P.DL)[:2], m.get_corner(P.UR)[:2]], 2).tolist() for m in three()[1:]]
    for frame in range(4, s.at + 2):
        its = [(np.round([p[:, :2].min(0), p[:, :2].max(0)], 2).tolist(), look[3]) for _, p, look in ink(ev, frame)]
        for box in want:
            assert (box, 1) in its, (frame, its)


@pytest.mark.parametrize("name", ["first", "in the middle", "in a layer"])
def test_what_fills_an_empty_part_lies_where_that_does(name, release, tmp_path, pld_ir):
    colors, one = (P.RED, P.BLUE, P.GREEN, P.WHITE), lambda c, x=0.: sq(color=c).shift(x * RIGHT)
    pair = P.VGroup(one(P.BLUE, .2), one(P.GREEN))
    s, first = Film(), name != "in the middle"
    g = P.VGroup(P.VGroup(), one(P.RED)) if first else P.VGroup(one(P.RED), P.VGroup(), one(P.WHITE))
    s.scene.add(P.Layer(P.VGroup(one(P.WHITE), g)) if name == "in a layer" else g)
    s.to(g, P.VGroup(pair, one(P.RED)) if first else P.VGroup(one(P.RED), pair, one(P.WHITE)))
    s.rest()
    ev = _run(s.scene, tmp_path, pld_ir)
    want = {"first": "BGR", "in the middle": "RBGW", "in a layer": "WBGR"}[name]
    s = Film()
    s.scene.add(*(one(c, k) for k, c in enumerate(colors)))
    s.rest()
    names = {tuple(look): n for look, n in zip(_looks(_run(s.scene, tmp_path / "alone", pld_ir), 0), "RBGW", strict=True)}
    assert "".join(names[tuple(x)] for x in _looks(ev, 3)) == want


def _valued(seed: int):
    """A history whose ends, and what holds them, follow values that go on while the shapes change and after."""
    def make(s):
        r = random.Random(seed)
        values = [P.ValueTracker(r.uniform(.5, 1.5)) for _ in range(3)]

        def follow(x):
            v = r.choice(values).value
            r.choice([lambda: x.always.set_x(v), lambda: x.always.set_y(v - 1), lambda: x.always.move_to((v, 1 - v, 0)),
                      lambda: x.always.set_width(v), lambda: x.always.set_opacity(v / 2), lambda: x.always.shift(v * UP),
                      lambda: x.always.scale(v), lambda: x.set_fill(opacity=v / 2)])()
            return x

        def leaf():
            x = r.choice([lambda: sq(r.uniform(.4, 1.2)), lambda: ci(r.uniform(.2, .6))])()
            return x.set_color(r.choice([P.RED, P.GREEN, P.BLUE])).shift((r.uniform(-2, 2), r.uniform(-1.5, 1.5), 0))

        def thing(chance, group):
            x = P.VGroup(*(leaf() for _ in range(r.randint(1, 3)))) if group else leaf()
            if r.random() < chance:
                follow(x[r.randrange(len(x))] if group and r.random() < .5 else x)
            return x

        a = thing(.8, group := r.random() < .6)
        held = r.choice([None, None, P.Layer, P.VGroup])
        g = a if held is None else held(sq(.3).shift(3 * RIGHT), a)
        if held is P.Layer:
            g.scale(r.choice([1, .5])).rotate(r.choice([0, .4]))
        if held and r.random() < .5:
            follow(g)
        s.scene.add(g)

        def move():
            s.play(*(v.animate.set_value(r.uniform(.5, 1.5)) for v in r.sample(values, r.randint(1, 2))))

        for _ in range(r.randint(1, 3)):
            b = thing(.4, group if r.random() < .7 else not group)
            s.scene.add(b)
            s.rest()
            x = a[r.randrange(len(a))] if group and r.random() < .25 else a
            s.to(x, b, *([r.choice(values).animate.set_value(1.)] if r.random() < .15 else ()), **({"lag_ratio": .3} if r.random() < .2 else {}))
            s.scene.remove(b)
            for _ in range(r.randint(0, 2)):
                if r.random() < .5:
                    move()
                elif r.random() < .5:
                    a.shift(LEFT)
                    s.rest()
                else:
                    s.play(a.animate.scale(.8))
        return (a, *a) if group else (a,)

    return make


@pytest.mark.parametrize("seed", range(40))
def test_random_histories_that_go_by_values(seed, tmp_path, pld_ir):
    try:
        n = len(_valued(seed)(Film()))
    except REFUSED:
        pytest.skip("a line of it is refused by name")
    for k in range(min(n, 3)):
        _asked(tmp_path, pld_ir, _valued(seed), k)


@pytest.mark.parametrize("how", ["play", "line", "with another"])
@pytest.mark.parametrize("edit, fills, widths, colours", [
    (lambda x: x.fade(.5), (.15, .3, .45), (2, 4, 6), (P.WHITE,) * 3),
    (lambda x: x.scale(2, scale_stroke=True), (.3, .6, .9), (8, 8, 8), (P.WHITE,) * 3),  # by the width of the whole, a group's
    (lambda x: x.set_color_by_gradient(P.RED, P.WHITE, P.BLUE), (.3, .6, .9), (2, 4, 6), (P.RED, P.WHITE, P.BLUE))])
def test_an_edit_paints_what_a_change_drew_as_the_parts_of_a_group(edit, fills, widths, colours, how, release, tmp_path, pld_ir):
    s, a, other = Film(), P.Square(.8, fill_opacity=.4), P.Square(.8).shift(2 * P.UP)
    s.scene.add(a, other)
    s.to(a, P.VGroup(*(P.Square(.8, fill_opacity=.3 * k, stroke_width=2 * k).shift(1.5 * k * RIGHT) for k in (1, 2, 3))))
    if how == "play":
        s.play(edit(a.animate))
    elif how == "line":
        edit(a)
        s.rest()
    else:
        s.play(P.LaggedStart(other.animate.shift(RIGHT), edit(a.animate), lag_ratio=.5))
    s.scene.remove(other)
    s.scene.wait(.2)
    looks = _looks(_run(s.scene, tmp_path, pld_ir), s.at + 1)
    np.testing.assert_allclose([(x[3], x[8]) for x in looks], [*zip(fills, widths)], atol=2e-3)
    np.testing.assert_allclose([x[4:7] for x in looks], [P.ManimColor(c).to_rgb() for c in colours], atol=2e-3)



PAINTS = [lambda x: x.fade(.5), lambda x: x.fade_to(P.WHITE, .5), lambda x: x.scale(1.2, scale_stroke=True), lambda x: x.set_opacity(.4),
          lambda x: x.set_fill(P.TEAL), lambda x: x.set_color_by_gradient(P.RED, P.BLUE, P.GREEN), lambda x: x.set_stroke(P.PINK, width=6),
          lambda x: x.shift(RIGHT)]


def _painted(seed: int):
    """A history in which what the changes make is painted, by what it had and by new paint, after them and beside them."""
    def make(s):
        r = random.Random(seed)

        def leaf():
            shape, paint = r.choice([P.Square, P.Circle]), r.choice([P.RED, P.GREEN, P.BLUE, P.YELLOW])
            x = shape(fill_color=paint, fill_opacity=r.choice([.3, .6, 1]), stroke_color=r.choice([paint, P.WHITE]), stroke_width=r.choice([2, 4, 8]))
            return x.scale(r.uniform(.3, .6)).shift((r.uniform(-2, 2), r.uniform(-1.5, 1.5), 0))

        def thing():
            return leaf() if r.random() < .3 else P.VGroup(*(leaf() if r.random() < .7 else P.VGroup(leaf(), leaf()) for _ in range(r.randint(1, 3))))

        a = thing()
        s.scene.add(P.Layer(a) if r.random() < .2 else a)

        def one():
            return a[r.randrange(len(a))] if a.node is None and r.random() < .3 else a

        for _ in range(r.randint(1, 3)):
            x = one()
            s.to(x, thing(), *([r.choice(PAINTS)(x.animate)] if r.random() < .3 else ()))
            for _ in range(r.randint(0, 2)):
                if r.random() < .5:
                    s.play(r.choice(PAINTS)(one().animate))
                else:
                    r.choice(PAINTS)(one())
                    s.rest()
        return (a, *a) if a.node is None else (a,)

    return make


@pytest.mark.parametrize("seed", range(40))
def test_random_histories_of_paint(seed, tmp_path, pld_ir):
    try:
        n = len(_painted(seed)(Film()))
    except REFUSED:
        pytest.skip("a line of it is refused by name")
    for k in range(min(n, 3)):
        _asked(tmp_path, pld_ir, _painted(seed), k)


BESIDE = [*PAINTS, lambda x: x.stretch(1.5, 0), lambda x: x.scale(.7).fade(.3), lambda x: x.rotate(.7), lambda x: x.shift(UP).set_color_by_gradient(P.RED, P.BLUE),
          lambda x: x.scale(1.3).stretch(.6, 1).scale(1.5, scale_stroke=True)]


def _accompanied(seed: int):
    """Changes of shape that something else of the same object, or of a part of it, plays beside."""
    def make(s):
        r = random.Random(seed)

        def leaf():
            shape, paint = r.choice([P.Square, P.Circle]), r.choice([P.RED, P.GREEN, P.BLUE, P.YELLOW])
            x = shape(fill_color=paint, fill_opacity=r.choice([.3, .6, 1]), stroke_color=r.choice([paint, P.WHITE]),
                      stroke_width=r.choice([2, 4, 8]), stroke_opacity=r.choice([1, .5]))
            return x.scale(r.uniform(.3, .6)).shift((r.uniform(-2, 2), r.uniform(-1.5, 1.5), 0))

        def thing():
            return leaf() if r.random() < .3 else P.VGroup(*(leaf() if r.random() < .7 else P.VGroup(leaf(), leaf()) for _ in range(r.randint(1, 3))))

        a = thing()
        s.scene.add(P.Layer(a).set_opacity(.5) if r.random() < .2 else a)
        for _ in range(r.randint(1, 2)):
            b, over, lag = thing(), r.random() < .3, r.choice([0, 0, .4])
            x = b if over else a
            if x.node is None and r.random() < .3:
                x = x[r.randrange(len(x))]
            its = [(P.ReplacementTransform if over else P.Transform)(a, b, lag_ratio=lag), r.choice(BESIDE)(x.animate)]
            s.play(*(its[::-1] if r.random() < .5 else its))
            a = b if over else a
            s.rest()
        return (a, *a) if a.node is None else (a,)

    return make


@pytest.mark.parametrize("seed", range(60))
def test_random_changes_that_something_plays_beside(seed, tmp_path, pld_ir):
    try:
        n = len(_accompanied(seed)(Film()))
    except REFUSED:
        pytest.skip("a line of it is refused by name")
    for k in range(min(n, 3)):
        _asked(tmp_path, pld_ir, _accompanied(seed), k)


@pytest.mark.parametrize("over", [False, True])
@pytest.mark.parametrize("layer", [False, True])
@pytest.mark.parametrize("n", [1, 2, 3])
def test_parts_that_go_one_after_the_other_go_so_while_the_whole_turns(n, layer, over, tmp_path, pld_ir):
    """Each goes its own way in its own time, as without the turn; where all have come, the whole stands turned about its middle."""
    def film(edit):
        s, a, b = Film(), P.VGroup(*(sq().shift(k * RIGHT) for k in range(n))), P.VGroup(*(sq().shift((3 + k, 1, 0)) for k in range(4 - n)))
        s.scene.add(P.Layer(a) if layer else a)
        s.scene.play((P.ReplacementTransform if over else P.Transform)(a, b, lag_ratio=.5), *([edit(b if over else a)] if edit else []), run_time=1)
        s.scene.wait(.2)
        ev = _run(s.scene, tmp_path, pld_ir)
        return [np.array([(p[:, :2].min(0) + p[:, :2].max(0)) / 2 for _, p, _ in ink(ev, f)]) for f in (1, 3, 5, 7, 11)]

    as_ever = film(None)
    for was, now in zip(as_ever, film(lambda x: x.animate.scale(1 + 1e-7)), strict=True):
        np.testing.assert_allclose(now, was, atol=1e-4)
    end, turned = as_ever[-1], film(lambda x: P.Rotate(x, 1.))[-1]
    middle = (end.min(0) + end.max(0)) / 2
    c, s = np.cos(1.), np.sin(1.)
    np.testing.assert_allclose(turned, (end - middle) @ np.array([[c, s], [-s, c]]) + middle, atol=1e-4)


@pytest.mark.parametrize("where, starts, ends", [
    # what each piece comes out of, and where it goes, from the back to the front
    ("together", (0, .5, 0, .5), (-1, -2, -3, -4)),
    ("a layer", (0, .5, 0, .5), (-1, -2, -3, -4)),
    ("around another", (0, 0, 5, .5, .5), (-1, -3, 5, -2, -4)),  # each over the one it comes out of
    ("the other way round", (.5, .5, 0, 0), (-2, -4, -1, -3)),  # as they lay
])
def test_the_pieces_of_a_group_lie_in_the_order_of_the_new_one(where, starts, ends, release, tmp_path, pld_ir):
    def at(x):
        return sq(fill_opacity=.5).shift(x * RIGHT)

    s, first, second = Film(), at(0), at(.5)
    s.scene.add(*{"a layer": lambda: [P.Layer(first, second)], "around another": lambda: [first, at(5), second],
                  "the other way round": lambda: [second, first]}.get(where, lambda: [first, second])())
    s.play(P.ReplacementTransform(P.VGroup(P.VGroup(first, second)), P.VGroup(P.VGroup(at(-1), at(-2)), P.VGroup(at(-3), at(-4)))))
    s.rest()
    ev, a, b = _run(s.scene, tmp_path, pld_ir), np.array(starts), np.array(ends)
    during, after = ([(p[:, 0].min() + p[:, 0].max()) / 2 for _, p, _ in ink(ev, f)] for f in (1, s.at))
    np.testing.assert_allclose(after, b, atol=1e-5)
    np.testing.assert_allclose(during, a + (during[0] - a[0]) / (b[0] - a[0]) * (b - a), atol=1e-5)
