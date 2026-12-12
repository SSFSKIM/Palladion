"""The step clip built by the engine (C3 AD13): AD13's recurrence over a tweened tracker,
iterated in Python on the values `pld-ir evaluate` gives, equals the samples the build's step
stage baked, bit for bit (C1's property 1, its Python acceptance)."""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path as FsPath

import pytest

from palladion.core import Scene, Tracker

FLICKS_PER_SECOND = 705_600_000


@pytest.fixture(scope="module")
def pld_ir() -> str:
    root = FsPath(__file__).resolve().parents[4]
    exe = os.environ.get("PALLADION_PLD_IR") or str(root / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.exists(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir built")
    return exe


def test_a_tracker_stepped_by_a_tweened_rate_is_the_recurrence_on_the_evaluated_rate(pld_ir, tmp_path) -> None:
    fps = 30
    s = Scene(fps=fps)
    rate, x = Tracker(key="rate"), Tracker(key="x")
    s.add(rate, x)
    b = s.beat(1)
    s.timeline = b
    rate.tween("value", to=(3.0, 0.0), during=b)
    x.step("value", lambda st: (st.value[0] + rate.read("value") * st.dt, st.value[1]), during=b)
    (tmp_path / "scene.wire").write_bytes(s.to_wire())
    built = subprocess.run([pld_ir, "build", str(tmp_path / "scene.wire"), "-o", str(tmp_path / "scene.pldn")],
                           capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    dump = json.loads(subprocess.run([pld_ir, "dump", str(tmp_path / "scene.pldn")], capture_output=True, text=True,
                                     check=True).stdout)
    ids = {n.get("key"): str(n["id"]) for n in dump["composition"]["nodes"]}
    ev = subprocess.run([pld_ir, "evaluate", str(tmp_path / "scene.pldn")], capture_output=True, text=True)
    assert ev.returncode == 0, ev.stderr
    frames = [json.loads(line) for line in ev.stdout.splitlines()]
    assert len(frames) == fps + 1  # the clip's frames and its end

    def value(frame: dict, key: str) -> float:
        return float.fromhex(frame["nodes"][ids[key]]["properties"]["value"][0])

    # A read of an unstepped value is taken at the frame being stepped; at the clip's end in the
    # left limit, which here (the tween ends there too, and nothing starts) is what the frame shows.
    dt = (FLICKS_PER_SECOND // fps) / FLICKS_PER_SECOND
    v = value(frames[0], "x")
    assert v == 0.0
    for k in range(1, fps + 1):
        v = v + value(frames[k], "rate") * dt
        assert value(frames[k], "x").hex() == v.hex(), k
    assert v > 1.0  # the rate moved: the samples are not a constant
