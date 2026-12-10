"""The general rows of the transform family (C3 V5 M3): `Transform`, `MoveToTarget`,
`ApplyMethod`, `ApplyFunction`, `Restore` and `TransformAnimations` raise their idiom
(V3's `compat/table.py`), and the forms the idioms name build; the `.animate` form gives
Manim's frames of `ApplyMethod`, `MoveToTarget` and `ApplyFunction` (golden
`v5_transform_general`)."""

from __future__ import annotations

import pytest

from palladion.ir.diagnostics import DiagnosticError

from . import golden

CASES = {c["name"]: c for c in golden.load("v5_transform_general")}
SQUARE = CASES["apply_method"]["steps"][:-1]


def _built(*items, adds=()) -> bytes:
    from palladion.timeline import Scene, Sequential

    scene = Scene(fps=30)
    scene.add(*adds)
    scene.timeline = Sequential(*items)
    return scene.to_wire()


@pytest.mark.parametrize("name, call, names", [
    ("Transform", lambda P, a, b: P.Transform(a, b), "ReplacementTransform"),
    ("MoveToTarget", lambda P, a, b: P.MoveToTarget(a), "mob.animate"),
    ("ApplyMethod", lambda P, a, b: P.ApplyMethod(a.shift, P.UP), "mob.animate.shift"),
    ("ApplyFunction", lambda P, a, b: P.ApplyFunction(lambda m: m, a), "mob.animate"),
    ("Restore", lambda P, a, b: P.Restore(a), "mob.animate."),  # the row's wording is V3's
    ("TransformAnimations", lambda P, a, b: P.TransformAnimations(None, None), "a morph between the two nodes"),
], ids=lambda x: x if isinstance(x, str) and " " not in x else "")
def test_each_general_row_raises_its_idiom_naming_the_form(name, call, names) -> None:
    import palladion as P

    with pytest.raises(DiagnosticError, match="MANIM_IDIOM") as raised:
        call(P, P.Square(), P.Circle())
    assert f"`{name}`" in str(raised.value) and names in str(raised.value)


def test_the_forms_named_build() -> None:
    """`Transform` and `TransformAnimations` name a morph, `ApplyFunction` also a morph to
    the edited copy: `ReplacementTransform` builds for each."""
    from palladion import UP, Circle, ReplacementTransform, Square

    a = Square()
    assert _built(ReplacementTransform(a, Circle()), adds=[a])
    b = Square()
    assert _built(ReplacementTransform(b, b.copy().shift(UP).scale(0.5)), adds=[b])


def test_restores_form_builds_and_equals_manims_restore(pld_ir, tmp_path) -> None:
    """`Restore(mob)` after `mob.save_state()` and edits: the form here is a copy taken
    where Manim saves the state, `saved = mob.copy()`, then `ReplacementTransform(mob,
    saved)`, after which `saved` is what is on screen (a node never becomes another). Its
    frames inside the play are Manim's; after it `saved` stands as Manim's restored square
    does, and `mob` is off screen."""
    import numpy as np

    from palladion.timeline import Scene, Sequential, Wait

    from . import morph_golden

    case = CASES["Restore"]
    steps = [["let", "saved", "sq", "copy", [], {}] if s == ["do", "sq", "save_state", []] else s
             for s in case["steps"][:-1]] + [["new", "f", "ReplacementTransform", "$sq", "$saved"]]
    assert steps != case["steps"][:-1] + [case["steps"][-1]]
    objs = golden.PROGRAMS.run(steps, golden.Namespace(), golden.Color, lambda step, v: None)
    objs["sq"].node.key, objs["saved"].node.key = "sq", "saved"
    objs["f"].key = "play"
    scene = Scene(fps=30)
    scene.add(objs["sq"])
    scene.timeline = Sequential(Wait(1 / 30), objs["f"], Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    points, style, frames = golden.decode(case["points"][0]), golden.decode(case["style"]), case["frames"]
    for k in range(frames):
        np.testing.assert_allclose(ev.points("play.morph", 1 + k), points[k], rtol=0, atol=golden.TOL, err_msg=str(k))
        morph_golden.compare_paint(ev.style("play.morph", 1 + k), style[k, 0], f"frame {k}")
        assert ev.visible("play.morph", 1 + k) and not ev.visible("sq", 1 + k)
    np.testing.assert_allclose(ev.points("saved", 1 + frames), points[frames], rtol=0, atol=golden.TOL)
    morph_golden.compare_paint(ev.style("saved", 1 + frames), style[frames, 0], "after")
    assert ev.visible("saved", 1 + frames) and not ev.visible("sq", 1 + frames)


def _animate(*calls) -> list:
    steps = [["let", "f", "sq", "animate", []]]
    return steps + [["let", "f", "f", name, args, *kw] for name, args, *kw in calls]


REWRITES = {
    "apply_method": _animate(("shift", [[1.5, -1.0, 0.0]])),
    "move_to_target": _animate(("shift", [[1.0, 1.0, 0.0]]), ("scale", [0.5]),
                               ("set_color", [{"color": "#FC6255"}])),
    "apply_function": _animate(("scale", [1.5]), ("shift", [[0.5, -0.5, 0.0]]), ("set_fill", [], {"opacity": 1.0})),
}


@pytest.mark.parametrize("name", sorted(REWRITES))
def test_the_animate_form_equals_manims_class_at_every_frame(name, pld_ir, tmp_path) -> None:
    golden.compare(CASES[name], pld_ir, tmp_path, steps=SQUARE + REWRITES[name])
