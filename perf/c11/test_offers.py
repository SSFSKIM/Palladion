"""Exercise real client concurrency and the reader without starting a daemon."""
import copy
import threading
import time

import pytest

from perf.c11 import interaction, offers


def now():
    return time.clock_gettime_ns(time.CLOCK_MONOTONIC)


def test_slow_consumer_does_not_delay_the_next_offer_or_invent_overlap():
    ready = threading.Event()
    first_started = threading.Event()
    second = threading.Event()
    server = []

    def master():
        start = now()
        ready.set()
        assert second.wait(timeout=5), "master ran synchronously"
        return dict(drained=True, positions=[dict(position=0, scheduled_ns=start, admitted_ns=start,
                                                  gpu_done_ns=None, delivered_ns=now())])

    def edit(request):
        assert ready.wait(timeout=5)
        arrival = now()
        first = request["request_id"] == "a"
        if first:
            first_started.set()
            assert second.wait(timeout=5), "closed loop: pick was blocked by the sheet"
        else:
            assert first_started.wait(timeout=5)
            second.set()
        server.append(dict(request_id=request["request_id"], job=1 if first else 2,
                           arrival_ns=arrival, admitted_ns=arrival, first_frame_ns=now(),
                           backlog_bound_ns=100))
        return dict(outcome="ok", cause=None)

    requests = [dict(request_id="a", kind="sheet", scheduled_ns=0, deadline_ns=None),
                dict(request_id="b", kind="pick", scheduled_ns=2_000_000, deadline_ns=None)]
    receipt = offers.drive(requests, master=master, edit=edit, workers=2)
    a, b = receipt["edits"]
    assert a["sent_ns"] <= a["end_ns"] and b["sent_ns"] >= 2_000_000
    assert b["sent_ns"] <= a["end_ns"]
    joined = offers.join(receipt, server[::-1])
    assert joined["edits"][0]["job"] == 1
    assert joined["edits"][1]["job"] == 2
    assert joined["edits"][1]["backlog_bound_ns"] == 100
    # Project the same capture as all controls only to exercise the reader's clock checks.
    trace = dict(order=interaction.order(0), clock=receipt["clock"], together=joined,
                 master_only=joined["master"], edits_only=joined["edits"])
    out = interaction.summarize([dict(case=dict(requests=requests, frames=1), trial_order=trace["order"],
                                      interaction=trace, wall_ns=joined["master"]["end_ns"])])
    assert out["together"]["pick"]["useful_ns"]["n"] == 1
    for bad in (server[:1], server + server[:1], [dict(e, request_id="c") for e in server]):
        with pytest.raises(ValueError):
            offers.join(receipt, bad)


def test_expired_offer_is_not_sent_or_silently_discarded():
    request = dict(request_id="late", kind="pick", scheduled_ns=0, deadline_ns=0)
    receipt = offers.drive([request], edit=lambda _: pytest.fail("late send"))
    event, = offers.join(receipt, [])["edits"]
    assert event["outcome"] == "missed" and event["cause"]
    assert event["sent_ns"] is event["job"] is event["useful_ns"] is None


def test_cancellation_before_arrival_and_an_unexpected_client_failure():
    request = dict(request_id="edit", kind="pick", scheduled_ns=0, deadline_ns=None)
    receipt = offers.drive([request], edit=lambda _: dict(outcome="cancelled", cause="superseded"))
    event, = offers.join(receipt, [])["edits"]
    assert event["outcome"] == "cancelled" and event["sent_ns"] is not None
    assert event["arrival_ns"] is event["useful_ns"] is None

    def fault(_):
        raise RuntimeError("backend fault")

    with pytest.raises(RuntimeError, match="backend fault"):
        offers.drive([request], edit=fault)


def timeout_trial():
    request = dict(request_id="a", kind="pick", scheduled_ns=0, deadline_ns=10)
    job = dict(case=dict(requests=[request], frames=1), trial_order=interaction.order(0))
    captures = []
    for zero, phase in zip((100, 200, 300), job["trial_order"]):
        receipt = dict(clock="CLOCK_MONOTONIC", origin_ns=zero, workers=4, requests=[], edits=[])
        events = []
        if phase != "edits_only":
            frame = dict(position=0, scheduled_ns=zero, admitted_ns=zero, gpu_done_ns=None, delivered_ns=zero+30)
            receipt.update(master=dict(drained=True, positions=[frame]), end_ns=40)
        if phase != "master_only":
            receipt["requests"] = [request]
            receipt["edits"] = [dict(request_id="a", sent_ns=1, end_ns=10, useful_ns=None,
                                     outcome="timeout", cause="deadline")]
            events.append(dict(request_id="a", job=1, arrival_ns=zero+2, admitted_ns=zero+12,
                               first_frame_ns=zero+15, backlog_bound_ns=50))
        captures.append((receipt, events))
    return job, captures


def loop_capture(receipt, events, origin):
    def stamp(value):
        return value-origin if value is not None else None
    record = dict(clock="CLOCK_MONOTONIC", origin_ns=origin, requests=[])
    if "master" in receipt:
        pos, = receipt["master"]["positions"]
        frame = {k: stamp(v) if k.endswith("_ns") else v for k, v in pos.items()}
        record["master"] = dict(positions=[frame], count=1, drained=True, drain_needed=False,
                                end_ns=stamp(receipt["origin_ns"]+35))
    for event in events:
        times = {k: stamp(event[k]) for k in ("arrival_ns", "admitted_ns", "first_frame_ns")}
        record["requests"].append(dict(event, **times, state="stopped", cause="Revoked"))
    return record


def test_loop_offsets_preserve_both_terminal_causes_and_two_master_endpoints():
    job, captures = timeout_trial()
    raw = [(r, loop_capture(r, e, 50)) for r, e in captures]
    saved = copy.deepcopy(raw)
    trace = offers.project_loop(job, raw, success_state="done")
    assert raw == saved
    assert trace == offers.project_loop(job, [(r, loop_capture(r, e, 0)) for r, e in captures],
                                        success_state="done")
    master = trace["together"]["master"]
    assert master["loop_end_ns"] == 35 and master["end_ns"] == 40
    assert master["count"] == 1 and master["drained"] is True and master["drain_needed"] is False
    event, = trace["together"]["edits"]
    assert event["loop_state"] == "stopped" and event["loop_cause"] == "Revoked"
    assert event["arrival_ns"] == 2 and event["backlog_bound_ns"] == 50
    assert event["outcome"] == "timeout" and event["cause"] == "deadline"
    out = interaction.summarize([dict(job, interaction=trace, wall_ns=40)])
    pick = out["together"]["pick"]
    assert pick["loop_causes"] == {"Revoked": 1} and pick["causes"] == {"deadline": 1}


def test_loop_cannot_hide_failed_drain_or_relabel_a_different_clock():
    job, captures = timeout_trial()
    for change in (dict(count=0), dict(drained=False), dict(end_ns=329), dict(end_ns=341)):
        raw = [(r, loop_capture(r, e, 0)) for r, e in captures]
        raw[2][1]["master"].update(change)
        with pytest.raises(ValueError):
            offers.project_loop(job, raw, success_state="done")
    raw = [(r, loop_capture(r, e, 0)) for r, e in captures]
    raw[1][1]["clock"] = "unrelated"
    with pytest.raises(ValueError):
        offers.project_loop(job, raw, success_state="done")
    raw[1][1]["clock"] = "CLOCK_MONOTONIC"
    raw[1][0]["edits"][0].update(outcome="ok", cause=None, useful_ns=9)
    with pytest.raises(ValueError, match="state"):
        offers.project_loop(job, raw, success_state="done")


def test_timeout_while_queued_preserves_client_latency_not_later_daemon_work():
    job, captures = timeout_trial()
    captures[1][1][0]["arrival_ns"] = 211  # The idle request timed out even before arrival.
    raw = copy.deepcopy(captures)
    trace = offers.project(job, captures)
    out = interaction.summarize([dict(job, interaction=trace, wall_ns=40)])
    pick = out["together"]["pick"]
    assert pick["outcomes"] == {"timeout": 1} and pick["terminal_ns"]["p50"] == 10
    assert pick["arrived_during_master"] == 1 and pick["admitted_during_master"] == 0
    assert pick["queue_ns"]["n"] == pick["first_frame_ns"]["n"] == 0
    assert pick["backlog_bound_ns"]["p50"] == 50
    idle, = trace["edits_only"]
    assert idle["arrival_ns"] is idle["job"] is idle["backlog_bound_ns"] is None
    assert captures == raw


def test_client_end_includes_equal_stamps_but_never_repairs_a_false_success():
    job, captures = timeout_trial()
    captures[2][1][0]["admitted_ns"] = 310
    trace = offers.project(job, captures)
    event, = trace["together"]["edits"]
    assert event["admitted_ns"] == 10 and event["first_frame_ns"] is None
    captures[2][0]["edits"][0].update(outcome="ok", cause=None, useful_ns=10)
    trace = offers.project(job, captures)
    assert trace["together"]["edits"][0]["first_frame_ns"] == 15
    with pytest.raises(ValueError):
        interaction.summarize([dict(job, interaction=trace, wall_ns=40)])


def test_missing_receipts_cannot_turn_an_offered_trial_into_master_only():
    job, captures = timeout_trial()
    captures[0][0]["requests"] = job["case"]["requests"]
    with pytest.raises(ValueError):
        offers.project(job, captures)


@pytest.mark.parametrize("ids", [[], ["a", "a"], ["other"]])
def test_projection_requires_one_client_receipt_per_offered_id(ids):
    job, captures = timeout_trial()
    receipt, events = captures[1]
    events.clear()  # A timeout before arrival needs no loop event.
    receipt["edits"] = [dict(receipt["edits"][0], request_id=key) for key in ids]
    with pytest.raises(ValueError):
        offers.project(job, captures)


def test_triplet_binds_launch_workers_and_time_origin_before_projection():
    r = dict(request_id="a", kind="sheet", scheduled_ns=0, deadline_ns=None)
    job = dict(case=dict(requests=[r], client_workers=1, frames=1), trial_order=interaction.order(0))

    def master():
        stamp = now()
        return dict(drained=True, positions=[dict(position=0, scheduled_ns=stamp, admitted_ns=stamp,
                                                  gpu_done_ns=None, delivered_ns=stamp)])

    def edit(_):
        stamp = now()
        events.append(dict(request_id="a", job=1, arrival_ns=stamp, admitted_ns=stamp,
                           first_frame_ns=stamp, backlog_bound_ns=None))
        return dict(outcome="ok", cause=None)

    captures = []
    for phase in job["trial_order"]:
        events = []
        single = phase == "master_only"
        receipt = offers.drive([] if single else [r], workers=1, edit=None if single else edit,
                               master=None if phase == "edits_only" else master)
        captures.append((receipt, events))
    out = offers.project(job, captures)
    assert out["order"] == job["trial_order"] and out["clock"] == "CLOCK_MONOTONIC"
    assert out["master_only"]["end_ns"] == captures[0][0]["end_ns"]
    assert out["together"]["edits"][0]["request_id"] == "a"
    stats = interaction.summarize([dict(job, interaction=out, wall_ns=captures[-1][0]["end_ns"])])
    assert stats["edits_only"]["sheet"]["offered"] == 1
    for bad in (captures[::-1], captures[:2], captures + captures[:1]):
        with pytest.raises(ValueError):
            offers.project(job, bad)
    captures[1][0]["workers"] = 2
    with pytest.raises(ValueError):
        offers.project(job, captures)
