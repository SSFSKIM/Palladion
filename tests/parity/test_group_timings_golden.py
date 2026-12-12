"""The group-timings golden (C3 V10, `goldens/group_timings.json`, for the frame-clock plan's part 1) decodes whole
and holds Manim's own frames: C3's two Succession checks and the part 1 review's three cases at their known values,
and in every case the frame count and the hand-offs keep the release's loop rules. Part 1's helper for a group's
run time and hand-offs is compared with this golden by V1's tests."""
from __future__ import annotations

import json
from pathlib import Path

import numpy as np
import pytest

GOLDEN = json.loads((Path(__file__).resolve().parent / "goldens" / "group_timings.json").read_text())
FIELDS = GOLDEN["member_fields"]
CASES = GOLDEN["cases"]


def member(case, fps, path):
    return dict(zip(FIELDS, case["fps"][str(fps)]["members"][path]))


def by_name(prefix):
    (case,) = [c for c in CASES if c["name"].startswith(prefix)]
    return case


def test_golden_is_whole():
    assert GOLDEN["manim"] == "0.20.1" and FIELDS == ["begin", "finish", "first", "moving", "done", "last"]
    assert len(CASES) > 3000 and not [c for c in CASES if "error" in c]


def test_the_succession_checks_hand_off_where_manim_does():
    nested = by_name("check: Succession(0.1, Succession(0.1, 0.1), 0.1)")
    assert (member(nested, 30, "1")["begin"], member(nested, 30, "1")["finish"]) == (3, 10)  # 7 frames, its own 6
    replace = by_name("check: Succession(23/30")
    assert (member(replace, 30, "1")["begin"], member(replace, 30, "1")["finish"]) == (24, 47)  # one frame late


def test_the_reviews_cases():
    assert by_name("review: LaggedStart of 10 FadeIn")["fps"]["30"]["frames"] == 57
    s = by_name("review: Succession(0.1, 0.2, 0.3)")
    assert [member(s, 30, p)["begin"] for p in "012"] == [-1, 3, 10] and s["fps"]["30"]["frames"] == 19
    s = by_name("review: Succession(0.2, 0.7, 0.15, run_time=0.7)")
    assert [member(s, 30, p)["begin"] for p in "012"] == [-1, 5, 18] and s["fps"]["30"]["frames"] == 21


def test_a_rate_short_of_one_finishes_after_the_loop():
    alone = by_name("a Succession(0.2, 0.3) under 0.8 t alone")
    last = member(alone, 30, "1")
    assert last["finish"] == alone["fps"]["30"]["frames"] and last["done"] == last["finish"]


def paths(node, prefix=""):
    """Every member's index path under a group spec, groups included, depth first."""
    for i, m in enumerate(node["members"]):
        p = f"{prefix}.{i}" if prefix else str(i)
        yield p
        if isinstance(m, dict):
            yield from paths(m, p)


def check_group(node, rows, begin, finish, prefix=""):
    """A group's members against the release's rules, recursively: a Succession begins its first member with
    itself and hands off in one frame (a finish and the next begin on one frame), and finishes its last member
    no later than itself; any other group begins and finishes every member with itself; no member begins after
    its own finish. A leaf that finishes in or after the loop was interpolated there (`finish` interpolates to
    1): its first, moving, done and last frames exist, in order, around its begin and finish."""
    kids = [(f"{prefix}.{i}" if prefix else str(i), m) for i, m in enumerate(node["members"])]
    for p, m in kids:
        r = rows[p]
        b, f = r["begin"], r["finish"]
        assert b is not None and f is not None and b <= f <= finish, (p, b, f, finish)
        if not isinstance(m, dict) and f >= 0:
            ev = [r["first"], r["moving"], r["done"], r["last"]]
            assert None not in ev, (p, ev)
            assert max(b, 0) <= r["first"] <= r["moving"] <= r["done"] <= f <= r["last"], (p, b, ev, f)
    if node["kind"] == "Succession":
        assert rows[kids[0][0]]["begin"] == begin, (kids[0][0], begin)
        for (p, _), (q, _) in zip(kids, kids[1:]):
            assert rows[p]["finish"] == rows[q]["begin"], (p, q)
    else:
        for p, _ in kids:
            assert rows[p]["begin"] == begin and rows[p]["finish"] == finish, (p, begin, finish)
    for p, m in kids:
        if isinstance(m, dict):
            check_group(m, rows, rows[p]["begin"], rows[p]["finish"], p)


@pytest.mark.parametrize("case", CASES, ids=lambda c: c["name"][:40])
def test_frames_and_hand_offs_keep_the_loops_rules(case):
    beside = case["spec"].get("beside") or 0.0
    top = case["spec"]["group"]
    assert sorted(case["fps"], key=int) == ["15", "30", "60"]
    want = set(paths(top))
    for fps, run in case["fps"].items():
        n = run["frames"]
        assert n == len(np.arange(0, max(case["run_time"], beside), 1 / int(fps)))
        assert set(run["members"]) == want
        assert all(len(v) == len(FIELDS) for v in run["members"].values())
        rows = {p: dict(zip(FIELDS, v, strict=True)) for p, v in run["members"].items()}
        for m in rows.values():
            assert all(v is None or -1 <= v <= n for v in m.values())
        check_group(top, rows, -1, n)  # the play finishes its top-level group after the loop, at frame n
