"""The alternate cut changes a cue, not the locked source. All writes must be charged."""
from collections import Counter
import json
from pathlib import Path

import pytest

from perf.c11 import evidence, revision, suite


def test_retime_is_an_alternate_not_a_new_project_or_historical_edit(tmp_path):
    old = revision._shot("circle_area")
    cut = revision._shot("unroll")
    assert cut["project"] == old["project"] and cut["asset_family"] == old["asset_family"]
    assert cut["edit_sha256"] != old["edit_sha256"]
    assert "unroll" in revision.EDITS and "unroll" not in suite.SHOTS
    assert old["inputs"].items() <= cut["inputs"].items()
    path = suite.stage(cut, tmp_path)
    assert path.name == "unroll.py" and path.with_name("scene.py").exists()
    assert (path.parent/"scene.lock/assets/narr/area.json").exists()
    stored = path.read_bytes()
    assert revision._phase_args(cut, path, "first") == []
    assert revision._phase_args(cut, path, "edit") == ["--late"]
    assert path.read_bytes() == stored
    assert evidence.digest([cut["inputs"], [], ["--late"]]) == cut["edit_sha256"]


def test_retime_plan_rejects_even_a_change_of_locked_timing_metadata(tmp_path, monkeypatch):
    cut = revision._shot("unroll")
    plan = evidence.make_plan(revision.spec("mini", "unroll", "preview"))
    dest = suite.stage(cut, tmp_path)
    monkeypatch.setattr(suite, "ROOT", tmp_path)
    revision._check_plan(plan)
    cue = dest.parent/"scene.lock/assets/narr/area.json"
    cue.write_bytes(cue.read_bytes() + b" ")
    with pytest.raises(ValueError, match="source"):
        revision._check_plan(plan)


def test_only_unroll_uses_the_special_three_arm_comparison():
    plan = evidence.make_plan(revision.spec("palladion-l4-spot2", "unroll", "master-1080p", verified=True))
    case = revision._check_plan(plan)
    assert case["verified_original"] and case["frames"] == 331 and case["rate"] == [30, 1]
    assert Counter(j["arm"] for j in plan["jobs"]) == {"redraw": 6, "seed-read": 6, "seed-redraw": 6}
    assert set(evidence._contrasts(plan["spec"])) == {
        ("redraw", "seed-redraw"), ("redraw", "seed-read"), ("seed-redraw", "seed-read")}
    assert [j["arm"] for j in revision._jobs(plan, True)].count("redraw") == 1
    with pytest.raises(ValueError):
        revision.spec("mini", "unroll", "preview", isolate_cache=True)
    normal = revision.spec("mini", "circle_area", "preview")
    assert normal["arms"] == ["redraw", "write-cache"]


def test_zero_draw_revision_is_read_only_not_evidence_for_the_write_arm():
    video = dict(cache=True, sources={"cached": 104, "reused": 227}, readbacks=0, distinct_keys=104)
    work = dict(changed_positions=75, prior_keys=104, prior_cache_hits=104)
    assert revision._policy(video) == "read"
    revision._check_retime(video, work)
    for change in (dict(prior_keys=103), dict(prior_cache_hits=103), dict(changed_positions=0)):
        with pytest.raises(ValueError):
            revision._check_retime(video, dict(work, **change))
    with pytest.raises(ValueError):
        revision._check_retime(dict(video, sources={"cached": 104, "rendered": 1, "reused": 226}), work)


def test_retime_is_bounded_to_the_word_cue_and_moves_the_whole_sequence():
    from perf.c11 import cue
    a = ["a"] * 71 + list(range(1, 54)) + ["b"] * 207
    b = ["a"] * 93 + list(range(1, 54)) + ["b"] * 185
    assert cue.movement(a, b) == dict(first=71, last=145, changed=75, moved=55, new_distinct=0)
    for index in (0, 94, 206):
        other = b.copy()
        other[index] = 15
        with pytest.raises(ValueError):
            cue.movement(a, other)
    with pytest.raises(ValueError):
        cue.movement(a, b[:-1])


def test_moved_sequence_is_checked_on_the_measured_keys_too():
    from perf.c11 import cue
    data = json.loads(Path(cue.__file__).with_suffix(".json").read_bytes())
    files = [dict(data["cpu"][k]) for k in ("first", "edit")]
    a = list(range(50)) + [49]*21 + list(range(50, 103)) + [103]*207
    b = list(range(50)) + [49]*43 + list(range(50, 103)) + [103]*185
    cue.check_pair(files, [a, b], data["edit_sha256"])
    # Every key is still a hit, the mismatch range is identical, and
    # the same number of keys appear, but two poses are transposed.
    swapped = b.copy()
    swapped[94], swapped[95] = b[95], b[94]
    with pytest.raises(ValueError):
        cue.check_pair(files, [a, swapped], data["edit_sha256"])
    with pytest.raises(ValueError):
        cue.check_pair(files, [a, b], "other input")
    with pytest.raises(ValueError):
        cue.check_pair(files[::-1], [a, b], data["edit_sha256"])
    with pytest.raises(ValueError):
        cue.check_pair(files, [[min(i, 102) for i in t] for t in [a, b]], data["edit_sha256"])


def test_unroll_check_cannot_silently_omit_decoded_quality(monkeypatch):
    from perf.c11 import pilot
    monkeypatch.setenv("PALLADION_GATE_JOB", "c11-revision-check")
    with pytest.raises(ValueError, match="quality"):
        pilot.main(["--workload", "unroll"])
