"""Offline decomposition of the runner's build-to-encode receipts, not GPU timers."""
import math


COUNTERS = ("host_barriers", "frame_bytes_read_on_cpu", "bitstream_bytes")


def _ns(seconds):
    if type(seconds) not in (int, float) or not math.isfinite(seconds) or seconds < 0:
        raise ValueError("invalid stage time")
    return round(seconds*1_000_000_000)


def capture(report):
    """Keep only the measurements; delivery.verify checks the output and its manifest."""
    jobs = report["jobs"]
    if [j["job"] for j in jobs] not in (["build", "encode"], ["build", "lint", "encode"]):
        raise ValueError("unexpected file stages")
    return dict(wire_ns=_ns(report["builder_seconds"]),
                calls_ns={j["job"]: _ns(j["seconds"]) for j in jobs},
                jobs_ns={j["job"]: _ns(j["job_seconds"]) for j in jobs},
                package_write_ns=_ns(jobs[0]["write_seconds"]),
                build_stages_ns=[[name, _ns(t)] for name, t in jobs[0]["stages"]],
                **{k: jobs[-1][k] for k in COUNTERS})


def summarize(samples):
    """Sum over all takes so each partition reconciles to the throughput denominator."""
    intervals = dict(wire=0, build=0, lint=0, encode=0, other=0)
    nested = dict(build=0, lint=0, encode=0, package_write=0)
    counters = dict.fromkeys(COUNTERS, 0)
    rounding = 0
    for item, elapsed in samples:
        calls, jobs = item["calls_ns"], item["jobs_ns"]
        if calls.keys() != jobs.keys() or set(calls) not in ({"build", "encode"}, {"build", "lint", "encode"}):
            raise ValueError("incomplete file stages")
        wire, write = item["wire_ns"], item["package_write_ns"]
        values = [wire, write, *calls.values(), *jobs.values(), *(v for _, v in item["build_stages_ns"]),
                  *(item[k] for k in COUNTERS)]
        if not all(type(v) is int and v >= 0 for v in values):
            raise ValueError("invalid file stage value")
        # Runner client seconds have four decimal places; daemon jobs have six.
        if write > jobs["build"] + 1_000 or any(jobs[k] > calls[k]+50_500 for k in jobs):
            raise ValueError("daemon interval outside its parent")
        remainder = elapsed - wire - sum(calls.values())
        if remainder < -50_000*(1+len(calls)):
            raise ValueError("stage times exceed file duration")
        rounding += min(0, remainder)
        intervals["other"] += max(0, remainder)
        intervals["wire"] += wire
        nested["package_write"] += write
        for name, duration in calls.items():
            intervals[name] += duration
            nested[name] += jobs[name]
        for k in COUNTERS:
            counters[k] += item[k]
    return dict(intervals_ns=intervals, rounding_ns=rounding, nested_ns=nested, **counters)
