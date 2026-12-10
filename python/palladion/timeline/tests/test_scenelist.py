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
from palladion.timeline import scenelist as SL

RECORD = json.loads((Path(__file__).parent / "scenelist_gen" / "scenelist.json").read_text())
CASES = {c["name"]: c for c in RECORD["cases"]}
ROWS = [n for n in CASES if n.startswith("row")]
GENERATED = [n for n in CASES if n.startswith("gen")]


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
        for n, members in case["groups"]:
            self._name(n, P.VGroup(*(self.objs[x] for x in members)))
            self.recorded.append(n)
        self.scene = SL.SceneList()

    def _name(self, n: str, obj) -> None:
        self.objs[n] = obj
        self.names[id(obj)] = n

    def build(self, a: dict):
        kind, label = a["a"], a["label"]
        if kind in ("AnimationGroup", "LaggedStart", "Succession"):
            anim = getattr(SL, kind)(*(self.build(x) for x in a["anims"]), label=label)
            self._name(label, anim.group)
            self.recorded.append(label)
            return anim
        if kind == "Wait":
            anim = SL.Wait(label=label)
            self._name(label, anim.mobject)
            return anim
        if kind in ("FadeIn", "FadeOut"):
            ms = a["m"] if isinstance(a["m"], list) else [a["m"]]
            anim = getattr(SL, kind)(*(self.objs[x] for x in ms), label=label)
            if len(ms) > 1:
                self._name(label, anim.mobject)
                self.recorded.append(label)
            return anim
        if kind == "Indicate":
            return SL.Indicate(self.objs[a["m"]], label=label)
        if kind == "TransformMatchingShapes":
            keys = a["keys"]
            anim = SL.TransformMatchingShapes(self.objs[a["m"]], self.objs[a["t"]], label=label,
                                              key=lambda q: keys[self.names[id(q)]])
            for m in (anim.group, anim.ts, anim.fs, anim.fade_target_copy):
                self._name(m.label, m)
            self.matching.append(anim)
            return anim
        anim = getattr(SL, kind)(self.objs[a["m"]], self.objs[a["t"]], label=label)
        if a.get("replace") is False:
            anim.replace_mobject_with_target_in_scene = False
        if kind in ("FadeTransform", "FadeTransformPieces"):
            self._name(label, anim.mobject)
            self._name(label + "'", anim.mobject.members[1])
            self.recorded.append(label)
        return anim

    def state(self) -> dict:
        for anim in self.matching:
            for sg in anim._shape_groups:
                self.names[id(sg)] = sg.label
        n = lambda xs: [self.names.get(id(x), repr(x)) for x in xs]  # noqa: E731
        return {"mobjects": n(self.scene.mobjects), "foreground": n(self.scene.foreground_mobjects),
                "members": {g: n(self.scene.submobjects(self.objs[g])) for g in self.recorded}}

    def run(self) -> int:
        """Replays the case, comparing after every play; returns the number of plays."""
        after = iter(self.case["after"])
        plays = 0
        for step, arg in self.case["steps"]:
            if step == "add":
                self.scene.add(*(self.objs[x] for x in arg))
            elif step == "add_foreground":
                self.scene.add_foreground_mobjects(*(self.objs[x] for x in arg))
            elif step == "remove":
                self.scene.remove(*(self.objs[x] for x in arg))
            else:
                want = next(after)
                plays += 1
                play = SL.Play(*(self.build(a) for a in arg))
                if "raises" in want:
                    with pytest.raises(SL.ManimRaises, match=want["raises"]):
                        SL.run(self.scene, play)
                    return plays
                [res] = SL.run(self.scene, play)
                got = self.state()
                assert got == want, f"{self.case['name']}, play {plays}: {arg}"
                assert [id(x) for x in res.mobjects] == [id(x) for x in self.scene.mobjects]
        return plays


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
    assert "Parallel at" in msg and "Sequential" in msg
    scene, g, p, r, t, u = _owned()
    results = SL.run(scene, SL.from_timeline(P.Sequential(P.ReplacementTransform(p, t), P.FadeOut(g))))
    assert results[-1].mobjects == ()


def test_edits_the_solve_orders_that_commute_build():
    """Branches that reach different handles, or whose orders write the same, build; the
    list order the canonical order gives is reported."""
    scene, g, p, r, t, u = _owned()
    q, s = P.Dot(), P.Square()
    h = P.VGroup(q)
    scene.add(h)
    tree = P.Parallel(P.Sequential(P.Wait(1), P.ReplacementTransform(p, t)),
                      P.Sequential(P.Wait(2), P.ReplacementTransform(q, s)),
                      P.Sequential(P.Wait(0.5), P.Indicate(r)))
    results = SL.run(scene, SL.from_timeline(tree))
    assert results[-1].members(g) == (t, r) and results[-1].members(h) == (s,)


# The observable two orders are compared on (the module's docstring): where every
# replacement writes and what every owner holds; the list's order only through a later
# replacement's search. (a) and (b) are the two sides of it.
def test_a_two_orders_that_differ_in_list_order_alone_build(monkeypatch):
    """(a) The two branches put `a` and `b` on the scene in either order; nothing later
    reads that order (the group the next play adds takes both off the top level, so the
    replacement finds `a` in one place). The scene builds, and the pair was compared."""
    a, b, t = P.Square(), P.Circle(), P.Triangle()
    group = P.AnimationGroup(P.Indicate(a), P.Indicate(b))
    tree = P.Sequential(P.Parallel(P.Sequential(P.Wait(1), P.FadeIn(a)), P.Sequential(P.Wait(2), P.FadeIn(b))),
                        group, P.ReplacementTransform(a, t))
    compared = []
    real = SL._differ_from
    monkeypatch.setattr(SL, "_differ_from", lambda *args, **kw: compared.append(1) or real(*args, **kw))
    results = SL.run(SL.SceneList(), SL.from_timeline(tree))
    assert compared
    [w] = results[-1].writes
    assert isinstance(w.owner, SL.Made) and w.owner.animation.item is group and (w.source, w.target) == (a, t)


def test_b_two_orders_whose_later_replacement_lands_elsewhere_are_refused_and_the_remedy_builds():
    """(b) `p` sits in `g` and in `h`. Whichever of them the branches bring on second
    breaks the first apart, so the later replacement writes into `h` in one order and into
    `g` in the other. Refused, naming both edits and the Sequential that would order them;
    that Sequential, written as the message words it, builds and writes into `h`."""
    p, r, q, t = P.Square(), P.Circle(), P.Dot(), P.Triangle()
    g, h = P.VGroup(p, r), P.VGroup(p, q)
    fade_g, fade_h = P.FadeIn(g), P.FadeIn(h)
    first, second = P.Sequential(P.Wait(1), fade_g), P.Sequential(P.Wait(2), fade_h)
    tree = P.Sequential(P.Parallel(first, second), P.ReplacementTransform(p, t))
    with pytest.raises(SL.OrderRefused, match="where a replacement writes its target") as e:
        SL.run(SL.SceneList(), SL.from_timeline(tree))
    msg = str(e.value)
    assert f"FadeIn at {fade_g.site[0]}:{fade_g.site[1]}" in msg and f"FadeIn at {fade_h.site[0]}:{fade_h.site[1]}" in msg
    remedy = (f"Sequential(Sequential at {first.site[0]}:{first.site[1]}, "
              f"Sequential at {second.site[0]}:{second.site[1]})")
    assert remedy in msg
    rt = P.ReplacementTransform(p, t)
    results = SL.run(SL.SceneList(), SL.from_timeline(P.Sequential(P.Sequential(first, second), rt)))
    [w] = results[-1].writes
    assert (w.owner, w.index, w.source, w.target) == (h, 0, p, t)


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
