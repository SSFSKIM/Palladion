"""Random films against a model of who is there, what lies over what and how each square looks, written apart from
the package: lines between plays, `Do`s, replacements, groups that change their members, and plays that list their
actions in any order. After every line a read is what the model has, and so is each frame that no fade blurs.

What a play says twice of one object at one moment is not in it: which holds goes by the order of the list."""

import random
import warnings

import numpy as np
import pytest

import palladion as P
from palladion import Do, FadeIn, FadeOut, Parallel, ReplacementTransform, Sequential, Transform, Wait
from palladion.animation.tests.golden import Evaluated, look
from palladion.ir.diagnostics import DiagnosticError

COLOURS = ["#ff0000", "#00ff00", "#0000ff", "#ffff00", "#00ffff", "#ff00ff"]
NAMES = "abcdef"
FIRST = object()  # what lies over an object that was sent to the back: all there is


class Model:
    """Squares by name, and two groups: `G`, and `H`, which may hold it."""

    def __init__(self):
        self.squares, self.members, self.group_z = {}, {"G": ["a", "b"], "H": []}, {"G": 0, "H": 0}
        self.lie = []  # what is there, from the back to the front, before `z_index` and the foreground
        self.over = {}  # what lay over it when it left
        self.counts = {}  # what each counts as: itself, and what it took the place of
        self.foreground, self.put, self.told = [], set(), set()
        self.left = set()  # the groups taken off

    def family(self, x) -> list:
        return [y for m in self.members[x] for y in self.family(m)] if x in self.members else [x]

    def there(self, x) -> bool:
        if x not in self.members:
            return x in self.lie
        return any(map(self.there, self.members[x])) if self.members[x] else x not in self.left

    def staged(self, x) -> bool:
        return self.there(x) and (x in self.put or any(x in ms and self.staged(g) for g, ms in self.members.items()))

    # -- what lies over what
    def level(self, x) -> tuple:
        return self.squares[x]["z"], x in self.foreground

    def stands_for(self, x) -> set:
        return self.counts.get(x, {x})

    def above(self, x) -> set:
        def key(y):
            return *self.level(y), self.lie.index(y)

        return set().union(*(self.stands_for(y) for y in self.lie if y != x and key(y) > key(x)))

    def leave(self, xs) -> None:
        self.over.update({x: self.above(x) for x in xs if x in self.lie})
        self.lie = [y for y in self.lie if y not in xs]

    def come(self, x, after=0) -> None:
        """`after`: how many that came with it lie at the back already."""
        if x in self.lie:
            return
        lay = self.over.get(x, set())
        under = [after] if lay is FIRST else [k for k, y in enumerate(self.lie) if self.stands_for(y) & lay
                                          and self.level(y) == self.level(x)]
        self.lie.insert(min(under, default=len(self.lie)), x)

    def to_front(self, x) -> None:
        if x in self.lie:
            self.lie.remove(x)
            self.lie.append(x)
        else:
            self.over[x] = set()

    def to_back(self, xs) -> None:
        there = [x for x in xs if x in self.lie]
        self.lie = there + [y for y in self.lie if y not in there]
        self.over.update({x: FIRST for x in xs if x not in there})

    # -- what is done, named as the script does it
    def do(self, what, x, *given) -> None:
        its = self.family(x)
        if what == "set_z_index":
            for g in {x, *self.members.get(x, ())} & self.members.keys():
                self.group_z[g] = given[0]
            self.told.update(its)
            for y in its:
                self.squares[y]["z"] = given[0]
        elif what in ("visible", "set_color"):
            for y in its:
                self.squares[y][what] = given[0]
        elif what == "shift":
            for y in its:
                self.squares[y]["at"] = self.squares[y]["at"] + given[0]
        elif what == "scale":
            box = self.box(x)
            middle = (box[:2] + box[2:]) / 2
            for y in its:
                self.squares[y].update(at=middle + (self.squares[y]["at"] - middle) * given[0],
                                       side=self.squares[y]["side"] * given[0])
        elif what == "set_order":
            self.to_back(its) if given[0] == "back" else [self.to_front(y) for y in its]
        elif what in ("bring_to_front", "add", "add_foreground_mobject", "bring_to_back", "FadeIn"):
            there = set(self.lie)
            self.put.add(x)
            self.left -= {x, *self.members.get(x, ())}
            for k, y in enumerate(its):
                if y in self.lie and what != "FadeIn":
                    self.to_front(y)
                elif what in ("bring_to_front", "bring_to_back"):
                    self.lie.append(y)
                else:
                    self.come(y, sum(z not in there and self.over.get(z) is FIRST for z in its[:k]))
            if what == "bring_to_back":
                self.to_back(its)
            if what in ("bring_to_back", "add_foreground_mobject"):
                self.foreground = [y for y in self.foreground if y != x]
            if what == "add_foreground_mobject":
                self.to_front(x)
                self.foreground.append(x)
        elif what in ("remove", "FadeOut"):
            self.leave(its)
            self.put -= {x, *its, *self.members.get(x, ())}
            self.left |= {x, *self.members.get(x, ())}
            if what == "remove":
                self.foreground = [y for y in self.foreground if y != x]
        elif what == "become":
            self.squares[x].update({k: given[0][k] for k in ("at", "side", "set_color")})
        elif what == "ReplacementTransform":
            y, = given
            self.over[x], self.counts[y] = self.above(x), self.stands_for(x) | {y}
            if y not in self.told:
                self.squares[y]["z"] = self.squares[x]["z"]
            for among in (self.lie, self.foreground, *self.members.values()):
                among[:] = [y if m == x else m for m in among]
            self.put = {y if m == x else m for m in self.put}  # by itself only where the other was

    # -- what is seen
    def box(self, x) -> np.ndarray:
        its = [(self.squares[y]["at"], self.squares[y]["side"] / 2) for y in self.family(x)]
        return np.r_[np.min([at - half for at, half in its], 0), np.max([at + half for at, half in its], 0)]

    def picture(self) -> list:
        shown = [x for x in self.lie if self.squares[x]["visible"]]
        return [self.box(x) for x in sorted(shown, key=lambda x: (*self.level(x), self.lie.index(x)))]


class Film:
    """A script and its model, one step at a time."""

    def __init__(self, seed: int):
        self.r, self.model, self.scene, self.made = random.Random(seed), Model(), P.Scene(fps=10), {}
        self.frame, self.pictures, self.said = 0, [], []
        for name in NAMES:
            self.square(name)
        r, m, made = self.r, self.model, self.made
        made["G"], made["H"] = P.VGroup(made["a"], made["b"]), P.VGroup()
        first = ["G", *r.sample("cdef", r.randint(0, 4))]
        if r.random() < .4:
            made["H"].add(made["G"], made["f"])
            m.members["H"] = ["G", "f"]
            first = ["H", *(x for x in first if x not in "Gf")]
        self.scene.add(*(made[x] for x in first))
        m.put, m.lie = set(first), [y for x in first for y in m.family(x)]
        self.wait()

    def square(self, name=None) -> str:
        r, name = self.r, name or f"n{len(self.made)}"
        k = len(self.made)
        it = dict(at=np.array([r.randint(-20, 20), r.randint(-10, 10)]) / 10, side=round(.5 + .07 * k, 2),
                  set_color=r.choice(COLOURS), z=0, visible=True)
        self.model.squares[name] = it
        self.made[name] = P.Square(it["side"], key=name, color=it["set_color"], fill_opacity=1, stroke_width=0).move_to(
            (*it["at"], 0))
        return name

    def names(self) -> list:
        return [x for x in self.model.squares if x in NAMES and x not in self.model.over.get("gone", ()) or x in self.model.lie]

    def wait(self) -> None:
        self.pictures.append((self.frame, self.model.picture()))
        self.scene.wait(.1)
        self.frame += 1

    def call(self, what: str, x: str) -> tuple:
        """`(what the model is given, the method, its arguments)` of an edit of `x`."""
        r, h = self.r, self.made[x]
        given = {"set_z_index": lambda: r.randint(-1, 1), "visible": lambda: r.random() < .5, "set_color": lambda: r.choice(COLOURS),
                 "scale": lambda: r.choice([.8, 1.25]), "set_order": lambda: r.choice(["front", "back"]),
                 "shift": lambda: np.array([r.randint(-5, 5), r.randint(-5, 5)]) / 10}.get(what)
        if given is None:
            return (), getattr(self.scene, what), (h,), {}
        v = given()
        if what == "visible":
            return (v,), h.set, (), {"visible": v}
        return (v,), getattr(h, what), ((*v, 0.) if what == "shift" else v,), {}

    EDITS = ("set_z_index", "set_z_index", "visible", "set_color", "scale", "set_order", "set_order", "shift", "bring_to_front",
             "bring_to_back", "add", "remove", "add_foreground_mobject")

    def step(self) -> None:
        r, m, made, s = self.r, self.model, self.made, self.scene
        x = r.choice(["G", "H", *self.names()] if r.random() < .3 else self.names())
        if not m.family(x):
            return
        single = x not in m.members
        how = r.choice(["line"] * 6 + ["wait", "members", "members", "FadeOut", "FadeIn", "replace", "Transform", "become", "play",
                                       "play"])
        there = [y in m.lie for y in m.family(x)]
        if how == "line":
            what = r.choice(self.EDITS)
            if what == "add_foreground_mobject" and not single:
                return
            given, fn, args, kwargs = self.call(what, x)
            self.said.append((self.frame, what, x, *given))
            fn(*args, **kwargs)
            m.do(what, x, *given)
        elif how == "wait":
            self.wait()
        elif how == "members":
            self.members(r.choice("GH"))
        elif how == "FadeOut" and all(there) or how == "FadeIn" and not any(there):
            self.said.append((self.frame, how, x))
            if how == "FadeOut":
                self.pictures.append((self.frame, m.picture()))
            s.play({"FadeIn": FadeIn, "FadeOut": FadeOut}[how](made[x]), run_time=.2)
            m.do(how, x)
            self.frame += 2
        elif how in ("replace", "Transform", "become") and single and all(there) and m.squares[x]["visible"]:
            if how == "replace" and not self.reached(x):
                return
            y = self.square()
            self.said.append((self.frame, how, x, y))
            if how == "become":
                made[x].become(made[y])
            else:
                s.play((ReplacementTransform if how == "replace" else Transform)(made[x], made[y]), run_time=.2)
                self.frame += 2
            m.do("ReplacementTransform", x, y) if how == "replace" else m.do("become", x, m.squares.pop(y))
            if how == "replace":
                m.over["gone"] = {*m.over.get("gone", ()), x}
        elif how == "play":
            self.play()

    def reached(self, x) -> bool:
        """Whether the groups that hold `x` are on the stage: else what takes its place there is not said."""
        return all(self.model.staged(g) for g, ms in self.model.members.items() if x in ms)

    def members(self, g: str) -> None:
        r, m = self.r, self.model
        if m.members[g] and r.random() < .5:
            x = r.choice(m.members[g])
            self.said.append((self.frame, g, "remove", x))
            was = m.staged(g) and m.there(x)
            self.made[g].remove(self.made[x])
            m.members[g].remove(x)
            if was and not m.staged(x):
                m.leave(m.family(x))
                m.put -= set(m.family(x))
                m.foreground = [y for y in m.foreground if y != x]
        elif free := [x for x in self.names() if all(x not in ms for ms in m.members.values())]:
            x = r.choice(free)
            self.said.append((self.frame, g, "add", x))
            was = m.staged(g)
            self.made[g].add(self.made[x])
            m.members[g].append(x)
            if was:
                m.come(x)

    def play(self) -> None:
        """Some squares, each with a few actions one after another, all listed in any order."""
        r, m, made, length = self.r, self.model, self.made, self.r.randint(4, 12)
        does = []  # (when it starts, how long it is, what, of which, what the model is given, its call)
        for x in r.sample(self.names(), min(3, len(self.names()))):
            t, there = 0, x in m.lie
            for k in range(r.randint(1, 3)):
                what = r.choice(["fade", "fade", "replace", *self.EDITS])
                lasts = 2 if what in ("fade", "replace") else 0
                t += r.randint(k > 0, 3)
                if t + lasts >= length:
                    break
                if what == "fade":
                    does.append((t, 2, "FadeOut" if there else "FadeIn", x, ()))
                    there = not there
                elif what == "replace":
                    if not there or not self.reached(x) or not m.squares[x]["visible"] or any(d[2] == "visible" for d in does):
                        continue
                    y = self.square()
                    does.append((t, 2, "ReplacementTransform", x, (y,)))
                    x = y
                else:
                    does.append((t, 0, what, x, *self.call(what, x)))
                    there = there and what != "remove" or what in ("bring_to_front", "bring_to_back", "add",
                                                                   "add_foreground_mobject")
                t += lasts
        if not does:
            return
        r.shuffle(does)
        base = Wait(length / 10)
        items = [base]
        for t, lasts, what, x, given, *call in does:
            item = Do(call[0], *call[1], **call[2]) if call else {
                "FadeIn": lambda: FadeIn(made[x], run_time=.2), "FadeOut": lambda: FadeOut(made[x], run_time=.2),
                "ReplacementTransform": lambda: ReplacementTransform(made[x], made[given[0]], run_time=.2)}[what]()
            items.append(item.at(base.start + t / 10) if r.random() < .5 else Sequential(Wait(t / 10), item) if t else item)
        self.said.append((self.frame, "play", length, [d[:5] for d in does]))
        self.scene.play(Parallel(*items))
        blurred = {t + k for t, lasts, what, *_ in does for k in range(lasts and lasts + (what == "ReplacementTransform"))}
        for t in range(length):
            leave = [d[3] for d in does if d[2] == "FadeOut" and d[0] + 2 == t]  # what ends together leaves together
            m.leave(leave)
            m.put -= set(leave)
            now = [d for d in does if d[2] != "FadeOut" and d[0] == t]
            for d in now:  # of what begins at one moment the later in the list is the later
                m.do(d[2], d[3], *d[4])
            if t not in blurred:
                self.pictures.append((self.frame + t, m.picture()))
        self.frame += length
        m.over["gone"] = {*m.over.get("gone", ()), *(d[3] for d in does if d[2] == "ReplacementTransform")}

    def reads(self):
        """`(of what, which, as the script reads it, as the model has it)` of a few."""
        m = self.model
        for x in self.r.sample(["G", "H", *self.names()], 3):
            h, its = self.made[x], m.family(x)
            if not its or x in m.members and any(not m.family(y) for y in m.members[x]):  # an empty one is at the origin
                continue
            one, box = m.squares.get(x), m.box(x)
            asks = {"z_index": (lambda: h.z_index, m.group_z[x] if one is None else one["z"]),
                    "on the stage": (lambda: self.scene._script.facts.on_stage(h), m.staged(x)),
                    "width": (lambda: h.width, box[2] - box[0]), "x": (lambda: h.get_x(), (box[0] + box[2]) / 2)}
            if one is not None:
                asks |= {"visible": (lambda: h.visible, one["visible"]),
                         "colour": (lambda: h.get_color().to_hex().lower(), one["set_color"])}
            for what, (ask, has) in asks.items():
                try:
                    yield what, x, ask(), has
                except DiagnosticError as e:  # which a play left unknown, and says so
                    assert e.code == "PLAY_READ_UNKNOWN"
        yield "foreground", "", [next(k for k, h in self.made.items() if h is x) for x in self.scene.foreground_mobjects], \
            m.foreground


@pytest.mark.parametrize("seed", [*range(0, 200, 10), 270])
def test_a_random_film_is_what_the_model_has(seed, pld_ir, tmp_path):
    for seed in range(seed, seed + 10):
        film = Film(seed)
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            for _ in range(12):
                film.step()
                for what, x, read, has in film.reads():
                    same = abs(read - has) < .045 if what in ("width", "x") else read == has
                    assert same, (seed, what, x, read, has, film.said)
            film.wait()
            ev = Evaluated(pld_ir.exe, film.scene, tmp_path, f"film{seed}")
        for frame, boxes in film.pictures:
            got = [np.asarray(b, float) for b, _ in look(ev, frame)]
            assert len(got) == len(boxes) and all(np.abs(a - b).max() < .045 for a, b in zip(got, boxes)), (
                seed, frame, got, boxes, film.said)
