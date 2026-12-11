"""The guards' property against the pinned Manim (C3 V3): timelines that vary what the
two guards the model keeps for Manim's list edits depend on (a member list Manim's
alignment pads or pushes into, a reversed `Write`'s inverted member lists) and what
`ShowSubmobjectsOneByOne` reads, played in the pinned Manim CE 0.20.1's dry run as
`generate.py` plays a case (its vocabulary, with `parents`).

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s python/palladion/timeline/tests/scenelist_gen/guarded.py

writes `guarded.json` beside this file: the cases the reads of the guards reproduced (by
name), then generated timelines over subjects with points of their own and without,
nesting of unequal depth on either side of a `Transform`, `ReplacementTransform`,
`TransformFromCopy`, `FadeTransformPieces` or `FadeTransform`, partners fresh or on the
scene (which an earlier alignment may have reached), members shared between groups and
not, a reversed `Write` (kept on the scene or not), a `TransformMatchingShapes` of what
earlier steps may have aligned, and beside an alignment in its play a replacement (a
write) or a fade of a member (a split), a reversed `Write` of an object holding it, a
second alignment that meets either side, a `Succession` that begins it late, or an
`Indicate`, `FadeIn` or `FadeOut` of either side's family, some of them as a Parallel
whose leaves end apart (one Manim play, each leaf cleaned up at its end in the order
given; overlapping plays in the model, a shorter leaf cleaned up at its own end; given in
the order both clean up in); then a replacement in the partner's family; and a write or a
split in a later play. Manim's copies are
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
COUNT = 1000
SHAPES = ["Square", "Circle", "Triangle", "Star", "Dot"]
ALIGN = ["Transform", "ReplacementTransform", "TransformFromCopy", "FadeTransformPieces", "FadeTransform"]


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
        # the second read's: an alignment in the same play as a reversed `Write` of its family
        # (Manim aligns the reversed lists)
        case("read2_unwrite_aligner",
             {"a1": "Square", "a2": "Circle", "b1": "Dot", "z": "Star", "p": "Square", "q": "Circle", "r": "Dot",
              "t": "Triangle"},
             [["A", ["a1", "a2"]], ["B", ["b1"]], ["h", ["A", "B"]], ["g", ["h", "z"]], ["C1", ["p", "q"]],
              ["C2", ["r"]], ["c", ["C1", "C2"]]],
             [["add", ["g"]], ["play", [rw, {"a": "Transform", "m": "h", "t": "c", "label": "a1"}]],
              ["play", [rt("b1", "t", "a2")]], ["play", [fade("FadeOut", "g", "a3")]]]),
        # an alignment in a `Succession` that begins after another alignment of the play padded
        # its partner
        case("read2_succession_aligner",
             {"h0": "Square", "h1": "Circle", "h2": "Dot", "c0": "Star", "c1": "Square", "d0": "Circle",
              "d1": "Dot", "d2": "Star", "d3": "Square", "z": "Triangle", "t": "Triangle"},
             [["h", ["h0", "h1", "h2"]], ["c", ["c0", "c1"]], ["d", ["d0", "d1", "d2", "d3"]], ["g", ["h", "c", "z"]]],
             [["add", ["g"]],
              ["play", [{"a": "Succession", "label": "s", "anims": [
                  {"a": "Wait", "label": "w", "run_time": 0.5},
                  {"a": "Transform", "m": "h", "t": "c", "label": "a1", "run_time": 0.5}]},
                  {"a": "Transform", "m": "c", "t": "d", "label": "a2"}]],
              ["play", [rt("h0", "t", "a3")]], ["play", [fade("FadeOut", "g", "a4")]]]),
        # a TransformMatchingShapes whose source's family an earlier alignment pushed (Manim
        # raises with the replacement beside it; its parts are not the model's without)
        case("read2_matching_after_push",
             {"x0": "Square", "z": "Circle", "e0": "Dot", "e1": "Dot", "t": "Triangle", "T0": "Square",
              "T1": "Circle"},
             [["g", ["x0", "z"]], ["D", ["e0", "e1"]], ["T", ["T0", "T1"]]],
             [["add", ["g"]], ["play", [{"a": "Transform", "m": "x0", "t": "D", "label": "a1"}]],
              ["play", [rt("x0", "t", "a2"), {"a": "TransformMatchingShapes", "m": "g", "t": "T", "label": "M"}]]]),
        case("read2_matching_after_push_alone",
             {"x0": "Square", "z": "Circle", "e0": "Dot", "e1": "Dot", "T0": "Square", "T1": "Circle"},
             [["g", ["x0", "z"]], ["D", ["e0", "e1"]], ["T", ["T0", "T1"]]],
             [["add", ["g"]], ["play", [{"a": "Transform", "m": "x0", "t": "D", "label": "a1"}]],
              ["play", [{"a": "TransformMatchingShapes", "m": "g", "t": "T", "label": "M"}]],
              ["play", [fade("FadeOut", "T", "a3")]]]),
        # FadeTransform's and FadeTransformPieces' clean-up restores the source, which aligns it
        # with its state saved at the play's start, after a replacement of the play changed it
        case("read2_pieces_restore",
             {"a": "Square", "b": "Circle", "z": "Dot", "T0": "Star", "T1": "Square", "t": "Triangle"},
             [["h", ["a", "b"]], ["g", ["h", "z"]], ["T", ["T0", "T1"]]],
             [["add", ["g"]], ["play", [rt("a", "b", "a1"), {"a": "FadeTransformPieces", "m": "h", "t": "T",
                                                             "label": "a2"}]],
              ["play", [fade("FadeIn", "h", "a3")]], ["play", [rt("b", "t", "a4")]],
              ["play", [fade("FadeOut", "h", "a5")]]]),
        # a replace that finds nothing while a reversed Write is open: Manim raises
        case("read2_unwrite_raise", {"x": "Square", "a": "Circle", "b": "Dot", "t": "Triangle"}, [["g", ["a", "b"]]],
             [["add", ["g", "x"]], ["play", [fade("FadeOut", "x", "a1"), rt("x", "t", "a2"),
                                             {"a": "Unwrite", "m": "g", "label": "a3"}]]]),
        # the third read's: a Parallel whose leaves end apart is one Manim play (each cleaned up at
        # the play's end, in the order given) and overlapping plays in the model (a shorter leaf
        # cleaned up at its own end); the order given here is one both clean up in
        case("read3_par_unwrite_aligner",
             {"a1": "Square", "a2": "Circle", "b1": "Dot", "z": "Star", "p": "Square", "q": "Circle", "r": "Dot"},
             [["A", ["a1", "a2"]], ["B", ["b1"]], ["h", ["A", "B"]], ["g", ["h", "z"]], ["C1", ["p", "q"]],
              ["C2", ["r"]], ["c", ["C1", "C2"]]],
             [["add", ["g", "c"]],
              ["play", [dict(rw, run_time=2), {"a": "TransformFromCopy", "m": "c", "t": "h", "label": "a1"}]],
              ["play", [fade("FadeOut", "b1", "a2")]], ["play", [fade("FadeOut", "g", "a3")]]]),
        *(case(f"read3_par_{name}_restore",
               {"a": "Square", "b": "Circle", "z": "Dot", "T0": "Star", "T1": "Square", "t": "Triangle"},
               [["h", ["a", "b"]], ["g", ["h", "z"]], ["T", ["T0", "T1"]]],
               [["add", ["g"]], ["play", [rt("a", "b", "a1"), {"a": kind, "m": "h", "t": "T", "label": "a2",
                                                               "run_time": 2}]],
                ["play", [fade("FadeIn", "h", "a3")]], ["play", [rt("b", "t", "a4")]],
                ["play", [fade("FadeOut", "h", "a5")]]])
          for name, kind in (("fade", "FadeTransform"), ("pieces", "FadeTransformPieces"))),
        # a Succession member that begins after the shorter leaf's clean-up in the model
        case("read3_par_late_succession",
             {"a": "Square", "b": "Circle", "z": "Dot", "T0": "Star", "T1": "Square", "t": "Triangle"},
             [["h", ["a", "b"]], ["g", ["h", "z"]], ["T", ["T0", "T1"]]],
             [["add", ["g"]],
              ["play", [rt("a", "b", "a1"), {"a": "Succession", "label": "s", "anims": [
                  {"a": "Wait", "label": "w", "run_time": 1.5},
                  {"a": "FadeTransform", "m": "h", "t": "T", "label": "a2", "run_time": 0.5}]}]],
              ["play", [fade("FadeIn", "h", "a3")]], ["play", [rt("b", "t", "a4")]],
              ["play", [fade("FadeOut", "h", "a5")]]]),
        case("read2_fade_restore",
             {"a": "Square", "b": "Circle", "z": "Dot", "T0": "Star", "T1": "Square", "t": "Triangle"},
             [["h", ["a", "b"]], ["g", ["h", "z"]], ["T", ["T0", "T1"]]],
             [["add", ["g"]], ["play", [rt("a", "b", "a1"), {"a": "FadeTransform", "m": "h", "t": "T",
                                                             "label": "a2"}]],
              ["play", [fade("FadeIn", "h", "a3")]], ["play", [rt("b", "t", "a4")]],
              ["play", [fade("FadeOut", "h", "a5")]]]),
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

    def aligner(held, other, kind=None):
        kind = kind or rng.choice(ALIGN)
        if kind == "TransformFromCopy":  # its target is the one Manim aligns
            return {"a": kind, "m": other, "t": held, "label": next(labels)}
        return {"a": kind, "m": held, "t": other, "label": next(labels)}

    def holding(x):
        return [y for y in on if x in family(y)]

    def ended_apart(play):
        """The play as a Parallel whose leaves end apart: one Manim play, whose leaves Manim
        cleans up at its end in the order given, and overlapping plays in the model, which
        cleans a shorter one up at its own end; given in the order both clean up in (a
        reversed Write that stays, which cleans up nothing, first)."""
        out = []
        for a in play:
            a = dict(a)
            if a["a"] == "Succession":  # its last member begins late: after a shorter leaf's end in the model
                a["anims"] = [dict(a["anims"][0], run_time=1.5), dict(a["anims"][1], run_time=0.5)]
            else:
                a["run_time"] = rng.choice([0.5, 1.0, 2.0])
            out.append(a)
        length = lambda a: a.get("run_time", 2.0)  # noqa: E731 (a Succession's: 1.5 + 0.5)
        if len({length(a) for a in out}) == 1:
            x = next(a for a in out if a["a"] != "Succession")
            x["run_time"] = 0.5 if length(x) != 0.5 else 1.0
        first = [a for a in out if a["a"] == "Write"]
        return first + sorted((a for a in out if a["a"] != "Write"), key=length)

    for _ in range(rng.randint(1, 3)):
        r = rng.random()
        x = rng.choice(on)
        groups_on = [y for y in on if len(kids[y]) >= 2]
        if r < 0.15 and groups_on:  # a Parallel whose leaves end apart, in one of the third read's shapes
            h = rng.choice(groups_on)
            shape = rng.choice(["unwrite", "restore", "late"])
            if shape == "unwrite":  # the reversal begins first; the alignment sees the reversed lists
                play = [{"a": "Write", "m": rng.choice(holding(h)), "reverse": True, "remover": False,
                         "label": next(labels), "run_time": 2.0},
                        dict(aligner(h, node(rng.randint(1, 3), prefix="y"),
                                     rng.choice(["Transform", "TransformFromCopy", "ReplacementTransform"])),
                             run_time=1.0)]
            else:  # a shorter replacement inside it cleaned up first, then the source restored
                a_, b_ = rng.sample(kids[h], 2)
                fade_kind = rng.choice(["FadeTransform", "FadeTransformPieces"])
                ft = {"a": fade_kind, "m": h, "t": node(rng.randint(0, 2), prefix="y"), "label": next(labels)}
                late = {"a": "Succession", "label": next(labels),
                        "anims": [{"a": "Wait", "label": next(labels), "run_time": 1.5}, dict(ft, run_time=0.5)]}
                play = [dict(rt(a_, b_, next(labels)), run_time=1.0),
                        late if shape == "late" else dict(ft, run_time=2.0)]
                steps.append(["play", play])
                play = [fade("FadeIn", h, next(labels))]
            steps.append(["play", play])
            inner = [y for y in family(h) if y != h]
            if inner and rng.random() < 0.8:  # a later write into its family
                steps.append(["play", [rng.choice([rt(rng.choice(inner), leaf("t"), next(labels)),
                                                   fade("FadeOut", rng.choice(inner), next(labels))])]])
        elif r < 0.6:  # an alignment
            held = x
            r2 = rng.random()  # what goes beside it (below)
            others = [y for y in dict.fromkeys(on) if y != held and y not in family(held) and held not in family(y)]
            if others and rng.random() < (0.5 if r2 < 0.75 else 0.3):  # a partner on the scene, which an earlier
                other = rng.choice(others)                               # alignment may have reached
            else:
                other = node(rng.randint(0, 3), prefix="y")
            anim = aligner(held, other)
            kind = anim["a"]
            play = [anim]
            if r2 < 0.2:  # a step of its family beside it
                play.append(write_or_split(held))
            elif r2 < 0.35:  # a reversed Write of an object whose family holds it
                play.append({"a": "Write", "m": rng.choice(holding(held)), "reverse": True, "remover": False,
                             "label": next(labels)})
            elif r2 < 0.5:  # a second alignment that meets either side's family
                near = [y for y in family(held) + (family(other) if other in on else []) if y in on]
                play.append(aligner(rng.choice(near), node(rng.randint(0, 2), prefix="y"),
                                    rng.choice(["Transform", "FadeTransformPieces", "FadeTransform"])))
            elif r2 < 0.6:  # an alignment in a Succession, after another step of the play
                play = [{"a": "Succession", "label": next(labels),
                         "anims": [{"a": "Wait", "label": next(labels), "run_time": 0.5}, dict(anim, run_time=0.5)]}]
                if rng.random() < 0.7:
                    near = [y for y in family(held) + (family(other) if other in on else []) if y in on]
                    play.append(rng.choice([aligner(rng.choice(near), node(rng.randint(0, 2), prefix="y"),
                                                    "Transform"), write_or_split(held)]))
            elif r2 < 0.75:  # a kind that never changes a member list, on either side's family
                near = [y for y in family(held) + (family(other) if other in on else [])]
                play.append(rng.choice([quiet(rng.choice(near)), fade("FadeOut", rng.choice(near), next(labels))]))
            rng.shuffle(play)
            if len(play) > 1 and rng.random() < 0.35:
                play = ended_apart(play)
            steps.append(["play", play])
            inner = [y for y in family(other) if y != other]
            if len(play) > 1 and inner and rng.random() < 0.7:  # a later write into the partner's family
                steps.append(["play", [rt(rng.choice(inner), leaf("t"), next(labels))]])
            if kind == "TransformFromCopy":
                on += family(held)
            elif kind in ("ReplacementTransform", "FadeTransform", "FadeTransformPieces"):
                on += family(other)
            if rng.random() < 0.5:
                steps.append(["play", [rng.choice([quiet(held), fade("FadeIn", held, next(labels))])]])
        elif r < 0.8:  # a reversed Write, with a step beside it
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
        elif r < 0.9:  # a TransformMatchingShapes of what earlier steps may have aligned
            play = [{"a": "TransformMatchingShapes", "m": x, "t": node(rng.randint(0, 2), prefix="y"),
                     "label": next(labels)}]
            if rng.random() < 0.3:
                play.append(write_or_split(x))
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
    gen.require_hash_seed()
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
           "hash_seed": gen.HASH_SEED, "seed": SEED, "tried": COUNT, "excluded": excluded, "cases": cases}
    OUT.write_text(json.dumps(out, separators=(",", ":")) + "\n")
    print(f"{len(cases)} cases ({len(cases) - len(reproductions())} generated of {COUNT}; excluded {excluded}) "
          f"-> {OUT.name}")


if __name__ == "__main__":
    main()
