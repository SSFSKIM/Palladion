"""Random films in which things go along with others (`cup.attach_to(hand)`), against a model of where each lies: lines and
plays that move the hand, the cup, a layer that holds one of them, both, or two of them at once; that give them other shapes, and
put others in their places. After every line a read is what the model has, and so is the picture, half of the way through a play too."""

import random
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated

TRIANGLE = np.array([[0., 0., 1.], [1., 0., 1.], [0., .6, 1.]])  # in rows, as all points and maps here are
EVEN = np.identity(3)


def about(c, linear) -> np.ndarray:
    out = np.identity(3)
    out[:2, :2], out[2, :2] = linear, c - c @ linear
    return out


class Film:
    """`h`, `c`, `d` and `k`, triangles, and `L`, a layer or a group that holds `h` and `k`. `at`: how each lies; `along`: what
    goes along with what."""

    def __init__(self, seed: int):
        self.r, self.scene, self.made, self.at = random.Random(seed), P.Scene(fps=10), {}, {}
        self.along, self.pictures, self.frame, self.said, self.new = {}, [], 0, [], 0
        self.group: dict = {}  # of what goes along with a group: all that is in it
        for x in "hkcd":
            self.shape(x)
        self.names = {x: x for x in "hkcd"}  # what stands for each now
        self.layer = self.r.random() < .6
        self.made["L"] = (P.Layer if self.layer else P.VGroup)(self.made["h"], self.made["k"])
        self.scene.add(self.made["L"], self.made["c"], self.made["d"])
        if self.r.random() < .5:  # from the film's start
            self.attach()
        self.wait()

    def shape(self, name) -> None:
        r = self.r
        self.at[name] = np.diag([size := r.uniform(.4, 1.2), size, 1.])
        self.at[name][2, :2] = r.uniform(-3, 2), r.uniform(-2, 2)
        self.made[name] = P.Polygon(*(np.array([*p, 0.]) for p in self.points(name)[:, :2]), key=name)

    def points(self, *names) -> np.ndarray:
        return np.concatenate([TRIANGLE @ self.at[x] for x in names])

    def its(self, x) -> list:
        return [self.names[y] for y in x.replace("L", "hk")]

    def holds(self, x):
        """The layer that holds `x`."""
        return "L" if self.layer and x in self.its("L") else None

    def wait(self) -> None:
        self.picture(self.at)
        self.scene.wait(.1)
        self.frame += 1

    def picture(self, at) -> None:
        self.pictures.append((self.frame, {x: TRIANGLE @ at[x] for x in self.names.values()}))

    # -- what is done
    def move(self, x) -> tuple:
        """`(what is moved, what is said of it, the map at a share of the way)`."""
        r, (low, high) = self.r, (f(self.points(*self.its(x))[:, :2], 0) for f in (np.min, np.max))
        c, what = (low + high) / 2, r.choice(["shift", "rotate", "scale", "stretch"])
        if what == "shift":
            v = np.array([r.uniform(-1, 1), r.uniform(-1, 1)])
            return x, what, (np.array([*v, 0.]),), lambda s: about(np.zeros(2), np.identity(2)) + np.outer([0, 0, 1], [*(v * s), 0])
        if what == "scale":
            k = r.choice([.7, 1.3])
            return x, what, (k,), lambda s: about(c, np.identity(2) * (1 + s * (k - 1)))
        if what == "stretch":
            k, axis = r.choice([.7, 1.4]), r.choice([0, 1])
            return x, what, (k, axis), lambda s: about(c, np.diag([1 + s * (k - 1) if i == axis else 1. for i in (0, 1)]))
        a = r.uniform(-1.5, 1.5)
        return x, what, (a,), lambda s: about(c, np.array([[np.cos(a * s), np.sin(a * s)], [-np.sin(a * s), np.cos(a * s)]]))

    def goes(self, moves, share) -> dict:
        """Where all lies when `moves` have come so far."""
        by: dict = {}

        def went(x, held=()):
            """What became of the ground on which `x` lies, and what is done to `x` on that. `held`: for what goes along with that
            group of which `x` is the first, or with `x`: it goes the way of a change of shape, and not along with the turn and the
            size that the new one has."""
            if (x, held := tuple(held)) not in by:
                changed = next((to for _, what, _, to in moves if what == "change" and x in to), {})
                with_it = x in self.along and not (self.along[x] in changed)  # both changed at once: each by itself
                on = went(self.along[x], self.group.get(x, (self.along[x],))) if with_it else went(self.holds(x)) if self.holds(x) and x not in self.along else EVEN
                own = EVEN if x not in changed else changed[x](share)[0] if not held else self.way(changed, held, share)
                for target, what, _, to in moves:
                    if what == "change":
                        continue
                    mine = x in self.its(target) if x != "L" else target.startswith("L")
                    if mine and not (self.holds(x) and target.startswith("L") and x not in self.along) and not self.led(x, target):
                        own = own @ to(share)
                by[x, held] = own @ on
            return by[x, held]

        return {x: self.at[x] @ went(x) for x in self.names.values()}

    def way(self, changed, those, share) -> np.ndarray:
        """How far a change takes the middle of `those`."""
        a, b = (np.concatenate([changed[x](1.)[k] for x in those if x in changed]) for k in (1, 2))
        return EVEN + np.outer([0, 0, 1], ((b.min(0) + b.max(0)) - (a.min(0) + a.max(0))) / 2 * share)

    def led(self, x, target) -> bool:
        """Whether that moves something that `x` goes along with, and so `x`."""
        while x in self.along or self.holds(x):
            x = self.along.get(x) or self.holds(x)
            if target.startswith("L") if x == "L" else x in self.its(target):
                return True
        return False

    def play(self, *moves) -> None:
        r, lasts = self.r, 2 if len(moves) > 1 else self.r.choice([0, 0, 2])
        self.said.append((self.frame, *((x, what, args) for x, what, args, _ in moves), lasts))
        objects = [self.made["L"] if x == "L" else P.VGroup(self.made["L"], *(self.made[self.names[y]] for y in x[1:])) if x[0] == "L" else
                   self.made[self.names[x]] if len(x) == 1 else P.VGroup(*(self.made[self.names[y]] for y in x)) for x, *_ in moves]
        if lasts or r.random() < .3:
            self.scene.play(*(getattr(m.animate, what)(*args) for m, (_, what, args, _) in zip(objects, moves)), run_time=lasts / 10)
        else:
            getattr(objects[0], moves[0][1])(*moves[0][2])
        if lasts:
            self.frame += 1
            self.picture(self.goes(moves, .5))
            self.frame += 1
        self.at.update(self.goes(moves, 1.))

    def change(self, whole: str) -> None:
        """Gives each of `whole` another shape, or puts another in its place, at once or in a play, beside a move of one that has
        nothing to do with it."""
        r, its = self.r, [self.names[x] for x in whole]
        how, lasts = r.choice(["become", "T", "T", "R", "R"]) if len(its) == 1 else r.choice(["T", "R"]), r.choice([0, 2, 2])
        lasts = 0 if how == "become" else lasts
        late = how == "R" and r.random() < .3 and not any(self.holds(x) for x in its)  # what was seen by itself joins no layer
        news, to = [], {}
        for x in its:
            self.new += 1
            self.shape(new := f"n{self.new}")
            news.append(new)
            now, then = self.at[x], self.at[new]

            def goes(share, now=now, then=then):
                return np.linalg.inv(now) @ ((1 - share) * now + share * then), TRIANGLE @ now, TRIANGLE @ then

            to[x] = goes
        moves = [(whole, "change", (how, late), to)]
        apart = [y for y in "hcdk" if y not in whole and not any(self.has_to_do(self.names[y], x) for x in its)]
        if lasts and apart and r.random() < .5:
            moves.append(self.move(r.choice(apart)))
        self.said.append((self.frame, whole, how, news, "late" if late else "", [m[:3] for m in moves[1:]], lasts))
        a, b = (self.made[y[0]] if len(y) == 1 else P.VGroup(*(self.made[z] for z in y)) for y in (its, news))
        if late:
            self.scene.add(b)
        if how == "become":
            a.become(b)
        else:
            self.scene.play((P.Transform if how == "T" else P.ReplacementTransform)(a, b), *(
                getattr(self.made[self.names[x]].animate, what)(*args) for x, what, args, _ in moves[1:]), run_time=lasts / 10)
        there = dict(self.goes(moves, 1.))
        if how == "R":
            half, went = self.goes(moves, .5), dict(zip(its, news, strict=True))
            self.names = {k: went.get(x, x) for k, x in self.names.items()}
            self.along = {went.get(x, x): went.get(y, y) for x, y in self.along.items()}
            self.group = {went.get(x, x): [went.get(z, z) for z in y] for x, y in self.group.items()}
            there = {went.get(x, x): v for x, v in there.items()}
            half = {went.get(x, x): self.at[went[x]] if late and x in went else v for x, v in half.items()}
        else:
            half = self.goes(moves, .5)
        if lasts:
            self.frame += 1
            self.picture(half)
            self.frame += 1
        self.at.update(there)

    def has_to_do(self, x, y) -> bool:
        """Whether one of the two goes along with the other, or both with a third, or one is in what the other goes along with."""
        def chain(z) -> set:
            out = {z}
            while z in self.along or self.holds(z):
                z = self.along.get(z) or self.holds(z)
                out.add(z)
            return out

        return bool(chain(x) & chain(y))

    def attach(self) -> None:
        x, to = self.r.choice([("c", "h"), ("c", "h"), ("d", "c"), ("d", "h"), ("c", "L")])
        x, to = self.names[x], to if to == "L" else self.names[to]
        self.said.append((self.frame, x, "attach_to", to))
        self.made[x].attach_to(self.made[to])
        self.along[x] = "L" if to == "L" and self.layer else self.names["h"] if to == "L" else to
        self.group.pop(x, None)
        if to == "L" and not self.layer:
            self.group[x] = self.its("L")

    def step(self) -> None:
        r = self.r
        how = r.choice(["move"] * 5 + ["change"] * 3 + ["two", "attach", "attach", "attach", "detach", "wait"])
        whole = r.choice(["h", "h", "c", "c", "d", "L", "k", "hc", "Lc"])
        if how == "wait":
            self.wait()
        elif how == "move":
            self.play(self.move(whole))
        elif how == "change":
            self.change(r.choice(["h", "h", "c", "c", "d", "k", "hc", "hk", "cd"]))
        elif how == "two":
            other = r.choice([x for x in "hcdk" if x not in whole and not (whole[0] == "L" and x in "hk")])
            self.play(self.move(whole), self.move(other))
        elif how == "attach":
            self.attach()
        else:
            x = self.names[r.choice("cd")]
            self.said.append((self.frame, x, "detach"))
            self.made[x].detach()
            self.along.pop(x, None)


@pytest.mark.parametrize("seed", range(0, 300, 10))
def test_what_goes_along_lies_where_the_model_has_it(seed, pld_ir, tmp_path) -> None:
    for seed in range(seed, seed + 10):
        film = Film(seed)
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            for _ in range(10):
                film.step()
                x = film.r.choice([*film.names.values()])
                has = film.points(x)[:, :2]
                read = np.asarray(film.made[x].get_center(), float)[:2]
                assert np.abs(read - (has.min(0) + has.max(0)) / 2).max() < 1e-3, (seed, x, read, film.layer, film.said)
            film.wait()
            ev = Evaluated(pld_ir.exe, film.scene, tmp_path, f"film{seed}")
        for frame, its in film.pictures:
            for x, points in its.items():
                drawn = ev.points(x, frame)[:, :2]
                far = max(np.abs(drawn - p).max(1).min() for p in points[:, :2])
                assert far < 2e-3, (seed, frame, x, drawn, points[:, :2], film.layer, film.said)
