"""Manim forms a translation of an owner's script meets: each builds, or is refused by name with
the form that builds today, and that form, applied as the message words it, builds."""

from __future__ import annotations

import pytest

import palladion
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import using_measure_provider
from palladion.timeline import Scene, Sequential, Wait


def _refused(op, code: str = "MANIM_FORM_UNSUPPORTED") -> str:
    with pytest.raises(DiagnosticError) as info:
        op()
    e = info.value
    assert e.code == code and (e.file, e.line) == (__file__, op.__code__.co_firstlineno), str(e)
    return str(e)


def test_transform_matching_tex_is_refused_naming_transform_matching_shapes_which_builds() -> None:
    from palladion.animation.tests import signed

    with using_measure_provider(signed.signed()):
        a, b = palladion.MathTex("x^2 + y"), palladion.MathTex("y + x^2")
        text = _refused(lambda: palladion.TransformMatchingTex(a, b))
        assert "write `TransformMatchingShapes(a, b)`" in text, text
        with pytest.raises(DiagnosticError, match="MANIM_FORM_UNSUPPORTED"):
            type("Mine", (palladion.TransformMatchingTex,), {})
        assert not isinstance(a, palladion.TransformMatchingTex)
        # the remedy, as worded
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(palladion.TransformMatchingShapes(a, b), Wait(1 / 30))
        assert scene.to_wire()
