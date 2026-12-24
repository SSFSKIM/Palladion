"""The place beside a named object, `x.set_order(in_front_of=y)` and `x.set_order(behind=y)` (rule 5 of the core's design
page, 2026-12-23), as an author sees it: what the engine draws at a frame, from the back to the front."""

import json
import random
import struct
import subprocess
import warnings
from fractions import Fraction

import pytest

import palladion as P
from palladion import runner
from palladion.ir.diagnostics import DiagnosticError


def shape(key, **kw):
    return P.Square(key=key, fill_opacity=1, stroke_width=0, **kw)


def shapes(keys):
    return [shape(k) for k in keys]


def stage(*its):
    s = P.Scene(fps=10)
    s.add(*its)
    return s


class Drawn:
    """What the engine draws of a scene, or of one moment's own package (`at`, in seconds)."""

    def __init__(self, exe, out, scene, at=None, texts=False):
        self.exe, self.package = exe, out / "film.pldn"
        if texts:  # what is typeset is built by the daemon
            assert runner.run(scene, ["--build", "--out", str(out)], script=out / "film.py") == runner.EXIT_OK
        else:
            (out / "film.wire").write_bytes(scene.to_wire() if at is None else scene.to_wire(at=at))
            built = self._tool("build", out / "film.wire", "-o", self.package, check=False)
            assert built.returncode == 0, built.stdout + built.stderr
        self.nodes = json.loads(self._tool("dump", self.package).stdout)["composition"]["nodes"]

    def _tool(self, *args, check=True):
        return subprocess.run([self.exe, *map(str, args)], capture_output=True, text=True, check=check)

    def at(self, frame):
        """`(name, opacity)` of each draw, the opacity with that of all pictures it is in."""
        [step] = _numbers(json.loads(self._tool("snapshot", self.package, "--frame", frame).stdout))["overlay"]["steps"]
        out = [(self.name(d["entity"] - 1), d["opacity"]) for d in step.get("draws", ())]
        for g in step.get("groups", ()):
            out = [(k, a * g["opacity"]) if g["first"] <= i < g["last"] else (k, a) for i, (k, a) in enumerate(out)]
        return out

    def __call__(self, frame) -> str:
        """The keys, from the back to the front, one for what is drawn on end; of a part without one, its owner's."""
        out = []
        for k, _ in self.at(frame):
            out += [k] if out[-1:] != [k] else []
        return " ".join(out)

    def name(self, k):
        while "key" not in (n := self.nodes[k]) and k:
            k = n["parent"]
        return n.get("key", "?").split(".")[0]


def _numbers(x):
    """A snapshot's dump with its float32s (`f32:` and their bits in hex) as numbers."""
    if isinstance(x, dict):
        return {k: _numbers(v) for k, v in x.items()}
    if isinstance(x, list):
        return [_numbers(v) for v in x]
    return struct.unpack(">f", bytes.fromhex(x[4:]))[0] if isinstance(x, str) and x.startswith("f32:") else x


@pytest.fixture
def film(pld_ir, tmp_path):
    return lambda scene, **kw: Drawn(pld_ir, tmp_path, scene, **kw)


# -- against an oracle ----------------------------------------------------------------------------------
class Refused(Exception):
    pass


class Picture:
    """The rules on lists of names. `kids`: what each group draws, from the back to the front, `""` the scene."""

    def __init__(self, kids, z, there):
        self.kids, self.z = {k: list(v) for k, v in kids.items()}, z
        self.home = {n: k for k, ns in kids.items() for n in ns}
        self.there, self.over = set(there), {}  # what lay over each when it left
        self.role = {}  # what each counts as, by what it took the place of
        self.said = {}  # x -> (the names of y, whether behind), as said
        self.by = {}  # x -> (one name, whether behind), as it is
        self.edges = set()  # every `(x, y)` there ever was

    # where things lie: the path from the scene down, each step `(side, z_index, place)`
    def path(self, n) -> list:
        if n in self.by:
            y, behind = self.by[n]
            return [*self.path(y), (-1 if behind else 1, self.z.get(n, 0), self.own(n))]
        return self.own(n)

    def own(self, n) -> list:
        up = self.home[n]
        return [*(self.path(up) if up else ()), (0, self.z.get(n, 0), self.kids[up].index(n))]

    def leaves(self):
        return [n for n in self.home if n not in self.kids]

    def picture(self) -> list:
        shown = [n for n in self.leaves() if self.shown(n)]
        return sorted(shown, key=lambda n: [*self.path(n), (0, 0, 0)])

    def shown(self, n) -> bool:
        return self.on(n) and self.stands(n)

    def on(self, n):
        return self.home[n] != "" or n in self.there

    def stands(self, n) -> bool:
        """Whether the pictures that `n` is drawn in are there: those round it, and those round what it lies beside."""
        up = self.home[n]
        return (not up or self.on(up) and self.stands(up)) and (n not in self.by or self.stands(self.by[n][0]))

    def top(self, n):
        """The one of the scene's own in whose place `n`, one of them too, is drawn."""
        while True:
            while self.home[n]:
                n = self.by[n][0] if n in self.by else self.home[n]
            if n not in self.by:
                return n
            n = self.by[n][0]

    def lies_over(self, a, b) -> bool:
        return self.top(a) != self.top(b) and self.own(self.top(a)) > self.own(self.top(b))

    # what happens
    def leave(self, xs):
        xs = [x for x in xs if x in self.there]
        self.over.update({x: self._over(x) for x in xs})
        self.there -= set(xs)

    def _over(self, x):
        own = [(self.z.get(x, 0), self.kids[""].index(x))]
        return set().union(*(self.role.get(y, {y}) for y in self.there if y != x and self.top(y) != x and [
            (self.z.get(t := self.top(y), 0), self.kids[""].index(t))] > own))

    def comes(self, x):
        row = self.kids[""]
        tops = [self.top(y) for y in self.there if y != x and self.role.get(y, {y}) & self.over.get(x, set())]
        if x in row:
            row.remove(x)
        self.home[x] = ""
        under = [row.index(t) for t in tops if t != x and self.z.get(t, 0) == self.z.get(x, 0)]
        row.insert(min(under, default=len(row)), x)
        self.there.add(x)

    def replaces(self, new, old):
        self.over[old] = self._over(old)
        self.role[new] = self.role.get(old, {old}) | {new}
        self.kids[""].insert(self.kids[""].index(old) + 1, new)
        self.home[new], self.z[new] = "", self.z.get(old, 0)
        self.there = self.there - {old} | {new}
        for x, (ys, behind) in list(self.said.items()):
            self.said[x] = [new if y == old else y for y in ys], behind
        self.by = {x: (new if y == old else y, behind) for x, (y, behind) in self.by.items()}
        for d in self.said, self.by:
            if old in d:
                d[new] = d[old]
        self.said.pop(old, None)

    def moved(self, x, how):
        self.unsaid(x)
        row = self.kids[self.home[x]]
        row.remove(x)
        row.insert(len(row) if how == "front" else 0, x)

    def ordered(self, x, ys, behind):
        self.unsaid(x)
        self.said[x] = ys, behind

    def unsaid(self, x):
        self.said.pop(x, None)
        self.by.pop(x, None)

    def begin(self):
        """Once all of a moment has happened: what is said and has not begun does, where both are there."""
        waits = [x for x in self.said if x not in self.by and self.present(x)]
        for x in sorted(waits, key=lambda x: len(self.said[x][0]) > 1):
            ys, behind = self.said[x]
            if ys := [y for y in ys if self.present(y)]:
                ys = [y for y in ys if not any(self.inside(y, g) for g in ys)]
                y = (min if behind else max)(ys, key=lambda y: [*self.path(y), (0, 0, 0)])
                if self.leads(y, x) or self.within(x, y):
                    raise Refused(x, y)
                self.by[x] = y, behind
                self.edges.add((x, y))

    def present(self, n) -> bool:
        return self.on(n) if not self.home[n] else self.present(self.home[n])

    def inside(self, n, group) -> bool:
        """Whether `n` is drawn among the parts of `group`."""
        way, to = self.path(n), self.path(group)
        return len(way) > len(to) and way[:len(to)] == to and way[len(to)][0] == 0

    def within(self, n, group) -> bool:
        return bool(self.home[n]) and (self.home[n] == group or self.within(self.home[n], group))

    def leads(self, a, b) -> bool:
        return a == b or bool(self.home[a]) and self.leads(self.home[a], b) or a in self.by and self.leads(self.by[a][0], b)


GROUPS = {"L": "pqr", "M": "sN", "N": "uv"}


def objects():
    """Five shapes, a layer of three and one of a shape and a layer of two, by name; `B` and `R` are only names for two."""
    its = {k: shape(k) for k in "abcdepqrsuv"}
    for k in "NLM":
        its[k] = P.Layer(*(its[m] for m in GROUPS[k]), key=k)
    return its


@pytest.mark.parametrize("seed", range(150))
def test_random_films_against_the_rules(seed, film):
    rng = random.Random(seed)
    its, tops = objects(), list("abcdeLM")
    rng.shuffle(tops)
    first = tops[:rng.randint(4, 7)]
    z = {k: rng.choice((0, 0, 0, 1, -1)) for k in "abcdepquv"}
    for k, v in z.items():
        if v:
            its[k].set_z_index(v)
    now = Picture({"": first, **GROUPS}, z, first)
    now.home.update((k, "") for k in tops)
    s = P.Scene(fps=10)
    named = [k for k in its]  # what the script may name: what was replaced is gone
    events, items, script, busy, frame = [], [], [], {}, 0

    def said(n, at, before=False):
        x = rng.choice(named)
        what = rng.choice(("ordered",) * 5 + ("unsaid", "moved"))
        kw, ys = {}, rng.sample([k for k in named if k != x], rng.choice((1, 1, 1, 2)))
        if what == "ordered":
            behind = rng.random() < .5
            kw = {"behind" if behind else "in_front_of": its[ys[0]] if len(ys) == 1 else P.VGroup(*(its[y] for y in ys))}
            event = what, x, ys, behind
        elif what == "moved" and now.home[x] == "" and (before or x not in here or busy.get(x, -1) >= at):
            return
        else:
            event = (what, x, rng.choice(("front", "back"))) if what == "moved" else (what, x)
        words = event[2:] if what == "moved" else ()
        events.append((at, 1, n, *event))
        if before:
            its[x].set_order(*words, **kw)
        elif rng.random() < .5:
            items.append(its[x].animate(run_time=0).set_order(*words, **kw).at(at / 10))
        else:
            items.append(P.Do(its[x].set_order, *words, **kw).at(at / 10))

    here, unseen = set(first), set()  # the frames at which something begins to fade in, which is not drawn yet
    for n in range(rng.randint(0, 3)):
        said(n, 0, before=True)
    s.add(*(its[k] for k in first))
    for n in range(10, 10 + rng.randint(3, 14)):
        frame += rng.choice((0, 1, 1, 2)) or not frame
        x = rng.choice([k for k in named if now.home[k] == ""])
        if rng.random() < .6 or busy.get(x, -1) >= frame:
            said(n, frame)
            continue
        long = rng.randint(1, 3)
        busy[x] = frame + long
        if x not in here:
            here.add(x)
            fades = rng.random() < .5
            unseen |= {frame} if fades else set()
            items.append((P.FadeIn(its[x], run_time=long / 10) if fades else P.Add(its[x])).at(frame / 10))
            events.append((frame, 1, n, "comes", x))
        elif x in GROUPS or rng.random() < .5:
            here.discard(x)
            items.append(P.FadeOut(its[x], run_time=long / 10).at(frame / 10))
            events.append((frame + long, 0, n, "leaves", x))
        else:
            new = f"{x}{n}"
            its[new] = shape(new)
            here = here - {x} | {new}
            named[named.index(x)] = new
            now.home[new] = ""
            busy[new] = busy[x]
            items.append(P.ReplacementTransform(its[x], its[new], run_time=long / 10, key=new).at(frame / 10))
            events.append((frame, 1, n, "replaces", new, x))
    end = max(e[0] for e in events) + 3 if events else 3
    s.timeline = P.Parallel(P.Wait(end / 10), *items)
    events.sort(key=lambda e: e[:3])
    script = f"{first} {z} {events}"
    left, want = list(events), []
    try:
        for f in range(end):
            now.leave([e[4] for e in left if e[0] == f and e[3] == "leaves"])
            for e in [e for e in left if e[0] == f and e[3] != "leaves"]:
                getattr(now, e[3])(*e[4:])
            left = [e for e in left if e[0] > f]
            now.begin()
            want.append(now.picture())
    except Refused:
        with pytest.raises(DiagnosticError, match="ORDER_INVALID"):
            s.to_wire()
        return
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        got = film(s)
    for f in (frames := [f for f in range(end) if f not in unseen]):
        assert got(f) == " ".join(want[f]), f"{f} {script}"
    f = rng.choice(frames)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        assert film(s, at=Fraction(f, 10))(f) == " ".join(want[f]), f"{f} alone {script}"
