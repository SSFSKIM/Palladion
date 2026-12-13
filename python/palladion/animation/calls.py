"""The producer of Manim's calls under `Scene(frame_clock="manim")` (head 2's cuts C2–C5): the
release's order executed on concrete numbers, which `schedule.Schedule.frame_calls` reads under
that clock. A stub until head 2 builds it."""

from __future__ import annotations


def produce_frame(schedule, frame: int) -> list:
    """Every `(run, call)` Manim makes at `frame` under its frame clock (`schedule.Call`), in
    `seq` order."""
    raise NotImplementedError("the calls under Manim's frame clock are its producer's, not built yet")
