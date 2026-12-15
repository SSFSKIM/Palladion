"""Timing edits: key comparisons under a fixed preset, not cache observations."""
import os
from pathlib import Path

import pytest


def test_insertion_reuses_whole_shifted_sequences_not_just_keys_at_same_position():
    from perf.c11.retime import damage
    first = ["aa", "bc", "de"]
    edit = ["aaa", "bc", "de"]
    assert damage(first, edit) == dict(same_index_misses=5, unmatched=[0], unmatched_positions=3,
                                      new_positions=0, new_distinct=0)
    assert damage(edit, first) == dict(same_index_misses=4, unmatched=[0], unmatched_positions=2,
                                      new_positions=0, new_distinct=0)


def test_a_repeated_beat_can_copy_but_a_permutation_cannot():
    from perf.c11.retime import damage
    data = damage(["ab", "cd"], ["cd", "cd", "ba", "aba", "dxx"])
    assert data["unmatched"] == [2, 3, 4]
    assert data["unmatched_positions"] == 8
    assert data["new_positions"] == 2 and data["new_distinct"] == 1
    with pytest.raises(ValueError):
        damage(["ab", ""], ["a"])


def test_clock_cases_on_the_real_solver_and_snapshot_evaluator(tmp_path):
    from perf.c11 import retime
    tool = Path(__file__).resolve().parents[2] / "build/release/cpp/ir/pld-ir"
    if not tool.is_file() and not (os.getenv("PALLADION_GATE_JOB") or os.getenv("PALLADION_REQUIRE_PLD_IR")):
        pytest.skip("build pld-ir for the solver and evaluator check")
    rows = retime.inspect(tmp_path, tool)
    assert {(r["pinned_end"], r["absolute_time"], r["steps"], r["delta"]) for r in rows} == {
        (p, t, n, d) for p, t in ((False, False), (True, False), (False, True))
        for n in (1, 8) for d in (-1, 1)}
    for r in rows:
        delta = r["delta"]
        assert r["beat_lengths"][:2] == [30 + delta, 60]
        assert r["same_index_misses"] > 50
        if r["absolute_time"]:
            assert r["unmatched"] == [0, 1, 2, 3]
            assert r["new_distinct"] >= 200
        elif r["pinned_end"]:
            assert r["beat_lengths"][2:] == [90 - delta, 60]
            assert r["unmatched"] == [0, 2]
            assert r["new_distinct"] == 90 - delta - (r["steps"] == 1)
        else:
            assert r["beat_lengths"][2:] == [90, 60]
            assert r["unmatched"] == [0]
            assert r["new_positions"] == 0
