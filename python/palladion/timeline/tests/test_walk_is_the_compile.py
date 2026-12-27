"""The script's walk comes to each animation of a play at the frame at which the compile begins it, and finds there what the film has then: over
random trees, with lags, rates, lengths of no whole number of frames and of none, and things held to a second or to each other."""

from __future__ import annotations

import json
import os
import random
import subprocess

import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.mobject.tracker import ValueTracker
from palladion.rig.acting import Act
from palladion.rig.reads import now
from palladion.timeline import script_state
from palladion.timeline.compile import Compiler

FPS = 20
KEYS = "uvw"
TURNS, EMIT = script_state._Turns, Compiler.emit_leaves
RATES = P.linear, P.smooth, P.rush_from, P.rush_into, P.linear


class Seen(Act):
    """An act that notes the value it finds as it starts (`_found`), and where it goes (`_to`)."""

    def _starts_here(self, state):
        super()._starts_here(state)
        try:
            self.__dict__["_found"] = float(now([self._rig.value.value], "a value")[0])
        except DiagnosticError:  # nothing says which of two came last
            self.__dict__["_found"] = None


def shares(rng: random.Random, keys: str, n: int, whole: bool) -> list:
    """The values that each of `n` parts may change: any, or where the parts play beside each other mostly its own."""
    return [keys] * n if whole or rng.random() < .15 else [keys[i % len(keys)] if n >= len(keys) else keys[i::n] for i in range(n)]


def tree(rng: random.Random, values: dict, keys: str = "uvw", depth: int = 3, held: bool = True, inside: bool = False):
    """A random tree; `held`: with things held to a moment; `inside` a group of animations, which holds only animations."""
    long = rng.choice((.05, .1, .25, .4, .5, 1) if inside else (.05, .1, .13, .25, .4, .5, 1, 1.21))
    if depth == 0 or rng.random() < .25:
        v, to = values[rng.choice(keys)], rng.randrange(-9, 10)
        kind = rng.random()
        if kind < .55:
            act = Seen(v, {long: to}, push=0)
            act.__dict__["_to"] = float(to)
            return act
        return P.Wait(long) if kind < .65 else v.animate(run_time=0 if kind < .75 else long).set_value(to)
    kind = rng.choice(("in turn", "beside", "succession", "group")) if not inside else rng.choice(("succession", "group"))
    lag = rng.choice((0, .3, .5, 1, 1, 1)) if kind == "succession" else rng.choice((0, 0, .3, 1, 1.4))
    mine = shares(rng, keys, rng.randrange(1, 4), kind in ("in turn", "succession") or kind == "group" and lag >= 1)
    parts = [tree(rng, values, its, depth - 1, held, inside or kind in ("succession", "group")) for its in mine]
    if kind in ("in turn", "beside"):
        if held and rng.random() < .3:
            it = rng.choice(parts)
            other = [x for x in parts if x is not it]
            point = rng.choice([rng.choice((.5, 1, 2.35, 4)), *(x.end for x in other), *(x.start + .35 for x in other)])
            it.at(point) if rng.random() < .7 else it.until(point)
        return (P.Sequential if kind == "in turn" else P.Parallel)(*parts)
    how, rate = {"run_time": rng.choice((.35, .8, 1.5, 2.33))} if rng.random() < .4 else {}, rng.choice(RATES)
    if any(isinstance(x, P.AnimationGroup) for x in parts) and rng.random() < .95:  # the build plays most of these at their own pace alone
        how, rate, lag = {}, P.linear, rng.choice((0, 1)) if kind == "group" else 1
    return (P.Succession if kind == "succession" else P.AnimationGroup)(*parts, rate_func=rate, lag_ratio=lag, **how)


def shown(wire: bytes, pld_ir) -> list:
    """The three values at each frame of the film; none where the build refuses it: two that change one value at once, or two moments that can't both be."""
    (file := pld_ir.tmp / "s.wire").write_bytes(wire)

    def run(*a):
        return subprocess.run([pld_ir.exe, *a], check=True, capture_output=True, text=True).stdout

    try:
        run("build", str(file), "-o", str(pld_ir.tmp / "s.pldn"))
    except subprocess.CalledProcessError as e:
        assert any(x in e.stderr for x in ("PROPERTY_CONFLICT", "AMBIGUOUS_PREDECESSOR", "TIMING_CONFLICT")), e.stderr
        return []
    ids = {n.get("key"): str(n["id"]) for n in json.loads(run("dump", str(pld_ir.tmp / "s.pldn")))["composition"]["nodes"]}
    return [{k: float.fromhex(json.loads(line)["nodes"][ids[k]]["properties"]["translation"][0]) for k in KEYS} for line in run("evaluate", str(pld_ir.tmp / "s.pldn")).splitlines()]


def of(leaf):
    """The value that a leaf changes; None for a wait."""
    return leaf.item._rig.value if isinstance(leaf.item, Seen) else getattr(leaf.item, "mobject", None)


def compared(seed: int, declared: bool, pld_ir, monkeypatch) -> tuple[int, int]:
    """Holds one tree's walk to its compile. Gives how many leaves it had, and how many of them the walk was sure of."""
    rng = random.Random(seed)
    s = P.Scene(fps=FPS)
    values = {k: ValueTracker(0) for k in KEYS}
    s.add(*(P.Dot(key=k).shift(v.value * P.RIGHT) for k, v in values.items()))
    walked, laid, begin = [], {}, []  # `begin`: the frame at which the play itself begins

    class Turns(TURNS):
        def __init__(self, units, order):
            super().__init__(units, order)
            walked[:] = [(leaf, order) for unit in units for leaf in unit if order is not None and leaf.clip in order.when]

    def emit(self):
        begin[:] = [self.solved_frame(order.play, "start") for _, order in walked[:1] if id(order.play) in self.intervals]
        laid.update({id(leaf.clip): (self.solved_frame(leaf.clip, "start"), self.solved_frame(leaf.clip, "end")) for leaf, *_ in walked})
        return EMIT(self)

    monkeypatch.setattr(script_state, "_Turns", Turns)
    monkeypatch.setattr(Compiler, "emit_leaves", emit)
    try:
        item = tree(rng, values, held=seed % 2 == 1)
        if declared:
            s.timeline = item
        else:
            if seed % 3:  # an earlier play, by whose end a second of the scene is known
                s.wait(rng.choice((.5, 1.13)))
            s.play(item)
        wire = s.to_wire()
    except (DiagnosticError, NotImplementedError, ValueError):  # the build doesn't play it
        return 0, 0
    finally:
        plain_reads.HOOK[0] = None
    sure, film, since = 0, shown(wire, pld_ir), next(iter(begin), 0)

    def on_its_way(leaf) -> bool:
        """Whether something else still moves its value as it begins, or begins to with it: the act takes that over where the film has it by then."""
        first, last = laid[id(leaf.clip)]
        return any(other is not leaf and laid[id(other.clip)][0] <= first < laid[id(other.clip)][1] and of(other) is of(leaf) for other, _ in walked)

    for leaf, order in walked:
        (begins, over), (known, ends) = order.when.frames(leaf.clip), (not more for more in order.when.later(leaf.clip))
        first, last = (k - since for k in laid[id(leaf.clip)])
        what = f"seed {seed}: the {type(leaf.item).__name__} of line {leaf.item.site[1]}"
        assert begins == first if known else begins <= first, (what, "begins", begins, first)
        assert over == last if ends else over <= last or not known, (what, "over", over, last)
        sure += known
        if film and known and last > first and not on_its_way(leaf) and order.when.own(leaf.item)[0] > first - 1 and (found := vars(leaf.item).get("_found")) is not None:
            key, to = next(k for k, v in values.items() if v is of(leaf)), vars(leaf.item)["_to"]
            has, near = film[min(first + since, len(film) - 1)][key], 1e-6
            if isinstance(order.places.get(id(leaf.item), (leaf.clip,))[0], P.AnimationGroup):  # it can be on its way at once, with the speed it has met
                found, near = min(max(has, min(found, to)), max(found, to)), .05
            assert abs(found - has) < near, (what, "finds", vars(leaf.item)["_found"], "where the film has", has, "on the way to", to)
    return len(walked), sure


@pytest.mark.parametrize("declared", [False, True], ids=["played", "declared"])
@pytest.mark.parametrize("some", range(10))
def test_the_walk_begins_each_where_the_compile_does(some, declared, pld_ir, monkeypatch) -> None:
    each = int(os.environ.get("PALLADION_WALKS", 12))
    leaves, sure = (sum(x) for x in zip(*(compared(seed, declared, pld_ir, monkeypatch) for seed in range(some * each, (some + 1) * each))))
    assert leaves >= each and sure > .25 * leaves, (leaves, sure)
