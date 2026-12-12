"""A remover's end restore lands with its removal, as the release restores inside
`clean_up_from_scene` (c3/v1-remover-restore): every remover of the SDK in each place where its
own end and its clean-up can differ, every frame of what is seen of it against the release
(docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/removers_restore.out, read in place),
under the default clock on the frame grid."""

from __future__ import annotations

import ast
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
    monkeypatch.setattr(Compiler, "_deferred_restore", lambda self, interval, node: None)
    before = _follower_frames(pld_ir, range(len(rows)))
    np.testing.assert_allclose([g[1] for g in got], [b[1] for b in before], atol=1e-6)


def test_a_remover_whose_node_another_member_animates_before_the_clean_up_builds(pld_ir) -> None:
    """Succession(FadeOut(x), FadeIn(x), Wait): the hold to the clean-up would overlap FadeIn's
    clip of x's opacity, so FadeOut's restore stays at its own end (FadeIn writes from there
    on), and the scene builds (the corpus's gen0124 shape)."""
    x = P.Square(color=R, fill_opacity=1, stroke_width=0)
    s = TL.Scene(fps=30)
    s.add(x)
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(x, run_time=0.2), P.FadeIn(x, run_time=0.2), TL.Wait(0.1)))
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr
