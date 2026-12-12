"""The frame-clock golden (C3 V10, `goldens/frame_clock.json`, for the frame-clock plan's part 1) decodes
whole, its frame counts are Manim's, and it shows what the plan's run scripts printed
(`docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/snap.out`, `succession.out`). V3's tests hold
the compile under `Scene(frame_clock="manim")` to it."""
from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

GOLDEN = json.loads((Path(__file__).resolve().parent / "goldens" / "frame_clock.json").read_text())
T = 1 / 30


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def centres(run, member=0) -> np.ndarray:
    """The watched member's centre (x, y) at each read: every frame of the play, then the read after it."""
    pts = run["points"][member]
    frames = [decode(f) for f in pts] if isinstance(pts, list) else list(decode(pts))
    return np.array([[(f[:, 0].min() + f[:, 0].max()) / 2, (f[:, 1].min() + f[:, 1].max()) / 2] for f in frames])


def by_name(prefix: str) -> list:
    return [c for c in GOLDEN["cases"] if c["name"].startswith(prefix)]


# The cases the plan names, fixed here and not read from the golden, so a case dropped from the file fails.
NAMED = ("snap: an undecorated f(t) = t under", "snap: an undecorated f(t) = t*t under",
         "succession: a 0.11 s and a 0.14 s linear member in a 0.25 s play, group rate linear",
         "succession: a 0.11 s and a 0.14 s linear member in a 0.25 s play, group rate smooth",
         "subframe:", "lagged:", "succession_one_object (builders share", "succession_one_object (builder snap",
         "succession_one_object (absolute")


@pytest.mark.parametrize("prefix", NAMED)
def test_each_named_case_is_present_once(prefix):
    assert len(by_name(prefix)) == 1, prefix


@pytest.mark.parametrize("case", GOLDEN["cases"], ids=lambda c: c["name"][:50])
def test_case_decodes_and_counts_are_manims(case):
    assert GOLDEN["manim"] == "0.20.1" and case["fps"] == 30
    assert len(case["runs"]) == len(case["plays"])
    clock = 0.0
    for run in case["runs"]:
        rows, units = run["frames"] + 1, sum(run["members"])
        assert len(run["members"]) == len(case["watch"]) and all(m >= 1 for m in run["members"])
        assert len(run["points"]) == units
        for p in run["points"]:
            frames = [decode(f) for f in p] if isinstance(p, list) else list(decode(p))
            assert len(frames) == rows
            assert all(f.ndim == 2 and f.shape[1] == 3 and np.isfinite(f).all() for f in frames)
        style = decode(run["style"])
        assert style.shape == (rows, units, 9) and np.isfinite(style).all()
        assert len(run["present"]) == rows and all(len(r) == units for r in run["present"])  # per family member
        assert len(run["calls"]) == rows
        steps = len(np.arange(0, max(run["run_time"], T), T))
        # a play steps np.arange's count, one frame written a step; a static wait steps none and writes
        # int(d / (1/fps)) frozen frames at once
        assert run["written"] == (run["frames"] if run["frames"] else int(max(run["run_time"], T) / T))
        assert run["frames"] in (0, steps)
        clock += run["written"] * T
        assert abs(run["time"] - clock) < 1e-9


@pytest.mark.parametrize("case", by_name("snap"), ids=lambda c: c["name"][:30])
def test_snap_overshoots_in_the_play_and_shows_f1_after(case):
    x = centres(case["runs"][0])[:, 0]
    assert case["runs"][0]["frames"] == 8 and case["runs"][1]["written"] == 3
    last = {"t": 1.166667, "t*t": 1.361111}["t*t" if "t*t" in case["name"] else "t"]
    assert round(x[7], 6) == last  # snap.out: the play's last frame, alpha 7/30/0.2 unclipped
    assert x[8] == 1.0 and np.all(centres(case["runs"][1])[:, 0] == 1.0)


# succession.out: Manim's (x of a, x of b) at frames 0..8, 8 the next play's first frame
SUCCESSION = {
    "linear": [(0.0, 0.0), (0.303030303, 0.0), (0.606060606, 0.0), (0.909090909, 0.0), (1.0, 0.166666667),
               (1.0, 0.404761905), (1.0, 0.642857143), (1.0, 0.880952381), (1.0, 1.0)],
    "smooth": [(0.0, 0.0), (0.041997566, 0.0), (0.188216746, 0.0), (0.604105859, 0.0), (1.0, 0.256590111),
               (1.0, 0.724569864), (1.0, 0.926275608), (1.0, 0.988668179), (1.0, 1.0)],
}


@pytest.mark.parametrize("rate", sorted(SUCCESSION))
def test_succession_is_the_run_scripts(rate):
    case, = [c for c in by_name("succession:") if c["name"].endswith(f"group rate {rate}")]
    run = case["runs"][0]
    got = np.stack([centres(run, 0)[:, 0], centres(run, 1)[:, 0]], axis=1)
    assert np.allclose(got, SUCCESSION[rate], atol=5e-10, rtol=0)


def test_subframe_plays_and_waits_are_one_frame():
    case, = by_name("subframe")
    play, static, live, group = case["runs"]
    assert (play["written"], static["written"], live["written"]) == (1, 1, 1)
    assert (play["frames"], static["frames"], live["frames"]) == (1, 0, 1)
    assert np.allclose(centres(group, 0)[:, 1], 1.0)  # the zero-length member's end from the first frame


def test_lagged_members_move_as_manims_clock_says():
    """Each member's alpha is clip(alpha_group * 1.6 - start, 0, 1) at alpha_group = k/30/0.55 (and 1 after the
    play), so the three dots start, overlap and end apart; a motionless record fails here."""
    case, = by_name("lagged:")
    run = case["runs"][0]
    ag = np.array([k * T / 0.55 for k in range(17)] + [1.0])
    want = np.clip(ag[:, None] * 1.6 - np.array([0.0, 0.3, 0.6])[None, :], 0.0, 1.0)
    got = np.stack([centres(run, m)[:, 0] for m in range(3)], axis=1)
    assert run["frames"] == 17 and np.allclose(got, want, atol=1e-9, rtol=0)
    assert got[0].tolist() == [0.0, 0.0, 0.0] and np.allclose(got[-1], 1.0) and got[8, 0] > got[8, 1] > got[8, 2]


def test_two_members_on_one_object():
    shared, built = by_name("succession_one_object (builders share"), by_name("succession_one_object (builder snap")
    absolute, = by_name("succession_one_object (absolute")
    s, b = centres(shared[0]["runs"][0]), centres(built[0]["runs"][0])
    assert np.allclose(s[:, 0], 0.0) and np.allclose(s[4:, 1], 1.0)  # both members hold the second's target
    # frame 3 (0.1 s) is in the first member; frame 4 (0.1333 s) in the second, which starts at (1, 0)
    s4 = (4 * T - 0.13) / 0.12
    assert np.allclose(b[3], (0.1 / 0.13, 0.0)) and np.allclose(b[4], (1 - s4, s4))
    assert np.allclose(b[-1], (0.0, 1.0))  # the second undoes the first's shift
    # the acceptance case: the same windows, values set by places, not by the builder
    assert np.allclose(centres(absolute["runs"][0]), b)
