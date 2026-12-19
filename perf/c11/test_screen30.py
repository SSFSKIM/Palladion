"""Reproduce the published development scores and quality summaries from compact evidence."""
import gzip
import hashlib
import json
import math
from pathlib import Path

import pytest

from perf.c11 import evidence, revision, stages, transfer30


@pytest.mark.parametrize("name,noto", [
    ("recap", False), ("physics", False), ("cube_shell", False), ("foundation_seams", False),
    ("recap", True), ("physics", True),
])
def test_mirrors_and_per_position_quality_reproduce_the_record(name, noto):
    root = Path(__file__).with_name("screen30")
    if noto:
        root /= "noto"
    record = json.loads((root/f"{name}.json").read_bytes())
    raw = (root/f"{name}.frames.json.gz").read_bytes()
    assert hashlib.sha256(raw).hexdigest() == record["frame_metrics_sha256"]
    targets, shots = transfer30._frozen(noto=noto)
    target = targets[name]
    # A correct package can still be rendered at the wrong size, or its edit
    # paired with a clip from a different build. Replay the accepted plan and
    # the ordered two-clip parity signature, not just the forecast's times.
    spec = revision._shot_spec("palladion-l4-spot2", shots[name], "master-1080p", verified=True, height=1080)
    plan = evidence.make_plan(spec)
    assert record["case"] == spec["cases"][0]
    assert record["plan_sha256"] == evidence.digest(plan)
    fields = ("device", "preset_key", "package_hash", "render_epoch", "decoded_sha256", "keys_sha256")
    assert record["parity_ref"] == evidence.digest([
        {k: record["versions"][phase]["clip"][k] for k in fields} for phase in ("first", "edit")
    ])
    for key in ("first", "edit"):
        clip = record["versions"][key]["clip"]
        assert shots[name]["cpu"][key]["package_hash"] == clip["package_hash"]
        assert all(clip[k] == record["case"][k] for k in ("extent", "rate", "preset", "sink"))
    assert target["input_sha256"] == record["case"]["input_sha256"]
    assert record["score"]["forecast_sha256"] == (transfer30.NOTO if noto else transfer30.FROZEN)
    takes = record["takes"]
    assert [(r["index"], r["arm"]) for r in takes] == [(j["index"], j["arm"]) for j in plan["jobs"]]
    control, candidate = ([dict(r, case=record["case"], link_mode="fixed")
                           for r in takes if r["arm"] == policy] for policy in ("redraw", "write-cache"))
    assert len(control) == len(candidate) == 4
    if name == "foundation_seams" or noto:
        for arm in (control, candidate):
            for key, clock in (("first", "first_ns"), ("edit", "wall_ns")):
                summary = stages.summarize((r["file_stages"][key], r[clock]) for r in arm)
                assert summary == record["file_stages"][arm[0]["arm"]][key]
                assert sum(summary["intervals_ns"].values()) + summary["rounding_ns"] == sum(r[clock] for r in arm)
    for label, phase, metric in [
            ("original", 0, lambda r: r["first_ns"]),
            ("edit", 1, lambda r: r["wall_ns"]),
            ("both", None, lambda r: r["first_ns"] + r["wall_ns"])]:
        estimate = evidence._estimate(control, candidate, metric)
        assert transfer30._price(estimate, target, phase) == record["score"][label]

    versions = json.loads(gzip.decompress(raw))
    assert versions.keys() == {"first", "edit"}
    expected = [record["versions"][k]["clip"]["review_clip_sha256"] for k in ("first", "edit")]
    assert all(take["file_sha256"] == expected for take in takes)
    assert record["verification"]["file_sha256"] == expected[0]
    for key, frames in versions.items():
        version = record["versions"][key]
        assert version["window_count"] > 0 and version["all_windows_pass"] is True
        assert len(frames) == target["frames"] == version["clip"]["committed"]
        q = [f["quality"] for f in frames]
        held = [x for x in q if x["source_held"]]
        assert len(held) == version["source_holds"]
        assert sum(any(x["residual_delta_rms"]) for x in held) == version["held_drift"]
        for i, plane in enumerate("YUV"):
            db = [f["plane_psnr_db"][i] for f in frames if f["plane_psnr_db"][i] is not None]
            power = sum(10**(-v/10) for v in db) / len(frames)
            summary = version["planes"][plane]
            assert -10*math.log10(power) == pytest.approx(summary["pooled_db"])
            assert max(x["peak_code"][i] for x in q) == summary["peak_code"]
            delta = [x["residual_delta_rms"][i] for x in q[1:]]
            rms = math.sqrt(sum(v*v for v in delta) / len(delta))
            assert rms == pytest.approx(version["temporal_planes"][plane]["rms"])
