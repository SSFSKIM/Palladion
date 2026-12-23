"""The scene-list model against the pinned Manim (C3 V3): each recorded timeline of
`scenelist_gen/scenelist.json` (made by `scenelist_gen/generate.py` in Manim CE 0.20.1's
dry run; its docstring defines a case) is replayed through `palladion.timeline.scenelist`
over the SDK's handles, and the scene's lists and every named group's members are
compared after every play. Then the SDK's timeline tree mapped onto plays
(`from_timeline`), and the refusal of list edits whose order the solve decides."""

from __future__ import annotations

import json
import time
from pathlib import Path

import pytest

import palladion as P
from palladion import rate as R
from palladion.timeline import scenelist as SL

RECORD = json.loads((Path(__file__).parent / "scenelist_gen" / "scenelist.json").read_text())
CASES = {c["name"]: c for c in RECORD["cases"]}
ROWS = [n for n in CASES if n.startswith("row")]
GENERATED = [n for n in CASES if n.startswith("gen")]


# Manim's `(introducer, remover)` for the rows record's one-subject kinds (`scenelist_gen/rows.py`);
# the `GrowFrom...` kinds and `Rotate` and `ApplyMatrix` are `Transform`s of their subject into
# a copy of itself, with the base Animation's list effects.
SUBJECT_FLAGS = {"Create": (True, False), "Uncreate": (False, True), "DrawBorderThenFill": (True, False),
                 "ShowPassingFlash": (True, True), "GrowFromCenter": (True, False), "GrowArrow": (True, False),
                 "GrowFromEdge": (True, False), "GrowFromPoint": (True, False), "Rotate": (False, False),
                 "Wiggle": (False, False), "MoveAlongPath": (False, False), "ApplyMatrix": (False, False)}


class Replay:
    """A case on the SDK's handles: `names` maps each object's id to its name in the record."""

    def __init__(self, case: dict):
        self.case = case
        self.objs: dict[str, object] = {}
        self.names: dict[int, str] = {}
        self.recorded: list[str] = []
        self.matching: list = []  # TransformMatchingShapes, whose groups of one key are made as they play
        for n, cls in case["leaves"].items():
            self._name(n, getattr(P, cls)())
        for n, cls, members in case.get("parents", ()):
            parent = getattr(P, cls)()
            parent.add(*(self.objs[x] for x in members))
            self._name(n, parent)
            self.recorded.append(n)
        for n, members in case["groups"]:
            self._name(n, P.VGroup(*(self.objs[x] for x in members)))
            self.recorded.append(n)
        self.scene = SL.SceneList()

    def _name(self, n: str, obj) -> None:
        self.objs[n] = obj
        self.names[id(obj)] = n

    def build(self, a: dict):
        kind, label = a["a"], a["label"]
        kw = {"run_time": float(a["run_time"])} if "run_time" in a else {}
        if kind == "ChangeSpeed":  # the held animation's length scaled and its clock remapped, as the SDK's stand-in
            from palladion.animation.speedmodifier import _remap, _segments

            [x] = a["anims"]
            held = self.build(x)
            _, total, segments = _segments({float(k): v for k, v in a["speedinfo"].items()})
            held.run_time *= total
            if isinstance(held, SL.AnimationGroup):
                held.rate_func = _remap(held.rate_func, total, segments)
            return SL.ChangeSpeed(held, label=label)
        if kind in ("AnimationGroup", "LaggedStart", "Succession"):
            if "lag_ratio" in a:
                kw["lag_ratio"] = a["lag_ratio"]
            if "rate_func" in a:
                kw["rate_func"] = getattr(R, a["rate_func"])
            anim = getattr(SL, kind)(*(self.build(x) for x in a["anims"]), label=label, **kw)
            self._name(label, anim.group)
            self.recorded.append(label)
            return anim
        if kind == "Wait":
            anim = SL.Wait(label=label, **kw)
            self._name(label, anim.mobject)
            return anim
        if kind == "animate":  # Manim's `_MethodAnimation` (a MoveToTarget): the base Animation's list effects
            return SL.Animation(self.objs[a["m"]], label=label, **kw)
        if kind in ("FadeIn", "FadeOut", "Add"):
            ms = a["m"] if isinstance(a["m"], list) else [a["m"]]
            anim = getattr(SL, kind)(*(self.objs[x] for x in ms), label=label, **kw)
            if len(ms) > 1:
                self._name(label, anim.mobject)
                self.recorded.append(label)
            return anim
        if kind == "Indicate":
            return SL.Indicate(self.objs[a["m"]], label=label, **kw)
        if kind == "ShowSubmobjectsOneByOne":
            anim = SL.ShowSubmobjectsOneByOne(self.objs[a["m"]], label=label, **kw)
            self._name(label, anim.mobject)
            self.recorded.append(label)
            return anim
        if kind in ("Write", "Unwrite"):  # Manim's: `remover` defaults to `reverse`, `introducer` is not `reverse`
            reverse = a.get("reverse", kind == "Unwrite")
            flags = {"introducer": not reverse, "remover": a.get("remover", reverse)}
            cls = SL.ReversedWrite if reverse else SL.Animation
            return cls(self.objs[a["m"]], label=label, **flags, **kw)
        if kind in SUBJECT_FLAGS:  # the rows record's one-subject kinds: the base Animation with Manim's flags
            introducer, remover = SUBJECT_FLAGS[kind]
            return SL.Animation(self.objs[a["m"]], label=label, introducer=introducer, remover=remover, **kw)
        if kind in ("ClockwiseTransform", "CounterclockwiseTransform"):  # Manim's: a Transform along an arc
            return SL.Transform(self.objs[a["m"]], self.objs[a["t"]], label=label, **kw)
        if kind == "TransformMatchingShapes":
            keys = a["keys"]
            options = {k: a[k] for k in ("transform_mismatches", "fade_transform_mismatches") if k in a}
            if "key_map" in a:
                options["key_map"] = {keys[x]: keys[y] for x, y in a["key_map"].items()}
            anim = SL.TransformMatchingShapes(self.objs[a["m"]], self.objs[a["t"]], label=label,
                                              key=lambda q: keys[self.names[id(q)]], **options, **kw)
            made = [anim.group, anim.ts, anim.fs, anim.fade_target_copy, anim.km, anim._kmp]
            for m in anim.animations:  # a FadeTransformPieces' group of the mismatches, and its copy
                made += [m.mobject, *getattr(m.mobject, "members", ())]
            for m in made:
                if isinstance(m, SL.Made) and m.label is not None and id(m) not in self.names:
                    self._name(m.label, m)
            self.matching.append(anim)
            return anim
        anim = getattr(SL, kind)(self.objs[a["m"]], self.objs[a["t"]], label=label, **kw)
        if a.get("replace") is False:
            anim.replace_mobject_with_target_in_scene = False
        if kind in ("FadeTransform", "FadeTransformPieces"):
            self._name(label, anim.mobject)
            self._name(label + "'", anim.mobject.members[1])
            self.recorded.append(label)
        return anim

    def state(self, made=()) -> dict:
        """The model's lists and recorded groups' members now; `made`, the labels of
        TransformMatchingShapes' groups whose members the record holds (its `made`)."""
        for anim in self.matching:
            for sg in anim._shape_groups:
                self._name(sg.label, sg)
        n = lambda xs: [self.names.get(id(x), repr(x)) for x in xs]  # noqa: E731
        out = {"mobjects": n(self.scene.mobjects), "foreground": n(self.scene.foreground_mobjects),
               "members": {g: n(self.scene.submobjects(self.objs[g])) for g in self.recorded}}
        if made:
            out["made"] = {g: n(self.scene.submobjects(self.objs[g])) if g in self.objs else None for g in made}
        return out

    def compared(self, want: dict, got_of, inverted=frozenset()) -> tuple:
        """`want`, a recorded state, against the model's (`got_of(made)`): the faded copies
        Manim's alignment pads member lists with ("?") left out, as the model adds none
        (`copies` cases, after a play, and every start); the member lists of `inverted`
        (the groups a reversed `Write` holds inverted while it plays, which the model
        does not invert: `scenelist.ReversedWrite`) read in their order again."""
        made = tuple(want.get("made", ()))
        got = got_of(made)
        for key in ("members", "made"):
            if key in want:
                want = {**want, key: {g: [x for x in m if x != "?"][::-1 if g in inverted else 1]
                                      for g, m in want[key].items()}}
        return got, want

    def run(self, guard: bool = False) -> int:
        """Replays the case, comparing after every play; returns the number of plays.
        `guard`: as the compile runs the model (`SL.run`'s)."""
        plays = 0
        states = self.states(guard)
        for arg, want in self.plays():
            plays += 1
            if self.case.get("copies") and "members" in want:  # the model adds no faded copy (`play_case`)
                want = {**want, "members": {g: [x for x in m if x != "?"] for g, m in want["members"].items()}}
            if "raises" in want:
                with pytest.raises(SL.ManimRaises, match=want["raises"]):
                    next(states)
                return plays
            got = next(states)
            if "made" in want:  # TransformMatchingShapes' groups, read as the record holds them
                got, want = self.compared(want, lambda made, got=got: got)
            assert got == want, f"{self.case['name']}, play {plays}: {arg}"
        return plays

    def plays(self):
        """Each play's animations (as recorded) and Manim's record after it."""
        after = iter(self.case["after"])
        for step, arg in self.case["steps"]:
            if step == "lists":
                next(after)
            elif step == "play":
                yield arg, next(after)

    def states(self, guard: bool = False):
        """Plays the case's steps, yielding the state after each play (`state`): a play the
        model stops or raises in raises from here. The lists a "lists" step reads are
        compared on the way, and the state at each play's begin with the record's `start`
        (`_starts`)."""
        after = iter(self.case["after"])
        starts = iter(self.case.get("start", ()))
        plays = 0
        for step, arg in self.case["steps"]:
            if step == "add":
                self.scene.add(*(self.objs[x] for x in arg))
            elif step == "add_foreground":
                self.scene.add_foreground_mobjects(*(self.objs[x] for x in arg))
            elif step == "remove":
                self.scene.remove(*(self.objs[x] for x in arg))
            elif step == "remove_foreground":
                self.scene.remove_foreground_mobjects(*(self.objs[x] for x in arg))
            elif step == "lists":
                got = self.state()
                assert {k: got[k] for k in ("mobjects", "foreground")} == next(after), self.case["name"]
            else:
                want = next(after)
                plays += 1
                play = SL.Play(*(self.build(a) for a in arg))
                begun = self._starts(next(starts, None))
                try:
                    with begun:
                        [res] = SL.run(self.scene, play, guard=guard)
                except SL.ManimRaises:
                    begun.check(self.case["name"], plays)  # the start of a play Manim raises in is the record's too
                    raise
                begun.check(self.case["name"], plays)
                assert [id(x) for x in res.mobjects] == [id(x) for x in self.scene.mobjects]
                yield self.state(tuple(want.get("made", ())))

    def _starts(self, want):
        """A context in which the model's state at the play's begin (after its adds, every
        set-up and begin) is taken, to `check` against the record's `start` (`want`; none,
        nothing)."""
        replay = self

        class Begun:
            got = None

            def __enter__(self):
                self.real = SL._apply

                def apply(ev, scene, plans, fps):
                    self.real(ev, scene, plans, fps)
                    if ev.kind == "begin" and want is not None:
                        inverted = {replay.names.get(id(x)) for a in SL._all_animations(ev.play.animations)
                                    if isinstance(a, SL.ReversedWrite) for x in scene.get_family(a.mobject)}
                        self.got = replay.compared(want, replay.state, inverted)

                SL._apply = apply
                return self

            def __exit__(self, *exc):
                SL._apply = self.real
                return False

            def check(self, name, play):
                if want is not None:
                    assert self.got is not None, f"{name}, play {play}: the model did not begin the play"
                    got, w = self.got
                    assert got == w, f"{name}, play {play}'s start"

        return Begun()


@pytest.mark.parametrize("name", ROWS)
def test_the_notes_rows_play_as_in_manim(name):
    Replay(CASES[name]).run()


def test_every_generated_timeline_plays_as_in_manim():
    """Every generated timeline of the record, compared after every play."""
    assert len(GENERATED) >= 400, "the record holds fewer generated timelines than the comparison needs"
    plays = 0
    for name in GENERATED:
        plays += Replay(CASES[name]).run()
    assert plays >= 1000


def test_what_the_record_covers():
    """The vocabulary the generated timelines exercise, so a regenerated record that
    loses a class (or the cases where Manim raises) is caught."""
    kinds, raises, wrapped_pairs, foreground = set(), 0, 0, 0

    def walk(a):
        kinds.add(a["a"])
        for x in a.get("anims", ()):
            walk(x)

    for name in GENERATED:
        c = CASES[name]
        raises += any("raises" in a for a in c["after"])
        foreground += any(s == "add_foreground" for s, _ in c["steps"])
        for step, arg in c["steps"]:
            if step == "play":
                for a in arg:
                    walk(a)
                    wrapped_pairs += len(a.get("anims", ())) >= 2
    assert kinds >= {"FadeIn", "FadeOut", "Indicate", "Wait", "Transform", "ReplacementTransform", "TransformFromCopy",
                     "FadeTransform", "FadeTransformPieces", "TransformMatchingShapes", "AnimationGroup",
                     "LaggedStart", "Succession"}
    assert raises >= 10 and wrapped_pairs >= 50 and foreground >= 10


# -- the SDK's timeline tree -----------------------------------------------------------
def _owned():
    p, r, t, u = P.Square(), P.Circle(), P.Triangle(), P.Star()
    g = P.VGroup(p, r)
    scene = SL.SceneList().add(g)
    return scene, g, p, r, t, u


def _tops(results, names):
    return [[names[id(x)] if id(x) in names else type(x).__name__ for x in res.mobjects] for res in results]


def test_a_sequential_is_one_play_per_leaf():
    """Row 1 from the SDK's tree: `ReplacementTransform` writes `t` into `g`'s slot."""
    scene, g, p, r, t, u = _owned()
    tree = SL.from_timeline(P.Sequential(P.ReplacementTransform(p, t), P.FadeOut(g)))
    results = SL.run(scene, tree)
    names = {id(g): "g", id(p): "p", id(r): "r", id(t): "t"}
    assert _tops(results, names) == [["g"], []]
    [w] = results[0].writes
    assert (w.owner, w.index, w.source, w.target) == (g, 0, p, t)
    assert results[0].members(g) == (t, r)
    assert results[1].writes == ()


def test_a_parallel_of_leaves_ending_together_is_one_play():
    """Row 17: two replacements of equal length in a Parallel are one play, and both
    targets are written into `g`."""
    scene, g, p, r, t, u = _owned()
    tree = SL.from_timeline(P.Sequential(P.Parallel(P.ReplacementTransform(p, t), P.ReplacementTransform(r, u)),
                                         P.FadeOut(g)))
    assert isinstance(tree.children[0], SL.Play) and len(tree.children[0].animations) == 2
    results = SL.run(scene, tree)
    assert results[0].members(g) == (t, u)
    assert results[1].mobjects == ()


@pytest.mark.parametrize("kind", ["AnimationGroup", "LaggedStart"])
def test_a_lagged_group_writes_into_its_own_group(kind):
    """Rows 11 and 16 from the SDK's tree: the group's synthetic `Group` is added, which
    breaks `g` apart, and the clean-up writes into it, so `t` stays after `FadeOut(g)`."""
    scene, g, p, r, t, u = _owned()
    group = getattr(P, kind)(P.ReplacementTransform(p, t))
    results = SL.run(scene, SL.from_timeline(P.Sequential(group, P.FadeOut(g))))
    [w] = results[0].writes
    assert isinstance(w.owner, SL.Made) and w.owner.animation.item is group and w.owner.members == (p,)
    assert results[0].members(w.owner) == (t,)
    assert results[0].members(g) == (p, r)
    assert results[1].mobjects == (w.owner,)


def test_parallel_leaves_that_end_apart_are_plays_of_their_own():
    scene, g, p, r, t, u = _owned()
    tree = SL.from_timeline(P.Parallel(P.Indicate(p, run_time=1), P.Indicate(r, run_time=2)))
    assert isinstance(tree, SL.Par) and [len(c.animations) for c in tree.children] == [1, 1]
    assert len(SL.run(scene, tree)) == 2


def test_edits_the_solve_orders_must_commute():
    """In two branches of a Parallel, a replacement of `p` and a fade of `g` are ordered by
    the solve: one order writes `t` into `g`, the other raises in Manim. Refused, naming both
    items; in a Sequential the same two build."""
    scene, g, p, r, t, u = _owned()
    rt, out = P.ReplacementTransform(p, t), P.FadeOut(g)
    tree = P.Parallel(P.Sequential(P.Wait(1), rt), P.Sequential(P.Wait(1.5), out))
    with pytest.raises(SL.OrderRefused) as e:
        SL.run(scene, SL.from_timeline(tree))
    msg = str(e.value)
    assert f"ReplacementTransform at {rt.site[0]}:{rt.site[1]}" in msg and f"FadeOut at {out.site[0]}:" in msg
    assert "Parallel at" in msg
    x, y = (f"the {type(i).__name__} at {i.site[0]}:{i.site[1]}" for i in (rt, out))
    assert f"The model cannot establish the order of {x[4:]} and {y[4:]} from the timeline's structure" in msg
    assert not hasattr(e.value, "closing") and "To build" not in msg and "structure orders" not in msg
    assert "Sequential" not in msg
    scene, g, p, r, t, u = _owned()
    results = SL.run(scene, SL.from_timeline(P.Sequential(P.ReplacementTransform(p, t), P.FadeOut(g))))
    assert results[-1].mobjects == ()


def test_edits_the_solve_orders_that_commute_build():
    """Branches whose edits reach the parts of different replacements, or none, build."""
    scene, g, p, r, t, u = _owned()
    q, s = P.Dot(), P.Square()
    h = P.VGroup(q)
    scene.add(h)
    tree = P.Parallel(P.Sequential(P.Wait(1), P.ReplacementTransform(p, t)),
                      P.Sequential(P.Wait(2), P.ReplacementTransform(q, s)),
                      P.Sequential(P.Wait(0.5), P.Indicate(P.Dot())))
    results = SL.run(scene, SL.from_timeline(tree))
    assert results[-1].members(g) == (t, r) and results[-1].members(h) == (s,)


# The order rule (`scenelist._check_order`): two edits the solve orders are refused when
# both reach the part of the scene that holds a relevant replacement's source or target.
# Without a frame, `from_timeline` leaves every Parallel to the solve.
def test_edits_that_reach_no_replacements_part_build_in_any_order():
    """`a` and `b` share nothing with the later replacement of `p`: their fades, in two
    branches, build."""
    scene, g, p, r, t, u = _owned()
    a, b = P.Square(), P.Circle()
    tree = P.Sequential(P.Parallel(P.Sequential(P.Wait(1), P.FadeIn(a, run_time=1)),
                                   P.Sequential(P.Wait(2), P.FadeIn(b, run_time=2))), P.ReplacementTransform(p, t))
    results = SL.run(scene, SL.from_timeline(tree))
    assert results[-1].members(g) == (t, r)


def test_b_two_orders_whose_later_replacement_lands_elsewhere_are_refused_and_the_remedy_builds():
    """`p` sits in `g` and in `h`. Whichever of them the branches bring on second
    breaks the first apart, so the later replacement writes into `h` in one order and into
    `g` in the other. Refused, naming both edits, facts alone; in a Sequential, it builds
    and writes into `h`."""
    p, r, q, t = P.Square(), P.Circle(), P.Dot(), P.Triangle()
    g, h = P.VGroup(p, r), P.VGroup(p, q)
    fade_g, fade_h = P.FadeIn(g), P.FadeIn(h)
    first, second = P.Sequential(P.Wait(1), fade_g), P.Sequential(P.Wait(2), fade_h)
    rt = P.ReplacementTransform(p, t)
    tree = P.Sequential(P.Parallel(first, second), rt)
    with pytest.raises(SL.OrderRefused) as e:
        SL.run(SL.SceneList(), SL.from_timeline(tree))
    assert e.value.write.animation.item is rt
    msg = str(e.value)
    assert f"FadeIn at {fade_g.site[0]}:{fade_g.site[1]}" in msg and f"FadeIn at {fade_h.site[0]}:{fade_h.site[1]}" in msg
    x, y = (f"the FadeIn at {f.site[0]}:{f.site[1]}" for f in (fade_g, fade_h))
    assert f"The model cannot establish the order of {x[4:]} and {y[4:]} from the timeline's structure" in msg
    assert not hasattr(e.value, "closing") and "To build" not in msg and "Sequential" not in msg
    rt = P.ReplacementTransform(p, t)
    results = SL.run(SL.SceneList(), SL.from_timeline(P.Sequential(P.Sequential(first, second), rt)))
    [w] = results[-1].writes
    assert (w.owner, w.index, w.source, w.target) == (h, 0, p, t)


def _shared(m_holds_b_from_the_start: bool):
    """The case that refutes "an edit involves only families that hold the source or
    target": `E = VGroup(s, b)` and `m`, which shares `b` with `E` (as authored, or after
    `ReplacementTransform(q, b)` wrote `b` into `m`). `FadeOut(c)` splits `m` and holds
    neither `s` nor `t`; it decides whether `FadeIn(m)` re-adds `m` (which splits `E`), so
    `ReplacementTransform(s, t)` writes at the top level in one order and into `E` in the
    other (the pinned Manim's dry run, both orders, as Sequentials)."""
    s_, b, c, q, t = P.Square(), P.Circle(), P.Dot(), P.Star(), P.Triangle()
    E = P.VGroup(s_, b)
    m = P.VGroup(b, c) if m_holds_b_from_the_start else P.VGroup(q, c)
    out, back = P.FadeOut(c), P.FadeIn(m)
    lead = [] if m_holds_b_from_the_start else [P.ReplacementTransform(q, b)]
    branches = P.Sequential(P.Wait(1), out), P.Sequential(P.Wait(2), back)
    return SL.SceneList().add(m, E), (lead, branches, P.ReplacementTransform(s_, t)), (E, s_, b, t)


@pytest.mark.parametrize("authored", [False, True], ids=["written", "authored"])
def test_an_edit_that_splits_a_group_sharing_a_member_with_the_replacements_part_is_refused(authored):
    scene, (lead, branches, rt), (E, s_, b, t) = _shared(authored)
    with pytest.raises(SL.OrderRefused, match="The model cannot establish the order of .* from the timeline.s structure"):
        SL.run(scene, SL.from_timeline(P.Sequential(*lead, P.Parallel(*branches), rt)))
    manim = json.loads((Path(__file__).parent / "scenelist_gen" / "owners_manim.json").read_text())["shared"]
    for order in ("xy", "yx"):  # each order as a Sequential, against the pinned Manim's dry run
        scene, (lead, branches, rt), (E, s_, b, t) = _shared(authored)
        results = SL.run(scene, SL.from_timeline(P.Sequential(*lead, *(branches if order == "xy" else branches[::-1]),
                                                              rt)))
        names = {id(E): "E", id(s_): "s", id(b): "b", id(t): "t"}
        got = [names.get(id(x), "?") for x in results[-1].members(E)]
        assert got == manim[f"{'authored' if authored else 'written'}_{order}"]["E"]


def test_the_subjects_of_one_animation_group_play_are_one_part():
    """An `AnimationGroup` play puts `Group(a, c)` on Manim's list, so a later removal of
    `c` splits it: an edit of `c` reaches the part of a replacement of `a`."""
    a, c, t = P.Square(), P.Dot(), P.Triangle()
    tree = P.Sequential(P.AnimationGroup(P.Indicate(a), P.Indicate(c)),
                        P.Parallel(P.Sequential(P.Wait(1), P.FadeOut(c)), P.Sequential(P.Wait(2), P.FadeIn(a))),
                        P.ReplacementTransform(a, t))
    with pytest.raises(SL.OrderRefused):
        SL.run(SL.SceneList(), SL.from_timeline(tree))
    tree = P.Sequential(P.Indicate(a), P.Indicate(c),
                        P.Parallel(P.Sequential(P.Wait(1), P.FadeOut(c)), P.Sequential(P.Wait(2), P.FadeIn(a))),
                        P.ReplacementTransform(a, t))
    SL.run(SL.SceneList(), SL.from_timeline(tree))


def test_a_replacement_in_one_of_the_two_branches_is_relevant():
    """The replacement need not come after both: here it is one of the two edits."""
    scene, g, p, r, t, u = _owned()
    tree = P.Parallel(P.Sequential(P.Wait(1), P.ReplacementTransform(p, t)), P.Sequential(P.Wait(2), P.FadeOut(r)))
    with pytest.raises(SL.OrderRefused):
        SL.run(scene, SL.from_timeline(tree))


def _quiet_case():
    p, r, t = P.Square(), P.Circle(), P.Triangle()
    g = P.VGroup(p, r)
    return SL.SceneList().add(g), (P.FadeOut(p), P.Indicate(g)), P.ReplacementTransform(r, t), (g, p, r, t)


def test_an_indication_beside_a_fade_of_its_subjects_member_stays_refused():
    """The fade of `p` splits `g` off the list, and the indication of `g` adds it back: the
    replacement of `r` writes into `g` when the fade comes first and at the top level
    otherwise (the pinned Manim's `quiet` record). The indication reaches `g`'s family,
    which the fade edits, so it counts as an edit and the pair is refused."""
    manim = json.loads((Path(__file__).parent / "scenelist_gen" / "owners_manim.json").read_text())["quiet"]
    scene, (fade, ind), rt, _ = _quiet_case()
    tree = P.Sequential(P.Parallel(P.Sequential(P.Wait(1), fade), P.Sequential(P.Wait(2), ind)), rt)
    with pytest.raises(SL.OrderRefused):
        SL.run(scene, SL.from_timeline(tree))
    for order in ("fade_first", "indicate_first"):
        scene, (fade, ind), rt, (g, p, r, t) = _quiet_case()
        plays = (fade, ind) if order == "fade_first" else (ind, fade)
        results = SL.run(scene, SL.from_timeline(P.Sequential(*plays, rt)))
        names = {id(g): "g", id(p): "p", id(r): "r", id(t): "t"}
        assert [names[id(x)] for x in results[-1].members(g)] == manim[order]["g"]
        assert [names.get(id(x), "?") for x in results[-1].mobjects if not isinstance(x, SL.Made)] == \
            manim[order]["mobjects"]


def test_an_indication_whose_subject_no_unordered_edit_reaches_is_no_edit():
    """`s` is on the scene and the fade of `c` beside its indication reaches nothing of
    `s`'s family, though both reach the part of `ReplacementTransform(s, t)` (through
    `b`): the indication adds nothing in either order, so the pair builds."""
    s_, b, c, t = P.Square(), P.Circle(), P.Dot(), P.Triangle()
    E, m = P.VGroup(s_, b), P.VGroup(b, c)
    tree = P.Sequential(P.Parallel(P.Sequential(P.Wait(1), P.Indicate(s_)), P.Sequential(P.Wait(2), P.FadeOut(c))),
                        P.ReplacementTransform(s_, t))
    SL.run(SL.SceneList().add(m, E), SL.from_timeline(tree))


FRAME = 705_600_000 // 30


def test_a_parallel_of_constant_lengths_is_ordered_by_its_ends():
    """Given the scene's frame, a Parallel whose lengths are all constants of whole
    frames and that holds no anchor is played in the order of its times (ties in
    authored order), as Manim's one play cleans up: the shared case builds, as the
    branches' times order it. A length that is not whole frames orders only what its
    window of frames cannot reach; an anchor leaves the Parallel to the solve."""
    scene, (lead, branches, rt), (E, s_, b, t) = _shared(False)
    tree = SL.from_timeline(P.Sequential(*lead, P.Parallel(*branches), rt), FRAME)
    assert tree.children[1].timed
    results = SL.run(scene, tree)
    assert results[-1].writes[0].owner is None and results[-1].members(E) == (s_, b)
    # `FadeOut(c)` ends at 2 s, as `FadeIn(m)` begins: a tie, in authored order, so the
    # same branches written the other way round play `FadeIn(m)` first
    scene, (lead, branches, rt), (E, s_, b, t) = _shared(False)
    results = SL.run(scene, SL.from_timeline(P.Sequential(*lead, P.Parallel(*branches[::-1]), rt), FRAME))
    assert results[-1].members(E) == (t, b)
    x, y = P.Indicate(P.Square(), run_time=1), P.Indicate(P.Circle(), run_time=1)
    tie = SL.from_timeline(P.Parallel(P.Sequential(P.Wait(1), x), P.Sequential(P.Wait(1), y)), FRAME)
    order = SL._Order(tie, 30)
    ex, ey = (next(e for e in order.events if e.kind == "end" and e.play.item is a) for a in (x, y))
    assert order.anc[ey.index] >> ex.index & 1  # one frame for certain: in authored order
    near = SL._Order(SL.from_timeline(P.Parallel(P.Sequential(P.Wait(1.01), x), P.Sequential(P.Wait(1), y)), FRAME), 30)
    ex, ey = (next(e for e in near.events if e.kind == "begin" and e.play.item is a) for a in (x, y))
    assert not (near.anc[ey.index] >> ex.index & 1 or near.anc[ex.index] >> ey.index & 1)  # 30.3 frames: 30 or 31
    anchored = P.Sequential(P.Wait(2), P.FadeIn(P.Dot()))
    anchored.items[1].at(0.5)
    assert not SL.from_timeline(P.Parallel(P.Sequential(P.Wait(1), P.FadeOut(P.Dot())), anchored), FRAME).timed


def test_a_parallel_before_a_pin_in_its_chain_is_left_to_the_solve():
    """The solve's first rank measures the wait before a pinned item from the content
    before it, taken down named children (timing.h), and buys a hold anywhere on that
    path to shorten it: in `Sequential(Parallel(Sequential(Parallel(A, B), C), D),
    X.at(5))` the build holds the inner Parallel to frame 120, so C plays 120-150 while D
    ends at 30, where windows that took the nested group's end as its last child's would
    put C's begin and D's end on frame 30 for certain. A group the compile writes with no
    children is such a wait too, and costs time once an enclosing group holds (a pin
    beside it). So a Parallel with an item after it in an enclosing Sequential whose tree
    carries `.at` or holds an empty `Sequential`, `Parallel` or `Succession` is not timed;
    nor, as a margin and not for a wait, one with `.until` there. One with a pin only beside
    it, or before it, and nothing empty after it, still is."""
    def shape(pin):
        a, b, c, d, x = (P.FadeIn(m()) for m in (P.Square, P.Circle, P.Dot, P.Star, P.Triangle))
        outer = P.Parallel(P.Sequential(P.Parallel(a, b), c), d)
        return outer, x, pin(outer, x)

    def after(outer, x):
        x.at(5.0)
        return P.Sequential(outer, x)

    def deep(outer, x):
        x.at(5.0)
        return P.Sequential(P.Sequential(outer, P.FadeIn(P.Dot())), P.Sequential(P.Parallel(x, P.FadeIn(P.Dot()))))

    def until(outer, x):
        x.until(5.0)
        return P.Sequential(outer, x)

    def before(outer, x):
        x.at(0.5)
        return P.Sequential(x, outer)

    def beside(outer, x):
        x.at(0.5)
        return P.Sequential(P.Parallel(outer, P.Sequential(x)), P.FadeIn(P.Dot()))

    def pars(tree):
        out, stack = [], [tree]
        while stack:
            n = stack.pop()
            if isinstance(n, SL.Par):
                out.append(n)
            stack.extend(getattr(n, "children", ()))
        return out

    def empty(kind):
        def make(outer, x):
            x.at(5.0)
            return P.Sequential(P.Parallel(outer, P.Sequential(x)), kind())
        make.__name__ = f"empty {kind().__class__.__name__}"
        return make

    def nested(outer, x):
        x.at(5.0)
        return P.Sequential(P.Parallel(outer, P.Sequential(x)), P.Sequential(P.Sequential(), P.FadeIn(P.Dot())))

    for pin in (after, deep, until, empty(P.Sequential), empty(P.Parallel), empty(P.Succession), nested):
        outer, x, root = shape(pin)
        assert not [n for n in pars(SL.from_timeline(root, FRAME)) if n.item is outer and n.timed], pin.__name__
    for pin in (before, beside):
        outer, x, root = shape(pin)
        assert [n for n in pars(SL.from_timeline(root, FRAME)) if n.item is outer and n.timed], pin.__name__


def test_the_build_ends_a_nested_group_with_its_members_before_a_pin(pld_ir):
    """The reader's shape built (`test_a_parallel_before_a_pin_in_its_chain_is_left_to_the_solve`):
    C begins as `Parallel(A, B)` ends, not just in time for X (`group_ends.py`). Before the
    solve is read the model proves no order there, and leaves that Parallel to the solve."""
    from palladion.timeline import Scene

    a, b, c, d, x = (P.FadeIn(m(), key=k) for m, k in
                     ((P.Square, "A"), (P.Circle, "B"), (P.Dot, "C"), (P.Star, "D"), (P.Triangle, "X")))
    x.at(5.0)
    s = Scene(fps=30)
    s.timeline = P.Sequential(P.Parallel(P.Sequential(P.Parallel(a, b), c), d), x)
    built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr
    span = {lab: (b, e) for lab, b, e in pld_ir.spans()}
    assert (span["C"], span["D"], span["X"][0]) == ((30, 60), (0, 30), 150), span
    order = SL._Order(SL.from_timeline(s.timeline, s.core.frame), 30.0)
    assert not order.windows


def test_the_build_ends_a_nested_group_with_its_members_before_an_empty_group(pld_ir):
    """The reviewer's case: `Sequential(Parallel(outer, X.at(5)), Sequential())`. The pin
    holds the enclosing Parallel to X's end, frame 180; the trailing empty group's wait,
    measured down the named children to C, gains by holding `Parallel(A, B)`, which it may not:
    C plays 30-60. The model leaves `outer` to the solve."""
    from palladion.timeline import Scene

    a, b, c, d, x = (P.FadeIn(m(), key=k) for m, k in
                     ((P.Square, "A"), (P.Circle, "B"), (P.Dot, "C"), (P.Star, "D"), (P.Triangle, "X")))
    x.at(5.0)
    outer = P.Parallel(P.Sequential(P.Parallel(a, b), c), d)
    s = Scene(fps=30)
    s.timeline = P.Sequential(P.Parallel(outer, P.Sequential(x)), P.Sequential())
    built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr
    span = {lab: (b, e) for lab, b, e in pld_ir.spans()}
    assert (span["C"], span["D"]) == ((30, 60), (0, 30)), span
    tree = SL.from_timeline(s.timeline, s.core.frame)
    stack, timed = [tree], []
    while stack:
        n = stack.pop()
        if isinstance(n, SL.Par):
            timed += [n.item] if n.timed else []
        stack.extend(getattr(n, "children", ()))
    assert outer not in timed


def test_the_model_reads_members_and_never_changes_them():
    scene, g, p, r, t, u = _owned()
    SL.run(scene, SL.from_timeline(P.ReplacementTransform(p, t)))
    assert list(g.submobjects) == [p, r]
    assert list(scene.submobjects(g)) == [t, r]


def test_cost_on_a_few_hundred_plays():
    """The model runs at every build: a few hundred plays (the record's timelines, one
    after another on one scene) in well under a second."""
    replays = [Replay(CASES[n]) for n in GENERATED]
    t0 = time.perf_counter()
    plays = 0
    for rp in replays:
        for step, arg in rp.case["steps"]:
            if step == "play":
                try:
                    SL.run(rp.scene, SL.Play(*(rp.build(a) for a in arg)))
                except SL.ManimRaises:
                    break
                plays += 1
            elif step == "add":
                rp.scene.add(*(rp.objs[x] for x in arg))
    elapsed = time.perf_counter() - t0
    print(f"\n{plays} plays in {elapsed * 1000:.1f} ms ({elapsed / plays * 1e6:.0f} us a play)")
    assert elapsed < 5.0


def test_the_scenes_replace_searches_each_entry_in_full_before_the_next() -> None:
    """Manim's `Scene.replace` (pinned 0.20.1): with `A = VGroup(B)`, `B = VGroup(p)`,
    `C = VGroup(p)` and `add(A, C)`, `replace(p, t)` writes into `B`, the first entry
    searched to its depth, not into `C`, the nearer layer. It also takes an existing
    `t` out of each list it visits."""
    from palladion.geometry import Circle, Square, Triangle
    from palladion.mobject import VGroup
    from palladion.timeline import Scene

    p, t = Square(), Triangle()
    b = VGroup(p)
    a, c = VGroup(b), VGroup(p)
    s = Scene(fps=30)
    s.add(a, c)
    s.replace(p, t)
    assert b._submobjects == [t] and c._submobjects == [p]

    q, u = Circle(), Triangle()
    g = VGroup(q, u)
    s2 = Scene(fps=30)
    s2.add(g, u)
    s2.replace(q, u)  # `u` leaves the scene's list and g's members, then takes q's slot
    assert g._submobjects == [u] and list(s2._handles) == [g]


def test_the_public_seam_is_the_model_s_own_functions() -> None:
    """V5's call producer holds these names, not the module's privates: each is the model's
    own function, so a change to the model changes what the seam does, and a rename of a
    private cannot break the producer silently."""
    from palladion.timeline import listpresence as LP
    from palladion.timeline import scenelist as SLm

    assert SLm.Event is SLm._Event
    assert {"Event", "is_scene_add", "is_scene_remove"} <= set(SLm.__all__) and LP.initial_lists.__doc__
    assert SLm.is_scene_add(object()) is False and SLm.is_scene_remove(object(), True) is False


def test_start_run_is_the_state_run_sets_before_its_first_event() -> None:
    """V5's producer starts the lists with `start_run(timeline, guard=True)` and then applies
    events itself: `run` sets its start state through the same method, with the guard it was
    given, so the producer's start is the compile's guarded start by construction."""
    from palladion.timeline import scenelist as SLm

    calls = []
    real = SLm.SceneList.start_run

    def spy(self, timeline, *, guard=False, marks=None):
        calls.append((timeline, guard, marks))
        return real(self, timeline, guard=guard, marks=marks)

    scene = SLm.SceneList()
    try:
        SLm.SceneList.start_run = spy
        assert SLm.run(scene, None, guard=True) == []
    finally:
        SLm.SceneList.start_run = real
    assert calls == [(None, True, None)]
    assert scene._guarded is True and scene._open == set() and scene._fg_start == [] and scene._marks is None
    fresh = SLm.SceneList()
    fresh.start_run(None, guard=True, marks={})
    assert (fresh._guarded, fresh._open, fresh._pads, fresh._reversed, fresh._fg_start, fresh._marks) == \
        (True, set(), {}, {}, [], {})


def _split_world(which):
    """A root `Sequential` whose first child is a `Parallel` of two lengths, which the model's
    tree splits into two plays sharing one begin (`_CoBegin`), then a play of the group."""
    p, r, t, u = P.Square(), P.Circle(), P.Triangle(), P.Star()
    g = P.VGroup(p, r)
    scene = SL.SceneList().add(g, u)
    first = P.ReplacementTransform(p, t, run_time=1) if which == "replace" else \
        P.TransformMatchingShapes(p, t, run_time=1)
    longer, after = P.FadeOut(u, run_time=2), P.FadeOut(g)  # `u` apart from g: the order is the tree's
    tree = SL.from_timeline(P.Sequential(P.Parallel(first, longer), after), scene_adds=True)
    names = {id(g): "g", id(p): "p", id(r): "r", id(t): "t", id(u): "u", id(first): "first",
             id(longer): "longer", id(after): "after"}
    return scene, tree, names


def _outcome(scene, names, marks, drive):
    """What a run of the lists leaves, by name: each list, each write, the marks and each
    write's event; or the raise."""
    def n(x):
        return names.get(id(x), type(x).__name__)
    try:
        drive()
    except (SL.ManimRaises, SL.Unmodelled) as e:
        return ("raised", type(e).__name__, str(e))
    return ([n(m) for m in scene.mobjects], [n(m) for m in scene.foreground_mobjects],
            [(n(w.owner), w.list_name, w.index, n(w.source), n(w.target)) for w in scene.writes],
            {(names.get(k[0], "?"), k[1]): v for k, v in marks.items()}, list(scene.write_events))


@pytest.mark.parametrize("which", ["replace", "matching"])
def test_a_producer_driving_the_seam_event_by_event_leaves_what_run_leaves(which) -> None:
    """V5's producer stands in for `run`: `start_run`, then `apply_event` for each event of the
    run's order. On a `Parallel` split by its ends into two plays with one begin, the begin is
    made once across the run (the run's plans are the lists' own, not one play's), and each
    event's index is the one `run` gives it, which a replacement's marks and its write record.
    Guarded, so a `TransformMatchingShapes` bound twice would refuse its own source as padded."""
    scene, tree, names = _split_world(which)
    order = SL._Order(tree, 60)
    assert any(getattr(ev.play, "co", None) is not None for ev in order.events if ev.kind == "begin")
    marks: dict = {}
    want = _outcome(scene, names, marks, lambda: SL.run(scene, tree, guard=True, marks=marks))

    scene, tree, names = _split_world(which)
    marks = {}

    def produce():
        scene.start_run(tree, guard=True, marks=marks)
        for ev in SL._Order(tree, 60).events:
            scene.apply_event(ev, 60)
    got = _outcome(scene, names, marks, produce)
    assert want[0] != "raised", want  # neither case refuses: equal raises would hide a twice-bound begin
    assert got == want
    if which == "replace":  # the replacement wrote, and marked, at events past the first
        assert want[2] and want[4] and min(want[4]) > 0 and ("first", "start") in want[3]
