"""The scene-list model's differential record (C3 V3): small timelines over small group
structures, played in the pinned Manim CE 0.20.1's dry run, with the scene's lists and
every named group's members at each play's start and after each play.

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s python/palladion/timeline/tests/scenelist_gen/generate.py

writes `scenelist.json` beside this file, which `test_scenelist.py` replays through
`palladion.timeline.scenelist` (the tests never import Manim).

**The hash seed** is 0 for every recorder here (each refuses to run under another, and
writes it as its record's `hash_seed`): a `TransformMatchingShapes`' keys are `hash()`
values and its matching iterates a `set` of them, so a fixed seed makes a regeneration
byte-equal to the last. `-I` would ignore `PYTHONHASHSEED` (it implies `-E`), so the run
is isolated by `env -i`, `-P` and `-s` instead. `PATH` holds the system's tools and TeX's
(MacTeX's): pydub, which Manim imports, reads it at import (a dry run never encodes), and
`owners_manim.py`'s `MathTex` compiles through `latex` and `dvisvgm`, whose glyphs shape its
member lists, so that record's header names the TeX it ran under.

**A case** is `{"name", "leaves", "groups", "steps", "after"}`:

- `leaves`: name -> Manim class (`Square`, `Circle`, `Triangle`, `Star`, `Dot`);
- `groups`: `[name, [member names]]` in construction order, each a `VGroup` (a member may
  be a group made before it, and a handle may be in two groups); `parents` (optional):
  `[name, class, [leaf names]]`, a leaf class's object with those members added (points
  of its own), made after the leaves and before the groups;
- `steps`: `["add" | "add_foreground" | "remove", [names]]` or `["play", [anim, ...]]`,
  where an anim is `{"a": class, "label": str, ...}`: `"m"` the subject (a name, or a list
  of names for a fade of several), `"t"` a transform's target, `"anims"` a group's
  members, `"replace": false` a `ReplacementTransform` whose
  `replace_mobject_with_target_in_scene` is set off after construction, `"run_time"` a
  leaf's run time and `"lag_ratio"` a group's (Manim's defaults where absent). Classes:
  `FadeIn`, `FadeOut`, `Indicate`, `Wait`, `Transform`, `ReplacementTransform`,
  `TransformFromCopy`, `FadeTransform`, `FadeTransformPieces`,
  `TransformMatchingShapes`, `AnimationGroup`, `LaggedStart`, `Succession`. A
  `TransformMatchingShapes` also records `"keys"`: Manim's `get_mobject_key` of each part
  of its source and target, by name, at its construction (this process's hashes: what
  matters is which are equal, and the order Python's `set` gives over them). The guard
  records' (`ported.py`) add: `"rate_func"` (a rate function of Manim's, by name),
  `ShowSubmobjectsOneByOne` (`"m"`; its group is named by its label), `ChangeSpeed`
  (`"anims"`: the one it holds, `"speedinfo"`), `ClockwiseTransform`,
  `CounterclockwiseTransform`, `Write` and `Unwrite` (`"m"`, `"reverse"`, `"remover"`), and on a
  `TransformMatchingShapes` `"transform_mismatches"`, `"fade_transform_mismatches"` and
  `"key_map"` (part name -> part name, given to Manim as their keys). The table rows'
  record (`rows.py`) adds: `animate` (`"m"`, `"methods"`: `[[method, [args]], ...]`, each an
  argument list given positionally, a list as a vector; Manim's `_MethodAnimation`, built by
  `.animate`, `"run_time"` given to `.animate(...)`), kept to methods both sides apply alike
  and that change no member (`shift`, `scale`, `rotate`), so Manim's alignment of the
  subject with its target pads nothing; and `Add` (`"m"`, a name or a list of names, whose
  group of several is named by its label, as a fade's; Manim's default run time 0, at which
  a play of it alone raises).
- `after`: one entry per play: `{"mobjects": [...], "foreground": [...], "members":
  {group: [...]}}`, or `{"raises": "Could not find"}` for a play whose clean-up Manim's
  `Scene.replace` refuses (the case ends there). Objects are named by the case's names
  and by labels for what Manim makes: an animation group's group, a fade's group of
  several, a `FadeTransform`'s group (its label) and its copy of the target (label + "'"),
  a `Wait`'s empty `Mobject` (its label), TransformMatchingShapes' group (its label), its
  copy of the target's unmatched parts (label + ".fade_target"), its internal groups
  (label + ".ts", ".fs") and its groups of one key (label + ".k<i>", in order of their
  first part in the source's family; a `key_map`'s group label + ".km" and its
  `FadeTransformPieces`' group label + ".kmp", a `fade_transform_mismatches`'
  `FadeTransformPieces`' group label + ".ftp"). `members` covers the
  case's groups and the labelled groups made so far (not TransformMatchingShapes', whose
  members are Manim's internal groups); and `made`, where the case has a
  TransformMatchingShapes, the members of each of its groups named here (its group,
  `.ts`, `.fs`, `.k<i>`, `.km`, `.kmp`, `.ftp`), so the drawn order can be read from the
  record alone.
- `start`: one entry per play, in `after`'s form (no `raises`): the lists and members
  once the play's adds, every animation's set-up and its begin are done (Manim's
  `Scene.begin_animations`), where the play starts drawing. A member list holds the
  faded copies Manim's alignment pads it with there ("?"), which the model does not add.

**Excluded** from the record, counted in its `excluded` field and never written as cases:

- `padding`: a list or a named group's members holds an object nobody named. Manim's
  `Transform.begin` aligns the source's family with the target's (`align_data` pads a
  member list with copies) and `FadeTransformPieces.begin` pads the source's members.
  The SDK never pads: its morph is a node of its own whose geometry the build aligns, so
  it reads members as authored and never adds a copy to an owner. These are a deliberate
  difference, not the model's to match.
- `raises`: Manim raises outside `Scene.replace`, which is not a list behaviour: a
  transform whose two families cannot be aligned (`zip(..., strict=True)` in
  `Transform.get_all_families_zipped` or `FadeTransformPieces.ghost_to`), a family that
  holds itself after a replacement wrote a group into its own member (`RecursionError`),
  and a `FadeTransform` whose group's first member a replacement swapped for an object
  never saved (`restore`).
"""

from __future__ import annotations

import json
import os
import random
import sys
from pathlib import Path

import manim as M
import numpy as np

OUT = Path(__file__).resolve().parent / "scenelist.json"
GENERATOR = "python/palladion/timeline/tests/scenelist_gen/generate.py"
SEED = 20261210
COUNT = 600  # generated timelines to try; the kept ones are written
HASH_SEED = 0  # every recorder's PYTHONHASHSEED (the module docstring)

M.config.dry_run = True
M.config.pixel_width, M.config.pixel_height = 64, 36
M.config.progress_bar = "none"
M.config.verbosity = "ERROR"
M.logger.setLevel("ERROR")

SHAPES = ["Square", "Circle", "Triangle", "Star", "Dot"]
TRANSFORMS = ["Transform", "ReplacementTransform", "TransformFromCopy", "FadeTransform", "FadeTransformPieces",
              "TransformMatchingShapes"]
GROUPS = ["AnimationGroup", "LaggedStart", "Succession"]
# One subject, then the rest of Manim's arguments as a case records them (`args`; a list is a
# vector): the rows record's kinds (`rows.py`). `ApplyMatrix` takes its matrix first, and
# `MoveAlongPath` a `Line` between its two points.
SUBJECT_KINDS = ("Create", "Uncreate", "DrawBorderThenFill", "ShowPassingFlash", "GrowFromCenter", "GrowArrow",
                 "GrowFromEdge", "GrowFromPoint", "Rotate", "Wiggle", "MoveAlongPath", "ApplyMatrix")


def require_hash_seed() -> None:
    if os.environ.get("PYTHONHASHSEED") != str(HASH_SEED) or sys.flags.hash_randomization:
        sys.exit(f"a record is made under PYTHONHASHSEED={HASH_SEED}: run the command in generate.py's docstring")


class Excluded(Exception):
    pass


class Misnamed(AssertionError):
    """A name looked up under an id whose object is not held: never an exclusion."""


# -- running a case in Manim -----------------------------------------------------------
def play_case(case: dict, copies: bool | str = False) -> list:
    """The case's `after`, from Manim's dry run (raises Excluded); the case's `start` is
    written too. `copies`: a named group's members may hold the faded copies Manim's
    alignment pads them with (named "?"), and the case is not excluded for them (the
    scene's lists still may not hold one, unless `copies` is "all")."""
    names: dict[int, str] = {}  # written only through `give_name`
    held: dict[int, object] = {}  # each named object, kept for the case's life: no later object takes its id
    objs: dict[str, object] = {}
    recorded: list[str] = []  # groups whose members are recorded, in order made
    made: list[str] = []  # TransformMatchingShapes' groups whose members are recorded, in order named

    def give_name(x, label: str) -> None:
        names[id(x)] = label
        held[id(x)] = x

    def named(m) -> str | None:
        """`m`'s name, or None. The tripwire: the object held under `m`'s id is `m` itself,
        which fails for a name written without its object held."""
        label = names.get(id(m))
        if label is not None and held.get(id(m)) is not m:
            raise Misnamed(f"{label!r} is named under the id of an object not held")
        return label

    def name(m) -> str:
        label = named(m)
        return "?" if label is None else label

    for n, cls in case["leaves"].items():
        objs[n] = getattr(M, cls)()
        give_name(objs[n], n)
    for n, cls, members in case.get("parents", ()):  # an object with points of its own holding members
        objs[n] = getattr(M, cls)().add(*(objs[x] for x in members))
        give_name(objs[n], n)
        recorded.append(n)
    for n, members in case["groups"]:
        objs[n] = M.VGroup(*(objs[x] for x in members))
        give_name(objs[n], n)
        recorded.append(n)

    def build(a: dict):
        kind, label = a["a"], a["label"]
        kw = {k: a[k] for k in ("run_time", "lag_ratio") if k in a}
        if "rate_func" in a:
            kw["rate_func"] = getattr(M.rate_functions, a["rate_func"])
        if kind == "ChangeSpeed":  # no updater here takes a step: the flag's assertion is about two unplayed
            [held] = a["anims"]
            return M.ChangeSpeed(build(held), {float(k): v for k, v in a["speedinfo"].items()},
                                 affects_speed_updaters=False, **kw)
        if kind == "ShowSubmobjectsOneByOne":
            anim = M.ShowSubmobjectsOneByOne(objs[a["m"]], **kw)
            give_name(anim.mobject, label)
            objs[label] = anim.mobject
            recorded.append(label)
            return anim
        if kind in ("Write", "Unwrite"):
            kw.update({k: a[k] for k in ("reverse", "remover") if k in a})
            return getattr(M, kind)(objs[a["m"]], **kw)
        if kind in GROUPS:
            anim = getattr(M, kind)(*(build(x) for x in a["anims"]), **kw)
            give_name(anim.group, label)
            objs[label] = anim.group
            recorded.append(label)
            return anim
        if kind == "Wait":
            anim = M.Wait(**kw)
            give_name(anim.mobject, label)
            return anim
        if kind == "animate":  # Manim's `_MethodAnimation` (a MoveToTarget), as `Scene.play` builds it
            builder = objs[a["m"]].animate(**kw) if kw else objs[a["m"]].animate
            for method, args in a["methods"]:
                builder = getattr(builder, method)(*(np.array(x, dtype=float) if isinstance(x, list) else x
                                                     for x in args))
            return builder
        if kind in SUBJECT_KINDS:
            args = [np.array(x, dtype=float) if isinstance(x, list) else x for x in a.get("args", [])]
            if kind == "ApplyMatrix":
                return M.ApplyMatrix(args[0], objs[a["m"]], **kw)
            if kind == "MoveAlongPath":
                return M.MoveAlongPath(objs[a["m"]], M.Line(*args), **kw)
            return getattr(M, kind)(objs[a["m"]], *args, **kw)
        if kind in ("FadeIn", "FadeOut", "Add"):
            ms = a["m"] if isinstance(a["m"], list) else [a["m"]]
            anim = getattr(M, kind)(*(objs[x] for x in ms), **kw)
            if len(ms) > 1:
                give_name(anim.mobject, label)
                objs[label] = anim.mobject
                recorded.append(label)
            return anim
        if kind == "Indicate":
            return M.Indicate(objs[a["m"]], **kw)
        src, tgt = objs[a["m"]], objs[a["t"]]
        if kind == "TransformMatchingShapes":
            parts, keys = src.family_members_with_points(), {}
            for q in parts + tgt.family_members_with_points():
                if named(q) is None:
                    if copies == "all":  # a copy Manim's alignment made, which no case names
                        continue
                    raise Excluded("padding")
                keys[name(q)] = M.TransformMatchingShapes.get_mobject_key(q)
            a["keys"] = keys  # this process's hashes: their equalities and Python's set order over them
            for k in ("transform_mismatches", "fade_transform_mismatches"):
                if k in a:
                    kw[k] = a[k]
            if "key_map" in a:  # by part: each part's key
                kw["key_map"] = {keys[x]: keys[y] for x, y in a["key_map"].items()}
        anim = getattr(M, kind)(src, tgt, **kw)
        if kind == "ReplacementTransform" and a.get("replace") is False:
            anim.replace_mobject_with_target_in_scene = False
        if kind in ("FadeTransform", "FadeTransformPieces"):
            give_name(anim.mobject, label)
            give_name(anim.mobject[1], label + "'")
            objs[label] = anim.mobject
            recorded.append(label)
        if kind == "TransformMatchingShapes":
            give_name(anim.group, label)
            give_name(anim.to_remove[1], label + ".fade_target")
            ts, rest = anim.animations[0].mobject, list(anim.animations[1:])
            km = kmp = ftp = None
            if isinstance(rest[0], M.FadeTransformPieces) and len(rest) > 1:  # a key_map's, then the mismatches'
                kmp = rest.pop(0).mobject
                km = kmp[0]
                give_name(kmp, label + ".kmp")
                give_name(km, label + ".km")
                give_name(kmp[1], label + ".kmp'")
            fs = rest[0].mobject
            if isinstance(rest[0], M.FadeTransformPieces):
                give_name(fs, label + ".ftp")
                give_name(fs[1], label + ".ftp'")
                ftp, fs = fs, fs[0]
            give_name(ts, label + ".ts")
            give_name(fs, label + ".fs")
            first: dict = {}
            for i, q in enumerate(parts):
                first.setdefault(id(q), i)
            groups = sorted({id(sg): sg for sg in [*ts.submobjects, *fs.submobjects,
                                                    *(km.submobjects if km is not None else ())]}.values(),
                            key=lambda sg: min(first[id(q)] for q in sg.submobjects))
            for i, sg in enumerate(groups):
                give_name(sg, f"{label}.k{i}")
            # their members, so a record's drawn order is read through them (copies hold no case's shape)
            for obj in (anim.group, kmp, km, ftp, ts, fs, *groups):
                if obj is not None:
                    made.append(name(obj))
                    objs[name(obj)] = obj
        return anim

    after: list = []
    starts: list = []

    def state() -> dict:
        rec = {"mobjects": [name(m) for m in M_scene[0].mobjects],
               "foreground": [name(m) for m in M_scene[0].foreground_mobjects],
               "members": {g: [name(m) for m in objs[g].submobjects] for g in recorded}}
        if made:
            rec["made"] = {g: [name(m) for m in objs[g].submobjects] for g in made}
        return rec

    M_scene: list = []

    class S(M.Scene):
        def begin_animations(self) -> None:
            super().begin_animations()  # the play's adds, then each animation's set-up and begin
            starts.append(state())

        def construct(self):
            M_scene.append(self)
            for step, arg in case["steps"]:
                if step == "add":
                    self.add(*(objs[x] for x in arg))
                elif step == "add_foreground":
                    self.add_foreground_mobjects(*(objs[x] for x in arg))
                elif step == "remove":
                    self.remove(*(objs[x] for x in arg))
                elif step == "remove_foreground":
                    self.remove_foreground_mobjects(*(objs[x] for x in arg))
                elif step == "lists":  # the lists as the steps before leave them
                    after.append({"mobjects": [name(m) for m in self.mobjects],
                                  "foreground": [name(m) for m in self.foreground_mobjects]})
                else:
                    anims = [build(a) for a in arg]
                    try:
                        self.play(*anims)
                    except Misnamed:
                        raise
                    except ValueError as e:
                        if "Could not find" not in str(e):
                            raise Excluded(f"raises: {type(e).__name__}") from e
                        after.append({"raises": "Could not find"})
                        return
                    except Exception as e:  # noqa: BLE001
                        raise Excluded(f"raises: {type(e).__name__}") from e
                    rec = state()
                    seen = ([] if copies == "all" else rec["mobjects"] + rec["foreground"]) + (
                        [] if copies else [x for v in rec["members"].values() for x in v])
                    if "?" in seen:
                        raise Excluded("padding")
                    after.append(rec)

    S().render()
    case["start"] = starts
    return after


# -- the hand-picked rows of the design note's case table -------------------------------
def rows() -> list[dict]:
    pr = {"p": "Square", "r": "Circle"}
    g = [["g", ["p", "r"]]]

    def rt(m, t, label, **kw):
        return {"a": "ReplacementTransform", "m": m, "t": t, "label": label, **kw}

    def fade(kind, m, label):
        return {"a": kind, "m": m, "label": label}

    return [
        {"name": "row1", "leaves": {**pr, "t": "Triangle"}, "groups": g,
         "steps": [["add", ["g"]], ["play", [rt("p", "t", "a1")]], ["play", [fade("FadeOut", "g", "a2")]]]},
        {"name": "row2", "leaves": {**pr, "t": "Triangle"}, "groups": g,
         "steps": [["add", ["g"]], ["play", [rt("p", "t", "a1")]], ["play", [fade("FadeOut", "g", "a2")]],
                   ["play", [fade("FadeIn", "g", "a3")]]]},
        {"name": "row3", "leaves": {**pr, "t": "Triangle", "u": "Square"}, "groups": g + [["tu", ["t", "u"]]],
         "steps": [["add", ["g"]], ["play", [rt("p", "tu", "a1")]], ["play", [fade("FadeOut", "t", "a2")]],
                   ["play", [fade("FadeOut", "g", "a3")]]]},
        {"name": "row5", "leaves": {**pr, "t": "Triangle"}, "groups": g,
         "steps": [["add", ["p", "r"]], ["play", [rt("p", "t", "a1")]], ["play", [fade("FadeOut", "g", "a2")]]]},
        {"name": "row7", "leaves": {**pr, "t": "Triangle"}, "groups": g,
         "steps": [["play", [rt("p", "t", "a1")]], ["add", ["g"]], ["play", [fade("FadeOut", "g", "a2")]]]},
        {"name": "row8", "leaves": {**pr, "t": "Triangle"}, "groups": g,
         "steps": [["add", ["g"]], ["play", [fade("FadeOut", "g", "a1")]], ["play", [rt("p", "t", "a2")]]]},
        {"name": "row9", "leaves": {**pr, "q": "Star", "t": "Triangle"}, "groups": g + [["h", ["p", "q"]]],
         "steps": [["add", ["g", "h"]], ["play", [rt("p", "t", "a1")]]]},
        {"name": "row10", "leaves": {**pr, "t": "Triangle"}, "groups": g,
         "steps": [["add", ["g"]], ["play", [rt("p", "t", "a1", replace=False)]]]},
        {"name": "row11", "leaves": {**pr, "t": "Triangle"}, "groups": g,
         "steps": [["add", ["g"]], ["play", [{"a": "AnimationGroup", "label": "ag", "anims": [rt("p", "t", "a1")]}]],
                   ["play", [fade("FadeOut", "g", "a2")]]]},
        {"name": "row13", "leaves": {**pr, "t": "Triangle"}, "groups": g,
         "steps": [["add", ["g"]], ["play", [{"a": "FadeTransform", "m": "p", "t": "t", "label": "a1"}]],
                   ["play", [fade("FadeOut", "g", "a2")]]]},
        {"name": "row16", "leaves": {**pr, "t": "Triangle", "u": "Star"}, "groups": g,
         "steps": [["add", ["g"]],
                   ["play", [{"a": "LaggedStart", "label": "ls", "anims": [rt("p", "t", "a1"), rt("r", "u", "a2")]}]],
                   ["play", [fade("FadeOut", "g", "a3")]]]},
        # Not a row of the note's table: a source on the scene's list and on the foreground
        # list. Manim's replace searches `mobjects` first and stops there, so the source is
        # replaced on the scene's list only (its first place there: `add_foreground_mobjects`
        # lists it twice) and stays on the foreground list.
        {"name": "row_foreground", "leaves": {**pr, "t": "Triangle"}, "groups": [],
         "steps": [["add", ["r"]], ["add_foreground", ["p"]], ["play", [rt("p", "t", "a1")]],
                   ["play", [fade("FadeOut", "r", "a2")]]]},
        {"name": "row17", "leaves": {**pr, "t": "Triangle", "u": "Star"}, "groups": g,
         "steps": [["add", ["g"]], ["play", [rt("p", "t", "a1"), rt("r", "u", "a2")]],
                   ["play", [fade("FadeOut", "g", "a3")]]]},
    ]


# -- generated timelines ---------------------------------------------------------------
def generate(rng: random.Random, n: int) -> dict:
    case = {"name": f"gen{n:04d}", "leaves": {}, "groups": [], "steps": []}
    leaves = [f"x{i}" for i in range(rng.randint(2, 4))]
    for x in leaves:
        case["leaves"][x] = rng.choice(SHAPES)
    shape_of: dict[str, list] = {x: [] for x in leaves}  # name -> members (for mirrors)
    # Groups nested up to two levels over the leaves.
    groups: list[str] = []
    for gi in range(rng.randint(1, 3)):
        flat = [g for g in groups if all(m in leaves for m in shape_of[g])]  # so nesting stays two levels deep
        pool = leaves + (flat if rng.random() < 0.5 else [])
        members = rng.sample(pool, rng.randint(1, min(3, len(pool))))
        g = f"g{gi}"
        case["groups"].append([g, members])
        shape_of[g] = members
        groups.append(g)
    named = leaves + groups
    fresh = [0]
    labels = [0]

    def label() -> str:
        labels[0] += 1
        return f"a{labels[0]}"

    def mirror(x: str) -> str:
        """A fresh object of `x`'s structure (no padding in Manim's alignment)."""
        fresh[0] += 1
        n_ = f"t{fresh[0]}"
        if shape_of[x]:
            case["groups"].append([n_, [mirror(m) for m in shape_of[x]]])
            shape_of[n_] = [m for m in case["groups"][-1][1]]
        else:
            case["leaves"][n_] = rng.choice(SHAPES)
            shape_of[n_] = []
        return n_

    def target_for(x: str) -> str:
        r = rng.random()
        if r < 0.7:
            return mirror(x)
        return rng.choice([y for y in named if y != x] or [x])

    def leaf_anim() -> dict:
        kind = rng.choices(["FadeIn", "FadeOut", "Indicate", "Wait"] + TRANSFORMS,
                           weights=[3, 3, 2, 1, 2, 5, 2, 2, 1, 1])[0]
        if kind == "Wait":
            return {"a": "Wait", "label": label()}
        x = rng.choice(named)
        if kind in ("FadeIn", "FadeOut"):
            if rng.random() < 0.1:
                return {"a": kind, "m": rng.sample(named, 2), "label": label()}
            return {"a": kind, "m": x, "label": label()}
        if kind == "Indicate":
            return {"a": kind, "m": x, "label": label()}
        a = {"a": kind, "m": x, "t": mirror(x) if kind == "FadeTransformPieces" else target_for(x), "label": label()}
        if kind == "ReplacementTransform" and rng.random() < 0.1:
            a["replace"] = False
        return a

    def anim() -> dict:
        r = rng.random()
        if r < 0.3:
            kind = rng.choice(GROUPS)
            members = [leaf_anim() for _ in range(rng.randint(1, 2))]
            if rng.random() < 0.15:
                members.append({"a": rng.choice(GROUPS), "label": label(), "anims": [leaf_anim(), leaf_anim()]})
            return {"a": kind, "label": label(), "anims": members}
        return leaf_anim()

    # The scene's adds: a group, or its members, or both.
    adds: list[str] = []
    for g in rng.sample(groups, rng.randint(1, len(groups))):
        r = rng.random()
        adds += [g] if r < 0.45 else list(shape_of[g]) if r < 0.8 else [g, *shape_of[g]]
    if rng.random() < 0.3:
        adds.append(rng.choice(leaves))
    case["steps"].append(["add", adds])
    if rng.random() < 0.1:
        case["steps"].append(["add_foreground", [rng.choice(named)]])
    for _ in range(rng.randint(2, 5)):
        if rng.random() < 0.08:
            case["steps"].append([rng.choice(["add", "remove"]), [rng.choice(named)]])
        case["steps"].append(["play", [anim() for _ in range(rng.choice([1, 1, 2]))]])
    return case


def main() -> None:
    if M.__version__ != "0.20.1":
        sys.exit(f"the record is of Manim CE 0.20.1, not {M.__version__}")
    require_hash_seed()
    cases, excluded = [], {}
    for case in rows():
        case["after"] = play_case(case)  # a hand-picked row is never excluded
        cases.append(case)
    rng = random.Random(SEED)
    for n in range(COUNT):
        case = generate(rng, n)
        try:
            case["after"] = play_case(case)
        except Excluded as e:
            excluded[str(e)] = excluded.get(str(e), 0) + 1
            continue
        cases.append(case)
    out = {"manim": M.__version__, "generator": GENERATOR, "hash_seed": HASH_SEED, "seed": SEED, "tried": COUNT,
           "excluded": excluded, "cases": cases}
    OUT.write_text(json.dumps(out, separators=(",", ":")) + "\n")
    kept = len(cases) - len(rows())
    print(f"{len(cases)} cases ({kept} generated of {COUNT}; excluded {excluded}) -> {OUT.name}")


if __name__ == "__main__":
    main()
