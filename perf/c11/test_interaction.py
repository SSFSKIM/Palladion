"""Tiny invented times. A fast master that never serves edits is not a faster edit loop."""
import copy

import pytest

from perf.c11 import evidence
from perf.c11.test_evidence import case, trial


def schedule():
    return [dict(request_id="a", kind="sheet", scheduled_ns=10, deadline_ns=60),
            dict(request_id="b", kind="pick", scheduled_ns=15, deadline_ns=None)]


def master(end):
    return dict(end_ns=end, drained=True, positions=[
        dict(position=i, scheduled_ns=i, admitted_ns=i+1,
             gpu_done_ns=i+7 if i else None, delivered_ns=i+10) for i in range(60)])


def edit(name, start):
    return dict(request_id=name, sent_ns=start, job=2 if name == "a" else 3,
                arrival_ns=start+2, admitted_ns=start+5, first_frame_ns=start+9,
                backlog_bound_ns=30, useful_ns=start+12, end_ns=start+14,
                outcome="ok", cause=None)


def sample():
    plan, rows = trial(cases=[case(endpoint="master", suite="revision", requests=schedule())])
    for r in rows:
        r["wall_ns"] = 100
        r["interaction"] = dict(clock="CLOCK_MONOTONIC", order=r["trial_order"],
            master_only=master(80), edits_only=[edit("a", 10), edit("b", 15)],
            together=dict(master=master(100), edits=[edit("b", 16), edit("a", 28)]))
    return plan, rows


def result(plan, rows):
    pair, = evidence.judge(plan, rows)["comparisons"]
    return pair["candidate_counters"]["interaction"]


def test_scheduled_to_useful_includes_late_send_and_sheet_assembly():
    plan, rows = sample()
    assert rows[0]["trial_order"] == list(reversed(rows[3]["trial_order"]))
    assert rows[0]["trial_order"] != rows[-1]["trial_order"]
    out = result(plan, rows)
    assert out["master_elapsed_ratio_median"] == 1.25  # 100/80, not last sink commit
    assert out["master_close_tail_ns"]["p50"] == 31
    assert out["edits_only"]["sheet"]["useful_ns"]["p95"] == 12
    sheet = out["together"]["sheet"]
    assert sheet["offered"] == sheet["arrived_during_master"] == 4
    assert sheet["launch_lag_ns"]["p50"] == 18
    assert sheet["queue_ns"]["p50"] == 3
    assert sheet["first_frame_ns"]["p95"] == 27
    assert sheet["useful_ns"]["p95"] == sheet["offered_p95_ns"] == 30
    assert sheet["met"] == 4 and sheet["missed"] == 0
    assert out["together"]["pick"]["useful_ns"]["p95"] == 13


def test_cancelled_missed_timeout_and_late_results_stay_in_the_denominator():
    plan, rows = sample()
    for r in rows:
        i = r["index"]
        sheet = r["interaction"]["together"]["edits"][1]
        if r["arm"] == "before":
            continue
        if i == 1:
            sheet.update(outcome="cancelled", cause="superseded", useful_ns=None)
        elif i == 2:
            sheet.update(outcome="missed", cause="launcher busy", sent_ns=None, job=None, arrival_ns=None,
                         admitted_ns=None, first_frame_ns=None, backlog_bound_ns=None, useful_ns=None, end_ns=61)
        elif i == 4:
            sheet.update(outcome="timeout", cause="queue", admitted_ns=None, first_frame_ns=None,
                         useful_ns=None, end_ns=60)
        else:
            sheet.update(edit("a", 70))  # during file close, no longer competing with frames
    out = result(plan, rows)["together"]["sheet"]
    assert out["offered"] == out["missed"] == 4 and out["met"] == 0
    assert out["arrived_during_master"] == 2
    assert out["outcomes"] == {"ok": 1, "cancelled": 1, "missed": 1, "timeout": 1}
    assert out["causes"]["superseded"] == 1
    assert out["useful_ns"] == {"n": 1, "p50": 72, "p95": 72}
    assert out["offered_p95_ns"] is None


def test_missing_or_inconsistent_evidence_never_yields_a_pair():
    plan, original = sample()
    for corrupt in (
        lambda t: t.update(order=t["order"][::-1]),
        lambda t: t["edits_only"].pop(),
        lambda t: t["together"]["edits"][1].update(request_id="b"),
        lambda t: t["together"]["edits"][1].update(admitted_ns=15),
        lambda t: t["together"]["edits"][1].update(useful_ns=None),
        lambda t: t["together"]["edits"][1].update(outcome="cancelled", cause=None),
        lambda t: t["together"]["master"].update(end_ns=99),
        lambda t: t["master_only"].update(drained=False),
        lambda t: t["master_only"]["positions"].pop(),
        lambda t: t["master_only"]["positions"][1].update(position=2),
        lambda t: t["together"]["master"]["positions"][1].update(gpu_done_ns=12),
        lambda t: t["together"]["master"]["positions"][2].update(delivered_ns=10),
    ):
        rows = copy.deepcopy(original)
        corrupt(rows[0]["interaction"])
        with pytest.raises(ValueError):
            evidence.judge(plan, rows)


def test_invalid_offered_trace_is_not_a_plan():
    a, b = schedule()
    for bad in ([], [b, a], [a, a], [dict(a, deadline_ns=8)], [dict(a, scheduled_ns=False)]):
        with pytest.raises(ValueError):
            trial(cases=[case(endpoint="master", suite="revision", requests=bad)])


def test_master_only_gain_is_not_a_speedup_for_lost_work(tmp_path):
    import json
    from perf.c11.test_bench import command

    plan, rows = sample()
    for row in rows:
        if row["arm"] == "after":
            row["wall_ns"] = 90
            row["interaction"]["together"]["master"]["end_ns"] = 90
    (tmp_path / "plan.json").write_text(json.dumps(plan))

    def report():
        (tmp_path / "observations.jsonl").write_text("".join(json.dumps(r)+"\n" for r in rows))
        pair, = command("report", tmp_path, "--strict")["comparisons"]
        return pair

    assert report()["speedup"] == 100/90
    rows[1]["interaction"]["together"]["edits"][0].update(
        outcome="cancelled", cause="superseded", useful_ns=None)
    pair = report()
    assert pair["status"] == "incomplete edit service"
    assert "speedup" not in pair and pair["candidate_fps"] > pair["control_fps"]
    rows[1]["interaction"]["together"]["edits"][0].update(edit("b", 71))
    assert report()["status"] == "partial master overlap"


def test_edits_queued_until_file_close_do_not_earn_a_concurrent_speedup():
    plan, rows = sample()
    for row in rows:
        if row["arm"] == "after":
            together = row["interaction"]["together"]
            row["wall_ns"] = together["master"]["end_ns"] = 90
            # Last sink delivery at 69. All edits arrived in time but waited in the queue.
            for i, event in enumerate(together["edits"]):
                event.update(admitted_ns=69+i, first_frame_ns=75, useful_ns=80, end_ns=81)
    pair, = evidence.judge(plan, rows)["comparisons"]
    assert pair["status"] == "partial master overlap"
    assert "speedup" not in pair and pair["candidate_fps"] > pair["control_fps"]
    pick = pair["candidate_counters"]["interaction"]["together"]["pick"]
    assert pick["arrived_during_master"] == pick["offered"] == 4
    assert pick["admitted_during_master"] == 0
    assert pick["queue_ns"]["p50"] == 51 and pick["useful_ns"]["p95"] == 65


def test_offered_percentile_is_a_rank_over_all_requests():
    _, rows = sample()
    # One cancellation in 21: the 20th useful time, not p95 of 20 successes.
    traces = [copy.deepcopy(rows[1]) for _ in range(21)]
    for i, r in enumerate(traces):
        item = r["interaction"]["together"]["edits"][1]
        item.update(useful_ns=40+i, end_ns=60)
    traces[0]["interaction"]["together"]["edits"][1].update(
        outcome="cancelled", cause="superseded", useful_ns=None)
    from perf.c11 import interaction
    out = interaction.summarize(traces)["together"]["sheet"]
    assert out["offered_p95_ns"] == 50
    assert out["useful_ns"] == {"n": 20, "p50": 40.5, "p95": 49}
