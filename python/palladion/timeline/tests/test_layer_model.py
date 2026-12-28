"""Random films of a layer whose parts change after plays, against a model of where each part lies: lines and plays that
move, turn and size the layer, a group it is in and its parts, put others in the place of these, give it more and take
some out. After every line a read is what the model has, and so is the picture."""

import random
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError

TRIANGLE = np.array([[0., 0.], [1., 0.], [0., .6]])


def middle(points) -> np.ndarray:
    return (points.min(0) + points.max(0)) / 2


class Film:
    def __init__(self, seed: int):
        self.r, self.scene, self.made, self.at = random.Random(seed), P.Scene(fps=10), {}, {}
        self.shown, self.frame, self.pictures, self.said = set(), 0, [], []
        parts = [self.shape() for _ in range(self.r.randint(1, 3))]
        self.members = {"L": parts, "G": ["L", self.shape()]}
        self.made["L"] = P.Layer(*(self.made[x] for x in parts))
        self.made["G"] = P.VGroup(self.made["L"], self.made[self.members["G"][1]])
        self.there = True  # whether the layer is, whatever became of its parts
        self.scene.add(self.made["G"])
        self.shown = set(self.its("G"))
        self.wait()

    def shape(self) -> str:
        name = f"n{len(self.at)}"
        size, at = self.r.uniform(.4, 1.2), np.array([self.r.uniform(-3, 3), self.r.uniform(-2, 2)])
        self.at[name] = TRIANGLE * size + at
        self.made[name] = P.Polygon(*(np.array([*p, 0.]) for p in self.at[name]), key=name)
        return name

    def its(self, x) -> list:
        return [y for m in self.members[x] for y in self.its(m)] if x in self.members else [x]

    def points(self, x) -> np.ndarray:
        return np.concatenate([self.at[y] for y in self.its(x)])

    def wait(self) -> None:
        self.pictures.append((self.frame, {x: self.at[x] for x in self.shown}))
        self.scene.wait(.1)
        self.frame += 1

    def moves(self, x) -> tuple:
        """`(what is said of it, the model's map)` of a change of place."""
        r, c = self.r, middle(self.points(x))
        what = r.choice(["shift", "rotate", "scale"])
        if what == "shift":
            v = np.array([r.uniform(-1, 1), r.uniform(-1, 1)])
            return (what, (np.array([*v, 0.]),)), lambda p: p + v
        if what == "scale":
            k = r.choice([.7, 1.3])
            return (what, (k,)), lambda p: (p - c) * k + c
        a = r.uniform(-1.5, 1.5)
        turn = np.array([[np.cos(a), np.sin(a)], [-np.sin(a), np.cos(a)]])
        return (what, (a,)), lambda p: (p - c) @ turn + c

    def step(self) -> None:
        r, s, L = self.r, self.scene, self.members["L"]
        how = r.choice(["move", "move", "move", "add", "add", "remove", "replace", "replace", "out", "in", "wait"])
        x = r.choice(["L", "L", "G", *L, self.members["G"][1]])
        if how == "wait":
            return self.wait()
        if how == "move":
            (what, args), to = self.moves(x)
            lasts = r.choice([0, 0, 2])
            self.said.append((self.frame, what, x, lasts))
            if lasts and r.random() < .5 and what == "rotate":
                s.play(P.Rotate(self.made[x], *args), run_time=lasts / 10)
            elif lasts or r.random() < .3:
                s.play(getattr(self.made[x].animate(run_time=lasts / 10), what)(*args))
            else:
                getattr(self.made[x], what)(*args)
            self.at.update({y: to(self.at[y]) for y in self.its(x)})
            self.frame += lasts
        elif how == "add":
            y = self.shape()
            k = r.randint(0, len(L)) if r.random() < .3 else None
            self.said.append((self.frame, "add", y, k))
            self.made["L"].add(self.made[y]) if k is None else self.made["L"].insert(k, self.made[y])
            L.insert(len(L) if k is None else k, y)
            self.shown |= {y} if self.there else set()
        elif how == "remove" and len(L) > 1:
            y = r.choice(L)
            self.said.append((self.frame, "remove", y))
            self.made["L"].remove(self.made[y])
            L.remove(y)
            self.shown.discard(y)
        elif how == "replace" and x not in self.members and x in self.shown:
            y, lasts = self.shape(), r.choice([0, 2])
            self.said.append((self.frame, "replace", x, y, lasts))
            s.play(P.ReplacementTransform(self.made[x], self.made[y], run_time=lasts / 10))
            for its in self.members.values():
                its[:] = [y if m == x else m for m in its]
            self.shown = self.shown - {x} | {y}
            self.frame += lasts
        elif how == "out" and set(self.its(x)) <= self.shown and x != "G":
            self.said.append((self.frame, "FadeOut", x))
            s.play(P.FadeOut(self.made[x]), run_time=.2)
            self.there = self.there and x != "L"
            self.shown -= set(self.its(x))
            self.frame += 2
        elif how == "in" and not set(self.its(x)) & self.shown:
            self.said.append((self.frame, "FadeIn", x))
            s.play(P.FadeIn(self.made[x]), run_time=.2)
            self.there = self.there or x in "LG"
            self.shown |= set(self.its(x))
            self.frame += 2

    def reads(self):
        for x in self.r.sample([x for x in ["L", "G", *self.its("G")]], 2):
            h, points = self.made[x], self.points(x)
            yield x, np.r_[np.asarray(h.get_center(), float)[:2], h.width], np.r_[middle(points), np.ptp(points[:, 0])]


@pytest.mark.parametrize("seed", range(0, 200, 10))
def test_a_random_film_of_a_layer_is_what_the_model_has(seed, pld_ir, tmp_path) -> None:
    for seed in range(seed, seed + 10):
        film = Film(seed)
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            for _ in range(10):
                film.step()
                for x, read, has in film.reads():
                    assert np.abs(read - has).max() < 1e-3, (seed, x, read, has, film.said)
            film.wait()
            ev = Evaluated(pld_ir.exe, film.scene, tmp_path, f"film{seed}")
        for frame, its in film.pictures:
            assert {k for k in ev.ids if str(k).startswith("n") and ev.visible(k, frame)} == set(its), (seed, frame, film.said)
            for k, points in its.items():
                drawn = ev.points(k, frame)[:, :2]
                far = max(np.abs(drawn - p).max(1).min() for p in points)
                assert far < 2e-3, (seed, frame, k, drawn, points, film.said)
