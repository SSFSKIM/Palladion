"""Price the fixed policy choice on the new timelines, not on their predictors."""
from copy import deepcopy
import json
from pathlib import Path

import pytest

from perf.c11 import evidence, revision, transfer30 as study
from perf.c11.test_evidence import sha, trial
from perf.c11.test_ready import video


def observed():
    plan, rows = trial(**revision.spec("palladion-l4", "recap", "master-1080p", verified=True))
    del plan["spec"]["repetitions"]
    inputs = json.loads(Path(study.__file__).with_name("screen30").joinpath("inputs.json").read_bytes())
    cpu = next(shot["cpu"] for shot in inputs["shots"] if shot["name"] == "recap")
    packages = [cpu[k]["package_hash"] for k in ("first", "edit")]
    for r in rows:
        cache = r["arm"] == "write-cache"
        files = [dict(video(), device="vulkan NVIDIA L4", package_hash=packages[i], keys_sha256=sha(i),
                      rate=[30, 1], committed=1439, cache=cache, decoded_sha256=sha(i),
                      readbacks=1439 if cache else 0, sources=dict(rendered=1439)) for i in range(2)]
        r.update(plan_sha256=evidence.digest(plan), host="palladion-l4", driver="test",
                 device="vulkan NVIDIA L4", validated_run="check", quiet_run="time", hold="time",
                 committed=1439, files=files, first_ns=(5 if cache else 4)*10**9,
                 wall_ns=(1 if cache else 4)*10**9)
    row = rows[0]
    row["verified_original"] = dict(driver=row["driver"], validation=False, device=row["device"],
                                    video=row["files"][0], file_ns=100, verified_ns=500)
    return plan, rows


def test_recover_preregistered_values_and_price_the_losing_choice():
    panel = study.panel()
    assert set(panel) == {"physics", "recap", "cube_shell", "foundation_seams"}
    assert "alternate_ns" not in panel["cube_shell"]
    plan, rows = observed()
    score = study.score(plan, rows)
    total = score["both"]
    assert total["winner"] == "write-cache"
    assert total["observed_ns"] == [8e9, 6e9]
    assert total["baseline"]["regret_ns"] == total["alternate"]["regret_ns"] == 2e9
    assert total["alternate"]["signed_error"][0] == pytest.approx((3.98759679475 * 776 / 487) / 8 - 1)
    assert score["original"]["winner"] == "redraw"
    assert score["edit"]["winner"] == "write-cache"
    for row in rows:
        if row["repetition"] == 1 and row["arm"] == "write-cache":
            row["wall_ns"] = 6*10**9
    total = study.score(plan, rows)["both"]
    assert total["winner"] is None and total["alternate"]["regret_ns"] is None


def test_no_score_for_missing_or_wrong_measurement():
    plan, rows = observed()
    for key, value in [("quiet_run", "other"), ("device", "vulkan different"), ("committed", 1438)]:
        broken = deepcopy(rows)
        broken[-1][key] = value
        with pytest.raises(ValueError):
            study.score(plan, broken)
    with pytest.raises(ValueError):
        study.score(plan, rows[:-1])
    write = next(r for r in rows if r["arm"] == "write-cache")
    write["files"][1]["readbacks"] = 0
    with pytest.raises(ValueError, match="policy"):
        study.score(plan, rows)

def test_consistent_rebuild_is_not_the_forecast_package():
    plan, rows = observed()
    for r in rows:
        r["files"][1]["package_hash"] = sha("different SDK, same script and settings")
    with pytest.raises(ValueError, match="package"):
        study.score(plan, rows)

def test_replay_uses_frozen_source_not_the_checkout_but_still_rejects_a_new_plan(monkeypatch):
    plan, rows = observed()
    entry = revision.suite.SHOTS["recap"]
    monkeypatch.setitem(revision.suite.SHOTS, "recap", (*entry[:-1], "changed on main"))
    with pytest.raises(ValueError, match="source changed"):
        revision._check_plan(plan)
    assert study.score(plan, rows)["workload"] == "recap"
    changed, other = observed()
    with pytest.raises(ValueError, match="forecast"):
        study.score(changed, other)
