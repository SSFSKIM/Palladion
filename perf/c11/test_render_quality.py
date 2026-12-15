"""Compare at the source pixel grid, not after video conversion."""
import os

import pytest


def test_preview_rounds_the_same_float32_codes_as_k4(tmp_path):
    import subprocess
    import numpy as np
    from perf.c11 import render_quality as rq
    src, png = tmp_path/"sample.f32", tmp_path/"sample.png"
    np.array([.7, .5, 1.0, 1.0], dtype="<f4").tofile(src)
    rq._preview(src, png, 1, 1)
    pixels = subprocess.check_output(["ffmpeg", "-nostdin", "-v", "error", "-i", png,
                                      "-f", "rawvideo", "-pix_fmt", "rgb24", "-"])
    # float32(.7) lies just below the half-code boundary 178.5/255.
    assert pixels == bytes([178, 128, 255])


def test_overlay_cannot_answer_3d_quality_and_does_not_clobber_existing_outputs(tmp_path):
    from perf.c11 import render_quality as rq
    with pytest.raises(ValueError, match="2D"):
        rq.measure("expr_surface", [0], 1080, tmp_path/"new")
    assert not (tmp_path/"new").exists()
    for positions in ([], [1, 1], [360], [-1]):
        with pytest.raises(ValueError, match="positions"):
            rq.measure("illustration", positions, 720, tmp_path/"bad")
    with pytest.raises(FileExistsError):
        rq.measure("physics", [532], 1080, tmp_path)


def test_exact_and_three_real_cpu_modes_share_the_same_display_list(tmp_path):
    from perf.c11 import render_quality as rq
    if not all(p.is_file() for p in rq.TOOLS):
        if os.getenv("PALLADION_GATE_JOB"):
            pytest.fail("missing release tools")
        pytest.skip("requires the reference and CPU overlay tools")
    out = tmp_path/"review"
    report = rq.measure("camera_pixels", [96], 360, out)
    frame, = report["frames"]
    assert frame["position"] == 96
    assert report["extent"] == [640, 360]
    assert {"hybrid64", "mask64", "analytic"} == set(frame["modes"])
    for mode, row in frame["modes"].items():
        assert row["delta_e2000"]["max"] >= row["delta_e2000"]["mean"] >= 0
        assert "pass" not in row and "fps" not in row
        assert (out / row["preview"]).is_file() and (out / row["heatmap"]).is_file()
        assert row["pixels_over"]["0"] >= row["pixels_over"]["8"] >= 0
    assert (out / frame["reference"]).is_file()
    assert "tmp/" not in (out/"report.json").read_text()
