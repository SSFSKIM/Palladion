"""A fast setting with worse local errors is not the winner."""
import copy
import os

import pytest


def test_rank_keeps_tradeoffs_and_unresolved_timings():
    from perf.c11 import raster_trial as trial
    q = dict(max_abs_code=10, psnr_db=60, pixels_over={"8": 20}, delta_e2000=dict(mean=.01, max=4))
    quality = {m: copy.deepcopy(q) for m in trial.MODES}
    costs = {"analytic": [2]*6, "mask64": [3]*6, "hybrid64": [1]*6}
    quality["hybrid64"]["delta_e2000"]["max"] = 8
    r = trial.rank(costs, quality)
    assert set(r["frontier"]) == {"hybrid64", "analytic"}
    assert r["dominated_by"]["mask64"] == ["analytic"]
    costs["analytic"][1] = 6
    assert set(trial.rank(costs, quality)["frontier"]) == set(trial.MODES)
    costs["mask64"].pop()
    with pytest.raises(ValueError):
        trial.rank(costs, quality)


def test_timed_pixels_have_the_same_digest_as_the_compared_pixels(tmp_path, monkeypatch):
    import hashlib
    import subprocess
    from perf.c11 import raster_trial as trial
    from perf.c11 import render_quality as quality
    if not all(p.is_file() for p in quality.TOOLS):
        if os.getenv("PALLADION_GATE_JOB"):
            pytest.fail("requires release tools")
        pytest.skip("requires release tools")
    point, = trial.prepare([("camera_pixels", 96)], [180])["points"]
    compared = []
    run = subprocess.check_output

    def observe(cmd, *args, **kwargs):
        if str(cmd[0]).endswith("pld-compare"):
            compared.append(hashlib.sha256(cmd[3].read_bytes()).hexdigest())
        return run(cmd, *args, **kwargs)

    monkeypatch.setattr(subprocess, "check_output", observe)
    answer = trial.measure(point, tmp_path)
    rows = answer["takes"]
    assert len(rows) == 18
    for i in range(0, 18, 6):
        arms = [r["mode"] for r in rows[i:i+6]]
        assert arms[:3] == arms[3:][::-1] and set(arms) == set(trial.MODES)
    assert len(set(compared)) == 3
    compared_by_mode = dict(zip(trial.MODES, compared, strict=True))
    for row in rows:
        assert row["size"] == [320, 180] and row["threads"] == row["repeat"] == 1
        assert row["sha256"] == compared_by_mode[row["mode"]] == answer["quality"][row["mode"]]["candidate_sha256"]
    assert answer["pdl_sha256"] == point["pdl_sha256"]
    with pytest.raises(ValueError, match="digest"):
        trial.measure(dict(point, pdl_sha256="3"*64), tmp_path)
