"""The guard table's ports and narrowings against the pinned Manim (C3 V3): timelines of
the kinds the scene-list model ports (`ShowSubmobjectsOneByOne`, `ChangeSpeed`,
`ClockwiseTransform` and `CounterclockwiseTransform`, `TransformMatchingShapes`'
options, a group's clock under a rate function and a `Succession`'s lag ratio), and the
spared side of its two narrowings (a reversed `Write`'s family, a member list Manim's
alignment padded), played in the pinned Manim CE 0.20.1's dry run as `generate.py` plays
a case (its vocabulary; its docstring defines a case).

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s python/palladion/timeline/tests/scenelist_gen/ported.py

writes `ported.json` beside this file: hand-picked cases, then generated races (members
of a play's groups that bring owners sharing one object onto the scene, each at a time
set by the groups' clocks: rate functions, lag ratios, a `ChangeSpeed`, nested, so the
order of the owners on the scene's list, which a later replacement of the shared object
reads, is the clock's). A case's `copies` lets a named group's members hold the faded
copies Manim's alignment pads them with (`play_case`). `test_owners.py` replays each
with the model's guards on, and compiles each the SDK writes.
"""

from __future__ import annotations

import importlib.util
import json
import random
from pathlib import Path

OUT = Path(__file__).resolve().parent / "ported.json"
SEED = 20261214
COUNT = 160
RATES = ["linear", "smooth", "rush_into", "rush_from", "there_and_back", "double_smooth", "running_start",
         "there_and_back_with_pause", "lingering", "ease_in_out_sine"]


def _label():
    n = iter(range(1, 1000))
    return lambda: f"a{next(n)}"


def rt(m, t, label):
    return {"a": "ReplacementTransform", "m": m, "t": t, "label": label}


def fade(kind, m, label, **kw):
    return {"a": kind, "m": m, "label": label, **kw}


def wait(label, run_time=1.0):
    return {"a": "Wait", "label": label, "run_time": run_time}


def succ(label, *anims, **kw):
    return {"a": "Succession", "label": label, "anims": list(anims), **kw}


def group(kind, label, *anims, **kw):
    return {"a": kind, "label": label, "anims": list(anims), **kw}


def speed(label, held, info):
    return {"a": "ChangeSpeed", "label": label, "anims": [held], "speedinfo": info}


def _total(speedinfo: dict) -> float:
    """Manim's `ChangeSpeed.get_scaled_total_time`."""
    info = {float(k): v for k, v in speedinfo.items()}
    info.setdefault(0.0, 1)
    info.setdefault(1.0, sorted(info.items())[-1][1])
    pairs, total, prev = sorted(info.items()), 0.0, 0.0
    v0 = pairs[0][1]
    for node, v1 in pairs[1:]:
        total += (node - prev) * 2 / (v0 + v1)
        prev, v0 = node, v1
    return total


def length(a: dict) -> float:
    """An animation's run time in Manim."""
    kind = a["a"]
    if kind == "ChangeSpeed":
        return _total(a["speedinfo"]) * length(a["anims"][0])
    if kind not in ("AnimationGroup", "LaggedStart", "Succession"):
        return float(a.get("run_time", 1.0))
    lag = a.get("lag_ratio", {"AnimationGroup": 0.0, "LaggedStart": 0.05, "Succession": 1.0}[kind])
    end, start = 0.0, 0.0
    for x in a["anims"]:
        n = length(x)
        end = max(end, start + n)
        start += n * lag
    return a.get("run_time", end)


def fitted(play: list) -> list:
    """`play` with each later member, a plain `Succession` ending in a fade, made as long as
    the first (its fade's run time), so the SDK's Parallel of them is one play."""
    want = length(play[0])
    for b in play[1:]:
        if b["a"] == "Succession" and "lag_ratio" not in b and "rate_func" not in b:
            last = b["anims"][-1]
            last["run_time"] = round(want - sum(length(x) for x in b["anims"][:-1]), 9)
            assert last["run_time"] > 0.05, (want, b)
    return play


SHARED = {"leaves": {"p": "Square", "c": "Circle", "d": "Dot", "e": "Star", "t": "Triangle"},
          "groups": [["g", ["p", "c"]], ["h", ["p", "d"]]]}


def shared(name, play, after=True, **extra):
    """`play` brings `g` and `h`, which share `p`, onto the scene; then `p` is replaced
    (written into whichever the scene's list holds first) and both are faded."""
    n = _label()
    steps = [["play", fitted(play(n))]]
    if after:
        steps += [["play", [rt("p", "t", "r1")]], ["play", [fade("FadeOut", ["g", "h"], "r2")]]]
    return {"name": name, **json.loads(json.dumps(SHARED)), **extra, "steps": steps}


def hand() -> list[dict]:
    out = []
    pr = {"p": "Square", "r": "Circle", "q": "Dot", "t": "Triangle", "u": "Star"}
    # ShowSubmobjectsOneByOne: its own Group of the subject's members, added by the play.
    out.append({"name": "sobo_added", "leaves": pr, "groups": [["g", ["p", "r"]]],
                "steps": [["add", ["g"]], ["play", [{"a": "ShowSubmobjectsOneByOne", "m": "g", "label": "a1"}]],
                          ["play", [rt("p", "t", "a2")]], ["play", [fade("FadeOut", "g", "a3")]]]})
    out.append({"name": "sobo_fresh", "leaves": pr, "groups": [["g", ["p", "r"]]],
                "steps": [["play", [{"a": "ShowSubmobjectsOneByOne", "m": "g", "label": "a1"}]],
                          ["play", [rt("r", "t", "a2")]], ["play", [fade("FadeOut", "g", "a3")]]]})
    out.append({"name": "sobo_grouped", "leaves": pr, "groups": [["h", ["p", "q"]], ["g", ["h", "r"]]],
                "steps": [["add", ["g"]],
                          ["play", [group("AnimationGroup", "a1", {"a": "ShowSubmobjectsOneByOne", "m": "g",
                                                                   "label": "a2"}, fade("FadeIn", "u", "a3"))]],
                          ["play", [rt("p", "t", "a4")]], ["play", [fade("FadeOut", "g", "a5")]]]})
    out.append({"name": "sobo_after_write", "leaves": pr, "groups": [["g", ["p", "r"]]],
                "steps": [["add", ["g"]], ["play", [rt("p", "t", "a1")]],
                          ["play", [{"a": "ShowSubmobjectsOneByOne", "m": "g", "label": "a2"}]],
                          ["play", [rt("t", "u", "a3")]], ["play", [fade("FadeOut", "g", "a4")]]]})
    # A group's clock under a rate function, and a Succession's lag ratio: the read's shapes.
    for rate in ("rush_into", "rush_from", "there_and_back", "smooth", "linear"):
        for w in (0.8, 1.2, 1.5):
            out.append(shared(f"race_{rate}_{w}", lambda n, rate=rate, w=w: [
                succ(n(), wait(n()), fade("FadeIn", "g", n()), rate_func=rate),
                succ(n(), wait(n(), w), fade("FadeIn", "h", n(), run_time=2 - w))]))
    for lag in (0, 0.3, 0.5):  # its run time set, so the group's clock is stretched past its members' end
        for rate, w in ((None, 1.25), ("rush_into", 1.75)):
            out.append(shared(f"lag_{lag}{'_rated' if rate else ''}", lambda n, lag=lag, rate=rate, w=w: [
                succ(n(), wait(n()), fade("FadeIn", "g", n(), run_time=0.5), fade("FadeIn", "e", n()), lag_ratio=lag,
                     run_time=2, **({"rate_func": rate} if rate else {})),
                succ(n(), wait(n(), w), fade("FadeIn", "h", n()))]))
    # The read's P1 #4 (`test_a4`'s shape, as one play of Manim's).
    out.append({"name": "a4_shape", "leaves": {"sq": "Square", "b": "Circle", "c": "Dot", "t": "Triangle"},
                "groups": [["E", ["sq", "b"]], ["m", ["b", "c"]]],
                "steps": [["add", ["m", "E"]],
                          ["play", [succ("a1", wait("a2"), fade("FadeOut", "c", "a3")),
                                    succ("a4", wait("a5", 3), fade("FadeIn", "m", "a6"), rate_func="rush_from")]],
                          ["play", [rt("sq", "t", "a7")]], ["play", [fade("FadeOut", ["E", "m"], "a8")]]]})
    # An AnimationGroup or LaggedStart under a rate function: its members are set up with it
    # (no list moves), and a Succession inside runs on its clock.
    for kind in ("AnimationGroup", "LaggedStart"):
        for rate in ("rush_into", "there_and_back", "running_start"):
            out.append(shared(f"{kind}_{rate}", lambda n, kind=kind, rate=rate: [group(
                kind, n(), fade("FadeIn", "h", n(), run_time=1.5), fade("FadeIn", "g", n()), rate_func=rate)]))
            out.append(shared(f"{kind}_{rate}_inner", lambda n, kind=kind, rate=rate: [group(
                kind, n(), succ(n(), wait(n()), fade("FadeIn", "g", n())),
                succ(n(), wait(n(), 1.2), fade("FadeIn", "h", n(), run_time=0.8)), rate_func=rate)]))
    # ChangeSpeed: a wrapper whose mobject is the held animation's, not an introducer.
    out.append({"name": "speed_grouped", "leaves": pr, "groups": [["g", ["p", "r"]]],
                "steps": [["add", ["g"]],
                          ["play", [group("AnimationGroup", "a1", speed("a2", fade("FadeIn", "p", "a3"), {0.5: 2}))]],
                          ["play", [rt("p", "t", "a4")]], ["play", [fade("FadeOut", "g", "a5")]]]})
    out.append({"name": "speed_alone", "leaves": pr, "groups": [["g", ["p", "r"]]],
                "steps": [["add", ["g"]], ["play", [speed("a1", fade("FadeIn", "p", "a2"), {0: 1, 1: 3})]],
                          ["play", [rt("p", "t", "a3")]], ["play", [fade("FadeOut", "g", "a4")]]]})
    out.append({"name": "speed_remover", "leaves": pr, "groups": [["g", ["p", "r"]]],
                "steps": [["add", ["g"]],
                          ["play", [group("AnimationGroup", "a1", speed("a2", fade("FadeOut", "p", "a3"), {0: 2}),
                                          fade("FadeIn", "u", "a4"))]],
                          ["play", [rt("r", "t", "a5")]], ["play", [fade("FadeOut", "g", "a6")]]]})
    for name, info, w in (("ramp", {0: 1, 1: 3}, 0.5625), ("ramp_late", {0: 1, 1: 3}, 0.6875),
                          ("steps", {0.5: 2}, 0.5)):
        out.append(shared(f"speed_succession_{name}", lambda n, info=info, w=w: [
            speed(n(), succ(n(), wait(n()), fade("FadeIn", "g", n())), info),
            succ(n(), wait(n(), w), fade("FadeIn", "h", n(), run_time=0.5))]))
    out.append(shared("speed_in_succession", lambda n: [
        succ(n(), speed(n(), wait(n()), {0: 2, 1: 2}), fade("FadeIn", "g", n())),
        succ(n(), wait(n(), 0.8), fade("FadeIn", "h", n(), run_time=0.7))]))
    # Clockwise and Counterclockwise: a Transform along an arc, which replaces nothing.
    for kind in ("ClockwiseTransform", "CounterclockwiseTransform"):
        out.append({"name": f"{kind}_leaf", "leaves": pr, "groups": [["g", ["p", "r"]]],
                    "steps": [["add", ["g"]], ["play", [{"a": kind, "m": "p", "t": "t", "label": "a1"}]],
                              ["play", [rt("p", "u", "a2")]], ["play", [fade("FadeOut", "g", "a3")]]]})
        out.append({"name": f"{kind}_group", "leaves": {**pr, "v": "Dot"},
                    "groups": [["g", ["p", "r"]], ["k", ["g", "q"]], ["h", ["t", "u"]]],
                    "steps": [["add", ["k"]],
                              ["play", [{"a": kind, "m": "g", "t": "h", "label": "a1"}, fade("FadeIn", "v", "a2")]],
                              ["play", [rt("r", "u", "a3")]], ["play", [fade("FadeOut", "k", "a4")]]]})
    # TransformMatchingShapes' options.
    tms = {"leaves": {"a": "Square", "b": "Circle", "c": "Square", "d": "Star", "p": "Dot", "u": "Triangle"},
           "groups": [["src", ["a", "b"]], ["tgt", ["c", "d"]], ["g", ["src", "p"]]]}
    for name, kw in (("transform_mismatches", {"transform_mismatches": True}),
                     ("fade_transform_mismatches", {"fade_transform_mismatches": True}),
                     ("key_map", {"key_map": {"b": "d"}}), ("key_map_common", {"key_map": {"a": "d"}}),
                     ("key_map_unmapped", {"key_map": {"d": "c"}}),
                     ("key_map_mismatches", {"key_map": {"b": "d"}, "transform_mismatches": True}),
                     ("key_map_fade_mismatches", {"key_map": {"a": "d"}, "fade_transform_mismatches": True})):
        for fresh in (False, True):
            out.append({"name": f"tms_{name}{'_fresh' if fresh else ''}", **json.loads(json.dumps(tms)),
                        "steps": [["add", ["g"]] if not fresh else ["add", ["p"]],
                                  ["play", [{"a": "TransformMatchingShapes", "m": "src", "t": "tgt", "label": "a1",
                                             **kw}]],
                                  ["play", [rt("p", "u", "a2")]],
                                  ["play", [fade("FadeOut", ["g", "tgt"] if not fresh else ["tgt", "u"], "a3")]]]})
    # A reversed Write: spared where no replace or split goes through its family between its
    # begin and its finish.
    uw = {"leaves": {"p": "Dot", "w": "Square", "c": "Circle", "q": "Star", "t": "Triangle", "u": "Square"},
          "groups": [["left", ["p", "w"]], ["right", ["p", "c"]], ["g", ["left", "right"]], ["k", ["p", "q"]]]}
    out.append({"name": "unwrite_first", **json.loads(json.dumps(uw)),
                "steps": [["add", ["g", "k"]], ["play", [{"a": "Unwrite", "m": "g", "label": "a1"}, rt("p", "t", "a2")]],
                          ["play", [fade("FadeOut", "k", "a3")]]]})
    out.append({"name": "unwrite_alone", **json.loads(json.dumps(uw)),
                "steps": [["add", ["g", "k"]], ["play", [{"a": "Unwrite", "m": "g", "label": "a1"}]],
                          ["play", [rt("p", "t", "a2")]], ["play", [fade("FadeOut", "k", "a3")]]]})
    out.append({"name": "unwrite_kept", **json.loads(json.dumps(uw)),
                "steps": [["add", ["g"]],
                          ["play", [{"a": "Write", "m": "g", "reverse": True, "remover": False, "label": "a1"}]],
                          ["play", [rt("p", "t", "a2")]], ["play", [fade("FadeOut", "g", "a3")]]]})
    out.append({"name": "unwrite_unreversed", **json.loads(json.dumps(uw)),
                "steps": [["add", ["g"]],
                          ["play", [rt("p", "t", "a1"), {"a": "Unwrite", "m": "g", "reverse": False, "label": "a2"}]],
                          ["play", [fade("FadeIn", "u", "a3")]]]})
    out.append({"name": "unwrite_beside_quiet", **json.loads(json.dumps(uw)),  # inside its interval, no list edit
                "steps": [["add", ["g", "k"]],
                          ["play", [{"a": "Write", "m": "g", "reverse": True, "remover": False, "label": "a1"},
                                    {"a": "Indicate", "m": "k", "label": "a2"}]],
                          ["play", [fade("FadeOut", ["g", "k"], "a3")]]]})
    out.append({"name": "unwrite_beside_add", **json.loads(json.dumps(uw)),  # a set-up inside it that splits nothing
                "steps": [["add", ["g", "k"]],
                          ["play", [{"a": "Write", "m": "g", "reverse": True, "remover": False, "label": "a1"},
                                    {"a": "Succession", "label": "a2",
                                     "anims": [{"a": "Wait", "label": "a3", "run_time": 0.5},
                                               fade("FadeIn", "u", "a4", run_time=0.5)]},
                                    {"a": "Indicate", "m": "k", "label": "a5"}]],
                          ["play", [fade("FadeOut", ["g", "k", "u"], "a6")]]]})
    # A member list Manim's alignment padded (a shorter source): spared where no later play
    # writes into it or takes it apart.
    pad = {"leaves": {"x0": "Square", "y0": "Circle", "y1": "Star", "y2": "Dot", "z": "Triangle", "u": "Square"},
           "groups": [["h", ["x0"]], ["c", ["y0", "y1"]], ["c3", ["y0", "y1", "y2"]], ["g", ["h", "z"]]]}
    out.append({"name": "pad_added_back", **json.loads(json.dumps(pad)), "copies": True,
                "steps": [["add", ["g"]], ["play", [rt("h", "c", "a1")]], ["play", [fade("FadeIn", "h", "a2")]],
                          ["play", [fade("FadeOut", "h", "a3")]], ["play", [fade("FadeOut", "g", "a4")]]]})
    out.append({"name": "pad_animated_again", **json.loads(json.dumps(pad)), "copies": True,
                "steps": [["add", ["g"]], ["play", [rt("h", "c", "a1")]],
                          ["play", [{"a": "Indicate", "m": "h", "label": "a2"}]],
                          ["play", [fade("FadeOut", "g", "a3")]]]})
    out.append({"name": "pad_chain", **json.loads(json.dumps(pad)), "copies": True,
                "steps": [["add", ["g"]], ["play", [{"a": "Transform", "m": "h", "t": "c", "label": "a1"}]],
                          ["play", [{"a": "Transform", "m": "h", "t": "c3", "label": "a2"}]],
                          ["play", [fade("FadeOut", "g", "a3")]]]})
    return out


def stopped() -> list[dict]:
    """The stopped side of the two narrowings, beside their spared neighbours in `hand`:
    the replacement listed before the reversed Write in its play (so its clean-up comes
    before the Write's finish), a member's set-up inside the Write's interval that brings
    on a group holding one of its members, which takes its group apart, and a member list Manim padded taken apart in a later play
    (`"copies": "all"`: the scene's list may hold a copy)."""
    uw = {"leaves": {"p": "Dot", "w": "Square", "c": "Circle", "q": "Star", "t": "Triangle", "u": "Square"},
          "groups": [["left", ["p", "w"]], ["right", ["p", "c"]], ["g", ["left", "right"]], ["k", ["p", "q"]]]}
    pad = {"leaves": {"x0": "Square", "x1": "Dot", "y0": "Circle", "y1": "Star", "y2": "Dot", "z": "Triangle"},
           "groups": [["h", ["x0", "x1"]], ["c", ["y0", "y1", "y2"]], ["g", ["h", "z"]]]}
    return [
        {"name": "stop_unwrite", **uw,
         "steps": [["add", ["g", "k"]], ["play", [rt("p", "t", "a1"), {"a": "Unwrite", "m": "g", "label": "a2"}]],
                   ["play", [fade("FadeOut", "k", "a3")]]]},
        {"name": "stop_unwrite_beside_split", **uw,
         "steps": [["add", ["g"]],
                   ["play", [{"a": "Write", "m": "g", "reverse": True, "remover": False, "label": "a1"},
                             {"a": "Succession", "label": "a2",
                              "anims": [{"a": "Wait", "label": "a3", "run_time": 0.5},
                                        fade("FadeIn", "k", "a4", run_time=0.5)]}]],
                   ["play", [fade("FadeOut", ["right", "k"], "a6")]]]},
        {"name": "stop_pad_split", **pad, "copies": "all",
         "steps": [["add", ["g"]], ["play", [rt("h", "c", "a1")]], ["play", [fade("FadeIn", "h", "a2")]],
                   ["play", [fade("FadeOut", "x0", "a3")]], ["play", [fade("FadeOut", "h", "a4")]]]},
    ]


def race(rng: random.Random, n: int) -> dict:
    """Two or three owners sharing `p` brought on by members of one play's groups, each at
    a time its groups' clocks set; then `p` replaced and the owners faded."""
    label = _label()
    owners = ["g", "h", "k"][:rng.choice([2, 2, 3])]
    case = {"name": f"race{n:04d}", "leaves": {"p": "Square", "c": "Circle", "d": "Dot", "e": "Star",
                                               "t": "Triangle", "f": "Square"},
            "groups": [["g", ["p", "c"]], ["h", ["p", "d"]], ["k", ["e", "p"]]]}

    def kw(lag_default):
        out = {}
        if rng.random() < 0.6:
            out["rate_func"] = rng.choice(RATES)
        if rng.random() < 0.4:
            out["lag_ratio"] = rng.choice([0, 0.2, 0.5, 1.0] if lag_default != 1 else [0, 0.3, 0.5, 0.8])
        return out

    def branch(owner, depth=0):
        intro = fade("FadeIn", owner, label(), run_time=rng.choice([0.5, 1.0, 1.5]))
        lead = wait(label(), rng.choice([0.4, 0.7, 1.0, 1.3]))
        members = [lead, intro] + ([fade("FadeIn", "f", label(), run_time=0.5)] if rng.random() < 0.2 else [])
        b = succ(label(), *members, **kw(1))
        if depth == 0 and rng.random() < 0.3:
            b = group(rng.choice(["AnimationGroup", "LaggedStart", "Succession"]), label(), b,
                      **({} if rng.random() < 0.5 else kw(0)))
        if rng.random() < 0.25:
            b = speed(label(), b, rng.choice([{0: 1, 1: 3}, {0.5: 2}, {0: 2, 1: 1}, {0: 1, 0.5: 0.5, 1: 2}]))
        return b

    branches = [branch(o) for o in owners]
    outer = rng.choice(["AnimationGroup", "LaggedStart", None])
    play = [group(outer, label(), *branches, **kw(0))] if outer else branches
    case["steps"] = [["play", play], ["play", [rt("p", "t", label())]],
                     ["play", [fade("FadeOut", owners, label())]]]
    return case


def main() -> None:
    spec = importlib.util.spec_from_file_location("generate", Path(__file__).resolve().parent / "generate.py")
    gen = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gen)
    gen.require_hash_seed()
    rng, cases, excluded = random.Random(SEED), [], {}
    made = hand() + [race(rng, n) for n in range(COUNT)]
    for c in made:
        try:
            c["after"] = gen.play_case(c, copies=c.get("copies", False))
        except gen.Excluded as e:
            if not c["name"].startswith("race"):
                raise SystemExit(f"{c['name']}: a hand-picked case is never excluded ({e})") from e
            excluded[str(e)] = excluded.get(str(e), 0) + 1
            continue
        cases.append(c)
    stops = stopped()
    for c in stops:
        c["after"] = gen.play_case(c, copies=c.get("copies", False))
    out = {"manim": gen.M.__version__, "generator": "python/palladion/timeline/tests/scenelist_gen/ported.py",
           "hash_seed": gen.HASH_SEED, "seed": SEED, "tried": len(made), "excluded": excluded, "cases": cases,
           "stopped": stops}
    OUT.write_text(json.dumps(out, separators=(",", ":")) + "\n")
    print(f"{len(cases)} cases of {len(made)} (excluded {excluded}) -> {OUT.name}")


if __name__ == "__main__":
    main()
