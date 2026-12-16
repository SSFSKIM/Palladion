"""Offline FFV1 comparator. Invented costs test the clock boundary and receipts."""
import pytest

from perf.c11 import evidence
from perf.c11.test_evidence import case, sha, spec, trial


def lossless_case(layout="rgba8", **kw):
    return case(**dict(dict(suite="revision", cache="cold-then-revise", sink="readback", frames=14,
                            rate=[30, 1], codec="ffv1", source_start=612, layout=layout,
                            package_sha256=[sha("first"), sha("edit")]), **kw))


def sample(layout="rgba8"):
    c = lossless_case(layout)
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
                sink="readback", layout=layout, codec="ffv1", preset=c["preset"], steps=c["steps"], render_epoch=sha("epoch"), preset_key=sha("preset"),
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
    ("preset", "other-preset"), ("preset", ""), ("steps", 4), ("steps", 0), ("steps", True), ("steps", "8"),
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


def edit_of(rows, arm):
    return next(r for r in rows if r["arm"] == arm)["files"][1]


def frame_bytes(layout="rgba8"):
    return 3840*2160*(8 if layout == "rgba8" else 3)//2


def test_protocol_is_selected_by_codec_and_must_use_the_readback_cold_revision_sink():
    for wrong in (dict(sink="hardware"), dict(cache="cold"), dict(sink="hardware", cache="cold")):
        with pytest.raises(ValueError):
            evidence.make_plan(spec(cases=[lossless_case(**wrong)], arms=["monolithic", "closed-6"]))
    # A readback revision of another codec is not forced through this reader.
    other = lossless_case()
    del other["codec"], other["package_sha256"]
    evidence.make_plan(spec(cases=[other], arms=["monolithic", "closed-6"]))


@pytest.mark.parametrize("field,value", [("preset", "other-preset"), ("steps", 4)])
def test_settings_must_match_the_case_even_if_every_file_agrees(field, value):
    plan, rows = sample()
    for r in rows:
        for f in r["files"]:
            f[field] = value
    with pytest.raises(ValueError):
        evidence.judge(plan, rows)


@pytest.mark.parametrize("arm,phase", [("monolithic", 0), ("closed-6", 0), ("selected-6", 0),
                                       ("monolithic", 1), ("closed-6", 1)])
def test_fresh_redraws_read_back_at_least_one_whole_frame(arm, phase):
    plan, rows = sample()
    plan_rows = [r for r in rows if r["arm"] == arm]
    plan_rows[0]["files"][phase]["new_readback_bytes"] = frame_bytes() - 1
    with pytest.raises(ValueError):
        evidence.judge(plan, rows)


@pytest.mark.parametrize("arm,phase", [("monolithic", 1), ("closed-6", 1), ("selected-6", 0)])
@pytest.mark.parametrize("frames", [1, 2, 20])
def test_staged_holds_and_discarded_attempts_may_move_readback_off_the_encoded_count(arm, phase, frames):
    plan, rows = sample()
    for r in rows:
        if r["arm"] == arm:
            r["files"][phase]["new_readback_bytes"] = frames*frame_bytes()
    evidence.judge(plan, rows)


def test_a_selected_edit_may_read_back_less_than_a_frame():
    plan, rows = sample()
    edit_of(rows, "selected-6")["new_readback_bytes"] = 0
    evidence.judge(plan, rows)


@pytest.mark.parametrize("starts,opens,decoded", [(2, 0, 0), (3, 2, 0), (5, 2, 8), (1, 1, 1), (1, 3, 8)])
def test_selected_edit_counts_failed_decoder_starts_and_opens(starts, opens, decoded):
    plan, rows = sample()
    for r in rows:
        if r["arm"] == "selected-6":
            r["files"][1].update(decoder_starts=starts, decoder_opens=opens, decoded_positions=decoded,
                                 decoded_source_bytes=decoded*frame_bytes())
    report = evidence.judge(plan, rows)
    counters = report["comparisons"][-1]["candidate_counters"]["lossless"]["edit"]
    assert (counters["decoder_starts"], counters["decoder_opens"], counters["decoded_positions"]) == (
        4*starts, 4*opens, 4*decoded)


@pytest.mark.parametrize("starts,opens,decoded", [(0, 1, 0), (0, 2, 8), (1, 0, 8), (0, 0, 1)])
def test_decoder_work_needs_a_start_and_an_open(starts, opens, decoded):
    plan, rows = sample()
    edit_of(rows, "selected-6").update(decoder_starts=starts, decoder_opens=opens, decoded_positions=decoded,
                                       decoded_source_bytes=decoded*frame_bytes())
    with pytest.raises(ValueError):
        evidence.judge(plan, rows)


@pytest.mark.parametrize("arm,phase", [("closed-6", 1), ("monolithic", 1), ("selected-6", 0), ("closed-6", 0)])
def test_no_decoder_work_outside_selected_edits(arm, phase):
    plan, rows = sample()
    next(r for r in rows if r["arm"] == arm)["files"][phase].update(decoder_starts=1)
    with pytest.raises(ValueError):
        evidence.judge(plan, rows)
