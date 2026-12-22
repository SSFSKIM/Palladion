"""An unpinned action starts as soon as what precedes it ends, whatever holds the time before
the next pinned one (`group_ends.py`), and the compile's questions of a long timeline
(`fixed_points.py`) cost its size."""

from __future__ import annotations

import random
import time

import pytest

import palladion as P
from palladion.core import Scene as CoreScene
from palladion.timeline import compile as C
from palladion.timeline.composition import AnimationGroup, Succession

FPS = 10
S, L = P.Sequential, P.Parallel


def fade(key, seconds=.5):
    return P.FadeIn(P.Square(key=key), run_time=seconds, key=key)


def frames(monkeypatch, tree) -> tuple:
    """(the compiler, `item -> its solved frames`) of a scene of `tree`."""
    s = P.Scene(fps=FPS)
    s.timeline = tree
    real, got, ties = C.Compiler.check_solve, [], []
    constrain = CoreScene.constrain

    def check(comp, wire):
        comp.require_solve()  # where the compile had no order to ask it for
        got.append(comp)
        return real(comp, wire)

    def tie(core, *points, label="", **bounds):
        if label == "a group ends with its members":
            ties.append(points)
        return constrain(core, *points, label=label, **bounds)

    with monkeypatch.context() as m:
        m.setattr(CoreScene, "constrain", tie)
        m.setattr(C.Compiler, "check_solve", check)
        s.to_wire()
    [comp] = got
    comp.group_ties = ties
    return comp, lambda item: (comp.solved_frame(item, "start"), comp.solved_frame(item, "end"))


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
    "an elastic action beside a longer one": (lambda: L(fade("a"), fade("d", (.2, 1))), 10),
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


def test_a_scene_no_group_holds_in_has_the_table_its_tree_writes(monkeypatch, needs_solver) -> None:
    comp, _ = frames(monkeypatch, S(fade("a"), L(fade("b"), fade("c", .2)), fade("d").at(3), L(fade("e"), fade("f"))))
    assert not comp.group_ties
    comp, _ = frames(monkeypatch, S(L(fade("a"), fade("b", .2)), fade("c"), fade("d").at(3)))
    assert len(comp.group_ties) == 1


# -- every nesting ------------------------------------------------------------------------------
def tree(rng: random.Random):
    """A random timeline and nothing it cannot meet: a pin's time is no earlier than what
    precedes it can end. Every maker takes the frame its item starts on, and whether that is
    the frame itself or only the latest it needs to be; it gives both for the item's end."""
    count = iter(range(10_000))
    ended: list = []  # (item, the frame it ends on), for a pin to follow

    def leaf(t, sure, _depth):
        n = rng.randint(1, 9)
        if rng.random() < .15:
            hi = None if rng.random() < .3 else (n + rng.randint(1, 9)) / FPS
            return fade(f"k{next(count)}", (n / FPS, hi)), t + n, False
        x = fade(f"k{next(count)}", n / FPS)
        if sure:
            ended.append((x, t + n))
        return x, t + n, sure

    def group(t, _sure, _depth):
        kind = rng.choice([P.AnimationGroup, P.LaggedStart, P.Succession, "nested"])
        members = [fade(f"k{next(count)}", rng.randint(1, 9) / FPS) for _ in range(rng.randint(1, 3))]
        if kind == "nested":
            g = P.LaggedStart(P.Succession(*members), fade(f"k{next(count)}", .3), lag_ratio=rng.choice([0, .5, 1]))
        else:
            g = kind(*members, **({} if kind is P.Succession else {"lag_ratio": rng.choice([0, .3, .5, 1])}))
        return g, t + int(g.run_time * FPS + 2), False  # its members' windows are rounded to frames

    def item(t, sure, depth):
        pin, kind = None, rng.random()
        if kind < .1 and ended:  # to where another ends, or later
            other, at = rng.choice(ended)
            later = max(t - at, 0) + rng.randint(0, 9)
            pin, t, sure = other.end + later / FPS, at + later, True
        elif kind < .35:
            t, sure = t + rng.randint(0, 25), True
            pin = t / FPS
        make = rng.choice([leaf, leaf, group, sequential, parallel] if depth else [leaf, group])
        x, t, sure = make(t, sure, depth - 1)
        return (x if pin is None else x.at(pin)), t, sure

    def sequential(t, sure, depth):
        items = []
        for _ in range(rng.randint(1, 4)):
            x, t, sure = item(t, sure, depth)
            items.append(x)
        return S(*items), t, sure

    def parallel(t, sure, depth):
        got = [item(t, sure, depth) for _ in range(rng.randint(1, 3))]
        return L(*(x for x, _, _ in got)), max(e for _, e, _ in got), all(s for _, _, s in got)

    return sequential(0, True, 3)[0]


def broken(item, start, span) -> list:
    """The rule's exceptions under `item`, whose predecessor ends at `start`. A group ends
    where the last of what it holds does, whatever the solve says of the group itself."""
    out = []

    def walk(x, at) -> int:  # the frame `x` really ends on
        a, b = span(x)
        pin = getattr(x, "_at", None)
        if pin is not None:
            at = round(pin * FPS) if isinstance(pin, float) else span(pin.item)[1] + round(pin.later * FPS)
        if a != at:
            out.append(f"{type(x).__name__} {getattr(x, 'key', '')} starts at {a}, not {at}")
        if isinstance(x, S):
            for y in x.items:
                a = walk(y, a)
            return a
        if isinstance(x, L):
            return max(walk(y, a) for y in x.items)
        if isinstance(x, AnimationGroup) and abs(b - a - float(x.run_time) * FPS) > (len(x.animations) if isinstance(
                x, Succession) else 2):  # each member's window is whole frames
            out.append(f"{type(x).__name__} lasts {b - a} frames, not {float(x.run_time) * FPS}")
        return b

    walk(item, start)
    return out


STEP = 25


@pytest.mark.parametrize("block", range(8))
def test_every_unpinned_action_of_a_random_timeline_follows_at_once(block, monkeypatch, needs_solver) -> None:
    for seed in range(block * STEP, block * STEP + STEP):
        root = tree(random.Random(seed))
        _, span = frames(monkeypatch, root)
        assert broken(root, 0, span) == [], f"seed {seed}"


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
