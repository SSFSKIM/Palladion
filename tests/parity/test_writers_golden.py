"""The writers golden (C3 V10, `goldens/writers.json`, for the frame-clock plan's part 1 and its partition of
several writers of one object; grammar from V1's page) decodes whole, holds every case of its grammar, its frame
counts are Manim's, and it shows the release's behaviours the partition rests on. Part 1's tests compare the
compile under `Scene(frame_clock="manim")` with it."""
from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

GOLDEN = json.loads((Path(__file__).resolve().parent / "goldens" / "writers.json").read_text())
CASES = {c["name"]: c for c in GOLDEN["cases"]}

# The grammar, fixed here and not read from the file, so a case missing from the golden fails.
PAIRS = ("Create + FadeOut", "FadeIn + animate", "FadeOut + animate", "FadeIn + FadeOut", "animate + animate",
         "animate on the parent + animate on a child", "FadeIn + MoveAlongPath", "FadeOut + MoveAlongPath",
         "Rotate + animate", "FadeOut + FadeOut", "Indicate + animate", "FadeIn + Indicate", "Write + animate")
PLACEMENTS = ("(i) both top-level, X shorter than the play", "(ii) X top-level, Y a Succession member after a Wait",
              "(iii) Y top-level, X a Succession member after a Wait",
              "(iv) X top-level, Y a member of a lag-1 AnimationGroup after a Wait")
DEFAULT, VARIANTS = "off the grid, smooth", ("on the grid, smooth", "off the grid, unclamped linear")
ORDERS = ("as listed", "reversed")
CHANGESPEED = {r: f"ChangeSpeed around an .animate writer ({r}), shorter than its play (a Wait makes the play 1 s)"
               for r in ("smooth", "linear")}


def names():
    out = list(CHANGESPEED.values())
    for pair in PAIRS:
        for order in ORDERS:
            out += [f"{pair} | {p} | {DEFAULT} | {order}" for p in PLACEMENTS]
            out += [f"{pair} | {PLACEMENTS[0]} | {v} | {order}" for v in VARIANTS]
    return out


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def duration(node) -> float:
    """A spec node's run time as the release builds it: a writer's own, a Succession's or a lag-1 group's sum."""
    if "wait" in node:
        return node["wait"]
    if "w" in node:
        return node["run_time"]
    return sum(duration(m) for m in node["members"])


def values(name, fps=30) -> np.ndarray:
    return decode(CASES[name]["fps"][str(fps)]["values"])


def test_golden_holds_exactly_the_grammar():
    assert GOLDEN["manim"] == "0.20.1"
    assert sorted(CASES) == sorted(names()) and len(GOLDEN["cases"]) == len(names()) == 158
    assert not [c for c in GOLDEN["cases"] if "error" in c]


@pytest.mark.parametrize("name", names(), ids=lambda n: n[:60])
def test_case_decodes_and_counts_are_manims(name):
    case = CASES[name]
    assert "30" in case["fps"] and set(case["fps"]) <= {"15", "30", "60"}
    run_time = max(duration(n) for n in case["spec"]["top"])
    if name in CHANGESPEED.values():
        run_time = 1.0  # the Wait beside it is longer than the ChangeSpeed
    for fps, run in case["fps"].items():
        n = run["frames"]
        assert n == len(np.arange(0, run_time, 1 / int(fps)))
        v = decode(run["values"])
        assert v.shape == (n + 1, 4) and np.isfinite(v).all()


def test_some_cases_hold_15_and_60_fps():
    assert sum(1 for c in GOLDEN["cases"] if set(c["fps"]) == {"15", "30", "60"}) == 40


def test_two_top_level_builders_share_one_target_and_the_later_listed_sets_the_object():
    """X (RIGHT, opacity 0.9, built first) and Y (UP, opacity 0.2, built second) share Y's target, and the
    later-listed writes the whole object each frame: as listed, x never moves; reversed, X is the later-listed and
    the last built, so both end at X's target."""
    built = values(f"animate + animate | {PLACEMENTS[0]} | {DEFAULT} | as listed")
    assert np.all(built[:, 0] == 0.0) and np.allclose(built[-1], (0.0, 0.5, 0.0, 0.2))
    rev = values(f"animate + animate | {PLACEMENTS[0]} | {DEFAULT} | reversed")
    assert np.all(rev[:, 1] == 0.0) and np.allclose(rev[-1], (0.5, 0.0, 0.0, 0.9))


def test_a_parents_builder_writes_the_childs_whole_state():
    v = values(f"animate on the parent + animate on a child | {PLACEMENTS[0]} | {DEFAULT} | as listed")
    assert np.all(v[:, 0] == 0.0) and np.allclose(v[-1], (0.0, 0.5, 0.0, 0.2))


def test_an_unclamped_rate_overshoots_in_the_play_and_the_finish_shows_its_end():
    v = values(f"animate + animate | {PLACEMENTS[0]} | off the grid, unclamped linear | reversed")
    assert v[-2, 0] > 0.9 and np.allclose(v[-1], (0.5, 0.0, 0.0, 0.9))


@pytest.mark.parametrize("rate", ["smooth", "linear"])
def test_a_changespeed_shorter_than_its_play_draws_its_begin_state_after_its_end(rate):
    """From its end to the play's end the begin state; at row N the finish's value, which the inner rate decides:
    `smooth(1)` is the int 1 and `np.piecewise` truncates the end to 0 (the begin state), `linear(1)` the float 1.0
    and row N shows alpha 1 (x = 1)."""
    v = values(CHANGESPEED[rate])
    assert v[:, 0].max() > 0.5  # it moves inside its own run
    assert np.allclose(v[15:-1, :], v[0])  # from its end to the play's end, its begin state
    assert np.allclose(v[-1], v[0] if rate == "smooth" else (1.0, 0.0, 0.0, 0.5))
