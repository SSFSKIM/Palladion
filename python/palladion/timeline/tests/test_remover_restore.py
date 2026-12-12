"""A remover's removal at its own end where its end draws nothing (c3/v1-remover-hide, presence's
pass after its walk, gated by `Compiler._leaves_at_own_end`): every remover of the SDK in each place where its own end and its
clean-up can differ, every frame of what is seen of it against the release
(docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/removers_restore.out,
removers_review.out, removers_fallback.out, removers_hide.out, read in place), under the default
clock on the frame grid; and, wherever the cut does not take a member, the emission byte for byte
today's."""

from __future__ import annotations

import ast
import re
import sys
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import timeline as TL

ROOT = Path(__file__).resolve().parents[4]
RUN = ROOT / "docs" / "doperpowers" / "ledgers" / "2026-12-11-p1-c3-frame-clock-runs" / "removers_restore.out"
R, G, B = P.PURE_RED, P.PURE_GREEN, P.PURE_BLUE


def _evaluated():
    here = ROOT / "tests" / "parity"
    for p in (str(here), str(here / "scenes")):
        if p not in sys.path:
            sys.path.insert(0, p)
    import evaluated

    return evaluated


def _run() -> dict:
    assert RUN.is_file(), f"{RUN} is absent"
    cases: dict = {}
    for line in RUN.read_text().splitlines():
        if not line.startswith(" "):
            rows = cases[line.rstrip(":")] = []
        else:
            rows.append(ast.literal_eval(line.split(": ", 1)[1]))
    return cases


def _line():
    return P.Line(P.LEFT, P.RIGHT, color=R)


def _filled():
    return P.Square(color=R, fill_opacity=1, stroke_width=0)


CLASSES = {  # name: (the animation of `r` s and its mobject, what is read, on the scene from the start)
    "FadeOut": (lambda r: (lambda m: (P.FadeOut(m, run_time=r), m))(_filled()), "opacity", True),
    "ShowPassingFlash": (lambda r: (lambda m: (P.ShowPassingFlash(m, run_time=r), m))(_line()), "extent", False),
    "FadeTransform": (lambda r: (lambda m: (P.FadeTransform(m, P.Circle(color=G, fill_opacity=1, stroke_width=0)
                                                             .shift(2 * P.UP), run_time=r), m))(_filled()),
                      "opacity", True),
    "Uncreate": (lambda r: (lambda m: (P.Uncreate(m, run_time=r), m))(_line()), "extent", True),
    "Unwrite": (lambda r: (lambda m: (P.Unwrite(m, run_time=r), m))(_line()), "extent", True),
    "Create(remover=True)": (lambda r: (lambda m: (P.Create(m, run_time=r, remover=True), m))(_line()), "extent",
                             False),
    "FocusOn": (lambda r: (P.FocusOn(P.ORIGIN, color=R, run_time=r), None), "opacity", False),
    "Flash": (lambda r: (P.Flash(P.ORIGIN, color=R, run_time=r), None), "seen", False),
    "Broadcast": (lambda r: (P.Broadcast(P.Circle(color=R), run_time=r), None), "seen", False),
    "ShowPassingFlashWithThinningStrokeWidth": (
        lambda r: (P.ShowPassingFlashWithThinningStrokeWidth(_line(), run_time=r), None), "seen", False),
}
PLACES = {
    "P1 Succession(Wait(0.1), X(0.2), Wait(0.1))": lambda x, z: [P.Succession(TL.Wait(0.1), x, TL.Wait(0.1))],
    "P2 Succession(X(0.2)) beside a 0.4 s Indicate": lambda x, z: [TL.Parallel(P.Succession(x),
                                                                                P.Indicate(z, run_time=0.4))],
    "P3 X(0.2) beside a 0.4 s Indicate": lambda x, z: [TL.Parallel(x, P.Indicate(z, run_time=0.4))],
    "P4 AnimationGroup(X(0.2), Wait(0.4))": lambda x, z: [P.AnimationGroup(x, TL.Wait(0.4))],
    "P5 Succession(Wait(0.1), Succession(X(0.2), Wait(0.1)), Wait(0.1))":
        lambda x, z: [P.Succession(TL.Wait(0.1), P.Succession(x, TL.Wait(0.1)), TL.Wait(0.1))],
}


def _seen(pld_ir, scene, read: str, frames) -> list:
    evaluated = _evaluated()
    p = pld_ir.build(scene)
    assert p.returncode == 0, p.stderr
    out = []
    for k in frames:
        ds = [d for d in evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", k)
              if d["colour"] == "red" and d["box"] is not None and d["opacity"] > 1e-6
              and max(d["box"][2] - d["box"][0], d["box"][3] - d["box"][1]) > 1e-6]
        if not ds:
            out.append(None)
        elif read == "opacity":
            out.append(max(d["opacity"] for d in ds))
        elif read == "extent":
            x0, x1 = min(d["box"][0] for d in ds), max(d["box"][2] for d in ds)
            out.append((x0, x1) if x1 - x0 > 1e-6 else None)
        else:
            out.append(True)
    return out


_OUTSIDE = pytest.mark.xfail(strict=True, reason=(
    "outside the cut (condition 1: FadeOut and ShowPassingFlash only, by class): today's emission, drawn restored "
    "from its own end to its clean-up, where the release draws its end state (nothing)"))
_SHORT_REMOVER = pytest.mark.xfail(strict=True, reason=(
    "found and not fixed, outside this head: a remover still drawn at its end and shorter than its play leaves at "
    "its own end here, where the release keeps it drawn to the play's clean-up (removers_restore.out: the line "
    "whole at frames 6-11). Already named: the frame-clock plan's G3 row "
    "(docs/doperpowers/plans/2026-12-11-p1-c3-frame-clock.md:154, presence acts at the item's own end, Manim at "
    "the play's), and part 2 moves presence's clean-up to the child's end (:27)"))
_FLASH_LINES = pytest.mark.xfail(strict=True, reason=(
    "found and not fixed, outside this head, not named anywhere found: Flash as a Succession member after the "
    "first draws its lines whole in the release from the play's start until its turn (frames 0-2 of "
    "removers_restore.out: the group's lines are not introducers, so the play adds them at its start); this "
    "build draws nothing there. After its turn its frames are the release's "
    "(test_flash_after_its_turn_is_the_releases)"))


def _case(name, place):
    marks = [_SHORT_REMOVER] if name == "Create(remover=True)" and place[:2] in ("P2", "P3") else \
        [_FLASH_LINES] if name == "Flash" and place[:2] in ("P1", "P5") else \
        [_OUTSIDE] if name in ("FadeTransform", "ShowPassingFlashWithThinningStrokeWidth") and place[:2] in ("P1", "P5") \
        else []
    return pytest.param(name, place, marks=marks, id=f"{name}-{place}")


@pytest.mark.parametrize("name,place", [_case(n, p) for n in CLASSES for p in PLACES])
def test_a_removers_end_restore_lands_with_its_removal(pld_ir, name, place, first: int = 0) -> None:
    """Every frame (from `first`) of what is seen of the remover is the release's: FadeOut and
    ShowPassingFlash at P1 and P5 (a non-last member, and one in a nested Succession) were drawn
    restored from their own end to the clean-up; the cut takes them off at their own end. The
    other classes drawn so (FadeTransform's source, ShowPassingFlashWithThinningStrokeWidth,
    Flash) are outside it (`_OUTSIDE`, `_FLASH_LINES`)."""
    make, read, on0 = CLASSES[name]
    x, m = make(0.2)
    z = P.Triangle(color=B).shift(3 * P.RIGHT)
    s = TL.Scene(fps=30)
    s.add(z, *((m,) if on0 else ()))
    s.timeline = TL.Sequential(*PLACES[place](x, z), z.animate(run_time=0.1).shift(P.UP))
    want = _run()[f"{name} [{place}]"]
    got = _seen(pld_ir, s, read, range(len(want)))
    for k, (g, w) in list(enumerate(zip(got, want, strict=True)))[first:]:
        assert (g is None) == (w is None), f"frame {k}: built {g}, the release {w}"
        if w is not None and w is not True:
            np.testing.assert_allclose(g, w, atol=1e-5, err_msg=f"frame {k}")


RUNS = ROOT / "docs" / "doperpowers" / "ledgers" / "2026-12-11-p1-c3-frame-clock-runs"
_ROW = re.compile(r"frame (\d+): fill opacity (\S+), centre \((\S+), (\S+)\), (on|off)"
                  r"(?:; y centre \((\S+), (\S+)\))?(?:; f centre \((\S+), (\S+)\))?$")


def _release(name: str) -> dict:
    path = RUNS / name
    assert path.is_file(), f"{path} is absent"
    cases: dict = {}
    for line in path.read_text().splitlines():
        if not line.startswith(" "):
            rows = cases[line.rstrip(":")] = []
            continue
        m = _ROW.search(line)
        op, on = float(m[2]), m[5] == "on"
        rows.append({"x": op if on and op > 1e-6 else None, "centre": (float(m[3]), float(m[4])),
                     "y": (float(m[6]), float(m[7])) if m[6] else None,
                     "f": (float(m[8]), float(m[9])) if m[8] else None})
    return cases


def _centre(box):
    return ((box[0] + box[2]) / 2, (box[1] + box[3]) / 2)


def _frames(pld_ir, scene, frames, name: str = "scene") -> list:
    """Per frame: x's seen fill opacity (None where nothing of it is seen), x's centre where
    seen, and the green object's centre (y, or the follower f) where there is one."""
    evaluated = _evaluated()
    p = pld_ir.build(scene, name)
    assert p.returncode == 0, p.stderr
    out = []
    for k in frames:
        ds = evaluated.draws(pld_ir.exe, pld_ir.tmp / f"{name}.pldn", k)
        red = [d for d in ds if d["colour"] == "red" and d["box"] is not None and d["opacity"] > 1e-6]
        green = [d for d in ds if d["colour"] == "green" and d["box"] is not None]
        out.append({"x": max(d["opacity"] for d in red) if red else None,
                    "centre": _centre(red[0]["box"]) if red else None,
                    "green": _centre(green[0]["box"]) if green else None})
    return out


def _x():
    return P.Square(color=R, fill_opacity=1, stroke_width=0)


def _scene(make) -> TL.Scene:
    """A Square x (fill opacity 1) and a Triangle z on the scene from the start; the plays
    `make(x, y)` gives (y: a green Circle, on the scene where `make` asks for it), then a 0.1 s
    play of z."""
    x, z = _x(), P.Triangle(color=B).shift(3 * P.RIGHT)
    y = P.Circle(radius=0.3, color=G, fill_opacity=1, stroke_width=0).shift(2 * P.RIGHT + P.UP)
    plays, with_y = make(x, y)
    s = TL.Scene(fps=30)
    s.add(z, x, *((y,) if with_y else ()))
    s.timeline = TL.Sequential(*plays, z.animate(run_time=0.1).shift(P.UP))
    return s


def _fade(x, **kw):
    return P.FadeOut(x, run_time=0.2, **kw)


def _fill(x, opacity):
    return x.animate(run_time=0.2).set_fill(opacity=opacity)


SCENES = {  # removers_review.out's name: the plays before z's, whether y is on the scene
    "1": lambda x, y: ([TL.Parallel(P.Succession(_fade(x), TL.Wait(0.4)),
                                    TL.Sequential(TL.Wait(0.3), P.FadeIn(x, run_time=0.2)))], False),
    "2": lambda x, y: ([P.AnimationGroup(P.Succession(_fade(x), TL.Wait(0.2)), TL.Wait(0.45)),
                        P.FadeIn(x, run_time=0.2)], False),
    "2e": lambda x, y: ([P.AnimationGroup(P.Succession(_fade(x), TL.Wait(0.2)), run_time=(0.4, None)).until(0.7)],
                        False),
    "4": lambda x, y: ([P.Succession(P.AnimationGroup(_fade(x), y.animate(run_time=0.2).shift(P.UP),
                                                      rate_func=P.there_and_back), TL.Wait(0.2))], True),
    "5": lambda x, y: ([P.Succession(_fade(x), TL.Wait(0.1), P.Rotate(x, P.PI / 2, run_time=0.2))], False),
    "6": lambda x, y: ([P.AnimationGroup(P.AnimationGroup(P.Succession(_fade(x), TL.Wait(0.2))), TL.Wait(0.6))],
                       False),
    "7": lambda x, y: ([P.Succession(P.Succession(_fade(x), TL.Wait(0.2), rate_func=lambda t: 0.25 * t),
                                     TL.Wait(0.2))], False),
    "8": lambda x, y: ([P.Succession(TL.Wait(0.01), TL.Wait(0.001), P.FadeOut(x, run_time=0.001), TL.Wait(0.2))],
                       False),
    "E1": lambda x, y: ([P.Succession(_fade(x, shift=P.UP), TL.Wait(0.2)), P.FadeIn(x, run_time=0.2)], False),
    "E2": lambda x, y: ([P.Succession(_fade(x, shift=P.UP), TL.Wait(0.2)), P.Add(x)], False),
    "E3": lambda x, y: ([P.AnimationGroup(P.Succession(_fade(x), TL.Wait(0.2)),
                                          P.Succession(TL.Wait(0.2), _fill(x, 0.3))), P.Add(x)], False),
    "E3r": lambda x, y: ([P.AnimationGroup(P.Succession(TL.Wait(0.2), _fill(x, 0.3)),
                                           P.Succession(_fade(x), TL.Wait(0.2))), P.Add(x)], False),
    "E4": lambda x, y: ([P.Succession(_fade(x), _fill(x, 0.3), _fade(x), TL.Wait(0.2)), P.Add(x)], False),
    "E5": lambda x, y: ([P.Succession(_fade(x, shift=P.UP), TL.Wait(0.2)), P.Add(x),
                         x.animate(run_time=0.2).shift(P.RIGHT)], False),
    "E6": lambda x, y: ([P.AnimationGroup(P.Succession(_fade(x), TL.Wait(0.2)),
                                          P.Succession(TL.Wait(0.2), P.FadeIn(x, run_time=0.2))), P.Add(x)], False),
    "C1": lambda x, y: ([P.Succession(_fill(x, 0.5), _fade(x), TL.Wait(0.2)), P.Add(x)], False),
    "C3": lambda x, y: ([P.AnimationGroup(P.Succession(_fade(x), TL.Wait(0.4)),
                                          P.Succession(TL.Wait(0.2), _fade(x), TL.Wait(0.2))), P.Add(x)], False),
    "C2": lambda x, y: ([P.AnimationGroup(P.Succession(_fill(x, 0.5), TL.Wait(0.4)),
                                          P.Succession(TL.Wait(0.2), _fade(x), TL.Wait(0.2))), P.Add(x)], False),
    "C2r": lambda x, y: ([P.AnimationGroup(P.Succession(TL.Wait(0.2), _fade(x), TL.Wait(0.2)),
                                           P.Succession(_fill(x, 0.5), TL.Wait(0.4))), P.Add(x)], False),
}
_SPLIT = ("the SDK's FadeOut writes the node's opacity, a factor on its paint (fading.py), and a paint "
          "writer (`.animate.set_fill`, `set_stroke`, `set_opacity`) its fill or stroke opacity, where in Manim "
          "both are the one opacity: there the paint writer takes over from FadeOut's end value (from 0), and "
          "FadeOut's restore resets the fill too. The restore stays at FadeOut's own end here, as before this head "
          "(`Compiler._may_show_later`), so the writer starts from x drawn whole. Part 1's whole-object writes "
          "close it")
_BEGIN_COPY = ("the release's begin copy is taken when the remover begins, mid-frame: listed before the writer "
               "beside it, FadeOut begins at frame 6 before that writer's finish() there, so its copy holds the "
               "writer's frame-5 value (0.514064435). Part 1's whole-object writes (the begin copy taken after every "
               "earlier-listed begin) decide it")
_CLOCK_18 = ("frame 18: the default clock ends the 0.6 s play at frame 18; the release's has 19 frames "
             "(0.2 + 0.2 + 0.2 = 0.6000000000000001, np.arange)")
def _compare(got, want, frames, centre: bool = True) -> None:
    for k in frames:
        g, w = got[k], want[k]
        assert (g["x"] is None) == (w["x"] is None), f"frame {k}: built {g['x']}, the release {w['x']}"
        if w["x"] is not None:
            assert g["x"] == pytest.approx(w["x"], abs=1e-5), f"frame {k}: fill opacity"
            if centre:
                np.testing.assert_allclose(g["centre"], w["centre"], atol=1e-5, err_msg=f"frame {k}: x's centre")


FALLBACK_SCENES = {
    "(a)": lambda x, y: ([P.Succession(_fade(x), P.FadeIn(x, run_time=0.2), TL.Wait(0.1))], False),
    "(b)": lambda x, y: ([P.Succession(_fade(x), x.animate(run_time=0.2).shift(P.UP), TL.Wait(0.1))], False),
    "(c)": lambda x, y: ([P.Succession(_fade(x), _fill(x, 0.3), TL.Wait(0.1))], False),
}



def _todays(make):
    """`make()`'s wire, and its wire with every removal at its clean-up (today's emission)."""
    from palladion.timeline.compile import Compiler

    wire = make().to_wire()
    orig = Compiler._leaves_at_own_end
    try:
        Compiler._leaves_at_own_end = lambda self, item, end_iv, events, nodes: False
        return wire, make().to_wire()
    finally:
        Compiler._leaves_at_own_end = orig


@pytest.mark.parametrize("place", [p for p in PLACES if p[:2] in ("P1", "P5")])
@_OUTSIDE
def test_flash_after_its_turn_is_the_releases(pld_ir, place) -> None:
    """Flash at P1 and P5 from its turn (frame 3) on: a group of lines, outside the cut."""
    test_a_removers_end_restore_lands_with_its_removal(pld_ir, "Flash", place, first=3)


FOLLOWER = ROOT / "docs" / "doperpowers" / "ledgers" / "2026-12-11-p1-c3-frame-clock-runs" / "remover_follower.out"


def _follower_scene():
    b = P.Circle(radius=0.5)
    sq = P.Square(color=R, fill_opacity=1, stroke_width=0)
    f = P.Dot(color=G)
    sq.always.next_to(b, P.RIGHT)
    f.always.next_to(sq, P.RIGHT)
    z = P.Triangle(color=B).shift(3 * P.RIGHT)
    s = TL.Scene(fps=30)
    s.add(z, b, sq, f)
    s.timeline = TL.Sequential(TL.Parallel(P.Succession(TL.Wait(0.1), P.FadeOut(sq, run_time=0.2), TL.Wait(0.1)),
                                           b.animate(run_time=0.4).shift(P.UP)),
                               z.animate(run_time=0.1).shift(P.UP))
    return s


def test_a_faded_node_that_follows_keeps_todays_emission() -> None:
    """remover_follower's scene: `sq` follows `b` (a live expression of its translation), so the
    cut does not take its FadeOut (condition 4) and the wire is today's (sq drawn restored at
    frames 9-11, where the release draws nothing: a named limit)."""
    wire, todays = _todays(_follower_scene)
    assert wire == todays


def test_a_remover_whose_node_another_member_animates_before_the_clean_up_builds(pld_ir) -> None:
    """Succession(FadeOut(x), FadeIn(x), Wait): a later member touches x, so its removal stays at
    the clean-up (condition 4), and the scene builds (the corpus's gen0124 shape)."""
    x = P.Square(color=R, fill_opacity=1, stroke_width=0)
    s = TL.Scene(fps=30)
    s.add(x)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(x, run_time=0.2), P.FadeIn(x, run_time=0.2), TL.Wait(0.1)))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


# -- the review's repros (removers_review.out, removers_fallback.out): those the cut takes, against
# the release; the rest, today's bytes ---------------------------------------------------------
TAKEN = {  # name: (frames compared, why the others are not, or None)
    "E1": (range(0, 21), None),
    "E2": (range(0, 15), None),
    "E5": (range(0, 21), None),
    "C1": ([*range(0, 18), *range(19, 22)], _CLOCK_18),
}
NOT_TAKEN = {  # name: (the condition it fails, frames of the release's that today's emission does not draw)
    "1": (4, range(6, 9)), "2": (2, range(6, 13)), "2e": (2, range(6, 21)), "4": (2, range(6, 12)),
    "5": (4, range(6, 9)), "6": (2, range(6, 18)), "8": (2, range(1, 7)), "C3": (2, range(12, 18)),
    "E3": (2, range(7, 15)), "E3r": (2, range(7, 15)), "E6": (2, ()), "C2": (2, range(12, 18)),
    "C2r": (2, [*range(7, 18), *range(19, 22)]),
    "7": (3, range(12, 18)),  # the Succession's rate never brings FadeOut to its end: it emitted no 0
    "E4": (4, [*range(6, 12), *range(18, 24)]),  # each FadeOut: the other's removal at the clean-up
}


@pytest.mark.parametrize("name", list(TAKEN))
def test_where_the_cut_takes_the_member_it_draws_the_releases_frames(pld_ir, name) -> None:
    """The cut takes FadeOut here (its wire is not today's), and x is drawn as the release draws
    it on the frames named: unseen from FadeOut's own end to the clean-up, then as restored (E1,
    E2, E5: a FadeIn, an Add, an `.animate` in a later play, which the tree places after the
    member's play; C1: an earlier member's fill)."""
    wire, todays = _todays(lambda: _scene(SCENES[name]))
    assert wire != todays
    frames, _ = TAKEN[name]
    want = _release("removers_review.out")[name]
    _compare(_frames(pld_ir, _scene(SCENES[name]), range(len(want))), want, frames)


@pytest.mark.parametrize("name", [*NOT_TAKEN, *FALLBACK_SCENES])
def test_where_the_cut_does_not_take_the_member_the_wire_is_todays(name) -> None:
    """A group between FadeOut and its clean-up (2, 2e, 4, 6, C2, C2r, C3, E3, E3r, E6: condition
    2), a member of under a frame (8: condition 2), a Succession's rate that never brings FadeOut
    to its end (7: condition 3, its emitted opacity is not 0 at its progress 1), another leaf of
    the play touching x after FadeOut begins, or another member's removal of x at the clean-up
    (1, 5, E4, (a)-(c): condition 4): the wire is today's, byte for byte."""
    scenes = FALLBACK_SCENES if name in FALLBACK_SCENES else SCENES
    wire, todays = _todays(lambda: _scene(scenes[name]))
    assert wire == todays


@pytest.mark.parametrize("name", [pytest.param(n, marks=pytest.mark.xfail(
    strict=True, reason=f"{n}: fails condition {c}, today's emission draws x restored where the release does not"))
    for n, (c, fr) in NOT_TAKEN.items() if len(fr)])
def test_where_the_cut_does_not_take_the_member_the_releases_frames(pld_ir, name) -> None:
    _, frames = NOT_TAKEN[name]
    want = _release("removers_review.out")[name]
    _compare(_frames(pld_ir, _scene(SCENES[name]), range(len(want))), want, frames)


# -- the second review's repros (of 3ddd11889): each the cut does not take is today's bytes; the two
# it takes build ---------------------------------------------------------------------------------
def _sq(c=R):
    return P.Square(color=c, fill_opacity=1, stroke_width=0)


def _review2(build):
    def make():
        s = TL.Scene(fps=30)
        z = P.Triangle(color=B).shift(3 * P.RIGHT)
        plays, adds = build()
        s.add(z, *adds)
        s.timeline = TL.Sequential(*plays, z.animate(run_time=0.1).shift(P.UP))
        return s
    return make


def _r2_2():
    x, y = _sq(), P.Circle(radius=0.3, color=G, fill_opacity=1, stroke_width=0).shift(2 * P.RIGHT)
    return [P.Succession(P.FadeOut(x, target_position=y, rate_func=lambda t: 0.5 + 0.5 * t, run_time=0.2),
                         y.animate(run_time=0.2).shift(2 * P.UP)), P.Add(x)], [x, y]


REVIEW_2 = {  # name: the plays and what is on the scene; the cut does not take any of these
    "P1-1": lambda: (lambda x: ([P.Succession(P.FadeOut(x, run_time=0.2),
                                              P.FadeOut(x, run_time=0.2, reverse_rate_function=True)), P.Add(x)],
                                [x]))(_sq()),
    "P1-1b": lambda: (lambda x: ([P.Succession(P.FadeOut(x, run_time=0.2), x.animate(run_time=0.2).set_fill(opacity=0.3),
                                               P.FadeOut(x, run_time=0.2), P.FadeOut(x, run_time=0.2)), P.Add(x)],
                                 [x]))(_sq()),
    "P1-3": lambda: (lambda x: ([TL.Parallel(P.Succession(P.FadeOut(x, run_time=0.2), TL.Wait(0.4)),
                                             P.Succession(TL.Wait(0.2), P.FadeOut(x, run_time=0.2), TL.Wait(0.2)))],
                                [x]))(_sq()),
    "P1-4": lambda: (lambda x: ([TL.Parallel(TL.Sequential(P.Succession(P.FadeOut(x, run_time=0.2), TL.Wait(0.4))),
                                             TL.Sequential(TL.Wait(0.2), x.animate(run_time=0.2).set_fill(opacity=0.5)))],
                                [x]))(_sq()),
    "P1-8": lambda: ([P.Succession(TL.Wait(0.01), TL.Wait(0.001), P.FadeOut(P.VMobject(), run_time=0.001),
                                   TL.Wait(0.2))], []),
    "P1-9": lambda: (lambda x: ([P.Succession(TL.Wait(0.01), TL.Wait(0.001), P.FadeOut(x, shift=P.UP, run_time=0.001),
                                              TL.Wait(0.2))], [x]))(_sq()),
    "P1-10": lambda: (lambda x: ([P.Succession(TL.Wait(0.01), TL.Wait(0.001), P.FadeOut(x, run_time=0.001),
                                               P.FadeOut(x, run_time=0.001), TL.Wait(0.2)), P.Add(x)], [x]))(_sq()),
    "P2-12a": lambda: (lambda x: ([P.AnimationGroup(P.Succession(P.FadeOut(x, run_time=13 / 30)), TL.Wait(0.45))],
                                  [x]))(_sq()),
    "P2-12b": lambda: (lambda x: ([P.AnimationGroup(P.Succession(P.FadeOut(x, run_time=0.2)), run_time=(0.2, 0.3))],
                                  [x]))(_sq()),
}


@pytest.mark.parametrize("name", list(REVIEW_2))
def test_the_second_reviews_repros_the_cut_does_not_take_are_todays(name) -> None:
    """P1-1 (a later FadeOut of x), P1-3 (another branch), P1-4 (a fill writer outside a one-child Sequential), P1-8-P1-10 (members under a
    frame), P2-12 (a group between): today's wire, byte for byte."""
    wire, todays = _todays(_review2(REVIEW_2[name]))
    assert wire == todays


def test_the_second_reviews_authored_core_clip_is_todays() -> None:
    """P1-5: an authored core clip of x's fill opacity on a core beat of 0.4 s from the scene's
    start, over FadeOut's end: a clip on x that is not FadeOut's or an item's before it or after
    its play (condition 4)."""
    def make(clip: bool = True):
        x = _sq()
        s = TL.Scene(fps=30)
        s.add(x)
        s.timeline = TL.Sequential(P.Succession(P.FadeOut(x, run_time=0.2), TL.Wait(0.4)))
        if clip:
            x.node.tween("fill_opacity", to=0.4, during=s.core.beat(0.4))
        return s
    wire, todays = _todays(make)
    assert wire == todays
    wire, todays = _todays(lambda: make(False))  # without the clip, the cut takes it
    assert wire != todays


def test_the_second_reviews_target_moved_after_it_is_taken(pld_ir) -> None:
    """P1-2: FadeOut(x, target_position=y) with y moved by the next member. Only `visible` moves
    under the cut, and y is no node of x's family: x is unseen from FadeOut's own end (frame 6)
    to the clean-up, as the release draws its end state (opacity 0); its clips, the restore
    toward y's place included, are today's."""
    make = _review2(_r2_2)
    wire, todays = _todays(make)
    assert wire != todays
    seen = _seen(pld_ir, make(), "opacity", range(5, 12))
    assert seen[0] is not None and all(v is None for v in seen[1:])


@pytest.mark.parametrize("name", ["P1-3b", "P1-7"])
def test_the_second_reviews_repros_the_cut_takes_build(pld_ir, name) -> None:
    """P1-3b (FadeIn(x, run_time=0) right after the play) and P1-7 (two FadeOuts with one
    authored key) build: the cut writes no node and no second event at one edge."""
    def build():
        x, y = _sq(), _sq(G).shift(2 * P.RIGHT)
        if name == "P1-3b":
            return [P.Succession(P.FadeOut(x, run_time=0.2), TL.Wait(0.4)), P.FadeIn(x, run_time=0)], [x]
        return [P.Succession(P.FadeOut(x, run_time=0.2, key="fade"), TL.Wait(0.1),
                             P.FadeOut(y, run_time=0.2, key="fade"), TL.Wait(0.2))], [x, y]
    make = _review2(build)
    wire, todays = _todays(make)
    assert wire != todays
    p = pld_ir.build(make())
    assert p.returncode == 0, p.stderr
    if name == "P1-3b":  # x unseen from FadeOut's end (frame 6) to FadeIn (frame 18), seen from it
        seen = [_seen(pld_ir, make(), "opacity", [k])[0] for k in (5, 6, 17, 18)]
        assert seen[0] is not None and seen[1] is None and seen[2] is None and seen[3] is not None


# -- the third review's repros (of b0c15e2b6): each is today's bytes, or builds where the base does --
def _outcome(make):
    """`make()`'s wire with the cut and without it, each as ("wire", bytes) or ("refused", text)."""
    def one():
        try:
            return ("wire", make().to_wire())
        except Exception as e:  # noqa: BLE001 (a refusal is an outcome)
            return ("refused", f"{type(e).__name__}: {e}")
    from palladion.timeline.compile import Compiler

    got = one()
    orig = Compiler._leaves_at_own_end
    try:
        Compiler._leaves_at_own_end = lambda self, item, end_iv, events, nodes: False
        return got, one()
    finally:
        Compiler._leaves_at_own_end = orig


class _AtEnd(TL.Animation):
    """An author's animation that brings its subject on at its end."""

    def introduces_at_end(self):
        return [(self.mobjects[0], None)]


def _r3(name):
    x, y = _sq(), P.Circle(radius=0.3, color=G, fill_opacity=1, stroke_width=0).shift(2 * P.RIGHT)
    fade = P.FadeOut(x, run_time=0.2)
    if name == "P1-1 Add beside":
        return [TL.Parallel(P.Succession(fade, TL.Wait(0.4)), TL.Sequential(TL.Wait(0.2), P.Add(x), TL.Wait(0.4)))], [x]
    if name == "P1-1 introduces_at_end beside":
        return [TL.Parallel(P.Succession(fade, TL.Wait(0.4)), _AtEnd(x, run_time=0.2))], [x]
    if name.startswith("P1-2"):
        morph = {"ReplacementTransform": P.ReplacementTransform, "TransformFromCopy": P.TransformFromCopy,
                 "FadeTransform": P.FadeTransform}[name.split()[1]]
        return [P.Succession(morph(y, x, run_time=0.2), P.FadeOut(x, run_time=0.2), TL.Wait(0.2))], [y]
    if name == "P1-3 a read of visible":
        y.node.translation = (0.0, x.node.read("visible"), 0.0)
        return [P.Succession(fade, TL.Wait(0.4))], [x, y]
    if name == "P1-5 a flash's rate of expressions":
        line = P.Line(P.LEFT, P.RIGHT, color=R)
        return [P.Succession(P.ShowPassingFlash(line, rate_func=lambda p: p.sqrt(), run_time=0.2), TL.Wait(0.4))], []
    if name == "P2-6 under a frame":
        return [P.Succession(P.FadeOut(x, run_time=0.01), TL.Wait(0.4))], [x]
    if name == "P2-7 lag":
        x2 = _sq().shift(P.LEFT)
        return [P.Succession(P.FadeOut(P.VGroup(x, x2), lag_ratio=0.3, run_time=0.2), TL.Wait(0.4))], [x, x2]
    if name == "P2-7 reversed":
        return [P.Succession(P.FadeOut(x, run_time=0.2, rate_func=lambda t: 1 - t, reverse_rate_function=True),
                             TL.Wait(0.4))], [x]
    raise KeyError(name)


REVIEW_3 = ["P1-1 Add beside", "P1-1 introduces_at_end beside", "P1-2 ReplacementTransform", "P1-2 TransformFromCopy",
            "P1-2 FadeTransform", "P1-3 a read of visible", "P1-5 a flash's rate of expressions",
            "P2-6 under a frame", "P2-7 lag", "P2-7 reversed"]


@pytest.mark.parametrize("name", REVIEW_3)
def test_the_third_reviews_repros_are_todays(pld_ir, name) -> None:
    """Each is today's outcome, byte for byte (or today's refusal): P1-1, a write of `visible`
    by a Parallel sibling (an Add in a Sequential; an author's `introduces_at_end`); P1-2, an
    earlier member's introduction of x deferred to the clean-up (a morph into x); P1-3, an
    expression reading x's `visible`; P1-5, a flash whose rate is not a number at its end;
    P2-6, an authored run time under a frame; P2-7, a lag, a reversal. Two of these were build
    failures the cut introduced, and here the head BUILDS and equals today's bytes: P1-1's
    `introduces_at_end` (AMBIGUOUS_PREDECESSOR, two steps of the Square's `visible` at frame 6)
    and P1-5 (the probe's AttributeError on `p.sqrt()`)."""
    make = _review2(lambda: _r3(name))
    got, todays = _outcome(make)
    assert got == todays
    if name in ("P1-1 introduces_at_end beside", "P1-5 a flash's rate of expressions"):
        assert got[0] == "wire"
        p = pld_ir.build(make())
        assert p.returncode == 0, p.stderr


def test_the_third_reviews_live_declaration_is_todays(monkeypatch) -> None:
    """P1-4: an updater's planning declares x's opacity live over FadeOut, which suppresses its
    opacity clip: the gate reads what was emitted, finds no opacity clip, and leaves today's."""
    from palladion.mobject.handle import Mobject

    def make():
        x = _sq()
        s = TL.Scene(fps=30)
        s.add(x)
        fade = P.FadeOut(x, run_time=0.2)
        s.timeline = TL.Sequential(P.Succession(fade, TL.Wait(0.4)), TL.Wait(0.2))
        monkeypatch.setattr(Mobject, "_plan_updaters",
                            staticmethod(lambda compiler, handles: compiler.live(x.node, "opacity", fade)), raising=False)
        return s
    got, todays = _outcome(make)
    assert got == todays


# -- the owner shapes the cut is for (removers_hide.out) ------------------------------------------
HIDE = ROOT / "docs" / "doperpowers" / "ledgers" / "2026-12-11-p1-c3-frame-clock-runs" / "removers_hide.out"


def _hide_run() -> dict:
    assert HIDE.is_file(), f"{HIDE} is absent"
    cases: dict = {}
    for line in HIDE.read_text().splitlines():
        if not line.startswith(" "):
            rows = cases[line.rstrip(":")] = []
            continue
        rows.append({m[1]: m[2] == "seen" for m in re.finditer(r"(\w+) (seen|unseen) \(", line)})
    return cases


def _owner(name: str):
    """The SDK's scene for removers_hide.out's `name`, and the colour each watched object is drawn in."""
    z = P.Triangle(color=P.WHITE).shift(3 * P.RIGHT + 2 * P.DOWN)
    s = TL.Scene(fps=30)
    if name == "S34":
        arcs = [P.Line(P.LEFT, P.RIGHT, color=P.WHITE).shift(k * P.UP) for k in range(3)]
        down = P.Square(0.5, color=P.WHITE).shift(3 * P.LEFT)
        flashes = [P.ShowPassingFlash(a.copy().set_stroke(c, width=8), time_width=0.6, run_time=0.2, rate_func=P.linear)
                   for a, c in zip(arcs, (R, G, B), strict=True)]
        s.add(z, *arcs, down)
        play = TL.Parallel(P.Succession(*flashes), P.Indicate(down, run_time=0.6))
        colours = {"flash0": "red", "flash1": "green", "flash2": "blue"}
    elif name == "via":
        web, svc, pod = (P.Square(0.4, color=P.WHITE).shift(v) for v in (3 * P.LEFT, P.ORIGIN, 3 * P.RIGHT))
        d1, d2 = P.Dot(color=R).move_to(web.get_right()), P.Dot(color=G).move_to(svc.get_right())
        leg1, leg2 = P.Line(web.get_right(), svc.get_left()), P.Line(svc.get_right(), pod.get_left())
        s.add(z, web, svc, pod)
        play = P.Succession(P.FadeIn(d1, run_time=0.1), P.MoveAlongPath(d1, leg1, run_time=0.2, rate_func=P.linear),
                            P.FadeOut(d1, run_time=0.1), P.FadeIn(d2, run_time=0.1),
                            P.MoveAlongPath(d2, leg2, run_time=0.2, rate_func=P.linear), TL.Wait(0.2),
                            P.FadeOut(d2, run_time=0.1))
        colours = {"d1": "red", "d2": "green"}
    elif name == "S08":
        sq, other = P.Square(1, color=P.WHITE), P.Circle(0.3, color=P.WHITE).shift(3 * P.LEFT)
        s.add(z, sq, other)
        play = TL.Parallel(P.Circumscribe(sq, color=R, run_time=0.5), other.animate(run_time=1.0).shift(P.UP))
        colours = {"frame": "red"}
    else:
        x, y = P.Square(0.5, color=R, fill_opacity=1), P.Square(0.5, color=G, fill_opacity=1).shift(2 * P.RIGHT)
        s.add(z, x, y)
        play = P.Succession(P.FadeOut(x, run_time=0.2), TL.Wait(0.1), P.FadeOut(y, run_time=0.2), TL.Wait(0.2))
        colours = {"x": "red", "y": "green"}
    s.timeline = TL.Sequential(play, z.animate(run_time=0.1).shift(P.UP))
    return s, colours


OWNER = {  # name: (frames compared, whether the cut takes a member, why the other frames are not compared)
    "S34": (range(0, 22), True, None),
    "via": (range(12, 33), True, "frames 0-11: the release draws d2 from the play's start (the Succession's group "
                                 "is added whole), a named difference outside this head"),
    "S08": (range(0, 33), False, None),
    "keys": (range(0, 20), True, None),
}


@pytest.mark.parametrize("name", list(OWNER))
def test_the_owner_shapes(pld_ir, name) -> None:
    """S34_GiltCrisis's flashes (non-last members of a Succession beside Indicate of another
    object) and S07_StableName's via() (FadeOut(d1) the third of seven members): the cut takes
    them, and each object is seen exactly where the release sees it. S08_LenzDirection's shape
    (Circumscribe's flash the last member of a Succession, in a longer play): the SDK's play is a
    Parallel, whose leaves are cleaned up at their own ends, so nothing moves, and the frames are
    the release's already."""
    frames, taken, _ = OWNER[name]
    wire, todays = _todays(lambda: _owner(name)[0])
    assert (wire != todays) == taken
    s, colours = _owner(name)
    evaluated = _evaluated()
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
    want = _hide_run()[name]
    for k in frames:
        ds = evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", k)
        for obj, colour in colours.items():
            seen = any(d["colour"] == colour and d["box"] is not None and d["opacity"] > 1e-6
                       and max(d["box"][2] - d["box"][0], d["box"][3] - d["box"][1]) > 1e-6 for d in ds)
            assert seen == want[k][obj], f"{obj}, frame {k}: built {'seen' if seen else 'unseen'}, the release " \
                                         f"{'seen' if want[k][obj] else 'unseen'}"


# -- the emission: where the cut does not act, today's, byte for byte (the base's digests) ------
# remover_scenes.py's scenes, compiled from the repository's root (a wire's sites name files from the
# working directory) with sys.argv[0] "remover_scenes.py" (BuildInfo.script names the entry script).
# TODAY: sha256 of each wire at the base 996186dcf, taken on macOS (c3/v1-remover-restore's).
TODAY = {
    "darwin": {
        "own_end_last_member": "81dec66f2d30983da39a130420b57699c126d8eadcf3bb15e069a11bdba6023f",
        "own_end_no_succession": "2be9dc55d532b6cb8bd2f1251d96f4f3c1b6dadd87484f88fdfdd69760eb7e07",
        "own_end_group_member": "911ae29095bed5a13d862eadd32e23242f787e0f8004f9fd9f0778262b2fb9b8",
        "moved_of_no_length_unknown": "24a0e1582d740811d4e3d3f2ba610d2e434651a1f059c313eb31c431dc748484",
        "paint_writer_after": "042561f19b855b96254b9084fa2d9f1d3da8f42e9914ca5e80457a7ee212f766",
        "paint_writer_beside": "f22b4f3416f0a896075065ab1d58e326e86463b38507a3d10dc20e6ab1d7f698",
        "paint_writer_nested": "7c38c4b8449f0e3dfa6b768d1325408743436db9dbb0ad65613e4130d0f6875a",
        "paint_writer_parallel": "1143b3b49475a95527513123583dacf3e2af5f245e331178f5045c18d454280a",
        "paint_writer_on_a_child": "c58b57613f7750671e54f286d9995ee18924fa7b6a12d34156d8f68751e0f6f5",
    },
}
TAKEN_SCENES = ("moved", "via")


def _scenes():
    from palladion.timeline.tests import remover_scenes

    return remover_scenes


@pytest.mark.parametrize("name", list(TODAY["darwin"]))
def test_where_the_cut_does_not_act_the_wire_is_the_bases(name, monkeypatch) -> None:
    """A remover removed at its own end (a last member, no Succession, a group's member), one of
    no length, and one another leaf touches after it begins: the wire is the base's, byte for
    byte."""
    import hashlib

    monkeypatch.chdir(ROOT)
    monkeypatch.setattr(sys, "argv", ["remover_scenes.py"])
    wire, todays = _todays(getattr(_scenes(), name))
    assert wire == todays
    pinned = TODAY.get(sys.platform)
    if pinned is not None:
        assert hashlib.sha256(wire).hexdigest() == pinned[name]


@pytest.mark.parametrize("name", TAKEN_SCENES)
def test_where_the_cut_acts_two_compiles_agree_and_only_visibility_moves(name, monkeypatch) -> None:
    """A remover the cut takes: two compiles give one wire, of the same length as today's (one
    visibility step at another instant, no node added)."""
    monkeypatch.chdir(ROOT)
    monkeypatch.setattr(sys, "argv", ["remover_scenes.py"])
    make = getattr(_scenes(), name)
    one, two = make().to_wire(), make().to_wire()
    wire, todays = _todays(make)
    assert one == two == wire != todays
    assert len(wire) == len(todays)
