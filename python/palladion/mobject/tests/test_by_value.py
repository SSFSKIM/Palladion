"""A place, a turn and a size by a value: the same script with a value and with the number it has at an instant say the
same, of what is drawn and of what is read, whatever the object and the order of the edits.

`film(value)` is written once and run twice: with `a + b * k.value`, and with the number for each value `k` is taken to.
The numbers are the oracle, since every edit by a number goes into the points as Manim's does."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.core import Group
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import Owner

AT = (1.0, 0.2, -0.7, 2.3)


def path():
    return P.VMobject(stroke_width=3).set_points_as_corners([(0, 0, 0), (1.2, .3, 0), (.9, 1.1, 0), (-.2, .7, 0)])


def owned():
    g = Group()
    g.translation, g.angle, g.scale = (.4, -.3, 0.), .5, (1.3, 1.3, 1.3)
    return Owner(g, P.Square(.8).shift(.3 * P.RIGHT), P.Line(P.ORIGIN, (1, .4, 0)))


KINDS = {
    "square": lambda: P.Square(1.1).shift((.3, -.2, 0)),
    "circle": lambda: P.Circle(.6),
    "triangle": lambda: P.Triangle().shift(.4 * P.RIGHT),
    "path": path,
    "line": lambda: P.Line((-.3, 0, 0), (1, .6, 0)),
    "arrow": lambda: P.Arrow((-1, 0, 0), (1, .5, 0), buff=0),
    "group": lambda: P.VGroup(P.Square(.7), P.Circle(.4).shift(P.RIGHT), path().scale(.5).shift(P.UP)),
    "group in a group": lambda: P.VGroup(P.Triangle(), P.VGroup(P.Square(.4), P.Dot()).shift(P.UL)),
    "owner": owned,
}
PATHS = ("square", "circle", "triangle", "path", "line")


def edits(rng, kind):
    """A list of `(name, numbers)`: each number a pair `(a, b)` for `a + b k`, `b` 0 where the script gives a number."""
    def some(lo, hi, live=.6):
        a = float(np.round(rng.uniform(lo, hi), 2))
        return a, float(np.round(rng.uniform(-.5, .5), 2)) * bool(rng.random() < live)

    def size():
        a, b = some(.6, 1.6)
        return max(a, .6), b / 4

    out = []
    names = ["rotate", "rotate_about", "rotate_edge", "scale", "scale_about", "shift", "move_to", "next_to", "set_width",
             "align_to", "set_x", "flip"]
    if kind != "arrow":  # a tip that was stretched is put back about the middle of its back, not half way round it
        names.append("stretch")
    for _ in range(rng.integers(3, 8)):
        name = str(rng.choice(names))
        out.append((name, [size()] if name in ("scale", "set_width", "scale_about", "stretch") else [some(-2, 2)]
                    if name.startswith(("rotate", "set_x")) else [], [some(-2, 2), some(-2, 2)]))
    return out


def make(kind, script, value):
    """`kind` after `script`, whose numbers are `value(a, b)`; and what it was read as after each edit."""
    x, reads = KINDS[kind](), []
    for name, first, at in script:
        first, at = [value(*v) for v in first], [*(value(*v) for v in at), 0.]
        by = P.Dot((.7, -.4, 0)) if name in ("next_to", "align_to") else None
        {"rotate": lambda: x.rotate(first[0]), "rotate_about": lambda: x.rotate(first[0], about_point=at),
         "rotate_edge": lambda: x.rotate(first[0], about_edge=P.LEFT), "scale": lambda: x.scale(first[0]),
         "scale_about": lambda: x.scale(first[0], about_point=at), "shift": lambda: x.shift(at),
         "move_to": lambda: x.move_to(at), "next_to": lambda: x.next_to(by, P.UP, buff=.1),
         "set_width": lambda: x.set_width(first[0]), "align_to": lambda: x.align_to(by, P.DOWN),
         "set_x": lambda: x.set_x(first[0]), "flip": lambda: x.flip(),
         "stretch": lambda: x.stretch(first[0], 1)}[name]()
        reads += [x.get_center(), x.get_corner(P.UR), (x.width, x.height, 0.)]
        if kind in PATHS:
            reads += [x.get_start(), x.get_end(), x.points[1]]
            try:
                reads += [x.point_from_proportion(.3), (x.get_arc_length(), 0., 0.)]
            except DiagnosticError as e:  # where a value stretches it, what share of its length a point is changes
                assert "needs this path's control points as numbers" in str(e)
                reads += [None, None]
    return x, reads


def drawn(ev, x, frame):
    return [ev.points(m.node.key, frame) for m in x.get_family() if len(getattr(m, "_pts", ()))]


def key(x, name):
    for i, m in enumerate(x.get_family()):
        if m.node is not None:
            m.node.key = f"{name}{i}"
    return x


@pytest.mark.parametrize("kind", KINDS)
@pytest.mark.parametrize("seed", range(30))
def test_a_value_says_what_its_number_says(pld_ir, kind, seed):
    rng = np.random.default_rng([seed, list(KINDS).index(kind)])
    script = edits(rng, kind)
    k = P.ValueTracker(AT[0])
    while True:  # a lean is refused, by name, and by a value only: numbers bend the points
        try:
            x, reads = make(kind, script, lambda a, b: a + b * k.value if b else a)
            break
        except TypeError as e:
            assert "shear" in str(e) and any(n in ("stretch", "flip") for n, *_ in script), (e, script)
            script = script[:-1]
    s = P.Scene(fps=10)
    marks = [P.Dot(radius=.01, key=f"read{i}").move_to(r) for i, r in enumerate(reads) if r is not None]
    s.add(k, key(x, "x"), *marks)
    for v in AT[1:]:
        s.play(k.animate(run_time=.1).set_value(v))
    s.wait(.2)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for frame, v in enumerate(AT):
        want, read = make(kind, script, lambda a, b: a + b * v)
        for a, b in zip(drawn(ev, x, frame), drawn(Evaluated(pld_ir.exe, still(want), pld_ir.tmp, "still"), want, 0), strict=True):
            np.testing.assert_allclose(a[:, :2], b[:, :2], atol=1e-5, err_msg=f"{script} at {v}")
        for i, r in ((i, r) for i, (r, known) in enumerate(zip(read, reads, strict=True)) if known is not None):
            p = ev.points(f"read{i}", frame)
            np.testing.assert_allclose(((p.min(0) + p.max(0)) / 2)[:2], np.asarray(r, float)[:2], atol=1e-5,
                                       err_msg=f"read {i} of {script} at {v}")


def with_a_line(x):
    return x.start_new_path((1, 1, 0)).add_line_to((2, 1, 0)).add_line_to((2, 2, 0))


PATH_EDITS = {
    "line": lambda x: x.add_line_to((2, -1, 0)), "new path": with_a_line, "close": lambda x: (with_a_line(x).close_path(), x)[1],
    "smooth": lambda x: with_a_line(x).make_smooth(), "jagged": lambda x: with_a_line(x).make_jagged(),
    "reverse": lambda x: with_a_line(x).reverse_points(), "curves": lambda x: (x.insert_n_curves(3), x)[1],
    "append": lambda x: (x.append_vectorized_mobject(P.Circle(.3)), x)[1], "repeat": lambda x: x.repeat(2),
    "smooth curve": lambda x: x.add_smooth_curve_to((2, 2, 0)), "corners": lambda x: x.add_points_as_corners([(2, 1), (0, 1)]),
    "a part": lambda x: x.get_subcurve(.2, .7), "anew": lambda x: x.set_points_as_corners([(0, 0), (1, 1), (0, 2)]),
    "mapped": lambda x: x.apply_function(lambda p: p * (1 + .1 * p[0])),
    "rounded": lambda x: x.round_corners(.1), "by ends": lambda x: (x.set_points_by_ends((0, 1, 0), (2, 1, 0), path_arc=.5), x)[1],
}
MADE = {"rounded": lambda: P.Polygon((0, 0), (1.2, .1), (1.1, .9), (.2, .7)), "by ends": lambda: P.Line((0, 0), (1, .4), path_arc=.5)}


@pytest.mark.parametrize("name", PATH_EDITS)
def test_the_outline_is_edited_under_a_turn_and_a_size_by_a_value(pld_ir, name):
    """Points are the scene's, so what the script adds stands where it says at every value."""
    def film(value):
        x = MADE.get(name, path)().rotate(value(.3, .4), about_point=(1, 0, 0)).scale(value(1.1, .2))
        return PATH_EDITS[name](x).shift((value(0, .5), 0, 0))

    k = P.ValueTracker(AT[0])
    s = P.Scene(fps=10)
    s.add(k, key(film(lambda a, b: a + b * k.value), "x"))
    for v in AT[1:]:
        s.play(k.animate(run_time=.1).set_value(v))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for frame, v in enumerate(AT):
        want = Evaluated(pld_ir.exe, still(film(lambda a, b: a + b * v)), pld_ir.tmp, "still")
        np.testing.assert_allclose(ev.points("x0", frame)[:, :2], want.points("y0", 0)[:, :2], atol=1e-5, err_msg=f"at {v}")


PART_EDITS = {"turn": lambda x, v: x.rotate(.2 + v), "turn about": lambda x, v: x.rotate(.2 + v, about_point=(.4, -.3, 0)),
              "size": lambda x, v: x.scale(1.2 + .2 * v), "place": lambda x, v: x.shift((v / 2, .3, 0)),
              "turn, then size and place": lambda x, v: x.rotate(v).scale(1.2 + .2 * v, about_point=(1, 0, 0)).shift((.2, v, 0)),
              "turn, then turn": lambda x, v: x.rotate(v).rotate(.7, about_point=(1, 1, 0))}


MIRRORS = {"turned over": (lambda x, v: x.flip(), None),
           "turned over and round by a value": (lambda x, v: x.flip().rotate(v), None),
           "sized by a value and turned over": (lambda x, v: x.scale(1.2 + .2 * v).flip().rotate(v), None),
           "turned over after": (None, lambda x, v: x.flip(P.RIGHT, about_point=(0, .5, 0))),
           "by its size": (lambda x, v: x.stretch(-1, 0), None),
           "by its size, turned by a value": (lambda x, v: x.stretch(-1, 0).rotate(v), None),
           "by its size, turned by a value after": (lambda x, v: x.stretch(-1, 1), lambda x, v: x.rotate(v, about_point=(1, 0, 0))),
           "twice, turned by a value": (lambda x, v: x.stretch(-1, 0).stretch(-1, 1).rotate(v), None)}


@pytest.mark.parametrize("mirror", MIRRORS)
@pytest.mark.parametrize("edit", PART_EDITS)
def test_a_part_of_a_mirrored_owner_is_turned_the_way_the_scene_says(pld_ir, edit, mirror):
    """In a mirror a turn goes the other way round: the part's own node has to be given that one."""
    def film(value):
        x, (before, after) = owned(), MIRRORS[mirror]
        if before is not None:
            before(x, value)
        PART_EDITS[edit](x[0], value)
        return x if after is None else after(x, value)

    k = P.ValueTracker(AT[0])
    x, s = key(film(k.value), "x"), P.Scene(fps=10)
    s.add(k, x)
    for v in AT[1:]:
        s.play(k.animate(run_time=.1).set_value(v))
    s.play(P.Rotate(x[0], 1.), run_time=.2)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for frame, v in enumerate(AT):
        want = film(v)
        for a, b in zip(drawn(ev, x, frame), drawn(Evaluated(pld_ir.exe, still(want), pld_ir.tmp, "still"), want, 0), strict=True):
            np.testing.assert_allclose(a[:, :2], b[:, :2], atol=1e-5, err_msg=f"at {v}")
    last = film(AT[-1])
    last[0].rotate(1.)
    np.testing.assert_allclose(drawn(ev, x, 5)[0][:, :2], drawn(Evaluated(pld_ir.exe, still(last), pld_ir.tmp, "still"), last, 0)[0][:, :2],
                               atol=1e-5)


def test_an_arrow_meets_what_a_value_sizes(pld_ir):
    k = P.ValueTracker(1.)
    x = P.Square(1.).scale(k.value)
    s = P.Scene(fps=10)
    s.add(k, x, key(P.Arrow((3, 0, 0), x, buff=0), "a"))
    s.play(k.animate(run_time=.1).set_value(2.))
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert [ev.points("a1", i)[:, 0].min() for i in (0, 1)] == pytest.approx([.5, 1.])


PLAYS = {"to": lambda x, at, by: x.animate.move_to(at), "shift": lambda x, at, by: x.animate.shift(at), "turn": lambda x, at, by: P.Rotate(x, by),
         "turn about": lambda x, at, by: P.Rotate(x, by, about_point=at), "size": lambda x, at, by: x.animate.scale(1 + by / 4),
         "size about": lambda x, at, by: x.animate.scale(1 + by / 4, about_point=at), "chain": lambda x, at, by: x.animate.rotate(by).shift(at),
         "next to": lambda x, at, by: x.animate.next_to(P.Dot(at), P.UP), "along": lambda x, at, by: P.MoveAlongPath(x, P.Line((0, 0, 0), at))}


def played(seed, kind, k, live=True, plays=(*PLAYS, "value")):
    """A scene of four plays of `kind`, or of a group that holds it, which `k` places, turns or sizes, or (`live` False)
    the number it starts as."""
    rng = np.random.default_rng([seed, list(KINDS).index(kind)])
    value = k.value if live else AT[0]
    x = KINDS[kind]()
    for name in rng.choice(["turn", "size", "place"], int(rng.integers(1, 3)), replace=False):
        at = tuple(np.round(rng.uniform(-1, 1, 2), 2))
        about = (at, None, (.4, -.3, 0))[rng.choice(3, p=(.6, .2, .2))]  # its own middle, or the origin of `owned`'s node
        x = {"turn": lambda: x.rotate(.3 + value, about_point=about), "size": lambda: x.scale(1.2 + .2 * value, about_point=about),
             "place": lambda: x.shift((value / 2, at[0], 0))}[name]()
    x, s, said = key(x, "x"), P.Scene(fps=10), []
    g = (P.VGroup if isinstance(x, P.VMobject) else P.Group)(x, P.Dot((1, 1, 0)))
    s.add(k, g)
    for name in rng.choice([n for n in plays if kind != "arrow" or "size" not in n], 4):  # its tips keep their size
        at, by = (*np.round(rng.uniform(-2, 2, 2), 2), 0.), float(np.round(rng.uniform(-1.5, 1.5), 2))
        of = g if name != "value" and rng.random() < .3 else x
        said.append(str(name) + " of the group" * (of is g))
        s.play(k.animate.set_value(by) if name == "value" else PLAYS[name](of, at, by), run_time=.2)
    return s, x, said


@pytest.mark.parametrize("kind", KINDS)
@pytest.mark.parametrize("seed", range(12))
def test_plays_do_to_it_what_they_do_to_its_number(pld_ir, kind, seed):
    (s, x, said), (t, y, _) = (played(seed, kind, P.ValueTracker(AT[0]), live, tuple(PLAYS)) for live in (True, False))
    a, b = (Evaluated(pld_ir.exe, scene, pld_ir.tmp, name) for scene, name in ((s, "value"), (t, "number")))
    for f in range(len(a.frames)):
        for p, q in zip(drawn(a, x, f), drawn(b, y, f), strict=True):
            np.testing.assert_allclose(p, q, atol=1e-6, err_msg=f"{said} at {f}")


@pytest.mark.parametrize("kind", KINDS)
@pytest.mark.parametrize("seed", range(12))
def test_after_plays_it_is_read_and_copied_where_it_stands(pld_ir, kind, seed):
    """What Python answers after a few plays is what is drawn then; and a copy made there goes on as the original does."""
    k = P.ValueTracker(AT[0])
    s, x, said = played(seed, kind, k)
    read, y, frame = np.array([x.get_corner(P.UL), x.get_corner(P.DR)]), key(x.copy(), "y"), 8
    s.play(P.Add(y))
    s.wait(.1)
    s.play(k.animate.set_value(.4), run_time=.2)
    s.play(k.animate.set_value(-1.), run_time=.2)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    ends = np.concatenate([p[[i for i in range(len(p)) if i % 4 in (0, 3)], :2] for p in drawn(ev, x, frame)])
    np.testing.assert_allclose(read[:, :2], [[ends[:, 0].min(), ends[:, 1].max()], [ends[:, 0].max(), ends[:, 1].min()]], atol=1e-5,
                               err_msg=str(said))
    for f in range(frame, len(ev.frames)):
        for a, b in zip(drawn(ev, x, f), drawn(ev, y, f), strict=True):
            np.testing.assert_allclose(a, b, atol=1e-6, err_msg=f"{said} at {f - frame}")


FIRST = {"a shift": lambda x, dot: x.animate.shift((.5, .2, 0)), "a fade from beside": lambda x, dot: P.FadeIn(x, shift=(0, .5, 0)),
         "a fade that grows": lambda x, dot: P.FadeIn(x, scale=.5), "growing": lambda x, dot: P.GrowFromPoint(x, (1, 1, 0)),
         "an accent": lambda x, dot: P.Indicate(x), "a swap": lambda x, dot: P.Swap(x, dot)}


@pytest.mark.parametrize("second", ["to", "shift", "turn about", "size about", "next to"])
@pytest.mark.parametrize("first", FIRST)
@pytest.mark.parametrize("edit", [lambda x, v: x.rotate(.2 + v, about_point=(.4, -.3, 0)),
                                  lambda x, v: x.scale(1.2 + .2 * v, about_point=(.4, -.3, 0))], ids=["turned", "sized"])
@pytest.mark.parametrize("kind", ["owner", "line"])
def test_what_a_value_turns_about_its_nodes_origin_is_moved_twice(pld_ir, kind, edit, first, second):
    """Its place is a number until it is moved by its middle: what plays before that has to leave the place to it."""
    def film(value):
        k = P.ValueTracker(AT[0])
        x, dot = key(edit(KINDS[kind](), k.value if value else AT[0]), "x"), P.Dot((1, 1, 0))
        g, s = P.Group(x, dot), P.Scene(fps=10)
        s.add(k, dot, *([] if "fade" in first or first == "growing" else [x]))
        s.play(FIRST[first](x, dot), run_time=.2)
        s.play(PLAYS[second](g, (1, -1, 0), .8), run_time=.2)
        s.wait(.1)
        return Evaluated(pld_ir.exe, s, pld_ir.tmp, "value" if value else "number"), x

    (a, x), (b, y) = film(True), film(False)
    for f in range(len(a.frames)):
        for p, q in zip(drawn(a, x, f), drawn(b, y, f), strict=True):
            np.testing.assert_allclose(p, q, atol=1e-6, err_msg=f"at {f}")


def test_a_move_by_the_middle_names_the_move_that_left_a_number():
    k = P.ValueTracker(AT[0])
    x, s = owned().rotate(k.value, about_point=(.4, -.3, 0)), P.Scene(fps=10)
    s.add(k, x)
    s.play(P.MoveAlongPath(x, P.Line((0, 0, 0), (1, 1, 0)), suspend_mobject_updating=False), run_time=.2)
    s.play(x.animate.next_to((1, 1, 0)), run_time=.2)
    with pytest.raises(NotImplementedError, match=r"test_by_value\.py.*moves .* by its middle.*MoveAlongPath left"):
        s.to_wire()


def still(x):
    s = P.Scene(fps=10)
    s.add(key(x, "y"))
    s.wait(.1)
    return s


@pytest.mark.parametrize("chain, steps", [
    (lambda a: a.rotate(.5).scale(1.2), (.5, 1.2, 0)), (lambda a: a.rotate(-1.).scale(2, about_edge=P.LEFT), (-1., 2, -1)),
], ids=["about its middle", "about its edge"])
def test_a_turn_and_then_a_size_in_one_animation_of_a_path_whose_points_are_values(pld_ir, tmp_path, chain, steps):
    """The size is about the box of the turned points as the animation starts, and the points go on following."""
    k, (angle, size, side) = P.ValueTracker(2.), steps
    x, s = P.Polygon((0, 0, 0), (k.value, 0, 0), (0, 1, 0), key="x"), P.Scene(fps=10)
    s.add(x)
    s.play(k.animate.set_value(1.), run_time=.2)
    s.play(chain(x.animate), run_time=.2)
    s.play(k.animate.set_value(3.), run_time=.2)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)

    def corners(v):
        return np.array([(0, 0), (v, 0), (0, 1)], dtype=float)

    turn = np.array([[np.cos(angle), np.sin(angle)], [-np.sin(angle), np.cos(angle)]])
    P0 = corners(1.)
    c = (P0.min(0) + P0.max(0)) / 2
    P1 = (P0 - c) @ turn + c
    about = (P1.min(0) + P1.max(0)) / 2
    if side:
        about[0] = P1[:, 0].min()
    for frame, v in ((4, 1.), (len(ev.frames) - 1, 3.)):
        want = size * ((corners(v) - c) @ turn + c - about) + about
        np.testing.assert_allclose(ev.points("x", frame)[::4, :2], want, atol=1e-6)
