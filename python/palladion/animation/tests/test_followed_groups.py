"""What `always` says of the place of a group is said of the scene, however the group has been turned, sized or stretched since:
as of one thing. Asked of the frames that the engine draws, and of what a line of the script reads."""

import math
import random

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation.tests.golden import Evaluated

LINEAR = {"rate_func": R.linear}


def corner(x=0., **kw):
    """A right triangle, which looks another way at each turn."""
    return P.Polygon((x, 0, 0), (x + 2, 0, 0), (x, 1, 0), **kw)


def middle(points) -> np.ndarray:
    return (points.min(axis=0) + points.max(axis=0)) / 2


def seen(ev, key, f) -> np.ndarray:
    return ev.points(key, f)[::4, :2]


def read(mob) -> np.ndarray:
    return np.asarray(mob.get_vertices(), float)[:, :2]


# -- the words, the turns and what is turned --------------------------------------------------------------
KINDS = {  # `(what the word is said of, what is on screen, the thing looked at)`
    "one thing": lambda a: (a, a),
    "a group": lambda a: (P.VGroup(a, corner(3)),) * 2,
    "a group in a group": lambda a: (P.VGroup(P.VGroup(a, corner(3)), corner(6)),) * 2,
    "a layer in a group": lambda a: (P.VGroup(P.Layer(a, corner(3)), corner(6)),) * 2,
    "a group in a layer": lambda a: (g := P.VGroup(a, corner(3)), P.Layer(g).rotate(.4).shift(P.UP)),
}
WORDS = {  # `(the word by the value and by the dot, where the group goes as the value goes by one and the dot goes along)`
    "set_x": (lambda g, v, d: g.set_x(v), (1, 0)),
    "set_y": (lambda g, v, d: g.set_y(2 * v), (0, 2)),
    "move_to": (lambda g, v, d: g.move_to((v, -v, 0)), (1, -1)),
    "shift": (lambda g, v, d: g.shift((0, v, 0)), (0, 1)),
    "next_to": (lambda g, v, d: g.next_to(d, P.UR), (1, 0)),
}
TURNS = {
    "rotate": lambda s, g: [g.animate(**LINEAR).rotate(.7)],
    "Rotate": lambda s, g: [P.Rotate(g, .7, **LINEAR)],
    "turn_to": lambda s, g: [g.animate(**LINEAR).turn_to(.7)],
    "scale": lambda s, g: [g.animate(**LINEAR).scale(2)],
    "stretch": lambda s, g: [g.animate(**LINEAR).stretch(2, 0)],
    "a chain": lambda s, g: [g.animate(**LINEAR).shift(P.UP).rotate(.5).scale(.5)],
    "one after another": lambda s, g: [P.Succession(g.animate(run_time=.5, **LINEAR).rotate(.5), g.animate(run_time=.5, **LINEAR).scale(2))],
    "a line": lambda s, g: g.rotate(.7).scale(2),
}


@pytest.mark.parametrize("turn", TURNS)
@pytest.mark.parametrize("at_line", [False, True], ids=["said first", "said after a play"])
def test_it_goes_as_one_that_follows_nothing_and_is_carried(pld_ir, tmp_path, turn, at_line) -> None:
    """The same group stands still beside it; the value goes on while the group is turned, and after that."""
    s, its = P.Scene(fps=10), []
    v, d = P.ValueTracker(0.), P.Dot((0, 1, 0))
    s.add(v, d)
    if at_line:
        s.wait(.1)
    for kind, make in KINDS.items():
        for word, (say, way) in WORDS.items():
            key = f"{kind}, {word}"
            (g, top), (still, other) = make(corner(key=key)), make(corner(key=key + ", still"))
            s.add(top, other)
            say(g.always, v.get_value(), d)
            say(still, 0, d)
            its.append((key, g, still, np.array(way)))
    lines = turn == "a line"
    s.play(v.animate(**LINEAR).set_value(1), d.animate(**LINEAR).shift(P.RIGHT))
    for g in [x for _, g, still, _ in its for x in (g, still)] if lines else ():
        TURNS[turn](s, g)
    s.play(v.animate(**LINEAR).set_value(2), d.animate(**LINEAR).shift(P.RIGHT),
           *[a for _, g, still, _ in its for x in (g, still) if not lines for a in TURNS[turn](s, x)])
    s.play(v.animate(**LINEAR).set_value(3), d.animate(**LINEAR).shift(P.RIGHT))
    s.wait(.2)
    ev, first = Evaluated(pld_ir, s, tmp_path), int(at_line)
    for key, _, _, way in its:
        for f in range(0, 31, 3):
            np.testing.assert_allclose(seen(ev, key, first + f), seen(ev, key + ", still", first + f) + f / 10 * way, atol=1e-6, err_msg=f"{key} at {f}")


@pytest.mark.parametrize("turn", TURNS)
def test_a_line_reads_it_where_it_is(turn) -> None:
    for kind, make in KINDS.items():
        for word, (say, way) in WORDS.items():
            if word == "next_to":  # what follows another thing is known to the build alone
                continue
            s, v = P.Scene(fps=10), P.ValueTracker(0.)
            a, b = corner(), corner()
            (g, top), (still, other) = make(a), make(b)
            s.add(v, top, other)
            say(g.always, v.get_value(), None)
            say(still, 0, None)
            s.wait(.1)
            for x in (g, still):
                if turn == "a line":
                    TURNS[turn](s, x)
                else:
                    s.play(*TURNS[turn](s, x))
            s.play(v.animate.set_value(3))
            np.testing.assert_allclose(read(a), read(b) + 3 * np.array(way), atol=1e-6, err_msg=f"{kind}, {word}")


# -- what else a value does to it, and what its parts do ---------------------------------------------------
def quad(**kw):
    return P.Polygon((0, 0, 0), (2, 0, 0), (2, 1, 0), (0, 1, 0), **kw)


@pytest.mark.parametrize("words", ["rolls", "turns and is placed", "is placed and grows"])
@pytest.mark.parametrize("turn", ["scale", "rotate", "a chain", "set_x"])
def test_a_wheel_that_a_value_rolls_goes_as_far_whatever_its_size(pld_ir, tmp_path, words, turn) -> None:
    """Two bars, against one thing that has the corners of both."""
    s, v = P.Scene(fps=10), P.ValueTracker(0.)
    one, g = quad(key="one"), P.VGroup(P.Line((0, 0, 0), (2, 0, 0), key="low"), P.Line((2, 1, 0), (0, 1, 0), key="high"))
    s.add(v, one, g)
    x = v.get_value()
    for m in (one, g):
        if words == "rolls":
            m.always.set_x(x)
            m.always.rotate(-x)
        elif words == "turns and is placed":
            m.always.rotate(x)
            m.always.move_to((x, 2 * x, 0))
        else:
            m.always.set_x(x)
            m.always.scale(1 + x / 2)
    s.play(v.animate(**LINEAR).set_value(1))
    s.play(v.animate(**LINEAR).set_value(1.7), *[a for m in (one, g) for a in (
        [m.animate(**LINEAR).set_x(1)] if turn == "set_x" else TURNS[turn](s, m))])
    s.play(v.animate(**LINEAR).set_value(3))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in range(0, 31, 2):
        low, high = (ev.points(k, f)[[0, -1], :2] for k in ("low", "high"))
        np.testing.assert_allclose(np.concatenate([low, high]), seen(ev, "one", f), atol=1e-6, err_msg=str(f))


def film(pld_ir, tmp_path, say):
    """`a` and `b` in the group `g`, and two values that go to 2 one after the other: the way of `a` and of `b` by each."""
    s, v, w = P.Scene(fps=10), P.ValueTracker(0.), P.ValueTracker(0.)
    a, b = corner(key="a"), corner(3, key="b")
    g = P.VGroup(a, b)
    s.add(v, w, g)
    say(s, g, v.get_value(), w.get_value())
    s.wait(.1)
    s.play(v.animate.set_value(2))
    s.play(w.animate.set_value(2))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    n = len(ev.frames)
    at = [[seen(ev, k, f).mean(axis=0) for k in "ab"] for f in (n - 23, n - 13, n - 3)]
    return [[tuple(np.round(q - p, 5) + 0.) for p, q in zip(x, y)] for x, y in zip(at, at[1:])]


def turned(s, g, by=.7) -> None:
    s.play(g.animate.rotate(by))


ALONG = (2 * math.cos(.7), 2 * math.sin(.7))
UP = (-2 * math.sin(.7), 2 * math.cos(.7))
STILL = [(0, 0), (0, 0)]


def test_what_is_said_of_a_part_alone_turns_with_the_group(pld_ir, tmp_path) -> None:
    def say(s, g, v, w):
        g.always.set_x(v)
        g[0].always.set_y(w)
        turned(s, g)

    by_v, by_w = film(pld_ir, tmp_path, say)
    np.testing.assert_allclose(by_v, [(2, 0)] * 2, atol=1e-5)
    np.testing.assert_allclose(by_w, [UP, (0, 0)], atol=1e-5)


def test_of_two_parts_that_each_go_their_own_way_beside_the_group_s(pld_ir, tmp_path) -> None:
    def say(s, g, v, w):
        g.always.set_x(v)
        g[0].always.set_y(w)
        g[1].always.set_y(-w)
        turned(s, g)

    by_v, by_w = film(pld_ir, tmp_path, say)
    np.testing.assert_allclose(by_v, [(2, 0)] * 2, atol=1e-5)
    np.testing.assert_allclose(by_w, [UP, np.negative(UP)], atol=1e-5)


def test_a_part_that_was_put_elsewhere_stays_there_and_the_others_go_on(pld_ir, tmp_path) -> None:
    def say(s, g, v, w):
        g.always.set_x(v)
        s.play(g[0].animate.set_x(-3))
        turned(s, g)

    np.testing.assert_allclose(film(pld_ir, tmp_path, say)[0], [(0, 0), (2, 0)], atol=1e-5)


def test_parts_that_were_moved_and_turned_by_themselves_and_one_after_another(pld_ir, tmp_path) -> None:
    def say(s, g, v, w):
        g.always.move_to((v, w, 0))
        s.play(g[0].animate.rotate(1).shift(P.UP))
        s.play(g.animate(lag_ratio=.5).rotate(.7))
        s.play(g[1].animate.scale(2))
        turned(s, g)

    np.testing.assert_allclose(film(pld_ir, tmp_path, say), [[(2, 0)] * 2, [(0, 2)] * 2], atol=1e-5)


def test_what_a_play_places_follows_no_more_on_the_axes_it_says(pld_ir, tmp_path) -> None:
    def say(s, g, v, w):
        g.always.move_to((v, w, 0))
        turned(s, g)
        s.play(g.animate.set_x(2))
        turned(s, g)

    np.testing.assert_allclose(film(pld_ir, tmp_path, say), [STILL, [(0, 2)] * 2], atol=1e-5)


def test_words_said_between_the_turns_and_ones_that_hold_a_value_back(pld_ir, tmp_path) -> None:
    def say(s, g, v, w):
        g.always.set_x(P.where(v > 1., 1., v))
        turned(s, g)
        g.always.set_y(P.where(w < 1., 1., w))
        turned(s, g)

    np.testing.assert_allclose(film(pld_ir, tmp_path, say), [[(1, 0)] * 2, [(0, 1)] * 2], atol=1e-5)


def test_what_is_said_of_the_group_later_does_not_change_how_it_was_turned(pld_ir, tmp_path) -> None:
    """Each part is placed by its own word when the group is turned: that turns the way they go."""
    def say(s, g, v, w):
        g[0].always.set_x(v)
        g[1].always.set_x(v + 3)
        turned(s, g)
        g.always.shift((0, w, 0))

    np.testing.assert_allclose(film(pld_ir, tmp_path, say), [[ALONG] * 2, [(0, 2)] * 2], atol=1e-5)


def test_a_group_that_was_placed_in_one_that_is_turned_goes_with_that(pld_ir, tmp_path) -> None:
    def say(s, g, v, w):
        outer = P.VGroup(g, corner(6))
        s.add(outer)
        g.always.set_x(v)
        outer.always.shift((0, w, 0))
        turned(s, outer)
        s.play(g.animate.scale(2))

    np.testing.assert_allclose(film(pld_ir, tmp_path, say), [[ALONG] * 2, [(0, 2)] * 2], atol=1e-5)


def test_what_takes_the_place_of_a_part_and_what_stands_beside_one(pld_ir, tmp_path) -> None:
    s, v = P.Scene(fps=10), P.ValueTracker(0.)
    g = P.VGroup(corner(key="a"), corner(3, key="b"))
    beside = corner(key="beside")
    s.add(v, g, beside)
    g.always.set_x(v.get_value())
    beside.always.next_to(g[1], P.RIGHT)
    s.play(P.ReplacementTransform(g[0], corner(1, key="new")))
    turned(s, g)
    s.wait(.1)
    s.play(v.animate.set_value(2))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    for key in ("new", "b", "beside"):
        np.testing.assert_allclose(seen(ev, key, 32) - seen(ev, key, 20), [(2, 0)] * 3, atol=1e-6, err_msg=key)


def test_a_copy_follows_as_it_does(pld_ir, tmp_path) -> None:
    s, v = P.Scene(fps=10), P.ValueTracker(0.)
    g = P.VGroup(corner(), corner(3))
    s.add(v, g)
    g.always.set_x(v.get_value())
    other = g.copy()
    other[0].node.key = "other"
    s.add(other)
    turned(s, other)
    s.wait(.1)
    s.play(v.animate.set_value(2))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose(seen(ev, "other", 22) - seen(ev, "other", 10), [(2, 0)] * 3, atol=1e-6)


# -- random films --------------------------------------------------------------------------------------------
def spun(a) -> np.ndarray:
    return np.array([[math.cos(a), -math.sin(a)], [math.sin(a), math.cos(a)]])


HOWS = [  # `(as a script has it, as a number)`, of two values
    (lambda v, w: v, lambda v, w: v), (lambda v, w: 1 - 2 * w, lambda v, w: 1 - 2 * w), (lambda v, w: v * w, lambda v, w: v * w),
    (lambda v, w: P.where(v > 0., v, 0.), lambda v, w: max(v, 0.)), (lambda v, w: v + P.where(w > .5, .5, w), lambda v, w: v + min(w, .5))]


class Held:
    """A thing or a group as a model has it: its corners by key, and the ways that values take all of them, `(how, along)`: where
    a corner is, is its own place and each `how(values) * along`."""

    def __init__(self, mob, holder, at):
        self.mob, self.holder, self.at, self.ways, self.angle = mob, holder, at, [], 0.

    def off(self, values) -> np.ndarray:
        return sum((how(*values) * along for how, along in self.ways), np.zeros(2))

    def middle(self, values=None) -> np.ndarray:
        return middle(np.concatenate(list(self.at.values()))) + (0 if values is None else self.off(values))

    def own_middle(self) -> np.ndarray:
        """That of its box along its own axes, without what values add."""
        M = spun(self.angle)
        return M @ middle(np.concatenate(list(self.at.values())) @ M)

    def mapped(self, M, about) -> None:
        self.at = {k: (x - about) @ M.T + about for k, x in self.at.items()}

    def copy(self):
        out = Held(self.mob, self.holder, dict(self.at))
        out.ways, out.angle = list(self.ways), self.angle
        return out


class Film:
    """Things and groups that follow two values by words said first or at lines, moved by plays and lines meanwhile."""

    def __init__(self, seed: int):
        self.random, self.said, self.frames = random.Random(seed), [], []
        self.scene, self.values = P.Scene(fps=10), [0., 0.]
        self.trackers = P.ValueTracker(0.), P.ValueTracker(0.)
        self.scene.add(*self.trackers)
        self.its = [self._made(i, self.random.choice([1, 1, 2, 2, 3, 4, 5, 0])) for i in range(3)]
        for h in self.its:
            self.scene.add(h.holder or h.mob)
            self.word(h)

    def _made(self, i, kind) -> Held:
        at = {}

        def leaf(n):
            rnd, about = self.random, (self.random.uniform(-4, 4), self.random.uniform(-2, 2))
            pts = np.array([(about[0] + rnd.uniform(.3, 1.5) * math.cos(k * 1.25), about[1] + rnd.uniform(.3, 1.5) * math.sin(k * 1.25)) for k in range(5)])
            at[f"{i}{n}"] = pts
            return P.Polygon(*[(*p, 0) for p in pts], key=f"{i}{n}")

        holder = None
        if kind == 0:
            mob = leaf("a")
        elif kind == 1:
            mob = P.VGroup(leaf("a"), leaf("b"))
        elif kind == 2:
            mob = P.VGroup(P.VGroup(leaf("a"), leaf("b")), leaf("c"))
        elif kind == 3:
            mob = P.VGroup(P.Layer(leaf("a"), leaf("b")), leaf("c"))
        else:
            mob = P.VGroup(leaf("a"), leaf("b"))
            holder = P.Layer(mob) if kind == 4 else P.VGroup(mob, leaf("c"))
        self.said.append(f"{i} is {['one', 'a group', 'a group in it', 'a layer in it', 'a group in a layer', 'a group in a group'][kind]}")
        out = Held(mob, holder, {k: x for k, x in at.items() if kind != 5 or k[-1] != "c"})
        out.beside = {k: x for k, x in at.items() if k not in out.at}
        return out

    def name(self, h) -> int:
        return self.its.index(h) if h in self.its else len(self.its)

    # -- what a line says
    def word(self, h) -> None:
        rnd = self.random
        (say, how), axis = rnd.choice(HOWS), rnd.randint(0, 1)
        x, now = say(*(t.get_value() for t in self.trackers)), how(*self.values)
        word = rnd.choice(["set_x", "set_y", "move_to", "shift"])
        self.said.append(f"{self.name(h)}.always.{word} {HOWS.index((say, how))}")
        e, mid = np.eye(2), h.middle(self.values)
        if word == "shift":
            h.mob.always.shift((x, 0, 0) if axis == 0 else (0, x, 0))
            h.ways.append((how, e[axis]))
            return
        axes = {"set_x": [0], "set_y": [1], "move_to": [0, 1]}[word]
        if word == "move_to":
            h.mob.always.move_to((x, x, 0))
        else:
            getattr(h.mob.always, word)(x)
        self._put(h, axes, [now, now])
        for i in axes:
            h.at = {k: p - now * e[i] for k, p in h.at.items()}
            h.ways.append((how, e[i]))

    def _put(self, h, axes, to) -> None:
        """Placed on `axes`, where it goes by nothing any more."""
        off, mid = h.off(self.values), h.middle(self.values)
        for i in axes:
            shift = np.eye(2)[i] * (to[i] - mid[i] + off[i])
            h.at = {k: p + shift for k, p in h.at.items()}
        keep = np.array([i not in axes for i in range(2)], float)
        h.ways = [(how, along * keep) for how, along in h.ways]

    # -- a change: `(what the script calls, how it is at a share of the way with the values there)`
    def change(self, h):
        rnd, name = self.random, self.name(h)
        kinds = ["shift", "scale", "rotate", "rotate", "stretch", "set_x", "move_to"] + ["turn_to"] * (h.angle is not None)
        way = rnd.choice(kinds)
        part = rnd.choice(sorted(h.at)) if len(h.at) > 1 and way in ("shift", "rotate", "scale") and rnd.random() < .3 else None
        its = self._part(h, part) if part else h.mob
        self.said.append(f"{name}{f' part {part}' if part else ''}.{way}")
        start, values = h.copy(), list(self.values)
        points = {part: h.at[part]} if part else h.at
        c = middle(np.concatenate(list(points.values())))
        by = self._by(h, way, part)
        args = {"shift": lambda: ((*by, 0),), "move_to": lambda: ((*by, 0),), "turn_to": lambda: (h.angle + by,), "stretch": lambda: by}.get(way, lambda: (by,))()

        def then(p, now) -> Held:
            out = start.copy()
            if way == "shift":
                out.at.update({k: x + p * by for k, x in points.items()})
                return out
            if way in ("set_x", "move_to"):
                axes = [0] if way == "set_x" else [0, 1]
                to, off = np.array([by, by]) if way == "set_x" else by, start.off(values)
                mid = start.middle() + off
                for i in axes:  # from where it was as that began
                    out.at = {k: x + (off[i] + p * (to[i] - mid[i])) * np.eye(2)[i] for k, x in out.at.items()}
                keep = np.array([i not in axes for i in range(2)], float)
                out.ways = [(how, along * keep) for how, along in out.ways]
                return out
            if way == "stretch":
                M = np.eye(2)
                M[by[1], by[1]] = 1 + p * (by[0] - 1)
            else:
                M = np.eye(2) * (1 + p * (by - 1)) if way == "scale" else spun(p * by)
            about = start.own_middle() if way == "turn_to" else c
            out.at.update({k: (x - about) @ M.T + about for k, x in points.items()})
            if part is None and way in ("rotate", "turn_to") and out.angle is not None:
                out.angle += p * by
            if part is None and way == "stretch" or part and way == "rotate":
                out.angle = None
            return out

        return its, way, args, then

    def _part(self, h, key):
        return next(m for m in h.mob.get_family() if getattr(m.node, "key", None) == key)

    def _by(self, h, way, part):
        rnd = self.random
        if way in ("shift", "move_to"):
            return np.array([rnd.uniform(-1, 1), rnd.uniform(-1, 1)])
        if way == "stretch":
            return rnd.uniform(.6, 1.5), rnd.randint(0, 1)
        return {"scale": rnd.uniform(.6, 1.5), "set_x": rnd.uniform(-2, 2)}.get(way, rnd.uniform(-3, 3))

    # -- the script
    def line(self) -> None:
        i = self.random.randrange(3)
        if self.random.random() < .3:
            return self.word(self.its[i])
        its, way, args, then = self.change(self.its[i])
        getattr(its, way)(*args)
        self.its[i] = self._kept(self.its[i], then(1, self.values))

    def _kept(self, was, h) -> Held:
        h.beside = was.beside
        return h

    def play(self, last: bool) -> None:
        """Moves side by side, and values: beside the moves in the last play alone, for no line knows where that leaves a thing."""
        rnd, items, thens, placed = self.random, [], {}, set()
        for i in rnd.sample(range(3), rnd.randint(1, 3)) if last or rnd.random() < .7 else ():
            its, way, args, then = self.change(self.its[i])
            placed |= {i} if way in ("set_x", "move_to") else set()
            items.append(getattr(its.animate(run_time=1, rate_func=R.linear), way)(*args))
            thens[i] = then
        was, to = list(self.values), [rnd.uniform(-2, 2) if last or not items and rnd.random() < .7 else v for v in self.values]
        items += [t.animate(run_time=1, rate_func=R.linear).set_value(x) for t, x, v in zip(self.trackers, to, was) if x != v]
        self.said.append(f"beside values to {np.round(to, 2)}")
        self.scene.play(*(items or [P.Wait(1)]))
        for f in range(11):
            self.values = [a + f / 10 * (b - a) for a, b in zip(was, to)]
            its = [self._kept(h, thens[i](f / 10, self.values)) if i in thens else h for i, h in enumerate(self.its)]
            if f < 10:  # what is placed in a layer goes there from where the values have it by then: its end alone is asked for
                self.frames.append(self._shown([h for i, h in enumerate(its) if not (
                    i in placed and was != to and isinstance(h.holder, P.Layer))]))
        self.its = its

    def turn_holder(self) -> None:
        """What holds the followed group is turned: that turns the ways it goes."""
        rnd = self.random
        if not (its := [h for h in self.its if h.holder is not None]):
            return self.play(False)
        h, by, k = rnd.choice(its), rnd.uniform(-3, 3), 1.
        if rnd.random() < .4:
            by, k = 0., rnd.uniform(.6, 1.5)
        c = middle(np.concatenate([*(x + h.off(self.values) for x in h.at.values()), *h.beside.values()]))
        self.said.append(f"the holder of {self.name(h)} turns")
        turn = h.holder.animate(run_time=1, rate_func=R.linear)
        self.scene.play(turn.rotate(by) if by else turn.scale(k))
        for f in range(11):
            M, new = spun(f / 10 * by) * (1 + f / 10 * (k - 1)), h.copy()
            new.beside = {n: (x - c) @ M.T + c for n, x in h.beside.items()}
            new.mapped(M, c)
            new.ways = [(how, M @ along) for how, along in h.ways]
            new.angle = None if h.angle is None else h.angle + f / 10 * by
            its = [new if x is h else x for x in self.its]
            if f < 10:
                self.frames.append(self._shown(its))
        self.its = its

    def _shown(self, its) -> dict:
        return {k: p for h in its for k, p in ({n: x + h.off(self.values) for n, x in h.at.items()} | h.beside).items()}

    def write(self) -> None:
        for _ in range(8):
            if self.random.random() < .2:
                self.turn_holder()
            else:
                self.play(False)
            self.read()
            for _ in range(self.random.randint(0, 2)):
                self.line()
                self.read()
        self.play(True)
        self.scene.wait(.2)
        self.frames += [self._shown(self.its)] * 3  # the last is the film's end

    def read(self) -> None:
        for i, h in enumerate(self.its):
            got = np.asarray(h.mob.get_center(), float)[:2]
            np.testing.assert_allclose(got, h.middle(self.values), atol=1e-6, err_msg=self._story(f"the line reads {i}"))

    def _story(self, at) -> str:
        return f"{at}: " + "; ".join(self.said)

    def check(self, ev) -> None:
        assert len(self.frames) == len(ev.frames), self._story("frames")
        for f, at in enumerate(self.frames):
            for k, x in at.items():
                np.testing.assert_allclose(seen(ev, k, f), x, atol=1e-5, err_msg=self._story(f"{k} at frame {f}"))


def random_film(pld_ir, tmp_path, seed: int) -> None:
    f = Film(seed)
    f.write()
    f.check(Evaluated(pld_ir, f.scene, tmp_path))


@pytest.mark.parametrize("seed", range(24))
def test_a_random_film_shows_what_its_script_says(pld_ir, tmp_path, seed) -> None:
    random_film(pld_ir, tmp_path, seed)
