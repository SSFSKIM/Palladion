"""A remover's end restore lands with its removal, as the release restores inside
`clean_up_from_scene` (c3/v1-remover-restore): every remover of the SDK in each place where its
own end and its clean-up can differ, every frame of what is seen of it against the release
(docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/removers_restore.out, read in place),
under the default clock on the frame grid."""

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
        [_FLASH_LINES] if name == "Flash" and place[:2] in ("P1", "P5") else []
    return pytest.param(name, place, marks=marks, id=f"{name}-{place}")


@pytest.mark.parametrize("name,place", [_case(n, p) for n in CLASSES for p in PLACES])
def test_a_removers_end_restore_lands_with_its_removal(pld_ir, name, place, first: int = 0) -> None:
    """Every frame (from `first`) of what is seen of the remover is the release's: under the
    restore defect this head fixes, FadeOut, ShowPassingFlash, FadeTransform's source,
    ShowPassingFlashWithThinningStrokeWidth and Flash were drawn restored from their own end
    at P1 and P5 (a non-last member, and one in a nested Succession), to the clean-up."""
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


@pytest.mark.parametrize("place", [p for p in PLACES if p[:2] in ("P1", "P5")])
def test_flash_after_its_turn_is_the_releases(pld_ir, place) -> None:
    """Flash at P1 and P5 from its turn (frame 3) on: its ShowPassingFlash members' restore lands
    with the clean-up, as the release's (its frames before its turn are the strict xfail)."""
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


def _follower_frames(pld_ir, frames) -> list:
    evaluated = _evaluated()
    p = pld_ir.build(_follower_scene())
    assert p.returncode == 0, p.stderr
    out = []
    for k in frames:
        ds = evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", k)
        red = [d["opacity"] for d in ds if d["colour"] == "red" and d["opacity"] > 1e-6]
        green = next(d["box"] for d in ds if d["colour"] == "green")
        out.append((red[0] if red else None, ((green[0] + green[2]) / 2, (green[1] + green[3]) / 2)))
    return out


def test_a_faded_node_that_follows_and_is_followed_holds_its_end_until_its_removal(pld_ir, monkeypatch) -> None:
    """V3's freeze check (remover_follower.out): `sq` follows `b` and `f` follows `sq`, while
    FadeOut(sq) is a non-last Succession member beside b's 0.4 s shift. sq is unseen from its
    own end (frame 9) to its removal (frame 12) and after, as the release draws it; and moving
    its restore to the clean-up releases no freeze: f, which shows where sq is, is drawn on
    every frame as it is with the restore at FadeOut's own end (the suspension takes its span
    from FadeOut's own interval either way). f's frames are not the release's under the default
    clock, before and after this head alike: the freeze of what sq follows over FadeOut (AD7)
    and a follower's frame are the clock's, not this head's."""
    import re

    from palladion.timeline.compile import Compiler

    assert FOLLOWER.is_file(), f"{FOLLOWER} is absent"
    rows = [re.match(r"frame \d+: sq centre \(.+?\), fill opacity (.+?), (on|off);", line).groups()
            for line in FOLLOWER.read_text().splitlines()]
    got = _follower_frames(pld_ir, range(len(rows)))
    for k, ((op, on), (seen, _)) in enumerate(zip(rows, got, strict=True)):
        want = float(op) if on == "on" and float(op) > 1e-6 else None
        assert (seen is None) == (want is None), f"sq, frame {k}: built {seen}, the release {want}"
        if want is not None:
            assert seen == pytest.approx(want, abs=1e-5), f"sq, frame {k}"
    monkeypatch.setattr(Compiler, "_cleanup_after", lambda self, a: None)
    before = _follower_frames(pld_ir, range(len(rows)))
    np.testing.assert_allclose([g[1] for g in got], [b[1] for b in before], atol=1e-6)


def test_a_remover_whose_node_another_member_animates_before_the_clean_up_builds(pld_ir) -> None:
    """Succession(FadeOut(x), FadeIn(x), Wait): FadeOut ends on its own end value on its own
    interval, FadeIn writes x's opacity after it, and the restore is one instant at the
    clean-up, so nothing overlaps and the scene builds (the corpus's gen0124 shape)."""
    x = P.Square(color=R, fill_opacity=1, stroke_width=0)
    s = TL.Scene(fps=30)
    s.add(x)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(x, run_time=0.2), P.FadeIn(x, run_time=0.2), TL.Wait(0.1)))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


# -- the review of the first head (4ef8b4505), and where the restore stands at the clean-up ------
# Every scene against the release's frames (removers_review.out, removers_fallback.out): of the faded
# Square x, what is seen (its fill opacity, None where nothing is) and where (its centre).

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
CHECKS = {  # name: (frames compared, why the others are not, or None)
    "1": (range(0, 9), None),  # from frame 9 FadeIn's target: test_review_1_fadein_in_the_stretch
    "2": (range(0, 13), "the default clock ends the group at frame 13 (0.45 s, 13.5 frames, solved 13); the "
                        "release's play has 14 frames (np.arange), so FadeIn starts a frame later there"),
    "2e": (range(0, 24), None),
    "4": (range(0, 15), None),
    "5": (range(0, 18), None),
    "6": (range(0, 21), None),
    "7": (range(0, 22), None),
    "8": (range(1, 10), "frame 0: the default clock places members shorter than half a frame at frame 0's "
                        "instant, where the release, at t = 0, has not reached FadeOut yet"),
    "E1": (range(0, 21), None),
    "E2": (range(0, 15), None),
    "E4": ([*range(0, 6), *range(12, 27)], "frames 6-11: the first FadeOut keeps today's emission (a later member "
                                           "writes x's fill): " + _SPLIT),
    "E5": (range(0, 21), None),
    "E6": ([*range(0, 7), *range(12, 15)], "frames 7-11: the older FadeIn difference (test_e6_fadein_beside_it)"),
    "C1": ([*range(0, 18), *range(19, 22)], _CLOCK_18),
    "C3": (range(0, 22), None),
}
TODAYS = {  # name: (frames of the release's that today's emission does not draw, why)
    "E3": (range(7, 15), "a writer of x's fill in another branch of FadeOut's group (frames 7-11), and FadeOut's "
                         "restore of the fill at the clean-up (frames 12-14): " + _SPLIT),
    "E3r": (range(7, 15), "as E3, listed the other way: " + _SPLIT),
    "C2": (range(12, 18), "a writer of x's fill beside FadeOut, in another branch of its group, ending where it "
                          "begins, which the tree does not order: x drawn whole from FadeOut's own end. " + _SPLIT),
    "C2r": ([*range(7, 18), *range(19, 22)], "as C2, listed the other way, and " + _BEGIN_COPY),
}


def _compare(got, want, frames, centre: bool = True, green: str | None = None) -> None:
    for k in frames:
        g, w = got[k], want[k]
        assert (g["x"] is None) == (w["x"] is None), f"frame {k}: built {g['x']}, the release {w['x']}"
        if w["x"] is not None:
            assert g["x"] == pytest.approx(w["x"], abs=1e-5), f"frame {k}: fill opacity"
            if centre:
                np.testing.assert_allclose(g["centre"], w["centre"], atol=1e-5, err_msg=f"frame {k}: x's centre")
        if green is not None:
            np.testing.assert_allclose(g["green"], w[green], atol=1e-5, err_msg=f"frame {k}: {green}'s centre")


@pytest.mark.parametrize("name", list(CHECKS))
def test_a_restore_at_the_clean_up_draws_the_releases_frames(pld_ir, name) -> None:
    """Each scene builds (no PROPERTY_CONFLICT), and draws x as the release does on the frames
    named (the others, where the two clocks or part 1's begin copies part, are named in
    CHECKS). 1-8: the review's repros of the first head: a writer of x in the stretch between
    FadeOut's end and its clean-up (1, 5), a clean-up the solve places (2, 2e: an elastic group
    stretched to 0.7 s), nested groups (6), a group's rate turning back (4: FadeOut's own end at
    the hand-off, not the group's progress 1), a Succession's rate that never finishes FadeOut
    (7), and a member of no length (8). E1-E5: the instant against a clip of x that starts at
    the clean-up (E1 a FadeIn, E5 an `.animate` after an Add: each from the restored x) or
    ends there (E6, a FadeIn of x in another branch of its group: the restore holds from the
    clean-up), and two restores at one clean-up (E4: the second holds; it follows a writer of
    x's fill that ends before it begins, and the first keeps today's emission). C1, C3: the
    restore is FadeOut's begin copy, with what else wrote x where it began: an earlier
    member's fill (C1), the first FadeOut's end value on x's opacity in another branch of the
    group (C3, which as the last restore holds: x unseen once added again)."""
    frames, _ = CHECKS[name]
    want = _release("removers_review.out")[name]
    got = _frames(pld_ir, _scene(SCENES[name]), range(len(want)))
    _compare(got, want, frames, green="y" if name == "4" else None)


@pytest.mark.xfail(strict=True, reason=(
    "the older FadeIn difference, outside this head: FadeIn here tweens to the node's base opacity, where the "
    "release's target is the node as it is at FadeIn's begin (opacity 0 after FadeOut's finish()), so the "
    "release draws nothing of x from frame 9 (removers_review.out, case 1)"))
def test_review_1_fadein_in_the_stretch(pld_ir) -> None:
    want = _release("removers_review.out")["1"]
    _compare(_frames(pld_ir, _scene(SCENES["1"]), range(len(want))), want, range(9, 19))


def _todays(make):
    """`make()`'s wire, and its wire with no restore moved (today's emission)."""
    from palladion.timeline.compile import Compiler

    wire = make().to_wire()
    orig = Compiler._cleanup_after
    try:
        Compiler._cleanup_after = lambda self, a: None
        return wire, make().to_wire()
    finally:
        Compiler._cleanup_after = orig


@pytest.mark.parametrize("name", list(TODAYS))
def test_where_a_later_paint_write_may_come_the_emission_is_todays(name) -> None:
    """A writer of the faded node's fill may come after FadeOut begins (a later member, a
    branch beside it): the restore stays at FadeOut's own end, byte for byte today's."""
    wire, todays = _todays(lambda: _scene(SCENES[name]))
    assert wire == todays


@pytest.mark.parametrize("name", [pytest.param(n, marks=pytest.mark.xfail(strict=True, reason=f"{n}: {why}"))
                                  for n, (_, why) in TODAYS.items()])
def test_where_a_later_paint_write_may_come_the_releases_frames(pld_ir, name) -> None:
    frames, _ = TODAYS[name]
    want = _release("removers_review.out")[name]
    _compare(_frames(pld_ir, _scene(SCENES[name]), range(len(want))), want, frames)


@pytest.mark.xfail(strict=True, reason=(
    "the older FadeIn difference, outside this head: FadeIn here tweens to the node's base opacity, where the "
    "release's target is the node as it is at FadeIn's begin (opacity 0 after FadeOut's finish()), so the "
    "release draws nothing of x at frames 7-11 (removers_review.out, E6)"))
def test_e6_fadein_beside_it(pld_ir) -> None:
    want = _release("removers_review.out")["E6"]
    _compare(_frames(pld_ir, _scene(SCENES["E6"]), range(len(want))), want, range(7, 12))


@pytest.mark.xfail(strict=True, reason="E4, frames 6-11: the first FadeOut keeps today's emission (a later member "
                                       "writes x's fill): " + _SPLIT)
def test_e4_the_first_fadeout_before_a_paint_write(pld_ir) -> None:
    want = _release("removers_review.out")["E4"]
    _compare(_frames(pld_ir, _scene(SCENES["E4"]), range(len(want))), want, range(6, 12))


def test_review_3_a_follower_reads_the_follow_across_the_stretch(pld_ir, monkeypatch) -> None:
    """The review's case 3: remover_follower's scene with FadeOut(sq, shift=UP). sq follows b,
    so its translation clip is released on FadeOut's own interval and has no restore to move:
    sq is seen as the release sees it, and f, which follows sq, is drawn on every frame as with
    the restore at FadeOut's own end (the first head held sq's shifted end, y 1.0701, through
    the stretch). Its frames 9-11 are 0.92990, 0.97187, 0.99131, the default clock's (the
    release's are 0.845759, 0.929896, 0.971871, removers_review.out case 3: the follower's frame
    lag of AD7, before this head and after it alike)."""
    from palladion.timeline.compile import Compiler

    def scene():
        b, sq, f = P.Circle(radius=0.5), _x(), P.Dot(color=G)
        sq.always.next_to(b, P.RIGHT)
        f.always.next_to(sq, P.RIGHT)
        z = P.Triangle(color=B).shift(3 * P.RIGHT)
        s = TL.Scene(fps=30)
        s.add(z, b, sq, f)
        s.timeline = TL.Sequential(
            TL.Parallel(P.Succession(TL.Wait(0.1), P.FadeOut(sq, shift=P.UP, run_time=0.2), TL.Wait(0.1)),
                        b.animate(run_time=0.4).shift(P.UP)), z.animate(run_time=0.1).shift(P.UP))
        return s

    want = _release("removers_review.out")["3"]
    got = _frames(pld_ir, scene(), range(len(want)))
    _compare(got, want, range(len(want)), centre=False)
    np.testing.assert_allclose([got[k]["green"][1] for k in (9, 10, 11)], [0.92990, 0.97187, 0.99131], atol=1e-5)
    monkeypatch.setattr(Compiler, "_cleanup_after", lambda self, a: None)
    before = _frames(pld_ir, scene(), range(len(want)), "before")
    np.testing.assert_allclose([g["green"] for g in got], [b["green"] for b in before], atol=1e-6)


FALLBACK_SCENES = {
    "(a)": lambda x, y: ([P.Succession(_fade(x), P.FadeIn(x, run_time=0.2), TL.Wait(0.1))], False),
    "(b)": lambda x, y: ([P.Succession(_fade(x), x.animate(run_time=0.2).shift(P.UP), TL.Wait(0.1))], False),
    "(c)": lambda x, y: ([P.Succession(_fade(x), _fill(x, 0.3), TL.Wait(0.1))], False),
}


def _fallback(pld_ir, which: str) -> None:
    runs = _release("removers_fallback.out")
    want = next(v for k, v in runs.items() if k.startswith(which))
    _compare(_frames(pld_ir, _scene(FALLBACK_SCENES[which]), range(len(want))), want, range(len(want)))


def test_fallback_c_a_later_member_writing_the_fill_opacity_keeps_todays_emission() -> None:
    """removers_fallback (c): a later member writes x's fill opacity, which FadeOut's end value
    on x's opacity would hide: the emission is today's, byte for byte."""
    wire, todays = _todays(lambda: _scene(FALLBACK_SCENES["(c)"]))
    assert wire == todays


@pytest.mark.xfail(strict=True, reason="removers_fallback (c), frames 6-11: " + _SPLIT)
def test_fallback_c_a_later_member_writing_the_fill_opacity(pld_ir) -> None:
    _fallback(pld_ir, "(c)")


@pytest.mark.xfail(strict=True, reason=(
    "part 1's whole-object writes, outside this head: in the release the later member, a `.animate` of x built "
    "when the play is, interpolates x whole toward its target (fill opacity 1, made at construction), so x's "
    "opacity rises with the shift (removers_fallback.out (b), frames 7-12); here it writes the centre alone and "
    "x keeps FadeOut's end value"))
def test_fallback_b_a_later_member_writing_another_property(pld_ir) -> None:
    _fallback(pld_ir, "(b)")


@pytest.mark.xfail(strict=True, reason=(
    "the older FadeIn difference, outside this head: FadeIn here tweens to the node's base opacity, where the "
    "release's target is the node as it is at FadeIn's begin (opacity 0 after FadeOut's finish()), so the "
    "release draws nothing of x after FadeOut (removers_fallback.out (a))"))
def test_fallback_a_a_later_fadein(pld_ir) -> None:
    _fallback(pld_ir, "(a)")


# -- the emission: where the restore moves, and where it is today's, byte for byte ---------------
# remover_scenes.py's scenes, compiled from the repository's root (a wire's sites name files from the
# working directory) with sys.argv[0] "remover_scenes.py" (BuildInfo.script names the entry script).
# TODAY: sha256 of each wire at the base 996186dcf (the parent of this head's first commit), taken on
# macOS; MOVED: of this head's, taken on macOS. A platform without its own digests compares each wire
# with its own compile with no restore moved alone.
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
MOVED = {  # name: (sha256 on macOS, hidden trackers, restores written at a clean-up)
    "darwin": {
        "moved": "f8f0660ee75c32434e579860cabd0bad938aa8fe73e48ac402c545d041ffb804",
        "moved_of_no_length_known": "7605f3d971ef72ebe3e828584623ea27f9c542da81a8a1649ea2dd3d8a8bc43a",
        "opacity_writer_after": "84a149a95875ca1baa94e493637d4de624ab1e084a1956ffa20b55983c269823",
        "turn_after": "e1ddd7a4c28d300e8a6f1b6ebaf60687a511276237c6e1405c4a4bbb8ee84300",
        "via": "9cbe3a5bda335ef6177173fd4ea50de51d06a4137fb4d84ff996f31967cfccf8",
    },
}
HIDDEN = {"moved": (3, 2), "moved_of_no_length_known": (0, 1), "opacity_writer_after": (1, 1), "turn_after": (1, 1),
          "via": (1, 1)}


def _compiled(make, monkeypatch=None) -> dict:
    """`make()`'s wire, the compiler, the root's children when presence ran and after every
    clip and tracker was put on the scene, and the hidden trackers (`Compiler._capture`)."""
    from palladion.core import Tracker
    from palladion.timeline.compile import Compiler

    seen: dict = {}
    presence, trackers = Compiler.presence, Compiler.trackers

    def spy_presence(self):
        seen["at_presence"] = list(self.core.root.children)
        seen["touched"] = {id(n) for n, _ in self.touched.values()}
        return presence(self)

    def spy_trackers(self):
        trackers(self)
        seen["compiler"], seen["root"] = self, list(self.core.root.children)

    try:
        Compiler.presence, Compiler.trackers = spy_presence, spy_trackers
        seen["wire"] = make().to_wire()
    finally:
        Compiler.presence, Compiler.trackers = presence, trackers
    seen["hidden"] = [n for n in seen["root"] if isinstance(n, Tracker) and n.key and ".restore" in n.key]
    c = seen["compiler"]
    records = c.__dict__.get("_restore_records", {})
    seen["restores"] = sum(1 for recs in c.written.values() for r in recs if id(r) in records)
    return seen


def _scenes():
    from palladion.timeline.tests import remover_scenes

    return remover_scenes


@pytest.mark.parametrize("name", list(TODAY["darwin"]))
def test_where_the_restore_stays_the_wire_is_the_bases(name, monkeypatch) -> None:
    """A remover removed at its own end (a last member, no Succession, a group's member), one of
    no length whose begin is not known at compile, and one a later paint write may follow (a
    later member, a group's branch beside it, a nested group, a Parallel branch, a member of a
    faded group): the wire is the base's, byte for byte, and has no hidden tracker."""
    import hashlib

    monkeypatch.chdir(ROOT)
    monkeypatch.setattr(sys, "argv", ["remover_scenes.py"])
    make = getattr(_scenes(), name)
    got = _compiled(make)
    assert not got["hidden"] and not got["restores"]
    wire, todays = _todays(make)
    assert wire == todays == got["wire"]
    pinned = TODAY.get(sys.platform)
    if pinned is not None:
        assert hashlib.sha256(wire).hexdigest() == pinned[name]


@pytest.mark.parametrize("name", list(HIDDEN))
def test_where_the_restore_moves_two_compiles_agree_and_its_trackers_are_counted(name, monkeypatch) -> None:
    """A remover cleaned up after its own end with nothing that may follow it: its restore is
    written at the clean-up (one instant per property), its begin captured by hidden trackers,
    one per two components of a property, none for a member of no length (its begin known at
    compile). Two compiles give one wire (the trackers' keys are the member's place in the
    timeline), and it is the pinned one. S07_StableName's via() is one: its earlier FadeIn(d1)
    writes d1's own opacity, before the remover."""
    import hashlib

    monkeypatch.chdir(ROOT)
    monkeypatch.setattr(sys, "argv", ["remover_scenes.py"])
    make = getattr(_scenes(), name)
    one, two = _compiled(make), _compiled(make)
    assert one["wire"] == two["wire"]
    assert (len(one["hidden"]), one["restores"]) == HIDDEN[name]
    assert [t.key for t in one["hidden"]] == [t.key for t in two["hidden"]]
    pinned = MOVED.get(sys.platform)
    if pinned is not None:
        assert hashlib.sha256(one["wire"]).hexdigest() == pinned[name]


def test_the_hidden_trackers_are_in_no_scene_list_and_no_handles_writer(monkeypatch) -> None:
    """V3's condition: the trackers that capture a remover's begin are put on the scene after
    presence (with the trackers the scene reads), so presence, paint order and the scene-list
    model never see them (they are not under the root when presence runs, nor among the nodes
    the compile touched); no handle's writer is theirs (`writers`), no updater steps them
    (`stepped`), and the restore adds no writer of the faded node's property."""
    monkeypatch.chdir(ROOT)
    got = _compiled(_scenes().moved)
    c, hidden = got["compiler"], got["hidden"]
    assert len(hidden) == 3
    at_presence = {id(n) for n in got["at_presence"]}
    stepped = c.__dict__.get("_stepped", set())
    for t in hidden:
        assert id(t) not in at_presence and id(t) not in got["touched"]
        assert c.writers(t, "value") == [] and (id(t), "value") not in stepped
    x = next(n for n in got["root"] if n.type_name == "Square") if any(n.type_name == "Square" for n in got["root"]) \
        else None
    if x is not None:
        assert [type(a).__name__ for a in c.writers(x, "opacity")] == ["FadeOut"]


HIDDEN_PER_REPRO = {"1": 1, "2": 1, "2e": 1, "4": 1, "5": 1, "6": 1, "7": 1, "8": 0}


@pytest.mark.parametrize("name", list(HIDDEN_PER_REPRO))
def test_hidden_trackers_on_the_reviews_repros(name) -> None:
    """The cost on the review's eight repros: one tracker for FadeOut(x)'s opacity in each,
    none in 8 (a member of no length, its begin known at compile)."""
    assert len(_compiled(lambda: _scene(SCENES[name]))["hidden"]) == HIDDEN_PER_REPRO[name]


def test_a_later_morph_reads_the_restore_at_compile() -> None:
    """A morph of the faded node in a later play reads its opacity at compile (`held`), before
    the restore's instant is written: it reads the restore (1, x as FadeOut began), as its check
    after every clip does, so the scene builds (base_outcomes' own0529, own0855 and gen0495 are
    this shape), and inside the Succession the end value (0) holds."""
    from palladion.timeline.compile import Compiler

    def scene():
        x, t = _x(), P.Star(color=G)
        s = TL.Scene(fps=30)
        s.add(x)
        succession = P.Succession(_fade(x), TL.Wait(0.2))
        morph = P.TransformFromCopy(x, t)
        s.timeline = TL.Sequential(succession, morph)
        return s, x, succession, morph

    s, x, succession, morph = scene()
    held: dict = {}
    trackers = Compiler.trackers

    def spy(self):  # inside the compile, before the wire is rolled back
        trackers(self)
        held["morph"] = self.held(x.node, "opacity", at=morph)
        held["wait"] = self.held(x.node, "opacity", at=succession.animations[1])

    try:
        Compiler.trackers = spy
        s.to_wire()
    finally:
        Compiler.trackers = trackers
    assert held == {"morph": (1.0,), "wait": (0.0,)}
