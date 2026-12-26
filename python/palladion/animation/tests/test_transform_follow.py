"""Something placed by a read of an object that changes its shape follows it as Manim's follower
of a morphing source does (golden `v5_transform_follow`): the source through a `Transform`, the
target through a `ReplacementTransform`, which stands in the source's place from its start."""

from __future__ import annotations

import numpy as np
import pytest

from . import golden

CASES = golden.load("v5_transform_follow")
BESIDE = "a follower of the source, and the target moved beside the morph"
FOLLOWING = [c for c in CASES if c["name"] != BESIDE]


def _following(case: dict, cls: str):
    """`case` with a `cls` of its objects and a dot next to the one that stays, evaluated."""
    import palladion
    from palladion import UP
    from palladion.timeline import Scene, Sequential, Wait

    new, call = case["steps"][-2:]
    assert new[:3] == ["new", "f", "ReplacementTransform"] and call[2] == "follow"
    objs = golden.PROGRAMS.run(case["steps"][:-2], golden.Namespace(), golden.Color, lambda step, v: None)
    a, b, dot = objs["a"], objs["b"], objs["dot"]
    kw = {k: objs[v[1:]] if isinstance(v, str) else v for k, v in new[5].items()}
    dot.node.key = "dot"
    dot.always.next_to(b if cls == "ReplacementTransform" else a, UP)
    scene = Scene(fps=case["fps"])
    scene.add(a, dot)
    play = getattr(palladion, cls)(a, b, **kw)
    scene.timeline = Sequential(Wait(1 / 30), play, Wait(1 / 30))
    return scene, golden.decode(case["points"][0])


@pytest.mark.parametrize("case", FOLLOWING, ids=[c["name"] for c in FOLLOWING])
def test_a_follower_of_the_source_of_a_transform_equals_manims(case, pld_ir, tmp_path) -> None:
    """Before the play, at its every frame and after it: under a rate that ends where it began
    (`there_and_back`) the source holds its own shape there, as Manim's does after `finish()`."""
    scene, manim = _following(case, "Transform")
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    np.testing.assert_allclose(ev.points("dot", 0), manim[0], rtol=0, atol=golden.TOL)
    for k in range(case["frames"] + 1):
        np.testing.assert_allclose(ev.points("dot", 1 + k), manim[k], rtol=0, atol=golden.TOL, err_msg=f"frame {k}")


@pytest.mark.parametrize("case", FOLLOWING, ids=[c["name"] for c in FOLLOWING])
def test_a_follower_of_a_replacements_target_equals_manims_of_its_source(case, pld_ir, tmp_path) -> None:
    scene, manim = _following(case, "ReplacementTransform")
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for k in range(case["frames"]):
        np.testing.assert_allclose(ev.points("dot", 1 + k), manim[k], rtol=0, atol=golden.TOL, err_msg=f"frame {k}")


def test_an_animation_never_played_adds_nothing() -> None:
    from palladion import Circle, ReplacementTransform, Square, Transform
    from palladion.timeline import Scene, Sequential, Wait

    def built(make: bool) -> bytes:
        a = Square()
        a.node.key = "a"
        scene = Scene(fps=30)
        scene.add(a)
        if make:
            ReplacementTransform(a, Circle(), key="m")
            Transform(a, Circle(), key="n")
        scene.timeline = Sequential(Wait(1))
        return scene.to_wire()

    assert built(True) == built(False)


@pytest.mark.parametrize("cls", ["Transform", "ReplacementTransform"])
def test_a_follower_beside_a_move_of_the_target(cls, pld_ir, tmp_path) -> None:
    """Manim copies its target when the play begins and morphs its source in place: with the target moved
    beside the morph, its in-betweens head for where the target stood, and a dot next to the source rides
    on them. A `Transform` is that. A `ReplacementTransform`'s target is what is on the screen, so its move
    adds to them, and a dot next to the target rides along."""
    import palladion
    from palladion import RIGHT, UP
    from palladion.rate import smooth
    from palladion.timeline import Parallel, Scene, Sequential, Wait

    case = next(c for c in CASES if c["name"] == BESIDE)
    objs = golden.PROGRAMS.run(case["steps"][:-2], golden.Namespace(), golden.Color, lambda step, v: None)
    a, b, dot = objs["a"], objs["b"], objs["dot"]
    kept = b if cls == "ReplacementTransform" else a
    kept.node.key, dot.node.key = "kept", "dot"
    dot.always.next_to(kept, UP)
    scene = Scene(fps=30)
    scene.add(a, dot, *([b] if kept is a else []))
    scene.timeline = Sequential(Wait(1 / 30), Parallel(getattr(palladion, cls)(a, b, run_time=0.5),
                                                       b.animate(run_time=0.5).shift(RIGHT)), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    manim_a, manim_dot = (golden.decode(p) for p in case["points"])
    for k in range(case["frames"]):
        moved = float(smooth(k / case["frames"])) * np.asarray(RIGHT) * (kept is b)
        np.testing.assert_allclose(ev.points("kept", 1 + k), manim_a[k] + moved, rtol=0, atol=golden.TOL)
        np.testing.assert_allclose(ev.points("dot", 1 + k), manim_dot[k] + moved, rtol=0, atol=golden.TOL)
