"""The table of live copies (`animation.live_copies`) read back against V10's records of the
pinned release (`tests/parity/goldens/live_copies.json`): for each row, the copies whose
updaters run in a frame, in order, at top level and as a member of an `AnimationGroup`; and
whether the class's finish resumes its object."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

from palladion.animation import live_copies as LC

GOLDEN = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" /
                     "live_copies.json").read_text())
# Manim 0.20.1's introducers among the table's classes (`introducer=True` in each class's
# constructor): an `AnimationGroup` leaves an introducer's object out of the group it suspends.
INTRODUCERS = {"FadeIn", "Create", "Write", "GrowFromCenter", "GrowFromEdge", "GrowFromPoint", "GrowArrow"}
# The fixture's class names (`live_copies.py`'s rows) for the table's.
RECORDED = {"_MethodAnimation": "animate.shift", "Transform": "Transform:given"}


def _record(cls: str, placement: str) -> dict:
    (rec,) = [r for r in GOLDEN["cases"] if r["row"] == {"class": RECORDED.get(cls, cls), "placement": placement,
                                                           "variant": "default" if cls != "Wait" else
                                                           "nonstatic_wait"}]
    return rec


def _named(cls: str, attributes: list) -> list:
    """The fixture's roles for a row's copies: a copy of `FadeTransform`'s group holds the
    object's at index 0."""
    return [f"{a}[0]" for a in attributes] if LC.TABLE[cls].group else attributes


def _copies(rec: dict, frame: int) -> list:
    return [c["role"] for c in rec["calls"] if c["updater"] == "A1" and c["phase"] == "frame" and c["frame"] == frame
            and c["role"] != "self" and not c["role"].startswith("scene:")]


@pytest.mark.parametrize("cls", sorted(LC.TABLE))
def test_a_rows_copies_are_the_ones_called_at_top_level_in_order(cls):
    rec = _record(cls, "top")
    want = _named(cls, [a for a, _, made in LC.TABLE[cls].copies if made != "given"])  # the target carries none
    for f in range(rec["frames"]):
        assert _copies(rec, f) == want, (cls, f)


@pytest.mark.parametrize("cls", sorted(c for c in LC.TABLE if c != "Wait"))
def test_in_a_group_only_the_copies_made_before_its_suspension_are_live(cls):
    """An `AnimationGroup` suspends its group before its members begin, so a copy made at begin is
    born suspended unless the member is an introducer (its object is not in the group); one made at
    construction is live, and so is the target's copy made of it at begin. No copy is called on the
    group's first frame (its masks are the previous frame's)."""
    rec = _record(cls, "group")
    row = LC.TABLE[cls]
    early = {a for a, _, made in row.copies if made == "construction"}
    want = _named(cls, [a for a, kind, made in row.copies if made != "given" and (
        cls in INTRODUCERS or a in early or kind == "target_copy" and "target_mobject" in early)])
    assert _copies(rec, 0) == []
    for f in range(1, rec["frames"]):
        assert _copies(rec, f) == want, (cls, f)


@pytest.mark.parametrize("cls", sorted(c for c in LC.TABLE if c != "FocusOn"))  # FocusOn's object is its own dot
def test_a_suspending_rows_finish_resumes_its_object(cls):
    rec = _record(cls, "top")
    resumed = any(c["phase"] == "resume" and c["role"] == "self" for c in rec["calls"] if c["updater"] == "A1")
    assert resumed == LC.TABLE[cls].suspends, cls


def test_every_unbound_class_is_recorded_and_off_the_table():
    classes = {r["row"]["class"] for r in GOLDEN["cases"]}
    for cls in LC.UNBOUND:
        assert cls not in LC.TABLE
        assert cls in classes, cls


def test_a_resume_of_fadetransforms_group_calls_the_object_twice():
    """Its group's `resume_updating` resumes the object (one round), then updates the group's
    whole family (a second)."""
    rec = _record("FadeTransform", "top")
    assert [c["role"] for c in rec["calls"] if c["updater"] == "A1" and c["phase"] == "resume"] == ["self", "self"]
