"""The scene-list model's table rows against the pinned Manim (C3 V3): hand cases for each
SDK class the closed table (`listpresence.table`) admits beyond the kinds the other records
play, `.animate` (Manim's `_MethodAnimation`, a `MoveToTarget`: a non-introducer the play
adds where it is not on the scene, whose clean-up removes nothing) and `Add` (an introducer
whose begin and clean-up do nothing), played in the pinned Manim CE 0.20.1's dry run as
`generate.py` plays a case (its vocabulary, `animate` and `Add` included; its docstring
defines a case).

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s python/palladion/timeline/tests/scenelist_gen/rows.py

writes `rows.json` beside this file. Each case puts the class where its list effects show:
`.animate` on an object not yet on the scene, on a listed group's member, inside an
`AnimationGroup` and a `Succession`, beside a remover in one play, and a later replacement
that reads where the play left its subject; `Add` as a play of its own (a run time given:
a play of it alone at Manim's default 0 raises), of a group's member, of an object already
on, of several (Manim's `Group` of them), beside another animation in one play, inside an
`AnimationGroup` and a `Succession`; and `Scene.add` between plays (an `add` step after a
play, then a `lists` step that records the lists it leaves), which the SDK writes as an
`Add` of no length standing alone in its `Sequential` (Manim cannot play one: its only
meaning is `self.add`), of an absent object, of one already on (moved to the end), of a
listed group's member (the group split), of an owner of a listed object, and with a
foreground; and `Scene.remove` between plays (a `remove` step after a play, then a
`lists` step), which the SDK writes as V5's `Remove`, of a listed object, of a listed
group's member (the group split), of an object not on the lists (nothing changes), of a
listed owner and of an owner not listed whose member is, of several, and of a foreground
object and beside one. `removed` holds `Scene.remove` before the timeline (a `lists` step
records what it leaves, then one `Wait`): of a group not listed whose member is (nothing
changes), of a listed group's member, of a group not listed holding a listed group's
member, and of an owner's member (Manim dissolves the owner, the SDK keeps it whole: a
named difference). The one-subject rows (`subject_cases`: `Create`, plain `Write`,
`ShowPassingFlash`, the `Grow...` kinds, `Uncreate`, `DrawBorderThenFill`, `Rotate`, `Wiggle`,
`MoveAlongPath` and `ApplyMatrix`) are each played on an object not on the scene, on one
already on, on a listed group's member, on a group, inside an `AnimationGroup` and a
`Succession`, and beside a remover in one play. `zero` holds the cases whose `Add` keeps Manim's default run time of 0 beside
a longer animation: one play in Manim, where the SDK's `Parallel` makes the `Add` a play
of its own. `several` holds `self.add` of several between plays, which the SDK writes as
an `Add` of a `Group`, a stop (`scenelist.SceneAdd`). `test_owners.py` replays each case
through the model and compiles each the SDK writes; `test_listpresence.py`'s admission
reads them.
"""

from __future__ import annotations

import importlib.util
import json
from pathlib import Path

OUT = Path(__file__).resolve().parent / "rows.json"
SHIFT, SCALE, ROTATE = ["shift", [[1.0, 0.5, 0.0]]], ["scale", [2.0]], ["rotate", [0.5]]
LEAVES = {"p": "Square", "r": "Circle", "q": "Dot", "t": "Triangle", "u": "Star"}
G = [["g", ["p", "r"]]]


def animate(m, label, *methods, **kw):
    return {"a": "animate", "m": m, "methods": [list(x) for x in methods or (SHIFT, SCALE)], "label": label, **kw}


def add(m, label, **kw):
    return {"a": "Add", "m": m, "label": label, **kw}


def rt(m, t, label):
    return {"a": "ReplacementTransform", "m": m, "t": t, "label": label}


def fade(kind, m, label, **kw):
    return {"a": kind, "m": m, "label": label, **kw}


def group(kind, label, *anims, **kw):
    return {"a": kind, "label": label, "anims": list(anims), **kw}


def case(name, steps, groups=G, leaves=LEAVES):
    return {"name": name, "leaves": dict(leaves), "groups": json.loads(json.dumps(groups)), "steps": steps}


def animate_cases() -> list[dict]:
    return [
        # not yet on the scene: the play adds it (AD17's add), after what is listed
        case("animate_fresh", [["add", ["r"]], ["play", [animate("p", "a1")]], ["play", [rt("p", "t", "a2")]],
                               ["play", [fade("FadeOut", ["r", "t"], "a3")]]]),
        case("animate_fresh_group", [["play", [animate("g", "a1", SHIFT, ROTATE)]], ["play", [rt("p", "t", "a2")]],
                                     ["play", [fade("FadeOut", "g", "a3")]]]),
        # a member of a group the scene lists: nothing added, the replacement writes into the group
        case("animate_member", [["add", ["g"]], ["play", [animate("p", "a1")]], ["play", [rt("p", "t", "a2")]],
                                ["play", [fade("FadeOut", "g", "a3")]]]),
        # a member of a group not listed: the member alone is added, and replaced on the scene's list
        case("animate_member_unlisted", [["add", ["r"]], ["play", [animate("p", "a1", run_time=0.5)]],
                                         ["play", [rt("p", "t", "a2")]], ["play", [fade("FadeOut", "g", "a3")]]]),
        case("animate_group_after_member", [["add", ["p"]], ["play", [animate("g", "a1", SCALE)]],
                                            ["play", [rt("p", "t", "a2")]],
                                            ["play", [fade("FadeOut", ["g", "t"], "a3")]]]),
        # inside an AnimationGroup: its group is what the play adds
        case("animate_in_group", [["add", ["g"]],
                                  ["play", [group("AnimationGroup", "a1", animate("p", "a2"), fade("FadeIn", "u", "a3"))]],
                                  ["play", [rt("p", "t", "a4")]], ["play", [fade("FadeOut", ["g", "u"], "a5")]]]),
        case("animate_in_group_fresh", [["add", ["q"]],
                                        ["play", [group("AnimationGroup", "a1", animate("p", "a2"),
                                                        {"a": "Indicate", "m": "q", "label": "a3"})]],
                                        ["play", [rt("p", "t", "a4")]], ["play", [fade("FadeOut", "q", "a5")]]]),
        case("animate_in_lagged", [["add", ["r"]],
                                   ["play", [group("LaggedStart", "a1", animate("p", "a2"), animate("q", "a3", ROTATE),
                                                   lag_ratio=0.5)]],
                                   ["play", [rt("q", "t", "a4")]], ["play", [fade("FadeOut", "r", "a5")]]]),
        # inside a Succession: its group holds the subject from the play's start
        case("animate_in_succession", [["add", ["r"]],
                                       ["play", [group("Succession", "a1", {"a": "Wait", "label": "a2", "run_time": 0.5},
                                                       animate("p", "a3", run_time=0.5))]],
                                       ["play", [rt("p", "t", "a4")]], ["play", [fade("FadeOut", "r", "a5")]]]),
        case("animate_in_succession_member", [["add", ["g"]],
                                              ["play", [group("Succession", "a1", animate("p", "a2"),
                                                              fade("FadeOut", "r", "a3"))]],
                                              ["play", [rt("p", "t", "a4")]], ["play", [fade("FadeOut", "g", "a5")]]]),
        # beside a remover in one play
        case("animate_beside_remover", [["add", ["g"]],
                                        ["play", [animate("r", "a1"), fade("FadeOut", "p", "a2")]],
                                        ["play", [rt("r", "t", "a3")]], ["play", [fade("FadeOut", "t", "a4")]]]),
        case("animate_fresh_beside_remover", [["add", ["r"]],
                                              ["play", [fade("FadeOut", "r", "a1"), animate("p", "a2")]],
                                              ["play", [rt("p", "t", "a3")]], ["play", [fade("FadeIn", "r", "a4")]]]),
        case("animate_owner_beside_member_out", [["add", ["g", "q"]],
                                                 ["play", [animate("g", "a1"), fade("FadeOut", "q", "a2")]],
                                                 ["play", [rt("r", "t", "a3")]],
                                                 ["play", [fade("FadeOut", "g", "a4")]]]),
        # after a replacement wrote into its owner: the owner as Manim's list holds it
        case("animate_after_replacement", [["add", ["g"]], ["play", [rt("p", "t", "a1")]],
                                           ["play", [animate("g", "a2")]], ["play", [rt("t", "u", "a3")]],
                                           ["play", [fade("FadeOut", "g", "a4")]]]),
    ]


def add_cases() -> list[dict]:
    return [
        # a play of its own between plays (a run time given: alone at 0, Manim's play raises)
        case("add_play", [["play", [fade("FadeIn", "r", "a1")]], ["play", [add("p", "a2", run_time=0.5)]],
                          ["play", [rt("p", "t", "a3")]], ["play", [fade("FadeOut", ["r", "t"], "a4")]]]),
        # a member of a group not listed: the member alone, after what is listed
        case("add_member", [["add", ["r"]], ["play", [add("p", "a1", run_time=0.5)]], ["play", [rt("p", "t", "a2")]],
                            ["play", [fade("FadeOut", "g", "a3")]]]),
        # a member of a group the scene lists: already on, nothing added
        case("add_member_listed", [["add", ["g"]], ["play", [add("p", "a1", run_time=0.5)]],
                                   ["play", [rt("p", "t", "a2")]], ["play", [fade("FadeOut", "g", "a3")]]]),
        case("add_already_on", [["add", ["p", "r"]], ["play", [add("p", "a1", run_time=0.5)]],
                                ["play", [rt("p", "t", "a2")]], ["play", [fade("FadeOut", ["r", "t"], "a3")]]]),
        case("add_owner_of_listed", [["add", ["p"]], ["play", [add("g", "a1", run_time=0.5)]],
                                     ["play", [rt("p", "t", "a2")]], ["play", [fade("FadeOut", ["g", "t"], "a3")]]]),
        # several: Manim's Group of them, on the list as one entry
        case("add_several", [["add", ["q"]], ["play", [add(["p", "r"], "a1", run_time=0.5)]],
                             ["play", [rt("p", "t", "a2")]], ["play", [fade("FadeOut", "q", "a3")]]]),
        case("add_several_one_on", [["add", ["p"]], ["play", [add(["p", "r"], "a1", run_time=0.5)]],
                                    ["play", [rt("r", "t", "a2")]], ["play", [fade("FadeOut", "p", "a3")]]]),
        # beside another animation in one play: the play's own adds come first
        case("add_beside_remover", [["add", ["r"]], ["play", [add("p", "a1", run_time=1), fade("FadeOut", "r", "a2")]],
                                    ["play", [rt("p", "t", "a3")]], ["play", [fade("FadeOut", "t", "a4")]]]),
        case("add_before_indicate", [["play", [add("p", "a1", run_time=1), {"a": "Indicate", "m": "q", "label": "a2"}]],
                                     ["play", [rt("p", "t", "a3")]], ["play", [fade("FadeOut", ["q", "t"], "a4")]]]),
        case("add_before_animate", [["add", ["r"]],
                                    ["play", [add("p", "a1", run_time=1), animate("q", "a2")]],
                                    ["play", [rt("q", "t", "a3")]], ["play", [fade("FadeOut", "g", "a4")]]]),
        case("add_before_fade_in", [["play", [add("p", "a1", run_time=1), fade("FadeIn", "q", "a2")]],
                                    ["play", [rt("p", "t", "a3")]], ["play", [fade("FadeOut", ["q", "t"], "a4")]]]),
        # inside an AnimationGroup: its group, added first, holds the subject
        case("add_in_group", [["add", ["r"]],
                              ["play", [group("AnimationGroup", "a1", add("p", "a2"), fade("FadeIn", "u", "a3"))]],
                              ["play", [rt("p", "t", "a4")]], ["play", [fade("FadeOut", ["r", "u"], "a5")]]]),
        case("add_in_group_listed", [["add", ["g"]],
                                     ["play", [group("AnimationGroup", "a1", add("p", "a2", run_time=1),
                                                     fade("FadeOut", "r", "a3"))]],
                                     ["play", [rt("p", "t", "a4")]], ["play", [fade("FadeOut", "g", "a5")]]]),
        # inside a Succession: its group holds the subject from the play's start
        case("add_in_succession", [["add", ["r"]],
                                   ["play", [group("Succession", "a1", {"a": "Wait", "label": "a2", "run_time": 0.5},
                                                   add("p", "a3", run_time=0.5))]],
                                   ["play", [rt("p", "t", "a4")]], ["play", [fade("FadeOut", "r", "a5")]]]),
    ]


def between(names, *, then) -> list:
    """`Scene.add(*names)` between plays, the lists it leaves recorded, then the plays `then`."""
    return [["add", list(names)], ["lists", []], *(["play", [x]] for x in then)]


def between_cases() -> list[dict]:
    q = {"a": "Indicate", "m": "q", "label": "a1"}
    return [
        case("between_absent", [["add", ["g", "q"]], ["play", [q]],
                                *between(["u"], then=[rt("u", "t", "a2"), fade("FadeOut", ["g", "q", "t"], "a3")])]),
        case("between_already_on", [["add", ["g", "q"]], ["play", [q]],
                                    *between(["g"], then=[rt("p", "t", "a2"), fade("FadeOut", ["g", "q"], "a3")])]),
        case("between_member", [["add", ["g", "q"]], ["play", [q]],
                                *between(["p"], then=[rt("p", "t", "a2"), fade("FadeOut", ["r", "q", "t"], "a3")])]),
        case("between_owner", [["add", ["p", "q"]], ["play", [q]],
                               *between(["g"], then=[rt("p", "t", "a2"), fade("FadeOut", ["g", "q"], "a3")])]),
        case("between_foreground", [["add", ["g"]], ["add_foreground", ["q"]], ["play", [q]],
                                    *between(["p"], then=[rt("p", "t", "a2"), fade("FadeOut", ["r", "t"], "a3")])]),
        case("between_twice", [["add", ["g", "q"]], ["play", [q]], ["add", ["p"]], ["lists", []],
                               *between(["u"], then=[rt("p", "t", "a2"), fade("FadeOut", ["r", "u", "t"], "a3")])]),
    ]


def removal(names, *, then) -> list:
    """`Scene.remove(*names)` between plays, the lists it leaves recorded, then the plays `then`."""
    return [["remove", list(names)], ["lists", []], *(["play", [x]] for x in then)]


def remove_cases() -> list[dict]:
    q = {"a": "Indicate", "m": "q", "label": "a1"}
    end = fade("FadeOut", ["r", "q", "t"], "a3")
    h = G + [["h", ["p"]]]

    def at(m):
        return {"a": "Indicate", "m": m, "label": "a1"}

    return [
        # C3's acceptance cases: a group not listed holding a listed object, alone or a listed group's
        # member, takes nothing off (a remover play would); a listed group's member splits the group
        case("remove_wrapper_alone", [["add", ["p"]], ["play", [at("p")]],
                                      *removal(["h"], then=[rt("p", "t", "a2"), fade("FadeOut", "t", "a3")])],
             groups=h),
        case("remove_wrapper_of_member", [["add", ["g"]], ["play", [at("g")]],
                                          *removal(["h"], then=[rt("p", "t", "a2"), fade("FadeOut", "g", "a3")])],
             groups=h),
        case("remove_member_alone", [["add", ["g"]], ["play", [at("g")]],
                                     *removal(["p"], then=[rt("r", "t", "a2"), fade("FadeOut", "t", "a3")])]),
        case("remove_listed", [["add", ["p", "q", "r"]], ["play", [q]],
                               *removal(["p"], then=[rt("r", "t", "a2"), fade("FadeOut", ["q", "t"], "a3")])]),
        case("remove_member", [["add", ["g", "q"]], ["play", [q]],
                               *removal(["p"], then=[rt("r", "t", "a2"), fade("FadeOut", ["q", "t"], "a3")])]),
        case("remove_absent", [["add", ["g", "q"]], ["play", [q]],
                               *removal(["u"], then=[rt("p", "t", "a2"), fade("FadeOut", ["g", "q"], "a3")])]),
        case("remove_owner", [["add", ["g", "q"]], ["play", [q]],
                              *removal(["g"], then=[rt("q", "t", "a2"), fade("FadeOut", "t", "a3")])]),
        case("remove_owner_unlisted", [["add", ["p", "q"]], ["play", [q]],
                                       *removal(["g"], then=[rt("p", "t", "a2"), fade("FadeOut", ["q", "t"], "a3")])]),
        case("remove_several", [["add", ["g", "q", "u"]], ["play", [q]],
                                *removal(["p", "u"], then=[rt("r", "t", "a2"), fade("FadeOut", ["q", "t"], "a3")])]),
        case("remove_foreground", [["add", ["g"]], ["add_foreground", ["q"]], ["play", [q]],
                                   *removal(["q"], then=[rt("p", "t", "a2"), fade("FadeOut", "g", "a3")])]),
        case("remove_beside_foreground", [["add", ["g"]], ["add_foreground", ["q"]], ["play", [q]],
                                          *removal(["p"], then=[rt("r", "t", "a2"), end])]),
    ]


def removed_cases() -> list[dict]:
    """`Scene.remove` before the timeline (C3's four cases and an owner's)."""
    h = G + [["h", ["p"]]]
    wait = ["play", [{"a": "Wait", "label": "a1"}]]
    return [
        case("removed_unlisted_group", [["add", ["p"]], ["remove", ["h"]], ["lists", []], wait], groups=h),
        case("removed_unlisted_pair", [["add", ["p", "r"]], ["remove", ["g"]], ["lists", []], wait]),
        case("removed_unlisted_holding_member", [["add", ["g"]], ["remove", ["h"]], ["lists", []], wait], groups=h),
        case("removed_member", [["add", ["g"]], ["remove", ["p"]], ["lists", []], wait]),
        {**case("removed_owner_member", [["add", ["o"]], ["remove", ["p"]], ["lists", []], wait], groups=[]),
         "parents": [["o", "Square", ["p", "r"]]]},
    ]


# The one-subject rows (`generate.SUBJECT_KINDS`, and plain `Write`): each kind with the rest of
# Manim's arguments, and whether Manim's class takes its subject off at its end.
SUBJECTS = [("Create", [], False), ("Write", [], False), ("ShowPassingFlash", [], True),
            ("GrowArrow", [], False), ("GrowFromCenter", [], False), ("GrowFromEdge", [[0.0, -1.0, 0.0]], False),
            ("GrowFromPoint", [[1.0, 0.5, 0.0]], False), ("Uncreate", [], True), ("DrawBorderThenFill", [], False),
            ("Rotate", [1.0], False), ("Wiggle", [], False), ("MoveAlongPath", [[-1.0, 0.0, 0.0], [1.0, 1.0, 0.0]], False),
            ("ApplyMatrix", [[[1.0, 0.5], [0.0, 1.0]]], False)]
ARROWS = {**LEAVES, "p": "Arrow", "q": "Arrow"}  # `GrowArrow`'s subjects: an arrow and its tip


def subject_cases() -> list[dict]:
    """Each one-subject row where its list effects show: on an object not on the scene, on
    one already on, on a listed group's member, on a group not listed, inside an
    `AnimationGroup` and a `Succession`, and in one play beside a remover (one play in Manim,
    a `Parallel` of the two in the SDK; offset apart, the windows' case:
    `test_owners.test_the_windows_order_events_as_the_build_solves_them`); each followed by
    a replacement that reads where the play left its subject, and a fade of what is left."""
    out = []
    for kind, args, remover in SUBJECTS:
        def sub(m, label, run_time=1.0):
            return {"a": kind, "m": m, "label": label, "run_time": run_time, **({"args": args} if args else {})}

        k = kind.lower()
        leaves = ARROWS if kind == "GrowArrow" else LEAVES
        back = [["play", [fade("FadeIn", "q", "b0")]]] if remover else []
        out += [
            case(f"{k}_fresh", [["add", ["r"]], ["play", [sub("q", "a1")]], *back, ["play", [rt("q", "t", "a2")]],
                                ["play", [fade("FadeOut", ["r", "t"], "a3")]]], leaves=leaves),
            case(f"{k}_on", [["add", ["q", "r"]], ["play", [sub("q", "a1")]], *back, ["play", [rt("q", "t", "a2")]],
                             ["play", [fade("FadeOut", ["r", "t"], "a3")]]], leaves=leaves),
            case(f"{k}_member", [["add", ["g"]], ["play", [sub("p", "a1")]], ["play", [rt("r", "t", "a2")]],
                                 ["play", [fade("FadeOut", ["g", "t"], "a3")]]], leaves=leaves),
            *([] if kind == "GrowArrow" else [  # Manim grows an arrow from its start: a group has none
                case(f"{k}_group", [["add", ["q"]], ["play", [sub("g", "a1")]], ["play", [rt("p", "t", "a2")]],
                                    ["play", [fade("FadeOut", ["g", "q", "t"], "a3")]]], leaves=leaves)]),
            case(f"{k}_in_group", [["add", ["r"]],
                                   ["play", [group("AnimationGroup", "a1", sub("q", "a2"), fade("FadeIn", "u", "a3"))]],
                                   *back, ["play", [rt("q", "t", "a4")]], ["play", [fade("FadeOut", ["r", "u", "t"], "a5")]]],
                 leaves=leaves),
            case(f"{k}_in_succession", [["add", ["r"]],
                                        ["play", [group("Succession", "a1", {"a": "Wait", "label": "a2", "run_time": 0.5},
                                                        sub("q", "a3", run_time=0.5))]],
                                        *back, ["play", [rt("q", "t", "a4")]],
                                        ["play", [fade("FadeOut", ["r", "t"], "a5")]]], leaves=leaves),
            case(f"{k}_beside_remover", [["add", ["g"]],
                                         ["play", [fade("FadeOut", "r", "a1", run_time=1.0), sub("q", "a2")]],
                                         *back, ["play", [rt("q", "t", "a3")]],
                                         ["play", [fade("FadeOut", ["g", "t"], "a4")]]], leaves=leaves),
        ]
    return out


def several_cases() -> list[dict]:
    """`Scene.add` of several between plays."""
    q = {"a": "Indicate", "m": "q", "label": "a1"}
    return [case("between_several", [["add", ["g", "q"]], ["play", [q]],
                                      *between(["p", "u"], then=[rt("p", "t", "a2"),
                                                                 fade("FadeOut", ["r", "q", "t", "u"], "a3")])])]


def zero_cases() -> list[dict]:
    """`Add` at Manim's default run time of 0 beside a longer animation in one play."""
    return [
        case("zero_beside_indicate", [["play", [add("p", "a1"), {"a": "Indicate", "m": "q", "label": "a2"}]],
                                      ["play", [rt("p", "t", "a3")]], ["play", [fade("FadeOut", ["q", "t"], "a4")]]]),
        case("zero_after_indicate", [["play", [{"a": "Indicate", "m": "q", "label": "a1"}, add("p", "a2")]],
                                     ["play", [rt("p", "t", "a3")]], ["play", [fade("FadeOut", ["q", "t"], "a4")]]]),
        case("zero_beside_fade_in", [["play", [add("p", "a1"), fade("FadeIn", "q", "a2")]],
                                     ["play", [rt("p", "t", "a3")]], ["play", [fade("FadeOut", ["q", "t"], "a4")]]]),
        case("zero_beside_remover", [["add", ["g"]], ["play", [add("p", "a1"), fade("FadeOut", "g", "a2")]],
                                     ["play", [rt("p", "t", "a3")]], ["play", [fade("FadeOut", "t", "a4")]]]),
    ]


def main() -> None:
    spec = importlib.util.spec_from_file_location("generate", Path(__file__).resolve().parent / "generate.py")
    gen = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gen)
    gen.require_hash_seed()
    cases, zero, several = animate_cases() + add_cases() + between_cases() + remove_cases() + subject_cases(), \
        zero_cases(), several_cases()
    removed = removed_cases()
    for c in cases + zero + several + removed:
        try:
            c["after"] = gen.play_case(c)
        except gen.Excluded as e:
            raise SystemExit(f"{c['name']}: a hand-picked case is never excluded ({e})") from e
    out = {"manim": gen.M.__version__, "generator": "python/palladion/timeline/tests/scenelist_gen/rows.py",
           "hash_seed": gen.HASH_SEED, "cases": cases, "zero": zero, "several": several,
           "removed": removed}
    OUT.write_text(json.dumps(out, separators=(",", ":")) + "\n")
    print(f"{len(cases)} cases, {len(zero)} at a zero run time, {len(several)} of several, {len(removed)} removed "
          f"before the timeline -> {OUT.name}")


if __name__ == "__main__":
    main()
