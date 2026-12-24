"""Composed plays, frame by frame: a `Succession`'s members, a lagged group's, and an animation
beside one that writes what it reads, drawn as the pinned Manim draws them (its runs are read in
place, from the ledger that recorded them)."""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import timeline as TL
from palladion.mobject.handle import Mobject

ROOT = Path(__file__).resolve().parents[4]
RUNS = ROOT / "docs" / "doperpowers" / "ledgers" / "2026-12-11-p1-c3-frame-clock-runs"
R, G, B = P.PURE_RED, P.PURE_GREEN, P.PURE_BLUE
SOLID = {"fill_opacity": 1, "stroke_width": 0}


def _draws(pld_ir, frame: int) -> list:
    """What the built scene draws at `frame` (`tests/parity/evaluated.py`)."""
    here = str(ROOT / "tests" / "parity")
    if here not in sys.path:
        sys.path.insert(0, here)
    import evaluated

    return evaluated.draws(pld_ir.exe, pld_ir.tmp / "scene.pldn", frame)


def _build(pld_ir, scene) -> None:
    p = pld_ir.build(scene)
    assert p.returncode == 0, p.stderr


def _sq_at(colour, x, y):
    return P.Square(side_length=0.5, color=colour, **SOLID).move_to([float(x), float(y), 0.0])


def _then_marker(item, *mobjects, fps=10):
    """`item`, then a 0.1 s play of a green square, whose start says where the item ends."""
    s = TL.Scene(fps=fps)
    z = _sq_at(G, 0, 3)
    s.add(z, *mobjects)
    s.timeline = TL.Sequential(item, z.animate(run_time=0.1).shift(P.UP))
    return s


def _solved_bounds(pld_ir) -> tuple:
    """The built package's solved intervals (`pld-ir dump`, `baked.solved`, in frames): the start of
    the last clip's interval (the marker play after the block's) and the root's end."""
    import subprocess

    dump = subprocess.run([pld_ir.exe, "dump", str(pld_ir.tmp / "scene.pldn")], capture_output=True, text=True,
                          check=True).stdout
    package = json.loads(dump[dump.index("\n{") + 1:] if not dump.lstrip().startswith('{"_type"') else dump)
    solved = package["baked"]["solved"]
    starts = [solved[c["interval"]]["start"] for t in package["composition"]["tracks"] for c in t["clips"]]
    return max(starts), max(e["end"] for e in solved)


def _runs_out(name: str = "succession_turns.out") -> dict:
    """A run file in the frame format of succession_turns.py, read in place (absent is a failure):
    per block, per frame, per subject, None where nothing is drawn (off the scene, no ink, no
    opacity), else (centre, box, opacity)."""
    import ast

    out, rows = {}, None
    for line in (RUNS / name).read_text().splitlines():
        if ": covered " in line and not line.startswith(" "):
            rows = out[line.split(": covered ", 1)[0]] = []
        elif line.startswith("  frame ") and rows is not None:
            row = {}
            for part in line.split(": ", 1)[1].split("; "):
                colour, on, rest = part.split(" ", 2)
                centre = ast.literal_eval(rest.split("centre ", 1)[1].split(" box ", 1)[0])
                box = ast.literal_eval(rest.split(" box ", 1)[1].split(" opacity ", 1)[0])
                op = float(rest.split(" opacity ", 1)[1])
                inked = box is not None and (box[2] - box[0] > 1e-6 or box[3] - box[1] > 1e-6)
                row[colour] = (centre, box, op) if on == "on" and op > 1e-6 and inked else None
            rows.append(row)
    return out


def _compare_run(pld_ir, scene, block: str, read: str, run: str = "succession_turns.out", after: int = 3,
                 names: dict | None = None) -> None:
    """The build's frames against the run's block: the build's two plays last the block's play
    and the `after` frames of the play after it (the release's frame count), and on each frame
    what is drawn per colour (presence, and the centre, or the box, and the opacity), N included.
    `names`: the run's subject -> the colour the build draws it in (each subject's own by default).
    Under `read="centres"` the subjects share one colour and are compared as one sorted list of
    centres and opacities."""
    want = _runs_out(run)[block]
    _build(pld_ir, scene)
    assert _solved_bounds(pld_ir) == (len(want) - after, len(want)), block
    names = names or {}

    def inked(d):
        return d["box"] is not None and d["opacity"] > 1e-6 and \
            (d["box"][2] - d["box"][0] > 1e-6 or d["box"][3] - d["box"][1] > 1e-6)
    for k, row in enumerate(want):
        ds = _draws(pld_ir, k)
        if read == "centres":
            colour = next(iter(set(names.values())))
            got = sorted((((d["box"][0] + d["box"][2]) / 2, (d["box"][1] + d["box"][3]) / 2), d["opacity"])
                         for d in ds if d["colour"] == colour and inked(d))
            w = sorted((v[0], v[2]) for v in row.values() if v is not None)
            assert len(got) == len(w), f"{block}: frame {k}: built {got}, the release {w}"
            for (gc, go), (wc, wo) in zip(got, w):
                np.testing.assert_allclose(gc, wc, atol=1e-5, err_msg=f"{block}: frame {k}")
                np.testing.assert_allclose(go, wo, atol=1e-5, err_msg=f"{block}: frame {k} opacity")
            continue
        for subject, w in row.items():
            got = [d for d in ds if d["colour"] == names.get(subject, subject) and inked(d)]
            assert (not got) == (w is None), f"{block}: frame {k}: {subject}: built {got}, the release {w}"
            if w is None:
                continue
            (x0, y0, x1, y1), op = got[0]["box"], got[0]["opacity"]
            if read == "box":
                np.testing.assert_allclose((x0, y0, x1, y1), w[1], atol=2e-3, err_msg=f"{block}: frame {k}: {subject}")
            else:
                np.testing.assert_allclose(((x0 + x1) / 2, (y0 + y1) / 2), w[0], atol=1e-5,
                                           err_msg=f"{block}: frame {k}: {subject}")
            np.testing.assert_allclose(op, w[2], atol=1e-5, err_msg=f"{block}: frame {k}: {subject} opacity")


# -- a Succession's members ----------------------------------------------------------------------


def _nonown_run() -> dict:
    """nonown_members.out: per case, per frame, (on, value)."""
    import ast

    cases: dict = {}
    for line in (RUNS / "nonown_members.out").read_text().splitlines():
        if not line.startswith(" "):
            rows = cases[line.rstrip(":")] = []
        else:
            on, value = line.split(": ", 1)[1].split(" ", 1)
            rows.append((on == "on", ast.literal_eval(value)))
    return cases


_LINE = lambda: P.Line(P.LEFT, P.RIGHT, color=R)  # noqa: E731
_FILLED = lambda: P.Square(color=R, fill_opacity=1, stroke_width=0)  # noqa: E731
_NONOWN = {  # name: (make, its animation, what is read, on the scene from the start)
    ".animate": (_FILLED, lambda m, r: m.animate(run_time=r).shift(P.RIGHT), "centre", True),
    "Create": (_LINE, lambda m, r: P.Create(m, run_time=r), "extent", False),
    "FadeIn": (_FILLED, lambda m, r: P.FadeIn(m, run_time=r), "opacity", False),
    "Wait": (lambda: P.Dot(color=R), None, "x", True),
    "MoveAlongPath": (lambda: P.Dot(color=R), lambda m, r: P.MoveAlongPath(m, P.Line(P.LEFT, P.RIGHT), run_time=r),
                      "centre", True),
    "GrowFromCenter": (_FILLED, lambda m, r: P.GrowFromCenter(m, run_time=r), "width", False),
    "Write": (_LINE, lambda m, r: P.Write(m, run_time=r), "extent", False),
}
_SHAPES = {"23/30, X(23/30), 23/30": (23 / 30, 23 / 30, 23 / 30), "0.1, X(0.2), 0.1": (0.1, 0.2, 0.1)}


def _drawn(read: str, on: bool, value):
    """What a frame shows of the property: None where nothing of it is seen (off the scene, a
    trim window of no length, no opacity, no width)."""
    if not on or value is None:
        return None
    if read == "extent":
        return None if value[1] - value[0] < 1e-6 else value
    if read in ("opacity", "width"):
        return None if value < 1e-6 else value
    return value


def _read(pld_ir, scene, read: str, frames) -> list:
    _build(pld_ir, scene)
    out = []
    for k in frames:
        ds = [d for d in _draws(pld_ir, k)
              if d["colour"] == "red" and d["box"] is not None and d["opacity"] > 0]
        if not ds:
            out.append(None)
            continue
        (x0, y0, x1, y1), op = ds[0]["box"], ds[0]["opacity"]
        value = {"extent": (x0, x1), "opacity": op, "width": x1 - x0, "centre": ((x0 + x1) / 2, (y0 + y1) / 2),
                 "x": (x0 + x1) / 2}[read]
        out.append(_drawn(read, True, value))
    return out


# In Manim's floats 23 frames of 1/30 s stop short of 23/30 s, so it hands over a frame later, which
# shows only where a member's start moves what stood elsewhere.
_CASES = [(n, s) for n in sorted(_NONOWN) for s in sorted(_SHAPES) if (n, s[:5]) != ("MoveAlongPath", "23/30")]


@pytest.mark.parametrize("name, shape", _CASES)
def test_a_succession_member_whose_window_is_not_whole_frames_is_drawn_on_the_groups_clock(pld_ir, name, shape) -> None:
    """Every frame of the member's drawn property is the pinned run's: its trim window, opacity,
    centre or width; for a Wait, the shift after it."""
    make, anim, read, on0 = _NONOWN[name]
    a, x, b = _SHAPES[shape]
    m = make()
    members = (TL.Wait(a), TL.Wait(x), m.animate(run_time=0.1).shift(P.RIGHT), TL.Wait(b)) if anim is None else \
        (TL.Wait(a), anim(m, x), TL.Wait(b))
    run = _nonown_run()[f"{name} [{shape}]"]
    got = _read(pld_ir, _then_marker(P.Succession(*members), *((m,) if on0 else ()), fps=30), read, range(len(run)))
    if read == "x":
        got = [None if g is None else g - got[0] for g in got]
    for k, (g, w) in enumerate(zip(got, [_drawn(read, on, v) for on, v in run], strict=True)):
        assert (g is None) == (w is None), f"frame {k}: built {g}, the release {w}"
        if w is not None:
            np.testing.assert_allclose(g, w, atol=1e-5, err_msg=f"frame {k}")


def test_a_remover_at_a_hand_off_stays_off(pld_ir) -> None:
    """handoff_restore.out: Succession(FadeOut(a, 0.5 s), Wait(0.5)) holds a at opacity 0 to the
    Succession's end; here a leaves at its fade's own end, and nothing of it is drawn again."""
    want = [(m.group(1) == "on", float(m.group(2))) for m in re.finditer(
        r"^  frame \d+: a (on|off) opacity (\S+)$", (RUNS / "handoff_restore.out").read_text(), re.M)]
    assert len(want) == 11
    a = P.Square(side_length=1, color=R, **SOLID)
    _build(pld_ir, _then_marker(P.Succession(P.FadeOut(a, run_time=0.5), TL.Wait(0.5)), a))
    assert _solved_bounds(pld_ir) == (10, 11)
    got = [max((d["opacity"] for d in _draws(pld_ir, k) if d["colour"] == "red"), default=0.0) for k in range(11)]
    assert got == pytest.approx([op if on else 0.0 for on, op in want], abs=2e-5)


def test_a_member_of_no_length_shows_its_end_at_its_hand_off(pld_ir) -> None:
    """succession_turns.out, zero-length member: the dot along (0, 0)->(1, 1) in 0 s between two
    waits. The member's finish is the only thing that moves the dot."""
    d = P.Dot(color=R)
    move = P.MoveAlongPath(d, P.Line([0.0, 0.0, 0.0], [1.0, 1.0, 0.0]), run_time=0, rate_func=P.linear)
    _compare_run(pld_ir, _then_marker(P.Succession(TL.Wait(0.2), move, TL.Wait(0.2)), d, fps=30),
                 "zero-length member", "centre")


def test_a_succession_whose_last_member_finishes_early_lasts_its_own_run_time(pld_ir) -> None:
    """play_length.out, R1a: Succession(FadeIn(dot, 1), rate_func=2t) takes 30 frames though its
    member finishes at frame 15."""
    fade = P.FadeIn(P.Dot(color=R), run_time=1)
    _build(pld_ir, _then_marker(TL.Sequential(P.Succession(fade, rate_func=lambda t: 2 * t), TL.Wait(0.5)), fps=30))
    assert _solved_bounds(pld_ir) == (45, 48)


def test_a_succession_in_a_group_lasts_its_members(pld_ir) -> None:
    """nested_frames.out: AnimationGroup(Succession(FadeToColor(VGroup(a, b), 3.7 s, lag 0.5))) at 30
    fps, the marker from frame 111."""
    a, b = _sq_at(R, 0, 0), _sq_at(R, 0, 1)
    fade = P.FadeToColor(P.VGroup(a, b), P.GREEN, run_time=3.7, lag_ratio=0.5, rate_func=P.smooth)
    _build(pld_ir, _then_marker(P.AnimationGroup(P.Succession(fade)), a, b, fps=30))
    assert _solved_bounds(pld_ir) == _nested_out()["nested Succession"][0] == (111, 114)


def test_a_succession_whose_rate_stops_short_finishes_its_member_at_its_end(pld_ir) -> None:
    """Under a rate of 0.5 t a Succession leaves its member half way until it ends, and there the
    member is finished: a at y 1 from the group's end on, where Manim holds it at 0.5 beside a
    longer play (nested_frames.out, "Succession in a group under 0.5 t")."""
    a = _sq_at(R, 0, 0)
    move = P.Succession(a.animate(run_time=0.5, rate_func=P.linear).shift(P.UP), rate_func=lambda t: 0.5 * t)
    _build(pld_ir, _then_marker(TL.Parallel(P.AnimationGroup(move), TL.Wait(1.0)), a))
    ys = [next((d["box"][1] + d["box"][3]) / 2 for d in _draws(pld_ir, k) if d["colour"] == "red") for k in range(10)]
    assert ys == pytest.approx([0, .1, .2, .3, .4, *[1.0] * 5], abs=1e-6)


# -- what holds one item, or none ----------------------------------------------------------------

def _empty(kind: str):
    return P.LaggedStartMap(P.FadeOut, P.VGroup(), run_time=1) if kind == "LaggedStartMap" else \
        TL.Parallel() if kind == "Parallel" else getattr(P, kind)(run_time=1)


@pytest.mark.parametrize("kind", ["Parallel", "AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession"])
def test_a_group_that_holds_nothing_builds(pld_ir, kind) -> None:
    _build(pld_ir, _then_marker(_empty(kind), fps=30))


def test_a_parallel_of_one_item_lasts_as_the_item(pld_ir) -> None:
    _build(pld_ir, _then_marker(TL.Parallel(TL.Wait(23 / 30)), fps=30))
    assert _solved_bounds(pld_ir) == (23, 26)


def test_groups_in_groups_build() -> None:
    """refused_default.py's shapes: a group in a group, either way and of either kind, a library
    composite in a group, a Succession with a remover before its last member, Blink, a short reader
    before a writer of what it reads."""
    import runpy

    shapes = list(runpy.run_path(str(RUNS / "refused_default.py"))["shapes"]())
    assert shapes
    for _, s in shapes:
        s.to_wire()


# -- lagged members ------------------------------------------------------------------------------


def test_a_lagged_fade_out_beside_a_longer_play_ends_at_its_own_end(pld_ir) -> None:
    """short_lagged.out: FadeOut(a, b, 0.5 s, lag_ratio 0.5, smooth) beside Wait(1), every frame the
    run's."""
    a, b = _sq_at(R, 0, 0), _sq_at(B, 0, 1)
    fade = P.FadeOut(a, b, run_time=0.5, lag_ratio=0.5, rate_func=P.smooth)
    _compare_run(pld_ir, _then_marker(TL.Parallel(fade, TL.Wait(1.0)), a, b), "FadeOut(a, b, lag 0.5, smooth)",
                 "centre", run="short_lagged.out", after=1)


def _nested_out() -> dict:
    """nested_frames.out (the release): per block, (marker start, root end) and its frame lines' text."""
    out, cur = {}, None
    for line in (RUNS / "nested_frames.out").read_text().splitlines():
        if ": marker start " in line and not line.startswith(" "):
            name, rest = line.split(": marker start ")
            start, end = (int(v) for v in rest.split(", root end "))
            cur = out[name] = ((start, end), [])
        elif line.startswith("  frame ") and cur is not None:
            cur[1].append(line.split(": ", 1)[1])
    return out


@pytest.mark.parametrize("rate", ["linear", "lambda t: t"])
def test_a_member_spanning_its_groups_window_is_clipped_to_its_end(pld_ir, rate) -> None:
    """nested_frames.out, "scaled member, two members": FadeToColor(VGroup(a, b), 0.5 s, lag 0.5)
    beside Homotopy(c, 0.5 s) in one AnimationGroup beside Wait(1): c holds x 1 on frames 5-10, under
    P.linear and under a `lambda t: t`, which clips nothing itself."""
    block = "scaled member, two members"
    bounds, lines = _nested_out()[block if rate == "linear" else f"{block}, rate lambda t: t"]
    a, b, c = _sq_at(R, -2, -1), _sq_at(R, -1, -1), _sq_at(B, 0, 0)
    group = P.AnimationGroup(P.FadeToColor(P.VGroup(a, b), P.GREEN, run_time=0.5, lag_ratio=0.5, rate_func=P.smooth),
                             P.Homotopy(lambda x, y, z, t: (x + t, y, z), c, run_time=0.5,
                                        rate_func=P.linear if rate == "linear" else (lambda t: t)))
    _build(pld_ir, _then_marker(TL.Parallel(group, TL.Wait(1.0)), a, b, c))
    assert _solved_bounds(pld_ir) == bounds
    for k, line in enumerate(lines):
        x0, _, x1, _ = next(d["box"] for d in _draws(pld_ir, k) if d["colour"] == "blue")
        assert (x0 + x1) / 2 == pytest.approx(float(line.split()[2]), abs=1e-5), f"frame {k}"


@pytest.mark.parametrize("lag", [0.2, 0.4])
def test_a_lagged_fade_of_what_stands_in_the_world_fades_its_members(pld_ir, lag) -> None:
    """nested_frames.out, "rigid carrier": FadeOut(InWorld(a, b), 0.5 s, linear, lagged) beside
    Wait(1), against the release's VGroup: the carrier paints nothing and is no part, so the fade has
    two; every frame's drawn opacities are the run's."""
    import struct
    import subprocess

    from palladion.core.nodes import Camera

    bounds, lines = _nested_out()["rigid carrier" if lag == 0.2 else "rigid carrier, lag 0.4"]
    g = P.InWorld(_sq_at(R, 0, 0), _sq_at(B, 0, 1))
    fade = P.FadeOut(g, run_time=0.5, lag_ratio=lag, rate_func=P.linear)
    _build(pld_ir, _then_marker(TL.Parallel(fade, TL.Wait(1.0)), Mobject(Camera(key="camera")), g))
    assert _solved_bounds(pld_ir) == bounds
    for k, line in enumerate(lines):
        parts = line.split()
        want = [round(float(parts[i + 2]), 6) for i in range(0, len(parts), 3) if parts[i + 1] == "on"]
        want = [w for w in want if w > 1e-6]
        snap = json.loads(subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / "scene.pldn"), "--frame", str(k)],
                                         capture_output=True, text=True, check=True).stdout)
        got = [struct.unpack(">f", bytes.fromhex(d["opacity"].split(":")[1]))[0]
               for c in snap["tier1"].get("cards", []) for d in c.get("draws", [])]
        assert sorted(got) == pytest.approx(sorted(want), abs=1e-6), f"frame {k}"


# -- an animation beside one that writes what it reads -------------------------------------------

def test_two_copies_of_one_source_leave_together(pld_ir) -> None:
    """tfc_writers.out: TransformFromCopy(a, b) beside TransformFromCopy(a, c), both reading a."""
    a = _sq_at(R, 0, 0)
    play = TL.Parallel(P.TransformFromCopy(a, _sq_at(R, 1, 1)), P.TransformFromCopy(a, _sq_at(R, 2, -1)))
    _compare_run(pld_ir, _then_marker(play, a), "TransformFromCopy(a, b) beside TransformFromCopy(a, c)", "centres",
                 run="tfc_writers.out", after=1, names={"a": "red", "b": "red", "c": "red"})


def test_a_move_along_a_path_beside_its_own_drawing_is_refused() -> None:
    d, path = P.Dot(), P.Line(P.LEFT, P.RIGHT)
    s = TL.Scene(fps=10)
    s.add(d)
    s.timeline = TL.Parallel(P.MoveAlongPath(d, path), P.Create(path))
    with pytest.raises(NotImplementedError, match="^MoveAlongPath walks the whole of its path, and this path's visible "
                                                  "range changes while the object moves along it"):
        s.to_wire()


_MATCHING_ROWS = ["FadeIn target_position", "FadeOut target_position", "builder next_to", "builder move_to",
                  "builder align_to", "FocusOn", "MoveAlongPath", "FadeOut target_position beside a move",
                  "builder next_to beside a move", "builder move_to beside a move", "FocusOn beside a move",
                  "GrowFromPoint", "TransformFromCopy source"]


def _reader_beside(name: str):
    """read_rows.py's scene for block `name`: a red square a at (-2, 0) (on the scene unless the
    reader puts it on), a blue square b at (0, 1), the reader beside a writer of what it reads (b
    shifted right, or moved along (-1, -1)-(1, -1) linearly: "beside a move")."""
    base = name[:-len(" beside a move")] if name.endswith(" beside a move") else name
    a, b = _sq_at(R, -2, 0), _sq_at(B, 0, 1)
    if base == "MoveAlongPath":  # a and its path, no b
        path = P.Line(P.LEFT, P.RIGHT)
        return _then_marker(TL.Parallel(path.animate.shift(P.UP), P.MoveAlongPath(a, path)), a, path)
    reader = {"FadeIn target_position": lambda: P.FadeIn(a, target_position=b),
              "FadeOut target_position": lambda: P.FadeOut(a, target_position=b),
              "GrowFromPoint": lambda: P.GrowFromPoint(a, b),
              "builder next_to": lambda: a.animate.next_to(b, P.DOWN),
              "builder move_to": lambda: a.animate.move_to(b),
              "builder align_to": lambda: a.animate.align_to(b, P.LEFT),
              "FocusOn": lambda: P.FocusOn(b, color=P.RED, run_time=1),
              "TransformFromCopy source": lambda: P.TransformFromCopy(b, a)}[base]()
    writer = (P.MoveAlongPath(b, P.Line([-1.0, -1.0, 0.0], [1.0, -1.0, 0.0]), rate_func=P.linear)
              if name.endswith(" beside a move") else b.animate.shift(P.RIGHT))
    brought_on = base in ("FadeIn target_position", "GrowFromPoint", "FocusOn", "TransformFromCopy source")
    return _then_marker(TL.Parallel(writer, reader), b, *(() if brought_on else (a,)))


@pytest.mark.parametrize("name", _MATCHING_ROWS)
def test_a_reader_beside_a_writer_of_what_it_reads(pld_ir, name) -> None:
    """read_rows.out: each reader beside a shift or a move of the object it reads, every subject's
    centre and opacity on every frame as the pinned run's (a path, drawn, is not a subject)."""
    want = _runs_out("read_rows.out")[name]
    _build(pld_ir, _reader_beside(name))
    assert _solved_bounds(pld_ir) == (len(want) - 1, len(want)), name
    for k, row in enumerate(want):
        ds = [d for d in _draws(pld_ir, k)
              if d["colour"] != "green" and d["box"] is not None and d["opacity"] > 1e-6 and
              (d["box"][2] - d["box"][0] > 1e-6 or d["box"][3] - d["box"][1] > 1e-6) and
              not (name == "MoveAlongPath" and d["box"][3] - d["box"][1] < 0.1)]
        got = sorted(((d["box"][0] + d["box"][2]) / 2, (d["box"][1] + d["box"][3]) / 2, d["opacity"]) for d in ds)
        rel = sorted((v[0][0], v[0][1], v[2]) for v in row.values() if v is not None)
        assert len(got) == len(rel), f"{name}: frame {k}: built {got}, the release {rel}"
        for g, r in zip(got, rel):
            np.testing.assert_allclose(g, r, atol=2e-5, err_msg=f"{name}: frame {k}")
