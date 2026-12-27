"""Random films of `turn_to`, `become(..., match_center=True)`, `GrowFromEdge(..., stretch=True)` and a share of an action's way,
against a model that is written apart from the package: every frame shows the points that the script says, and every read
at a line gives them too."""

import random

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import using_measure_provider
from palladion.text.tests.conftest import Letters
from palladion.turns import turn

D = np.pi / 180
EDGES = {"DOWN": (0, -1), "UP": (0, 1), "LEFT": (-1, 0), "RIGHT": (1, 0)}


def middle(points) -> np.ndarray:
    return (points.min(axis=0) + points.max(axis=0)) / 2


def turned(points, a, about) -> np.ndarray:
    c, s = np.cos(a), np.sin(a)
    return (points - about) @ np.array([[c, s], [-s, c]]) + about


class Film:
    """Five-cornered things by name, each its corners in the scene and how far it is turned from how it was made; the group `g`
    holds the first two, and a layer the third, or nothing does."""

    def __init__(self, seed: int):
        self.random = random.Random(seed)
        self.at, self.angle, self.frames = {}, dict.fromkeys("abcdg", 0.0), []
        self.alone, self.drawn_anew, self.there, self.said = set(), set(), {*"abc"}, []
        self.scene = P.Scene(fps=10)
        self.things = {n: P.Polygon(*self._corners(n), key=n) for n in "abcd"}
        self.things["g"] = P.VGroup(self.things["a"], self.things["b"])
        self.scene.add(self.things["g"])
        if self.random.random() < .5:
            self.things["L"] = P.Layer(self.things["c"])
            self._layer()
        self.scene.add(self.things.get("L", self.things["c"]))

    def _layer(self) -> None:
        """The layer is turned and moved: so is what it holds."""
        by, v = self.random.uniform(-3, 3), np.array([self.random.uniform(-1, 1), self.random.uniform(-1, 1)])
        self.said.append("the layer")
        self.things["L"].rotate(by, about_point=P.ORIGIN).shift((*v, 0))
        self.at["c"] = turned(self.at["c"], by, np.zeros(2)) + v
        self.angle["c"] += by

    def _corners(self, name=None) -> list:
        rnd = self.random
        about = rnd.uniform(-4, 4), rnd.uniform(-2, 2)
        out = np.array([(about[0] + rnd.uniform(.3, 1.5) * np.cos(k * 72 * D), about[1] + rnd.uniform(.3, 1.5) * np.sin(k * 72 * D)) for k in range(5)])
        if name:
            self.at[name] = out
        return [(*p, 0) for p in out]

    def parts(self, name) -> str:
        return "ab" if name == "g" else name

    def _all(self, name) -> np.ndarray:
        return np.concatenate([self.at[n] for n in self.parts(name)])

    def _own_middle(self, name) -> np.ndarray:
        """The middle of its box along its own axes."""
        a = self.angle[name]
        return turned(middle(turned(self._all(name), -a, np.zeros(2)))[None], a, np.zeros(2))[0]

    # -- what a line or an animation does: `(script, how it is at a share of the way)`
    def change(self, name, motion: bool):
        """A random change of `name`: what the script calls, and the points of its parts at each share of the way."""
        rnd, was = self.random, {n: self.at[n].copy() for n in self.parts(name)}
        ways = ["shift", "scale", "rotate", "turn_to", "turn_to", "turn_to"]
        if len(name) == 1 and name != "g":
            ways += ["become", "become"]
        if name == "b":  # one part of the group keeps its turn, which says how the whole is turned
            ways = [w for w in ways if w not in ("rotate", "turn_to")]
        if self.drawn_anew & {name, *self.parts(name)}:
            ways = [w for w in ways if w != "turn_to"]
        way = rnd.choice(ways)
        if way == "shift":
            v = np.array([rnd.uniform(-1, 1), rnd.uniform(-1, 1)])
            return way, ((*v, 0),), {}, lambda p: {n: x + p * v for n, x in was.items()}
        if way == "scale":
            k, c = rnd.uniform(.6, 1.5), middle(self._all(name))
            return way, (k,), {}, lambda p: {n: c + (1 + p * (k - 1)) * (x - c) for n, x in was.items()}
        if way == "rotate":
            by, c = rnd.uniform(-3, 3), middle(self._all(name))
            self._turns(name, by)
            return way, (by,), {}, lambda p: {n: turned(x, p * by, c) for n, x in was.items()}
        if way == "turn_to":
            to = rnd.choice([0, 90 * D, 180 * D, rnd.uniform(-7, 7)])
            by = to - self.angle[name]
            by -= 2 * np.pi * np.floor(by / (2 * np.pi))
            by -= 2 * np.pi * (by > np.pi + 1e-6)
            c = self._own_middle(name)
            self._turns(name, by)
            given = rnd.choice([to, turn(to), np.array([[np.cos(to), -np.sin(to), 0], [np.sin(to), np.cos(to), 0], [0, 0, 1]])])
            return way, (given,), {}, lambda p: {n: turned(x, p * by, c) for n, x in was.items()}
        there, was = self._corners(), was[name]
        goal = np.array(there)[:, :2]
        goal = goal + middle(was) - middle(goal)
        self.drawn_anew.add(name)
        return way, (P.Polygon(*there),), {"match_center": True}, lambda p: {name: (1 - p) * was + p * goal}

    def _turns(self, name, by) -> None:
        for n in {name, *self.parts(name)}:
            self.angle[n] += by

    # -- the script
    def line(self) -> None:
        name = self.random.choice(["a", "b", "c", "g", *{"L"} & self.things.keys()])
        if name == "L":
            return self._layer()
        way, args, kwargs, how = self.change(name, False)
        self.said.append(f"{name}.{way}")
        getattr(self.things[name], way)(*args, **kwargs)
        self.at.update(how(1))

    def play(self) -> None:
        """Changes of a few things side by side, of one also a move that adds to another change of it."""
        if self.random.random() < .2 and not self.drawn_anew & {"a", "b"}:
            return self.in_turn()
        rnd, items, hows, becomes = self.random, [], [], set()
        names = rnd.sample(["a", "b", "c"], rnd.randint(1, 3)) if rnd.random() < .6 else ["g"] + ["c"] * (rnd.random() < .5)
        for name in names:
            way, args, kwargs, how = self.change(name, True)
            self.said.append(f"play {name}.{way}")
            items.append(getattr(self.things[name].animate(run_time=1, rate_func=R.linear), way)(*args, **kwargs))
            hows.append((how, 0, 10))
            becomes |= {name} if way == "become" else set()
        if rnd.random() < .6:  # a move beside it, from a share of the first one's way on, alone or of what holds it
            name = rnd.choice([names[0], "g"] if names[0] in "ab" and not {"a", "b"} <= set(names) else names[:1])
            # Where a thing is after a change of shape that something begins beside later is not known at a line.
            first = 0 if becomes & set(self.parts(name)) else rnd.randint(0, 8)
            walk, v, by = items[0], np.array([rnd.uniform(-1, 1), rnd.uniform(-1, 1)]), rnd.randint(0, 2)
            if by == 1:  # as long as the first one, which its own length is not quite
                walk = P.Wait(rnd.uniform(.91, .99)).until(walk.end)
            elif by == 2:
                walk = P.Sequential(P.Wait(.6), P.Wait(.7).delay(-.3))
            items += [walk] * (by > 0)
            self.said.append(f"beside from {first / 10} of {by} {name}.shift")
            move = self.things[name].animate(run_time=(10 - first) / 10, rate_func=R.linear).shift((*v, 0))
            items.append(move.at(walk.start + first / 10 * (walk.end - walk.start)) if first else move)
            hows.append((v, name, first))
        self.scene.play(*items)
        for f in range(10):
            self.frames.append(self._beside(hows, f))
        self.at = self._beside(hows, 10)[0]

    def in_turn(self) -> None:
        """A part of the group moves, and then all of it turns, about the middle that it has by then."""
        v, first = np.array([self.random.uniform(-1, 1), self.random.uniform(-1, 1)]), self.random.randint(1, 5)
        was, name = dict(self.at), self.random.choice("ab")
        before, self.at = self.at, {**self.at, name: self.at[name] + v}
        angles, quarter = dict(self.angle), abs(np.remainder(self.angle["g"] + np.pi / 4, np.pi / 2) - np.pi / 4) < 1e-9
        way = ""
        while way != "turn_to":
            self.angle = dict(angles)
            way, args, kwargs, how = self.change("g", True)
        g = self.things["g"].animate(run_time=(10 - first) / 10, rate_func=R.linear).turn_to(*args, **kwargs)
        film = P.Sequential(self.things[name].animate(run_time=first / 10, rate_func=R.linear).shift((*v, 0)), g)
        self.said.append(f"{name} moves for {first} and then g turns" + ("" if quarter else ", refused"))
        if not quarter:
            with pytest.raises(NotImplementedError, match="moves by itself before it"):
                self.scene.play(film)
            self.at, self.angle = before, angles
            return self.play()
        self.scene.play(film)
        for f in range(10):
            at = {**was, name: was[name] + min(f / first, 1) * v}
            if f > first:
                at.update(how((f - first) / (10 - first)))
            self.frames.append((at, set(self.there)))
        self.at.update(how(1))

    def _beside(self, hows, f):
        at = dict(self.at)
        for how, *_ in (h for h in hows if callable(h[0])):
            at.update(how(f / 10))
        for v, name, first in (h for h in hows if not callable(h[0])):
            at.update({n: at[n] + max(0, f - first) / (10 - first) * v for n in self.parts(name)})
        return at, set(self.there)

    def grow(self) -> None:
        """`d` rises from an edge at its full width, or `d` and a new thing after it, each from its own edge."""
        edge, more = self.random.choice([*EDGES]), self.random.random() < .5
        lag = self.random.choice([0, .5, 1]) if more else 0
        it = P.VGroup(self.things["d"], P.Polygon(*self._corners("e"), key="e")) if more else self.things["d"]
        self.things["e"] = it[1] if more else None
        self.said.append(f"grow {edge} {lag} {more}")
        self.scene.play(P.GrowFromEdge(it, getattr(P, edge), stretch=True, lag_ratio=lag, rate_func=R.linear, run_time=1))
        way, axis = np.array(EDGES[edge]), 0 if EDGES[edge][0] else 1
        names = "de" if more else "d"
        for f in range(10):
            at, there = dict(self.at), set(self.there)
            for i, n in enumerate(names):
                p = min(max(f / 10 * ((len(names) - 1) * lag + 1) - i * lag, 0), 1)
                foot = (at[n] * way).sum(axis=1).max() * way[axis]
                x = at[n].copy()
                x[:, axis] = foot + p * (x[:, axis] - foot)
                at[n] = x
                there.add(n)  # from the first frame on, as flat as its foot
            self.frames.append((at, there))
        self.there |= set(names)

    def write(self) -> None:
        when = self.random.randint(0, 6)
        for k in range(7):
            if k == when:
                self.grow()
            for _ in range(self.random.randint(0, 2)):
                if self.frames:
                    self.line()
                    self.read()
            self.play()
            self.read()
        self.scene.wait(.2)
        self.frames += [(dict(self.at), set(self.there))] * 3  # the last is the film's end

    def read(self) -> None:
        for n in "abcg":
            if n not in self.drawn_anew and not (n == "g" and self.drawn_anew & {"a", "b"}):
                np.testing.assert_allclose(np.asarray(self.things[n].get_center(), float)[:2], middle(self._all(n)), atol=1e-6, err_msg=self._story(n))

    def _story(self, at) -> str:
        return f"{at}: " + "; ".join(self.said)

    def check(self, ev) -> None:
        told, shown = len(self.frames), len(ev.frames)
        assert told == shown, self._story("frames")
        for f, (at, there) in enumerate(self.frames):
            for n, x in at.items():
                seen, said = ev.visible(n, f), n in there
                assert seen == said, self._story(f"{n} at frame {f}, there")
                if n in there:
                    got = ev.points(n, f)
                    np.testing.assert_allclose(got[::4, :2], x, atol=1e-5, err_msg=self._story(f"{n} at frame {f}"))
                    np.testing.assert_allclose(got[:, 2], 0, atol=1e-6)


def film(pld_ir, tmp_path, seed: int) -> None:
    f = Film(seed)
    f.write()
    f.check(Evaluated(pld_ir, f.scene, tmp_path))


@pytest.mark.parametrize("seed", range(24))
def test_a_random_film_shows_what_its_script_says(pld_ir, tmp_path, seed) -> None:
    film(pld_ir, tmp_path, seed)


# -- `a.become(b, match_center=True)`: at a line and as an animation ------------------------------------
A, B = [(0, 0, 0), (2, 0, 0), (0, 1, 0)], [(3, 2, 0), (4, 2, 0), (4, 4, 0)]


def poly(points, **kw) -> P.Polygon:
    return P.Polygon(*points, **kw)


def flat(points) -> np.ndarray:
    return np.array(points, float)[:, :2]


def about(points, at) -> np.ndarray:
    return flat(points) - middle(flat(points)) + at


def shown(ev, key, f) -> np.ndarray:
    return ev.points(key, f)[::4, :2]


def test_a_thing_becomes_another_where_it_stands(pld_ir, tmp_path) -> None:
    s, a = P.Scene(fps=10), poly(A, key="a")
    s.add(a)
    s.play(a.animate(rate_func=R.linear).become(poly(B), match_center=True))
    np.testing.assert_allclose(a.get_vertices()[:, :2], about(B, middle(flat(A))), atol=1e-9)
    s.wait(.2)
    ev, here = Evaluated(pld_ir, s, tmp_path), middle(flat(A))
    for f in range(11):
        np.testing.assert_allclose(shown(ev, "a", f), (1 - f / 10) * flat(A) + f / 10 * about(B, here), atol=1e-6, err_msg=str(f))


def test_wherever_it_goes_meanwhile(pld_ir, tmp_path) -> None:
    """A move that begins with it, one that begins later and holds what holds it, and a turn."""
    s, a = P.Scene(fps=10), poly(A, key="a")
    g = P.VGroup(a, poly(A).shift(3 * P.LEFT))
    s.add(g)
    turn_it = a.animate(rate_func=R.linear).become(poly(B), match_center=True)
    s.play(turn_it, a.animate(rate_func=R.linear).shift(2 * P.RIGHT), g.animate(rate_func=R.linear, run_time=.5).shift(P.UP).delay(.5))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in range(11):
        at = middle(flat(A)) + (2 * f / 10, max(0, f - 5) / 5)
        np.testing.assert_allclose(shown(ev, "a", f), (1 - f / 10) * about(A, at) + f / 10 * about(B, at), atol=1e-6, err_msg=str(f))


@pytest.mark.parametrize("holds", [P.VGroup, P.Layer])
def test_in_what_was_placed_sized_and_turned(pld_ir, tmp_path, holds) -> None:
    def film(motion):
        s, a = P.Scene(fps=10), poly(A, key="a")
        g = holds(a, P.Square()).scale(.5).rotate(1).shift(P.UP)
        s.add(g)
        s.play(g.animate.shift(P.LEFT).scale(2))
        if motion:
            s.play(a.animate.become(poly(B), match_center=True))
        else:
            a.become(poly(B), match_center=True)
            s.wait(1)
        s.wait(.2)
        (tmp_path / str(motion)).mkdir()
        return shown(Evaluated(pld_ir, s, tmp_path / str(motion)), "a", 21), a

    (played, a), (placed, b) = film(True), film(False)
    np.testing.assert_allclose(played, placed, atol=1e-6)
    np.testing.assert_allclose(a.get_vertices(), b.get_vertices(), atol=1e-9)
    np.testing.assert_allclose(played - middle(played), about(B, (0, 0)), atol=1e-6)  # as large as `b` is


def test_parts_that_go_one_after_another_arrive_about_the_middle_of_the_whole(pld_ir, tmp_path) -> None:
    s = P.Scene(fps=10)
    g = P.VGroup(poly(A, key="a"), poly(A, key="b").shift(3 * P.RIGHT))
    to = P.VGroup(poly(B), poly(B).shift(P.DOWN))
    at, want = g.get_center()[:2], np.concatenate([flat(B), flat(B) - (0, 1)])
    s.add(g)
    s.play(g.animate(lag_ratio=1, rate_func=R.linear).become(to, match_center=True))
    s.wait(.2)
    ev, want = Evaluated(pld_ir, s, tmp_path), about(np.c_[want, np.zeros(6)], at)
    np.testing.assert_allclose(shown(ev, "a", 5), want[:3], atol=1e-6)
    np.testing.assert_allclose(shown(ev, "b", 5), flat(A) + (3, 0), atol=1e-6)
    np.testing.assert_allclose(shown(ev, "b", 10), want[3:], atol=1e-6)


def test_a_group_sized_between_two_changes_of_shape_at_one_line(pld_ir, tmp_path) -> None:
    """What the second one passes over is what the group's box has in it."""
    s, a = P.Scene(fps=10), poly(A, key="a")
    g = P.VGroup(a, poly(A, key="b").shift(3 * P.LEFT))
    s.add(g)
    s.wait(.2)
    a.become(poly(B))
    g.scale(2)
    s.play(P.Transform(a, poly(A), run_time=.2))
    s.wait(.2)
    whole = np.concatenate([flat(B), flat(A) - (3, 0)])
    want = middle(whole) + 2 * (whole - middle(whole))
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose(shown(ev, "a", 2), want[:3], atol=1e-6)
    np.testing.assert_allclose(shown(ev, "b", 2), want[3:], atol=1e-6)


# -- `P.GrowFromEdge(things, P.DOWN, stretch=True)` ------------------------------------------------------
def bars() -> P.VGroup:
    return P.VGroup(*[P.Rectangle(width=.6, height=1 + k, key=f"bar{k}").move_to((k, k / 2, 0)) for k in range(3)])


@pytest.mark.parametrize("lag", [0, .5, 1])
def test_bars_rise_each_from_its_own_edge_at_their_full_width(pld_ir, tmp_path, lag) -> None:
    s, g = P.Scene(fps=10), bars()
    s.play(P.GrowFromEdge(g, P.DOWN, stretch=True, lag_ratio=lag, rate_func=R.linear))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in range(11):
        for k, bar in enumerate(bars()):
            p = min(max(f / 10 * (1 + 2 * lag) - lag * k, 0), 1)
            want = flat(bar.get_vertices())
            want[:, 1] = -.5 + p * (want[:, 1] + .5)
            np.testing.assert_allclose(shown(ev, f"bar{k}", f), want, atol=1e-6, err_msg=f"{k} at {f}")


def test_a_solid_rises_from_the_ground_and_a_text_letter_by_letter() -> None:
    s = P.Scene(fps=10)
    with using_measure_provider(Letters()):
        s.play(P.GrowFromEdge(P.Box(1, 2, 3), P.IN, stretch=True), P.GrowFromEdge(P.Text("words"), P.DOWN, stretch=True, lag_ratio=.3))
        s.to_wire()


def test_an_edge_to_rise_from_is_a_direction() -> None:
    with pytest.raises(ValueError, match="P.DOWN"):
        P.GrowFromEdge(P.Square(), P.ORIGIN, stretch=True)


# -- a share of an action's way ---------------------------------------------------------------------------
def begins(pld_ir, tmp_path, make, **kw) -> int:
    """The frame before the first one that shows `b` elsewhere."""
    s = P.Scene(fps=10)
    a, b = poly(A, key="a"), poly(A, key="b")
    s.add(a, b)
    s.play(*make(a, lambda at: b.animate(rate_func=R.linear).shift(P.RIGHT).at(at)), **kw)
    ev = Evaluated(pld_ir, s, tmp_path)
    return next(f for f in range(len(ev.frames)) if abs(ev.points("b", f)[0][0]) > 1e-9) - 1


def _share(k, plus=0.):
    def make(a, b):
        walk = a.animate(run_time=6).shift(P.UP)
        return walk, b(walk.start + k * (walk.end - walk.start) + plus)
    return make


def _in_a_row(a, b):
    walk = P.Sequential(a.animate(run_time=2).shift(P.UP), a.animate.shift(P.UP).delay(1))
    return walk, b(walk.end - (walk.end - walk.start) / 4)


def _lagged(a, b):
    walk = P.LaggedStart(P.FadeIn(P.Dot()), P.FadeIn(P.Dot()), lag_ratio=1)
    return walk, b(walk.start + .5 * (walk.end - walk.start))


@pytest.mark.parametrize("make, kw, first", [
    (_share(.3), {}, 18), (_share(.5, .2), {}, 32), (_share(0), {}, 0), (_share(1), {}, 60), (_share(.5), {"run_time": 2}, 10),
    (_in_a_row, {}, 30), (_lagged, {}, 10)], ids=["a share", "and more", "none", "all", "the play's own time", "in a row", "lagged"])
def test_an_animation_begins_a_share_of_the_way_into_another(pld_ir, tmp_path, make, kw, first) -> None:
    assert begins(pld_ir, tmp_path, make, **kw) == first


@pytest.mark.parametrize("k, first", [(0, 0), (.5, 2), (2 / 3, 2), (1, 3)])
def test_a_share_is_one_of_the_frames_that_an_action_takes(pld_ir, tmp_path, k, first) -> None:
    def make(a, b):
        walk = P.Wait(.24).until(.3)  # three frames, where its length alone would have two
        return a.animate(run_time=1).shift(P.UP), walk, b(walk.start + k * (walk.end - walk.start))

    assert begins(pld_ir, tmp_path, make) == first


def test_shares_of_a_row_of_lengths_between_two_frames(pld_ir, tmp_path) -> None:
    def make(k):
        def made(a, b):
            row = P.Sequential(*(P.Wait(.16) for _ in range(6))).until(.9)
            return a.animate(run_time=2).shift(P.UP), row, b(row.start + k * (row.end - row.start) + .4)
        return made

    assert [begins(pld_ir, tmp_path, make(k)) for k in (1 / 3, 1)] == [7, 13]


def test_a_share_of_a_row_whose_actions_overlap(pld_ir, tmp_path) -> None:
    def make(a, b):
        row = P.Sequential(P.Wait(1), a.animate(run_time=1).shift(P.UP).delay(-.4))  # 1.6 s
        return row, b(row.start + .5 * (row.end - row.start))

    assert begins(pld_ir, tmp_path, make) == 8
    row = P.Sequential(P.Wait(1), P.Wait(1).delay((0, None)))
    with pytest.raises(ValueError, match="holds a Wait whose delay stretches"):
        P.Scene(fps=10).play(row, P.Wait(1).at(row.start + .5 * (row.end - row.start)))


def test_a_share_needs_a_length_that_is_a_number_and_one_animation_s_own() -> None:
    s, a, b = P.Scene(fps=10), P.Square(), P.Square()
    walk, other = a.animate(run_time=(1, 3)).shift(P.UP), a.animate.shift(P.UP).delay(3)
    with pytest.raises(ValueError, match="run_time"):
        s.play(walk, b.animate.shift(P.UP).at(walk.start + .5 * (walk.end - walk.start)))
        s.to_wire()
    with pytest.raises((TypeError, ValueError)):
        s.play(walk, other, b.animate.shift(P.UP).at(walk.start + .5 * (other.end - walk.start)))
        s.to_wire()


# -- two bends of one thing at a time -----------------------------------------------------------------------
@pytest.mark.parametrize("gap", [0, .5])
def test_two_waves_through_one_thing_at_a_time_are_said_at_their_line(gap) -> None:
    s, q = P.Scene(fps=10), P.Square()
    s.add(q)
    s.play(P.ApplyWave(q), P.ApplyWave(q, direction=P.RIGHT).delay(gap))
    with pytest.raises(DiagnosticError, match="(?s)test_small_words.py:.*ApplyWave.* bend the outline of Square at once.*Sequential"):
        s.to_wire()


def test_one_wave_after_the_other_is_fine() -> None:
    s, q = P.Scene(fps=10), P.Square()
    s.add(q)
    s.play(P.ApplyWave(q), P.ApplyWave(q).delay(2))
    s.to_wire()
