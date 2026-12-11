"""Lagged groups whose members run for different lengths (C3 V3): a `LaggedStart` with
its `lag_ratio` set, one of whose members brings an owner onto the scene (a fade of it, a
replacement or copy that writes it, a `FadeTransform` to it), and a later replacement
that writes into that owner, played in the pinned Manim CE 0.20.1's dry run as
`generate.py` plays a case (its vocabulary, with `run_time` and `lag_ratio`).

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s python/palladion/timeline/tests/scenelist_gen/lagged.py

writes `lagged.json` beside this file. Manim makes its list edits at a group's set-up and
clean-up, never at a member's own start or end, so a member's length and the lag move
none of them; `test_owners.py` builds each case as an SDK script, timings included, and
compares the compile's lists after every play with these.
"""

from __future__ import annotations

import importlib.util
import json
import random
from pathlib import Path

OUT = Path(__file__).resolve().parent / "lagged.json"
SEED = 20261212
COUNT = 120

RUN_TIMES = [0.5, 1.0, 1.5, 2.0, 3.0]
LAG_RATIOS = [0.1, 0.25, 0.5, 0.8, 1.5]
INTRODUCERS = ["FadeIn", "ReplacementTransform", "TransformFromCopy", "FadeTransform"]


def case(rng: random.Random, n: int) -> dict:
    leaves = {"p": "Square", "r": "Circle", "q": "Dot", "a": "Star", "b": "Triangle", "t": "Triangle",
              "u": "Square"}
    nested = rng.random() < 0.3
    groups = [["g", ["p", "r"]]] + ([["h", ["g", "q"]]] if nested else [])
    labels = iter(f"a{i}" for i in range(1, 100))

    def timed(a: dict) -> dict:
        return {**a, "run_time": rng.choice(RUN_TIMES)}

    how = rng.choice(INTRODUCERS)
    owner = "h" if nested and how == "FadeIn" and rng.random() < 0.5 else "g"  # fade the group holding g
    intro = timed({"a": "FadeIn", "m": owner, "label": next(labels)} if how == "FadeIn"
                  else {"a": how, "m": "a", "t": "g", "label": next(labels)})
    others = [timed(x) for x in rng.sample([
        {"a": "FadeIn", "m": "b", "label": next(labels)},
        {"a": "Indicate", "m": "a", "label": next(labels)},
        {"a": "Wait", "label": next(labels)},
        {"a": "FadeOut", "m": "b", "label": next(labels)},
    ], rng.randint(1, 2))]
    members = [intro, *others]
    rng.shuffle(members)
    if len({m["run_time"] for m in members}) == 1:  # members of unequal length
        members[-1]["run_time"] = next(x for x in RUN_TIMES if x != members[0]["run_time"])
    lagged = {"a": "LaggedStart", "label": next(labels), "anims": members, "lag_ratio": rng.choice(LAG_RATIOS)}
    play = lagged
    if rng.random() < 0.2:  # the lagged group inside an AnimationGroup beside a member of its own
        play = {"a": "AnimationGroup", "label": next(labels),
                "anims": [lagged, timed({"a": "Indicate", "m": "a", "label": next(labels)})]}
    steps: list = [["add", ["a"] + (["b"] if rng.random() < 0.5 else [])], ["play", [play]]]
    if rng.random() < 0.4:
        steps.append(["play", [timed({"a": "Indicate", "m": "q" if nested else "a", "label": next(labels)})]])
    source = rng.choice(["p", "r"])
    steps.append(["play", [timed({"a": "ReplacementTransform", "m": source, "t": "t", "label": next(labels)})]])
    if rng.random() < 0.5:
        steps.append(["play", [timed({"a": "ReplacementTransform", "m": "t", "t": "u", "label": next(labels)})]])
    steps.append(["play", [{"a": "FadeOut", "m": owner, "label": next(labels)}]])
    return {"name": f"lag{n:04d}", "leaves": leaves, "groups": groups, "steps": steps}


def main() -> None:
    spec = importlib.util.spec_from_file_location("generate", Path(__file__).resolve().parent / "generate.py")
    gen = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gen)
    gen.require_hash_seed()
    rng, cases, excluded = random.Random(SEED), [], {}
    for n in range(COUNT):
        c = case(rng, n)
        try:
            c["after"] = gen.play_case(c)
        except gen.Excluded as e:
            excluded[str(e)] = excluded.get(str(e), 0) + 1
            continue
        cases.append(c)
    out = {"manim": gen.M.__version__, "generator": "python/palladion/timeline/tests/scenelist_gen/lagged.py",
           "hash_seed": gen.HASH_SEED, "seed": SEED, "tried": COUNT, "excluded": excluded, "cases": cases}
    OUT.write_text(json.dumps(out, separators=(",", ":")) + "\n")
    print(f"{len(cases)} cases of {COUNT} (excluded {excluded}) -> {OUT.name}")


if __name__ == "__main__":
    main()
