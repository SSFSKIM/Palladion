"""Manim's `self.renderer.time`: `scene.renderer` raises MANIM_IDIOM naming the form, and the
form as worded (the time kept in the script) gives the frames the build plays."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import timeline as TL
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.handle import Mobject


def test_scene_renderer_is_refused_naming_the_time_kept_in_the_script() -> None:
    s = TL.Scene(fps=30, frame_clock="manim")
    with pytest.raises(DiagnosticError) as info:
        s.renderer.time
    e = info.value
    assert e.code == "MANIM_IDIOM" and isinstance(e, AttributeError) and e.file == __file__
    assert "len(np.arange(0, run_time, 1 / fps)) / fps" in str(e) and "int(d / (1 / fps)) / fps" in str(e)
    assert not hasattr(s, "renderer")  # a probe sees it absent


def test_the_time_kept_as_worded_is_where_the_build_starts_each_play(monkeypatch) -> None:
    """Each play and wait advances the script's time by the frames the remedy counts, and the
    build starts the next one at that frame (Manim's `renderer.time` after it)."""
    fps = 30
    d = P.Dot()
    s = TL.Scene(fps=fps, frame_clock="manim")
    s.add(d)
    plays = [d.animate(run_time=r).shift(P.RIGHT) for r in (23 / 30, 0.01, 46 / 30)]
    wait = TL.Wait(4.1)
    items = [plays[0], wait, plays[1], plays[2]]
    s.timeline = TL.Sequential(*items)
    got: list = []
    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(lambda compiler, _reached: got.append(compiler)))
    s.to_wire()
    c = got[-1]
    time = 0.0  # the remedy, as worded
    for item in items:
        assert c.first_frame(item) == round(time * fps)
        if isinstance(item, TL.Wait):  # nothing here has a time-based updater: a static wait
            time += int(item.run_time / (1 / fps)) / fps
        else:
            time += len(np.arange(0, max(item.run_time, 1 / fps), 1 / fps)) / fps
    assert round(time * fps) == sum(c.frames(item) for item in items)
