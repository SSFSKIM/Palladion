"""Timing, tracks and bakes end to end (K1.c): a scene written with the SDK, built by
`pld-ir`, carries its solved times, resolved predecessors and baked springs, and each
build-stage diagnostic names the author's file and line.

Run by ctest (`pld_eval_python`), which passes the built `pld-ir` in PALLADION_PLD_IR.
"""

from __future__ import annotations

import inspect
import json
import os
import subprocess
from pathlib import Path

import pytest

from palladion.core import FROM_CURRENT, Group, Scene

PLD_IR = os.environ.get("PALLADION_PLD_IR", "")
if not PLD_IR:
    pytest.fail("PALLADION_PLD_IR is not set: this test runs under ctest (pld_eval_python)", pytrace=False)


def build(scene: Scene, tmp: Path, name: str = "scene") -> subprocess.CompletedProcess:
    wire = tmp / f"{name}.wire"
    scene.write_wire(wire)
    return subprocess.run([PLD_IR, "build", str(wire), "-o", str(tmp / f"{name}.pldn")], capture_output=True, text=True)


def baked(tmp: Path, name: str = "scene") -> dict:
    out = subprocess.run([PLD_IR, "dump", str(tmp / f"{name}.pldn")], capture_output=True, text=True, check=True)
    return json.loads(out.stdout)["baked"]


def diagnostics(p: subprocess.CompletedProcess) -> list[dict]:
    return [json.loads(line) for line in p.stderr.splitlines() if line.startswith("{")]


def here() -> int:
    return inspect.currentframe().f_back.f_lineno


def spans(b: dict) -> list[tuple[int, int]]:
    return [(s["start"], s["end"]) for s in b["solved"]]


def test_a_package_carries_solved_times_predecessors_and_bakes(tmp_path: Path) -> None:
    s = Scene(fps=60)
    dot = Group(key="dot")
    s.add(dot)
    a, b = s.beat(1.0), s.beat(0.5)
    s.timeline = s.seq(a, b)
    dot.animate("opacity", to=0.25, during=a)
    dot.spring("opacity", target=1.0, during=b, stiffness=100, damping=20)
    p = build(s, tmp_path)
    assert p.returncode == 0, p.stderr
    out = baked(tmp_path)
    assert spans(out) == [(0, 60), (60, 90), (0, 90)]
    assert [(r["track"], r["clip"], r["predecessor"]) for r in out["resolved_from"]] == [(0, 0, -1), (0, 1, 0)]
    assert [(t["track"], t["clip"]) for t in out["tracks"]] == [(0, 1)]

    # Two builds are byte for byte equal, the bake included.
    assert build(s, tmp_path, "again").returncode == 0
    assert (tmp_path / "scene.pldn").read_bytes() == (tmp_path / "again.pldn").read_bytes()


def test_the_predecessor_follows_solved_boundaries(tmp_path: Path) -> None:
    # Branch one: w [0, 5) then x [5, 15) frames. Branch two: an elastic beat
    # preferring 12 frames, then y, which a cue at frame 20 pins. At preferred
    # durations y would start at 12, while x still runs; solved, it starts at 20 and
    # starts from x's end value.
    s = Scene(fps=60)
    dot = Group(key="dot")
    s.add(dot)
    w, x = s.beat(5 / 60), s.beat(10 / 60)
    e, y = s.beat(12 / 60, min=0, max=1), s.beat(10 / 60)
    s.timeline = s.par(s.seq(w, x), s.seq(e, y))
    s.constrain(s.cue("now", 20 / 60), y.start, lo=0, hi=0)
    dot.animate("opacity", start=0.0, to=0.5, during=w)
    dot.animate("opacity", start=0.5, to=1.0, during=x)
    dot.animate("opacity", to=0.0, during=y)  # from the current value
    p = build(s, tmp_path)
    assert p.returncode == 0, p.stderr
    out = baked(tmp_path)
    assert spans(out)[3] == (20, 30)
    assert [(r["clip"], r["predecessor"]) for r in out["resolved_from"]] == [(2, 1)]


@pytest.mark.parametrize("case", ["grid", "conflict", "overlap", "ambiguous", "spring_start"])
def test_each_diagnostic_names_the_authors_line(case: str, tmp_path: Path) -> None:
    s = Scene(fps=60)
    dot = Group(key="dot")
    s.add(dot)
    if case == "grid":
        a, b = s.beat(1.0, min=0, max=2), s.beat(1.0)
        s.timeline = s.seq(a, b)
        line, code = here() + 1, "GRID_INFEASIBLE"
        s.constrain(a.start, a.end, lo=1 / 120, hi=1 / 120)  # half a frame
    elif case == "conflict":
        a, b = s.beat(1.0), s.beat(1.0)
        s.timeline = s.seq(a, b)
        line, code = here() + 1, "TIMING_CONFLICT"
        s.constrain(a.start, b.end, hi=1.5)
    elif case == "overlap":
        a, b = s.beat(1.0), s.beat(0.5)
        s.timeline = s.par(a, b)
        dot.animate("opacity", to=0.0, during=a)
        line, code = here() + 1, "PROPERTY_CONFLICT"
        dot.animate("opacity", to=1.0, during=b)
    elif case == "ambiguous":
        a, z1, z2, c = s.beat(1.0), s.beat(0), s.beat(0), s.beat(1.0)
        s.timeline = s.seq(a, s.par(z1, z2), c)
        dot.animate("opacity", start=0.0, to=1.0, during=z1)
        dot.animate("opacity", start=0.0, to=0.5, during=z2)
        line, code = here() + 1, "AMBIGUOUS_PREDECESSOR"
        dot.animate("opacity", to=0.0, during=c)
    else:
        slider = s.runtime_input("slider", 0.5)
        a = s.beat(1.0)
        s.timeline = a
        dot.opacity = slider
        line, code = here() + 1, "RUNTIME_INPUT_IN_BAKED_SINK"
        dot.spring("opacity", target=1.0, during=a, stiffness=100, damping=20)
    p = build(s, tmp_path)
    assert p.returncode == 1
    found = diagnostics(p)
    assert [d["code"] for d in found] == [code], p.stderr
    assert found[0]["file"].endswith("test_timing_python.py") and found[0]["line"] == line, found[0]


def test_an_additive_tween_starts_from_zero(tmp_path: Path) -> None:
    s = Scene(fps=60)
    dot = Group(key="dot")
    s.add(dot)
    a = s.beat(1.0)
    s.timeline = a
    with pytest.raises(ValueError, match="additive"):
        dot.animate("translation", start=FROM_CURRENT, to=(1.0, 0.0, 0.0), during=a, additive=True)
    dot.animate("translation", to=(1.0, 0.0, 0.0), during=a, additive=True)
    assert build(s, tmp_path).returncode == 0
