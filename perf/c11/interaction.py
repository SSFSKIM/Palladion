"""Open-loop edit responsiveness. All offsets refer to a trial's start, not media PTS."""
from collections import Counter, defaultdict
from statistics import median

TRIALS = ["master_only", "edits_only", "together"]


def _ns(value):
    return type(value) is int and value >= 0


def _text(value):
    return isinstance(value, str) and bool(value.strip())


def schedule(case):
    requests = case["requests"]
    if not (case["suite"] == "revision" and case["endpoint"] == "master"
            and isinstance(requests, list) and requests):
        raise ValueError("need a master revision and nonempty edit schedule")
    seen = set()
    previous = 0
    for r in requests:
        key, at, deadline = r["request_id"], r["scheduled_ns"], r["deadline_ns"]
        if not (_text(key) and key not in seen and r["kind"] in ("pick", "sheet", "preview")
                and _ns(at) and at >= previous and (deadline is None or _ns(deadline) and deadline >= at)):
            raise ValueError("bad edit identity, kind or schedule")
        seen.add(key)
        previous = at


def order(block):
    # Rotate the controls and treatment together, reverse within each mirror.
    offset = (block // 2) % len(TRIALS)
    trials = TRIALS[offset:] + TRIALS[:offset]
    return trials[::-1] if block % 2 else trials


def _master(stream, count):
    frames, end = stream["positions"], stream["end_ns"]
    if not (_ns(end) and end > 0 and stream["drained"] is True and len(frames) == count):
        raise ValueError("short or undrained master")
    previous = 0
    for i, frame in enumerate(frames):
        at, admit, gpu, done = (frame[k] for k in ("scheduled_ns", "admitted_ns", "gpu_done_ns", "delivered_ns"))
        if not (_ns(frame["position"]) and frame["position"] == i and all(map(_ns, (at, admit, done)))
                and at <= admit <= done <= end and previous <= done
                and (gpu is None or _ns(gpu) and admit <= gpu <= done)):
            raise ValueError("out-of-order master delivery")
        previous = done
    if "loop_end_ns" in stream:
        if (stream["count"] != count or not _ns(stream["loop_end_ns"])
                or not previous <= stream["loop_end_ns"] <= end):
            raise ValueError("inconsistent stream count or loop finish")
    return min(f["admitted_ns"] for f in frames), previous


def _percentiles(values):
    if not values:
        return dict(n=0, p50=None, p95=None)
    values.sort()
    return dict(n=len(values), p50=median(values), p95=values[(95*len(values)-1)//100])


def _edits(requests, events, measured, active=None):
    planned = {r["request_id"]: r for r in requests}
    if len(events) != len(planned) or {e["request_id"] for e in events} != planned.keys():
        raise ValueError("missing, extra or duplicate edit request")
    jobs = set()
    for e in events:
        r = planned[e["request_id"]]
        at, deadline = r["scheduled_ns"], r["deadline_ns"]
        sent, arrival, admit, first, useful, end = (e[k] for k in (
            "sent_ns", "arrival_ns", "admitted_ns", "first_frame_ns", "useful_ns", "end_ns"))
        # A cancellation can truncate the chain even before the request reaches the daemon.
        last = at
        for stamp in (sent, arrival, admit, first, useful):
            if stamp is not None and (not _ns(stamp) or last is None or stamp < last):
                raise ValueError("inconsistent edit timeline")
            last = stamp
        if not _ns(end) or end < max(v for v in (at, sent, arrival, admit, first, useful) if v is not None):
            raise ValueError("edit ends before a recorded stage")
        job, bound = e["job"], e["backlog_bound_ns"]
        if arrival is not None:
            if not _ns(job) or job in jobs or (bound is not None and not _ns(bound)):
                raise ValueError("invalid edit job or backlog bound")
            jobs.add(job)
        elif job is not None or bound is not None:
            raise ValueError("job without arrival")
        outcome = e["outcome"]
        if outcome == "ok":
            if useful is None or e["cause"] is not None:
                raise ValueError("success without a useful result")
        elif (outcome not in ("cancelled", "timeout", "missed", "error")
              or not _text(e["cause"]) or useful is not None):
            raise ValueError("invalid unsuccessful edit")
        samples = measured[r["kind"]]
        samples["outcomes"].append(outcome)
        if "loop_state" in e:
            samples["loop_states"].append(e["loop_state"])
            if e["loop_cause"] is not None:
                samples["loop_causes"].append(e["loop_cause"])
        if outcome != "ok":
            samples["causes"].append(e["cause"])
        if deadline is not None:
            samples["deadlines"].append(useful is not None and useful <= deadline)
        if active is not None:
            begin, finish = active
            samples["scheduled_during_master"].append(begin <= at < finish)
            samples["arrived_during_master"].append(arrival is not None and begin <= arrival < finish)
            samples["admitted_during_master"].append(admit is not None and begin <= admit < finish)
        for key, start, stop in (("launch_lag_ns", at, sent), ("queue_ns", arrival, admit),
                                 ("first_frame_ns", at, first), ("useful_ns", at, useful),
                                 ("terminal_ns", at, end), ("backlog_bound_ns", 0, bound)):
            if stop is not None:
                samples[key].append(stop-start)


def _report(samples):
    outcomes = Counter(samples.pop("outcomes"))
    offered = sum(outcomes.values())
    deadlines = samples.pop("deadlines", [])
    result = dict(offered=offered, outcomes=dict(outcomes), causes=dict(Counter(samples.pop("causes", []))),
                  met=sum(deadlines), missed=len(deadlines)-sum(deadlines))
    if "loop_states" in samples:
        result.update(loop_states=dict(Counter(samples["loop_states"])),
                      loop_causes=dict(Counter(samples["loop_causes"])))
    for key in ("scheduled_during_master", "arrived_during_master", "admitted_during_master"):
        if key in samples:
            result[key] = sum(samples[key])
    for key in ("launch_lag_ns", "queue_ns", "first_frame_ns", "useful_ns", "terminal_ns", "backlog_bound_ns"):
        result[key] = _percentiles(samples[key])
    # Unserved requests sort after all observed useful times. No fictitious timeout duration.
    rank = (95*offered-1)//100
    result["offered_p95_ns"] = samples["useful_ns"][rank] if rank < outcomes["ok"] else None
    return result


def summarize(rows):
    idle = defaultdict(lambda: defaultdict(list))
    busy = defaultdict(lambda: defaultdict(list))
    ratios, tails = [], []
    for row in rows:
        trace = row["interaction"]
        if trace["clock"] != "CLOCK_MONOTONIC" or trace["order"] != row["trial_order"]:
            raise ValueError("wrong clock or trial order")
        case = row["case"]
        solo, together = trace["master_only"], trace["together"]
        _master(solo, case["frames"])
        active = _master(together["master"], case["frames"])
        if row["wall_ns"] != together["master"]["end_ns"]:
            raise ValueError("master wall time excludes or exceeds file close")
        tails.append(row["wall_ns"] - active[1])
        ratios.append(row["wall_ns"]/solo["end_ns"])
        _edits(case["requests"], trace["edits_only"], idle)
        _edits(case["requests"], together["edits"], busy, active)
    return dict(master_elapsed_ratio_median=median(ratios), master_close_tail_ns=_percentiles(tails),
                edits_only={k: _report(s) for k, s in idle.items()},
                together={k: _report(s) for k, s in busy.items()})


def mismatch(control, candidate):
    """Preserve measured master rates even if the jobs did not serve comparable edits."""
    for arm in (control, candidate):
        for trial in ("edits_only", "together"):
            if any(s["outcomes"].get("ok", 0) != s["offered"] for s in arm[trial].values()):
                return "incomplete edit service"
    for arm in (control, candidate):
        for s in arm["together"].values():
            if not (s["scheduled_during_master"] == s["arrived_during_master"]
                    == s["admitted_during_master"] == s["offered"]):
                return "partial master overlap"
    return None
