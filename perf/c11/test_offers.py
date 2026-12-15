"""Exercise real client concurrency and the reader without starting a daemon."""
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
