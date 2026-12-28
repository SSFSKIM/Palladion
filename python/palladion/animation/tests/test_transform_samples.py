"""What a `Transform` takes at its ends where the timeline has changed them before it: the paint as the earlier
plays left it, and its place under what holds it."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline.animation import Animation
from palladion.timeline.tests.wiremodel import Model

from . import golden

FPS = 30


def _fade(a, fill: float, stroke: float | None = None):
    anim = a.animate(run_time=1 / FPS).set_fill(opacity=fill)
    return anim if stroke is None else anim.set_stroke(opacity=stroke)


@pytest.mark.parametrize("fades, fill, stroke", [
    ([], 1.0, 1.0), ([(0.25, None)], 0.25, 1.0), ([(0.25, 0.25)], 0.25, 0.25), ([(0.5, None), (0.25, None)], 0.25, 1.0),
    ([(0.25, None), (0.5, None)], 0.5, 1.0), ([(0.25, None), (1.0, None)], 1.0, 1.0)],
    ids=["none", "the fill", "fill and stroke", "twice", "twice, up", "and back"])
def test_the_paint_a_later_change_starts_from_is_what_the_plays_before_left(fades, fill, stroke, pld_ir, tmp_path) -> None:
    """`a` into `b`, `fades` of it, a change played backwards, which ends at the look `a` had when it began, and a
    change into a circle drawn at node opacity 0.5 and opaque in paint."""
    from palladion.rate import smooth

    a, b, c, d = P.Square(key="a"), P.Circle(), P.Triangle(), P.Circle()
    for h in (a, b, c, d):
        h.set_fill(opacity=1.0)
        h.set_stroke(opacity=1.0)
    d.node.opacity = 0.5
    scene = Scene(fps=FPS)
    scene.add(a)
    scene.timeline = Sequential(
        Wait(1 / FPS), P.Transform(a, b), *(_fade(a, *f) for f in fades),
        P.Transform(a, c, reverse_rate_function=True, key="back"), P.Transform(a, d, key="last"), Wait(1 / FPS))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for f in range(31):
        for name, to, r in (("back", 1.0, float(smooth(1 - f / 30))), ("last", 0.5, float(smooth(f / 30)))):
            if (name, f) != ("back", 30):  # its last frame is the first of what comes after it
                want = [(1 - r) * x + r * to for x in (fill, stroke)]
                assert ev.style("a", ev.spans[name][0] + f)[[3, 7]] == pytest.approx(want, abs=golden.TOL), (name, f)


class _Once(Animation):
    """Brings `handle` on in `source`'s slot at its start, and says so once: a second ask of
    `replaces` answers nothing (the compile's frozen answer is the one that counts)."""

    def __init__(self, handle, source):
        super().__init__(source, handle, run_time=1 / FPS)
        self.pairs = [(handle, source)]

    def replaces(self):
        pairs, self.pairs = self.pairs, []
        return pairs


def test_a_target_another_item_shows_by_a_replacement_asked_once_is_not_kept_hidden() -> None:
    """The target `b` is brought on by a later item through its `replaces`, which answers once: `b` stays where
    that item puts it, beside `x`, its source, in the scene."""
    a, b, x = P.Square(), P.Circle(), P.Triangle()
    a.node.key, b.node.key, x.node.key = "a", "b", "x"
    scene = Scene(fps=FPS)
    scene.add(a, x)
    scene.timeline = Sequential(P.Transform(a, b, key="t"), _Once(b, x))
    model = Model(scene.to_wire())
    assert model.parents[model.node("b")] == model.parents[model.node("x")]
