import copy
import json

import pytest

from perf.c11 import revision, evidence, delivery


def test_pilot_uses_whole_native_timelines():
    plan = evidence.make_plan(revision.spec("mini", "vertex_form", "master-4k"))
    c, = plan["spec"]["cases"]
    assert c["frames"] == 522 and c["steps"] == 1 and c["extent"] == [3840, 2160]
    assert len(plan["jobs"]) == 8
    assert revision.spec("mini", "expr_surface", "master-1080p")["cases"][0]["frames"] == 540


def test_collect_stops_on_validation_or_output_drift(tmp_path, monkeypatch):
    plan = evidence.make_plan(revision.spec("mini", "vertex_form", "preview"))
    c, = plan["spec"]["cases"]
    artifacts = {}
    log = "palladiond: device: backend=metal adapter=test driver=27 validation=off"
    for job in plan["jobs"]:
        path = tmp_path / str(job["index"])
        path.mkdir()
        (path / "daemon.log").write_text(log)
        (path / "take.json").write_text(json.dumps(dict(job, plan_sha256=evidence.digest(plan), host="mini",
            commit="1"*40, binary="2"*64, boot="start", sitting="s1", hold="h", alone=True,
            dirty=False, profiled=False, first_ns=200, wall_ns=100, actual_route=job["arm"])))
        for part in ("first", "edit"):
            artifacts[path / part] = dict(device="metal test", preset="preview", extent=c["extent"],
                committed=522, drained=True, sink="hardware", rate=[60, 1], cache=job["arm"] == "write-cache",
                codec="hevc", preset_key="3"*64, render_epoch="4"*64,
                package_hash=part, decoded_sha256=part, sources={"rendered": 522})
    monkeypatch.setattr(delivery, "verify", lambda p: copy.deepcopy(artifacts[p]))
    rows = revision.collect(plan, tmp_path)
    result = evidence.judge(plan, rows)
    pair, = result["comparisons"]
    assert pair["control_ns"] == 100
    assert pair["control_counters"]["first_ns_median"] == 200
    key = tmp_path / "3/edit"
    artifacts[key]["decoded_sha256"] = "stale"
    with pytest.raises(ValueError, match="picture"):
        revision.collect(plan, tmp_path)
    artifacts[key]["decoded_sha256"] = "edit"
    (tmp_path / "3/daemon.log").write_text(log.replace("=off", "=api"))
    with pytest.raises(ValueError, match="validation"):
        revision.collect(plan, tmp_path)
