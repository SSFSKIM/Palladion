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


@pytest.mark.parametrize("case", CASES, ids=lambda c: c["name"][:40])
def test_frames_and_hand_offs_keep_the_loops_rules(case):
    beside = case["spec"].get("beside") or 0.0
    top = case["spec"]["group"]
    for fps, run in case["fps"].items():
        n = run["frames"]
        assert n == len(np.arange(0, max(case["run_time"], beside), 1 / int(fps)))
        rows = {p: dict(zip(FIELDS, v)) for p, v in run["members"].items()}
        for m in rows.values():
            assert all(v is None or -1 <= v <= n for v in m.values())
        if top["kind"] == "Succession":
            tops = [rows[str(i)] for i in range(len(top["members"]))]
            for a, b in zip(tops, tops[1:]):
                assert a["finish"] == b["begin"]  # a hand-off is one frame: the finish and the next begin
        else:
            for i in range(len(top["members"])):
                assert rows[str(i)]["begin"] == -1  # begun with the group
