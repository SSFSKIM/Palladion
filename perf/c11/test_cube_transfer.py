"""Frozen 1080p→4K forecasts and deliberately invented cube timings."""
import json

import pytest

from perf.c11 import cube_transfer as study, evidence, revision
from perf.c11.test_evidence import sha, trial
from perf.c11.test_ready import video


def sitting(height):
    shot, = json.loads((study.ROOT/"inputs.json").read_bytes())["shots"]
    spec = revision._shot_spec("palladion-l4-spot2", shot, "master-1080p", verified=True, height=height)
    plan, rows = trial(**spec)
    del plan["spec"]["repetitions"]
    for r in rows:
        write = r["arm"] == "write-cache"
        clips = []
        for phase in ("first", "edit"):
            clip = dict(video(), device="vulkan NVIDIA L4", package_hash=shot["cpu"][phase]["package_hash"],
                        extent=[height*16//9, height], preset_key=sha(height), rate=[30, 1],
                        keys_sha256=sha((height, phase)), decoded_sha256=sha((height, phase)), committed=180,
                        sources=dict(rendered=121, reused=59), readbacks=121 if write else 0, cache=write)
            del clip["timeline"]
            clips.append(clip)
        r.update(plan_sha256=evidence.digest(plan), host=spec["host"], driver="test", device="vulkan NVIDIA L4",
                 validated_run=f"v{height}", quiet_run=f"t{height}", hold=f"t{height}", sitting=str(height),
                 commit=("5d8204039d5c2f891776150791e2e47f5814fea2" if height == 1080
                         else "6310e9b0a35c83ce90124256388a4939bfa996bd"),
                 boot=sha("boot"), committed=180, files=clips,
                 first_ns=120 if write else 100, wall_ns=100 if write else 80)
    rows[0]["verified_original"] = dict(driver="test", validation=False, device="vulkan NVIDIA L4",
                                        video=rows[0]["files"][0], file_ns=100, verified_ns=500)
    return plan, rows


def test_historical_forecast_prices_four_files_separately():
    predicted = study.forecast()["predictions"]
    assert predicted["illustration_ns"] == pytest.approx(
        [1801703079.949, 1254151752.236, 2683685674.041, 2635455641.654], rel=1e-10)
    assert predicted["area_ns"] == [5372971962, 3692276076, 7005931496, 5368829637]


def test_matched_scale_is_not_the_old_forecast_and_regret_charges_both_files():
    mid, high = sitting(1080), sitting(2160)
    mid[1][0]["first_ns"] += 40  # retain the slow take
    for r in high[1]:
        if r["arm"] == "write-cache":
            r["wall_ns"] = 20
    result = study.score(mid, high)
    both = result["matched"]["both"]
    assert both["observed_ns"] == [180, 140]
    assert both["area"]["predicted_ns"] == [760, 880]
    assert both["illustration"]["predicted_ns"] == pytest.approx(
        [110*1.34130838 + 80*1.35867603, 120*1.53223632 + 100*1.96352339])
    assert both["winner"] == "write-cache" and both["area"]["regret_ns"] == 40
    assert result["historical"]["both"]["area"]["predicted_ns"] == [9065248038, 12374761133]
    assert result["matched"]["original"]["flat"]["signed_error"] == pytest.approx([.1, 0])
    for r in high[1]:
        if r["arm"] == "write-cache" and r["repetition"] == 1:
            r["wall_ns"] = 120
    unresolved = study.score(mid, high)["matched"]["both"]
    assert unresolved["winner"] is None and unresolved["illustration"]["regret_ns"] is None


@pytest.mark.parametrize("change", ["boot", "binary", "epoch", "both_packages", "extent", "policy",
                                    "driver", "missing", "same_gate", "preset", "device",
                                    "runner", "reversed", "simultaneous"])
def test_refuse_a_false_transfer(change):
    mid, high = sitting(1080), sitting(2160)
    if change == "missing":
        high[1].pop()
    for r in high[1]:
        if change in ("boot", "binary", "driver"):
            r[change] = sha("another")
        if change == "epoch":
            for f in r["files"]:
                f["render_epoch"] = sha("another")
        if change == "extent":
            r["files"][1]["extent"] = [1920, 1080]
        if change == "policy" and r["arm"] == "write-cache":
            r["files"][1]["readbacks"] = 0
        if change == "same_gate":
            r["validated_run"] = "v1080"
        if change == "runner":
            r["commit"] = sha("same daemon, other Python runner")[:40]
        if change in ("reversed", "simultaneous"):
            r["sitting"] = "900" if change == "reversed" else "1080"
        if change == "preset":
            r["files"][1]["preset"] = "master-4k"
    for _, rows in (mid, high):
        for r in rows:
            if change == "both_packages":
                r["files"][1]["package_hash"] = sha("same wrong SDK")
            if change == "device":
                r["device"] = "different"
                for f in r["files"]:
                    f["device"] = "different"
        rows[0]["verified_original"]["device"] = rows[0]["device"]
    with pytest.raises(ValueError):
        study.score(mid, high)
