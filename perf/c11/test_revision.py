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


@pytest.mark.parametrize("source", ["cached", "reused"])
def test_original_requires_a_render_on_first_use_of_each_key(source):
    first = [("a", "rendered"), ("b", source), ("b", "rendered")]
    edit = [("a", "cached"), ("b", "cached"), ("c", "rendered")]
    with pytest.raises(ValueError):
        revision.revision_work(first, edit)


def test_original_can_revisit_its_own_rendered_keys():
    first = [("a", "rendered"), ("b", "rendered"), ("b", "reused"), ("a", "cached")]
    edit = [("a", "cached"), ("b", "cached"), ("b", "reused"), ("c", "rendered")]
    assert revision.revision_work(first, edit) == dict(changed_positions=1, prior_keys=2, prior_cache_hits=2)


@pytest.mark.parametrize("scene", ["vertex_form", "expr_surface"])
def test_collect_stops_on_validation_or_output_drift(tmp_path, monkeypatch, scene):
    plan = evidence.make_plan(revision.spec("mini", scene, "preview"))
    c, = plan["spec"]["cases"]
    artifacts = {}
    log = "palladiond: device: backend=metal adapter=test driver=27 validation=off"
    for job in plan["jobs"]:
        path = tmp_path / str(job["index"])
        path.mkdir()
        socket = f"/tmp/c11-{path.name}/rt/palladiond-{'a'*32}.sock"
        (path / "daemon.log").write_text(
            f"2026-12-15T10:11:12 palladiond[123]: serving build {'a'*64} at {socket}, idle exit 0 s (env)\n{log}")
        (path / "first.log").write_text(
            f"palladion: started palladiond pid 123 (build {'a'*16}) at {socket}, idle exit never (env)\n")
        (path / "take.json").write_text(json.dumps(dict(job, plan_sha256=evidence.digest(plan), host="mini",
            commit="1"*40, binary="2"*64, boot="start", sitting="s1", hold="h", alone=True,
            dirty=False, profiled=False, first_ns=200_000_000, wall_ns=100_000_000)))
        for part in ("first", "edit"):
            (path / part).mkdir()
            report = dict(builder_seconds=.01, jobs=[
                dict(job="build", seconds=.01, job_seconds=.009, stages=[], write_seconds=.001),
                dict(job="encode", seconds=.07 if part == "edit" else .12, job_seconds=.06,
                     frame_bytes_read_on_cpu=0, bitstream_bytes=1234, host_barriers=3)])
            (path / part / "report.json").write_text(json.dumps(report))
            writing = job["arm"] == "write-cache"
            shared = 380 if part == "edit" and scene == "vertex_form" else 0
            hits = shared if writing else 0
            rendered = c["frames"] - hits
            reads = rendered if writing else 0
            timeline = [[f"{i if part == 'first' or i < shared else i+c['frames']:064x}",
                         "cached" if i < hits else "rendered"] for i in range(c["frames"])]
            artifacts[path / part] = dict(timeline=timeline, device="metal test", preset="preview", extent=c["extent"],
                committed=c["frames"], drained=True, sink="hardware", rate=[60, 1], cache=writing,
                readbacks=reads, cache_readback_bytes=reads*1920*1080*4,
                codec="hevc", preset_key="3"*64, render_epoch="4"*64,
                package_hash=part, decoded_sha256=part, sources={"rendered": rendered, "cached": hits})
    monkeypatch.setattr(delivery, "verify", lambda p, *, decodes: copy.deepcopy(artifacts[p]))
    rows = revision.collect(plan, tmp_path)
    assert [r["actual_route"] for r in rows] == [j["arm"] for j in plan["jobs"]]
    result = evidence.judge(plan, rows)
    pair, = result["comparisons"]
    stages = pair["candidate_counters"]["file_stages"]
    assert stages["first"]["intervals_ns"]["encode"] == 480_000_000
    assert stages["edit"]["intervals_ns"]["encode"] == 280_000_000
    assert pair["control_ns"] == 100_000_000
    assert pair["control_counters"]["first_ns_median"] == 200_000_000
    assert rows[1]["revision_work"]["prior_cache_hits"] == (380 if scene == "vertex_form" else 0)
    assert "timeline" not in rows[1]["files"][1]
    screen = pair["control_counters"]["direct_encode"]
    assert screen["takes"] == 4 and screen["rendered"] == [c["frames"]]*4
    assert screen["committed"] == c["frames"]*4
    assert screen["elapsed_ns"] == [200_000_000]*4
    assert screen["fps"] == c["frames"]*1e9/200_000_000
    assert "direct_encode" not in pair["candidate_counters"]
    def rejected(part, **change):
        key = tmp_path / part
        saved = artifacts[key]
        artifacts[key] = dict(saved, **change)
        with pytest.raises(ValueError):
            revision.collect(plan, tmp_path)
        artifacts[key] = saved

    rejected("1/first", readbacks=0, cache_readback_bytes=0)
    rejected("1/edit", readbacks=0, cache_readback_bytes=0)
    rejected("0/edit", sources=dict(cached=1, rendered=c["frames"]-1))
    rejected("1/edit", device="metal other")
    rejected("1/first", committed=c["frames"]-1)
    if scene == "vertex_form":
        rejected("1/edit", sources=dict(rendered=522), readbacks=522, cache_readback_bytes=522*1920*1080*4)
        # An edit can populate its own cache, then revisit a non-adjacent key.
        # This provides no evidence of reuse across the two invocations.
        self_hits = [[f"{1000+i:064x}", "rendered"] for i in range(521)] + [[f"{1000:064x}", "cached"]]
        rejected("1/edit", timeline=self_hits, sources=dict(rendered=521, cached=1),
                 readbacks=521, cache_readback_bytes=521*1920*1080*4)
    key = tmp_path / "3/edit"
    artifacts[key]["decoded_sha256"] = "stale"
    with pytest.raises(ValueError, match="picture"):
        revision.collect(plan, tmp_path)
    artifacts[key]["decoded_sha256"] = "edit"
    daemon = tmp_path / "3/daemon.log"
    original = daemon.read_text()
    for stale in ("", (tmp_path / "2/daemon.log").read_text()):
        daemon.write_text(stale)
        with pytest.raises(ValueError, match="device"):
            revision.collect(plan, tmp_path)
    daemon.write_text(original.replace("=off", "=api"))
    with pytest.raises(ValueError, match="validation"):
        revision.collect(plan, tmp_path)


def test_pilot_logs_validation_and_no_times(tmp_path, monkeypatch):
    from perf.c11 import pilot
    monkeypatch.setenv("PALLADION_GATE_JOB", "c11-revision-check")
    monkeypatch.setenv("PALLADION_GATE_RUN_ID", "ticket")
    monkeypatch.setenv("PALLADION_GATE_MACHINE", "mini")
    monkeypatch.setenv("PALLADION_ARTIFACTS", str(tmp_path))
    monkeypatch.setattr(revision, "run", lambda *args, **kwargs: None)
    monkeypatch.setattr(revision, "collect", lambda *args, **kwargs: [
        dict(plan_sha256="f"*64, binary="2"*64, host="mini", commit="a"*40,
             driver="demo", validation=True, parity=True, parity_ref="hash", boot="a"*64)])
    pilot.main()
    result = json.loads((tmp_path / "checked.json").read_text())
    assert result["run_id"] == "ticket"
    assert result["boot"] == "a"*64
    assert "wall_ns" not in result and not (tmp_path / "pending.json").exists()


def test_gate_records_timeout_without_copying_raw_logs(tmp_path, monkeypatch):
    from perf.c11 import pilot
    for key, value in dict(PALLADION_GATE_JOB="c11-revision-time", PALLADION_GATE_MACHINE="mini",
                           PALLADION_GATE_RUN_ID="ticket", PALLADION_ARTIFACTS=str(tmp_path)).items():
        monkeypatch.setenv(key, value)

    def fault(plan, captures, *args, **kwargs):
        folder = captures / "1"
        folder.mkdir(parents=True)
        (folder / "first.log").touch()
        (folder / "edit.log").write_text("do not publish my private path")
        (folder / "daemon.log").write_text("MTL4CommandQueueErrorDomain Code=1")
        raise ValueError("scene failed at edit")

    monkeypatch.setattr(revision, "run", fault)
    with pytest.raises(ValueError):
        pilot.main()
    report = json.loads((tmp_path / "failure.json").read_text())
    assert report["arm"] == "write-cache" and report["phase"] == "edit"
    assert report["error"] == "metal-timeout-341" and report["index"] == 1
    assert "private" not in str(report)
    assert not (tmp_path / "pending.json").exists()


def test_direct_encode_screen_uses_total_wall_time_and_requires_fresh_work():
    plan = evidence.make_plan(revision.spec("mini", "vertex_form", "master-1080p"))
    rows = [dict(job, commit="a"*40, first_ns=elapsed, wall_ns=900,
                 files=[dict(committed=522, cache=False, readbacks=0, drained=True,
                             sources=dict(rendered=487, reused=35)), {}])
            for job, elapsed in zip((j for j in plan["jobs"] if j["arm"] == "redraw"), (100, 200, 200, 500))]
    screen = evidence._stats(rows)["direct_encode"]
    assert screen["fps"] == 522*4*1e9/1000
    assert screen["rendered"] == [487]*4 and screen["reused"] == [35]*4
    rows[0]["files"][0]["sources"] = dict(rendered=0, cached=487, reused=35)
    with pytest.raises(ValueError):
        evidence._stats(rows)
