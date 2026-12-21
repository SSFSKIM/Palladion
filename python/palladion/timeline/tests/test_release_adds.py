"""What a play puts on the scene at its begin, as the pinned release does it
(`Scene.add_mobjects_from_animations`, an introducer's `_setup_scene`), drawn by the
historical scene-list replay (`listpresence.MODEL`, asked for explicitly: the default clock's
native presence draws only what is declared on, so the release's implicit adds are not its
obligation; `NATIVE` lists the shapes whose release frames need none). One test per release fact
(the lift's L1–L6), each shape built by the engine and read at every frame against
`release_adds_manim.json` (`release_adds_manim.py`, run by the pinned Manim; these tests
never import it): the drawn keyed leaves in paint order at every frame, and every drawn
leaf's stroke opacity at the first, middle and last frames of each play. The shapes'
`x`, `y`, `z` are small circles where the release has dots, which the SDK fills.

- L1: a non-introducer's mobject that is not in the scene's family is added on top at its
  play's begin and drawn through it.
- L2: what is on stays where it is (an introducer of what is on does not move it).
- L3: an owner or a group is added whole and lifts its members.
- L4: inside a group, the group's play adds a nested remover's subject at its begin.
- L5: a removed object acted on again comes back on top and stays.
- L6: an earlier play's add holds until a removal.

And one test per route on `first` and `succession` (solved, windows), every fact's
shapes under `frame_clock="manim"`; and two of the third read's kinds, after an earlier play's subject that is a
member of the owner a later play removes: a removal in between, and a remover whose play
is shorter than a frame. Manim draws such a play's first frame; the compile draws none, as
on trunk (`SHORT`: outside the model's proved set, C3's ruling D, so the tree's compile,
whose release parity is to come from the timing solve; their parity tests are strict xfails)."""

from __future__ import annotations

import json
import struct
import subprocess
from pathlib import Path

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.timeline import listpresence as LP

RECORD = json.loads((Path(__file__).with_name("release_adds_manim.json")).read_text())
FPS = 10
WAIT = "wait"
REMOVE = "remove"  # a removal between plays (Manim's `Scene.remove`; here V5's `Remove`): no frame, no row


def _objs() -> dict:
    o = dict(a=P.Square(key="a").shift(0.3 * P.RIGHT), b=P.Triangle(key="b").shift(0.4 * P.LEFT),
             bys=P.Circle(key="bys"), x=P.Circle(radius=0.1, key="x").shift(P.UP),
             y=P.Circle(radius=0.1, key="y").shift(P.DOWN), z=P.Circle(radius=0.1, key="z").shift(P.LEFT),
             p=P.Square(key="p").shift(P.LEFT), q=P.Triangle(key="q").shift(0.5 * P.RIGHT), t=P.Star(key="t"))
    o["g"] = P.VGroup(o["p"], o["q"])
    return o


# name: (what is on before the timeline besides `bys`, the plays as the record's, a wait as WAIT)
SHAPES = {
    "first": ((), lambda o: [WAIT, P.FadeOut(o["a"])]),
    "whole": ((), lambda o: [P.FadeOut(o["g"])]),
    "alone": ((), lambda o: [P.FadeOut(o["q"])]),
    "uncreate": ((), lambda o: [P.Uncreate(o["a"])]),
    "fadetransform": ((), lambda o: [P.FadeTransform(o["a"], o["t"])]),
    "same_play": (("x", "y"), lambda o: [TL.Parallel(P.FadeOut(o["a"]), P.Indicate(o["x"]))]),
    "on_already": (("x", "y", "z"), lambda o: [P.Indicate(o["x"])]),
    "intro_on": (("x", "y"), lambda o: [P.FadeIn(o["x"])]),
    "partly": (("p", "x"), lambda o: [P.FadeOut(o["g"])]),
    "group_lift": (("x", "y", "z"), lambda o: [P.AnimationGroup(P.Indicate(o["x"]), P.Indicate(o["y"]))]),
    "member_then_owner": ((), lambda o: [P.Indicate(o["p"]), P.FadeOut(o["g"])]),
    "succession": ((), lambda o: [P.Succession(TL.Wait(0.5), P.FadeOut(o["a"]))]),
    "lagged": ((), lambda o: [P.LaggedStart(P.FadeOut(o["a"]), P.FadeOut(o["b"]), lag_ratio=1.0)]),
    "readd": (("x", "y"), lambda o: [P.FadeOut(o["x"]), P.Indicate(o["x"]), WAIT]),
    "earlier": ((), lambda o: [P.Indicate(o["a"]), P.FadeOut(o["a"])]),
    "owner_then_member": ((), lambda o: [P.Indicate(o["g"]), P.FadeOut(o["p"]), WAIT]),
    "member_removed_then_owner": ((), lambda o: [P.Indicate(o["p"]), (REMOVE, o["p"]), P.FadeOut(o["g"])]),
    "no_frame_remover": ((), lambda o: [P.Indicate(o["x"]), P.FadeOut(o["a"], run_time=0.05), WAIT]),
    # a high read's repros (C3 AD17 stage C)
    "short_after_parallel": (("x", "y"), lambda o: [TL.Parallel(P.Indicate(o["x"]), P.Indicate(o["y"])),
                                                    P.FadeOut(o["z"], run_time=0.05), WAIT]),
    "short_then_remover": ((), lambda o: [P.FadeOut(o["z"], run_time=0.05), P.FadeOut(o["z"]), WAIT]),
    "replaced_then_short": (("x",), lambda o: [P.ReplacementTransform(o["x"], o["z"], key="r"),
                                               P.FadeOut(o["z"], run_time=0.05), WAIT]),
    "unequal_introductions": ((), lambda o: [TL.Parallel(P.FadeIn(o["x"]), P.FadeIn(o["y"], run_time=0.5),
                                                         P.FadeIn(o["z"]))]),
    "short_introduction_and_remover": (("y", "z"), lambda o: [TL.Parallel(P.FadeIn(o["x"], run_time=0.5),
                                                                          P.FadeOut(o["y"], o["z"]))]),
    "fade_copy_and_introduction": (("a",), lambda o: [TL.Parallel(P.FadeTransform(o["a"], o["t"], key="k"),
                                                                  P.FadeIn(o["b"]))]),
    "foreground_replaced": ((), lambda o: [P.ReplacementTransform(o["x"], o["z"], key="r"), P.Indicate(o["y"])],
                            lambda s, o: (s.add_foreground_mobjects(o["x"], o["y"]), s.add(o["p"]))),
    # the oracle's s15: a Parallel nested in a Parallel (the release's structural group)
    "nested_parallel": (("x", "y"), lambda o: [P.FadeOut(o["x"]), TL.Parallel(TL.Parallel(P.Indicate(o["x"]),
                                                                                          TL.Wait(1)), TL.Wait(1)),
                                               WAIT]),
    # the oracle's s15q pair: a Sequential nested in a Parallel (the release's structural Succession)
    "seq_in_parallel": (("x", "y"), lambda o: [P.FadeOut(o["x"]), TL.Parallel(TL.Sequential(P.Indicate(o["x"]),
                                                                                          TL.Wait(1)), TL.Wait(1)),
                                               WAIT]),
    "seq_in_parallel_later": (("x", "y"), lambda o: [P.FadeOut(o["x"]),
                                                     TL.Parallel(TL.Sequential(TL.Wait(1), P.Indicate(o["x"])),
                                                                 TL.Wait(1)), WAIT]),
}
# as the release's record names them: the fade's copy of its target, and the morph a replacement of
# x draws in x's place (Manim morphs x itself)
RENAMED = {"k.target.0": "t'", "r.morph": "x"}
REPROS = ["short_after_parallel", "short_then_remover", "replaced_then_short", "unequal_introductions",
          "short_introduction_and_remover", "fade_copy_and_introduction", "foreground_replaced"]
# a remover shorter than a frame: Manim draws its play's first frame, the compile none, as on trunk
# (C3's ruling D: the model stops on it, `PresenceMixin.classify_sub_frame_plays`)
SHORT = ["no_frame_remover", "short_after_parallel", "short_then_remover", "replaced_then_short"]


class BuildRefused(AssertionError):
    """`pld-ir build` refused the scene's wire (`built`)."""


class FramesDiffer(AssertionError):
    """The built frames leave the release's (`no_differences`)."""


# each sub-frame shape's known difference from the release (`test_the_short_plays_outcomes`): what
# its strict xfail must raise, so that no other failure satisfies it
SHORT_RAISES = {"no_frame_remover": ValueError, "replaced_then_short": FramesDiffer,
                "short_after_parallel": FramesDiffer, "short_then_remover": FramesDiffer}


def _parity(names):
    return [pytest.param(n, marks=pytest.mark.xfail(strict=True, raises=SHORT_RAISES[n],
                                                    reason="a sub-frame play draws no frame, as on trunk; Manim "
                                                           "draws one (ruling D)"))
            if n in SHORT else n for n in names]


# shapes whose release frames rest on no implicit add, lift or foreground re-add: what is on
# stays in place, explicit introductions, and group shapes the replay stops on (the tree's).
# Native presence draws these as the release does.
NATIVE = ["on_already", "intro_on", "unequal_introductions", "short_introduction_and_remover", "nested_parallel",
          "seq_in_parallel", "seq_in_parallel_later"]


# the known difference of a sub-frame shape that builds (its strict xfail's): the short remover's
# subject missing from every release frame that draws it, the tree's built frames otherwise the
# release's
SHORT_MISSING = {"short_after_parallel": "z", "short_then_remover": "z", "replaced_then_short": "z"}


def _known_missing(name: str, gone: str) -> list:
    """`differences`' records where the built frames lack `gone` at each release frame drawing it."""
    return [(f, "drawn", [k for k, o in d if o != 0.0 and k != gone], [k for k, o in d if o != 0.0])
            for f, d, _ in release(name) if any(k == gone and o != 0.0 for k, o in d)]


def no_differences(pld_ir, name: str, *, arm, **kw) -> None:
    """Raises `FramesDiffer` where the built frames leave the release's; for a `SHORT_MISSING`
    shape, only with exactly its known difference (any other is a plain AssertionError, which
    its strict xfail does not take)."""
    wrong = differences(pld_ir, name, arm=arm, **kw)
    if not wrong:
        return
    if name in SHORT_MISSING:
        known = _known_missing(name, SHORT_MISSING[name])
        assert wrong == known, ("not the sub-frame shape's known difference", wrong, known)
    raise FramesDiffer(wrong)
FACTS = {
    "L1": ["first", "whole", "alone", "uncreate", "fadetransform", "same_play"],
    "L2": ["on_already", "intro_on"],
    "L3": ["partly", "group_lift", "member_then_owner"],
    "L4": ["succession", "lagged"],
    "L5": ["readd"],
    "L6": ["earlier", "owner_then_member"],
}


def scene(name: str, remove=None, *, declared=False, **kw) -> TL.Scene:
    added, plays, *setup = SHAPES[name]
    o = _objs()
    s = TL.Scene(fps=FPS, **kw)
    if declared:
        assert name == "lagged"
        added = ("a", "b")
    s.add(o["bys"], *[o[k] for k in added])
    for f in setup:
        f(s, o)
    s.timeline = TL.Sequential(*[TL.Wait(0.5) if p == WAIT else remove(p[1]) if isinstance(p, tuple) else p
                                 for p in plays(o)])
    return s


def release(name: str) -> list[tuple[int, list, object]]:
    """The record's frames as (frame of the scene, drawn, the play's index or "after"): a
    play's row at its time into it after the plays and waits before it (a wait draws no row;
    the scene's plays run the record's run times); the row after the last play at the
    scene's end."""
    rows, plays = RECORD[name], SHAPES[name][1](_objs())
    start, out = 0, []
    by_play: dict = {}
    for k, t, drawn in rows:
        by_play.setdefault(k, []).append((t, drawn))
    for k, p in enumerate(plays):
        if p == WAIT:
            start += FPS // 2
            continue
        if isinstance(p, tuple):
            continue
        got = by_play[k]
        out += [(start + round(t * FPS), drawn, k) for t, drawn in got]
        start += len(got)
    return out + [(start, by_play["after"][0][1], "after")]


class _OnArm:
    """`scene` as `pld_ir.build` takes it, its wire drawn by `arm` (`Scene._to_wire`)."""

    def __init__(self, scene, arm) -> None:
        self.scene, self.arm = scene, arm

    def to_wire(self) -> bytes:
        return self.scene._to_wire(self.arm)


def built(pld_ir, s, frames, arm=None) -> dict:
    """Each frame's drawn keyed leaves in paint order, each with its stroke opacity (its
    paint's alpha times the draw's opacity), from the built package of `s` drawn by `arm`
    (None: the scene's default for its clock)."""
    def f32(x: str) -> float:
        return struct.unpack(">f", bytes.fromhex(x[4:]))[0]

    b = pld_ir.build(s if arm is None else _OnArm(s, arm))
    if b.returncode != 0:
        raise BuildRefused(b.stderr)
    pkg = str(pld_ir.tmp / "scene.pldn")
    dump = json.loads(subprocess.run([pld_ir.exe, "dump", pkg], capture_output=True, text=True, check=True).stdout)
    nodes, ents = dump["composition"]["nodes"], dump["entities"]
    out = {}
    for f in frames:
        snap = json.loads(subprocess.run([pld_ir.exe, "snapshot", pkg, "--frame", str(f)], capture_output=True,
                                         text=True, check=True).stdout)
        row = []
        for d in (d for st in snap["overlay"]["steps"] for d in st.get("draws", [])):
            k = nodes[ents[d["entity"]]["node"]].get("key")
            k = RENAMED.get(k, k)
            if k is not None and d.get("stroke"):
                row.append([k, round(f32(d["paint"]["value"]["color"]["w"]) * f32(d.get("opacity", "f32:3f800000")),
                                     3)])
        out[f] = row
    return out


def differences(pld_ir, name: str, *, arm, **kw) -> list:
    """Where the frames built on `arm` (None: the default) leave the release's: a frame whose drawn leaves or their order
    differ, and a drawn leaf's stroke opacity off by more than 0.002 at the first, middle or
    last frame of a play. A leaf at opacity 0 draws nothing and is left out on both sides
    (the release keeps a faded-in leaf's first frame and a lagged member past its fade on
    its lists at 0; the engine draws neither)."""
    want = release(name)
    got = built(pld_ir, scene(name, **kw), [f for f, _, _ in want], arm)
    plays: dict = {}  # each play's frames, by the record's play index (adjacent plays share no mark)
    for f, _, k in want:
        plays.setdefault(k, []).append(f)
    marks = {f for fs in plays.values() for f in (fs[0], fs[len(fs) // 2], fs[-1])}
    out = []
    for f, drawn, _ in want:
        drawn = [d for d in drawn if d[1] != 0.0]
        names, opac = [k for k, _ in drawn], dict(drawn)
        g = [d for d in got[f] if d[1] != 0.0]
        if [k for k, _ in g] != names:
            out.append((f, "drawn", [k for k, _ in g], names))
        elif f in marks and any(abs(o - opac[k]) > 0.002 for k, o in g):
            out.append((f, "opacity", g, drawn))
    return out


@pytest.mark.parametrize("fact", sorted(FACTS))
def test_each_release_fact_draws_the_releases_frames(fact, pld_ir, needs_solver) -> None:
    """Every shape of the fact, on the historical replay's arm (solved route)."""
    # The historical clock below still checks the implicit introductions.
    # A native handoff requires declaring the subjects that should fade.
    wrong = {n: d for n in FACTS[fact] if (d := differences(pld_ir, n, arm=LP.MODEL, declared=n == "lagged"))}
    assert not wrong, wrong


def test_disjoint_fades_release_only_the_subjects_declared_on_screen(pld_ir):
    from .test_listpresence import _stop_of

    assert not differences(pld_ir, "lagged", arm=None, declared=True)
    # Replaying a shared cleanup over separate clips used to draw a again at
    # full opacity during b's fade. Neither subject was added in this version.
    assert "member intervals" in (_stop_of(scene("lagged")) or "")
    for arm in (None, LP.MODEL):
        frames = built(pld_ir, scene("lagged"), range(21), arm)
        assert all([key for key, _ in row] == ["bys"] for row in frames.values())


@pytest.mark.parametrize("name", ["first", "succession"])
def test_the_solved_route_draws_the_releases_frames(name, pld_ir, needs_solver) -> None:
    assert not differences(pld_ir, name, arm=LP.MODEL)


@pytest.mark.parametrize("name", ["first", "succession"])
def test_the_windows_route_draws_the_releases_frames(name, pld_ir, windows_route) -> None:
    assert not differences(pld_ir, name, arm=LP.MODEL)


@pytest.mark.parametrize("fact", sorted(FACTS))
def test_manims_frame_clock_draws_the_releases_frames(fact, pld_ir) -> None:
    """Under `frame_clock="manim"` the default is still the replay's arm (C3 AD17 stage C leaves
    the option on it: its two-arm ratchet moves no case from a match), every shape of every fact."""
    wrong = {n: d for n in FACTS[fact] if (d := differences(pld_ir, n, arm=None, frame_clock="manim"))}
    assert not wrong, wrong


@pytest.mark.parametrize("name", _parity(["member_removed_then_owner", "no_frame_remover"]))
def test_the_third_reads_kinds_draw_the_releases_frames(name, pld_ir, needs_solver, remove_class) -> None:
    no_differences(pld_ir, name, arm=LP.MODEL, remove=remove_class)


@pytest.mark.parametrize("name", _parity(REPROS))
def test_a_high_reads_repros_build_and_draw_the_releases_frames(name, pld_ir, needs_solver) -> None:
    """A high read's repros on the historical replay's arm, each against its
    pinned release run: a remover shorter than a frame after a Parallel, after a remover of
    the same object, and after a clean-up's introduction (`SHORT`: the tree's, as on trunk);
    one play's
    animations of unequal run times (one begin in Manim's two phases, `scenelist._CoBegin`);
    a fade's copy beside an introduction (in its source's slot); a replacement in the
    foreground (Manim's `list_update`)."""
    no_differences(pld_ir, name, arm=LP.MODEL)


@pytest.mark.parametrize("name", ["seq_in_parallel", "seq_in_parallel_later"])
def test_a_sequential_nested_in_a_parallel_draws_the_releases_frames(name, pld_ir, needs_solver) -> None:
    """The oracle's s15q pair against their pinned release runs: the release writes the inner
    Sequential as the structural `Succession(group=Group())`, which sets the `Indicate` up
    without adding its subject, first or after a Wait (frames 10 and 20); the model stops
    (`listpresence._unproved`: a group nested in a Parallel is outside its proved set) and the
    tree draws them, as on trunk."""
    from .test_listpresence import _stop_of

    assert "nested in a Parallel" in (_stop_of(scene(name)) or "")
    assert not differences(pld_ir, name, arm=LP.MODEL)


def test_a_parallel_nested_in_a_parallel_draws_the_releases_frames(pld_ir, needs_solver) -> None:
    """The oracle's s15 against its pinned release run: the release writes the inner Parallel
    as the structural `AnimationGroup(group=Group())`, whose play adds that empty group and
    not the `Indicate`'s subject, which the FadeOut before took off; x stays off. The model
    stops (`listpresence._unproved`: a group nested in a Parallel is outside its proved set),
    so the tree draws it, as on trunk."""
    from .test_listpresence import _stop_of

    assert "nested in a Parallel" in (_stop_of(scene("nested_parallel")) or "")
    assert not differences(pld_ir, "nested_parallel", arm=LP.MODEL)


def test_the_short_plays_outcomes(pld_ir, needs_solver) -> None:
    """The four sub-frame shapes' outcomes (C3's ruling D: the tree's, as on trunk), on the
    replay's arm and natively, pinned on their own before their strict xfails: `no_frame_remover`
    refuses in Python (its Indicate's subject never on screen, which the model would have brought
    on, L1); the other three build (the tree coalesces `replaced_then_short`'s visibility, so its
    wire no longer meets AMBIGUOUS_PREDECESSOR), and the native frames differ from the release's
    by exactly the known sub-frame difference (`SHORT_MISSING`)."""
    for arm in (LP.MODEL, None):
        with pytest.raises(ValueError, match="Indicate acts on Circle 'x', which is never on screen"):
            scene("no_frame_remover")._to_wire(arm)
    for name in ("short_after_parallel", "short_then_remover", "replaced_then_short"):
        for arm in (LP.MODEL, None):
            b = pld_ir.build(_OnArm(scene(name), arm), name)
            assert b.returncode == 0, (name, arm, b.stderr)
        known = _known_missing(name, SHORT_MISSING[name])
        assert known and differences(pld_ir, name, arm=None) == known, name


@pytest.mark.parametrize("name", list(SHORT_MISSING))
def test_a_short_shapes_xfail_takes_only_its_known_difference(name, monkeypatch) -> None:
    """The strict xfails of the sub-frame shapes that build: their known difference raises
    `FramesDiffer` (what the xfail takes), and an unrelated difference planted beside it fails
    as a plain AssertionError, so a frame regression cannot hide under the xfail."""
    import sys

    module = sys.modules[__name__]
    known = _known_missing(name, SHORT_MISSING[name])
    assert known  # the release draws the short remover's subject on at least its one frame
    monkeypatch.setattr(module, "differences", lambda pld_ir, n, **kw: list(known))
    with pytest.raises(FramesDiffer):
        no_differences(None, name, arm=LP.MODEL)
    monkeypatch.setattr(module, "differences", lambda pld_ir, n, **kw: [*known, (99, "drawn", ["bys"], ["bys", "x"])])
    with pytest.raises(AssertionError) as e:
        no_differences(None, name, arm=LP.MODEL)
    assert not isinstance(e.value, FramesDiffer)


@pytest.mark.parametrize("name", SHORT)
def test_a_remover_shorter_than_a_frame_is_the_trees_compile(name) -> None:
    """A remover shorter than a frame is outside the model's proved set (C3's ruling D): on the
    replay's arm the model stops on it and the scene is the tree's compile byte for byte (AD17
    binding 2), a refusal of the tree's included (`no_frame_remover`'s Indicate of an object never
    on screen, which the model would have brought on, L1). The native default never runs the
    replay and gives the same outcome."""
    def outcome(arm):
        try:
            return scene(name)._to_wire(arm)
        except Exception as e:  # noqa: BLE001 - a refusal is an outcome
            return type(e).__name__, getattr(e, "code", None), str(e)

    stops: list = []
    real = LP._verdicts
    try:
        LP._verdicts = lambda c, w=None: stops.append(v := real(c, w)) or v
        native = outcome(None)
        assert stops == [], stops  # the native default never runs the replay
        replay = outcome(LP.MODEL)
    finally:
        LP._verdicts = real
    assert len(stops) == 1 and "authored duration is under one frame" in (stops[0].stop or ""), stops
    assert replay == outcome(LP.TREE)
    assert native == replay


@pytest.mark.parametrize("name", NATIVE)
def test_the_native_default_draws_the_releases_frames_where_nothing_is_added_implicitly(name, pld_ir,
                                                                                        needs_solver) -> None:
    """The shapes whose release frames need no implicit add (`NATIVE`), on the default clock's
    native presence: what is on stays in place, introductions come on in their play's order, and
    the group shapes the replay stops on are drawn as the release draws them."""
    assert not differences(pld_ir, name, arm=None)
