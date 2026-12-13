"""A following number as the engine draws it (C3 V6 M2 part 2): built by the daemon,
which typesets the composed source once and binds each slot's items, and snapshot by
`pld-ir` at frames where the value holds. At each such frame the number's draws are a
still scene's of a constant number of that value, placed by the constant's own
`set_value`: the same outlines, the same transforms within 1e-4 (f32), nothing more.

Also pinned here: `ChangeDecimalToValue` starts from the value the number has when the
animation starts (AD7), where Manim's starts from `decimal_mob.number` when the
animation is made (a named difference, `changing.py`).

Needs the typesetting tool, a built palladiond and pld-ir; skips without them, and fails
under PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion import expr as X
from palladion import runner
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_place_built import _f32
from palladion.glyphs.tests.test_reveal_built import _needed
from palladion.mobject.typeset import using_measure_provider
from palladion.rate import linear
from palladion.tex import ChangeDecimalToValue, DecimalNumber, Integer
from palladion.theme.constants import LEFT, UP
from palladion.timeline import Scene, Sequential, Wait

FPS = 30
HOLD = 0.5  # seconds a value holds between two changes
SEGMENT = 1 + round(HOLD * FPS)  # a one-frame change, then the hold


@pytest.fixture
def built(monkeypatch):
    tools = _needed()
    rt = Path("/tmp") / f"pldrt-following-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    yield tools
    from palladion.client import Client

    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


def _draws(pld_ir: str, scene: Scene, out: Path, name: str, frames) -> dict:
    """frame -> sorted (geometry, transform) of each overlay draw, as built."""
    assert runner.run(scene, ["--build", "--out", str(out)], script=out.parent / f"{name}.py") == runner.EXIT_OK
    package = out / f"{name}.pldn"
    got = {}
    for f in frames:
        snap = json.loads(subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(f)], capture_output=True,
                                         text=True, check=True).stdout)
        steps = (snap.get("overlay") or {}).get("steps") or []
        draws = [(json.dumps(d.get("geometry"), sort_keys=True), np.array([_f32(v) for v in d["transform"]["m"]]))
                 for d in (steps[0]["draws"] if steps else [])]
        got[f] = sorted(draws, key=lambda d: (round(float(d[1][-4]), 4), d[0]))  # by x, then outline
    return got


def _same(a, b, what) -> None:
    assert [g for g, _ in a] == [g for g, _ in b], what
    for (_, m0), (_, m1) in zip(a, b, strict=True):
        assert np.allclose(m0, m1, atol=1e-4), (what, m0, m1)


def _still(make, value) -> Scene:
    c = make()
    c.set_value(value)
    c.submobjects  # noqa: B018  each glyph its own draw, as the following number's
    s = Scene(fps=FPS)
    s.add(c)
    s.timeline = Sequential(Wait(0.2))
    return s


CASES = {
    "decimal": (lambda: DecimalNumber(1.0).shift(LEFT + UP),
                [3.0, -1234.5, 2.675, 999999.99, 0.004, -0.004, 47.25, -5.0]),
    "integer, sign and unit": (lambda: Integer(7, include_sign=True, unit=r"\text{kg}").shift(LEFT),
                               [12.0, -3.0, 100000.0, 0.4, -99.5]),
}


@pytest.mark.parametrize("case", CASES, ids=list(CASES))
def test_each_held_value_draws_the_constant(tmp_path, built, case) -> None:
    pld_ir, tool = built
    make, values = CASES[case]
    with using_measure_provider(TypesetToolProvider(tool)):
        d = make()
        s = Scene(fps=FPS)
        s.add(d)
        seq = Sequential()
        for v in values:
            seq.add(ChangeDecimalToValue(d, v, run_time=1 / FPS, rate_func=linear), Wait(HOLD))
        s.timeline = seq
        frames = [k * SEGMENT + SEGMENT // 2 for k in range(len(values))]  # mid-hold
        got = _draws(pld_ir, s, tmp_path / "follow", "follow", frames)
        for k, v in enumerate(values):
            want = _draws(pld_ir, _still(make, v), tmp_path / f"still{k}", f"still{k}", [0])[0]
            _same(got[frames[k]], want, f"{case} at {v}")


def test_change_starts_from_the_value_at_its_start(tmp_path, built) -> None:
    """Made before the value is changed to 3 and played after it, the change starts from
    3 (AD7): in its first half, where its rate is 0, the number shows 3.00 (Manim's
    shows 1.00, the value when it was made)."""
    pld_ir, tool = built
    with using_measure_provider(TypesetToolProvider(tool)):
        make = lambda: DecimalNumber(1.0)  # noqa: E731
        d = make()
        later = ChangeDecimalToValue(d, 50.0, run_time=1.0, rate_func=lambda p: X.maximum(0.0, 2.0 * p - 1.0))
        s = Scene(fps=FPS)
        s.add(d)
        s.timeline = Sequential(ChangeDecimalToValue(d, 3.0, run_time=1 / FPS, rate_func=linear), Wait(HOLD), later,
                                Wait(HOLD))
        quarter = SEGMENT + FPS // 4  # a quarter into the change
        got = _draws(pld_ir, s, tmp_path / "pin", "pin", [quarter, SEGMENT + FPS + FPS // 4])
        _same(got[quarter], _draws(pld_ir, _still(make, 3.0), tmp_path / "s3", "s3", [0])[0], "from 3.00")
        _same(got[SEGMENT + FPS + FPS // 4], _draws(pld_ir, _still(make, 50.0), tmp_path / "s50", "s50", [0])[0],
              "at 50.00")


def test_inside_a_group_the_digits_change_while_it_plays(tmp_path, built) -> None:
    """Inside an AnimationGroup (which suspends the number, as Manim's does), the slots
    still follow the value while the change plays: a quarter in, under a rate that steps
    at the half, the start shows; three quarters in, the target."""
    from palladion.timeline import AnimationGroup

    pld_ir, tool = built
    with using_measure_provider(TypesetToolProvider(tool)):
        make = lambda: DecimalNumber(12.5)  # noqa: E731
        d = make()
        s = Scene(fps=FPS)
        s.add(d)
        step = lambda p: X.where(p < 0.5, 0.0, 1.0)  # noqa: E731
        s.timeline = Sequential(Wait(HOLD), AnimationGroup(ChangeDecimalToValue(d, -987.25, run_time=2.0,
                                                                                rate_func=step)), Wait(HOLD))
        start = round(HOLD * FPS)
        q1, q3 = start + FPS // 2, start + 3 * FPS // 2
        got = _draws(pld_ir, s, tmp_path / "grp", "grp", [q1, q3])
        _same(got[q1], _draws(pld_ir, _still(make, 12.5), tmp_path / "g0", "g0", [0])[0], "a quarter in")
        _same(got[q3], _draws(pld_ir, _still(make, -987.25), tmp_path / "g1", "g1", [0])[0], "three quarters in")
