"""An unpinned action starts as soon as what precedes it ends, whatever holds the time before
the next pinned one (`group_ends.py`), and the compile's questions of a long timeline
(`fixed_points.py`) cost its size."""

from __future__ import annotations

import itertools
import math
import random
import time
import warnings
from fractions import Fraction

import pytest

import palladion as P
from palladion.core import Scene as CoreScene
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.narration.narration import NarrationCue
from palladion.timeline import compile as C
from palladion.timeline import group_ends
from palladion.timeline.late_cues import LateCueWarning
from palladion.timeline.solve import SolveRefused

from .test_narrated_plays import narrated  # noqa: F401

FPS = 10
S, L = P.Sequential, P.Parallel
PAIRS = itertools.count()


def fade(key, seconds=.5):
    return P.FadeIn(P.Square(key=key), run_time=seconds, key=key)


def pair():
    """A group of two lengths."""
    n = next(PAIRS)
    return L(fade(f"long{n}"), fade(f"short{n}", .2))


def frames(monkeypatch, tree, scene=None, voice=None, settled=True) -> tuple:
    """(the compiler, `item -> its solved frames`) of a scene of `tree`, beside `voice`.
    `settled` False: the solve of the table the tree writes, whatever it holds."""
    s = P.Scene(fps=FPS) if scene is None else scene
    s.timeline = tree if voice is None else L(voice, tree)
    real, got, ties = C.Compiler.check_solve, [], []
    constrain = CoreScene.constrain
    spans: dict = {}

    def check(comp, wire):
        solved = comp.require_solve()  # where the compile had no order to ask it for
        got.append(comp)
        spans.update((k, solved.intervals[i]) for k, i in comp._interval_indices().items())
        return real(comp, wire)

    def tie(core, *points, label="", **bounds):
        if label == "a group ends with its members":
            ties.append(points)
        return constrain(core, *points, label=label, **bounds)

    with monkeypatch.context() as m:
        m.setattr(CoreScene, "constrain", tie)
        m.setattr(C.Compiler, "check_solve", check)
        if not settled:
            m.setattr(group_ends, "settle", lambda c, answer: answer)
        s.to_wire()
    [comp] = got
    comp.group_ties = ties
    return comp, lambda item: spans[id(item)]


BEFORE = {  # what stands before the unpinned action, and the frame it ends on
    "a Parallel": (lambda: L(fade("a"), fade("d", .2)), 5),
    "of one length": (lambda: L(fade("a"), fade("d")), 5),
    "a Sequential": (lambda: S(fade("a"), fade("d", .2)), 7),
    "nested": (lambda: S(S(L(S(fade("a")), fade("d", .2)))), 5),
    "a group inside the last": (lambda: S(fade("a"), L(fade("d"), S(fade("e", .1), fade("f", .2)))), 10),
    "a lagged group": (lambda: P.LaggedStart(fade("a"), fade("d", .2), lag_ratio=.4), 5),
    "a Succession": (lambda: P.Succession(fade("a"), fade("d", .2)), 7),
    "a lagged Succession": (lambda: P.LaggedStart(P.Succession(fade("a"), fade("d")), fade("e", .2)), 10),
    "nothing": (lambda: S(), 0),
    "an elastic action beside a longer one": (lambda: L(fade("a"), fade("d", (.2, 1))), 5),
    "an elastic action longer than the others": (lambda: L(fade("a"), fade("d", (.6, 1))), 10),
    "an elastic one no longer than it": (lambda: L(fade("a"), fade("d", (.2, .4))), 5),
}


@pytest.mark.parametrize("before", BEFORE)
def test_the_time_before_a_pin_goes_into_its_hold(before, monkeypatch, needs_solver) -> None:
    make, at = BEFORE[before]
    b, c = fade("b"), fade("c").at(3)
    _, span = frames(monkeypatch, S(make(), b, c))
    assert span(b) == (at, at + 5) and span(c) == (30, 35)


def test_two_pinned_sequences_in_a_sequence(monkeypatch, needs_solver) -> None:
    b = fade("b")
    _, span = frames(monkeypatch, S(S(L(fade("a"), fade("d", .2)), b).at(1), S(fade("c")).at(3)))
    assert span(b) == (15, 20)


def test_a_group_that_something_holds_keeps_its_hold(monkeypatch, needs_solver) -> None:
    """Its own `.until`, or the end pinned on what follows it with no `Hold` between."""
    b, c, d = fade("b"), fade("c"), fade("d")
    _, span = frames(monkeypatch, S(L(fade("a"), fade("e", .2)).until(1), b, L(fade("f"), fade("g", .2)),
                                    c.until(2.5), L(fade("h"), fade("i", .2)), d, fade("z").at(6)))
    assert (span(b), span(c), span(d)) == ((10, 15), (20, 25), (30, 35))


def _until_after_two():
    m = fade("m")
    return S(pair(), m, pair(), fade("c").until(2.5), fade("z").at(6)), {m: 5}


def _until_after_a_nested_one():
    m = fade("m")
    return S(S(pair(), m), fade("c").until(2.5), fade("z").at(6)), {m: 5}


def _anchored_to_what_a_group_precedes():
    m, b = fade("m"), fade("b")
    return L(S(pair(), m, pair(), b, fade("z").at(8)), S(fade("w", 3), fade("v").at(b.start))), {m: 5, b: 30}


def _hold_in_a_branch():
    b = fade("b")
    return S(L(fade("d", 2), S(P.Hold(), fade("x").until(1.))), b, fade("z").at(6)), {b: 20}


def _wait_in_a_branch():
    b = fade("b")
    return S(L(fade("d", 2), S(P.Wait((.2, None)), fade("x").at(.7))), b, fade("z").at(6)), {b: 20}


def _hold_stretched_with_what_was_late():
    m = fade("m")
    return L(S(pair(), m, fade("z").at(3)), S(P.Hold(), fade("v").at(m.start))), {m: 5}


def _one_hold_for_two_pins():
    m = fade("m")
    return S(pair(), m, L(S(pair(), fade("p").until(3)), S(pair(), fade("q").until(3)))), {m: 5}


def _anchored_to_the_group():
    x = fade("x")
    group = S(fade("a"))
    return L(group, S(x.at(group.end + .1), L(fade("e"), fade("f").at(2)))), {x: 6}


@pytest.mark.parametrize("shape", [
    _until_after_two, _until_after_a_nested_one, _anchored_to_what_a_group_precedes, _hold_in_a_branch,
    _wait_in_a_branch, _hold_stretched_with_what_was_late, _one_hold_for_two_pins, _anchored_to_the_group])
def test_a_hold_a_pin_needs_comes_no_earlier_than_it_must(shape, monkeypatch, needs_solver) -> None:
    root, starts = shape()
    _, span = frames(monkeypatch, root)
    assert {x.key: span(x)[0] for x in starts} == {x.key: n for x, n in starts.items()}


@pytest.mark.parametrize("turned", [False, True])
@pytest.mark.parametrize("cap", [.7, .8])
@pytest.mark.parametrize("most, until, later, ends", [(1.8, 3.3, 4.4, 50), (None, 8, 10, 106)])
def test_an_early_elastic_action_makes_nothing_later(most, until, later, ends, cap, turned, monkeypatch,
                                                     needs_solver) -> None:
    """Neither its own length nor the order two branches are written in: the solve asked for
    lengths that hold nothing late may not stretch it."""
    def shape():
        a, step = fade("open", (.6, most)), fade("step")
        branches = [S(fade("beat", (.2, None)).until(until), fade("next")), S(fade("cap", cap)).until(a.end + later)]
        return S(a, S(step), L(*(branches[::-1] if turned else branches))), a, step

    root, a, step = shape()
    _, span = frames(monkeypatch, root)
    assert (span(a), span(step)) == ((0, 6), (6, 11)) and span(root)[1] <= ends


def test_a_scene_no_group_holds_in_has_the_table_its_tree_writes(monkeypatch, needs_solver) -> None:
    comp, _ = frames(monkeypatch, S(fade("a"), L(fade("b"), fade("c", .2)), fade("d").at(3), L(fade("e"), fade("f"))))
    assert not comp.group_ties
    comp, _ = frames(monkeypatch, S(L(fade("a"), fade("b", .2)), fade("c"), fade("d").at(3)))
    assert len(comp.group_ties) == 1


# -- every nesting ------------------------------------------------------------------------------
WORDS = "one two three four five six seven eight nine ten".split()


def tree(rng: random.Random, voice=None, turned=False, late=0, sooner=0):
    """A random timeline, whose pins may each miss their moment by `late`, and ask for one up to `sooner` frames before
    what stands there can be met. `turned`: the same with every
    `Parallel`'s branches written the other way round. Every maker takes the frame its item starts on and gives the one it
    ends on, as if nothing stretched; pins stand near those, so that most timelines can be met
    and many only by holding a group."""
    count = iter(range(10_000))
    made: list = []  # (item, its start, its end), for a pin to follow
    early: list = []  # those of them that are elastic

    def seconds():
        return rng.randint(1, 9)

    def leaf(t, _depth):
        n, kind = seconds(), rng.random()
        hi = None if rng.random() < .5 else (n + seconds()) / FPS
        if kind < .1:
            return P.Hold(), t
        if kind < .2:
            return P.Wait((n / FPS, hi)), t + n
        if kind < .35:
            return fade(f"k{next(count)}", (n / FPS, hi)), t + n
        return fade(f"k{next(count)}", n / FPS), t + n

    def group(t, _depth):
        kind = rng.choice([P.AnimationGroup, P.LaggedStart, P.Succession, "nested", "deep"])
        members = [fade(f"k{next(count)}", seconds() / FPS) for _ in range(rng.randint(1, 3))]
        lag = rng.choice([0, .3, .5, 1])
        if kind == "nested":
            g = P.LaggedStart(P.Succession(*members), fade(f"k{next(count)}", .3), lag_ratio=lag)
        elif kind == "deep":
            g = P.LaggedStart(P.AnimationGroup(P.Succession(*members), lag_ratio=lag), fade(f"k{next(count)}", .3))
        else:
            g = kind(*members, **({} if kind is P.Succession else {"lag_ratio": lag}))
        return g, t + round(g.run_time * FPS)

    def point(t):
        """(a point near frame `t`, no earlier; the frame it is)."""
        kind = rng.random()
        if sooner:
            t = max(t - rng.randint(0, sooner), 0)
        if kind < .4 and made:
            x, *edges = rng.choice(early if early and rng.random() < .3 else made)
            k = rng.randrange(2)
            later = max(t - edges[k], 0) + rng.choice([0, 0, rng.randint(0, 9)])
            return (x.end if k else x.start) + later / FPS, edges[k] + later
        if kind < .7 and voice is not None:
            word = voice.cue(rng.choice(WORDS))
            at = round(Fraction(word.offset, FLICKS_PER_SECOND) * FPS)
            later = max(t - at, 0) + rng.randint(0, 3)
            return word + later / FPS, at + later
        t += rng.randint(0, 25)
        return t / FPS, t

    def item(t, depth):
        kind, at = rng.random(), None
        if kind < .25:
            at, t = point(t)
        make = rng.choice([leaf, leaf, group, sequential, parallel] if depth else [leaf, leaf, group])
        x, end = make(t, depth - 1)
        if kind < .25:
            x = x.at(at, late=late)
        elif kind < .33:
            until, end = point(end)
            x = x.until(until, late=late)
        made.append((x, t, end))
        if getattr(x, "length", ("fixed",))[0] != "fixed":
            early.append(made[-1])
        return x, end

    def sequential(t, depth):
        items = []
        for _ in range(rng.randint(1, 4)):
            x, t = item(t, depth)
            items.append(x)
        return S(*items), t

    def parallel(t, depth):
        got = [item(t, depth) for _ in range(rng.randint(1, 3))]
        return L(*(x for x, _ in (got[::-1] if turned else got))), max(e for _, e in got)

    def closing(t, _depth):
        """A branch that ends on a pin its elastic action reaches, beside one whose end is
        pinned to something earlier."""
        beat, at = leaf(t, 0)
        if getattr(beat, "length", ("fixed",))[0] == "fixed":
            beat = fade(f"k{next(count)}", (.2, None))
        until, at = point(at)
        beat = beat.until(until, late=late)
        after, end = leaf(at, 0)
        side = S(fade(f"k{next(count)}", seconds() / FPS))
        x, *edges = rng.choice(early or made)
        side = side.until(x.end + (max(end - edges[1], 0) + rng.choice([0, 0, rng.randint(0, 9)])) / FPS, late=late)
        got = [S(beat, after), side]
        return L(*(got[::-1] if turned else got)), end

    x, end = sequential(0, 3) if rng.random() < .7 else (None, 0)
    if x is None:  # an early elastic action, a group, and what ends beside it
        first = fade(f"k{next(count)}", (seconds() / FPS, rng.choice([None, 2])))
        made.append((first, 0, round(first.length[1] * FPS)))
        early.append(made[-1])
        middle, end = sequential(made[-1][2], rng.randint(0, 1))
        last, end = closing(end, 0)
        x = S(first, middle, last, *([fade(f"k{next(count)}").at((end + rng.randint(0, 20)) / FPS, late=late)]
                                     if rng.random() < .5 else []))
    return x


class Unmeetable(AssertionError):
    """Requirements that put one another later for ever."""


class Oracle:
    """The author's timeline as requirements between frames, read off the items themselves:
    what a build must meet, and the earliest anything can come. It asks the compiler nothing.
    `waits`: a pin is only what comes no earlier than its moment."""

    def __init__(self, root, waits=False):
        self.waits, self.pins = waits, []  # (its moment's point, its own, how many frames later)
        self.items, self.needs = [], []  # (a, b, n): point b is at least n frames after point a
        self.groups, self.elastic, self.free = [], [], []
        self.walk(root)
        self.same((id(root), "start"), "zero", 0)

    def same(self, a, b, n) -> None:
        self.needs += [(b, a, n), (a, b, -n)]

    def pin(self, a, b, n) -> None:
        self.pins.append((b, a, n))
        self.needs += [(b, a, n)] if self.waits else [(b, a, n), (a, b, -n)]

    def walk(self, x) -> None:
        self.items.append(x)
        start, end = (id(x), "start"), (id(x), "end")
        if isinstance(x, (S, L)):
            before = start
            self.groups.append(x)
            self.needs.append((start, end, 0))
            for y in x.items:
                self.walk(y)
                follows = [(before, (id(y), "start"), 0)]
                self.needs += follows if y._at is not None else follows + [((id(y), "start"), before, 0)]
                if isinstance(x, S):
                    before = (id(y), "end")
                self.needs.append(((id(y), "end"), end, 0))
        else:
            self.free.append(x)
            kind = getattr(x, "length", ("fixed", 0))
            if kind[0] != "fixed":
                self.needs.append((start, end, round(kind[1] * FPS)))
                if kind[2] is not None:
                    self.needs.append((end, start, -round(kind[2] * FPS)))
                self.elastic.append(x)
        for p, mine in ((x._at, start), (x._until, end)):
            if isinstance(p, NarrationCue):
                offset = Fraction(p.offset, FLICKS_PER_SECOND) + Fraction(p.later)
                self.pin(mine, (id(p.narration), "start"), round(offset * FPS))
            elif p is not None and not isinstance(p, (int, float)):
                self.pin(mine, (id(p.item), p.which), round(p.later * FPS))
            elif p is not None:
                self.pin(mine, "zero", round(p * FPS))

    def lengths(self, span, xs) -> list:
        return [((id(x), "start"), (id(x), "end"), span(x)[1] - span(x)[0]) for x in xs]

    def unmet(self, span) -> list:
        at = {(id(x), w): f for x in self.items for w, f in zip(("start", "end"), span(x))} | {"zero": 0}
        return [(a, b, n) for a, b, n in self.needs if at.get(b, 0) < at.get(a, 0) + n]

    def earliest(self, span=None, xs=(), more=()) -> dict:
        """Every point as early as it can be, `xs` lasting as long as the build has them."""
        needs = [*self.needs, *more]
        for a, b, n in self.lengths(span, xs):
            needs += [(a, b, n), (b, a, -n)]
        at: dict = {}
        for _ in range(len(needs) + 1):
            late = [(a, b, n) for a, b, n in needs if at.get(b, 0) < at.get(a, 0) + n]
            if not late:
                return at
            for a, b, n in late:
                at[b] = max(at.get(b, 0), at.get(a, 0) + n)
        raise Unmeetable

    def missed(self, at) -> list:
        """By how many frames each pin comes after its moment."""
        return [at.get(b, 0) - at.get(a, 0) - n for a, b, n in self.pins]

    @staticmethod
    def held(x, at) -> int:
        return at.get((id(x), "end"), 0) - max(at.get((id(y), "end"), 0) for y in x.items)


def broken(root, span, before) -> list:
    """Where the build `span` breaks the rule, judged by the timeline alone; `before`, the
    build with nothing asked of the groups' ends."""
    o = Oracle(root)
    out = [f"not met: {x}" for x in o.unmet(span)]
    if out:
        return out
    at = {(id(x), w): f for x in o.items for w, f in zip(("start", "end"), span(x))}
    fixed = [x for x in o.free if x not in o.elastic]
    # With every length as built, nothing could start earlier.
    least = o.earliest(span, o.free)
    for x in o.items:
        if x._at is None and at[id(x), "start"] > least.get((id(x), "start"), 0):
            out.append(f"{x!r} at {at[id(x), 'start']} could start at {least.get((id(x), 'start'), 0)}")
        if any(now > then for now, then in zip(span(x), before(x))):
            out.append(f"{x!r} at {span(x)} was at {before(x)} in the first solve")
    # Nor is a length the reason a group is held: with the elastic ones free, no hold is shorter.
    freed = o.earliest(span, fixed)
    out += [f"{x!r} is held {o.held(x, at)} frames, not {o.held(x, freed)}" for x in o.groups
            if x._until is None and o.held(x, at) > o.held(x, freed)]
    return out


def placed(root, span, turned=False) -> list:
    """The frames of every item, a `Parallel`'s in the order `tree` made them."""
    out = [span(root)]
    items = getattr(root, "items", ())
    for x in items[::-1] if turned and isinstance(root, L) else items:
        out += placed(x, span, turned)
    return out


def judged(seed: int, frames_of, voice=None):
    """What is wrong with the build of timeline `seed`, or None for one that cannot be met."""
    root, other = (tree(random.Random(seed), voice, turned) for turned in (False, True))
    try:
        before, after = frames_of(root, settled=False), frames_of(root)
    except SolveRefused:
        with pytest.raises(SolveRefused):
            frames_of(other)
        return None
    wrong = broken(root, after, before)
    if placed(root, before) == placed(other, frames_of(other, settled=False), True):
        here, there = placed(root, after), placed(other, frames_of(other), True)
        wrong += [f"the branches' order moves item {k} from {a} to {b}" for k, (a, b) in enumerate(zip(here, there)) if a != b]
    return wrong


STEP = 25


@pytest.mark.parametrize("block", range(16))
def test_every_unpinned_action_of_a_random_timeline_comes_as_soon_as_it_can(block, monkeypatch, narrated,
                                                                           needs_solver) -> None:
    met = 0
    for seed in range(block * STEP, block * STEP + STEP):
        s, voice = narrated(FPS) if seed % 2 else (P.Scene(fps=FPS), None)

        def frames_of(root, settled=True):
            return frames(monkeypatch, root, s, voice, settled)[1]

        wrong = judged(seed, frames_of, voice)
        met += wrong is not None
        assert not wrong, f"seed {seed}"
    assert met > STEP / 3


def _before_what_it_follows(root, at) -> bool:
    """Whether some typed `.at`, or one to another's edge, comes before what precedes it has started."""
    def start(p):
        return (at.get((id(p.item), p.which), 0) + round(p.later * FPS)) if hasattr(p, "item") else round(p * FPS)

    def ask(x, follows) -> bool:
        if x._at is not None and not isinstance(x._at, NarrationCue) and start(x._at) < follows:
            return True
        for k, y in enumerate(getattr(x, "items", ())):
            if ask(y, at.get((id(x.items[k - 1]), "start"), 0) if k and isinstance(x, S) else follows):
                return True
        return False

    return ask(root, 0)


LATE = 5


@pytest.mark.parametrize("block", range(16))
def test_what_cannot_come_at_its_moment_waits_and_moves_nothing_it_is_held_to(block, monkeypatch, narrated,
                                                                              needs_solver) -> None:
    """Every pin of a random timeline may be half a second late. Where all can be met, all are. Else none is later than it
    comes when each action starts as soon as what it follows is over, none could be less late with the others as they are,
    and only what comes too late for that, or can never be met, is refused."""
    waited = 0
    for seed in range(5000 + block * STEP, 5000 + block * STEP + STEP):
        s, voice = narrated(FPS) if seed % 2 else (P.Scene(fps=FPS), None)

        def built(late):
            root = tree(random.Random(seed), voice, late=late, sooner=3)
            with warnings.catch_warnings(record=True) as said:
                warnings.simplefilter("always")
                try:
                    _, span = frames(monkeypatch, root, s, voice)
                except SolveRefused:
                    span = None
            return root, span, sum(m.category is LateCueWarning for m in said)

        exact, met, _ = built(0)
        root, span, said = built(LATE / FPS)
        o = Oracle(root, waits=True)
        if voice is not None:
            o.same((id(voice), "start"), "zero", 0)
        fixed = [x for x in o.free if x not in o.elastic]
        if met is not None:
            assert not said and placed(root, span) == placed(exact, met), f"seed {seed}"
            continue
        if span is None:
            assert _cannot(o, root, fixed), f"seed {seed}"
            continue
        waited += 1
        lengths = _lengths_of(fixed, span)
        least = o.earliest(more=lengths)
        at = {(id(x), w): f for x in o.items for w, f in zip(("start", "end"), span(x))}
        late = o.missed(at)
        assert not o.unmet(span) and said == sum(d > 0 for d in late), f"seed {seed}"
        for k, (d, most) in enumerate(zip(late, o.missed(least), strict=True)):
            assert 0 <= d <= min(LATE, most), f"seed {seed}"
            if d:
                less = [(b, a, -(n + (late[j] if j != k else d - 1))) for j, (a, b, n) in enumerate(o.pins)]
                with pytest.raises(Unmeetable):
                    o.earliest(more=lengths + less)
    assert waited > 1


def _lengths_of(items, span=None) -> list:
    """The lengths of fixed actions, in frames; between two of them, either. A group can be held longer where its members
    have times of their own: it is as long as in the build `span`."""
    out = []
    for x in items:
        n = round(float(x.length[1]) * FPS, 6)
        least, most = math.floor(n), math.ceil(n)
        if span is not None and isinstance(x, P.AnimationGroup):
            least = most = span(x)[1] - span(x)[0]
        out += [((id(x), "start"), (id(x), "end"), least), ((id(x), "end"), (id(x), "start"), -most)]
    return out


def _cannot(o, root, fixed) -> bool:
    """Whether some pin comes too late with every action as soon as it can be, asks for a moment before what precedes it
    has started, or can't be met at all."""
    try:
        least = o.earliest(more=_lengths_of(fixed))
    except Unmeetable:
        return True
    return max(o.missed(least)) > LATE or _before_what_it_follows(root, least)


# -- the cost -----------------------------------------------------------------------------------
@pytest.mark.parametrize("pins", ["the last", "each"])
def test_a_sequence_of_300_parallel_steps_builds_at_once(pins, monkeypatch, needs_solver) -> None:
    steps, last = [], None
    for i in range(300):
        x = L(fade(f"a{i}", .2), fade(f"b{i}", .1))
        steps.append(x if last is None or pins == "the last" else x.at(last.end + .1))
        last = x
    s = P.Scene(fps=FPS)
    z = fade("z").at(200)
    s.timeline = S(S(*steps), z, fade("y").at(z.end + 1))
    start = time.perf_counter()
    s.to_wire()
    assert time.perf_counter() - start < 10  # a second or less alone; asked per member, it never ends
