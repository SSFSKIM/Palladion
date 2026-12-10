"""A part introduced without its whole lands at its place, as the engine draws it (C3 V6
on AD9): `FadeIn(eq[0])`, `Write(eq[0])` and `FadeIn(Text("Hello")[0])`, built by the
daemon (which typesets the whole and binds each declared glyph to its item) with the
whole on no other way onto the scene. In the last frame each of the part's draws is one
of a still scene of the whole's draws: the same geometry, the same transform within
1e-4, each a different draw of the whole. `test_place.py` checks the SDK's hand-over.

Needs the typesetting tool, a built palladiond and pld-ir; skips without them, and fails
under PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import json
import os
import shutil
import struct
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion import FadeIn, MathTex, Text, Write, runner
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_reveal_built import _needed
from palladion.mobject.typeset import using_measure_provider
from palladion.timeline import Scene, Sequential, Wait

CASES = {
    "FadeIn(eq[0])": (lambda: MathTex("a^2", "+", "b^2"), FadeIn, 2),  # a and 2
    "Write(eq[0])": (lambda: MathTex("a^2", "+", "b^2"), Write, 2),
    "FadeIn(Text[0])": (lambda: Text("Hello"), FadeIn, 1),  # H
}


@pytest.fixture
def built(monkeypatch):
    """`(pld-ir, typesetting tool)`, with a runtime directory for the run's daemon."""
    tools = _needed()
    rt = Path("/tmp") / f"pldrt-glyph-place-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    yield tools
    from palladion.client import Client

    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def _f32(v) -> float:
    return struct.unpack(">f", bytes.fromhex(v.removeprefix("f32:")))[0] if isinstance(v, str) else float(v)


def _last_draws(pld_ir: str, scene: Scene, out: Path, name: str) -> list[tuple[str, np.ndarray]]:
    """(geometry, transform) of each overlay draw in the scene's last frame, as built."""
    assert runner.run(scene, ["--build", "--out", str(out)], script=out.parent / f"{name}.py") == runner.EXIT_OK
    package = out / f"{name}.pldn"
    keys = subprocess.run([pld_ir, "keys", str(package)], capture_output=True, text=True, check=True)
    last = len(keys.stdout.splitlines()) - 1
    assert last >= 0, keys.stdout
    snap = json.loads(subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(last)], capture_output=True,
                                     text=True, check=True).stdout)
    steps = (snap.get("overlay") or {}).get("steps") or []
    assert steps, snap
    return [(json.dumps(d.get("geometry"), sort_keys=True), np.array([_f32(v) for v in d["transform"]["m"]]))
            for d in steps[0]["draws"]]


@pytest.mark.parametrize("case", CASES, ids=list(CASES))
def test_a_part_alone_draws_where_its_whole_draws_it(tmp_path, built, case) -> None:
    pld_ir, tool = built
    make, anim, n = CASES[case]
    with using_measure_provider(TypesetToolProvider(tool)):
        still, held = Scene(fps=30), make()
        held.submobjects  # its glyphs declared, so the still scene draws each glyph on its own
        still.add(held)
        still.timeline = Sequential(Wait(0.5))
        whole = _last_draws(pld_ir, still, tmp_path / "still", "still")
        alone = Scene(fps=30)
        alone.timeline = Sequential(anim(make()[0]), Wait(0.5))
        part = _last_draws(pld_ir, alone, tmp_path / "part", "part")
    assert len(part) == n, part
    taken: set[int] = set()
    for geometry, m in part:  # its place among the whole's draws of the same geometry (a glyph may repeat: 2, 2)
        same = [i for i, (g, _) in enumerate(whole) if g == geometry]
        assert same, (case, geometry, [g for g, _ in whole])
        near = [i for i in same if i not in taken and np.max(np.abs(m - whole[i][1])) < 1e-4]
        assert near, (case, m, [whole[i][1] for i in same])
        taken.add(near[0])
