"""A discrete property baked one sample per frame and read with `held` draws the frame's
sample at every shutter step (C3 AD13, V1), as the engine builds and evaluates it: a
Glyph's Choice draws the chosen item at each of 8 steps, and a Visible of 0 or 1 hides or
shows the node at each of them. The same tables read linearly (`sampled`) take values
between samples inside a frame: a Choice of 2.375 draws nothing, a Visible of 0.375 shows.

The Visible case needs pld-ir; the Choice case also a built palladiond (the typesetting).
Each skips without them, and fails under PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
from pathlib import Path

import pytest

from palladion import expr as E
from palladion import runner
from palladion.client import default_daemon
from palladion.core import Glyph, Path as PathNode, Scene, Text
from palladion.ir import schema_fb as fb

ROOT = Path(__file__).resolve().parents[4]
FPS, FRAMES, STEPS = 30, 24, 8
DIGITS = [3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5, 8, 9, 7, 9, 3, 2, 3, 8, 4, 6, 2, 6, 4, 3]  # one per frame 0..FRAMES
BLINK = [0, 1, 1, 0, 1, 0, 0, 1, 1, 1, 0, 1, 0, 1, 0, 0, 0, 1, 1, 0, 1, 0, 1, 1, 0]


def _pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return exe


def per_frame(values) -> E.SampledTable:
    """A bake of one sample per frame instant, frames 0 to FRAMES."""
    assert len(values) == FRAMES + 1
    return E.SampledTable(0.0, FRAMES / FPS, [float(v) for v in values])


def read(how: str, table: E.SampledTable):
    return E.held(table, E.time(), integer=True) if how == "held" else E.sampled(table, E.time())


def scene() -> Scene:
    s = Scene(fps=FPS)
    s.timeline = s.seq(s.beat(FRAMES / FPS))
    return s


def steps(pld_ir: str, package: Path) -> list[list[list[str]]]:
    """Per frame, per shutter step (a collapsed vector spread over the 8), its overlay
    draws, each as its JSON without its entity id."""
    out = []
    for f in range(FRAMES):
        snap = subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(f), "--steps", str(STEPS)],
                              capture_output=True, text=True)
        assert snap.returncode == 0, snap.stderr
        st = json.loads(snap.stdout)["overlay"]["steps"]
        assert len(st) in (1, STEPS), len(st)
        draws = [[json.dumps({k: v for k, v in d.items() if k != "entity"}, sort_keys=True)
                  for d in (s.get("draws") or [])] for s in st]
        out.append(draws * STEPS if len(draws) == 1 else draws)
    return out


def visible_steps(how: str, tmp: Path) -> list[list[int]]:
    s = scene()
    p = PathNode([fb.PathVerb.MoveTo, fb.PathVerb.LineTo], [[0.0, 0.0], [1.0, 1.0]], key="p")
    s.add(p)
    p.visible = read(how, per_frame(BLINK))
    pld_ir = _pld_ir()
    wire, package = tmp / f"{how}.wire", tmp / f"{how}.pldn"
    wire.write_bytes(s.to_wire())
    built = subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    return [[len(d) for d in frame] for frame in steps(pld_ir, package)]


def test_a_visible_baked_per_frame_and_held_shows_the_frames_sample_at_every_step(tmp_path) -> None:
    held = visible_steps("held", tmp_path)
    assert held == [[BLINK[f]] * STEPS for f in range(FRAMES)]
    # Read linearly, a frame whose sample is 0 before a 1 shows at the 7 steps after its instant
    # (and at its instant too where the read there lands an ulp from 0).
    linear = visible_steps("sampled", tmp_path)
    for f in range(FRAMES):
        if BLINK[f] == 0 and BLINK[f + 1] == 1:
            assert linear[f][1:] == [1] * (STEPS - 1), (f, linear[f])
        elif BLINK[f] == 1:
            assert linear[f] == held[f], (f, linear[f])


@pytest.fixture
def runtime(monkeypatch):
    if not default_daemon().exists():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no palladiond built")
        pytest.skip("no palladiond built")
    rt = Path("/tmp") / f"pldrt-held-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    yield rt
    from palladion.client import Client
    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def choice_steps(how: str, tmp: Path) -> list[list[list[str]]]:
    """A digit slot over "0123456789": the glyph of "0" with the other nine as alternates,
    so choice k draws digit k."""
    s = scene()
    g = Glyph((0, 1), key="g", alternates=[((k, k + 1), 0) for k in range(1, 10)])
    s.add(Text("0123456789", g, key="digits"))
    g.choice = read(how, per_frame(DIGITS))
    out = tmp / how
    assert runner.run(s, ["--build", "--out", str(out)], script=tmp / f"{how}.py") == runner.EXIT_OK
    return steps(_pld_ir(), out / f"{how}.pldn")


def test_a_choice_baked_per_frame_and_held_draws_the_frames_digit_at_every_step(tmp_path, runtime) -> None:
    held = choice_steps("held", tmp_path)
    item: dict[int, str] = {}
    for f in range(FRAMES):
        assert [len(d) for d in held[f]] == [1] * STEPS, (f, held[f])
        assert len({d[0] for d in held[f]}) == 1, f  # one item over the frame
        assert item.setdefault(DIGITS[f], held[f][0][0]) == held[f][0][0], f  # a digit draws one item
    assert len(set(item.values())) == len(item)  # and different digits different items
    # Read linearly, the 7 steps inside a frame whose next digit differs never draw the frame's
    # digit: a step between two digits draws nothing, or the digit the value passes (2 between 3
    # and 1).
    linear = choice_steps("sampled", tmp_path)
    for f in range(FRAMES):
        assert DIGITS[f] != DIGITS[f + 1]
        inner = linear[f][1:]
        assert all(d != [item[DIGITS[f]]] for d in inner), (f, [len(d) for d in inner])
        assert [] in inner, f
