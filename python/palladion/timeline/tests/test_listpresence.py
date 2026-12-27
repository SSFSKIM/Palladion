"""The replay of Manim's scene list that `Compiler.on_lists` answers from (`listpresence`): what
it plays, and where it stops by name rather than answer; and the places presence gives a
member that replaces late and a fade's copies.
"""

from __future__ import annotations

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.ir.schema_fb import NodeKind
from palladion.timeline import listpresence as LP
from palladion.timeline import presence

from . import listdiff as LD


def test_a_member_replacing_later_in_a_succession_leaves_its_source_drawn_until_it_starts(pld_ir) -> None:
    """`Succession(FadeOut(b), ReplacementTransform(a, t))`: `a` is drawn until the
    replacement starts, a second in, not taken off for its morph from the Succession's start."""
    s = TL.Scene(fps=30)
    a, b, t = P.Square(), P.Circle(), P.Triangle()
    s.add(a, b)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, run_time=1), P.ReplacementTransform(a, t, run_time=1)))
    assert _stop_of(s) is None
    pld_ir.build(s)
    assert len(pld_ir.entities(15)) == 2  # a, and b fading


def test_a_class_written_outside_the_sdk_is_a_stop_whatever_it_overrides() -> None:
    """An author's subclass of an SDK class may override what the model reads by name
    (a replacement's `_replaced`, `_arriving`, `_families`): it is no row of the table."""

    class Swap(P.ReplacementTransform):
        pass

    s = TL.Scene(fps=30)
    a, t = P.Square(), P.Triangle()
    s.add(a)
    s.timeline = TL.Sequential(Swap(a, t))
    assert (_stop_of(s) or "").startswith("Swap is not a class the model plays")


def test_an_sdk_class_no_recorded_case_plays_is_a_stop() -> None:
    """`Homotopy` is the SDK's counterpart of Manim's, and no recorded case plays it: a
    reading of its begin and clean-up is no way onto the table."""
    s = TL.Scene(fps=30)
    a = P.Square()
    s.add(a)
    s.timeline = TL.Sequential(P.Homotopy(lambda x, y, z, t: (x, y, z), a))
    assert (_stop_of(s) or "").startswith("Homotopy is not a class the model plays")


def test_a_class_on_the_table_played_as_another_model_class_is_a_stop() -> None:
    """The recorded cases play `Unwrite` reversed only (Manim's `ReversedWrite`); an
    `Unwrite` the model would play as its base Animation is a play no recorded case covers."""
    s = TL.Scene(fps=30)
    a = P.Square()
    s.add(a)
    s.timeline = TL.Sequential(P.Unwrite(a, reverse=False))
    assert (_stop_of(s) or "").startswith("Unwrite is played here as the model's Animation")


def test_every_class_on_the_table_is_played_by_a_recorded_case_with_manims_lists(tmp_path, remove_class) -> None:
    """The table's admission: for each row, a recorded case of the differential against
    the pinned release (the scene-list, owners, lagged, padding, ported and rows records) whose
    SDK script plays that exact class, played as the row's model class, and whose
    compile's model leaves Manim's lists and members after every play
    (`test_owners._compiled_as_in_manim`). A row of several model classes (one per form)
    needs a case for each: the model class an item is played as is the one the model's
    verdicts' plays give it in its place in the tree (`from_timeline`'s, with `scene_adds`:
    `SL.SceneAdd`, `SL.SceneRemove` there), and no other. V5's `Remove` is a row only where it
    imports: here it, or the tests' stand-in in its place (`remove_standin`)."""
    from palladion.timeline import scenelist as SL

    from . import test_owners as TO
    from .test_scenelist import RECORD

    left = {(cls, model) for cls, row in LP.table().items() for model in (row if isinstance(row, tuple) else (row,))}
    records = [(RECORD["cases"], 30), (TO.MANIM["cases"], 30), (TO.LAGGED["cases"], 30), (TO.PADDING["cases"], 30),
               (TO.PORTED["cases"], 60), (TO.ROWS["cases"], 30)]
    for cases, fps in records:
        for case in cases:
            if not left:
                break
            if not TO._writable(case):
                continue
            path = tmp_path / f"{case['name']}.py"
            path.write_text(TO.Script(case, fps).source()[0])
            import runpy

            try:
                s = runpy.run_path(str(path))["s"]
                plays = SL.from_timeline(s.timeline, s.core.frame, scene_adds=True)
            except Exception:  # noqa: BLE001 - a script the SDK does not write is no case
                continue
            played_as = set()  # each form of a row by the verdicts' plays alone, as the case plays it
            stack = [plays] if plays is not None else []
            while stack:
                node = stack.pop()
                if isinstance(node, SL.Play):
                    played_as |= {(type(a.item), type(a)) for a in SL._all_animations(node.animations)}
                else:
                    stack.extend(node.children)
            rows = left & played_as
            if not rows:
                continue
            try:
                TO._compiled_as_in_manim(case, tmp_path, fps)
            except Exception:  # noqa: BLE001 - lists not Manim's, or not one play per Manim play
                continue
            left -= rows
    assert left == set(), f"rows no recorded case plays with Manim's lists: {sorted(f'{c.__name__} as {m.__name__}' for c, m in left)}"


def test_an_add_of_no_length_beside_a_longer_animation_begins_with_it(tmp_path, windows_route) -> None:
    """`rows.json`'s `zero`: Manim plays an `Add` at its default run time of 0 beside a
    longer animation as one play, whose adds come before the `Add`'s set-up; the SDK's
    `Parallel` makes the `Add` a play of its own beside the other's (their ends differ). The
    model begins the two as Manim's one play (`scenelist._CoBegin`: its two phases over the
    animations in authored order), so it decides each case (the two begins are one edit, and
    the `Add`'s end edits nothing). Exercise the full recorded scripts separately
    against the recorded lists."""
    import runpy

    from . import test_owners as TO
    from .test_scenelist import Replay

    for case in TO.ROWS["zero"]:
        Replay(case).run(guard=True)
    TO._compiled_as_in_manim(next(c for c in TO.ROWS["zero"] if c["name"] == "zero_beside_indicate"), tmp_path)
    stops = {}
    for case in TO.ROWS["zero"]:
        path = tmp_path / f"{case['name']}.py"
        # Isolate the co-begin from the later replacement and selection:
        # the latter no longer gets to reorder the fade's two subjects.
        prefix = {**case, "steps": case["steps"][:-2]}
        path.write_text(TO.Script(prefix).source()[0])
        stops[case["name"]] = _stop_of(runpy.run_path(str(path))["s"])
    assert len(stops) == 4 and not any(stops.values()), stops
    for case in TO.ROWS["zero"]:
        TO._compiled_as_in_manim(case, tmp_path)


def test_a_succession_holding_a_succession_is_a_stop() -> None:
    """The reader's case: the outer Succession's second member is a Succession whose own
    later member replaces `a`; Manim draws `a` until that member's set-up at frame 60. The
    arm's exact port of nested set-ups waits for a recorded case: a stop."""
    s = TL.Scene(fps=30)
    a, b, c, t = P.Square(), P.Circle(), P.Dot(), P.Triangle()
    s.add(a, b, c)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, run_time=1), P.Succession(
        P.FadeOut(c, run_time=1), P.ReplacementTransform(a, t, run_time=1))))
    assert (_stop_of(s) or "").startswith("a Succession holds a Succession")


def test_a_member_a_succession_sets_up_only_in_its_finish_leaves_its_source_drawn(pld_ir) -> None:
    """Members of 23 frames and 1 at 30 fps: `a` is drawn until the last member's one frame,
    not taken off from the Succession's start."""
    s = TL.Scene(fps=30)
    a, b, t = P.Square(), P.Circle(), P.Triangle()
    s.add(a, b)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, run_time=23 / 30), P.ReplacementTransform(a, t, run_time=1 / 30)))
    assert _stop_of(s) is None
    pld_ir.build(s)
    assert len(pld_ir.entities(15)) == 2  # a, and b fading


def test_the_owners_table_reads_an_items_own_introducer_and_remover() -> None:
    """The owners' table (AD14's replay, on every compile holding a replacement) reads an item's
    own `introducer` and `remover`, not the classification `on_lists` reads, so a timeline
    Animation whose `removes()` names its subject is no remover there: a replacement into `g`
    beside a `Hide(g)` builds."""
    from .test_introducers import Hide

    s = TL.Scene(fps=30)
    p, q, t = P.Square(), P.Circle(), P.Triangle()
    g = P.VGroup(p, q)
    s.add(g)
    s.timeline = TL.Parallel(P.ReplacementTransform(p, t), Hide(g))
    s.to_wire()


def test_a_transform_the_sdk_draws_as_a_replacement_where_manims_keeps_its_source_is_a_stop() -> None:
    """The SDK's `ClockwiseTransform` is a `ReplacementTransform` along an arc (the target
    takes the source's place); Manim's is a `Transform`, which keeps the source wearing the
    target's shape. The model plays Manim's, so it does not reproduce what presence draws."""
    from palladion.morph.kin import ClockwiseTransform

    s = TL.Scene(fps=30)
    a, t = P.Square(), P.Triangle()
    s.add(a)
    s.timeline = TL.Sequential(ClockwiseTransform(a, t))
    assert (_stop_of(s) or "").startswith("ClockwiseTransform replaces its source where Manim's keeps it")


# -- stops --------------------------------------------------------------------------------
def _stop_of(scene) -> str | None:
    return _verdicts_of(scene).stop


class _Read(Exception):
    """The compile has reached the point the lists are read at, and need go no further."""


def _verdicts_of(scene, watch=None) -> LP.Verdicts:
    """The replay's verdicts on `scene`, read where `presence` reads them."""
    import palladion.timeline.presence as PR

    got = {}

    def presence(self):
        got["v"] = LP.verdicts(self, watch)
        raise _Read

    with pytest.MonkeyPatch.context() as mp:
        mp.setattr(PR.PresenceMixin, "presence", presence)
        with pytest.raises(_Read):
            scene.to_wire()
    return got["v"]


@pytest.mark.parametrize("timeline, stop", [
    (lambda x, y: TL.Sequential(P.FadeOut(x), TL.Parallel(TL.Parallel(P.Indicate(x), P.FadeIn(y)), TL.Wait(1))),
     "nested in a Parallel"),
    (lambda x, y: TL.Sequential(TL.Parallel(P.Indicate(x), TL.Sequential(P.FadeIn(y), TL.Wait(1)))),
     "nested in a Parallel"),
    (lambda x, y: TL.Parallel(TL.Sequential(P.FadeIn(y), P.FadeOut(x)), TL.Wait(2)), "nested in a Parallel"),
    (lambda x, y: TL.Sequential(TL.Parallel(P.FadeIn(y).at(1), P.Indicate(x, run_time=3))),
     "does not begin with them"),
    (lambda x, y: TL.Sequential(P.FadeOut(x, run_time=0.04), TL.Wait(1)), "authored duration is under one frame"),
    (lambda x, y: TL.Sequential(P.LaggedStart(P.FadeOut(x), P.FadeOut(y), lag_ratio=1.0)), "member intervals"),
])
def test_a_shape_the_replay_does_not_prove_is_a_stop(timeline, stop) -> None:
    s = TL.Scene(fps=10)
    x, y = P.Square(), P.Circle()
    s.add(x)
    s.timeline = timeline(x, y)
    assert stop in (_stop_of(s) or "")


def _own_introduces(self):
    return self.mobjects


def test_a_declaration_written_outside_the_sdk_is_a_stop(monkeypatch) -> None:
    """A class on the table whose declaration was written outside the SDK."""
    monkeypatch.setattr(P.FadeIn, "introduces", _own_introduces)
    s = TL.Scene(fps=30)
    a = P.Square()
    s.timeline = TL.Sequential(P.FadeIn(a, run_time=1))
    assert _stop_of(s) == "FadeIn declares its own introduces"


def test_an_add_of_no_length_between_plays_is_scene_add_and_of_a_group_a_stop(tmp_path) -> None:
    """`Scene.add` between plays, which the SDK writes as an `Add` of no length standing
    alone in a `Sequential`: the model's verdicts play it as `SL.SceneAdd` (Manim's
    `self.add`, which moves what is already on to the end), not as an `Add` play (which
    adds only what is absent); its rows are admitted by `rows.json`'s `between_*` cases.
    Its subject a plain `Group` (the SDK's `Add(a, b)`, or `Add(Group(a, b))`) is a stop:
    `rows.json`'s `several` case, whose replay leaves Manim's lists."""
    import runpy

    from palladion.timeline import scenelist as SL

    from . import test_owners as TO
    from .test_scenelist import Replay

    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.add(a, b)
    lone, timed = P.Add(a), P.Add(a, run_time=0.5)
    s.timeline = TL.Sequential(P.Indicate(b), lone, timed, TL.Parallel(P.Add(b), P.Indicate(a)))
    plays = SL.from_timeline(s.timeline, s.core.frame, scene_adds=True).children
    assert [type(a) for p in plays[1:3] for a in p.animations] == [SL.SceneAdd, SL.Add]
    assert [type(a) for p in SL.from_timeline(s.timeline, s.core.frame).children[1:3] for a in p.animations] == \
        [SL.Add, SL.Add]  # the owners' table on the default path, as the base had it
    [case] = TO.ROWS["several"]
    Replay(case).run(guard=True)
    path = tmp_path / f"{case['name']}.py"
    path.write_text(TO.Script(case).source()[0])
    assert (_stop_of(runpy.run_path(str(path))["s"]) or "").startswith(
        "the model stops: an Add of no length between plays adds a Group")


def test_an_add_of_no_length_between_plays_adds_its_subjects_as_given(tmp_path, monkeypatch) -> None:
    """Where the SDK's `Add` keeps its subjects as given (`_subjects_given`, the attribute
    agreed with V5, a tuple in the order written), the model plays `Scene.add` of each:
    `rows.json`'s `several` case (`self.add(p, u)`) compiles to Manim's lists, and an
    `Add` of one group still adds the group."""
    from palladion.animation.add import Add
    from palladion.timeline import scenelist as SL

    from . import test_owners as TO

    real = Add.__init__

    def keeping(self, *mobjects, **kwargs):
        real(self, *mobjects, **kwargs)
        self._subjects_given = tuple(mobjects)

    monkeypatch.setattr(Add, "__init__", keeping)
    [case] = TO.ROWS["several"]
    assert TO._compiled_as_in_manim(case, tmp_path) == len(case["after"])
    a, b = P.Square(), P.Circle()
    g = P.Group(a, b)
    sl = SL.SceneList([a])
    SL.SceneAdd(g, item=Add(g))._setup_scene(sl)
    assert [id(x) for x in sl.mobjects] == [id(g)]  # `self.add(group)`: `a` taken out of the lists, the group appended


def _remove_scene(Remove, given=None):
    """`g(a, b)` listed, a play, then `Remove(a)` between plays (`given` replacing the
    subjects it keeps as given), a play."""
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    g = P.VGroup(a, b)
    s.add(g)
    rm = Remove(a)
    if given is not None:
        rm._subjects_given = given
    s.timeline = TL.Sequential(P.Indicate(g), rm, P.Indicate(b))
    return s, g, a, b, rm


def test_a_remove_between_plays_is_scene_remove(monkeypatch, remove_class) -> None:
    """V5's `Remove` between plays is Manim's `Scene.remove` (`SL.SceneRemove`): with
    `g(a, b)` listed, `Remove(a)` splits `g` and leaves `b` on the lists; `on_lists` reads
    `g` and `a` off at the Remove's begin and `b` on throughout (V5's joint test's read)."""
    from palladion.timeline import scenelist as SL

    from .test_on_lists import Edge, _lists

    s, g, a, b, rm = _remove_scene(remove_class)
    plays = SL.from_timeline(s.timeline, s.core.frame, scene_adds=True).children
    assert type(plays[1].animations[0]) is SL.SceneRemove
    assert _stop_of(s) is None
    s, g, a, b, rm = _remove_scene(remove_class)
    on_g, on_a, on_b = _lists(monkeypatch, s, g, a, b)
    assert on_g.stop is None and [sp.off for sp in on_g.spans] == [Edge(rm, rm, "begin")]
    assert [sp.off for sp in on_a.spans] == [Edge(rm, rm, "begin")]
    assert [sp.off for sp in on_b.spans] == [None]


def test_a_remove_anchored_or_off_the_root_sequential_is_a_stop(remove_class) -> None:
    """The model takes V5's `Remove` as `Scene.remove` between plays only as an unanchored
    child of the root `Sequential` (its recorded cases' place), on its own condition, not
    on the SDK's placement refusal: anchored, nested in a `Sequential`, or in a `Parallel`,
    the verdicts stop at it."""
    def scene(build):
        s = TL.Scene(fps=30)
        a, b = P.Square(), P.Circle()
        s.add(a, b)
        first = P.Indicate(b)
        rm = remove_class(a)
        s.timeline = build(first, rm, P.Indicate(b))
        return s

    remedy = "; put it between two children of the scene's root Sequential, with no anchor"
    for build, where in ((lambda f, rm, last: TL.Sequential(f, rm.at(f.end), last), "placed with `.at` or `.until`"),
                         (lambda f, rm, last: TL.Sequential(f, TL.Sequential(rm, last)),
                          "inside a Sequential that is not the scene's root Sequential"),
                         (lambda f, rm, last: TL.Sequential(f, TL.Parallel(rm, last)),
                          "inside a Parallel that is not the scene's root Sequential"),
                         (lambda f, rm, last: rm, "the whole timeline")):
        got = _stop_of(scene(build)) or ""
        assert got.startswith("the model stops: the Remove at ") and got.endswith(f" is {where}{remedy}"), got
    assert _stop_of(scene(lambda f, rm, last: TL.Sequential(f, rm, last))) is None


def test_a_remove_of_nothing_changes_nothing_and_one_without_its_subjects_is_a_stop(remove_class) -> None:
    """An empty record (V5 leaves a camera frame out of `_subjects_given`) is a `Scene.remove`
    of nothing; no record at all is a stop."""
    from palladion.timeline import scenelist as SL

    s, *_ = _remove_scene(remove_class, ())
    assert _stop_of(s) is None
    _, g, a, b, rm = _remove_scene(remove_class)
    lists = SL.SceneList([g])
    SL.SceneRemove(a, item=rm)._setup_scene(lists)
    assert lists.mobjects == [b]
    rm.__dict__.pop("_subjects_given")
    assert (LP._unported(rm) or "").startswith("Remove does not keep its subjects as given")
    with pytest.raises(SL.Unmodelled, match="does not keep its subjects as given"):
        SL.SceneRemove(a, item=rm)._setup_scene(SL.SceneList([g]))


class _Between(TL.Animation):
    """A call Manim makes between plays (as the SDK's `add_updater`): a class of the
    `palladion` package (this test package) that says so, of no length."""

    __module__ = "palladion.timeline.tests.test_listpresence"  # as the package names it, however pytest imports it
    _no_play = True

    def __init__(self):
        super().__init__(run_time=0)


def _edges_of(scene) -> list:
    """Each boundary the replay plays, in its order: the class of the item it sits on, and which."""
    seen: list = []
    v = _verdicts_of(scene, lambda edge, _lists: seen.append(edge))
    assert v.stop is None, v.stop
    return [(type(item).__name__, at) for item, at in seen[1:]]  # the first is the lists before the timeline


def test_a_call_between_plays_is_passed_over_with_no_stop_and_no_boundary() -> None:
    from palladion.timeline import scenelist as SL

    def scene(between: bool):
        s = TL.Scene(fps=30)
        a, b = P.Square(), P.Circle()
        s.add(a)
        s.timeline = TL.Sequential(P.FadeIn(b), *([_Between()] if between else []), P.FadeOut(a))
        return s

    assert _Between.__module__.startswith("palladion.") and SL._no_play(_Between())
    assert LP._unported(_Between()) is None and SL.from_timeline(TL.Sequential(_Between())) is None
    got, plain = _edges_of(scene(True)), _edges_of(scene(False))
    assert got == plain == [("FadeIn", "begin"), ("FadeIn", "end"), ("FadeOut", "begin"), ("FadeOut", "end")]


def test_a_class_outside_the_sdk_that_claims_no_play_is_played_as_a_native_class() -> None:
    """An author's class cannot claim to be no play (`scenelist._no_play` is the SDK's
    alone): Manim has no counterpart of it, so the model plays it as a native class, Manim's
    base `Animation` of its subject (here none: Manim's empty `Mobject`), a play of its own."""
    Outside = type("Outside", (_Between,), {"__module__": "authors"})
    s = TL.Scene(fps=30)
    a = P.Square()
    s.add(a)
    s.timeline = TL.Sequential(Outside(), P.FadeOut(a))
    from palladion.timeline import scenelist as SL

    assert not SL._no_play(Outside()) and LP._native(Outside())
    assert _edges_of(s)[:2] == [("Outside", "begin"), ("Outside", "end")]


def test_a_layout_call_is_a_stop() -> None:
    from palladion.layout import Flex

    a, x = P.Square(key="a"), P.Circle(key="x")
    anim = Flex(a, key="row").animate.add(x)
    assert "makes a layout call, which the model does not follow" in (LP._unported(anim) or "")


@pytest.mark.parametrize("name, stop", [("own0483", "the model stops: "), ("own0789", "two edits with no proven order")])
def test_where_manim_raises_or_two_edits_have_no_proven_order_the_model_stops(name, stop, request) -> None:
    if name == "own0789":  # the windows route's: the solve orders it (`test_solved_twins`)
        request.getfixturevalue("windows_route")
    v = _verdicts_of(LD.scene_of(LD.cases()[name]))
    assert v.stop is not None and v.stop.startswith(stop), v.stop


def test_edits_with_no_proven_order_are_a_stop_whatever_they_reach(beyond_proved, windows_route) -> None:
    """A native shape: a long Wait beside a Sequential of fades and an anchored Indicate of
    another shape. Nothing proves where the Indicate falls among the fades (an anchor makes
    the Parallel's times the solve's), and either order gives other lists (the Indicate's
    entry and the fades' adds take places at the end of the list in that order): a stop,
    though nothing one edits the other takes off."""
    s = TL.Scene(fps=30)
    a, b, c = P.Square(), P.Circle(), P.Dot()
    s.add(c)
    s.timeline = TL.Parallel(TL.Wait(3), TL.Sequential(P.FadeIn(a), P.FadeOut(b)), P.Indicate(c).at(1.5))
    s.add(b)
    assert (_stop_of(s) or "").startswith("two edits with no proven order")


def test_two_introductions_of_one_shape_with_no_proven_order_are_a_stop(beyond_proved, windows_route) -> None:
    """`FadeIn(a).at(5)` beside `FadeIn(a).at(1)`: authored order is no stand-in for time."""
    s = TL.Scene(fps=30)
    a = P.Square()
    s.timeline = TL.Parallel(P.FadeIn(a, run_time=0.5).at(5.0), P.FadeIn(a, run_time=0.5).at(1.0))
    assert (_stop_of(s) or "").startswith("two edits with no proven order")


def test_a_wait_needs_no_order_against_edits(beyond_proved) -> None:
    """A Wait edits no list, so its place among the edits beside it changes nothing."""
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.add(b)
    s.timeline = TL.Parallel(TL.Wait(3).at(0.5), TL.Sequential(P.FadeIn(a), P.FadeOut(b)))
    assert _stop_of(s) is None


def test_a_wait_beside_edits_is_an_edit_where_the_scene_has_a_foreground(beyond_proved, windows_route) -> None:
    """Manim's `Scene.add`, which a Wait's play runs on its empty mobject, takes the
    foreground families out and appends them again, splitting an entry whose family holds
    a foreground mobject: with `f` foreground and `g = VGroup(p, f)`, the Wait's add then
    `remove(g)` leaves `p` drawn, the other order does not (pinned Manim: ['p', 'Mobject',
    'f'] against ['Mobject', 'f']). Unproven against the FadeOut, it is a stop."""
    s = TL.Scene(fps=30)
    p, f = P.Square(), P.Circle()
    s.add_foreground_mobject(f)
    g = P.VGroup(p, f)
    s.add(g)
    s.timeline = TL.Parallel(TL.Wait(3).at(0.5), P.FadeOut(g))
    assert (_stop_of(s) or "").startswith("two edits with no proven order")


def test_on_a_frame_an_outer_parallel_proves_shared_an_end_comes_before_a_begin_or_the_model_stops(beyond_proved) -> None:
    """The one-frame case below with the FadeOut inside a Parallel of its own: the outer
    Parallel's windows put FadeIn(b)'s begin and FadeOut(b)'s end on one frame, though each
    sits in a timed Parallel of its own."""
    s = TL.Scene(fps=30)
    b = P.Circle()
    s.add(b)
    s.timeline = TL.Parallel(TL.Sequential(TL.Wait(1), P.FadeIn(b, run_time=1)),
                             TL.Parallel(P.FadeOut(b, run_time=1), TL.Wait(2)))
    assert (_stop_of(s) or "").startswith("on one frame the model takes a begin before an end")


@pytest.mark.parametrize("fade_out_first", [False, True])
def test_on_one_frame_an_end_comes_before_a_begin_or_the_model_stops(beyond_proved, fade_out_first) -> None:
    """`FadeOut(b)` ends on the frame `FadeIn(b)` begins, in two branches of a timed
    Parallel. Manim's plays give an instant's clean-ups before its set-ups (b taken off,
    then brought back on); the model's canonical order takes one frame's events in authored
    order, which puts the begin first where its branch comes first: a stop there, not a
    verdict with b off."""
    s = TL.Scene(fps=30)
    b = P.Circle()
    s.add(b)
    fade_in = TL.Sequential(TL.Wait(1), P.FadeIn(b, run_time=1))
    fade_out = P.FadeOut(b, run_time=1)
    s.timeline = TL.Parallel(*((fade_out, fade_in) if fade_out_first else (fade_in, fade_out)))
    stop = _stop_of(s)
    if fade_out_first:
        assert stop is None
    else:
        assert (stop or "").startswith("on one frame the model takes a begin before an end")


def test_an_alignment_with_a_play_open_beside_it_is_guarded_as_the_run_guards_it(beyond_proved, monkeypatch) -> None:
    """`ReplacementTransform(g, t)` aligns `g` with a copy of `t` of the same shape, so the
    exact alignment record marks nothing; but a `ReplacementTransform` of `g`'s member `p`,
    which writes into `g`'s members, runs in a branch open beside it, in a timed Parallel. The model does not follow what another
    play open beside an alignment does (`scenelist._guard`): `scenelist.run` keeps the held
    family's record for a play under a `Par` (`scene._open`), and the verdicts set their
    run up as `run` does, so the edit through `g` stops by name, not as a verdict. (The
    owners' table, whose run is `run`'s, refuses this compile first; it is set aside here
    so that the verdicts' own guard is what is asserted.)"""
    import palladion.timeline.owners as OW

    monkeypatch.setattr(OW, "refuse", lambda compiler: None)
    s = TL.Scene(fps=30)
    p, r, q = P.Square(), P.Circle(), P.Dot()
    g = P.Group(P.Group(p, r), q)
    t = P.Group(P.Group(P.Square(), P.Circle()), P.Dot())
    s.add(g)
    s.timeline = TL.Parallel(P.ReplacementTransform(g, t, run_time=1),
                             TL.Sequential(TL.Wait(0.5), P.ReplacementTransform(p, P.Triangle(), run_time=0.2)))
    v = _verdicts_of(s)
    assert (v.stop or "").startswith("the model stops:"), v.stop
    assert v.fact.startswith("an edit through a list Manim's alignment padded"), v.fact


def test_an_animate_beside_a_fade_in_a_parallel_of_fixed_lengths_is_ordered_by_its_windows() -> None:
    """`vertex_form`'s shape: a tracker's `.animate` of 1.3 s beside a `FadeIn` of 0.6 s in a
    plain `Parallel`. Every length is fixed and nothing is anchored, so the windows order the
    two plays' events (`.animate` is a window kind: a begin and an end, no set-ups between),
    and the model decides the scene rather than stopping on two edits with no proven order."""
    s = TL.Scene(fps=30)
    h, x = P.ValueTracker(0.0), P.Square()
    s.timeline = TL.Sequential(TL.Parallel(h.animate(run_time=1.3).set_value(2.0), P.FadeIn(x, run_time=0.6)))
    assert _stop_of(s) is None


class _Glow(TL.Animation):
    """A native class (no Manim counterpart) that brings its subject on, by its declaration."""

    def __init__(self, mobject, **kw):
        super().__init__(mobject, **kw)

    def introduces(self):
        return [self.mobject]


class _Spill(TL.Animation):
    """A native class that declares on what is not its subject."""

    def __init__(self, mobject, other, **kw):
        super().__init__(mobject, **kw)
        self.other = other

    def introduces(self):
        return [self.other]


def test_a_native_class_plays_as_manims_base_animation_by_its_declarations() -> None:
    """A class Manim has no counterpart of has no Manim run to record: the model plays it as
    Manim's base `Animation` with the flags its declarations give (`animation.manim_flags`),
    where they pass the base `Animation`'s checks. `_Glow` brings its subject on: decided,
    with the subject drawn after its play's begin. A class with a Manim counterpart off the
    table still stops (`Homotopy`), and a native one that declares more than its subject
    does (`_Spill`)."""
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.add(b)
    s.timeline = TL.Sequential(_Glow(a, run_time=1), P.FadeOut(b, run_time=1))
    v = _verdicts_of(s)
    assert v.stop is None, v.stop
    assert LP._unported(_Spill(P.Square(), P.Circle())) == "_Spill introduces what is not its subject"
    homotopy = P.Homotopy(lambda x, y, z, t: (x, y, z), P.Square())
    assert LP._unported(homotopy) == "Homotopy is not a class the model plays (no recorded case plays it)"


class _FromCopy(TL.Animation):
    """A native class whose group member is not its subject (Manim's `TransformFromCopy`
    animates its target, so a group holding it gathers the target)."""

    def __init__(self, source, target, **kw):
        super().__init__(source, **kw)
        self.target = target

    def _grouped_mobjects(self) -> list:
        return [self.target]


def test_a_native_class_whose_group_member_is_not_its_subject_is_a_stop() -> None:
    """The rows census's hand runs (class E): in `AnimationGroup(_FromCopy(a, b), t.animate)`
    Manim's group gathers `b` (what the member animates), where the model's base `Animation`
    of the subject would gather `a`, and the lists part ([b, a] against Manim's [a, b]). A
    native class whose `_grouped_mobjects` names other than its subject stops; one in a
    group that keeps the base's grouping (`_Glow`) is decided."""
    s = TL.Scene(fps=30)
    a, b, t = P.Square(), P.Circle(), P.Triangle()
    s.add(a, b, t)
    s.timeline = TL.Sequential(P.AnimationGroup(_FromCopy(a, b, run_time=1), t.animate(run_time=1).shift([1, 0, 0])))
    assert _verdicts_of(s).stop == ("_FromCopy groups other than its subject (`_grouped_mobjects`), which the model "
                                    "plays as Manim's base Animation does not")
    kept = TL.Scene(fps=30)
    a, b, t = P.Square(), P.Circle(), P.Triangle()
    kept.add(a, b, t)
    kept.timeline = TL.Sequential(P.AnimationGroup(_Glow(a, run_time=1), t.animate(run_time=1).shift([1, 0, 0])))
    assert _verdicts_of(kept).stop is None


class _Two(TL.Animation):
    """A native class of two subjects that brings both on, by its declaration."""

    def introduces(self):
        return list(self.mobjects)


def test_a_native_class_of_several_subjects_is_a_stop() -> None:
    """The model plays a native class as Manim's base `Animation` of one subject (`animation_of`:
    its `mobject`), which would put only the first of `_Two(a, b)`'s subjects on the lists
    where its declarations bring both on: a stop, by its text."""
    s = TL.Scene(fps=30)
    a, b, c = P.Square(), P.Circle(), P.Triangle()
    s.add(c)
    s.timeline = TL.Sequential(_Two(a, b, run_time=1), P.Indicate(c, run_time=1))
    assert _verdicts_of(s).stop == "_Two has subjects other than its one `mobject`, which the model plays as Manim's " \
                                   "base Animation of one does not"


class _Odd(TL.Animation):
    """A native class whose `mobject` is not its subject: built on one handle, it answers
    another as `mobject`, groups that one and introduces the first."""

    def __init__(self, mobject, other, **kw):
        super().__init__(mobject, **kw)
        self._other = other

    @property
    def mobject(self):
        return self._other

    @mobject.setter
    def mobject(self, value):
        pass

    def _grouped_mobjects(self) -> list:
        return [self._other]

    def introduces(self):
        return [self.mobjects[0]]


def test_a_native_class_whose_mobject_is_not_its_subject_is_a_stop() -> None:
    """The model plays `SL.Animation(mobject)`: a class whose `mobject` is not its one
    subject would draw the one and leave the declared other off. The rule is an identity
    (its subjects are exactly its one `mobject`), so it stops."""
    s = TL.Scene(fps=30)
    a, b, c = P.Square(), P.Circle(), P.Triangle()
    s.add(c)
    s.timeline = TL.Sequential(_Odd(a, b, run_time=1), P.Indicate(c, run_time=1))
    assert _verdicts_of(s).stop == "_Odd has subjects other than its one `mobject`, which the model plays as Manim's " \
                                   "base Animation of one does not"


def test_a_camera_move_and_a_hold_are_no_native_classes() -> None:
    """The rows read's scene: Manim moves one frame that persists, added to its lists by
    the first move alone, where a base `Animation` of a fresh empty `Mobject` would add
    one at every move and, with a foreground, split a listed group holding a foreground
    member. `FrameAnimation` is the SDK's and on no native list, so it stays a stop; so
    does `Hold`, with the text it had."""
    s = TL.Scene(fps=30)
    frame = s.camera.frame.animate.shift([1.0, 0.0, 0.0])
    assert type(frame).__name__ == "FrameAnimation" and not LP._native(frame)
    assert LP._unported(frame) == "FrameAnimation is not a class the model plays (no recorded case plays it)"
    assert LP._unported(TL.Hold()) == "Hold is not a class the model plays (no recorded case plays it)"


def test_the_sdks_native_classes_are_exactly_its_list() -> None:
    """The native rule leans on where a class is defined: of every `Animation` subclass the
    SDK's modules (not its tests) define, `_native` holds for exactly `NATIVE_SDK`, so an
    SDK class the coverage table files elsewhere is never decided on its declarations."""
    import importlib
    import pkgutil

    import palladion
    from palladion.timeline.animation import Animation

    found, failed = set(), []
    for mod in pkgutil.walk_packages(palladion.__path__, "palladion."):
        if ".tests" in mod.name or mod.name.endswith(".__main__"):
            continue
        try:
            m = importlib.import_module(mod.name)
        except Exception as e:  # noqa: BLE001 - named below
            failed.append(f"{mod.name}: {type(e).__name__}")
            continue
        # every `Animation` subclass a module holds, wherever its `__module__` says it was
        # defined: an SDK class that names another module is the one way past the rule
        found |= {c for c in vars(m).values() if isinstance(c, type) and issubclass(c, Animation)}
    assert not failed, failed
    assert {c for c in found if LP._native_class(c)} == set(LP.NATIVE_SDK()), \
        sorted(f"{c.__module__}.{c.__qualname__}" for c in found if LP._native_class(c))


# The 8 cases V10's 48-case check found reversed at f8bf543a1 (`stagec-f8bf-8.md`): each fade
# transform's target is a group, and the release draws its copy's members L'.0 ... L'.N in
# order, as trunk's tree does; (the play's frames after its first, where the copy shows).
FADE_GROUP_TARGETS = {"gen0110": (1, 30), "gen0210": (31, 60), "gen0258": (1, 30), "gen0452": (61, 90),
                      "gen0509": (61, 90), "gen0513": (31, 60), "own0116": (1, 30), "own0242": (1, 30)}


@pytest.mark.parametrize("name", list(FADE_GROUP_TARGETS))
def test_a_fade_copys_members_paint_in_the_targets_order(name) -> None:
    """Manim's FadeTransform plays Group(source, target.copy()), whose family draws the
    copy's members in the target's order. The default writer places each of a fade's copies
    above the same node, after the copies before it, so they keep that order: each copy top
    paints in the order the compile made them (the target's family order)."""
    from palladion.ir import schema_fb as fb

    from .wiremodel import Model

    case = LD.cases()[name]
    sc = LD.scene_of(case)
    m = Model(sc.to_wire())
    read = LD.Read(m, LD.solve(m, int(sc.frame_rate)))
    top = [i for i in range(m.comp.NodesLength()) if m.parents[i] == 0]
    copies = [i for i in top if m.keys[i] is None and m.types[i] not in ("Tracker", "Progress")]
    lo, hi = FADE_GROUP_TARGETS[name]
    for f in (lo, (lo + hi) // 2, hi - 1):
        shown = [i for i in copies if read.prop(i, fb.PropertyId.Visible, f)[0] > 0.5
                 and read.prop(i, fb.PropertyId.Opacity, f)[0] > 0]
        assert len(shown) >= 2, f"frame {f}"
        ranks = [read.prop(i, fb.PropertyId.PaintRank, f)[0] for i in shown]
        assert ranks == sorted(ranks), f"frame {f}: the copy's members paint out of the target's order"


def test_a_fade_copy_of_a_group_comes_in_over_its_source_in_its_members_order() -> None:
    """A fade of a foreground source into a group of three: the target takes the source's place, and comes in over
    it, its members in their order."""
    from palladion.ir import schema_fb as fb

    from .wiremodel import Model

    case = {"name": "fade-below-all", "leaves": {"x0": "Circle", "t2": "Square", "t3": "Star", "t4": "Triangle"},
            "groups": [["t1", ["t2", "t3", "t4"]]],
            "steps": [["add_foreground", ["x0"]], ["play", [{"a": "FadeTransform", "m": "x0", "t": "t1",
                                                              "label": "a1"}]]]}
    sc = LD.scene_of(case)
    m = Model(sc.to_wire())
    read = LD.Read(m, LD.solve(m, int(sc.frame_rate)))
    top = [i for i in range(m.comp.NodesLength()) if m.parents[i] == 0]
    for f in (1, 15, 29):
        shown = [i for i in top if read.prop(i, fb.PropertyId.Visible, f)[0] > 0.5
                 and read.prop(i, fb.PropertyId.Opacity, f)[0] > 0]
        order = sorted(shown, key=lambda i: (read.prop(i, fb.PropertyId.ZIndex, f)[0],
                                             read.prop(i, fb.PropertyId.PaintRank, f)[0]))
        copies = [i for i in order if m.keys[i] is None]
        assert len(copies) == 3, f"frame {f}"
        assert copies == sorted(copies), f"frame {f}: the copy's members paint out of the target's order"
        assert [m.keys[i] for i in order] == ["x0", None, None, None], f"frame {f}"


def test_every_kind_of_node_is_said_to_have_a_place_in_the_order_or_none() -> None:
    """What has none gets no `paint_rank` as it comes and goes. A kind the schema gains belongs in one of the three: it is
    drawn among its siblings, it is part of a drawing and never a child of the scene, or it is in `_NOT_PAINTED`."""
    drawn = {"Group", "Path2D", "Text", "Equation", "FlexContainer", "GridContainer", "Surface", "SubdivMesh", "VolumeField",
             "PointSplatCloud", "ImplicitExpr", "Sliced4D", "SpaceDescriptor", "Glyph", "Copies", "Density", "Footage", "Lines"}
    of_a_drawing = {"GradientStop", "StopList", "LinearGradient", "RadialGradient", "SoftPicture", "ImagePaint", "FieldPaint", "Form",
                    "FormLamp", "FormPaint", "FormLight", "RestMesh", "Edge", "EdgePlace"}
    kinds = {k for k in vars(NodeKind) if not k.startswith("_") and k != "NONE"}
    none = {k for k in kinds if getattr(NodeKind, k) in presence._NOT_PAINTED}
    assert not none & (drawn | of_a_drawing) and not drawn & of_a_drawing
    assert kinds == none | drawn | of_a_drawing, "a new kind: say here or in `presence._NOT_PAINTED` which it is"
