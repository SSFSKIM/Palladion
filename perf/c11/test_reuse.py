"""Cold controls and work accounting. No GPU execution or timing claims."""
import copy
import json

import pytest

from perf.c11 import evidence
from perf.c11.test_bench import command
from perf.c11.test_evidence import case, sha, trial


def test_extra_pairs_do_not_conflate_streaming_storage_and_retention():
    arms = ["production", "straight", "streamed", "retaining"]
    extra = [["straight", "streamed"], ["streamed", "retaining"]]
    plan, rows = trial(arms=arms, extra_pairs=extra, repetitions=4)
    for row in rows:
        row["wall_ns"] = dict(production=100, straight=120, streamed=60, retaining=75)[row["arm"]]
    result = evidence.judge(plan, rows)
    pairs = {(r["control"], r["candidate"]): r["speedup"] for r in result["comparisons"]}
    assert pairs == {("production", "straight"): 100/120, ("production", "streamed"): 100/60,
                     ("production", "retaining"): 100/75, ("straight", "streamed"): 2,
                     ("streamed", "retaining"): .8}
    rows[-1]["actual_route"] = "fallback"
    assert not evidence.judge(plan, rows)["comparisons"]
    for bad in ([["x", "straight"]], [["straight", "straight"]], [["production", "straight"]],
                [["straight", "streamed"], ["streamed", "straight"]], [["straight"]]):
        with pytest.raises(ValueError):
            trial(arms=arms, extra_pairs=bad)


def trace(enabled):
    positions = []
    for i, layers in enumerate([12, 4, 3] if enabled else [10, 9, 3]):
        positions.append(dict(position=i, source_position=[17, 17, 23][i], edit_id="change",
                              schedule="stored", reserved_bytes=100+i, retained_bytes=10*i if enabled else 0,
                              retries=int(i == 0), work=dict(layer_samples=layers, views=8),
                              retried=dict(layer_samples=2 if i == 0 else 0)))
    return dict(host="mini", boot="one", device="test", driver="demo", commit="a"*40, binary=sha("same"),
                case=case(frames=3), incremental=enabled, storage="stored", parity=True, parity_ref="same",
                success=True, validation=True, positions=positions, peak_bytes={"scratch": 90, "output": 40})


def test_untimed_work_preserves_regressions_retry_subsets_and_unavailable_counters(tmp_path):
    a, b = trace(False), trace(True)
    b["positions"][0]["work"]["shade_evaluations"] = 1  # partial observation, not zero elsewhere
    paths = [tmp_path / "cold.json", tmp_path / "retained.json"]
    for path, value in zip(paths, (a, b)):
        path.write_text(json.dumps(value))
    out = command("reuse", *paths)
    assert out["work"]["layer_samples"] == dict(control=22, candidate=19, avoided=3,
        fewer_positions=1, more_positions=1, control_retried=2, candidate_retried=2)
    assert out["work"]["views"]["avoided"] == 0 and out["work"]["views"]["candidate_retried"] is None
    assert out["work"]["shade_evaluations"] is None
    assert out["candidate"]["peak_bytes"] == {"scratch": 90, "output": 40}
    assert out["candidate"]["peak_frame_charge"] == 102 and out["candidate"]["peak_retained_bytes"] == 20
    assert out["control"]["retries"] == 1
    assert "speedup" not in out


def test_untimed_matching_uses_occurrences_not_distinct_keys():
    from perf.c11 import reuse
    a, b = trace(False), trace(True)
    for bad in [dict(b, driver="other"), dict(b, boot="other"), dict(b, incremental=False), dict(b, parity=False),
                dict(b, binary=sha("other")), dict(b, validation=False), dict(b, storage="recycled"),
                dict(b, case=case(frames=3, input_sha256=sha("other"))),
                dict(b, positions=b["positions"][:-1]), dict(b, positions=b["positions"][::-1])]:
        with pytest.raises(ValueError):
            reuse.compare(a, bad)
    for change in [dict(source_position=1), dict(edit_id="other"), dict(schedule="recycled"),
                   dict(work={"views": True}), dict(retried={"layer_samples": 100}), dict(retained_bytes=-1)]:
        bad = copy.deepcopy(b)
        bad["positions"][0].update(change)
        with pytest.raises(ValueError):
            reuse.compare(a, bad)
