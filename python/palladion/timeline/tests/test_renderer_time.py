"""Manim's `self.renderer.time`: `scene.renderer` raises MANIM_IDIOM naming the form, and the
form as worded (the time kept in the script) gives the frames the build plays."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import timeline as TL
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.handle import Mobject


@pytest.mark.parametrize("name", ["renderer", "time"])
def test_scene_renderer_is_refused_naming_the_time_kept_in_the_script(name) -> None:
    s = TL.Scene(fps=30, frame_clock="manim")
    with pytest.raises(DiagnosticError) as info:
        getattr(s, name)
    e = info.value
    assert e.code == "MANIM_IDIOM" and isinstance(e, AttributeError) and e.file == __file__
    assert "len(np.arange(0, run_time, 1 / fps)) / fps" in str(e) and "int(d / (1 / fps)) / fps" in str(e)
    assert "raised to one frame" in str(e) and "`frozen_frame=True`" in str(e)
    assert "zero-length" in str(e)
    assert not hasattr(s, name)  # a probe sees it absent


def test_the_time_kept_as_worded_is_where_the_build_starts_each_play(monkeypatch) -> None:
    """Each play and wait advances the script's time by the frames the remedy counts, and the
    build starts the next one at that frame (Manim's `renderer.time` after it)."""
    fps = 30
    d = P.Dot()
    s = TL.Scene(fps=fps, frame_clock="manim")
    s.add(d)
    plays = [d.animate(run_time=r).shift(P.RIGHT) for r in (23 / 30, 0.01, 46 / 30)]
    # a static wait, one shorter than a frame (raised to one), and one `frozen_frame=False` makes a play
    waits = [TL.Wait(4.1), TL.Wait(0.01), TL.Wait(0.55, frozen_frame=False)]
    items = [P.Add(P.Dot()), plays[0], waits[0], plays[1], TL.Wait(0), waits[1], plays[2], waits[2]]
    s.timeline = TL.Sequential(*items)
    got: list = []
    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(lambda compiler, _reached: got.append(compiler)))
    s.to_wire()
    c = got[-1]
    time = 0.0  # the remedy, as worded: only short positive durations round up to one frame
    for item in items:
        assert c.first_frame(item) == round(time * fps)
        if item.run_time == 0:
            continue
        r = max(item.run_time, 1 / fps)
        if isinstance(item, TL.Wait) and item.frozen_frame is not False:  # no time-based updater here: static
            time += int(r / (1 / fps)) / fps
        else:
            time += len(np.arange(0, r, 1 / fps)) / fps
    assert round(time * fps) == sum(c.frames(item) for item in items if item.run_time > 0)
    assert c.frames(waits[1]) == 1  # `int(0.01 / (1 / 30))` is 0: the raise is what counts it
