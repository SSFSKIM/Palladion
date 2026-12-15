"""Client-side timing and joins for the C11 open-loop comparison. No renderer import."""
from concurrent.futures import ThreadPoolExecutor
from threading import Event
import time


def _now():
    # Same named clock on both sides of the process boundary, even on Darwin.
    return time.clock_gettime_ns(time.CLOCK_MONOTONIC)


def drive(requests, *, master=None, edit=None, workers=4):
    """Run one trial. Callbacks are blocking, bounded by the client, and own their connections.

    master() returns the ordered sink record after close; edit(request) returns outcome/cause
    on receipt, optionally with an earlier absolute useful_ns. Do parity and log IO later.
    """
    if not (master or requests) or bool(requests) != bool(edit):
        raise ValueError("need a callback for each offered workload")
    schedule = [r.copy() for r in requests]
    failed = Event()

    def render():
        try:
            stream = master()
            return stream, _now() - zero
        except BaseException:
            failed.set()
            raise

    def send(request):
        if failed.is_set():
            return None  # The trial is void; propagate the original exception below.
        try:
            key = request["request_id"]
            sent = _now() - zero
            deadline = request["deadline_ns"]
            if deadline is not None and sent >= deadline:
                return dict(request_id=key, sent_ns=None, end_ns=sent, useful_ns=None,
                            outcome="missed", cause="expired before send")
            result = edit(request)
            end = _now() - zero
            useful = result.get("useful_ns", zero + end if result["outcome"] == "ok" else None)
            if useful is not None and not zero + sent <= useful <= zero + end:
                raise ValueError("useful time outside client call")
            return dict(request_id=key, sent_ns=sent, end_ns=end, outcome=result["outcome"],
                        cause=result["cause"], useful_ns=None if useful is None else useful-zero)
        except BaseException:
            failed.set()
            raise

    with ThreadPoolExecutor(1) as masters, ThreadPoolExecutor(workers) as clients:
        zero = _now()
        video = masters.submit(render) if master else None
        edits = []
        for r in schedule:
            delay = zero + r["scheduled_ns"] - _now()
            if failed.wait(max(0, delay)/1e9):
                break
            edits.append(clients.submit(send, r.copy()))
        # Waiting here cannot change when callbacks stamped completion.
        receipt = dict(clock="CLOCK_MONOTONIC", origin_ns=zero, workers=workers, requests=schedule,
                       edits=[f.result() for f in edits])
        if video:
            stream, end = video.result()
            receipt.update(master=stream, end_ns=end)
        return receipt


def join(receipt, events):
    """Project the loop adapter's absolute stamps into the trial clock. Keep durations unchanged."""
    zero = receipt["origin_ns"]
    offered = {r["request_id"] for r in receipt["requests"]}
    if (len(offered) != len(receipt["requests"]) or len(offered) != len(receipt["edits"])
            or offered != {e["request_id"] for e in receipt["edits"]}):
        raise ValueError("missing, extra or duplicate client receipt")
    by_id = {e["request_id"]: e for e in events}
    if len(by_id) != len(events):
        raise ValueError("duplicate request in loop record")
    out = {}
    if "master" in receipt:
        stream = receipt["master"]
        positions = []
        for f in stream["positions"]:
            position = dict(position=f["position"])
            for key in ("scheduled_ns", "admitted_ns", "gpu_done_ns", "delivered_ns"):
                position[key] = None if f[key] is None else f[key]-zero
            positions.append(position)
        out["master"] = dict(end_ns=receipt["end_ns"], drained=stream["drained"], positions=positions)
        if "loop_end_ns" in stream:
            out["master"].update(loop_end_ns=stream["loop_end_ns"]-zero, count=stream["count"])
            if "drain_needed" in stream:
                out["master"]["drain_needed"] = stream["drain_needed"]
    if receipt["edits"]:
        out["edits"] = []
        for client in receipt["edits"]:
            event = by_id.pop(client["request_id"], None)
            if event is None and client["outcome"] == "ok":
                raise ValueError("successful edit missing from loop record")
            row = dict(client, job=event["job"] if event else None,
                       backlog_bound_ns=event["backlog_bound_ns"] if event else None)
            for key in ("arrival_ns", "admitted_ns", "first_frame_ns"):
                row[key] = event[key]-zero if event and event[key] is not None else None
                # The daemon can keep working after a timeout or cancellation.
                if client["outcome"] != "ok" and row[key] is not None and row[key] > client["end_ns"]:
                    row[key] = None
                    if key == "arrival_ns":
                        row["job"] = row["backlog_bound_ns"] = None
            if event and "state" in event:
                row.update(loop_state=event["state"], loop_cause=event["cause"])
            out["edits"].append(row)
    if by_id:
        raise ValueError("unexpected request in loop record")
    return out


def _from_loop(receipt, record, success_state, frames):
    """Convert one opt-in loop record to host readings. An absolute producer uses origin 0."""
    origin = record["origin_ns"]
    if record["clock"] != receipt["clock"] or type(origin) is not int or origin < 0:
        raise ValueError("loop clock does not match the client")

    def absolute(raw, keys):
        result = raw.copy()
        for key in keys:
            offset = raw[key]
            if offset is not None:
                if type(offset) is not int or offset < 0:
                    raise ValueError("bad loop timestamp")
                result[key] = origin + offset
        return result

    if ("master" in receipt) != ("master" in record):
        raise ValueError("wrong trial for master")
    if "master" in record:
        stream = record["master"]
        positions = [absolute(p, ("scheduled_ns", "admitted_ns", "gpu_done_ns", "delivered_ns"))
                     for p in stream["positions"]]
        end = absolute(stream, ("end_ns",))["end_ns"]
        if (type(stream["count"]) is not int or stream["count"] != frames or frames != len(positions)
                or stream["drained"] is not True or end is None
                or not positions[-1]["delivered_ns"] <= end <= receipt["origin_ns"] + receipt["end_ns"]):
            raise ValueError("incomplete master or inconsistent loop finish")
        receipt = dict(receipt, master=dict(stream, positions=positions, loop_end_ns=end))
    ok = {e["request_id"] for e in receipt["edits"] if e["outcome"] == "ok"}
    events = []
    for req in record["requests"]:
        if req["state"] is None or (req["request_id"] in ok and req["state"] != success_state):
            raise ValueError("loop terminal state contradicts client success")
        events.append(absolute(req, ("arrival_ns", "admitted_ns", "first_frame_ns")))
    return receipt, events


def project_loop(job, captures, *, success_state):
    """Adapt the M2 fields after the caller selects one stream's winning attempts."""
    return project(job, (_from_loop(receipt, record, success_state, job["case"]["frames"])
                         for receipt, record in captures))


def project(job, captures):
    """Build observation.interaction from ordered (client receipt, loop events) pairs."""
    case = job["case"]
    result = dict(order=[], clock="CLOCK_MONOTONIC")
    previous = 0
    for receipt, events in captures:
        if (receipt["clock"] != result["clock"] or receipt["origin_ns"] < previous
                or receipt["workers"] != case.get("client_workers", 4)):
            raise ValueError("different clock, overlapping trials or changed launcher")
        previous = receipt["origin_ns"] + max([receipt.get("end_ns", 0)] +
                                              [e["end_ns"] for e in receipt["edits"]])
        joined = join(receipt, events)
        if "edits" in joined and receipt["requests"] != case["requests"]:
            raise ValueError("different offered schedule")
        if "master" in joined and "edits" in joined:
            name, data = "together", joined
        elif "master" in joined:
            name, data = "master_only", joined["master"]
        else:
            name, data = "edits_only", joined["edits"]
        result["order"].append(name)
        result[name] = data
    if result["order"] != job["trial_order"]:
        raise ValueError("missing, duplicate or reordered trial")
    return result
