"""Random films against a second model of who is there and what lies over what, for what `test_film_model` leaves out: what
was replaced comes back by its name while the other is still there or not, two change places in one play, several become one or
one becomes several, fades overlap, a name stands for another as that one arrives; and a layer whose parts are replaced, joined,
taken out, ordered. No places here: a film is right where each still frame draws the same squares in the same order, and each
line that reads finds what the model has."""

from __future__ import annotations

import random
import warnings

import pytest

import palladion as P
from palladion import FadeIn, FadeOut, Parallel, ReplacementTransform

from .test_members import Film as Built
from palladion.timeline.members import WhichOne

ALL = object()  # what lay over one that was sent to the back


class Place:
    """Who stood here, the last of them now, and who had the place until one before came back to it."""

    def __init__(self, x):
        self.was, self.beside = [x], []

    @property
    def now(self):
        return self.was[-1]


class Model:
    def __init__(self):
        self.z, self.said = {"L": 0}, set()
        self.names, self.group, self.void = {}, [], set()  # each name's place; the group's; the names that say nothing certain
        self.lie, self.parts = [], []  # from the back to the front
        self.over, self.counts, self.front = {}, {}, []

    def there(self, x) -> bool:
        return x in self.lie or x in self.parts and "L" in self.lie

    def means(self, x):
        got = self.names[x].now
        return got if self.there(got) else x

    def its_group(self) -> list | None:
        """What an action on the group reaches; None where that could be either of two."""
        out = []
        for p in self.group:
            others = {y for x in p.beside if x not in self.void for y in [self.means(x)] if self.there(y) and all(
                y != q.now for q in self.group)}
            if len(others) + self.there(p.now) > 1:
                return None
            out += others or [p.now]
        return out

    # -- what lies over what
    def stack(self, x) -> list:
        return self.parts if x in self.parts else self.lie

    def level(self, x) -> tuple:
        return self.z[x], x in self.front

    def over_it(self, x) -> list:
        its = self.stack(x)
        key = lambda y: (*self.level(y), its.index(y))  # noqa: E731
        return [y for y in its if key(y) > key(x)]

    def above(self, x) -> set:
        return set().union(*(self.counts.get(y, {y}) for y in self.over_it(x)))

    def comes(self, xs) -> None:
        """`xs` come on by their own names, at one moment."""
        for x in xs:
            self.back(x)
        first = 0
        for x in xs:
            if x in self.lie:
                continue
            lay = self.over.get(x, set())
            under = [k for k, y in enumerate(self.lie) if self.counts.get(y, {y}) & lay and self.level(y) == self.level(x)] if lay is not ALL else [first]
            first += lay is ALL
            self.lie.insert(min(under, default=len(self.lie)), x)

    def leaves(self, xs) -> None:
        self.over.update({x: self.above(x) for x in xs if x in self.stack(x)})
        for its in (self.lie, self.parts):
            its[:] = [y for y in its if y not in xs]

    def back(self, x) -> None:
        """`x` is itself again, and has its places back."""
        for p in [*self.names.values(), *self.group]:
            others = [q for q in self.group if q is not p] if any(p is q for q in self.group) else []
            if x in p.was[:-1] and p.now != x and all(q.now != x for q in others):
                k = len(p.was) - 1 - p.was[::-1].index(x)
                p.was, p.beside = p.was[:k + 1], [*p.beside, *p.was[k + 1:]]

    def replace(self, pairs: list) -> None:
        """Each `(x, what comes)` of one moment; more than one may come in the place of one."""
        to = dict(pairs)
        for x, ys in to.items():
            self.over[x] = self.above(x)
            if any(map(self.there, ys)):  # it leaves at the end: what came in the place of another meanwhile lies over it
                self.over[x] |= {z for y in self.over_it(x) if y in to and not any(map(self.there, to[y])) for z in to[y]}
        zs = {x: self.z[x] for x in to}
        counts = {x: self.counts.get(x, {x}) for x in to}
        came = [y for ys in to.values() for y in ys]
        for its in (self.lie, self.parts):
            its[:] = [z for y in its if y in to or y not in came for z in to.get(y, (y,))]
        for x, ys in to.items():
            for y in ys:
                self.counts[y] = counts[x] | {y}
                if y not in self.said:
                    self.z[y] = zs[x]
        self.front = list(dict.fromkeys(z for y in self.front for z in to.get(y, (y,))))
        for p in self.group:
            p.beside = [x for x in p.beside if p.now not in to.get(x, ())]
        places = [(p, p.now) for p in [*self.names.values(), *self.group]]
        for p, now in places:
            if now in to:
                y = to[now][0]
                if any(p is q for q in self.group) and any(q is not p and q.now == y and y not in to for q in self.group):
                    continue  # the group has it already
                p.was = p.was[:p.was.index(y) + 1] if y in p.was else [*p.was, y]
        for y in [*came, *came]:  # one may be in the way of another until it is back itself
            self.back(y)
            self.names[y] = Place(y)

    def merge(self, xs, y) -> None:
        """`y` takes the place of several."""
        held = [p for p in self.group if p.now in xs]
        self.replace([(xs[0], [y])])
        self.leaves(xs[1:])
        gone = [p for p in held if p.now != y] if any(p.now == y for p in held) else held[1:]
        self.group = [q for q in self.group if all(q is not p for p in gone)]
        for p in (p for p in held if all(p is not q for q in gone)):
            p.beside = [x for q in held for x in q.beside]
        self.void |= {n for n, p in self.names.items() if p.now in xs or p.now == y and n != y}

    def picture(self) -> str:
        out = []
        for x in sorted(self.lie, key=lambda x: (*self.level(x), self.lie.index(x))):
            out += sorted(self.parts, key=lambda y: (self.z[y], self.parts.index(y))) if x == "L" else [x]
        return " ".join(out)


class Film:
    def __init__(self, seed: int):
        self.r, self.m, self.s, self.made = random.Random(seed), Model(), P.Scene(fps=10), {}
        self.said, self.pictures, self.frame = [], [], 0
        r, m = self.r, self.m
        its = [self.square() for _ in range(r.randint(3, 6))]
        m.group = [Place(x) for x in its[:2]]
        self.made["G"] = P.VGroup(*(self.made[x] for x in its[:2]))
        first = ["G", *its[2:]] if r.random() < .5 else its
        if r.random() < .6:
            m.parts = [self.square() for _ in range(r.randint(1, 3))]
            self.made["L"] = P.Layer(*(self.made[x] for x in m.parts))
            first.insert(r.randint(0, len(first)), "L")
            self.in_layer = {*m.parts}
        self.s.add(*(self.made[x] for x in first))
        m.lie = [y for x in first for y in (its[:2] if x == "G" else [x])]
        self.wait()

    def square(self) -> str:
        k = len([x for x in self.made if x not in "GL"])
        name = f"{'abcdefghijklmnopqrstuvwxyz'[k % 26]}{k // 26 or ''}"
        self.made[name] = P.Square(.5, key=name, fill_opacity=1, stroke_width=0).move_to((.1 * k - 3, 0, 0))
        self.m.names[name], self.m.z[name] = Place(name), 0
        return name

    def wait(self) -> None:
        self.pictures.append((self.frame, self.m.picture()))
        self.s.wait(.1)
        self.frame += 1

    # -- what can be done
    def free(self) -> list:
        """The names that mean a square of the scene's own which is there."""
        return [x for x in self.m.names if x not in self.m.void and self.m.means(x) in self.m.lie]

    def off(self) -> list:
        """The squares that were there and are not."""
        m = self.m
        return [x for x in m.names if x in m.over and not m.there(x) and x not in m.void and x not in self.in_layer]

    grouped = False  # whether a group ever took a place in front
    in_layer: frozenset = frozenset()  # what was ever in it: a part taken out can't come back
    beside: frozenset = frozenset()  # what came into it in a group, which is what is in it: `layer.remove` takes that

    def line(self) -> None:
        r, m, s, made = self.r, self.m, self.s, self.made
        what = r.choice(["z", "z", "front", "back", "add", "remove", "foreground", "no foreground", "to front", "to back"])
        if what in ("z", "front", "back"):
            x = r.choice([*self.free(), *m.parts, *(["G"] if m.its_group() else [])] or [None])
            if x is None:
                return
            its = m.its_group() if x == "G" else [m.means(x)]
            if x == "G" and what != "z":
                return
            v = r.randint(-1, 2)
            self.said.append((self.frame, what, x, v if what == "z" else ""))
            made[x].set_z_index(v) if what == "z" else made[x].set_order(what)
            for y in its:
                if what == "z":
                    m.z[y], m.said = v, m.said | {y}
                elif y in (lies := m.stack(y)):
                    lies.remove(y)
                    lies.insert(len(lies) if what == "front" else 0, y)
            return
        x = r.choice([*self.free(), *self.off()] or [None])
        if x is None:
            return
        self.said.append((self.frame, what, x))
        if what == "remove":
            s.remove(made[x])
            if m.means(x) == x:  # else it was replaced, and the other stays
                m.leaves([x])
                m.front = [y for y in m.front if y != x]
        elif what == "no foreground":
            s.remove_foreground_mobject(made[x])
            if (y := m.means(x)) in m.front and y in m.lie:  # it was over all, and stays there
                m.lie.remove(y)
                m.lie.append(y)
            m.front = [z for z in m.front if z != y]
        else:
            {"add": s.add, "to front": s.bring_to_front, "to back": s.bring_to_back, "foreground": s.add_foreground_mobject}[what](made[x])
            was = x in m.lie
            if was:
                m.back(x)
            else:
                m.comes([x])
            if was or what != "add":
                m.lie.remove(x)
                m.lie.insert(0 if what == "to back" else len(m.lie), x)
            if what in ("foreground", "to back"):
                m.front = [y for y in m.front if y != x] + ([x] if what == "foreground" else [])

    def layer(self) -> None:
        """Something of the layer's own."""
        r, m, made = self.r, self.m, self.made
        what = r.choice(["R", "R", "add", "remove", "out"])
        if what == "out":
            self.said.append((self.frame, "FadeOut", "L"))
            self.s.play(FadeOut(made["L"]), run_time=.2)
            m.leaves(["L"])
            self.frame += 2
            self.wait()
            self.said.append((self.frame, "FadeIn", "L"))
            self.s.play(FadeIn(made["L"]), run_time=.2)
            m.comes(["L"])
            self.frame += 2
        elif what == "add":
            new = self.square()
            self.said.append((self.frame, "L.add", new))
            made["L"].add(made[new])
            m.parts.append(new)
        elif what == "remove" and len(m.parts) > 1 and (alone := [x for x in m.parts if x not in self.beside]):
            x = r.choice(alone)
            self.said.append((self.frame, "L.remove", x))
            made["L"].remove(made[x])
            m.leaves([x])
        elif what == "R":
            x, news = r.choice(m.parts), [self.square() for _ in range(r.choice([1, 1, 2]))]
            self.said.append((self.frame, "R in L", x, news))
            self.beside = self.beside | {*(news if len(news) > 1 or x in self.beside else ())}
            self.s.play(ReplacementTransform(made[x], self.of(news)), run_time=.2)
            m.replace([(x, news)])
            if len(news) > 1:
                m.void |= {n for n, p in m.names.items() if p.now == news[0] and n != news[0]}  # a group is what they mean
            self.frame += 2
        self.in_layer = self.in_layer | {*m.parts}

    def of(self, xs):
        return self.made[xs[0]] if len(xs) == 1 else P.VGroup(*(self.made[x] for x in xs))

    def play(self) -> None:
        r, m, made = self.r, self.m, self.made
        alone = {y: x for x in self.free() for y in [m.means(x)]}  # one name for each that is there
        names, off = r.sample([*alone.values()], len(alone)), self.off()
        how = r.choice(["one", "one", "swap", "chain", "pairs", "merge", "split", "out", "in", "G", "blink", "instead", "two", "two", "T", "T"])
        need = {"swap": 2, "chain": 2, "pairs": 2, "merge": 2, "two": 2, "in": 0, "G": 0}.get(how, 1)
        if len(names) < need:
            return
        R = lambda x, y: ReplacementTransform(made[x], made[y] if isinstance(y, str) else self.of(y), run_time=.2)  # noqa: E731
        leaving = lambda x: FadeOut(made[x], run_time=.2)  # noqa: E731
        meant = [m.means(x) for x in names]
        items, after, lasts = [], [], 2
        if how == "one":
            other = r.choice(["new", "off", "there"])
            y = r.choice(off) if other == "off" and off else names[1] if other == "there" and len(names) > 1 and meant[1] == names[1] else self.square()
            if y in m.void or y in (names[0], meant[0]):
                return
            # What fades into another leaves at the end, from under a copy of it, whose place that other has then.
            fades = r.random() < .3 and y not in m.over and not m.there(y)
            items = [(P.FadeTransform if fades else ReplacementTransform)(made[names[0]], made[y], run_time=.2)]
            after = [lambda: m.replace([(meant[0], [y])]), lambda: fades and m.over[meant[0]].update(m.counts.get(meant[0], meant[:1]))]
        elif how == "swap":
            x, y = meant[:2]
            items, after = [R(names[0], y), R(names[1], x)], [lambda: m.replace([(x, [y]), (y, [x])])]
        elif how == "T":  # it changes its shape, and is the same; one that was off comes on
            x = r.choice([*names, *off])
            items, after = [P.Transform(made[x], P.Triangle().scale(.3), run_time=.2)], [lambda: None if m.there(m.means(x)) else m.comes([x])]
        elif how == "chain":
            x, y, n = *meant[:2], self.square()
            items, after = [R(names[0], y), R(names[1], n)], [lambda: m.replace([(x, [y]), (y, [n])])]
        elif how in ("pairs", "merge"):
            x, y = meant[:2]
            news = [self.square() for _ in range(2 if how == "pairs" else 1)]
            if how == "merge" and sum(p.now in (x, y) for p in m.group) == 1:
                return  # the group would hold a part of what went
            items = [ReplacementTransform(self.of(names[:2]), self.of(news), run_time=.2)]
            after = [lambda: m.replace([(x, news[:1]), (y, news[1:])]) if how == "pairs" else m.merge(meant[:2], news[0])]
        elif how == "split":
            x, news = meant[0], [self.square(), self.square()]
            if any(x == p.now or x in map(m.means, p.beside) for p in m.group):
                return
            items = [R(names[0], news)]

            def split():
                m.void |= {n for n, p in m.names.items() if p.now == x}
                m.replace([(x, news)])

            after = [split]
        elif how == "out":
            items, after = [leaving(names[0])], [lambda: m.leaves(meant[:1])]
        elif how == "in":
            if not off:
                return
            its = r.sample(off, min(len(off), r.randint(1, 2)))
            items, after = [FadeIn(made[x], run_time=.2) for x in its], [lambda: m.comes(its)]
        elif how == "G":
            its = [p.now for p in m.group]
            if m.its_group() is None or any(m.there(x) != m.there(its[0]) for x in m.its_group()) or m.its_group() != its:
                return
            go = m.there(its[0])
            items, after = [(FadeOut if go else FadeIn)(made["G"], run_time=.2)], [lambda: m.leaves(its) if go else m.comes(its)]
        elif how == "blink":  # it comes in again before it is gone
            x = meant[0]
            out = FadeOut(made[names[0]], run_time=.4)
            items, after, lasts = [out, FadeIn(made[x], run_time=.4).at(out.start + .2)], [lambda: m.back(x)], 6
        elif how == "instead":  # a square comes back in the place of another and leaves as it does: what stood for it stays
            its = [(x, m.means(x)) for x in alone.values() if m.means(x) != x]
            if not its or len(alone) < 2:
                return
            x, now = r.choice(its)
            other = next(y for y in names if m.means(y) != now)
            going = m.means(other)
            items = [R(other, x), leaving(x)]

            def instead():
                own, m.z[x] = m.z[x], m.z[going]  # until it is done, which is when it leaves
                m.replace([(going, [x])])
                m.leaves([x])
                m.z[x] = own if x in m.said else m.z[x]

            after = [instead]
        elif how == "two":
            (x, y), n = meant[:2], self.square()
            first = r.choice(["R", "out"])
            one = R(names[0], n) if first == "R" else leaving(names[0])
            items = [one, leaving(names[1])]
            after = [lambda: m.replace([(x, [n])]) if first == "R" else None, lambda: m.leaves([y] if first == "R" else [x, y])]
        order = r.sample(range(len(items)), len(items))
        self.said.append((self.frame, how, " ".join(self.told(i) for i in items)))
        self.s.play(Parallel(*(items[k] for k in order)) if how != "in" else Parallel(*items))
        for do in after:
            do()
        self.frame += lasts

    def told(self, item) -> str:
        """`a>b`, `-a`, `+a`."""
        its = lambda h: "".join(k for k, x in self.made.items() if x is h or h.node is None and any(x is m for m in h))  # noqa: E731
        if (to := getattr(item, "target_mobject", None)) is not None:
            return f"{its(item.mobject)}>{its(to)}"
        return ("-" if type(item) is FadeOut else "+") + its(item.mobject)

    def step(self) -> None:
        self.r.choice([self.line, self.line, self.play, self.play, self.play, self.wait, self.layer if "L" in self.m.lie else self.play])()

    def reads(self) -> None:
        m = self.m
        its = m.its_group()
        if its is None:
            with pytest.raises(WhichOne):
                list(self.made["G"])
        else:
            got = [self.key(h) for h in self.made["G"]]
            assert got == its, ("the group", got, its)
        for x in self.r.sample([*m.names], min(4, len(m.names))):
            if x not in m.void:
                assert self.made[x].z_index == m.z[m.means(x)], ("z_index", x, self.made[x].z_index, m.z[m.means(x)])
                assert self.s._script.facts.there(self.made[x]) == m.there(x), ("there", x, m.there(x))
        front = self.s.foreground_mobjects
        self.grouped = self.grouped or any(h.node is None for h in front)
        if not self.grouped:  # else a group came there, which may hold others by now
            got, its = ([k for k in ks if m.there(k)] for ks in ([self.key(h) for h in front], m.front))
            assert got == its, ("in front", got, its)

    def key(self, h) -> str:
        return next(k for k, x in self.made.items() if x is h)


@pytest.mark.parametrize("seed", range(0, 200, 10))
def test_who_is_there_and_in_what_order(seed, pld_ir) -> None:
    for seed in range(seed, seed + 10):
        film = Film(seed)
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            try:
                for _ in range(10):
                    film.step()
                    film.reads()
                if "L" in film.m.lie:  # so that what came into the layer goes with it
                    film.s.play(film.made["L"].animate.shift(P.UP), run_time=.1)
                    film.frame += 1
                film.wait()
                built = Built(pld_ir, film.s)
            except Exception as e:
                raise AssertionError(seed, film.said) from e
        for frame, order in film.pictures:
            got = " ".join(d["entity"] for d in built.drawn(frame))
            assert got == order, (seed, frame, got, order, film.said)
