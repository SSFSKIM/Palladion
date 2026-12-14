"""The sampler's invariants over many seeds (pure Python: no Manim, no SDK): the release's spelling and the SDK's
mean the same times, and a play's operands are not shared where the release cannot share them."""

from __future__ import annotations

import re
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import grammar  # noqa: E402
import shrink  # noqa: E402

SEEDS = range(1, 20001)


def _anims(n):
    """The animations under a node (leaves other than Wait, `.animate`s, maps), each once."""
    if n["k"] == "group":
        return [a for m in n["members"] for a in _anims(m)]
    if n["k"] == "wrap":
        return _anims(n["member"])
    if n["k"] == "leaf" and n["cls"] == "Wait":
        return []
    return [n]


def _operands(a):
    if a["k"] == "animate":
        return {a["obj"]}
    if a["k"] == "map":
        return {a["over"]}
    return set(a.get("objs", [])) | ({a["target"]} if a.get("target") else set())


def _reserved(a):
    """The operands no other animation of the play may name: a morph's subject and target, a map's group."""
    if a["k"] == "map" or (a["k"] == "leaf" and a["cls"] in grammar.MORPHS):
        return _operands(a)
    return set()


def operand_problems(case):
    out = []
    for si, st in enumerate(case["timeline"]):
        if st["op"] != "play":
            continue
        anims = [a for n in st["items"] for a in _anims(n)]
        animated = [a["obj"] for a in anims if a["k"] == "animate"]
        if len(animated) != len(set(animated)):
            out.append(f"play {si}: two .animate of one object: {animated}")
        for i, a in enumerate(anims):
            for j, b in enumerate(anims):
                if i != j and _reserved(a) & _operands(b):
                    out.append(f"play {si}: {a.get('cls')} reserves {sorted(_reserved(a) & _operands(b))}, "
                               f"which {b.get('cls', b['k'])} names")
    return out


DOUBLE_PIN = re.compile(r"\.(?:at|until)\([^()]*\)\.(?:at|until)\(")


def test_every_sampled_case_keeps_its_operands_and_its_pins() -> None:
    bad = {}
    for seed in SEEDS:
        case = grammar.sample(seed)
        probs = operand_problems(case) + grammar.pin_problems(case)
        if DOUBLE_PIN.search(grammar.sdk_text(case)):
            probs.append("two pins on one SDK item")
        if probs:
            bad[seed] = probs
    assert not bad, dict(list(bad.items())[:5])


def test_the_sampler_still_draws_what_the_restrictions_guard() -> None:
    """The restrictions narrow the draw, not empty it: member pins, maps, morphs, .animate all still occur."""
    seen = {"member pin": 0, "root pin": 0, "map": 0, "morph": 0, "animate": 0, "map beside a morph": 0}
    for seed in range(1, 3001):
        case = grammar.sample(seed)
        for st in case["timeline"]:
            if st["op"] != "play":
                continue
            seen["root pin"] += bool(st.get("pin"))
            seen["member pin"] += grammar.has_pin({"timeline": [{**st, "pin": None}]})
            anims = [a for n in st["items"] for a in _anims(n)]
            kinds = {a["k"] if a["k"] != "leaf" or a["cls"] not in grammar.MORPHS else "morph" for a in anims}
            for k in ("map", "morph", "animate"):
                seen[k] += k in kinds
            seen["map beside a morph"] += {"map", "morph"} <= kinds
    assert all(v > 20 for v in seen.values()), seen


def test_shrinking_keeps_the_pin_invariant() -> None:
    for seed in range(1, 1501):
        case = grammar.sample(seed)
        if not grammar.has_pin(case):
            continue
        for c in shrink.reductions(case):
            assert not grammar.pin_problems(c), (seed, grammar.pin_problems(c))


# the two forms oracle-v1.1 drew (seeds 48 and 138 there): a member pinned in a pinned play, and a lone pinned item
# in a pinned play, which the SDK spelled as two `.at`s on one item
ANIM = {"k": "animate", "obj": "x", "method": "shift", "args": ["RIGHT"], "kw": {"run_time": 1.0}}
FT = {"k": "leaf", "cls": "FadeTransform", "objs": ["g"], "target": "z", "args": [], "kw": {"run_time": 0.77}}


@pytest.mark.parametrize("timeline", [
    [{"op": "play", "items": [{**ANIM, "pin": {"at": 1.0}}, FT], "pin": {"at": 1.0}}],
    [{"op": "play", "items": [{**ANIM, "pin": {"at": 0.3}}], "pin": {"at": 1.0}}],
    [{"op": "wait", "t": 0.5}, {"op": "play", "items": [{**ANIM, "pin": {"at": 0.3}}, FT], "pin": None}],
    [{"op": "play", "items": [{"k": "group", "cls": "MySequential", "kw": {},
                               "members": [FT, {**ANIM, "pin": {"at": 0.3}}]}], "pin": None}],
    [{"op": "play", "items": [{"k": "group", "cls": "MyParallel", "kw": {}, "pin": {"at": 0.3},
                               "members": [FT, {**ANIM, "pin": {"at": 0.3}}]}], "pin": None}],
])
def test_pins_whose_origins_differ_are_found(timeline) -> None:
    assert grammar.pin_problems({"timeline": timeline})


@pytest.mark.parametrize("timeline", [
    [{"op": "add", "objs": ["x"]}, {"op": "play", "items": [{**ANIM, "pin": {"at": 0.3}}, FT], "pin": None}],
    [{"op": "play", "items": [{"k": "group", "cls": "MySequential", "kw": {},
                               "members": [{**ANIM, "pin": {"at": 0.3}}, FT]}], "pin": None}],
    [{"op": "play", "items": [{"k": "group", "cls": "MyParallel", "kw": {},
                               "members": [FT, {**ANIM, "pin": {"until": 1.5}}]}], "pin": None}],
    [{"op": "wait", "t": 0.5}, {"op": "play", "items": [ANIM, FT], "pin": {"at": 1.0}}],
])
def test_pins_at_the_scenes_start_stand(timeline) -> None:
    assert grammar.pin_problems({"timeline": timeline}) == []
