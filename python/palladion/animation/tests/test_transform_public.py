"""The public `Transform` (C3 AD15): `from palladion import *` gives the persistent morph of
`palladion.morph`, not the idiom that named `ReplacementTransform`.

After `Transform(a, b)` it is `a` that is on the screen, in `b`'s shape: a later action
written on `a` moves it, and `b` stays an object of its own that the morph never shows and
that nothing done to `a` edits."""

from __future__ import annotations

import numpy as np

import palladion
from palladion.animation.tests import golden

FPS = 10


def test_the_vocabulary_gives_the_persistent_morph() -> None:
    from palladion import animation, morph

    assert palladion.Transform is morph.Transform is animation.Transform
    assert "Transform" in palladion.__all__ and "Transform" in animation.__all__
    ns: dict = {}
    exec("from palladion import *", ns)
    assert ns["Transform"] is morph.Transform
    t = palladion.Transform(palladion.Square(), palladion.Circle())  # constructs: no MANIM_IDIOM
    assert isinstance(t, morph.Transform) and not isinstance(t, palladion.ReplacementTransform)
    # Manim's flag that makes it the replacing form gives that form
    r = palladion.Transform(palladion.Square(), palladion.Circle(), replace_mobject_with_target_in_scene=True)
    assert isinstance(r, palladion.ReplacementTransform)


def _box(points: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Centre and size of the control points' bounding box."""
    lo, hi = points.min(axis=0), points.max(axis=0)
    return (lo + hi) / 2, hi - lo


def test_an_action_on_the_source_moves_its_new_shape_and_the_target_stays_independent(pld_ir, tmp_path) -> None:
    """Square `a` into circle `b` (two units right of it), then `a.animate.shift(UP)`. `b` is not
    on screen until it is faded in, and then it stands where it was authored, untouched by
    the shift of `a`; its own later move leaves `a` where `a`'s move left it."""
    from palladion import DOWN, RIGHT, UP, Circle, FadeIn, Square, Transform
    from palladion.timeline import Scene, Sequential, Wait

    a, b = Square(), Circle().shift(2 * RIGHT)
    a.node.key, b.node.key = "a", "b"
    b0, b_size = _box(np.asarray(b.points, dtype=float))  # a static path's points, as authored
    scene = Scene(fps=FPS)
    scene.add(a)
    scene.timeline = Sequential(
        Wait(1 / FPS), Transform(a, b, run_time=0.5, key="t"), Wait(1 / FPS),
        a.animate(run_time=0.5, key="move_a").shift(UP), Wait(1 / FPS),
        FadeIn(b, run_time=0.2, key="show_b"), b.animate(run_time=0.5, key="move_b").shift(DOWN), Wait(1 / FPS))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    last = len(ev.frames) - 1
    _, t_end = ev.spans["t"]
    _, moved = ev.spans["move_a"]
    shown, _ = ev.spans["show_b"]

    # the morph leaves a in b's shape at b's place
    centre, size = _box(ev.points("a", t_end))
    np.testing.assert_allclose(centre[:2], b0[:2], atol=1e-9)
    np.testing.assert_allclose(size[:2], b_size[:2], atol=1e-9)
    assert ev.drawn(t_end) == ["a"]

    # the action written on `a` moves it
    centre, size = _box(ev.points("a", moved))
    np.testing.assert_allclose(centre[:2], (b0 + UP)[:2], atol=1e-9)
    np.testing.assert_allclose(size[:2], b_size[:2], atol=1e-9)

    # `b` was never on screen before its own fade, and it is where it was authored
    assert not any(ev.visible("b", f) for f in range(shown))
    assert ev.visible("b", last)
    centre, _ = _box(ev.points("b", shown))
    np.testing.assert_allclose(centre[:2], b0[:2], atol=1e-9)

    # `b`'s own move is its alone: `a` stays where its move left it
    centre, _ = _box(ev.points("b", last))
    np.testing.assert_allclose(centre[:2], (b0 + DOWN)[:2], atol=1e-9)
    centre, _ = _box(ev.points("a", last))
    np.testing.assert_allclose(centre[:2], (b0 + UP)[:2], atol=1e-9)
    assert ev.drawn(last) == ["a", "b"]
