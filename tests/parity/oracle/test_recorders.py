"""The recorders' per-case plumbing (release.py, adapter.py) without Manim or the SDK: a timed-out case is a
harness record and the worker goes on; a record holds no wall time; an output exists only once complete."""

from __future__ import annotations

import json
import sys
import time
import types
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import adapter  # noqa: E402
import casetime  # noqa: E402
import release  # noqa: E402


def test_a_timeout_is_raised_past_an_except_exception() -> None:
    def stubborn():
        try:
            time.sleep(5)
        except Exception:  # noqa: BLE001  a recorder's classifier: must not take the timeout
            return "swallowed"
    t0 = time.perf_counter()
    with pytest.raises(casetime.CaseTimeout):
        casetime.timed(stubborn, 0.2)
    assert time.perf_counter() - t0 < 2
    assert casetime.timed(lambda: "done", 0.2) == "done"
    time.sleep(0.3)  # the timer is disarmed: nothing fires after a case that finished


def test_a_release_case_past_its_time_is_a_harness_record(monkeypatch) -> None:
    monkeypatch.setattr(release, "TIMEOUT", 0.2)
    monkeypatch.setattr(release, "record", lambda case: time.sleep(5))
    r = release._child({"id": "c"})
    assert r["status"] == "harness" and r["error"].startswith("CaseTimeout")


def test_the_adapters_classifier_does_not_take_a_timeout(monkeypatch) -> None:
    def side(case):
        try:
            time.sleep(5)
        except BaseException as e:  # noqa: BLE001  as list_side and spans_side catch the spell and the compile
            return adapter.classify(e, "compile")
    monkeypatch.setattr(adapter, "TIMEOUT", 0.2)
    monkeypatch.setattr(adapter, "list_side", side)
    r = adapter._child(({"id": "c"}, "list"))
    assert (r["sdk"], r["type"], r["id"]) == ("harness", "CaseTimeout", "c")


def _side(case):
    if case.get("slow"):
        time.sleep(5)
    return {"sdk": "compiled", "frames": 1}


def test_a_timed_out_case_leaves_the_pool_going_and_the_file_complete(monkeypatch, tmp_path) -> None:
    monkeypatch.setattr(adapter, "TIMEOUT", 0.3)
    monkeypatch.setattr(adapter, "list_side", _side)  # forked workers inherit it
    out = tmp_path / "s.jsonl"
    tally = adapter.run_many([{"id": "a", "slow": True}, {"id": "b"}, {"id": "c"}], "list", workers=1, out=str(out))
    recs = [json.loads(x) for x in out.read_text().splitlines()]
    assert [(r["id"], r["sdk"]) for r in recs] == [("a", "harness"), ("b", "compiled"), ("c", "compiled")]
    assert tally["sdk"] == {"harness": 1, "compiled": 2} and len(tally["seconds"]) == 3
    assert not any("seconds" in r for r in recs)
    assert list(tmp_path.iterdir()) == [out]


def test_a_record_line_is_the_record_alone(monkeypatch) -> None:
    rec = {"id": "c", "status": "ok", "frames": 3}
    monkeypatch.setattr(release, "record", lambda case: dict(rec))
    line, status, secs = release._child_line({"id": "c"})
    assert json.loads(line) == rec and status == "ok" and secs >= 0


def test_an_interrupted_output_leaves_no_file(tmp_path) -> None:
    out = tmp_path / "r.jsonl"
    with pytest.raises(RuntimeError):
        with casetime.atomic(out) as f:
            f.write("a partial line")
            raise RuntimeError("interrupted")
    assert list(tmp_path.iterdir()) == []
    with casetime.atomic(out) as f:
        f.write("whole\n")
    assert out.read_text() == "whole\n" and list(tmp_path.iterdir()) == [out]


def _model(nodes):
    """A wire model's shape: `[(key, parent index)]`, the root first with parent -1."""
    return types.SimpleNamespace(comp=types.SimpleNamespace(NodesLength=lambda: len(nodes)),
                                 keys=[k for k, _ in nodes], parents=[p for _, p in nodes])


def test_morph_groups_skip_the_roots_parent_when_the_last_node_is_a_single_morph() -> None:
    assert adapter.morph_groups(_model([(None, -1), ("x", 0), ("m0.morph", 0)])) == {}


def test_morph_groups_find_a_pair_group_beside_a_final_single_morph() -> None:
    nodes = [(None, -1), ("m1.morph", 0), ("m1.morph.0", 1), ("m1.morph.1", 1), ("x", 0), ("m0.morph", 0)]
    assert adapter.morph_groups(_model(nodes)) == {1: [2, 3]}


def _cases_by_pin():
    """A generated case with no pinned item and one with a pin (the grammar's own samples)."""
    import grammar
    plain = pinned = None
    for seed in range(1, 2000):
        c = grammar.sample(seed)
        if grammar.has_pin(c):
            pinned = pinned or c
        else:
            plain = plain or c
        if plain and pinned:
            return plain, pinned
    raise AssertionError("no pinned and unpinned pair in seeds 1-1999")


def test_the_adapter_spells_on_the_translation_clock_unless_asked(monkeypatch) -> None:
    import grammar
    monkeypatch.setattr(adapter, "ST", {})  # no caller has set a clock: the adapter's default holds
    plain, pinned = _cases_by_pin()
    assert adapter.resolve_clock(plain) == "manim"  # a translated owner scene's clock
    assert adapter.resolve_clock(pinned) == "exact"  # only the exact clock places a pin
    assert "frame_clock='manim'" in grammar.sdk_text(plain, adapter.resolve_clock(plain))
    adapter.set_clock("exact")
    assert adapter.resolve_clock(plain) == "exact"
    with pytest.raises(ValueError):
        adapter.set_clock("Manim")


def test_every_adapter_record_states_its_clock(monkeypatch) -> None:
    monkeypatch.setattr(adapter, "ST", {})
    plain, pinned = _cases_by_pin()
    monkeypatch.setattr(adapter, "list_side", lambda case: adapter.classify(NotImplementedError("no"), "compile"))
    assert [adapter._child((c, "list"))["clock"] for c in (plain, pinned)] == ["manim", "exact"]
    monkeypatch.setattr(adapter, "list_side", lambda case: time.sleep(5))
    monkeypatch.setattr(adapter, "TIMEOUT", 0.2)
    r = adapter._child((plain, "list"))
    assert (r["sdk"], r["clock"]) == ("harness", "manim")
