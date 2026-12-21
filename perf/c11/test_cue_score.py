"""Invented compact receipts: choosing on the edit alone can lose overall."""
import json
from pathlib import Path

import pytest

from perf.c11 import cue, evidence, revision


def receipt():
    shot = json.loads(Path(cue.__file__).with_suffix(".json").read_bytes())
    spec = revision._shot_spec("palladion-l4-spot2", shot, "master-1080p", verified=True)
    plan = evidence.make_plan(spec)
    takes = []
    for job in plan["jobs"]:
        arm = job["arm"]
        write = arm != "redraw"
        read = arm == "seed-read"
        work = dict(changed_positions=75, prior_keys=104, prior_cache_hits=104 if read else 0)
        takes.append(dict(index=job["index"], arm=arm, first_ns=150 if write else 100,
                          wall_ns=60 if read else 100, revision_work=work,
                          files=[dict(sources={"rendered": 104, "reused": 227}, readbacks=104 if write else 0),
                                 dict(sources={"cached" if read else "rendered": 104, "reused": 227}, readbacks=0)]))
    return dict(case=spec["cases"][0], plan_sha256=evidence.digest(plan),
                commit="1859df3dd4352262e2a2584be819ab500e131cea", device="vulkan NVIDIA L4",
                versions={k: dict(clip=shot["cpu"][k]) for k in ("first", "edit")}, takes=takes)


def test_charge_original_even_when_every_edit_hit_is_cheaper():
    from perf.c11 import cue_score
    r = receipt()
    # Linear drift in order cancels in each mirrored difference.
    for row in r["takes"]:
        row["wall_ns"] += row["index"]
    result = cue_score.score(r)
    assert result["both"]["delta_ns"] == [10, 10, 10]
    assert result["both"]["winner"] == "redraw" and result["regret_ns"] == 0
    assert result["read_edit"]["delta_ns"] == [-40]*3
    assert result["write_first"]["delta_ns"] == [50]*3
    for row in r["takes"]:
        if row["arm"] == "seed-read":
            row["first_ns"] -= 30
    assert cue_score.score(r)["regret_ns"] == 20
    r["takes"][2]["wall_ns"] += 100
    result = cue_score.score(r)
    assert result["both"]["delta_ns"] == [30, -20, -20]
    assert result["both"]["winner"] is None and result["regret_ns"] is None
    assert result["both"]["elapsed_ns"]["seed-read"] == 180*6 + 51 + 100


def test_sum_inside_takes_before_taking_medians():
    from perf.c11 import cue_score
    r = receipt()
    for i, take in enumerate(t for t in r["takes"] if t["arm"] == "seed-read"):
        take["first_ns"] = [80, 140, 270][i//2]
        take["wall_ns"] = [280, 100, 120][i//2]
    result = cue_score.score(r)["both"]
    assert result["typical_ns"]["seed-read"] == 360  # not 140 + 120
    assert result["delta_ns"] == [160, 40, 190]


@pytest.mark.parametrize("change", ["prefix", "wrong_order", "runner", "input", "package", "miss", "writes"])
def test_refuse_other_experiments_and_partial_hits(change):
    from perf.c11 import cue_score
    r = receipt()
    if change == "prefix":
        r["takes"].pop()
    if change == "wrong_order":
        r["takes"].reverse()
    if change == "runner":
        r["commit"] = "a"*40
    if change == "input":
        r["case"]["input_sha256"] = "b"*64
    if change == "package":
        r["versions"]["edit"]["clip"]["package_hash"] = "c"*64
    if change == "miss":
        r["takes"][2]["revision_work"]["prior_cache_hits"] -= 1
    if change == "writes":
        r["takes"][2]["files"][0]["readbacks"] = 0
    with pytest.raises(ValueError):
        cue_score.score(r)
