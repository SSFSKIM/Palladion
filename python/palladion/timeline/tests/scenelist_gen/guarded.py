"""The guards' property against the pinned Manim (C3 V3): timelines that vary what the
two guards the model keeps for Manim's list edits depend on (a member list Manim's
alignment pads or pushes into, a reversed `Write`'s inverted member lists) and what
`ShowSubmobjectsOneByOne` reads, played in the pinned Manim CE 0.20.1's dry run as
`generate.py` plays a case (its vocabulary, with `parents`).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I python/palladion/timeline/tests/scenelist_gen/guarded.py

writes `guarded.json` beside this file: the cases a read of the guards reproduced (by
name), then generated timelines over subjects with points of their own and without,
nesting of unequal depth on either side of a `Transform`, `ReplacementTransform`,
`TransformFromCopy` or `FadeTransformPieces`, members shared between groups and not, a
reversed `Write` (kept on the scene or not), and a replacement (a write) or a fade of a
member (a split) in the same play as the kind or in a later one. Manim's copies are
recorded wherever they land (`"copies": "all"`, named "?"). `test_owners.py` holds one
property over all of them: with the guards on, the model stops, or its lists after every
play are Manim's, where a member list's faded copies are left out until a play edits
that list (or a copy reaches a scene list), and by that play the model has stopped.
"""

from __future__ import annotations

import importlib.util
import json
import random
from pathlib import Path

OUT = Path(__file__).resolve().parent / "guarded.json"
SEED = 20261215
COUNT = 700
SHAPES = ["Square", "Circle", "Triangle", "Star", "Dot"]
ALIGN = ["Transform", "ReplacementTransform", "TransformFromCopy", "FadeTransformPieces"]


def rt(m, t, label):
    return {"a": "ReplacementTransform", "m": m, "t": t, "label": label}


def fade(kind, m, label, **kw):
    return {"a": kind, "m": m, "label": label, **kw}


def reproductions() -> list[dict]:
    """The read's repros, as cases."""
    def case(name, leaves, groups, steps, parents=()):
        return {"name": name, "leaves": leaves, "parents": [list(p) for p in parents], "groups": groups,
                "copies": "all", "steps": steps}

    rw = {"a": "Write", "m": "g", "reverse": True, "remover": False, "label": "w"}
    return [
        case("read_unwrite_replace", {"old": "Square", "w0": "Circle", "new": "Dot", "c": "Star"},
             [["left", ["old", "w0"]], ["right", ["new", "c"]], ["g", ["left", "right"]]],
             [["add", ["g"]], ["play", [rt("old", "new", "a1"), rw]], ["play", [fade("FadeOut", "g", "a2")]]]),
        case("read_unwrite_split", {"a": "Square", "b": "Circle", "c": "Dot"}, [["g", ["a", "b", "c"]]],
             [["add", ["g"]], ["play", [fade("FadeOut", "a", "a1"), rw]], ["play", [fade("FadeOut", ["b", "c"], "a2")]]]),
        case("read_nested_padding",
             {"a1": "Square", "a2": "Circle", "b1": "Dot", "c1": "Star", "c2": "Square", "c3": "Circle",
              "z": "Triangle", "t": "Dot"},
             [["A", ["a1", "a2"]], ["B", ["b1"]], ["h", ["A", "B"]], ["C", ["c1", "c2", "c3"]], ["c", ["C"]],
              ["g", ["h", "z"]]],
             [["add", ["g"]], ["play", [{"a": "Transform", "m": "h", "t": "c", "label": "a1"}]],
              ["play", [rt("a2", "t", "a2")]], ["play", [fade("FadeOut", "a1", "a3")]]]),
        case("read_pieces_padding", {"x0": "Square", "x1": "Circle", "y0": "Dot", "y1": "Star", "y2": "Square",
                                     "t": "Triangle"},
             [["h", ["x0", "x1"]], ["c", ["y0", "y1", "y2"]]],
             [["add", ["h"]], ["play", [{"a": "FadeTransformPieces", "m": "h", "t": "c", "label": "a1"}]],
              ["play", [fade("FadeIn", "h", "a2")]], ["play", [rt("x1", "t", "a3")]]]),
        case("read_same_play_padding", {"x0": "Square", "x1": "Circle", "z": "Dot", "y0": "Star", "y1": "Square",
                                        "y2": "Circle", "t": "Triangle"},
             [["h", ["x0", "x1"]], ["g", ["h", "z"]], ["c", ["y0", "y1", "y2"]]],
             [["add", ["g"]], ["play", [{"a": "Transform", "m": "h", "t": "c", "label": "a1"}, rt("x1", "t", "a2")]],
              ["play", [fade("FadeOut", "g", "a3")]]]),
        # an alignment that reaches what an earlier alignment reached (the record's coarse mark;
        # one that reaches an object through two places raises in Manim's interpolation)
        case("align_again", {"x0": "Square", "x1": "Circle", "y0": "Dot", "y1": "Star", "y2": "Square",
                             "w0": "Dot", "t": "Triangle", "z": "Star"},
             [["h", ["x0", "x1"]], ["c", ["y0", "y1", "y2"]], ["k", ["w0"]], ["g", ["h", "z"]]],
             [["add", ["g"]], ["play", [{"a": "Transform", "m": "h", "t": "c", "label": "a1"}]],
              ["play", [{"a": "Transform", "m": "h", "t": "k", "label": "a2"}]],
              ["play", [rt("x0", "t", "a3")]], ["play", [fade("FadeOut", "g", "a4")]]]),
        case("read_one_by_one_pointed", {"d": "Dot", "r": "Circle", "t": "Triangle"}, [],
             [["add", ["sq", "r"]], ["play", [{"a": "ShowSubmobjectsOneByOne", "m": "sq", "label": "G"}]],
             ["play", [rt("sq", "t", "a2")]]], parents=[("sq", "Square", ["d"])]),
        case("read_one_by_one_bare", {"r": "Circle", "t": "Triangle"}, [],
             [["add", ["sq", "r"]], ["play", [{"a": "ShowSubmobjectsOneByOne", "m": "sq", "label": "G"}]],
             ["play", [rt("sq", "t", "a2")]]], parents=[("sq", "Square", [])]),
    ]


def generated(rng: random.Random, n: int) -> dict:
    leaves: dict = {}
    parents: list = []
    groups: list = []
    kids: dict = {}  # name -> members
    count = iter(range(10_000))
    labels = iter(f"a{i}" for i in range(1, 1000))

    def leaf(prefix="x"):
        name = f"{prefix}{next(count)}"
        leaves[name] = rng.choice(SHAPES)
        kids[name] = []
        return name

    def node(depth, prefix="x", pool=None):
        """A tree: a leaf, an object with points holding leaves, or a VGroup of nodes; `pool`
        offers existing leaves to share."""
        r = rng.random()
        if depth == 0 or r < 0.25:
            if pool and rng.random() < 0.3:
                return rng.choice(pool)
            return leaf(prefix)
        if r < 0.4:
            name = f"P{next(count)}"
            members = [leaf(prefix) for _ in range(rng.randint(0, 2))]
            parents.append([name, rng.choice(["Square", "Circle", "Star"]), members])
            kids[name] = members
            return name
        name = f"G{next(count)}"
        members = list(dict.fromkeys(node(depth - 1, prefix, pool) for _ in range(rng.randint(1, 3))))
        groups.append([name, members])
        kids[name] = members
        return name

    def family(x):
        out = [x]
        for m in kids[x]:
            out += family(m)
        return list(dict.fromkeys(out))

    a = node(rng.randint(1, 3))
    shared = [x for x in family(a) if not kids[x]]
    b = node(rng.randint(0, 2), pool=shared if rng.random() < 0.5 else None)
    g = f"G{next(count)}"
    groups.append([g, list(dict.fromkeys([a, b, leaf("z")]))])
    kids[g] = groups[-1][1]
    on = family(g)
    steps: list = [["add", [g]]]

    def write_or_split(x):
        """A replacement of a member of `x`'s family, or a fade of one (a split)."""
        members = [m for m in family(x) if m != x] or [x]
        m = rng.choice(members)
        r = rng.random()
        if r < 0.45:
            return rt(m, leaf("t"), next(labels))
        if r < 0.8:
            return fade("FadeOut", m, next(labels))
        return fade("FadeIn", m, next(labels))

    def quiet(x):
        return rng.choice([fade("Indicate", x, next(labels)), fade("FadeIn", x, next(labels))])

    for _ in range(rng.randint(1, 3)):
        r = rng.random()
        x = rng.choice(on)
        if r < 0.55:  # an alignment
            kind = rng.choice(ALIGN)
            other = node(rng.randint(0, 3), prefix="y")
            held = x
            anim = {"a": kind, "m": held, "t": other, "label": next(labels)}
            if kind == "TransformFromCopy":  # its target is the one Manim aligns
                anim = {"a": kind, "m": other, "t": held, "label": anim["label"]}
            play = [anim]
            if rng.random() < 0.35:
                play.append(write_or_split(held))
                rng.shuffle(play)
            steps.append(["play", play])
            if kind == "TransformFromCopy":
                on += family(held)
            elif kind == "ReplacementTransform":
                on += family(other)
            if rng.random() < 0.5:
                steps.append(["play", [rng.choice([quiet(held), fade("FadeIn", held, next(labels))])]])
        elif r < 0.85:  # a reversed Write, with a step beside it
            if rng.random() < 0.6:
                w = {"a": "Write", "m": x, "reverse": True, "remover": False, "label": next(labels)}
            else:
                w = {"a": "Unwrite", "m": x, "label": next(labels)}
            beside = rng.choice([write_or_split(x), write_or_split(g), quiet(rng.choice(on)),
                                 {"a": "Succession", "label": next(labels),
                                  "anims": [{"a": "Wait", "label": next(labels), "run_time": 0.5},
                                            dict(write_or_split(x), run_time=0.5)]}])
            play = [w, beside]
            rng.shuffle(play)
            steps.append(["play", play])
        else:
            steps.append(["play", [{"a": "ShowSubmobjectsOneByOne", "m": x, "label": next(labels)}]])
        if rng.random() < 0.6:
            steps.append(["play", [write_or_split(rng.choice(on))]])
    steps.append(["play", [fade("FadeOut", g, next(labels))]])
    return {"name": f"grd{n:04d}", "leaves": leaves, "parents": parents, "groups": groups, "copies": "all",
            "steps": steps}


def main() -> None:
    spec = importlib.util.spec_from_file_location("generate", Path(__file__).resolve().parent / "generate.py")
    gen = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gen)
    rng, cases, excluded = random.Random(SEED), [], {}
    for c in reproductions():
        c["after"] = gen.play_case(c, copies="all")  # a repro is never excluded
        cases.append(c)
    for n in range(COUNT):
        c = generated(rng, n)
        try:
            c["after"] = gen.play_case(c, copies="all")
        except gen.Excluded as e:
            excluded[str(e)] = excluded.get(str(e), 0) + 1
            continue
        cases.append(c)
    out = {"manim": gen.M.__version__, "generator": "python/palladion/timeline/tests/scenelist_gen/guarded.py",
           "seed": SEED, "tried": COUNT, "excluded": excluded, "cases": cases}
    OUT.write_text(json.dumps(out, separators=(",", ":")) + "\n")
    print(f"{len(cases)} cases ({len(cases) - len(reproductions())} generated of {COUNT}; excluded {excluded}) "
          f"-> {OUT.name}")


if __name__ == "__main__":
    main()
