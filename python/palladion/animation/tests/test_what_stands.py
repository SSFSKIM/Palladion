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


def _run(scene, tmp_path, pld_ir):
    scene.to_wire()  # what is refused by name raises here
    return run(scene, tmp_path, pld_ir)


def _box(ev, frame, x):
    points = np.concatenate([p for _, p, _ in ink(ev, frame, x)])
    return np.array([points[:, :2].min(0), points[:, :2].max(0)])


def _looks(ev, frame, x) -> list:
    """How each outline of `x` is painted, from the back; what a text draws of one paint, a run or its letters, once."""
    looks = [np.round(np.array(look[:9], float), 3).tolist() for _, _, look in ink(ev, frame, x)]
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
    return _marked(ev, s.at + 1, marks), said, ev, s.at + 1, x


EDITS = {
    "shift": (lambda x: x.shift(RIGHT), lambda b: b + [1, 0]),
    "scale": (lambda x: x.scale(2), lambda b: b.mean(0) + 2 * (b - b.mean(0))),
    "next_to": (lambda x: x.next_to(P.ORIGIN, UP, buff=0), lambda b: b - [b.mean(0)[0], b[0, 1]]),
}


def _asked(tmp_path, pld_ir, make, k: int) -> int:
    """Asks all of thing `k`, and how many of that is refused."""
    refused = 0
    try:
        box, said, ev, frame, x = _shown(tmp_path, pld_ir, make, k)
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
        assert sorted(_looks(there, s.at + 1, copy)) == sorted(_looks(ev, frame, x))
    return refused


@pytest.mark.parametrize("name", HISTORIES)
def test_a_line_and_a_copy_and_an_edit_say_what_the_film_draws(name, release, tmp_path, pld_ir):
    for k in range(len(HISTORIES[name](Film()))):
        refused = _asked(tmp_path, pld_ir, HISTORIES[name], k)
        assert refused == 0 or k and refused == 1, f"thing {k}"  # (sizing one part that holds more than its own is refused)


def _random(seed: int):
    def leaf(r):
        x = r.choice([lambda: sq(r.uniform(.4, 1.2)), lambda: ci(r.uniform(.2, .6)), lambda: P.Triangle(fill_opacity=1)])()
        return x.set_color(r.choice([P.RED, P.GREEN, P.BLUE, P.YELLOW])).shift((r.uniform(-2, 2), r.uniform(-1.5, 1.5), 0))

    def thing(r, depth=0):
        return leaf(r) if depth == 2 or r.random() < .5 - .4 * (not depth) else P.VGroup(*(thing(r, depth + 1) for _ in range(r.randint(1, 3))))

    def make(s):
        r = random.Random(seed)
        s.scene.add(a := thing(r))

        def one():
            return a[r.randrange(len(a))] if isinstance(a, P.VGroup) and r.random() < .4 else a

        for _ in range(r.randint(2, 4)):
            x = one()
            s.to(x, thing(r), *([x.animate.shift(UP)] if r.random() < .2 else ()))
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
