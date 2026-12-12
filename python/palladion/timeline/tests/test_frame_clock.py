"""`Scene(frame_clock="manim")` (C3's frame-clock plan, part 1; owner V3): the option, Manim's
counts for the root children, the declaration pass and its reads, F2's refusals, F1's alpha
and the guard. Each refusal's remedy is applied as worded and built."""

from __future__ import annotations

import re

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.mobject.handle import Mobject


def _compiler(monkeypatch, scene):
    """The compiler of `scene`'s build, as the emitter's planning hook sees it."""
    got: list = []
    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(lambda compiler, _reached: got.append(compiler)))
    scene.to_wire()
    return got[-1]


# -- the option ---------------------------------------------------------------------------

def test_the_option_is_exact_by_default_and_any_other_value_is_refused(monkeypatch) -> None:
    assert TL.Scene(fps=30).frame_clock == "exact"
    assert TL.Scene(fps=30, frame_clock="manim").frame_clock == "manim"
    with pytest.raises(ValueError, match=re.escape("Scene(frame_clock='Manim'): frame_clock is one of 'exact', "
                                                   "'manim'")):
        TL.Scene(fps=30, frame_clock="Manim")
    for clock in ("exact", "manim"):
        s = TL.Scene(fps=30, frame_clock=clock)
        s.timeline = TL.Sequential(P.FadeIn(P.Square()))
        assert _compiler(monkeypatch, s).frame_clock == clock


def test_wait_takes_manims_frozen_frame() -> None:
    assert TL.Wait(1).frozen_frame is None
    assert TL.Wait(1, frozen_frame=True).frozen_frame is True
    assert TL.Wait(1, frozen_frame=False).frozen_frame is False
    with pytest.raises(TypeError, match=re.escape("Wait(frozen_frame=1): True, False or None")):
        TL.Wait(1, frozen_frame=1)


@pytest.mark.parametrize("frozen", [True, False])
def test_frozen_frame_under_the_default_clock_is_refused_and_the_remedy_builds(frozen) -> None:
    """B8: never accepted and ignored. The remedy as worded: the option set, the same timeline."""
    def scene(**kw):
        s = TL.Scene(fps=30, **kw)
        s.timeline = TL.Sequential(P.FadeIn(P.Square()), TL.Wait(1, frozen_frame=frozen))
        return s

    with pytest.raises(ValueError, match=r"^Wait\(frozen_frame=" + str(frozen) + r"\) at .*test_frame_clock\.py:\d+: "
                       + re.escape("`Wait(frozen_frame=...)` takes effect only under Manim's frame clock; this scene "
                                   "uses the default clock. Set `Scene(frame_clock=\"manim\")`.") + "$"):
        scene().to_wire()
    scene(frame_clock="manim").to_wire()
