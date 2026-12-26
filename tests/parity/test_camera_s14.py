"""The camera on an owner scene (C3 V10, head 2): `S14_P14Solve` translated (`camera/s14/scene.py`)
against the comparison registered before any Palladion frame existed (`camera/s14/registration.json`;
the ledger `docs/doperpowers/ledgers/2026-12-08-p1-c3-parity-registration.md`, "The camera on an
owner scene"), drawn by Tier 0's CPU path. The GPU hosts run the same comparison with the daemon's
renderer in the gate job `v10-camera-s14`."""
from __future__ import annotations

import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
S14 = HERE / "camera" / "s14"

# The ledger's hashes (it abbreviates all but the registration file's).
HASHES = {
    "registration.json": "c09c8e7dcfdd04eabc52d8197dcc8634257ca24677b9d81df2aeb8a9a37e466a",
    "register.py": "6148adb7a8b464153c064ca5b27b84acab0984a43097dfaaad94a6079c78361a",
    "timeline.py": "d3aa2cf0fd5c31216e500962c041a9506b9a65bdc8353f98ba334b999137e7e0",
    "timeline.json": "e2e2a362fe37c4b26b93579978503b23947bc1fcb3e876e1216ca1c5887a769f",
    "audio/durations.json": "733a1475b6ce8a3e31d2fde9a978ab42e497b5d49a1255c8a561f7acba88dbe2",
}


@pytest.mark.parametrize("name", sorted(HASHES))
def test_the_registered_files_are_the_ledger_s(name):
    assert hashlib.sha256((S14 / name).read_bytes()).hexdigest() == HASHES[name]


def test_the_registration_is_as_the_ledger_states_it():
    """94 frames: all of the zoom in (call 19, absolute 910 to 957) and out (call 21, 988 to 1029),
    the first and last of the wait between (call 20), call 18's last frame and call 22's first; the
    corner dot read in all 94, the three dots in 63; each frame's PNG named by its hash."""
    reg = json.loads((S14 / "registration.json").read_text())
    frames = reg["frames"]
    assert reg["calls"] == {"zoom in": 19, "wait": 20, "zoom out": 21}
    by_call = {c: [f["absolute"] for f in frames if f["call"] == c] for c in range(18, 23)}
    assert by_call == {18: [909], 19: list(range(910, 958)), 20: [958, 987], 21: list(range(988, 1030)), 22: [1030]}
    names = [q["name"] for f in frames for q in f["quantities"]]
    assert (names.count("corner dot"), names.count("three dots"), len(frames)) == (94, 63, 94)
    assert all(any(q["name"] == "corner dot" for q in f["quantities"]) for f in frames)
    hashes = json.loads((S14 / "manim_frames.json").read_text())
    assert [(h["absolute"], h["png"]) for h in hashes["frames"]] == [(f["absolute"], f["png"]) for f in frames]


def test_the_s14_camera_draws_as_manim_on_the_cpu(pld_ir, tmp_path):
    """The registered fallback (the comparison cut to the stretch) built through the daemon,
    rendered by Tier 0's CPU path at 1920 x 1080, read with the registered measure."""
    tools = ROOT / "build" / "release" / "bin"
    missing = [t for t in ("palladiond", "palladion", "pld-overlay-pdl", "pld-tier0") if not (tools / t).is_file()]
    if missing:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail(f"PALLADION_REQUIRE_PLD_IR=1 and no {', '.join(missing)}: build the release preset")
        pytest.skip(f"no {', '.join(missing)} (build the release preset)")
    p = subprocess.run([sys.executable, str(S14 / "compare.py"), "--renderer", "cpu", "--out", str(tmp_path)],
                       capture_output=True, text=True, timeout=900)
    assert p.returncode == 0, p.stdout[-4000:] + p.stderr[-4000:]
    result = json.loads((tmp_path / "s14.json").read_text())
    assert result["agree"] and {k: v["agree"] for k, v in result["criteria"].items()} == {"corner dot": 94, "three dots": 63}
    assert {v["absolute"] for v in result["own_camera"]} == {909, 910, 958, 987, 988, 1030}  # `frame.animate.scale(0.28).move_to(...)`
