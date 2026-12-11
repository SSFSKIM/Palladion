"""The 2D camera in pixels (C3 V10), on the hosts that run this suite: no GPU needed.

`examples/camera_pixels` against the pinned Manim's readings of its frames
(`goldens/v10_camera.json`), and against its no-camera twin, both drawn by Tier 0's CPU path
(`camera/compare.py --renderer cpu`). The GPU hosts run the same comparison with the daemon's
renderer in the gate job `v10-camera-pixels`."""
from __future__ import annotations

import base64
import json
import os
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(HERE), str(HERE / "camera")]
import registered  # noqa: E402

from palladion.rate import smooth  # noqa: E402

GOLDEN = json.loads((HERE / "goldens" / "v10_camera.json").read_text())


def frame_at(k: int, c: dict) -> tuple[float, float, float]:
    """Where the example's timeline puts the camera at frame k: centre x, y and height."""
    fps, P1, D0, STEP = c["FPS"], c["P1"], c["D0"], c["STEP"]
    D1 = (D0[0] + STEP[0], D0[1] + STEP[1])
    legs = [("REST", (0.0, 0.0), (0.0, 0.0), c["H"], c["H"]),
            ("ZOOM", (0.0, 0.0), P1, c["H"], c["ZOOM_IN"]),
            ("MORPH", P1, P1, c["ZOOM_IN"], c["ZOOM_IN"]),
            ("PAN", P1, D0, c["ZOOM_IN"], c["ZOOM_IN"]),
            ("FOLLOW", D0, D1, c["ZOOM_IN"], c["ZOOM_OUT"]),
            ("END", D1, D1, c["ZOOM_OUT"], c["ZOOM_OUT"])]
    start = 0
    for name, c0, c1, h0, h1 in legs:
        n = round(c[name] * fps)
        if k < start + n:
            r = smooth((k - start) / n)
            return c0[0] + r * (c1[0] - c0[0]), c0[1] + r * (c1[1] - c0[1]), h0 + r * (h1 - h0)
        start += n
    raise ValueError(f"frame {k} is past the scene's {start} frames")


def test_the_golden_is_the_registered_frames_of_the_example_s_timeline():
    """The pinned Manim ran the example's timeline: its frame stood where the example's
    constants put it (centre and height linear in the smooth progress, as Manim interpolates
    a frame's points), and each frame has one reading per registered colour, all inked."""
    c = registered.constants()
    assert sum(round(c[n] * c["FPS"]) for n in ("REST", "ZOOM", "MORPH", "PAN", "FOLLOW", "END")) == registered.COUNT
    assert [case["frame"] for case in GOLDEN["cases"]] == sorted(registered.FRAMES)
    for case in GOLDEN["cases"]:
        cam = np.frombuffer(base64.b64decode(case["camera"]["f64le"]), "<f8")
        np.testing.assert_allclose(cam, frame_at(case["frame"], c), atol=1e-9, err_msg=f"frame {case['frame']}")
        assert len(case["readings"]) == len(registered.COLOURS)
        assert all(r is not None for r in case["readings"]), case["frame"]


def test_the_camera_draws_as_manim_and_as_its_twin_on_the_cpu(pld_ir, tmp_path):
    """Built through the daemon (its glyphs measured by the typesetting tool), rendered by
    Tier 0's CPU path at 1920 x 1080, read with the registered measure."""
    tools = ROOT / "build" / "release" / "bin"
    missing = [t for t in ("palladiond", "palladion", "pld-overlay-pdl", "pld-tier0") if not (tools / t).is_file()]
    if missing:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail(f"PALLADION_REQUIRE_PLD_IR=1 and no {', '.join(missing)}: build the release preset")
        pytest.skip(f"no {', '.join(missing)} (build the release preset)")
    p = subprocess.run([sys.executable, str(HERE / "camera" / "compare.py"), "--renderer", "cpu", "--out", str(tmp_path)],
                       capture_output=True, text=True, timeout=600)
    assert p.returncode == 0, p.stdout[-4000:] + p.stderr[-4000:]
    assert json.loads((tmp_path / "camera.json").read_text())["agree"]
