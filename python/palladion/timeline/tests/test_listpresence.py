"""Presence from the scene-list model (C3 AD17, design M), stage C: the model runs in every
compile and draws every scene it decides on the default path (the model's arm, `arms.MODEL`);
a scene with a stop is drawn by the tree's presence throughout. The tree's arm (`arms.TREE`)
draws every scene by the tree, as the default did before stage C.

Proofs, over the recorded cases the SDK can write (`listdiff.cases`):

- the default wire of every case is its wire on the model's arm;
- the tree's arm draws every case as the tree's presence alone does (`arms.TREE_ONLY`): the
  model's verdicts are computed there and draw nothing;
- a case with a stop anywhere is byte-equal on the default and with the model never run (the
  fallback is per scene, the tree's code unchanged: AD17 binding 2);
- every case the model decides draws the pinned Manim's record at every play boundary
  `listdiff` reads (with the engine, every case is built: the ones the model's arm cannot
  build are listed, `PROVISIONAL`).
"""

from __future__ import annotations

import re
import subprocess

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import listpresence as LP

from . import arms as A
from . import listdiff as LD

# Cases the model decides whose model-arm wire the engine rejects on the windows route, each with
# the properties the engine names and why (`test_each_provisional_case_is_rejected_as_listed`
# fails when one builds, so each stays listed only while its reason holds).
PROVISIONAL = {
    # (own0643, two rank steps of one node on a frame the tree does not prove apart, builds on the
    # windows route since C3 AD17 stage C's fix wave: a finished stand-in no longer holds a rank)
    # the tree refuses it (an Indicate and a FadeTransform move one Dot at once); the model's arm
    # brings both clips to the engine
    "own0680": (("scale", "translation"), "two absolute clips of one Dot at once"),
}


def _wire(case, arm):
    return LD.scene_of(case)._to_wire(arm)  # one line: a wire holds its caller's line in sites


def _verdicts(case) -> LP.Verdicts:
    import palladion.timeline.presence as PR

    got = {}
    real = PR.PresenceMixin.presence

    def presence(self):
        try:
            real(self)
        finally:
            got["v"] = getattr(self, "model_verdicts", None)

    PR.PresenceMixin.presence = presence
    try:
        LD.scene_of(case).to_wire()
    except DiagnosticError as e:  # the verdicts stand where the tree's presence refuses a later play by name
        if e.code != "PLAY_READD_UNKNOWN":
            raise
    finally:
        PR.PresenceMixin.presence = real
    return got["v"]


@pytest.fixture(scope="module")
def built():
    """Every case's wire on each arm (None where the SDK refuses it), and the model's verdicts."""
    return _built()


@pytest.fixture(scope="module")
def built_windows():
    """`built` on the windows route (the solver hidden: the model orders by the tree's windows)."""
    from palladion.timeline import solve

    with pytest.MonkeyPatch.context() as mp:
        mp.setattr(solve, "tool", lambda: None)
        return _built()


def _refused_or(case, arm):
    """The case's wire on `arm`, or "refused" where the tree's re-add refuses it by name."""
    try:
        return _wire(case, arm)
    except DiagnosticError as e:
        if e.code != "PLAY_READD_UNKNOWN":
            raise
        return "refused"


def _built() -> dict:
    out = {}
    for name, case in LD.cases().items():
        try:
            tree = _wire(case, LP.TREE_ONLY)
        except Exception:  # noqa: BLE001 (refused: on every arm, below)
            out[name] = None
            continue
        # where the model stops, the tree's presence refuses what it cannot follow (PLAY_READD_UNKNOWN):
        # each of the model's arms is read alone, that refusal its "refused" entry, the tree's arm draws it
        out[name] = (tree, _refused_or(case, None), _refused_or(case, A.MODEL), _verdicts(case),
                     _wire(case, A.TREE))
    return out


def test_the_default_wire_is_the_models_arms_wire_in_every_case(built) -> None:
    wires = [w for w in built.values() if w is not None]
    assert len(wires) >= 397  # 397 cases build under the clean-up refusal's structural rule (C3 V3; gen0429 left)
    assert [n for n, w in built.items() if w is not None and w[1] != w[2]] == []


def test_the_trees_arm_draws_every_case_as_the_tree_alone_does(built) -> None:
    assert [n for n, w in built.items() if w is not None and w[4] != w[0]] == []


def test_a_case_with_a_stop_is_drawn_by_the_tree_throughout(built) -> None:
    stopped = {n: w for n, w in built.items() if w is not None and w[3].stop is not None}
    assert len(stopped) >= 20
    # where the re-add pass adds a subject or puts a group's members on top (Manim's play adding what its
    # lists do not hold as itself), the wire is the tree's plus that: it reads Manim's lists no worse
    cases = LD.cases()
    differ = [n for n, w in stopped.items() if w[1] != "refused" and w[1] != w[0]]
    assert [n for n in differ if LD.reading(cases[n]) not in (None, LD.reading(cases[n], arm=LP.TREE_ONLY))] == []
    refused = [n for n, w in built.items() if w is not None and w[1] == "refused"]
    assert refused and all(built[n][3].stop is not None for n in refused), refused  # only where the model stops


def test_every_case_the_model_decides_draws_manims_record_at_every_boundary(built) -> None:
    decided = [n for n, w in built.items() if w is not None and w[3].stop is None]
    assert len(decided) >= 350
    cases = LD.cases()
    wrong = {n: got for n in decided if (got := LD.reading(cases[n], arm=A.MODEL)) is not None}
    assert wrong == {}


def test_every_case_the_model_decides_builds_and_draws_manims_record(built_windows, pld_ir) -> None:
    """On the windows route (its solved twin is `test_solved_twins`')."""
    built = built_windows
    tmp = pld_ir.tmp

    def build(wire: bytes) -> bool:
        (tmp / "case.wire").write_bytes(wire)
        return subprocess.run([pld_ir.exe, "build", str(tmp / "case.wire"), "-o", str(tmp / "case.pldn")],
                              capture_output=True).returncode == 0

    cases = LD.cases()

    def tree_rejected(n: str) -> bool:  # built on the tree's arm here, not read from a list the model's arm wrote
        return LD.reading(cases[n], build, A.TREE) == {"rejected": True}

    decided = [n for n, w in built.items() if w is not None and w[3].stop is None]
    wrong = {}
    for n in decided:
        got = LD.reading(cases[n], build, A.MODEL)
        if got is None or got == {"rejected": True} and (n in PROVISIONAL or tree_rejected(n)):
            continue  # Manim's record, or a case the engine rejects on the tree's arm too
        wrong[n] = got
    assert wrong == {}


def test_a_source_another_group_holds_is_drawn_by_the_model_as_manim_draws_it() -> None:
    """Row 9 (`p` in `g` and `h`, `ReplacementTransform(p, t)`, then `FadeOut(g)`): the tree
    takes `p` off at the end, Manim's list still draws it through `h`; the two arms' wires
    differ, so the wrong picture is the tree's, and the default draws the model's."""
    case = LD.cases()["row9"]
    assert LD.reading(case, arm=A.TREE) is not None and LD.reading(case) is None
    assert _wire(case, A.TREE) != _wire(case, None)


_CLEAN_UP = r"removes the (?:{name}) inside the {group} at \S+, and its clean-up restores it "


def _refused_at_clean_up(scene, name: str, group: str = "Succession"):
    """`scene` refused by `Compiler._check_clean_ups`; returns the message, which ends with
    exactly one period (nothing downstream of the refusal adds one)."""
    with pytest.raises(NotImplementedError, match=_CLEAN_UP.format(name=name, group=group)) as got:
        scene.to_wire()
    msg = str(got.value)
    assert msg.endswith((" choreography.", ").")) and not msg.endswith(".."), msg
    return msg


def _three(fps: int = 30):
    s = TL.Scene(fps=fps)
    a, b, c = P.Square(), P.Circle(), P.Dot()
    s.add(a, b, c)
    return s, a, b, c


def test_a_member_replacing_later_in_a_succession_leaves_its_source_drawn_until_it_starts(pld_ir) -> None:
    """`Succession(FadeOut(b), ReplacementTransform(a, t))`: Manim draws `a` until the
    replacement's own set-up, a second in; the model's arm takes `a` off for its morph only
    from there, not from the Succession's start (the census's "neither": the arm drew `a`
    nowhere the verdict and the tree both drew it)."""
    s = TL.Scene(fps=30)
    a, b, t = P.Square(), P.Circle(), P.Triangle()
    s.add(a, b)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, run_time=1), P.ReplacementTransform(a, t, run_time=1)))
    _refused_at_clean_up(s, "Circle")  # b's FadeOut ends before the play's clean-up (`_check_clean_ups`)
    # `a`'s presence does not depend on what plays `b`: an Indicate in the FadeOut's place
    s.timeline = TL.Sequential(P.Succession(P.Indicate(b, run_time=1), P.ReplacementTransform(a, t, run_time=1)))
    assert _stop_of(s) is None
    wire = pld_ir.tmp / "m.wire"
    wire.write_bytes(A.wire(s, A.MODEL))
    built = subprocess.run([pld_ir.exe, "build", str(wire), "-o", str(pld_ir.tmp / "scene.pldn")],
                           capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    assert len(pld_ir.entities(15)) == 2  # a, and b indicated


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


def test_an_add_of_no_length_beside_a_longer_animation_begins_with_it(tmp_path, monkeypatch, windows_route) -> None:
    """`rows.json`'s `zero`: Manim plays an `Add` at its default run time of 0 beside a
    longer animation as one play, whose adds come before the `Add`'s set-up; the SDK's
    `Parallel` makes the `Add` a play of its own beside the other's (their ends differ). The
    model begins the two as Manim's one play (`scenelist._CoBegin`: its two phases over the
    animations in authored order), so it decides each case, where it stopped at "two edits
    with no proven order" before C3 AD17 stage C's fix wave (the two begins are one edit, and
    the `Add`'s end edits nothing). `zero_beside_indicate` compiles to Manim's lists on the
    default path, and every case does with the owners' refusal, which the replacement after
    meets first, turned off."""
    import runpy

    import palladion.timeline.owners as owners

    from . import test_owners as TO
    from .test_scenelist import Replay

    for case in TO.ROWS["zero"]:
        Replay(case).run(guard=True)
    TO._compiled_as_in_manim(next(c for c in TO.ROWS["zero"] if c["name"] == "zero_beside_indicate"), tmp_path)
    monkeypatch.setattr(owners, "table", lambda compiler: owners.Owners())
    monkeypatch.setattr(owners, "refuse", lambda compiler: None)
    stops = {}
    for case in TO.ROWS["zero"]:
        path = tmp_path / f"{case['name']}.py"
        path.write_text(TO.Script(case).source()[0])
        stops[case["name"]] = _stop_of(runpy.run_path(str(path))["s"])
    assert len(stops) == 4 and not any(stops.values()), stops
    for case in TO.ROWS["zero"]:
        TO._compiled_as_in_manim(case, tmp_path)


def _shown(pld_ir, scene) -> list:
    """Per frame, the shapes drawn with paint that shows, as `(fill opacity, stroke opacity)`
    rounded to 2 places and sorted: what the pinned release's frame records give per frame."""
    from pathlib import Path

    from palladion.animation.tests import golden

    ev = golden.Evaluated(pld_ir.exe, scene, Path(pld_ir.tmp))
    by_id = {n["id"]: n for n in ev.nodes}
    out = []
    for at in ev.frames:
        got = []
        for n in ev.nodes:
            f, p, on = at[str(n["id"])], n["parent"], bool(at[str(n["id"])]["visible"])
            while on and p in by_id:
                on, p = bool(at[str(p)]["visible"]), by_id[p]["parent"]
            if not on or not f.get("geometry") or f["geometry"]["kind"] not in ("PathResource", "Path"):
                continue
            key = f"#{n['id']}"
            ev.ids.setdefault(key, str(n["id"]))
            s = ev.style(key, len(out))
            if s[3] > 1e-9 or (s[7] > 1e-9 and s[8] > 1e-9):
                got.append((round(float(s[3]), 2), round(float(s[7]), 2)))
        out.append(sorted(got))
    return out


def _runs(frames: list) -> list:
    out: list = []
    for f in frames:
        if out and out[-1][0] == len(f):
            out[-1][1] += 1
        else:
            out.append([len(f), 1])
    return out


def _nested(inner: str, first: str = "fade_out"):
    """own0060's shape, reduced (V5's shape A): `x0` never shown, then played inside a
    Succession that a Succession holds as its second member."""
    s = TL.Scene(fps=30)
    x0, x3, x1, t4 = P.Dot(), P.Triangle(), P.Dot(), P.Dot()
    s.add(x3)
    lead = P.FadeOut(x0, x3) if first == "fade_out" else P.Indicate(x0)
    last = P.FadeTransform(x0, t4) if inner == "fade_transform" else P.Indicate(x0)
    s.timeline = TL.Sequential(lead, P.Succession(P.FadeIn(x1), P.Succession(last)))
    return s


# What the pinned Manim CE 0.20.1 draws for these scenes (V5's shape A rows m1, m1i and n1,
# recorded on palladion-cpu): per frame, the shapes whose paint shows, as runs of
# `[count, frames]`, and at sampled frames their `(fill, stroke)` opacities.
_CE_NESTED = {
    ("indicate", "fade_out"): ([[2, 30], [1, 1], [2, 59]], {
        0: [(0.0, 1.0), (1.0, 1.0)], 15: [(0.0, 0.5), (0.5, 0.5)], 30: [(1.0, 1.0)],
        45: [(0.5, 0.5), (1.0, 1.0)], 60: [(1.0, 1.0), (1.0, 1.0)], 89: [(1.0, 1.0), (1.0, 1.0)]}),
    ("fade_transform", "fade_out"): ([[2, 31], [3, 29], [2, 1], [3, 29]], {
        0: [(0.0, 1.0), (1.0, 1.0)], 15: [(0.0, 0.5), (0.5, 0.5)], 60: [(1.0, 1.0), (1.0, 1.0)],
        75: [(0.5, 0.5), (0.5, 0.5), (1.0, 1.0)]}),
    ("fade_transform", "indicate"): ([[2, 30], [3, 1], [4, 29], [3, 1], [4, 29]], {
        0: [(0.0, 1.0), (1.0, 1.0)], 29: [(0.0, 1.0), (1.0, 1.0)], 60: [(0.0, 1.0), (1.0, 1.0), (1.0, 1.0)],
        75: [(0.0, 1.0), (0.5, 0.5), (0.5, 0.5), (1.0, 1.0)]}),
}


def test_a_succession_holding_a_succession_is_decided_by_the_model() -> None:
    """The model ports Manim's nested set-ups (`scenelist._frame_activations` steps each
    Succession's own clock), so a Succession holding a Succession is no stop: a stop drew the
    scene by the tree's presence, which never brings on a never-shown object that a FadeOut
    or an Indicate plays (V5's own0060, reduced)."""
    for inner in ("indicate", "fade_transform"):
        for first in ("fade_out", "indicate"):
            assert _stop_of(_nested(inner, first)) is None, (inner, first)


def test_a_nested_successions_later_member_takes_its_source_off_at_its_own_set_up(pld_ir) -> None:
    """The reader's case: the outer Succession's second member is a Succession whose own
    later member replaces `a`; Manim draws `a` until that member's set-up at frame 60, not
    from the inner Succession's set-up at frame 30 (V5's shape A row `reader`, the pinned
    release on palladion-cpu). The row's two FadeOuts end before the play's clean-up, which
    this build refuses (`_check_clean_ups`); `a`'s presence is the same with Indicates in
    their place, which this build draws."""
    s, a, b, c = _three()
    t = P.Triangle()
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, run_time=1), P.Succession(
        P.FadeOut(c, run_time=1), P.ReplacementTransform(a, t, run_time=1))))
    _refused_at_clean_up(s, "Circle")
    s.timeline = TL.Sequential(P.Succession(P.Indicate(b, run_time=1), P.Succession(
        P.Indicate(c, run_time=1), P.ReplacementTransform(a, t, run_time=1))))
    assert _stop_of(s) is None
    a.node.key = "a"  # found by key in the package
    drawn = _paint_order(pld_ir, s, {"a": "a"})
    assert all(drawn[k] == ["a"] for k in range(60)) and all(drawn[k] == [] for k in range(60, 90))


_MOVED = (r"To build: take {listed} out of the {group} at \S+ and play {it} of its own right after it, in the "
          r"order written, with no group above {them} \(drop a group left empty\)\. This changes the scene's "
          r"timing: {who} then plays on its own, not alongside its old siblings, so this form does not keep the "
          r"authored choreography\.\Z")


def _moved(msg: str, listed: str, group: str = "Succession") -> None:
    """`msg` names `listed` (a regex) as the removers to move, with the remedy's text, timing sentence and all."""
    one = " and " not in listed
    want = _MOVED.format(listed=listed, group=group, it="it as a play" if one else "each as a play",
                         them="it" if one else "them", who="the remover" if one else "each remover")
    assert re.search(want, msg), msg


def test_a_succession_members_remover_before_the_plays_clean_up_is_refused_with_a_remedy_that_builds(pld_ir) -> None:
    """Manim's FadeOut restores its object (`interpolate(0)`) in its `clean_up_from_scene`;
    a Succession's member is finished at its hand-off and cleaned up only when the play
    ends, so Manim writes that restore at frame 60 (the reader's row, and
    handoff_restore.out), where this build writes it at the FadeOut's end, frame 30: refused
    by name, citing the release's clean-up and where each writes the restore. The remedy plays
    the FadeOut as a play of its own after the Succession, and builds as worded."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b), P.Indicate(a)))
    msg = _refused_at_clean_up(s, "Circle")
    assert "(Manim CE's fading.py:190-192: " in msg
    assert ("This build writes that restore at FadeOut's own end; Manim CE writes it only at the Succession's "
            "clean-up, when the play ends. Between the two, the picture may differ. To build: ") in msg
    _moved(msg, r"FadeOut at \S+")
    s.timeline = TL.Sequential(P.Succession(P.Indicate(a)), P.FadeOut(b))
    assert pld_ir.build(s).returncode == 0


def test_the_remedy_moves_every_restoring_remover_and_keeps_the_rest(pld_ir) -> None:
    """The high read's I9 shape: `Succession(FadeOut(b), Indicate(b), FadeIn(b))`. The
    remedy moves the FadeOut alone (FadeIn restores nothing at its clean-up); the rest
    keeps its Succession, and the form builds."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b), P.Indicate(b), P.FadeIn(b)))
    _moved(_refused_at_clean_up(s, "Circle"), r"FadeOut at \S+")
    s.timeline = TL.Sequential(P.Succession(P.Indicate(b), P.FadeIn(b)), P.FadeOut(b))
    assert pld_ir.build(s).returncode == 0


@pytest.mark.parametrize("rate", [None, "0.6 t"])
def test_the_remedy_moves_every_restoring_remover_out_of_the_group(pld_ir, rate) -> None:
    """The focused read's I6, and the high read's rate that never reaches 1:
    `Succession(FadeOut(a), FadeOut(b), Wait(1))`. Each FadeOut plays as a play of its own
    after the Wait, in the order written, so no group above either can leave a gap; the
    form builds under either rate."""
    s, a, b, c = _three()
    kw = {} if rate is None else {"rate_func": lambda t: 0.6 * t}
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(a), P.FadeOut(b), TL.Wait(1), **kw))
    _moved(_refused_at_clean_up(s, "Square"), r"FadeOut at \S+ and FadeOut at \S+")
    s.timeline = TL.Sequential(P.Succession(TL.Wait(1), **kw), P.FadeOut(a), P.FadeOut(b))
    assert pld_ir.build(s).returncode == 0


def test_the_remedy_reaches_a_remover_in_a_nested_succession(pld_ir) -> None:
    """The reader's shape: `Succession(FadeOut(b), Succession(FadeOut(c),
    ReplacementTransform(a, t)))`. Both FadeOuts move out; the inner Succession keeps the
    morph, and the form builds."""
    s, a, b, c = _three()
    t = P.Triangle()
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, run_time=1), P.Succession(
        P.FadeOut(c, run_time=1), P.ReplacementTransform(a, t, run_time=1))))
    _moved(_refused_at_clean_up(s, "Circle"), r"FadeOut at \S+ and FadeOut at \S+")
    s.timeline = TL.Sequential(P.Succession(P.Succession(P.ReplacementTransform(a, t, run_time=1))),
                               P.FadeOut(b, run_time=1), P.FadeOut(c, run_time=1))
    assert pld_ir.build(s).returncode == 0


def test_the_remedy_keeps_an_authored_composite_whole_and_names_a_wrapper(pld_ir) -> None:
    """`Succession(Circumscribe(a), Wait(1))`: the Circumscribe's ShowPassingFlash restores
    at its clean-up and ends at frame 30 of 60; the remedy moves the Circumscribe whole (its
    inner flash cannot be prepared without it). A FadeOut held by a ChangeSpeed is named by
    its wrapper. Both forms build."""
    from palladion.animation import ChangeSpeed

    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.Succession(P.Circumscribe(a), TL.Wait(1)))
    msg = _refused_at_clean_up(s, "object|Square|\\w+")
    _moved(msg, r"Circumscribe at \S+")
    s.timeline = TL.Sequential(P.Succession(TL.Wait(1)), P.Circumscribe(a))
    assert pld_ir.build(s).returncode == 0
    s.timeline = TL.Sequential(P.Succession(ChangeSpeed(P.FadeOut(b), {0.5: 2}), TL.Wait(1)))
    _moved(_refused_at_clean_up(s, "Circle"), r"ChangeSpeed at \S+")
    s.timeline = TL.Sequential(P.Succession(TL.Wait(1)), ChangeSpeed(P.FadeOut(b), {0.5: 2}))
    assert pld_ir.build(s).returncode == 0


def test_a_later_member_playing_a_removers_object_before_the_clean_up_is_refused(pld_ir) -> None:
    """The pinned release keeps `b` in the play at FadeOut's end state until the play's
    clean-up, so the FadeIn after it fades `b` in to that state and draws nothing (the
    row `excl_fadein`, recorded on palladion-cpu); this build would fade it in whole. The
    same condition refuses it: no rule of its own. The form it words builds."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b), P.FadeIn(b)))
    _moved(_refused_at_clean_up(s, "Circle"), r"FadeOut at \S+")
    s.timeline = TL.Sequential(P.Succession(P.FadeIn(b)), P.FadeOut(b))
    assert pld_ir.build(s).returncode == 0


def _shape(name: str, a, b, c):
    """The shapes C3's structural ruling refuses by name (`Compiler._ends_the_play`)."""
    from palladion.rate import linear, squish_rate_func

    return {
        # a rate that reaches 1 early: the last member hands off before the play's end
        "a squish rate": P.Succession(P.Indicate(a), P.FadeOut(b), rate_func=squish_rate_func(linear, 0, 0.5)),
        # a lag other than 1: the lag-0 form ends both with the play, refused all the same (the accepted cost)
        "lag_ratio not 1": P.Succession(P.Indicate(a), P.FadeOut(b), lag_ratio=0),
        "not the last member": P.Succession(P.FadeOut(b), P.Indicate(a)),
        "a sibling at the play's top": TL.Parallel(P.Succession(P.Indicate(a), P.FadeOut(b)), P.Indicate(c, run_time=3)),
        "a sibling one level down": P.Succession(P.Indicate(a), P.AnimationGroup(P.Indicate(c), P.FadeOut(b))),
        "a lag-1 AnimationGroup": P.AnimationGroup(P.Indicate(a), P.Succession(P.FadeOut(b)), lag_ratio=1),
    }[name]


@pytest.mark.parametrize("name", ["a squish rate", "lag_ratio not 1", "not the last member", "a sibling at the play's top",
                                  "a sibling one level down", "a lag-1 AnimationGroup"])
def test_a_remover_the_structure_does_not_end_with_the_play_is_refused_by_name(name) -> None:
    """No frame decides it (C3's ruling): only the last member of every container up to the
    play, each container with one member or a Succession of lag 1 under linear or smooth,
    and the outermost group the play's longest member, is admitted."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(_shape(name, a, b, c))
    group = "AnimationGroup" if name == "a lag-1 AnimationGroup" else "Succession"
    _refused_at_clean_up(s, "Circle", group)


@pytest.mark.parametrize("clock", ["default", "manim"])
def test_a_remover_ending_a_succession_that_is_the_play_builds(pld_ir, clock) -> None:
    """`Succession(Indicate(a), FadeOut(b))` under linear and smooth: Manim's Succession hands
    off only when the group's time reaches the member's end, so its last member ends at the
    play's end, on either clock (`clean_up_single.json`'s rows, `test_clean_up_single.py`)."""
    for rate in (P.linear, P.smooth):
        s, a, b, c = _three()
        if clock == "manim":
            s.frame_clock = "manim"
        s.timeline = TL.Sequential(P.Succession(P.Indicate(a), P.FadeOut(b), rate_func=rate))
        assert pld_ir.build(s).returncode == 0


def test_an_authors_subclass_of_succession_is_refused_by_name() -> None:
    """The closed list is by class: an author's subclass may override how it hands off."""
    class Mine(P.Succession):
        pass

    s, a, b, c = _three()
    s.timeline = TL.Sequential(Mine(P.Indicate(a), P.FadeOut(b)))
    _refused_at_clean_up(s, "Circle", "Mine")


def test_circumscribe_overrides_none_of_the_timing_its_place_on_the_closed_list_rests_on() -> None:
    """Manim's Circumscribe defines only `__init__` (indication.py:571-614); the SDK's adds the
    frame's placement and copy, and none of a Succession's timing, clock or emission."""
    from palladion.animation.indication import Circumscribe
    from palladion.timeline.composition import AnimationGroup, Succession

    timing = {n for cls in (Succession, AnimationGroup, TL.Animation) for n in vars(cls)
              if callable(getattr(cls, n, None)) and not n.startswith("__")}
    timing |= {"interpolate", "begin", "finish", "update_mobjects", "clean_up_from_scene"}
    assert set(vars(Circumscribe)) & timing <= {"_handles", "_copy_tree", "_set_up", "_original__init__"}, set(vars(Circumscribe)) & timing


@pytest.mark.parametrize("row", ["own0039", "own0249", "own0281", "own0887"])
def test_the_rows_whose_remover_ends_their_play_build(pld_ir, row) -> None:
    """The base rows C3 ruled admitted: a remover the last member of a two-member Succession
    that is its play, built on main and right by listdiff."""
    from . import base_outcomes as B

    src = B.sources()[row]
    ns: dict = {"_leaves": src["leaves"]}
    exec(compile(src["source"], f"<{row}>", "exec"), ns)
    assert pld_ir.build(ns["s"]).returncode == 0


def test_a_circumscribe_fading_out_builds(pld_ir) -> None:
    """`Circumscribe(fade_out=True)`: a Succession of a Create and a FadeOut, the FadeOut last."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.Circumscribe(a, fade_out=True), TL.Wait(1))
    assert pld_ir.build(s).returncode == 0


@pytest.mark.parametrize("case", ["restore equal to the end", "never listed"])
def test_the_accepted_fail_closed_cost_is_refused(case) -> None:
    """C3's (a)∧(b) ruling accepts this cost: a scene the base drew right is refused, since
    the condition reads the remover's class and its frames, never its state or its subject.
    The high read's C8: a FadeOut under there_and_back ends where its clean-up restores
    (both whole), so Manim's FadeIn after it starts from the whole circle as the base's did.
    The focused read's I5: a `b` no list ever holds (the Succession's group names `a` alone,
    and the scene never adds `b`). Both are refused, and both are in BX's register."""
    s, a, b, c = _three()
    if case == "restore equal to the end":
        s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, rate_func=P.there_and_back), P.FadeIn(b)))
        _refused_at_clean_up(s, "Circle")
    else:
        d = P.Triangle()
        s.timeline = TL.Sequential(P.Succession(P.FadeOut(d), TL.Wait(1), group=P.VGroup(a)))
        _refused_at_clean_up(s, "Triangle")


@pytest.mark.parametrize("order", ["there_and_back first", "there_and_back second"])
def test_a_group_of_removers_in_a_succession_is_refused_whichever_writer_wins(pld_ir, order) -> None:
    """The focused read's C1: `Succession(AnimationGroup(FadeOut(b, rate_func=there_and_back),
    FadeOut(b)), Wait(1))`. Each FadeOut is a restoring class ending a second before the
    play's end (a group member: its frame is not solved, so taken as earlier), so the scene
    is refused in either order: no writer is picked."""
    s, a, b, c = _three()
    pair = [P.FadeOut(b, rate_func=P.there_and_back), P.FadeOut(b)]
    if order == "there_and_back second":
        pair.reverse()
    s.timeline = TL.Sequential(P.Succession(P.AnimationGroup(*pair), TL.Wait(1)))
    msg = _refused_at_clean_up(s, "Circle")
    _moved(msg, r"FadeOut at \S+ and FadeOut at \S+")
    s.timeline = TL.Sequential(P.Succession(TL.Wait(1)), *pair)  # as worded: each in a play of its own after
    assert pld_ir.build(s).returncode == 0


def test_a_remover_whose_later_writer_runs_after_its_end_is_refused() -> None:
    """The focused read's C2: Manim's deferred `interpolate(0)` at the play's end undoes the
    later shift of `b`, so the Add after the play shows `b` where it began:
    `Succession(FadeOut(b, shift=RIGHT, rate_func=there_and_back), b.animate.shift(UP))`."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, shift=P.RIGHT, rate_func=P.there_and_back),
                                            b.animate.shift(P.UP)), P.Add(b), TL.Wait(1))
    _refused_at_clean_up(s, "Circle")


@pytest.mark.parametrize("remap", [False, True])
def test_a_remover_whose_clean_up_restores_nothing_builds(pld_ir, remap) -> None:
    """Rotate is a Transform in the release (rotation.py:115), whose clean-up restores
    nothing (transform.py:218-221): `Rotate(..., remover=True)` before a Wait builds, on
    its own interval and as a member a Succession's rate remaps (the focused read's I4)."""
    s, a, b, c = _three()
    kw = {"rate_func": P.smooth} if remap else {}
    s.timeline = TL.Sequential(P.Succession(P.Rotate(a, angle=P.PI / 4, remover=True), TL.Wait(1), **kw))
    assert pld_ir.build(s).returncode == 0


def test_a_zero_frame_window_is_refused_by_its_lag() -> None:
    """The high read's C7: under lag_ratio=0 the members of `Succession(Wait(1), FadeOut(b),
    Wait(1))` all end at frame 30, the play's end, but the rule reads no frame: a Succession
    of lag 0 is refused by name (the accepted cost)."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.Succession(TL.Wait(1), P.FadeOut(b), TL.Wait(1), lag_ratio=0))
    _refused_at_clean_up(s, "Circle")


_NO_FORM = "No form of this builds yet"


def test_a_succession_manims_clock_finishes_early_is_refused_and_its_remedy_builds(pld_ir) -> None:
    """The high read's C1: under Manim's frame clock at 30 fps, `Succession(FadeOut(b,
    run_time=125/30))` plays 126 frames and its member finishes on frame 125, so the compile
    pads the group's last frame (`_f1_padded`) and would write the restore there while Manim
    keeps `b` listed, faded, to the play's end. Refused by the compile's own padding decision;
    the remedy, the FadeOut a play of its own, builds as worded."""
    s, a, b, c = _three()
    s.frame_clock = "manim"
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, run_time=125 / 30)))
    _moved(_refused_at_clean_up(s, "Circle"), r"FadeOut at \S+")
    s.timeline = TL.Sequential(P.FadeOut(b, run_time=125 / 30))
    assert pld_ir.build(s).returncode == 0


def test_a_succession_handing_off_at_its_first_frame_on_manims_clock_is_refused() -> None:
    """`Succession(FadeOut(b, run_time=0), run_time=1)`: Manim's loop hands the FadeOut off at
    frame 0 and the compile pads the whole play. Refused; its run_time is given, so no move
    is offered."""
    s, a, b, c = _three()
    s.frame_clock = "manim"
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, run_time=0), run_time=1))
    msg = _refused_at_clean_up(s, "Circle")
    assert _NO_FORM in msg and "has a run_time given" in msg, msg


def test_a_pinned_parallel_around_the_removers_group_is_refused() -> None:
    """The high read's I2: at 10 fps `Parallel(AnimationGroup(Succession(FadeOut(b,
    run_time=0.34))), Wait(0.2)).until(0.4)`; the Parallel's `.until` lets the solve give
    the group 3 to 4 frames while the Succession has 3, so the restore would land before
    the play's end. A pin on any container up to the play refuses."""
    s, a, b, c = _three(fps=10)
    s.timeline = TL.Sequential(TL.Parallel(P.AnimationGroup(P.Succession(P.FadeOut(b, run_time=0.34))),
                                           TL.Wait(0.2)).until(0.4))
    _refused_at_clean_up(s, "Circle", "AnimationGroup")


def test_no_move_is_offered_that_leaves_the_moved_unit_refused(pld_ir) -> None:
    """The high read's I3: `AnimationGroup(Circumscribe(a, fade_in=True, fade_out=True,
    lag_ratio=0.5))`. Moving the Circumscribe out would leave a Circumscribe of lag 0.5,
    which the rule refuses again: no form is offered, and the form it would have worded is
    refused indeed."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.AnimationGroup(P.Circumscribe(a, fade_in=True, fade_out=True, lag_ratio=0.5)))
    msg = _refused_at_clean_up(s, ".+?", "AnimationGroup")
    assert _NO_FORM in msg and "would be refused again" in msg and "lag_ratio 1" in msg, msg
    s.timeline = TL.Sequential(P.Circumscribe(a, fade_in=True, fade_out=True, lag_ratio=0.5))
    _refused_at_clean_up(s, ".+?", "Circumscribe")


def test_no_move_is_offered_where_the_timeline_holds_a_pin(pld_ir) -> None:
    """The high read's I4: `Sequential(LaggedStart(Circumscribe(a), Circumscribe(b),
    lag_ratio=0), Wait(1).at(1))`. The move plays the Circumscribes after the group, which
    the Wait's `.at` cannot follow: no form is offered, naming the pin. Without the pin the
    move is offered and builds as worded."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.LaggedStart(P.Circumscribe(a), P.Circumscribe(b), lag_ratio=0), TL.Wait(1).at(1))
    msg = _refused_at_clean_up(s, ".+?", "LaggedStart")
    assert _NO_FORM in msg and "Wait at" in msg and "is placed (.at)" in msg, msg
    s.timeline = TL.Sequential(P.LaggedStart(P.Circumscribe(a), P.Circumscribe(b), lag_ratio=0), TL.Wait(1))
    _moved(_refused_at_clean_up(s, ".+?", "LaggedStart"), r"Circumscribe at \S+ and Circumscribe at \S+", "LaggedStart")
    s.timeline = TL.Sequential(P.Circumscribe(a), P.Circumscribe(b), TL.Wait(1))
    assert pld_ir.build(s).returncode == 0


def test_a_pin_on_a_sequential_the_root_flattens_is_refused() -> None:
    """The low read's first finding: I2's shape with its `.until(0.4)` on the enclosing
    Sequential instead of the Parallel. The root's children flatten that Sequential, so no
    container of the path holds the pin; the solve can still stretch the outer group to frame
    4 while the Succession restores at frame 3. A pin anywhere in the timeline refuses."""
    s, a, b, c = _three(fps=10)
    s.timeline = TL.Sequential(TL.Sequential(TL.Parallel(P.AnimationGroup(P.Succession(P.FadeOut(b, run_time=0.34))),
                                                         TL.Wait(0.2))).until(0.4))
    _refused_at_clean_up(s, "Circle", "AnimationGroup")


def test_no_move_is_offered_whose_remainder_moves_off_the_frame_grid() -> None:
    """The low read's second finding, at 10 fps: `Succession(FadeOut(b, run_time=0.125),
    Wait(0.375), Succession(Indicate(a)))`. Moving the fade out would start the nested
    Succession 0.375 s into the group, not 0.5 s, off the frame grid, which the compile
    refuses: no form is offered. (A move that leaves nothing behind, or nothing whose start
    changes, is still offered and builds: the I4 test's LaggedStart and S08b's shape.)"""
    s, a, b, c = _three(fps=10)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, run_time=0.125), P.Wait(0.375), P.Succession(P.Indicate(a))))
    msg = _refused_at_clean_up(s, "Circle")
    assert _NO_FORM in msg and "would run 0.375 s to" in msg and "not whole frames (written: 0.5 s to" in msg, msg


def test_a_group_members_remover_is_judged_by_its_class() -> None:
    """The high read's C1: Manim's Succession finishes the group, which finishes the FadeOut
    at its own progress 1, faded out, until the clean-up, whatever the group's rate: a
    FadeOut restores at its clean-up, refused. Rotate's clean-up restores nothing (a
    Transform's, transform.py:218-221), so `Rotate(..., remover=True)` in its place
    builds, as on main."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.Succession(P.AnimationGroup(P.FadeOut(b), rate_func=P.there_and_back), TL.Wait(1)))
    _refused_at_clean_up(s, "Circle")
    s.timeline = TL.Sequential(P.Succession(P.AnimationGroup(P.Rotate(a, angle=P.PI / 4, remover=True),
                                                             rate_func=P.there_and_back), TL.Wait(1)))
    s.to_wire()


def test_a_remover_in_a_succession_inside_a_group_is_refused_with_rule_text(pld_ir) -> None:
    """The Succession ends at 2 s of the group's 3 (frame 60 of 90): Manim cleans its FadeOut up when
    the play ends, keeping `b` faded out from 60 to 89, where this build draws it restored.
    No split keeps the group's timing (a member beside it runs on), so the remedy is the
    FadeOut in a play of its own, which builds. The high read's C2 (a sibling Add of `b`)
    is refused the same way: a subject named by a sibling decides nothing."""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.AnimationGroup(P.Succession(P.Indicate(c), P.FadeOut(b)),
                                                P.Indicate(a, run_time=3)))
    msg = _refused_at_clean_up(s, "Circle", "AnimationGroup")
    _moved(msg, r"FadeOut at \S+", "AnimationGroup")
    s.timeline = TL.Sequential(P.AnimationGroup(P.Succession(P.Indicate(c)), P.Indicate(a, run_time=3)), P.FadeOut(b))
    assert pld_ir.build(s).returncode == 0
    s.timeline = TL.Sequential(P.AnimationGroup(P.Succession(P.FadeOut(b), TL.Wait(1)), P.Add(b, run_time=2)))
    _refused_at_clean_up(s, "Circle", "AnimationGroup")


def test_a_remover_before_a_morph_of_its_object_is_refused() -> None:
    """The high read's C3: `Succession(FadeOut(b), ReplacementTransform(a, b), Wait(1))`.
    Manim's morph copies `b` as the FadeOut left it, faded out; this build would read it
    restored: refused."""
    s, a, b, c = _three()
    b2 = P.Circle()
    s.add(b2)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b2), P.ReplacementTransform(b, b2), TL.Wait(1)))
    _refused_at_clean_up(s, "Circle")


def test_another_group_member_playing_a_removers_object_is_refused() -> None:
    """The row `excl_group`: `Indicate(b)` beside the Succession rewrites `b`'s style every
    frame, so the pinned release draws `b` whole from frame 30; the FadeOut's own end
    (faded out) differs from its clean-up, and a frame falls between: a restoring class
    with a frame between, refused, and no subject match exempts it. (Before frame 30 the release draws
    `b` whole as well, where this build draws the fade: a composition of two writers, the
    pre-existing difference logged on issue #2.)"""
    s, a, b, c = _three()
    s.timeline = TL.Sequential(P.AnimationGroup(P.Succession(P.FadeOut(b), P.Indicate(c)),
                                                P.Indicate(b, run_time=3)))
    _refused_at_clean_up(s, "Circle", "AnimationGroup")


@pytest.mark.parametrize("inner,first", [("indicate", "fade_out"), ("fade_transform", "indicate"),
                                         ("fade_transform", "fade_out")])
def test_a_never_shown_object_played_in_a_nested_succession_draws_as_manims(pld_ir, inner, first) -> None:
    """V5's own0060, reduced, and its variants: `x0`, never shown, faded out (or indicated)
    with a shown object, then played inside a nested Succession. Manim adds what a play
    names, so `x0` shows through the first play; the second play's begin adds the
    Succession's group, which holds `x0` and a later FadeTransform's copy of its target, so
    both draw from that begin; each frame draws what the pinned release's does."""
    runs, samples = _CE_NESTED[(inner, first)]
    shown = _shown(pld_ir, _nested(inner, first))[:90]
    assert _runs(shown) == runs
    for k, want in samples.items():
        assert shown[k] == want, k


def test_a_later_fade_transforms_copy_of_its_target_draws_from_the_plays_begin(pld_ir) -> None:
    """No nesting (V5's shape A row `flat`): Manim's play adds the Succession's group at
    its begin, `Group(x0, copy of t4)` of its later FadeTransform among it, so the copy
    draws as made, whole, from frame 30, before that member's set-up at 60."""
    s = TL.Scene(fps=30)
    x0, x3, x1, t4 = P.Dot(), P.Triangle(), P.Dot(), P.Dot()
    s.add(x3)
    s.timeline = TL.Sequential(P.FadeOut(x0, x3), P.Succession(P.FadeIn(x1), P.FadeTransform(x0, t4)))
    shown = _shown(pld_ir, s)[:90]
    assert _runs(shown) == [[2, 31], [3, 29], [2, 1], [3, 29]]
    assert shown[45] == [(0.5, 0.5), (1.0, 1.0), (1.0, 1.0)]  # x1 fading in beside x0 and the copy
    assert shown[75] == [(0.5, 0.5), (0.5, 0.5), (1.0, 1.0)]


def test_a_later_fade_transforms_owned_target_draws_whole_from_the_plays_begin(pld_ir) -> None:
    """The high read's I4: a target that is an owner (`golden.Owned`) has a group node over
    its painted member; Manim's copy draws as made from the play's begin, so its member is
    on during the Wait before the FadeTransform, not only its group node."""
    from palladion.animation.tests import golden

    s = TL.Scene(fps=30)
    a = P.Square()
    s.add(a)
    target = golden.Owned(P.Circle())
    s.timeline = TL.Sequential(P.Succession(TL.Wait(1), P.FadeTransform(a, target)))
    shown = _shown(pld_ir, s)
    assert shown[15] == [(0.0, 1.0), (0.0, 1.0)]  # the square, and the copy's circle


def test_a_fade_copy_the_given_group_leaves_out_is_never_drawn(pld_ir) -> None:
    """The high read's I5: `group=VGroup(a)` replaces Manim's group, which then never holds
    the FadeTransform's copy, and the fade, no introducer, does not add it: Manim draws the
    source fading and no copy (its clean-up adds the target at the end)."""
    s = TL.Scene(fps=30)
    a, t = P.Square(), P.Circle().shift(P.RIGHT * 3)
    s.add(a)
    s.timeline = TL.Sequential(P.Succession(TL.Wait(1), P.FadeTransform(a, t), group=P.VGroup(a)))
    shown = _shown(pld_ir, s)
    assert len(shown[15]) == 1 and len(shown[45]) == 1  # the square alone, fading from 30


def _paint_order(pld_ir, scene, names: dict) -> list:
    """Per frame, `names` of the top nodes drawn, bottom first: `z_index`, then the model's
    `paint_rank` (`write_model_order`), then the scene's order."""
    from pathlib import Path

    from palladion.animation.tests import golden

    ev = golden.Evaluated(pld_ir.exe, scene, Path(pld_ir.tmp))
    keys = {n["id"]: names.get(n.get("key")) for n in ev.nodes if n["parent"] == 0}
    out = []
    for at in ev.frames:
        top = [(i, at[str(i)]) for i in keys if keys[i] is not None and at[str(i)]["visible"]]

        def rank(x):
            props = x[1].get("properties", {})
            return tuple(float.fromhex(props[k][0]) if k in props else 0.0 for k in ("z_index", "paint_rank"))

        out.append([keys[i] for i, _ in sorted(top, key=rank)])
    return out


@pytest.mark.parametrize("group", ["AnimationGroup", "Succession"])
def test_a_groups_play_draws_its_member_above_what_was_added_after_it(pld_ir, group) -> None:
    """Two overlapping squares added in order, then a group's play of the lower one (V5's
    shape A rows `order_group` and `order_succ`): Manim's play appends the group, so the
    blue square draws above the red one from the play's begin and after it."""
    s = TL.Scene(fps=30)
    s1 = P.Square(fill_opacity=1, color=P.BLUE)
    s2 = P.Square(fill_opacity=1, color=P.RED).shift(P.RIGHT * 0.5)
    s1.node.key, s2.node.key = "s1", "s2"  # found by key in the package
    s.add(s1, s2)
    play = getattr(P, group)(P.Indicate(s1), TL.Wait(1))
    s.timeline = TL.Sequential(play, TL.Wait(0.5))
    order = _paint_order(pld_ir, s, {"s1": "blue", "s2": "red"})
    end = 30 if group == "AnimationGroup" else 60
    for k in (0, 29, end - 1, end, end + 14):
        assert order[k] == ["red", "blue"], k


def test_a_member_a_succession_sets_up_only_in_its_finish_leaves_its_source_drawn(pld_ir) -> None:
    """Members of 23 frames and 1 at 30 fps: Manim's clock reaches the last member's start
    only up to rounding, so its set-up comes in the Succession's finish and Manim draws `a`
    through the whole play; the arm does not take `a` off from the play's start."""
    s = TL.Scene(fps=30)
    a, b, t = P.Square(), P.Circle(), P.Triangle()
    s.add(a, b)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(b, run_time=23 / 30), P.ReplacementTransform(a, t, run_time=1 / 30)))
    _refused_at_clean_up(s, "Circle")
    # `a`'s presence does not depend on what plays `b`: an Indicate in the FadeOut's place
    s.timeline = TL.Sequential(P.Succession(P.Indicate(b, run_time=23 / 30),
                                            P.ReplacementTransform(a, t, run_time=1 / 30)))
    assert _stop_of(s) is None
    wire = pld_ir.tmp / "m.wire"
    wire.write_bytes(A.wire(s, A.MODEL))
    built = subprocess.run([pld_ir.exe, "build", str(wire), "-o", str(pld_ir.tmp / "scene.pldn")],
                           capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    assert len(pld_ir.entities(15)) == 2  # a, and b indicated


def test_the_owners_table_classifies_introducers_and_removers_as_the_base_did() -> None:
    """Stage A leaves the default path as the base had it: the owners' table (AD14's
    replay, on every default compile holding a replacement) reads an item's own
    `introducer` and `remover`, not the one classification the model's arm reads, so a
    timeline Animation whose `removes()` names its subject is no remover there. The base
    built this scene (the reader's case: a replacement into `g` beside a `Hide(g)`)."""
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
    target's shape. The model plays Manim's, so it does not reproduce what presence would
    honour: a stop (the census drew both the source and the target there)."""
    from palladion.morph.kin import ClockwiseTransform

    s = TL.Scene(fps=30)
    a, t = P.Square(), P.Triangle()
    s.add(a)
    s.timeline = TL.Sequential(ClockwiseTransform(a, t))
    assert (_stop_of(s) or "").startswith("ClockwiseTransform replaces its source where Manim's keeps it")


# -- stops --------------------------------------------------------------------------------
def _stop_of(scene) -> str | None:
    return _verdicts_of(scene).stop


def _verdicts_of(scene) -> LP.Verdicts:
    import palladion.timeline.presence as PR

    got = {}
    real = PR.PresenceMixin.presence

    def presence(self):
        real(self)
        got["v"] = self.model_verdicts

    PR.PresenceMixin.presence = presence
    try:
        scene.to_wire()
    finally:
        PR.PresenceMixin.presence = real
    return got["v"]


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


def _reached(monkeypatch, scene, ask):
    """`ask(compiler)`, called from the emitter's planning hook (as V5's `Remove` asks), and
    the scene's wire built: what it returned."""
    from palladion.mobject import Mobject

    got: dict = {}

    def plan(compiler, _reached) -> None:
        got["v"] = ask(compiler)

    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(plan))
    scene.to_wire()
    return got["v"]


def test_model_reached_tells_a_stop_after_an_item_from_one_at_or_before_it(monkeypatch, remove_class) -> None:
    """The reader's case: `f` alone, then `Wait, Remove(VGroup(f)), Wait`. The Remove
    changes no list (Manim's `self.remove` of a group not on them) and is reached. With an
    empty `AnimationGroup` appended the model stops at that group's begin: the Remove's
    instants stay reached, the group's and what follows are not, and every instant an
    `on_lists` edge names is reached. A Remove placed off the root `Sequential` stops the
    model before the timeline: nothing is reached."""
    def scene(*tail):
        s = TL.Scene(fps=30)
        f = P.Square()
        s.add(f)
        w1, rm, w2 = TL.Wait(1), remove_class(P.VGroup(f)), TL.Wait(1)
        s.timeline = TL.Sequential(w1, rm, w2, *tail)
        return s, f, w1, rm, w2

    s, f, w1, rm, w2 = scene()
    got = _reached(monkeypatch, s, lambda c: ([c.model_reached(rm), c.model_reached(rm, "end"),
                                               c.model_reached(w2, "end")], c.on_lists(f).stop))
    assert got == ([True, True, True], None)

    empty, after = TL.AnimationGroup(), TL.Wait(1)
    s, f, w1, rm, w2 = scene(empty, after)
    asks = [(s.timeline, "begin"), (w1, "begin"), (w1, "end"), (rm, "begin"), (rm, "end"), (w2, "end"),
            (empty, "begin"), (empty, "end"), (after, "begin")]

    def ask(c):
        on_f = c.on_lists(f)
        edges = [e for sp in on_f.spans for e in (sp.on, sp.off) if isinstance(e, LP.Edge)]
        return [c.model_reached(i, at) for i, at in asks], on_f.stop, edges, [c.model_reached(e.item, e.at)
                                                                             for e in edges]

    got, stop, edges, on_edges = _reached(monkeypatch, s, ask)
    assert stop is not None and str(stop).startswith("the model stops")
    assert got == [True] * 6 + [False] * 3
    assert edges and all(on_edges)

    s = TL.Scene(fps=30)
    f = P.Square()
    s.add(f)
    first, nested = TL.Wait(1), remove_class(f)
    s.timeline = TL.Sequential(first, TL.Sequential(nested, TL.Wait(1)))
    asks = [(s.timeline, "begin"), (first, "begin"), (nested, "begin")]
    assert _reached(monkeypatch, s, lambda c: [c.model_reached(i, at) for i, at in asks]) == [False] * 3
    for root in (lambda: TL.AnimationGroup(), lambda: TL.Parallel(P.FadeIn(P.Circle()), TL.AnimationGroup(run_time=1))):
        s = TL.Scene(fps=30)  # a root that is its own play: its begin is the stop's own instant
        s.add(P.Square())
        s.timeline = root()
        assert _reached(monkeypatch, s, lambda c: (c.model_reached(c.root_item), c.on_lists(c.root_item).stop is not None)) \
            == (False, True)
    for between in ((), (_Between(),)):  # a root Parallel of one play, a call between plays left out of it
        s = TL.Scene(fps=30)
        q = P.Square()
        s.add(q)
        s.timeline = TL.Parallel(P.FadeIn(P.Circle()), P.Indicate(q), *between)
        assert (id(s.timeline), "begin") in _verdicts_of(s).reached  # its begin applied: the root's reached
    with pytest.raises(ValueError, match="'begin', 'setup' or 'end'"):
        _reached(monkeypatch, scene()[0], lambda c: c.model_reached(c.root_item, "start"))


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
    got, plain = _verdicts_of(scene(True)), _verdicts_of(scene(False))
    assert got.stop is None
    assert not any(isinstance(x, _Between) for st in got.steps for x in (st.item, *st.play))
    assert [(st.kind, type(st.item).__name__) for st in got.steps] == \
        [(st.kind, type(st.item).__name__) for st in plain.steps]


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
    got = _verdicts_of(s)
    assert got.stop is None, got.stop
    assert [(st.kind, type(st.item).__name__) for st in got.steps][:2] == [("begin", "Outside"), ("end", "Outside")]


def test_a_layout_call_is_a_stop() -> None:
    from palladion.layout import Flex

    a, x = P.Square(key="a"), P.Circle(key="x")
    anim = Flex(a, key="row").animate.add(x)
    assert "makes a layout call, which the model does not follow" in (LP._unported(anim) or "")


@pytest.mark.parametrize("name, stop", [("own0013", "the model stops: "), ("own0789", "two edits with no proven order")])
def test_where_manim_raises_or_two_edits_have_no_proven_order_the_model_stops(name, stop, request) -> None:
    if name == "own0789":  # the windows route's: the solve orders it (`test_solved_twins`)
        request.getfixturevalue("windows_route")
    v = _verdicts(LD.cases()[name])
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


# -- the model's order writer (stage B': `paint_rank`) ----------------------------------------
def test_the_models_writer_writes_paint_rank_and_leaves_the_authored_z_index() -> None:
    """On the model's arm each top node's place in the model's order is its `paint_rank`
    (`PresenceMixin.write_model_order`); `z_index` stays what the author wrote, an expression
    included, so a re-placed scene with one builds (stage A's writer refused it)."""
    from palladion.ir import schema_fb as fb

    from .wiremodel import Model

    s = TL.Scene(fps=30)
    t = P.ValueTracker(0.0, key="t")
    a, b = P.Square(key="a"), P.Circle(key="b")
    a.node.z_index = t.value * 0 + 1
    s.add(t, a, b)
    s.timeline = TL.Sequential(P.FadeOut(b), P.FadeIn(b))
    assert _stop_of(s) is None
    model = Model(A.wire(s, A.MODEL))
    Z, R = fb.PropertyId.ZIndex, fb.PropertyId.PaintRank
    ia, ib = model.node("a"), model.node("b")
    assert not model.clips(ia, Z) and not model.clips(ib, Z)
    assert (ib, Z) not in model.base  # b's z_index is its default, never written
    assert model.base[(ia, R)] < model.base[(ib, R)] and [c.end[0] for c in model.clips(ib, R)] == []
    assert a.node.base("z_index") is not None and b.z_index == 0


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


def test_each_provisional_case_is_rejected_as_listed(windows_route, pld_ir) -> None:
    """The engine rejects every `PROVISIONAL` case's model's-arm wire on the windows route,
    naming exactly the listed properties: a change that builds one, or rejects it for another
    reason, fails here until the list says so."""
    import json

    for n, (props, _why) in PROVISIONAL.items():
        case = LD.cases()[n]
        (pld_ir.tmp / "case.wire").write_bytes(_wire(case, A.MODEL))
        p = subprocess.run([pld_ir.exe, "build", str(pld_ir.tmp / "case.wire"), "-o", str(pld_ir.tmp / "case.pldn")],
                           capture_output=True, text=True)
        assert p.returncode != 0, n
        named = {json.loads(line)["message"].split(" (the node")[0].rsplit(".", 1)[-1]
                 for line in (p.stderr or p.stdout).splitlines() if line.startswith("{")}
        assert named == set(props), (n, named)


def _overlay_keys(pld_ir, wire: bytes, name: str) -> list:
    """Each frame's overlay key (`pld-ir keys`) of the package built from `wire`."""
    import json

    src, pkg = pld_ir.tmp / f"{name}.wire", pld_ir.tmp / f"{name}.pldn"
    src.write_bytes(wire)
    b = subprocess.run([pld_ir.exe, "build", str(src), "-o", str(pkg)], capture_output=True, text=True)
    assert b.returncode == 0, b.stderr
    k = subprocess.run([pld_ir.exe, "keys", str(pkg)], capture_output=True, text=True, check=True)
    return [json.loads(line)["overlay"] for line in k.stdout.splitlines() if line.strip()]


@pytest.mark.parametrize("route", ["solved", "windows"])
def test_a_fade_copy_draws_below_a_source_the_foreground_holds(route, pld_ir, request) -> None:
    """gen0296 (the oracle's stage C check against trunk): in its second FadeTransformPieces
    play (frames 61-89), x0 in the foreground, the release draws the copy below x0
    (`[t1, x1, a4', x0]`), as trunk's tree does. Manim's camera draws the fade's group (source,
    copy) where its play appended it, and x0 at its last place, the foreground's
    (`listpresence._drawn_and_copies`), so the default writer draws those frames as the tree."""
    request.getfixturevalue("needs_solver" if route == "solved" else "windows_route")
    case = LD.cases()["gen0296"]
    head = _overlay_keys(pld_ir, LD.scene_of(case).to_wire(), "head")
    tree = _overlay_keys(pld_ir, LD.scene_of(case)._to_wire(LP.TREE), "tree")
    assert len(head) == len(tree) >= 90
    assert [f for f in range(61, 90) if head[f] != tree[f]] == []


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
    copies = [i for i in top if m.keys[i] is None]
    lo, hi = FADE_GROUP_TARGETS[name]
    for f in (lo, (lo + hi) // 2, hi - 1):
        shown = [i for i in copies if read.prop(i, fb.PropertyId.Visible, f)[0] > 0.5
                 and read.prop(i, fb.PropertyId.Opacity, f)[0] > 0]
        assert len(shown) >= 2, f"frame {f}"
        ranks = [read.prop(i, fb.PropertyId.PaintRank, f)[0] for i in shown]
        assert ranks == sorted(ranks), f"frame {f}: the copy's members paint out of the target's order"


@pytest.mark.parametrize("route", ["solved", "windows"])
@pytest.mark.parametrize("name", list(FADE_GROUP_TARGETS))
def test_a_fade_of_a_group_target_draws_as_the_release(name, route, pld_ir, request) -> None:
    """Over the fade's frames the default writer draws each of the 8 as trunk's tree, whose
    order V10's record shows equal to the release's (`L'.0 ... L'.N`, the block in its slot)."""
    request.getfixturevalue("needs_solver" if route == "solved" else "windows_route")
    case = LD.cases()[name]
    head = _overlay_keys(pld_ir, LD.scene_of(case).to_wire(), "head")
    tree = _overlay_keys(pld_ir, LD.scene_of(case)._to_wire(LP.TREE), "tree")
    lo, hi = FADE_GROUP_TARGETS[name]
    assert len(head) == len(tree) >= hi
    assert [f for f in range(lo, hi) if head[f] != tree[f]] == []


def test_a_fade_copy_below_every_top_node_keeps_its_members_order() -> None:
    """A fade of a foreground source into a group of three: Manim's lists are
    `[Group(x0, t1'), x0]`, so the camera draws `t2', t3', t4', x0` (each object at its last
    place): the copy below every top node (`_drawn_and_copies` gives it no node below), its
    members in the target's order, the source above them."""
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
        assert [m.keys[i] for i in order] == [None, None, None, "x0"], f"frame {f}"
