"""Random films in which things go along with others (`cup.attach_to(hand)`), against a model of where each lies: lines and
plays that move the hand, the cup, a layer that holds one of them, both, or two of them at once; that give them other shapes, and
put others in their places. After every line a read is what the model has, and so is the picture, half of the way through a play too."""

import random
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError

TRIANGLE = np.array([[0., 0., 1.], [1., 0., 1.], [0., .6, 1.]])  # in rows, as all points and maps here are
EVEN = np.identity(3)


def about(c, linear) -> np.ndarray:
    out = np.identity(3)
    out[:2, :2], out[2, :2] = linear, c - c @ linear
    return out


class Film:
    """`h`, `c`, `d` and `k`, triangles, and `L`, a layer or a group that holds `h` and `k`, and what joins it, `p`. In some films
    `w`, which an `always` keeps beside `k`. `at`: how each lies; `along`: what goes along with what; `said`: what was done, each as
    `do` takes it."""

    def __init__(self, seed: int):
        self.r, self.scene, self.made, self.at = random.Random(seed), P.Scene(fps=10), {}, {}
        self.along, self.pictures, self.frame, self.said, self.new = {}, [], 0, [], 0
        self.out = None  # what left the layer, and is seen no more
        self.group: dict = {}  # of what goes along with a group: all that is in it
        self.by_ones = False  # whether the change at hand has an animation for each
        for x in "hkcd":
            self.shape(x)
        self.names = {x: x for x in "hkcd"}  # what stands for each now
        self.parts = ["h", "k"]
        self.near = self.r.random() < .3  # whether `w` is there
        if self.near:
            self.shape("w")
            self.names["w"] = "w"
            self.at["w"] = self.at["w"] @ self.next_to(TRIANGLE @ self.at["w"], TRIANGLE @ self.at["k"])
            self.made["w"].next_to(self.made["k"], P.RIGHT, buff=.25)
        self.layer = self.r.random() < .6
        self.made["L"] = (P.Layer if self.layer else P.VGroup)(self.made["h"], self.made["k"])
        self.scene.add(self.made["L"], self.made["c"], self.made["d"], *([self.made["w"]] if self.near else ()))
        if self.near:
            self.made["w"].always.next_to(self.made["k"], P.RIGHT, buff=.25)
        if self.r.random() < .5:  # from the film's start
            self.step("attach")
        self.wait()

    def some(self) -> tuple:
        """How large a triangle is, and where."""
        return tuple(round(self.r.uniform(*ends), 2) for ends in ((.4, 1.2), (-3, 2), (-2, 2)))

    def shape(self, name, its=None) -> None:
        size, x, y = its or self.some()
        self.at[name] = np.array([[size, 0, 0], [0, size, 0], [x, y, 1.]])
        self.made[name] = P.Polygon(*(np.array([*p, 0.]) for p in self.points(name)[:, :2]), key=name)

    def points(self, *names) -> np.ndarray:
        return np.concatenate([TRIANGLE @ self.at[x] for x in names])

    def its(self, x) -> list:
        return [self.names[y] for y in x.replace("L", "".join(self.parts))]

    def holds(self, x):
        """The layer that holds `x`."""
        return "L" if self.layer and x in self.its("L") else None

    @staticmethod
    def next_to(mine, its) -> np.ndarray:
        """What takes `mine`, points, to the right of `its`."""
        (a, b), (c, d) = ((p.min(0), p.max(0)) for p in (mine, its))
        return EVEN + np.outer([0, 0, 1], [d[0] + .25 - a[0], (c[1] + d[1] - a[1] - b[1]) / 2, 0])

    def wait(self) -> None:
        self.picture(self.at)
        self.scene.wait(.1)
        self.frame += 1

    def picture(self, at) -> None:
        self.pictures.append((self.frame, {x: TRIANGLE @ at[x] for x in self.names.values()}))

    # -- what is done
    def move(self, x) -> tuple:
        """`(what is moved, how, by what)`."""
        r, what = self.r, self.r.choice(["shift", "rotate", "scale", "stretch"])
        if any(self.led(y, x) == "w" for y in self.its(x) if y in self.along):  # refused, as `w` alone is moved by what it is beside
            return self.move(r.choice([y for y in "hcdk" if y in x and y in "hk"] or ["h"]))
        return x, what, {
            "shift": lambda: (round(r.uniform(-1, 1), 2), round(r.uniform(-1, 1), 2)), "rotate": lambda: (round(r.uniform(-1.5, 1.5), 2),),
            "scale": lambda: (r.choice([.7, 1.3]),), "stretch": lambda: (r.choice([.7, 1.4]), r.choice([0, 1]))}[what]()

    def map(self, x, what, args) -> tuple:
        """`(what is moved, how, the map at a share of the way)`."""
        c = np.mean([f(self.points(*self.its(x))[:, :2], 0) for f in (np.min, np.max)], 0)
        if what == "shift":
            return x, what, lambda s: about(np.zeros(2), np.identity(2)) + np.outer([0, 0, 1], [args[0] * s, args[1] * s, 0])
        if what == "scale":
            return x, what, lambda s: about(c, np.identity(2) * (1 + s * (args[0] - 1)))
        if what == "stretch":
            return x, what, lambda s: about(c, np.diag([1 + s * (args[0] - 1) if i == args[1] else 1. for i in (0, 1)]))
        return x, what, lambda s: about(c, np.array([[np.cos(args[0] * s), np.sin(args[0] * s)], [-np.sin(args[0] * s), np.cos(args[0] * s)]]))

    @staticmethod
    def edit(on, what, args):
        return getattr(on, what)(*((np.array([*args, 0.]),) if what == "shift" else args))

    def goes(self, moves, share) -> dict:
        """Where all lies when `moves` have come so far."""
        by: dict = {}

        def went(x, held=()):
            """What became of the ground on which `x` lies, and what is done to `x` on that. `held`: for what goes along with that
            group of which `x` is the first, or with `x`: it goes the way of a change of shape, and not along with the turn and the
            size that the new one has."""
            if (x, held := tuple(held)) not in by:
                if x == "w" and x not in self.along:
                    k = self.names["k"]
                    by[x, held] = self.next_to(TRIANGLE @ self.at[x], TRIANGLE @ self.at[k] @ went(k))
                    return by[x, held]
                changed = next((to for _, what, to in moves if what == "change" and x in to), {})
                with_it = x in self.along and not (self.along[x] in changed)  # both changed at once: each by itself
                on = went(self.along[x], self.group.get(x, (self.along[x],))) if with_it else went(self.holds(x)) if self.holds(x) and x not in self.along else EVEN
                own = EVEN if x not in changed else changed[x](share)[0] if not held else self.way(
                    changed, held[:1] if self.by_ones else held, share)  # by what the first alone does, where each has an animation
                for target, what, to in moves:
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

    def led(self, x, target):
        """Whether that moves something that `x` goes along with, and so `x`: "w" where that is only by what `w` is beside."""
        beside = True
        while x in self.along or self.holds(x) or x == "w":
            beside = "w" if x == "w" and x not in self.along else beside
            x = self.along.get(x) or self.holds(x) or self.names["k"]
            if target.startswith("L") if x == "L" else x in self.its(target):
                return beside
        return False

    def moved(self, *moves, lasts, line=False) -> None:
        """`line`: said at a line, and not in a play."""
        objects = [self.made["L"] if x == "L" else P.VGroup(self.made["L"], *(self.made[self.names[y]] for y in x[1:])) if x[0] == "L" else
                   self.made[self.names[x]] if len(x) == 1 else P.VGroup(*(self.made[self.names[y]] for y in x)) for x, *_ in moves]
        if line:
            self.edit(objects[0], *moves[0][1:])
        else:
            self.scene.play(*(self.edit(m.animate, *how) for m, (_, *how) in zip(objects, moves)), run_time=lasts / 10)
        goes = [self.map(*m) for m in moves]
        if lasts:
            self.frame += 1
            self.picture(self.goes(goes, .5))
            self.frame += 1
        self.at.update(self.goes(goes, 1.))

    def change(self, whole: str, how, shapes, late, lasts, *beside, by_ones=False) -> None:
        """Gives each of `whole` another shape, or puts another in its place, at once or in a play, `beside` a move of one that has
        nothing to do with it. `by_ones`: by an animation of each, the last first."""
        its, news, to = [self.names[x] for x in whole], [], {}
        for x, shape in zip(its, shapes, strict=True):
            self.new += 1
            self.shape(new := f"n{self.new}", shape)
            news.append(new)
            now, then = self.at[x], self.at[new]

            def goes(share, now=now, then=then):
                return np.linalg.inv(now) @ ((1 - share) * now + share * then), TRIANGLE @ now, TRIANGLE @ then

            to[x] = goes
        moves, self.by_ones = [(whole, "change", to), *(self.map(*m) for m in beside)], by_ones
        a, b = (self.made[y[0]] if len(y) == 1 else P.VGroup(*(self.made[z] for z in y)) for y in (its, news))
        if late:
            self.scene.add(b)
        if how == "become":
            a.become(b)
        else:
            kind, pairs = P.Transform if how == "T" else P.ReplacementTransform, [(a, b)]
            if by_ones:
                pairs = [(self.made[x], self.made[y]) for x, y in zip(its, news, strict=True)][::-1]
            self.scene.play(*(kind(*pair) for pair in pairs), *(
                self.edit(self.made[self.names[x]].animate, *how) for x, *how in beside), run_time=lasts / 10)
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

    def beside(self, x, shapes, puts, lasts, lag, first) -> None:
        """Gives `x` and what it goes along with another shape each, or (`puts`) another in its place, in one play: `lasts`, how long
        each does, and by how much of its time the second waits (`lag`); `first`: whether `x` is that. While the time of the two is
        shared `x` goes there by itself, and before and after it goes along."""
        its, news = [self.names[x], self.along[self.names[x]]], []
        for shape in shapes:
            self.new += 1
            self.shape(new := f"n{self.new}", shape)
            news.append(new)
        items = [(P.ReplacementTransform if put else P.Transform)(self.made[a], self.made[b], run_time=n / 10, rate_func=P.linear)
                 for a, b, put, n in zip(its, news, puts, lasts, strict=True)]
        wait = round(lag * lasts[not first])
        begins = (0, wait) if first else (wait, 0)
        self.scene.play(P.LaggedStart(*(items if first else items[::-1]), lag_ratio=lag))
        now, then = [self.at[a] for a in its], [self.at[b] for b in news]
        a, b = (TRIANGLE @ m[1] for m in (now, then))
        way = np.outer([0, 0, 1], ((b.min(0) + b.max(0)) - (a.min(0) + a.max(0))) / 2)

        def share(k, f) -> float:
            return min(max((f - begins[k]) / lasts[k], 0.), 1.)

        after = begins[1] >= begins[0] + lasts[0]  # the second begins when `x` is there
        for f in range(1, max(b + n for b, n in zip(begins, lasts, strict=True)) + 1):
            goes = share(1, f) if after or f <= begins[0] else (1 - share(0, f)) * share(1, begins[0])
            at = [(1 - share(k, f)) * now[k] + share(k, f) * then[k] for k in (0, 1)]
            there = {**self.at, its[0]: at[0] + way * goes, its[1]: at[1]}
            for name, new, put in zip(its, news, puts, strict=True):
                if put:
                    there[new] = there.pop(name)
            self.frame += 1
            if f < begins[0] + lasts[0] or f < begins[1] + lasts[1]:  # at the last frame it is as the next line leaves it
                seen = [n for n, put, m in zip(its, puts, begins, strict=True) if put and (lag < 1 or m <= f)]  # (at 1 each by itself)
                self.pictures.append((self.frame, {name: TRIANGLE @ there[name] for name in {
                    n for n in (*self.names.values(), *(m for m, put in zip(news, puts, strict=True) if put)) if n in there} - {
                    m for n, m, put in zip(its, news, puts, strict=True) if put and n not in seen}}))
        went = {a: b for a, b, put in zip(its, news, puts, strict=True) if put}
        self.at.update(there)
        self.names = {k: went.get(n, n) for k, n in self.names.items()}
        self.along = {went.get(a, a): went.get(b, b) for a, b in self.along.items()}

    def has_to_do(self, x, y) -> bool:
        """Whether one of the two goes along with the other, or both with a third, or one is in what the other goes along with."""
        def chain(z) -> set:
            out = {z}
            while z in self.along or self.holds(z) or z == "w":
                z = self.along.get(z) or self.holds(z) or self.names["k"]
                out.add(z)
            return out

        return bool(chain(x) & chain(y))

    def attach(self, x, to) -> None:
        x, to = self.names[x], to if to == "L" else self.names[to]
        self.made[x].attach_to(self.made[to])
        self.along[x] = "L" if to == "L" and self.layer else self.names["h"] if to == "L" else to
        self.group.pop(x, None)
        if to == "L" and not self.layer:
            self.group[x] = self.its("L")

    def detach(self, x) -> None:
        self.made[self.names[x]].detach()
        self.along.pop(self.names[x], None)

    def joins(self, shape, *moves) -> None:
        """One more in the layer or the group, which `moves`, each in a play of its own, have moved before anything was seen of it."""
        self.new += 1
        self.shape(new := f"n{self.new}", shape)
        self.names["p"] = new
        for what, args in moves:
            _, _, to = self.map("p", what, args)
            self.scene.play(self.edit(self.made[new].animate, what, args), run_time=.2)
            self.frame += 2
            self.at[new] = self.at[new] @ to(1.)
        self.made["L"].add(self.made[new])
        self.parts.append("p")

    def leaves(self) -> None:
        self.out = self.names.pop("p")
        self.made["L"].remove(self.made[self.out])
        self.parts.remove("p")

    def back(self, shape) -> None:
        """What left the layer is there again, or (`shape`) another in its place."""
        now, self.out = self.out, None
        if shape is not None:
            self.new += 1
            self.shape(new := f"n{self.new}", shape)
            self.scene.play(P.ReplacementTransform(self.made[now], self.made[new]), run_time=.2)
            now = new
        else:
            self.scene.play(P.FadeIn(self.made[now]), run_time=.2)
        self.frame += 2
        self.names["o"] = now

    def do(self, how: str, *args, **kwargs) -> None:
        self.said.append((how, args, kwargs))
        getattr(self, how)(*args, **kwargs)

    def step(self, how=None) -> None:
        r = self.r
        how = how or r.choice(["move"] * 5 + ["change"] * 3 + ["two", "attach", "attach", "attach", "detach", "wait", "part", "part", "beside", "beside"])
        whole = r.choice(["h", "h", "c", "c", "d", "L", "k", "hc", "Lc", *(["o", "o"] if "o" in self.names else ())])
        if how == "wait":
            self.do("wait")
        elif how == "move":
            lasts = r.choice([0, 0, 2])
            self.do("moved", self.move(whole), lasts=lasts, line=not lasts and r.random() < .7)
        elif how == "change":
            whole = r.choice(["h", "h", "c", "c", "d", "k", "hc", "hk", "cd"])
            how = r.choice(["become", "T", "T", "R", "R"] if len(whole) == 1 else ["T", "R"])
            lasts = 0 if how == "become" else r.choice([0, 2, 2])
            its = [self.names[x] for x in whole]
            late = how == "R" and r.random() < .3 and not any(map(self.holds, its))  # what was seen by itself joins no layer
            apart = [y for y in "hcdk" if y not in whole and not any(self.has_to_do(self.names[y], x) for x in its)]
            beside = [self.move(r.choice(apart))] if lasts and apart and r.random() < .5 else []
            self.do("change", whole, how, [self.some() for _ in whole], late, lasts, *beside,
                    by_ones=len(whole) > 1 and r.random() < .4 and lasts > 0)  # (two of no length differ yet)
        elif how == "two":
            whole = "c" if whole == "o" else whole
            other = r.choice([x for x in "hcdk" if x not in whole and not (whole[0] == "L" and x in "hk")])
            self.do("moved", self.move(whole), self.move(other), lasts=2)
        elif how == "beside":
            its = [x for x in "cd" if (y := self.along.get(n := self.names[x])) not in (None, "L", self.names["k"], self.names.get("w"))
                   and n not in self.group and y not in self.along and not any(
                       self.has_to_do(o, z) for o in self.names.values() if o not in (n, y) and not self.holds(o) for z in (n, y))]
            if its:
                self.do("beside", r.choice(its), [self.some() for _ in range(2)], [r.random() < .5 for _ in range(2)],
                        [r.choice([2, 4]) for _ in range(2)], r.choice([0, .5, .5, 1]), r.random() < .5)
        elif how == "attach":
            self.do("attach", *r.choice([("c", "h"), ("c", "h"), ("d", "c"), ("d", "h"), ("c", "L"),
                                         *([("c", "w"), ("d", "w")] if self.near else ()), *([("d", "p")] if "p" in self.parts else ())]))
        elif how == "detach":
            x = r.choice("cd")
            if self.said[-1:] and self.said[-1][0] == "change" and self.said[-1][1][4] == 0:
                self.do("wait")  # let go at the frame of a change of no length it stands wrong where the other moved then too
            self.do("detach", x)
        elif self.out is not None and self.layer and r.random() < .5:
            self.do("back", self.some() if r.random() < .3 else None)
        elif "p" not in self.names:
            moves = [("shift", (round(r.uniform(-1, 1), 2), .5)), ("rotate", (round(r.uniform(-1, 1), 2),))]
            self.do("joins", self.some(), *r.sample(moves, r.choice([0, 0, 1, 2])))
        elif (p := self.names["p"]) not in self.along.values() and all(p not in its for its in self.group.values()):
            self.do("leaves")


def check(film, pld_ir, tmp_path, steps: int, seed: int) -> None:
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        for _ in range(steps):
            film.step()
            for x in film.names.values():
                has = film.points(x)[:, :2]
                try:
                    read = np.asarray(film.made[x].get_center(), float)[:2]
                except DiagnosticError as e:
                    # by an `always`
                    assert "PLAY_READ_UNKNOWN" in str(e) and film.near or film.near and "TIME_VARYING_READ" in str(e), (
                        seed, x, str(e), film.layer, film.said)
                    continue
                assert np.abs(read - (has.min(0) + has.max(0)) / 2).max() < 1e-3, (seed, x, read, film.layer, film.said)
        film.wait()
        ev = Evaluated(pld_ir.exe, film.scene, tmp_path, f"film{seed}")
    for frame, its in film.pictures:
        for x, points in its.items():
            drawn = ev.points(x, frame)[:, :2]
            far = max(np.abs(drawn - p).max(1).min() for p in points[:, :2])
            assert far < 2e-3, (seed, frame, x, drawn, points[:, :2], film.layer, film.said)


@pytest.mark.parametrize("seed", range(0, 300, 10))
def test_what_goes_along_lies_where_the_model_has_it(seed, pld_ir, tmp_path) -> None:
    for seed in range(seed, seed + 10):
        check(Film(seed), pld_ir, tmp_path, 10, seed)
