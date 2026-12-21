"""Store comparisons must exercise distinct paths and produce complete cache populations."""
import json

import pytest

from perf.c11 import evidence, revision, store_pair as store


def test_interleave_both_writers_and_redraw_on_one_exact_cube():
    plan = evidence.make_plan(revision.store_spec("palladion-l4-spot2"))
    case = revision._check_plan(plan)
    assert case["extent"] == [3840, 2160] and case["frames"] == 180
    assert case["workload"] == "cube_shell" and case["verified_original"]
    assert [j["arm"] for j in revision._jobs(plan, True)] == ["redraw", "sync-store", "async-store"]
    assert ("sync-store", "async-store") in evidence._contrasts(plan["spec"])
    jobs = plan["jobs"]
    assert len(jobs) == 18
    for i in (0, 6, 12):
        assert [j["arm"] for j in jobs[i:i+3]] == [j["arm"] for j in reversed(jobs[i+3:i+6])]
    jobs[1]["arm"] = "async-store"
    with pytest.raises(ValueError):
        revision._check_plan(plan)


def test_verifier_rejects_wrong_shot_settings_and_missing_decode(monkeypatch):
    from perf.c11 import pilot

    monkeypatch.setenv("PALLADION_GATE_JOB", "c11-revision-check")
    monkeypatch.setenv("PALLADION_GATE_MACHINE", "palladion-l4-spot2")
    monkeypatch.setenv("PALLADION_GATE_RUN_ID", "test")
    monkeypatch.setenv("PALLADION_ARTIFACTS", "unused")
    for argv in (["--store-pair", "--workload", "cube_shell", "--height", "2160"],
                 ["--store-pair", "--workload", "classroom", "--height", "2160", "--decode-quality"]):
        with pytest.raises(ValueError, match="wrong store trial"):
            pilot.main(argv)


def test_cannot_call_a_sync_fallback_or_partial_write_async():
    stats = [dict(route="async-store", stored=n, errors=0, deferred=n, full_waits=1,
                  hash_ms=1, zstd_ms=3, write_ms=1, push_wait_ms=0, finish_wait_ms=1, publish_ms=1)
             for n in (121, 120)]

    def log():
        return "device\n" + "".join("C11 store: "+json.dumps(x)+"\n" for x in stats)

    # A saturated ring can lead to multiple admission attempts per copy.
    stats[0]["full_waits"] = 125
    assert store.counters(log(), "async-store") == stats
    for k, v in (("route", "sync-store"), ("stored", 119), ("deferred", 0), ("errors", 1), ("write_ms", -1)):
        old = stats[1][k]
        stats[1][k] = v
        with pytest.raises(ValueError):
            store.counters(log(), "async-store")
        stats[1][k] = old
    with pytest.raises(ValueError):
        store.counters(log() + log(), "async-store")


def test_validate_reads_back_every_stored_image_including_the_edit():
    keys = ["a"]*31 + [str(i) for i in range(119)] + ["b"]*30
    assert len(keys) == 180
    frames = [dict(frame=i, render_key=k, source="reused" if i and k == keys[i-1] else "cached")
              for i, k in enumerate(keys)]
    meta = dict(format="palladion.encode/0", sink="nv12", width=3840, height=2160, rate="30/1",
                frames=frames, preset_key="preset", render_epoch="epoch")
    clip = dict(extent=[3840, 2160], rate=[30, 1], committed=180, preset_key="preset",
                render_epoch="epoch", keys_sha256=evidence.digest(keys))
    store.check_hits(meta, clip)
    for key, value in (("source", "rendered"), ("render_key", "x"), ("frame", 50)):
        old = frames[139][key]
        frames[139][key] = value
        with pytest.raises(ValueError):
            store.check_hits(meta, clip)
        frames[139][key] = old


def test_direct_nv12_must_agree_with_both_cached_replays():
    pair = dict(first=dict(source_sha256="a"*64), edit=dict(source_sha256="b"*64))
    checks = {arm: dict(first="a"*64, edit="b"*64) for arm in store.WRITERS}
    store.match_replays(pair, checks)
    checks["async-store"]["edit"] = "a"*64
    with pytest.raises(ValueError):
        store.match_replays(pair, checks)


def test_archive_keeps_store_paths_distinct_from_other_three_arm_experiments():
    from copy import deepcopy
    from perf.c11 import revision_archive
    from perf.c11.test_cube_transfer import sitting

    _, old = sitting(2160)
    plan = evidence.make_plan(revision.store_spec("palladion-l4-spot2"))
    rows = []
    for job in plan["jobs"]:
        arm = job["arm"]
        r = deepcopy(old[0 if arm == "redraw" else 1])
        r.update(job, actual_route=arm, plan_sha256=evidence.digest(plan))
        if job["index"]:
            r.pop("verified_original", None)
        r["store_stats"] = [
            dict(route=arm, stored=n, errors=0, deferred=n if arm == "async-store" else 0,
                 full_waits=0, hash_ms=1, zstd_ms=3, write_ms=1, push_wait_ms=0, finish_wait_ms=1, publish_ms=1)
            for n in ([0, 0] if arm == "redraw" else [121, 120])]
        for f in r["files"]:
            f["file_bytes"] = 456
        rows.append(r)
    first = rows[0]
    pair = {k: first[k] for k in ("host", "device", "driver", "boot", "commit", "binary", "parity_ref",
                                   "plan_sha256", "index")}
    pair.update(hold=first["validated_run"], validation_level="on",
                first=dict(clip=first["files"][0], source_sha256="a"*64),
                edit=dict(clip=first["files"][1], source_sha256="b"*64),
                cache_replays={arm: dict(first="a"*64, edit="b"*64) for arm in store.WRITERS},
                store_stats={r["arm"]: deepcopy(r["store_stats"]) for r in rows[:3]})
    revision_archive.match(plan, rows, pair)
    rows[2]["store_stats"][1]["deferred"] -= 1
    with pytest.raises(ValueError, match="store path"):
        revision_archive.match(plan, rows, pair)
