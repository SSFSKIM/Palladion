"""What a play puts on the scene at its begin, as the pinned release does it
(`Scene.add_mobjects_from_animations`, an introducer's `_setup_scene`), drawn by the
scene-list model's arm, the default since C3 `AD17`'s stage C. One test per release fact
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
is shorter than a frame (Manim draws its first frame; `PresenceMixin._hold_a_frame`)."""

from __future__ import annotations

import json
import struct
import subprocess
from pathlib import Path

import pytest

import palladion as P
from palladion import timeline as TL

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
}
FACTS = {
    "L1": ["first", "whole", "alone", "uncreate", "fadetransform", "same_play"],
    "L2": ["on_already", "intro_on"],
    "L3": ["partly", "group_lift", "member_then_owner"],
    "L4": ["succession", "lagged"],
    "L5": ["readd"],
    "L6": ["earlier", "owner_then_member"],
}


def scene(name: str, remove=None, **kw) -> TL.Scene:
    added, plays = SHAPES[name]
    o = _objs()
    s = TL.Scene(fps=FPS, **kw)
    s.add(o["bys"], *[o[k] for k in added])
    s.timeline = TL.Sequential(*[TL.Wait(0.5) if p == WAIT else remove(p[1]) if isinstance(p, tuple) else p
                                 for p in plays(o)])
    return s


def release(name: str) -> list[tuple[int, list]]:
    """The record's frames as (frame of the scene, drawn): a play's row at its time into it
    after the plays and waits before it (a wait draws no row; the scene's plays run the
    record's run times); the row after the last play at the scene's end."""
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
        out += [(start + round(t * FPS), drawn) for t, drawn in got]
        start += len(got)
    return out + [(start, by_play["after"][0][1])]


def built(pld_ir, s, frames) -> dict:
    """Each frame's drawn keyed leaves in paint order, each with its stroke opacity (its
    paint's alpha times the draw's opacity), from the built package."""
    def f32(x: str) -> float:
        return struct.unpack(">f", bytes.fromhex(x[4:]))[0]

    b = pld_ir.build(s)
    assert b.returncode == 0, b.stderr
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
            if k is not None and d.get("stroke"):
                row.append([k, round(f32(d["paint"]["value"]["color"]["w"]) * f32(d.get("opacity", "f32:3f800000")),
                                     3)])
        out[f] = row
    return out


def differences(pld_ir, name: str, **kw) -> list:
    """Where the built frames leave the release's: a frame whose drawn leaves or their order
    differ, and a drawn leaf's stroke opacity off by more than 0.002 at the first, middle or
    last frame of a play. A leaf at opacity 0 draws nothing and is left out on both sides
    (the release keeps a faded-in leaf's first frame and a lagged member past its fade on
    its lists at 0; the engine draws neither)."""
    want = release(name)
    got = built(pld_ir, scene(name, **kw), [f for f, _ in want])
    marks = {want[0][0], want[-1][0], want[-2][0]}
    runs: list = []
    for f, drawn in want:  # a play's frames run consecutively; a jump starts the next play
        if not runs or f != runs[-1][-1] + 1:
            runs.append([])
        runs[-1].append(f)
    marks |= {r[0] for r in runs} | {r[len(r) // 2] for r in runs} | {r[-1] for r in runs}
    out = []
    for f, drawn in want:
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
    """Every shape of the fact, on the default (the scene-list model's arm, solved route)."""
    wrong = {n: d for n in FACTS[fact] if (d := differences(pld_ir, n))}
    assert not wrong, wrong


@pytest.mark.parametrize("name", ["first", "succession"])
def test_the_solved_route_draws_the_releases_frames(name, pld_ir, needs_solver) -> None:
    assert not differences(pld_ir, name)


@pytest.mark.parametrize("name", ["first", "succession"])
def test_the_windows_route_draws_the_releases_frames(name, pld_ir, windows_route) -> None:
    assert not differences(pld_ir, name)


@pytest.mark.parametrize("fact", sorted(FACTS))
def test_manims_frame_clock_draws_the_releases_frames(fact, pld_ir) -> None:
    """Under `frame_clock="manim"` the model's arm draws too (C3 AD17 stage C leaves the option
    on it: its two-arm ratchet moves no case from a match), every shape of every fact."""
    wrong = {n: d for n in FACTS[fact] if (d := differences(pld_ir, n, frame_clock="manim"))}
    assert not wrong, wrong


@pytest.mark.parametrize("name", ["member_removed_then_owner", "no_frame_remover"])
def test_the_third_reads_kinds_draw_the_releases_frames(name, pld_ir, needs_solver, remove_class) -> None:
    assert not differences(pld_ir, name, remove=remove_class)
