"""The compile asks the proof of constant geometry (`constant_points.check`, C3 V3) in
`Compiler.wire`, after every animation's check: the live reads of points it serves are
refused there when the scene may change the geometry they read."""

from __future__ import annotations

import palladion as P
from palladion.mobject import constant_points
from palladion.timeline import Scene, Sequential


def test_the_compile_asks_the_proof(monkeypatch) -> None:
    """The proof runs inside `Compiler.wire` (after the animations' checks): a merge that
    drops the call fails here."""
    asked = []
    monkeypatch.setattr(constant_points, "check", lambda compiler: asked.append(compiler))
    scene = Scene(fps=10)
    line = P.Line(P.LEFT, P.RIGHT)
    scene.add(line)
    scene.timeline = Sequential(P.Wait(1))
    scene.to_wire()
    assert len(asked) == 1 and asked[0].__class__.__name__ == "Compiler"
