"""K4 owns the image comparison. This tests reduction and its interpretation."""
import math

import pytest

from perf.c11 import quality


def capture():
    # Three identical sources, then a change. An exact plane is null, not 0 dB.
    values = [[None, None, None], [40, None, None], [40, None, None], [50, 42, None]]
    return dict(tool="pld-compare", mode="yuv", source_frames=4, decoded_frames=4,
                source_timestamps=4, decoded_timestamps=4, timestamps_equal=True,
                min_plane_psnr_db=40, bit_exact=False, frames=[dict(plane_psnr_db=x) for x in values])


def test_pool_errors_not_decibels_and_keep_review_positions():
    r = quality.reduce_clip(capture(), [1, 2])
    assert r["positions"] == 4
    assert r["planes"]["Y"]["pooled_db"] == pytest.approx(-10*math.log10(0.00021/4))
    assert r["planes"]["Y"]["worst_position"] == 1
    assert r["planes"]["U"]["worst_position"] == 3
    assert r["planes"]["V"]["pooled_db"] is None
    assert r["planes"]["V"]["identical"] == 4
    assert r["reused_transitions"] == 2
    assert r["reused_psnr_changes"] == [1]
    assert r["temporal"] is None


def test_measured_quality_is_not_censored_by_the_legacy_threshold(tmp_path):
    import json
    from perf.c11.test_bench import command
    report = capture()
    report["pass"] = False
    report["checks"] = [{"check": "every plane >= 35 dB", "pass": False, "value": "min 19.000 dB"}]
    report["frames"][3]["plane_psnr_db"][0] = report["min_plane_psnr_db"] = 19
    path = tmp_path / "quality.json"
    path.write_text(json.dumps(report))
    measured = command("quality-clip", path)
    assert measured["planes"]["Y"]["worst_position"] == 3
    assert measured["planes"]["Y"]["worst_db"] == 19
    assert measured["k4_pass"] is False
    assert measured["reused_transitions"] is None
    assert measured["temporal"] is None


def test_no_verdict_is_not_a_passing_quality_profile():
    record = quality.reduce_clip(dict(capture(), checks=[], **{"pass": True}))
    assert record["k4_checks"] == [] and record["k4_pass"] is None


def test_selectable_path_keeps_actual_settings_and_matching_artifacts(tmp_path):
    import hashlib
    import json
    from perf.c11.test_bench import command
    d = capture()
    report = tmp_path / "detail.json"
    report.write_text(json.dumps(d))
    option = tmp_path / "option.json"
    path = dict(preset="master-1080p", preset_key="1"*64, output_kind="rgba8-unorm", dither="off",
                encoder_settings={"quality": 0.9, "fast": True}, codec="hevc", reference_format="nv12",
                review_clip_sha256="2"*64, source_sha256="3"*64, positions=4,
                comparator_sha256=hashlib.sha256(report.read_bytes()).hexdigest())
    args = ["quality-clip", report, "--option", option]
    option.write_text(json.dumps(path))
    assert command(*args)["option"] == path
    option.write_text("null")
    command(*args, expect=2)
    for change in (dict(positions=5), dict(encoder_settings={}), dict(reference_format="p010"),
                   dict(comparator_sha256="4"*64), dict(preset=None), dict(output_kind=None)):
        option.write_text(json.dumps(dict(path, **change)))
        command(*args, expect=2)


def test_equal_spatial_error_can_hide_temporal_drift():
    d = capture()
    for i, f in enumerate(d["frames"]):
        f["quality"] = dict(source_held=None if not i else i < 3,
                            peak_code=[0 if not i else 10, 4 if i == 3 else 0, 0], peak_sample=[0, 0, 0],
                            residual_delta_rms=[None]*3 if not i else [i*2, 0, 0])
    r = quality.reduce_clip(d, [1, 2])
    assert r["temporal"]["source_holds"] == 2
    assert r["temporal"]["held_drift_positions"] == [1, 2]
    assert r["temporal"]["planes"]["Y"]["rms"] == pytest.approx(math.sqrt(56/3))
    assert r["temporal"]["planes"]["Y"]["worst_position"] == 3
    assert r["planes"]["Y"]["peak_code"] == 10
    del d["frames"][2]["quality"]
    with pytest.raises(ValueError):
        quality.reduce_clip(d, [1, 2])


@pytest.mark.parametrize("field,value", [
    ("timestamps_equal", False), ("source_frames", 3), ("decoded_timestamps", 2),
    ("min_plane_psnr_db", 41), ("bit_exact", True)])
def test_missing_or_misaligned_evidence_is_not_clean_quality(field, value):
    with pytest.raises(ValueError):
        quality.reduce_clip(dict(capture(), **{field: value}), [1, 2])
