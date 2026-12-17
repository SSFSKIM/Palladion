"""Partition a file's outer duration, without treating the daemon as a separate clock to add."""
import pytest

from perf.c11 import stages, evidence
from perf.c11.test_evidence import case, trial


def report(lint=True):
    build = dict(job="build", seconds=.2, job_seconds=.19, write_seconds=.03,
                 stages=[["typeset", .04], ["layout", .1]])
    encode = dict(job="encode", seconds=1.1, job_seconds=1.09, host_barriers=7,
                  frame_bytes_read_on_cpu=0, bitstream_bytes=35000)
    middle = [dict(job="lint", seconds=.3, job_seconds=.22)] if lint else []
    return dict(builder_seconds=.4, jobs=[build, *middle, encode])


def test_keep_client_and_nested_daemon_intervals_separate_even_on_stalled_take():
    plan, rows = trial(cases=[case(suite="revision", cache="cold-then-revise")])
    for r in rows:
        r.update(first_ns=3_000_000_000, wall_ns=2_000_000_000,
                 file_stages=dict(first=stages.capture(report()), edit=stages.capture(report(False))))
    rows[0]["first_ns"] += 500_000_000
    pair, = evidence.judge(plan, rows)["comparisons"]
    s = pair["control_counters"]["file_stages"]
    assert s["first"]["intervals_ns"] == dict(wire=1_600_000_000, build=800_000_000,
        lint=1_200_000_000, encode=4_400_000_000, other=4_500_000_000)
    assert s["edit"]["intervals_ns"]["lint"] == 0
    assert s["first"]["nested_ns"]["encode"] == 4_360_000_000
    assert s["first"]["nested_ns"]["package_write"] == 120_000_000
    assert rows[0]["file_stages"]["edit"]["build_stages_ns"][0] == ["typeset", 40_000_000]
    assert s["edit"]["host_barriers"] == 28 and s["edit"]["frame_bytes_read_on_cpu"] == 0
    total = sum(sum(phase["intervals_ns"].values()) for phase in s.values())
    assert total == pair["control_counters"]["two_files_delivery"]["elapsed_ns"]
    del rows[-1]["file_stages"]
    with pytest.raises(ValueError, match="incomplete"):
        evidence.judge(plan, rows)
    for r in rows:
        r.pop("file_stages", None)
    assert "file_stages" not in evidence.judge(plan, rows)["comparisons"][0]["control_counters"]


def test_rounded_client_seconds_do_not_invent_negative_elapsed_or_hide_non_nested_jobs():
    d = report()
    d["jobs"][-1]["job_seconds"] = 1.100049
    one = stages.capture(d)
    # The sum of four runner values rounded to .0001 s may exceed the wall clock.
    summary = stages.summarize([(one, 1_999_999_999)])
    assert summary["rounding_ns"] == -1 and summary["intervals_ns"]["other"] == 0
    with pytest.raises(ValueError):
        stages.summarize([(one, 1_990_000_000)])
    for bad in (float("nan"), -1, True, 1.101):
        d["jobs"][-1]["job_seconds"] = bad
        with pytest.raises(ValueError):
            stages.summarize([(stages.capture(d), 3_000_000_000)])
