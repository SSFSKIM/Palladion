"""A `ReplacementTransform`'s source used again after the play (`REPLACED_SOURCE_REUSED`,
`morph/reuse.py`): refused by name on both frame clocks where Manim draws the source in the
target's shape and the build would draw it as made; the remedy the message names builds as
worded and draws Manim 0.20.1's frames (`goldens/replaced_source.json`); and the scenes in
which Manim draws the source as this build does still build.

The refused scenes are the oracle's three cases that showed the difference (v1-8, v1-19 and
v1-60 of oracle v1.3, spelled as its grammar spells them) and the owner's S13_Rewind shape."""

from __future__ import annotations

import json
import re
from pathlib import Path

import numpy as np
import pytest

from palladion import (PI, RED, RIGHT, UP, WHITE, Circle, Dot, FadeIn, FadeOut, Indicate, ReplacementTransform,
                       Square, Triangle, VGroup)
from palladion.animation import Add
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import ease_in_quad
from palladion.timeline import Parallel, Scene, Sequential, Wait

from . import golden

CLOCKS = ("exact", "manim")
PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
GOLDEN = json.loads((PARITY / "goldens" / "replaced_source.json").read_text())
FILE = Path(__file__).name


def _reads():
    import importlib.util

    spec = importlib.util.spec_from_file_location("replaced_source_reads", PARITY / "replaced_source_reads.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


READS = _reads()


def _case(prefix: str) -> dict:
    case, = [c for c in GOLDEN["cases"] if c["name"].startswith(prefix)]
    return case


def _refused(scene) -> DiagnosticError:
    with pytest.raises(DiagnosticError) as e:
        scene.to_wire()
    assert e.value.code == "REPLACED_SOURCE_REUSED", str(e.value)
    return e.value


# -- the oracle's pool and its three cases ---------------------------------------------------
def _pool():
    o = {"x": Dot([0.0, 0.0, 0.0], key="x"), "g0": Dot([1.0, 1.0, 0.0], key="g0"),
         "g1": Dot([1.0, -1.0, 0.0], key="g1"), "y": Dot([-2.0, -1.0, 0.0], key="y"),
         "w": Dot([0.0, -2.0, 0.0], key="w"), "a": Square(key="a").move_to([-3.0, 1.0, 0.0]),
         "b": Circle(key="b").move_to([3.0, 1.0, 0.0]), "c": Triangle(key="c").move_to([0.0, 2.0, 0.0]),
         "z": Dot([2.0, 2.0, 0.0], key="z")}
    o["g"] = VGroup(o["g0"], o["g1"])
    return o


def _v1_8(clock):
    o = _pool()
    s = Scene(fps=10, frame_clock=clock)
    s.add(*(o[n] for n in "xgyabzw"))
    a, b, c, z = (o[n] for n in "abcz")
    reuse = ReplacementTransform(z, a, run_time=0.35, key="m3")
    s.timeline = Sequential(ReplacementTransform(a, b, run_time=1.0, key="m0"),
                            ReplacementTransform(b, c, run_time=1.0, key="m1"),
                            ReplacementTransform(c, z, run_time=0.05, key="m2"), reuse,
                            ReplacementTransform(a, b, run_time=1.3, key="m4"), Wait(run_time=1.0),
                            z.animate(run_time=0.5).set_color(RED), Wait(1.0))
    return s, reuse, "the Square 'a' made at", "its target"


def _v1_19(clock):
    o = _pool()
    s = Scene(fps=60, frame_clock=clock)
    s.add(*(o[n] for n in "xyabczw"))
    a, b, c, z = (o[n] for n in "abcz")
    reuse = ReplacementTransform(z, a, run_time=0.5, key="m3")
    s.timeline = Sequential(ReplacementTransform(a, b, run_time=0.77, key="m0"),
                            ReplacementTransform(b, c, run_time=0.77, key="m1"),
                            ReplacementTransform(c, z, run_time=0.35, key="m2"), reuse,
                            ReplacementTransform(a, b, run_time=0.5, key="m4"), FadeOut(o["x"], run_time=1.0),
                            Wait(1.0))
    return s, reuse, "the Square 'a' made at", "its target"


def _v1_60(clock):
    o = _pool()
    s = Scene(fps=30, frame_clock=clock)
    s.add(*(o[n] for n in "xgyazw"))
    a, b, c, z = (o[n] for n in "abcz")
    reuse = Add(c)
    s.timeline = Sequential(ReplacementTransform(a, b, run_time=0.35, key="m0"),
                            ReplacementTransform(b, c, run_time=0.35, key="m1"),
                            ReplacementTransform(c, z, run_time=2.05, key="m2"), reuse, Wait(run_time=0.35),
                            Wait(1.0))
    return s, reuse, "the Triangle 'c' made at", "what it puts on screen"


# -- the owner's S13_Rewind shape --------------------------------------------------------------
AT = [-0.6, -2.3, 0.0]


def _icons():
    """The owner's play_icon(scale=0.2) and rewind_icon(scale=0.2), both at AT."""
    g_icon = Triangle(color=WHITE, fill_opacity=1, stroke_width=0).rotate(-PI / 2).scale(0.2).move_to(AT)
    t1 = Triangle(color=WHITE, fill_opacity=1, stroke_width=0).rotate(PI / 2)
    t2 = t1.copy()
    g_rew = VGroup(t1, t2).arrange(RIGHT, buff=-0.25).scale(0.2).move_to(AT)
    return g_icon, g_rew


def _s13(clock, *, remedy: bool = False):
    """FadeIn(g_icon), ReplacementTransform(g_icon, g_rew), then other.animate.shift(UP) beside
    ReplacementTransform(g_rew, g_icon), then FadeOut(VGroup(other, g_icon)); with the remedy,
    a copy of g_rew made before the timeline stands for g_icon after the first replacement."""
    g_icon, g_rew = _icons()
    other = Dot([2.0, 0.0, 0.0])
    later = g_rew.copy() if remedy else g_icon
    s = Scene(fps=10, frame_clock=clock)
    s.add(other)
    back = ReplacementTransform(g_rew, later, run_time=1.4, rate_func=ease_in_quad)
    s.timeline = Sequential(FadeIn(g_icon, run_time=0.6), ReplacementTransform(g_icon, g_rew, run_time=0.3),
                            Parallel(other.animate(run_time=1.4, rate_func=ease_in_quad).shift(UP), back),
                            FadeOut(VGroup(other, later)), Wait(0.1))
    return s, back, "the Triangle made at", "its target"


@pytest.mark.parametrize("clock", CLOCKS)
@pytest.mark.parametrize("build", [_v1_8, _v1_19, _v1_60, _s13], ids=["v1-8", "v1-19", "v1-60", "S13_Rewind"])
def test_a_source_used_after_its_replacement_is_refused_by_name(build, clock) -> None:
    scene, reuse, source, role = build(clock)
    e = _refused(scene)
    assert (e.file, e.line) == reuse.site, "refused at the line of the use"
    text = str(e)
    assert source in text and role in text and "after that play" in text, text
    assert "Manim draws" in text and "this build would draw it as made" in text, text
    assert "SDK" not in text and not re.search(r"\b(V[0-9]+|C3|AD[0-9]+|lane|plan|spec)\b", text), text


@pytest.mark.parametrize("clock", CLOCKS)
def test_the_group_that_holds_the_source_is_a_use_of_it(clock) -> None:
    """The owner's FadeOut(VGroup(..., g_icon, ...)) after the first replacement alone: the
    group made of the source, never on the scene, holds it in the target's shape in Manim."""
    g_icon, g_rew = _icons()
    other = Dot([2.0, 0.0, 0.0])
    s = Scene(fps=10, frame_clock=clock)
    s.add(other)
    fade = FadeOut(VGroup(other, g_icon))
    s.timeline = Sequential(FadeIn(g_icon), ReplacementTransform(g_icon, g_rew, run_time=0.3), fade)
    e = _refused(s)
    assert (e.file, e.line) == fade.site and "which holds the Triangle made at" in str(e), str(e)


def _remedy_of(e: DiagnosticError) -> str:
    return str(e).split("this build would draw it as made. ", 1)[1].split(" Fix: ", 1)[0]


def test_the_s13_message_names_the_copy_of_the_target_and_the_literal_remedy_draws_manims_frames(pld_ir,
                                                                                                tmp_path) -> None:
    """The remedy as the message words it (a copy of g_rew made with .copy() before the
    timeline, given in place of g_icon in this use and every later one) builds, and every
    frame draws what Manim 0.20.1 draws of the scene as written, read by read."""
    e = _refused(_s13("manim")[0])
    remedy = _remedy_of(e)
    assert re.fullmatch(rf"Make a copy of the VGroup made at {FILE}:\d+ with \.copy\(\) before the timeline, and "
                        rf"give the copy in place of the Triangle made at {FILE}:\d+ in this use and every later "
                        r"one\.", remedy), remedy
    scene = _s13("manim", remedy=True)[0]
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    want = _case("S13_Rewind shape, as written")
    _same_frames(ev, want)


def test_a_target_moved_before_the_replacement_gives_the_rule_and_names_no_copy() -> None:
    """A copy made before the timeline is the target as made, not as it stands when the
    replacement begins: the message states the property and names no concrete copy."""
    a, b = Square(), Circle().move_to([2.0, 0.0, 0.0])
    s = Scene(fps=30)
    s.add(a, b)
    s.timeline = Sequential(b.animate.shift(UP), ReplacementTransform(a, b), FadeOut(a))
    remedy = _remedy_of(_refused(s))
    assert ".copy()" not in remedy and "made before the timeline" not in remedy, remedy
    assert remedy.startswith("In place of the Square made at") and "use a copy of the Circle made at" in remedy, remedy
    assert "as it stands when the ReplacementTransform at" in remedy and ".animate.shift(...)" in remedy, remedy


def test_the_remedy_keeps_the_sources_z_index_where_the_two_differ() -> None:
    a, b = Square().set_z_index(2), Circle()
    s = Scene(fps=30)
    s.add(a)
    s.timeline = Sequential(ReplacementTransform(a, b), Indicate(a))
    remedy = _remedy_of(_refused(s))
    assert "with .copy() before the timeline, with its z_index set to 2 (the Square made at" in remedy, remedy


# -- the scenes Manim draws as this build does (never fewer than main) ---------------------------
@pytest.mark.parametrize("clock", CLOCKS)
def test_a_source_not_used_again_builds(clock) -> None:
    a, b, c = Square(), Circle(), Triangle()
    s = Scene(fps=30, frame_clock=clock)
    s.add(a)
    s.timeline = Sequential(Indicate(a), ReplacementTransform(a, b), ReplacementTransform(b, c), FadeOut(c))
    s.to_wire()


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_source_made_again_under_its_name_builds(clock) -> None:
    """Manim's idiom: the name bound to a new object after the play; this is that object."""
    a, b = Square(), Circle()
    s = Scene(fps=30, frame_clock=clock)
    s.add(a)
    first = ReplacementTransform(a, b)
    a = Square().move_to([2.0, 0.0, 0.0])  # made again
    s.timeline = Sequential(first, FadeIn(a), a.animate.shift(UP), ReplacementTransform(b, a))
    s.to_wire()


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_source_removed_and_never_read_builds(clock, monkeypatch) -> None:
    from palladion.timeline.tests import remove_standin

    Remove = remove_standin.install(monkeypatch)
    a, b = Square(), Circle()
    s = Scene(fps=30, frame_clock=clock)
    s.add(a)
    s.timeline = Sequential(ReplacementTransform(a, b), Remove(a), Wait(1.0))
    s.to_wire()


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_copy_of_the_source_made_before_the_play_builds(clock) -> None:
    a, b = Square(), Circle()
    kept = a.copy()
    s = Scene(fps=30, frame_clock=clock)
    s.add(a)
    s.timeline = Sequential(ReplacementTransform(a, b), FadeIn(kept))
    s.to_wire()


def test_a_source_and_target_made_alike_build_and_draw_manims_frames(pld_ir, tmp_path) -> None:
    """Manim's morph leaves a source as it was where the target is drawn alike when the play
    begins: the fade of the source after it draws Manim's frames."""
    a = Square(side_length=1.0).move_to([1.0, 1.0, 0.0])
    b = a.copy()
    s = Scene(fps=10, frame_clock="manim")
    s.add(a)
    s.timeline = Sequential(ReplacementTransform(a, b), FadeOut(a), Wait(0.1))
    _same_frames(golden.Evaluated(pld_ir, s, tmp_path), _case("a source and a target made alike"))


def test_two_alike_but_one_unreadable_is_refused_naming_the_read() -> None:
    from palladion import ValueTracker

    a = Square()
    b = a.copy()
    b.node.fill_opacity = ValueTracker(0.0).live.get_value()
    s = Scene(fps=30)
    s.add(a)
    s.timeline = Sequential(ReplacementTransform(a, b), FadeOut(a))
    text = str(_refused(s))
    assert "This build cannot tell whether the two are drawn alike when that play begins: the fill_opacity of " \
           "the Square made at" in text, text


# -- frames against the golden -------------------------------------------------------------------
def _drawn(ev, frame: int) -> list:
    """`(points, style, True)` of each node the frame draws: on screen with its owners, with
    geometry, in the scene's coordinates (golden's layout), and its paint as drawn."""
    at = ev.frames[frame]
    by_id = {n["id"]: n for n in ev.nodes}
    out = []
    for n in ev.nodes:
        f = at[str(n["id"])]
        p, on = n["parent"], bool(f["visible"])
        while on and p in by_id:
            on = bool(at[str(p)]["visible"])
            p = by_id[p]["parent"]
        if not on or not f.get("geometry") or f["geometry"]["kind"] not in ("PathResource", "Path"):
            continue
        key = f"#{n['id']}"
        ev.ids.setdefault(key, str(n["id"]))
        out.append((ev.points(key, frame), ev.style(key, frame), True))
    return out


def _same_frames(ev, case: dict) -> None:
    """Every frame Manim writes of `case` against the build's: read k < n of a play of n
    frames is the play's frame k; the read after the last play, the frame after it (the
    scene's closing wait). A read after an earlier play is no frame of Manim's: the next
    play's first frame is drawn after its own begin (what it adds is on screen there)."""
    first = 0
    checked = 0
    last = len(case["runs"]) - 1
    for p, run in enumerate(case["runs"]):
        rows = READS.reads(run)
        for k, members in enumerate(rows if p == last else rows[:-1]):
            frame = first + k
            want, got = READS.picture(members), READS.picture(_drawn(ev, frame))
            assert len(got) == len(want), f"play {p}, read {k} (frame {frame}): {len(got)} drawn, Manim {len(want)}"
            for i, ((gp, gs), (wp, ws)) in enumerate(zip(got, want, strict=True)):
                where = f"play {p}, read {k} (frame {frame}), member {i}"
                assert gp.shape == wp.shape, f"{where}: {gp.shape} points, Manim {wp.shape}"
                np.testing.assert_allclose(gp, wp, rtol=0, atol=1e-6, err_msg=where)
                np.testing.assert_allclose(gs[3], ws[3], rtol=0, atol=1e-6, err_msg=f"{where}: fill opacity")
                if ws[3] > 0:
                    np.testing.assert_allclose(gs[:3], ws[:3], rtol=0, atol=1e-6, err_msg=f"{where}: fill colour")
            checked += 1
        first += run["frames"]
    assert checked == sum(r["frames"] for r in case["runs"]) + 1 <= len(ev.frames)
