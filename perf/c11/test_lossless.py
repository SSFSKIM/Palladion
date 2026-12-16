"""Offline FFV1 comparator. Invented costs test the clock boundary and receipts."""
import pytest

from perf.c11 import evidence
from perf.c11.test_evidence import case, sha, trial


def sample(layout="rgba8"):
    c = case(suite="revision", cache="cold-then-revise", sink="readback", frames=14, rate=[30, 1],
             codec="ffv1", source_start=612, layout=layout, package_sha256=[sha("first"), sha("edit")])
    plan, rows = trial(cases=[c], arms=["monolithic", "closed-6", "selected-6"],
                       extra_pairs=[["closed-6", "selected-6"]])
    frame = 3840*2160*(8 if layout == "rgba8" else 3)//2
    for r in rows:
        policy = r["arm"].split("-")[0]
        segmented = policy != "monolithic"
        local = policy == "selected"
        r.update(committed=14, first_ns=200 if local else 100, wall_ns=50 if local else 100,
                 hold="timed", quiet_run="timed", validated_run="check", files=[])
        for version, package in enumerate(c["package_sha256"]):
            edit = bool(version)
            patch = edit and local
            encoded = 8 if edit and segmented else 14
            r["files"].append(dict(
                package_sha256=package, keys_sha256=sha(version), description_sha256=sha(("desc", version)),
                committed=14, source_start=612, drained=True, parity=True, rate=c["rate"], extent=c["extent"],
                sink="readback", layout=layout, codec="ffv1", render_epoch=sha("epoch"), preset_key=sha("preset"),
                policy=policy, part_frames=6 if segmented else 0, part_count=3 if segmented else 1,
                reused_parts=int(edit and segmented), encoder_starts=1, encoded_positions=encoded,
                decoder_starts=int(patch), decoder_opens=2 if patch else 0, decoded_positions=8 if patch else 0,
                new_readback_bytes=frame//2 if patch else encoded*frame, pipe_bytes=encoded*frame,
                decoded_source_bytes=8*frame if patch else 0, file_bytes=9876,
                review_clip_sha256=sha((version, r["index"])), decoded_sha256=sha(("file", version)),
                staged_sha256=sha(("pixels", version))))
    return plan, rows


@pytest.mark.parametrize("layout", ["rgba8", "nv12"])
def test_expensive_seed_reverses_edit_win_and_charges_the_short_tail(layout):
    report = evidence.judge(*sample(layout))
    comparison = report["comparisons"][-1]
    assert comparison["control"] == "closed-6" and comparison["candidate"] == "selected-6"
    assert comparison["status"] == "faster" and comparison["two_files"]["status"] == "slower"
    counters = comparison["candidate_counters"]["lossless"]
    frame = 3840*2160*(8 if layout == "rgba8" else 3)//2
    assert counters["first"]["pipe_bytes"] == 4*14*frame
    assert counters["edit"]["decoded_source_bytes"] == 4*8*frame
    assert counters["edit"]["decoder_opens"] == 8 and counters["edit"]["decoder_starts"] == 4
    assert counters["edit"]["new_readback_bytes"] == 2*frame


@pytest.mark.parametrize("field,value", [
    ("layout", "nv12"), ("rate", [60, 1]), ("extent", [1920, 1080]), ("source_start", 613),
    ("policy", "closed"), ("part_count", 2), ("part_frames", 12), ("reused_parts", 0),
    ("pipe_bytes", 0), ("decoded_source_bytes", 0), ("new_readback_bytes", -1),
    ("decoder_opens", 0), ("encoder_starts", False), ("parity", False), ("drained", False),
    ("package_sha256", sha("unplanned")), ("description_sha256", sha("stale")),
    ("decoded_sha256", sha("wrong")), ("staged_sha256", sha("wrong")), ("review_clip_sha256", "bad")])
def test_invalid_edit_receipts_are_not_timing_evidence(field, value):
    plan, rows = sample()
    rows[2]["files"][1][field] = value
    with pytest.raises(ValueError):
        evidence.judge(plan, rows)


def test_no_uncharged_seed_reuse_or_impossible_partial_parts():
    plan, rows = sample()
    rows[2]["files"][0].update(reused_parts=1, encoded_positions=8, pipe_bytes=8*3840*2160*4)
    with pytest.raises(ValueError):
        evidence.judge(plan, rows)
    plan, rows = sample()
    rows[2]["files"][1].update(encoded_positions=7, pipe_bytes=7*3840*2160*4)
    with pytest.raises(ValueError):
        evidence.judge(plan, rows)

@pytest.mark.parametrize("changed", [dict(validated_run="different"), dict(hold="another", quiet_run="another")])
def test_one_sitting_cannot_mix_attestations(changed):
    plan, rows = sample()
    rows[0].update(changed)
    with pytest.raises(ValueError):
        evidence.judge(plan, rows)
