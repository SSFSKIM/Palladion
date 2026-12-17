"""What a `Transform` samples at its ends, and what it keeps of its target, where the
timeline has written clips before it (C3 AD15): a later morph of a source reads the paint
the earlier results hold when it starts, the clips of the animations played on them
included, and the target a morph reads but never shows is kept by what the compile
resolves (`Compiler.replacements`, `Compiler.lens`), not by the items' own methods.

These build the package and read its wire; none needs the engine."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.morph import Transform
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline.animation import Animation
from palladion.timeline.tests.wiremodel import Model

FPS = 30


def _fade(a, fill: float, stroke: float | None = None):
    """One animation of the results `a` stands for, setting its fill opacity (and its stroke's)."""
    anim = a.animate(run_time=1 / FPS).set_fill(opacity=fill)
    return anim if stroke is None else anim.set_stroke(opacity=stroke)


def _chain(*fades) -> Scene:
    """`a` into `b`, each of `fades` played on `a` (the results), a reversed transform that
    ends back at the source's shape, and a transform of what it stands for into `d`, drawn at
    node opacity 0.5 and opaque in paint. `fades` are `(fill, stroke)` opacities."""
    a, b, c, d = P.Square(), P.Circle(), P.Triangle(), P.Circle()
    for h in (a, b, c, d):
        h.set_fill(opacity=1.0)
        h.set_stroke(opacity=1.0)
    d.node.opacity = 0.5
    scene = Scene(fps=FPS)
    scene.add(a)
    scene.timeline = Sequential(
        Wait(1 / FPS), Transform(a, b), *(_fade(a, *f) for f in fades),
        Transform(a, c, reverse_rate_function=True), Transform(a, d), Wait(1 / FPS))
    return scene


# The last transform's source paints (fill, stroke) as the earlier results hold them when it
# starts. Against the target's (1, 1) at node opacity 0.5, the morph node's one opacity draws
# Manim's alpha only where fill and stroke keep one ratio between the ends; where they do not
# the morph is refused, naming the two ends' paint.
NO_RATIO = r"keep no one ratio \(fill {fill}\d* to 1\.0, stroke 1\.0 to 1\.0\)"


def test_a_result_held_at_its_paint_morphs_on_where_nothing_changed_it() -> None:
    _chain().to_wire()


def test_a_fill_faded_on_the_results_is_the_paint_a_later_morph_starts_from() -> None:
    """The fade is written on the first transform's result, which the reversed transform then
    takes as its source and gives back at its end: the last transform starts from the faded
    fill, not the one the first bake held."""
    with pytest.raises(NotImplementedError, match=NO_RATIO.format(fill=r"0\.25")):
        _chain((0.25, None)).to_wire()


def test_a_fade_of_fill_and_stroke_in_one_ratio_builds() -> None:
    _chain((0.25, 0.25)).to_wire()


@pytest.mark.parametrize("fades, fill", [([(0.5, None), (0.25, None)], r"0\.25"),
                                         ([(0.25, None), (0.5, None)], r"0\.5")])
def test_the_last_fade_before_the_morph_is_the_paint_it_starts_from(fades, fill) -> None:
    with pytest.raises(NotImplementedError, match=NO_RATIO.format(fill=fill)):
        _chain(*fades).to_wire()


def test_a_fade_undone_before_the_morph_builds() -> None:
    _chain((0.25, None), (1.0, None)).to_wire()


# -- the target a morph reads and never shows ------------------------------------------------
def test_a_clip_on_a_target_paint_property_is_refused_by_name() -> None:
    """The target holds still while the play runs: a clip written on its node directly is
    refused whatever property it writes, as the node's clips name it."""
    a, b = P.Square(), P.Circle()
    scene = Scene(fps=FPS)
    scene.add(a)
    scene.timeline = Sequential(Transform(a, b))
    b.node.tween("fill_opacity", to=0.5, during=scene.core.beat(1))
    with pytest.raises(NotImplementedError, match=r"TRANSFORM_TARGET_CLIP.*\(fill_opacity\)"):
        scene.to_wire()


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
    """The morph's target `b` is brought on by a later item through its `replaces`, which
    answers once. The morph keeps a target hidden only where nothing shows it, and reads what
    is shown from the compile's one answer, so `b` stays where that item puts it: beside `x`,
    its source, in the scene."""
    a, b, x = P.Square(), P.Circle(), P.Triangle()
    a.node.key, b.node.key, x.node.key = "a", "b", "x"
    scene = Scene(fps=FPS)
    scene.add(a, x)
    scene.timeline = Sequential(Transform(a, b, key="t"), _Once(b, x))
    model = Model(scene.to_wire())
    assert model.parents[model.node("b")] == model.parents[model.node("x")]
