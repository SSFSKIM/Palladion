"""The table of live copies (C3 V10 records it, V5's rows and record; `goldens/live_copies.json`)
decodes whole, and its check rows hold: a closure-state updater runs once per live copy per
frame at top level (`AD13`). The emitter's tests that read the table are V5's."""
from __future__ import annotations

import json
from pathlib import Path

import pytest


LIVE_COPIES = json.loads((Path(__file__).resolve().parent / "goldens" / "live_copies.json").read_text())
PHASES = {"frame", "finish", "resume", "after_loop", "wait_entry"}


def test_the_table_of_live_copies_holds_its_rows():
    rows = LIVE_COPIES["cases"]
    assert LIVE_COPIES["manim"] == "0.20.1"
    keys = {(r["row"]["class"], r["row"]["placement"], r["row"]["variant"]) for r in rows}
    assert len(keys) == len(rows)
    for r in rows:
        assert r["release"] == "manim 0.20.1" and r["fps"] == 10 and r["run_time"] == 1.0
        assert all(c["phase"] in PHASES for c in r["calls"]), r["row"]
        assert all(c["updater"] in ("A1", "A2", "C1", "C2", "C3") for c in r["calls"])


@pytest.mark.parametrize("cls,want", [("Create", 1), ("animate.shift", 3), ("FadeOut", 3), ("Indicate", 3),
                                      ("FadeIn", 2)])
def test_a_state_function_runs_once_per_live_copy_at_top_level(cls, want):
    """The check rows (`AD13`): the closure-state updater C1's calls in each frame after the first."""
    (rec,) = [r for r in LIVE_COPIES["cases"] if r["row"] == {"class": cls, "placement": "top", "variant": "default"}]
    per = [0] * rec["frames"]
    for c in rec["calls"]:
        if c["updater"] == "C1" and c["phase"] == "frame":
            per[c["frame"]] += 1
    assert per[1:] == [want] * (rec["frames"] - 1)


def _anim_roles(cls: str, frame: int = 5) -> list:
    (rec,) = [r for r in LIVE_COPIES["cases"] if r["row"] == {"class": cls, "placement": "top", "variant": "default"}]
    return sorted(c["role"] for c in rec["calls"] if c["updater"] == "C1" and c["phase"] == "frame"
                  and c["frame"] == frame and c["role"] != "self" and not c["role"].startswith("scene:"))


def test_roles_name_the_copy_that_holds_the_call():
    """An animation's call is labelled by the attribute that holds its copy, never as the scene's
    (`self`): Write's two copies, FadeTransform's two family members, and TransformFromCopy's
    target, which is the square itself."""
    assert _anim_roles("Write") == ["outline", "starting_mobject"]
    assert _anim_roles("FadeTransform") == ["ending_mobject[0]", "starting_mobject[0]"]
    assert "target_mobject" in _anim_roles("TransformFromCopy")
    assert not any(c["role"].startswith("animation:") for r in LIVE_COPIES["cases"] for c in r["calls"])


def test_is_sq_marks_the_calls_on_the_square_itself():
    """`is_sq` is true on the scene's `self` calls and on TransformFromCopy's `target_mobject` calls
    (the square itself, a second time a frame), false on every copy and every other scene object."""
    for r in LIVE_COPIES["cases"]:
        for c in r["calls"]:
            on_sq = c["role"] == "self" or (r["row"]["class"] == "TransformFromCopy" and c["role"] == "target_mobject")
            assert c["is_sq"] is on_sq, (r["row"], c)
