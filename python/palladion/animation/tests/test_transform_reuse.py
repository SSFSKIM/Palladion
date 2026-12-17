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

from palladion import (BLUE, DOWN, GREEN, LEFT, PI, RED, RIGHT, UP, UR, WHITE, Circle, Dot, FadeIn, FadeOut, Indicate,
                       ReplacementTransform, Square, Triangle, VGroup)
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
    # the one-member icon faces a group of two: Manim pushes its points (named as unproved), and at
    # the terminal alpha 1 the copy of the target draws what Manim leaves
    assert re.search(rf"(^|\. )Make a copy of the VGroup made at {FILE}:\d+ with \.copy\(\) before the timeline, and "
                     rf"give the copy in place of the Triangle made at {FILE}:\d+ in this use and every later "
                     r"one\.$", remedy), remedy
    scene = _s13("manim", remedy=True)[0]
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    want = _case("S13_Rewind shape, as written")
    _same_frames(ev, want)


def test_a_target_moved_before_the_replacement_names_no_copy() -> None:
    """A copy made before the timeline is the target as made, not as it stands when the
    replacement begins: no form is offered."""
    a, b = Square(), Circle().move_to([2.0, 0.0, 0.0])
    s = Scene(fps=30)
    s.add(a, b)
    s.timeline = Sequential(b.animate.shift(UP), ReplacementTransform(a, b), FadeOut(a))
    assert _remedy_of(_refused(s)) == "No form of this builds yet."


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
    assert re.search(rf" This build cannot prove that Manim's morph leaves it as it was: the fill_opacity of the "
                     rf"Square made at {FILE}:\d+, which is not a number this build knows\. Make a copy of the "
                     rf"Square made at {FILE}:\d+ with \.copy\(\)", text), text  # alpha 1: the copy stands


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


# -- the boundary: what is admitted, what is refused and why (`goldens/replaced_source_rows.json`) --
ROWS = {c["name"]: c for c in json.loads((PARITY / "goldens" / "replaced_source_rows.json").read_text())["cases"]}
PX = 1920 / (8 * 16 / 9)  # px a unit at 1920 wide: Manim's frame is 14.2222 units wide


def _polyline(points) -> tuple:
    """A path's curves as a polyline, each Bézier at 33 points: (vertices, segment starts,
    segment ends). A straight edge is exact; a curve's chord error is far below a pixel."""
    c = np.asarray(points, dtype=float).reshape(-1, 4, 3)
    t = np.linspace(0.0, 1.0, 33)[:, None]
    b = np.stack([(1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t ** 2, t ** 3], axis=1)[..., 0]
    pts = np.einsum("nk,ckd->cnd", b, c)
    return pts.reshape(-1, 3), pts[:, :-1].reshape(-1, 3), pts[:, 1:].reshape(-1, 3)


def _to(v, s0, s1) -> np.ndarray:
    """Each vertex's distance to the nearest segment."""
    d = s1 - s0
    dd = np.einsum("md,md->m", d, d)
    w = v[:, None, :] - s0[None, :, :]
    t = np.clip(np.einsum("nmd,md->nm", w, d) / np.where(dd > 0, dd, 1.0), 0.0, 1.0)
    return np.linalg.norm(w - t[..., None] * d[None], axis=-1).min(axis=1)


def _apart(a, b) -> float:
    """The largest distance, in px, from either path's polyline vertices to the other's
    polyline: one curve held as more or fewer Béziers (Manim's alignment subdivides) is the
    same curve. Vertices against the other's polyline, not samples against samples, which
    read a subdivided edge's samples as off by up to half a sample's spacing."""
    pa, pb = _polyline(a), _polyline(b)
    return float(max(_to(pa[0], pb[1], pb[2]).max(), _to(pb[0], pa[1], pa[2]).max())) * PX


def _paint_off(got, want) -> list:
    """The paint components (fill RGBA, stroke RGBA, stroke width) off by more than 1/255:
    the fill's opacity always, at 0 too, and its colour where either side's fill shows; the
    stroke's opacity and width where either side's stroke has a width, and its colour where
    either side's stroke shows."""
    keys = [3, *((0, 1, 2) if want[3] > 0 or got[3] > 0 else ())]
    if want[8] > 0 or got[8] > 0:
        keys += [7, 8, *((4, 5, 6) if want[7] > 0 and want[8] > 0 or got[7] > 0 and got[8] > 0 else ())]
    return [k for k in sorted(keys) if abs(got[k] - want[k]) > 1 / 255]


def test_paint_at_opacity_0_on_one_side_differs() -> None:
    """Manim's fill held at 0 while the build's ramps to 0.35 (the shape of a row the comparator
    once scored as a match): a difference, as is a stroke shown on one side only; paint that
    shows on neither side is not compared."""
    shown = [1.0, 1.0, 1.0, 0.0, 1.0, 1.0, 1.0, 1.0, 4.0]
    assert _paint_off([1.0, 1.0, 1.0, 0.35, *shown[4:]], shown) == [3]
    assert _paint_off(shown, [1.0, 1.0, 1.0, 0.35, *shown[4:]]) == [3]
    assert _paint_off([*shown[:7], 0.0, 4.0], shown) == [7]
    assert _paint_off([*shown[:8], 0.0], shown) == [8]
    assert _paint_off([0.0, 0.5, 0.0, 0.0, *shown[4:]], shown) == []  # a fill at 0 on both: its colour unseen


def _painted(ev, frame: int) -> list:
    """`(points, style)` of each path the build draws at `frame` whose paint shows, in paint
    order: siblings by their evaluated z_index (ranks folded in), a node before its members."""
    at = ev.frames[frame]
    kids: dict = {}
    for n in ev.nodes:
        kids.setdefault(n["parent"], []).append(n)

    def z(n):
        v = at[str(n["id"])]["properties"].get("z_index")
        return float.fromhex(v[0]) if v else 0.0

    out = []

    def walk(parent):
        for n in sorted(kids.get(parent, ()), key=z):
            f = at[str(n["id"])]
            if not f["visible"]:
                continue
            g = f.get("geometry")
            if g and g["kind"] in ("PathResource", "Path"):
                key = f"#{n['id']}"
                ev.ids.setdefault(key, str(n["id"]))
                s = ev.style(key, frame)
                if s[3] > 0 or (s[7] > 0 and s[8] > 0):
                    out.append((ev.points(key, frame), s))
            walk(n["id"])

    by_id = {n["id"] for n in ev.nodes}
    for root in sorted({n["parent"] for n in ev.nodes if n["parent"] not in by_id}):
        walk(root)
    return out


def _like_manim(ev, case: dict, *, ordered: bool = False) -> None:
    """Every picture the golden keeps of `case` (each play's first, middle and last frame,
    and the scene after the last play) against the build's frame there: as many paths, each
    within 1 px of its pair and its paint within 1/255. Paired in paint order where `ordered`,
    else as the one assignment that puts the fewest paint differences first, then the least
    summed distance (paths drawn at one centre are not mispaired)."""
    from scipy.optimize import linear_sum_assignment

    first = np.cumsum([0, *case["plays"]])
    assert len(ev.frames) > first[-1], f"{len(ev.frames)} frames, Manim's plays {case['plays']}"
    for kept in case["kept"]:
        frame = int(first[kept["play"]] + kept["read"])
        where = f"{case['name']}: play {kept['play']}, read {kept['read']} (frame {frame})"
        want = [(READS.decode(m["points"]), READS.decode(m["style"])) for m in kept["members"]]
        got = _painted(ev, frame)
        assert len(got) == len(want), f"{where}: {len(got)} paths drawn, Manim {len(want)}"
        if not want:
            continue
        geo = np.array([[_apart(g[0], w[0]) for g in got] for w in want])
        off = [[_paint_off(g[1], w[1]) for g in got] for w in want]
        if ordered:
            pairs = [(i, i) for i in range(len(want))]
        else:
            cost = np.array([[1000.0 * len(off[i][j]) + geo[i, j] for j in range(len(got))] for i in range(len(want))])
            pairs = list(zip(*linear_sum_assignment(np.minimum(cost, 1e12)), strict=True))
        for i, j in pairs:
            assert geo[i, j] <= 1.0 and not off[i][j], \
                f"{where}, Manim's member {i}: {geo[i, j]:.2f} px apart, paint components {off[i][j]} off"


def _corpus(name: str, clock: str):
    """A recorded case of the scene-list corpus, as the corpus writes it, on `clock`."""
    from palladion.timeline.tests import base_outcomes as B

    row = B.sources()[name]
    src = row["source"].replace("TL.Scene(fps=30)", f"TL.Scene(fps=30, frame_clock={clock!r})")
    src += "\nfor _n in _leaves:\n    globals()[_n].node.key = _n\n"  # keyed as base_outcomes keys them
    ns: dict = {"_leaves": row["leaves"]}
    exec(compile(src, f"<{name}>", "exec"), ns)  # noqa: S102  the corpus's own source
    return ns["s"]


def _scene(clock: str, *on, foreground=()) -> Scene:
    s = Scene(fps=30, frame_clock=clock)
    s.add(*on)
    for m in foreground:
        s.add_foreground_mobject(m)
    return s


def _u2(clock, *, alike: bool, wait: bool = True):
    """A member of the source listed on its own (`add(g, x0)`), the source replaced, then a wait."""
    x0, x1 = Square(), Triangle().shift(RIGHT * 2)
    g = VGroup(x0, x1)
    t = VGroup(Square() if alike else Circle(), Triangle().shift(RIGHT * 2))
    s = _scene(clock, g, x0)
    s.timeline = Sequential(ReplacementTransform(g, t), *([Wait(1)] if wait else []))
    return s


def _foreground(clock):
    a, b = Square(), Circle()
    s = _scene(clock, a, foreground=[a])
    s.timeline = Sequential(ReplacementTransform(a, b), Wait(1))
    return s


def _follower(clock, *, wait: bool = True):
    a, b, dot = Square(), Circle(radius=2), Dot()
    dot.always.next_to(a, UP)
    s = _scene(clock, a, dot)
    s.timeline = Sequential(ReplacementTransform(a, b), *([Wait(1)] if wait else []))
    return s


def _captured(clock, *, copy: bool):
    """A value read from the source after the play (Manim reads it when the next play is
    made: here a `.live` value, captured when the move begins), or from a copy made before."""
    a, b, dot = Square(), Circle(radius=2), Dot()
    kept = a.copy()
    s = _scene(clock, a, dot)
    s.timeline = Sequential(ReplacementTransform(a, b),
                            dot.animate.move_to(kept.get_top() if copy else a.live.get_top()))
    return s


def _there_and_back(clock, *, fewer: bool):
    from palladion.rate import there_and_back

    a, b = (Circle(), Square()) if fewer else (Square(), Circle())
    s = _scene(clock, a)
    s.timeline = Sequential(ReplacementTransform(a, b, rate_func=there_and_back), FadeOut(a))
    return s


def _push(clock, *, remedy: bool = False):
    a = Square()
    t = VGroup(a.copy())
    later = t.copy() if remedy else a
    s = _scene(clock, a)
    s.timeline = Sequential(ReplacementTransform(a, t), later.animate.set_stroke(color=RED, family=False))
    return s


def _tfc_then_tms(clock):
    from palladion.morph import TransformFromCopy, TransformMatchingShapes

    x, t = Circle(), Square()
    src = Square()
    u = VGroup(Square(), Triangle().shift(RIGHT * 2))
    s = _scene(clock, x, src)
    s.timeline = Sequential(TransformFromCopy(x, t), ReplacementTransform(src, t), TransformMatchingShapes(src, u))
    return s


def _paint(clock, *, remedy: bool = False):
    a = Square(color=RED)
    b = Square(color=BLUE)
    later = b.copy() if remedy else a
    s = _scene(clock, a)
    s.timeline = Sequential(ReplacementTransform(a, b), FadeOut(later))
    return s


def _pad(clock, *, remedy: bool = False):
    g = VGroup(Square(), Circle().shift(RIGHT * 2))
    t = VGroup(Square())
    later = t.copy() if remedy else g
    s = _scene(clock, g)
    s.timeline = Sequential(ReplacementTransform(g, t), FadeIn(later))
    return s


def _order(clock, *, remedy: bool = False):
    """Overlapping paints: a red square replaced by a blue circle, a green square over both,
    then the source indicated (Manim adds it back last, over the green)."""
    sq = Square(fill_opacity=1, color=RED)
    t = Circle(fill_opacity=1, color=BLUE)
    green = Square(fill_opacity=1, color=GREEN).shift(RIGHT * 0.8)
    later = t.copy() if remedy else sq
    s = _scene(clock, sq, green)
    s.timeline = Sequential(ReplacementTransform(sq, t), Indicate(later))
    return s


def _cannot(text: str) -> str:
    """What the message says this build cannot prove, else ''."""
    m = re.search(r" This build cannot prove that Manim's morph leaves it as it was: (.*?)\. (No form|Make a copy)",
                  text)
    return m.group(1) if m else ""


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_member_listed_on_its_own_is_refused_unless_its_pair_is_alike(clock) -> None:
    """U2: Manim's clean-up swaps the group alone, so a member listed on its own stays drawn,
    in its pair's shape. Not alike: refused, naming the member and how it is listed."""
    e = _refused(_u2(clock, alike=False))
    assert re.search(rf"the Square made at {FILE}:\d+, a member of the VGroup made at {FILE}:\d+, is still drawn after "
                     r"that play, on the lists on its own or in another group: Manim's clean-up swaps", str(e)), str(e)
    assert _remedy_of(e) == "No form of this builds yet.", str(e)
    _u2(clock, alike=True).to_wire()


def test_a_member_listed_on_its_own_and_alike_draws_manims_frames(pld_ir, tmp_path) -> None:
    _like_manim(golden.Evaluated(pld_ir, _u2("manim", alike=True), tmp_path), ROWS["u2 alike"])


@pytest.mark.parametrize("clock", CLOCKS)
def test_the_source_on_the_foreground_too_is_refused(clock) -> None:
    """U2: the foreground lists the source again; the replace takes its first entry only."""
    e = _refused(_foreground(clock))
    assert "is still drawn after that play, listed twice (the foreground too)" in str(e), str(e)


@pytest.mark.parametrize("clock", CLOCKS)
def test_only_a_frame_after_the_clean_up_makes_a_listing_or_a_live_read_a_use(clock) -> None:
    """I3: with nothing played after the replacement, no frame shows what the clean-up left."""
    _u2(clock, alike=False, wait=False).to_wire()
    _follower(clock, wait=False).to_wire()


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_follower_of_the_source_after_the_play_is_refused(clock) -> None:
    """U4: an `always` placement reads the source at every later frame; Manim's updater reads
    it in the target's shape."""
    e = _refused(_follower(clock))
    assert re.search(rf"an expression that Dot holds reads the Square made at {FILE}:\d+ \(a live read of its "
                     r"anchor_box\) while that play runs, and the frames after it show what it read\.", str(e)), str(e)


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_value_captured_from_the_source_after_the_play_is_refused(clock) -> None:
    e = _refused(_captured(clock, copy=False))
    assert re.search(rf"'s clip on Dot reads the Square made at {FILE}:\d+ \(.*\) at frames after that play",
                     str(e)), str(e)


def test_a_value_read_from_a_copy_made_before_the_plays_draws_manims_frames(pld_ir, tmp_path) -> None:
    """U4 tells a copy made before the timeline from the source: the copy is never replaced."""
    _like_manim(golden.Evaluated(pld_ir, _captured("manim", copy=True), tmp_path), ROWS["captured copy"])


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_push_of_the_sources_points_is_refused_as_unproved(clock) -> None:
    """C1: a member with points facing a group: Manim pushes the source's points into a new
    member, so its own stroke then strokes nothing."""
    e = _refused(_push(clock))
    assert "Manim's alignment moves the own points of a member" in _cannot(str(e)), str(e)


@pytest.mark.parametrize("clock", CLOCKS)
def test_an_end_aligned_by_an_earlier_morph_is_refused_as_unproved(clock) -> None:
    """C2: TransformFromCopy leaves its target subdivided; the replacement passes that on to
    a source drawn alike, whose points TransformMatchingShapes keys on."""
    e = _refused(_tfc_then_tms(clock))
    assert re.fullmatch(rf"the TransformFromCopy at {FILE}:\d+ aligns the Square made at {FILE}:\d+ with another "
                        r"family before that play, and Manim keeps that alignment, which this build does not track",
                        _cannot(str(e))), str(e)
    assert _remedy_of(e).endswith("No form of this builds yet."), str(e)


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_transform_from_copy_of_the_source_aligns_only_its_copy(clock) -> None:
    """TransformFromCopy morphs a copy of its source: the source keeps its points, so an
    identity replacement after it is admitted."""
    from palladion.morph import TransformFromCopy

    a, x = Square(), Circle().shift(RIGHT * 2)
    b = a.copy()
    s = _scene(clock, a)
    s.timeline = Sequential(TransformFromCopy(a, x), ReplacementTransform(a, b), FadeOut(a))
    s.to_wire()


@pytest.mark.parametrize("clock", CLOCKS)
@pytest.mark.parametrize("build", [_paint, _pad], ids=["paint", "pad"])
def test_paint_or_member_counts_that_differ_are_refused_with_the_copy(build, clock) -> None:
    e = _refused(build(clock))
    assert not _cannot(str(e)) and _remedy_of(e).startswith("Make a copy of the "), str(e)


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_morph_whose_rate_ends_at_0_is_admitted_unless_it_adds_curves(clock) -> None:
    """I6: Manim's morph ends where it began, but its alignment subdivides the side with fewer
    curves: a circle into a square leaves the circle as it was; a square into a circle leaves
    the square subdivided, which a later morph of it reads."""
    _there_and_back(clock, fewer=True).to_wire()
    e = _refused(_there_and_back(clock, fewer=False))
    assert "Manim's alignment adds curves to the Square made at" in _cannot(str(e)), str(e)
    assert _remedy_of(e).endswith("No form of this builds yet."), str(e)


def test_a_morph_whose_rate_ends_at_0_draws_manims_frames(pld_ir, tmp_path) -> None:
    _like_manim(golden.Evaluated(pld_ir, _there_and_back("manim", fewer=True), tmp_path),
                ROWS["there and back, fewer points"])


@pytest.mark.parametrize("build, case, ordered", [
    (_order, "order as written", True), (_paint, "paint", False), (_pad, "pad", False), (_push, "push", False)],
    ids=["order", "paint", "pad", "push"])
def test_the_copy_the_message_names_draws_manims_frames(build, case, ordered, pld_ir, tmp_path) -> None:
    """The remedy as worded (a copy of the target made before the timeline, given in place of
    the source) draws what Manim draws of the scene as written: with overlapping paints, in
    Manim's paint order."""
    remedy = _remedy_of(_refused(build("manim")))
    assert re.search(rf"(^|\. )Make a copy of the \w+ made at {FILE}:\d+ with \.copy\(\) before the timeline, and "
                     rf"give the copy in place of the \w+ made at {FILE}:\d+ in this use and every later one\.$",
                     remedy), remedy
    _like_manim(golden.Evaluated(pld_ir, build("manim", remedy=True), tmp_path), ROWS[case], ordered=ordered)


@pytest.mark.parametrize("name", ["own0408", "own0710", "own0748"])
def test_recorded_identity_replacements_draw_manims_frames(name, pld_ir, tmp_path) -> None:
    _like_manim(golden.Evaluated(pld_ir, _corpus(name, "manim"), tmp_path), ROWS[name])


@pytest.mark.parametrize("name, why", [
    ("own0774", "is still drawn after that play, on the lists on its own"),
    ("gen0076", "this build would draw it as made."),
    ("own0281", "Manim's alignment moves the own points of a member")])
def test_recorded_cases_refused_name_what_refuses_them(name, why) -> None:
    for clock in CLOCKS:
        e = _refused(_corpus(name, clock))
        assert why in str(e), str(e)


@pytest.mark.parametrize("clock", CLOCKS)
def test_the_source_put_on_screen_at_its_replacements_clean_up_is_refused(clock) -> None:
    """The scene of M1b's CE row add_at_replacement_end (`generators/m1b_served_release.py`):
    a on the scene at -2, replaced by b at 2, then put on screen at the clean-up's instant.
    Manim draws [b, a] with a in b's shape from frame 20; this build would draw a as made."""
    from palladion.rate import linear

    a, b = Dot([-2.0, 0.0, 0.0]), Dot([2.0, 0.0, 0.0])
    s = _scene(clock, a)
    s.fps = 10
    add = Add(a)
    s.timeline = Sequential(Wait(1), ReplacementTransform(a, b, run_time=1, rate_func=linear), add, Wait(1))
    e = _refused(s)
    assert (e.file, e.line) == add.site and "after that play, as what it puts on screen" in str(e), str(e)


# I3 and the live reads at the play's own frames (a branch beside it, a read its clip captures).
def test_a_branch_that_ends_with_the_play_shows_no_frame_after_its_clean_up() -> None:
    """A member listed on its own, the replacement beside a wait of its own length: no frame
    follows the clean-up (admitted); one frame longer, one does (refused)."""
    for extra, refused in ((0, False), (1 / 30, True)):
        x0, x1 = Square(), Triangle().shift(RIGHT * 2)
        g = VGroup(x0, x1)
        s = _scene("exact", g, x0)
        s.timeline = Parallel(ReplacementTransform(g, VGroup(Circle(), Triangle().shift(RIGHT * 2))), Wait(1 + extra))
        if refused:
            assert "is still drawn after that play" in str(_refused(s))
        else:
            s.to_wire()


def test_a_read_beside_the_play_counts_only_once_past_its_clean_up() -> None:
    """A value an Indicate of a group holding the source captures when it begins beside the
    replacement is read before the clean-up (admitted); a move beside it that reads the source
    from the play's end on reads it after (refused)."""
    a, b, c, dot = Square(), Circle(radius=2), Triangle().shift(RIGHT * 3), Dot().shift(DOWN * 3)
    s = _scene("exact", a, c)
    s.timeline = Sequential(Parallel(Indicate(VGroup(a, c)), ReplacementTransform(a, b)), Wait(1))
    s.to_wire()
    a, b, dot = Square(), Circle(radius=2), Dot().shift(DOWN * 3)
    s = _scene("exact", a, dot)
    s.timeline = Parallel(ReplacementTransform(a, b), Sequential(Wait(1), dot.animate.move_to(a.live.get_top())))
    assert " at frames after that play" in str(_refused(s))


# A push onto an equal member (C-push): what draws as Manim does, and what does not.
def _push_alike(clock):
    x, dot, mark = Square(), Dot(), Dot(color=RED).shift(LEFT * 4)
    dot.always.next_to(x, UP)
    s = _scene(clock, x, dot, mark)
    s.timeline = Sequential(ReplacementTransform(x, VGroup(x)),
                            mark.animate.move_to(x.get_center() + x.width * RIGHT + x.height * UP),
                            mark.animate.move_to(x.get_corner(UR) + x.get_critical_point(LEFT)), FadeOut(x))
    return s


def _push_alike_group(clock):
    x = Square()
    g = VGroup(x)
    s = _scene(clock, x)
    s.timeline = Sequential(ReplacementTransform(x, g), FadeOut(g))
    return s


def _push_alike_member(clock):
    y = Square()
    h = VGroup(y)
    s = _scene(clock, h)
    s.timeline = Sequential(ReplacementTransform(h, y), FadeOut(y))
    return s


@pytest.mark.parametrize("build, case", [
    (_push_alike, "push alike"), (_push_alike_group, "push alike, its group faded"),
    (_push_alike_member, "push alike from the group, a member faded")], ids=["read", "group", "member"])
def test_a_push_onto_an_equal_member_drawn_read_by_its_box_or_faded_draws_manims_frames(build, case, pld_ir,
                                                                                        tmp_path) -> None:
    _like_manim(golden.Evaluated(pld_ir, build("manim"), tmp_path), ROWS[case])


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_push_of_a_source_with_an_updater_is_refused(clock) -> None:
    """Manim's push copies the source with its updaters, and its update runs them on the copy too
    (`push of a source with an updater`: with a dt updater, the drawn member moves twice as fast;
    this build refuses a dt updater on a replaced source for its own reasons, so the placement here
    is the kind it traces). Any updater refuses, whether or not running it twice shows."""
    x, anchor = Square(), Dot().shift(LEFT * 3)
    x.always.next_to(anchor, UP)
    s = _scene(clock, x, anchor)
    s.timeline = Sequential(ReplacementTransform(x, VGroup(x)), Wait(1))
    assert "carries an updater, which Manim's push copies into that new member" in _cannot(str(_refused(s)))


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_push_read_otherwise_than_by_its_box_is_refused(clock) -> None:
    """After the push the source keeps no points of its own (Manim raises on its start: `push,
    then its start read`): a move along it reads them."""
    from palladion import MoveAlongPath

    x, dot = Square(), Dot()
    s = _scene(clock, x, dot)
    s.timeline = Sequential(ReplacementTransform(x, VGroup(x)), MoveAlongPath(dot, x))
    assert "only drawing it, a fade-out or a read of its box is proved alike" in _cannot(str(_refused(s)))


# The six recorded cases refused though main draws them as Manim does (the measured exposure):
# each refused by name at its use, naming the use and what this build cannot prove or the
# difference, with the copy only where it stands.
_PUSH_USE = ("Manim's alignment moves the own points of a member", "this use may read the points, members or paint")


@pytest.mark.parametrize("name, clock, use, facts, ending", [
    ("own0330", "exact", "the TransformMatchingShapes at <own0330>:14 uses the Star 'x1' made at <own0330>:5 after "
     "that play, as its source", ("the fill_color of the Star 'x1' made at <own0330>:5 when that play begins",),
     "Make a copy of the Star 't1' made at <own0330>:7 with .copy() before the timeline, and give the copy in place "
     "of the Star 'x1' made at <own0330>:5 in this use and every later one."),
    ("own0569", "manim", "the FadeOut at <own0569>:18 uses the Group made at <own0569>:18, which holds the VGroup "
     "made at <own0569>:11, a member of the VGroup made at <own0569>:12, after that play, as what it animates", (),
     "No form of this builds yet."),
    ("gen0096", "manim", "the FadeTransform at <gen0096>:17 uses the VGroup made at <gen0096>:8", _PUSH_USE,
     "No form of this builds yet."),
    ("own0281", "manim", "the ReplacementTransform at <own0281>:20 uses the Square 'x2' made at <own0281>:6 after "
     "that play, as its target", _PUSH_USE, "No form of this builds yet."),
    ("own0453", "exact", "the FadeIn at <own0453>:15 uses the VGroup made at <own0453>:8 after that play, as what it "
     "animates", _PUSH_USE, "No form of this builds yet."),
    ("own0510", "manim", "the ReplacementTransform at <own0510>:14 uses the Circle 'x2' made at <own0510>:6, a member "
     "of the VGroup made at <own0510>:9, after that play, as its source", _PUSH_USE, "No form of this builds yet.")])
def test_a_recorded_case_main_draws_alike_is_refused_by_name(name, clock, use, facts, ending) -> None:
    e = _refused(_corpus(name, clock))
    text = str(e)
    assert e.file == f"<{name}>" and use in text, text
    assert all(f in _cannot(text) for f in facts) and (facts or not _cannot(text)), text
    assert _remedy_of(e).endswith(ending), text


# The position grid: every handle of a use, every member listed after the clean-up and every
# property a clip writes on either end of a pair, wherever it stands; each variant refused or
# admitted as its row in the golden shows Manim drawing it (the names are the rows').
def _three():
    return [Square().shift(RIGHT * (3 * i - 3)) for i in range(3)]


def _clip_grid(clock, k: int, end: str, use: str):
    """Three squares replaced by copies of themselves, member `k` of the source (`end`
    "source"), of the target ("target", on screen for its move) or of both moved up first;
    then the source (`use` "all") or its middle member ("middle") faded out."""
    xs = _three()
    ys = [x.copy() for x in xs]
    g, t = VGroup(*xs), VGroup(*ys)
    moved = {"source": [xs[k]], "target": [ys[k]], "both": [xs[k], ys[k]]}[end]
    s = _scene(clock, g, *([t] if end != "source" else []))
    moves = [m.animate.shift(UP) for m in moved]
    s.timeline = Sequential(moves[0] if len(moves) == 1 else Parallel(*moves), ReplacementTransform(g, t),
                            FadeOut(g if use == "all" else xs[1]))
    return s


def _unlike_at(k: int):
    """Three squares and their copies, but member `k`'s pair a circle."""
    xs = _three()
    ys = [x.copy() for x in xs]
    ys[k] = Circle().shift(RIGHT * (3 * k - 3))
    return xs, ys


def _operand_grid(clock, k: int, first: str):
    """Then one member of the source replaced by another: the unlike one as its source
    (`first` "unlike") or as its target ("alike"), or two alike members ("neither")."""
    xs, ys = _unlike_at(k)
    o, p = (k + 1) % 3, (k + 2) % 3
    later = {"unlike": (xs[k], xs[o]), "alike": (xs[o], xs[k]), "neither": (xs[o], xs[p])}[first]
    g = VGroup(*xs)
    s = _scene(clock, g)
    s.timeline = Sequential(ReplacementTransform(g, VGroup(*ys)), ReplacementTransform(*later))
    return s


def _listed_grid(clock, k: int, listed: tuple):
    """With the members `listed` on the lists on their own as well (`add(g, *listed)`), then a wait."""
    xs, ys = _unlike_at(k)
    g = VGroup(*xs)
    s = _scene(clock, g, *(xs[i] for i in listed))
    s.timeline = Sequential(ReplacementTransform(g, VGroup(*ys)), Wait(1))
    return s


def _reviewed(clock, which: str):
    """The read's three scenes: a source moved before its replacement by a copy made as it was
    (C1); a member of a replaced group replaced by another member, whose pair is a circle (C2);
    two members listed on their own, the second's pair a circle (C3)."""
    if which == "C1":
        a = Square()
        b = a.copy()
        s = _scene(clock, a)
        s.timeline = Sequential(a.animate.shift(3 * RIGHT), ReplacementTransform(a, b), FadeOut(a))
    elif which == "C2":
        a, b = Square(), Triangle().shift(RIGHT * 3)
        g = VGroup(a, b)
        s = _scene(clock, g)
        s.timeline = Sequential(ReplacementTransform(g, VGroup(a.copy(), Circle().shift(RIGHT * 3))),
                                ReplacementTransform(a, b))
    else:
        x0, x1 = Square(), Triangle().shift(RIGHT * 3)
        g = VGroup(x0, x1)
        s = _scene(clock, g, x0, x1)
        s.timeline = Sequential(ReplacementTransform(g, VGroup(x0.copy(), Circle().shift(RIGHT * 3))), Wait(1))
    return s


def _lagged(clock, lag: float):
    """Two circles replaced by squares under a rate that ends at 0, p²(1-p)², lagged or not:
    with a lag of 0.5 the first pair's sub-alpha at the finish is 1.5, so it ends at 0.5625."""
    g = VGroup(Circle(), Circle().shift(RIGHT * 3))
    s = _scene(clock, g)
    s.timeline = Sequential(ReplacementTransform(g, VGroup(Square(), Square().shift(RIGHT * 3)), lag_ratio=lag,
                                                rate_func=lambda p: p * p * (1 - p) * (1 - p)), FadeOut(g))
    return s


def _push_faded_up(clock):
    """A push onto an equal member, then the source faded out moving up."""
    a = Square()
    b = a.copy()
    s = _scene(clock, a)
    s.timeline = Sequential(ReplacementTransform(a, VGroup(b)), FadeOut(a, shift=UP))
    return s


GRID = {  # row name: (build, refused)
    **{f"clip on {end} {k}, {use} faded": (lambda c, k=k, end=end, use=use: _clip_grid(c, k, end, use),
                                           end != "both" and (use == "all" or k == 1))
       for end in ("source", "target", "both") for k in range(3) for use in ("all", "middle")
       if use == "all" or end == "source"},
    **{f"operand {first}, unlike {k}": (lambda c, k=k, first=first: _operand_grid(c, k, first), first != "neither")
       for first in ("unlike", "alike", "neither") for k in range(3)},
    **{f"listed {''.join(map(str, listed))}, unlike {k}": (lambda c, k=k, listed=listed: _listed_grid(c, k, listed),
                                                           k in listed)
       for listed in ((0, 1, 2), (2, 1, 0), (1,)) for k in range(3) if len(listed) == 3 or k < 2},
    **{f"read's {w}": (lambda c, w=w: _reviewed(c, w), True) for w in ("C1", "C2", "C3")},
    "lagged 0.5, rate ending at 0": (lambda c: _lagged(c, 0.5), True),
    "unlagged, rate ending at 0": (lambda c: _lagged(c, 0.0), False),
    "push alike, faded moving up": (_push_faded_up, False),
}


@pytest.mark.parametrize("clock", CLOCKS)
@pytest.mark.parametrize("name", list(GRID))
def test_the_grid_refuses_or_admits_as_its_row_shows(name, clock) -> None:
    build, refused = GRID[name]
    if refused:
        _refused(build(clock))
    else:
        build(clock).to_wire()


def test_a_wait_stretched_past_the_play_is_a_frame_after_its_clean_up() -> None:
    """An elastic hold pinned past the replacement's end (its preferred length 0) shows frames
    after the clean-up (refused, a member listed on its own and unlike); pinned to the end, none."""
    from palladion.timeline import Hold

    for until, refused in ((2, True), (1, False)):
        x0, x1 = Square(), Triangle().shift(RIGHT * 2)
        g = VGroup(x0, x1)
        s = _scene("exact", g, x0)
        s.timeline = Sequential(ReplacementTransform(g, VGroup(Circle(), Triangle().shift(RIGHT * 2))),
                                Hold().until(until))
        if refused:
            e = str(_refused(s))  # the listing refused: still drawn, or the model cannot say whether it is
            assert re.search(r"is still drawn after that play|is added to Manim's scene apart from", e), e
        else:
            s.to_wire()


def test_a_listing_refused_with_no_model_stop_is_an_internal_error() -> None:
    """The listing is refused without naming how only where the scene-list model stopped
    first, and a model that stops names its stop; the model answers from the declaration
    pass on, which runs before any check on both routes. A refusal asked with no stop to
    name (here, of a compiler before its declaration pass) fails loudly as an internal
    error, not as an author-facing refusal."""
    from types import SimpleNamespace

    from palladion.morph import reuse

    p, t = Square(), Circle()
    with pytest.raises(RuntimeError, match="internal: a listed refusal with no model stop"):
        reuse._listed_error(SimpleNamespace(), ReplacementTransform(p, t), p, None, None)


def test_a_use_before_manims_raise_is_refused_and_one_past_it_is_not_judged() -> None:
    """Manim raises at the play of an empty group and renders nothing after it (C3's ruling;
    the exact clock: on Manim's, this build refuses an empty group itself):
    a fade of the replaced source back in before that play is refused; the same pair past it,
    where no picture of Manim's exists to differ from, is not judged and the scene builds."""
    from palladion import AnimationGroup

    for raise_first in (False, True):
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        s = _scene("exact", g)
        pair = (ReplacementTransform(p, t), FadeIn(p))
        empty = AnimationGroup(run_time=1)
        s.timeline = Sequential(empty, *pair) if raise_first else Sequential(*pair, empty)
        if raise_first:
            s.to_wire()
        else:
            assert "the FadeIn at" in str(_refused(s))


@pytest.mark.parametrize("clock", CLOCKS)
def test_a_lagged_pair_past_its_rates_end_is_refused_with_no_copy(clock) -> None:
    e = _refused(_lagged(clock, 0.5))
    assert not _cannot(str(e)) and _remedy_of(e) == "No form of this builds yet.", str(e)


@pytest.mark.parametrize("name", list(GRID))
def test_the_grid_draws_manims_frames_where_admitted_and_as_made_would_not_where_refused(name, pld_ir, tmp_path,
                                                                                      monkeypatch) -> None:
    """Admitted: the build draws Manim's frames. Refused: built with the refusal taken out, the
    build draws a frame of its own (the source as made, where Manim draws it otherwise)."""
    build, refused = GRID[name]
    if not refused:
        _like_manim(golden.Evaluated(pld_ir, build("manim"), tmp_path), ROWS[name])
        return
    from palladion.morph import reuse

    monkeypatch.setattr(reuse, "refuse", lambda compiler, r: None)
    monkeypatch.setattr(reuse, "check", lambda compiler, r: None)
    with pytest.raises(AssertionError, match=r"px apart|paths drawn, Manim"):
        _like_manim(golden.Evaluated(pld_ir, build("manim"), tmp_path), ROWS[name])
