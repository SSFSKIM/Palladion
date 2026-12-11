"""Transforms between groups of unequal member counts that guard (e) spares (C3 V3): at
every depth of Manim's alignment where the two member lists differ in length, the shorter
is not one the scene holds (a `Transform`'s or `ReplacementTransform`'s target, which
Manim aligns through a copy; a `TransformFromCopy`'s source, likewise), so Manim's padding
writes copies only into copies. Each case puts the transform's held side in an owner, then
replaces into it and fades the owner, played in the pinned Manim CE 0.20.1's dry run as
`generate.py` plays a case.

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s python/palladion/timeline/tests/scenelist_gen/padding.py

writes `padding.json` beside this file; `test_owners.py` compares the model's lists after
every play with these (through the compile, where the SDK writes the transform), and
checks the guard spares each.
"""

from __future__ import annotations

import importlib.util
import json
import random
from pathlib import Path

OUT = Path(__file__).resolve().parent / "padding.json"
SEED = 20261213
COUNT = 90
SHAPES = ["Square", "Circle", "Triangle", "Star", "Dot"]
KINDS = ["Transform", "ReplacementTransform", "TransformFromCopy"]


def case(rng: random.Random, n: int, kind: str | None = None, nested: bool | None = None) -> dict:
    kind = kind or rng.choice(KINDS)
    nested = rng.random() < 0.4 if nested is None else nested
    leaves: dict = {}
    groups: list = []
    fresh = iter(range(1000))

    def leaf(prefix: str) -> str:
        name = f"{prefix}{next(fresh)}"
        leaves[name] = rng.choice(SHAPES)
        return name

    def group(name: str, members: list) -> str:
        groups.append([name, members])
        return name

    long_n = rng.randint(2, 4)
    short_n = rng.randint(1, long_n - 1)
    if nested:  # equal at the top, unequal one level down
        inner_long = group("hl", [leaf("x") for _ in range(long_n)])
        inner_short = group("cl", [leaf("y") for _ in range(short_n)])
        held = group("h", [inner_long, leaf("x")])
        other = group("c", [inner_short, leaf("y")])
    else:
        held = group("h", [leaf("x") for _ in range(long_n)])
        other = group("c", [leaf("y") for _ in range(short_n)])
    # the held side is the longer: a Transform's or RT's source, a TFC's target
    source, target = (held, other) if kind != "TransformFromCopy" else (other, held)
    owner = group("g", [held if kind != "TransformFromCopy" else source, leaf("z")])
    steps: list = [["add", ["g"]]]
    if kind == "TransformFromCopy":
        steps.append(["play", [{"a": kind, "m": source, "t": target, "label": "a1"}]])
        written = target  # on the scene after the copy's clean-up
    else:
        steps.append(["play", [{"a": kind, "m": source, "t": target, "label": "a1"}]])
        written = target if kind == "ReplacementTransform" else source
    members = dict(groups)
    inner = [m for m in members[written] if m not in members]
    u = leaf("u")
    steps.append(["play", [{"a": "ReplacementTransform", "m": rng.choice(inner), "t": u, "label": "a2"}]])
    steps.append(["play", [{"a": "FadeOut", "m": "g", "label": "a3"}]])
    return {"name": f"pad{n:04d}", "leaves": leaves, "groups": groups, "steps": steps}


def equation() -> dict:
    """Hand row 14's shape: a part of an equation (two glyphs) replaced by a one-part, one-glyph
    equation, then the equation faded."""
    return {"name": "pad_equation",
            "leaves": {"a": "Square", "two": "Dot", "plus": "Star", "b": "Circle", "two2": "Dot", "c": "Triangle"},
            "groups": [["p0", ["a", "two"]], ["p1", ["plus"]], ["p2", ["b", "two2"]], ["eq", ["p0", "p1", "p2"]],
                       ["c0", ["c"]], ["t", ["c0"]]],
            "steps": [["add", ["eq"]], ["play", [{"a": "ReplacementTransform", "m": "p0", "t": "t", "label": "a1"}]],
                      ["play", [{"a": "FadeOut", "m": "eq", "label": "a2"}]]]}


def main() -> None:
    spec = importlib.util.spec_from_file_location("generate", Path(__file__).resolve().parent / "generate.py")
    gen = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gen)
    gen.require_hash_seed()
    rng, cases, excluded = random.Random(SEED), [], {}
    made = [equation()]
    for n in range(COUNT):  # every kind, flat and nested, in turn, then at random
        made.append(case(rng, n, *((KINDS[n % 3], n % 6 >= 3) if n < 6 else ())))
    for c in made:
        try:
            c["after"] = gen.play_case(c)
        except gen.Excluded as e:
            excluded[str(e)] = excluded.get(str(e), 0) + 1
            continue
        cases.append(c)
    out = {"manim": gen.M.__version__, "generator": "python/palladion/timeline/tests/scenelist_gen/padding.py",
           "hash_seed": gen.HASH_SEED, "seed": SEED, "tried": len(made), "excluded": excluded, "cases": cases}
    OUT.write_text(json.dumps(out, separators=(",", ":")) + "\n")
    print(f"{len(cases)} cases of {len(made)} (excluded {excluded}) -> {OUT.name}")


if __name__ == "__main__":
    main()
