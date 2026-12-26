"""Random films of `turn_to`, `become(..., match_center=True)`, `GrowFromEdge(..., stretch=True)` and a share of an action's way,
against a model that is written apart from the package: every frame shows the points that the script says, and every read
at a line gives them too."""

import random

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation.tests.golden import Evaluated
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
    holds the first two."""

    def __init__(self, seed: int):
        self.random = random.Random(seed)
        self.at, self.angle, self.frames = {}, dict.fromkeys("abcdg", 0.0), []
        self.alone, self.drawn_anew, self.there, self.said = set(), set(), {*"abc"}, []
        self.scene = P.Scene(fps=10)
        self.things = {n: P.Polygon(*self._corners(n), key=n) for n in "abcd"}
        self.things["g"] = P.VGroup(self.things["a"], self.things["b"])
        self.scene.add(self.things["g"], self.things["c"])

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
        name = self.random.choice(["a", "b", "c", "g"])
        way, args, kwargs, how = self.change(name, False)
        self.said.append(f"{name}.{way}")
        getattr(self.things[name], way)(*args, **kwargs)
        self.at.update(how(1))

    def play(self) -> None:
        """Changes of a few things side by side, of one also a move that adds to another change of it."""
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
            walk, v = items[0], np.array([rnd.uniform(-1, 1), rnd.uniform(-1, 1)])
            self.said.append(f"beside from {first / 10} {name}.shift")
            move = self.things[name].animate(run_time=(10 - first) / 10, rate_func=R.linear).shift((*v, 0))
            items.append(move.at(walk.start + first / 10 * (walk.end - walk.start)) if first else move)
            hows.append((v, name, first))
        self.scene.play(*items)
        for f in range(10):
            self.frames.append(self._beside(hows, f))
        self.at = self._beside(hows, 10)[0]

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
