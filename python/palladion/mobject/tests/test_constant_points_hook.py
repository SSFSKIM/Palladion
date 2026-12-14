"""Every route that writes a wire reaches the proof of constant geometry (C3 V3): the
timeline's compile asks `constant_points.check` after every animation's check, and the one
place a wire is written (`core.scene._Emitter.emit`, through `WIRE_CHECKS`) asks
`constant_points.check_wire`. A merge or a new route that drops either fails here."""

from __future__ import annotations

import palladion as P
from palladion.mobject import constant_points
from palladion.timeline import Scene, Sequential


def _scene():
    scene = Scene(fps=10)
    scene.add(P.Line(P.LEFT, P.RIGHT))
    scene.timeline = Sequential(P.Wait(1))
    return scene


def test_the_compile_asks_the_proof(monkeypatch) -> None:
    """The proof runs inside `Compiler.wire` (after the animations' checks)."""
    asked = []
    monkeypatch.setattr(constant_points, "check", lambda compiler: asked.append(compiler))
    _scene().to_wire()
    assert len(asked) == 1 and asked[0].__class__.__name__ == "Compiler"


def test_a_still_scene_asks_the_proof(monkeypatch) -> None:
    asked = []
    monkeypatch.setattr(constant_points, "check", lambda compiler: asked.append(compiler))
    scene = Scene(fps=10)
    scene.add(P.Line(P.LEFT, P.RIGHT))
    scene.to_wire()
    assert len(asked) == 1


def _asked_at_wire(monkeypatch) -> list:
    asked = []
    real = constant_points.check_wire

    def check_wire(core_scene):
        asked.append(core_scene)
        return real(core_scene)

    monkeypatch.setattr(constant_points, "check_wire", check_wire)
    return asked


def test_the_timeline_route_reaches_the_wire_proof(monkeypatch) -> None:
    asked = _asked_at_wire(monkeypatch)
    scene = _scene()
    scene.to_wire()
    assert scene.core in asked


def test_the_core_route_reaches_the_wire_proof(monkeypatch) -> None:
    asked = _asked_at_wire(monkeypatch)
    scene = Scene(fps=10)
    scene.core.add(P.Line(P.LEFT, P.RIGHT).node)
    scene.core.to_wire()
    assert asked == [scene.core]


def test_the_timing_route_reaches_the_wire_proof(monkeypatch) -> None:
    asked = _asked_at_wire(monkeypatch)
    _scene().core.timing_wire()
    assert len(asked) == 1


def test_the_still_route_reaches_the_wire_proof(monkeypatch) -> None:
    asked = _asked_at_wire(monkeypatch)
    scene = Scene(fps=10)
    scene.add(P.Line(P.LEFT, P.RIGHT))
    scene.to_wire()
    assert scene.core in asked


def test_every_route_reaches_the_written_stage(monkeypatch) -> None:
    asked = []
    real = constant_points.check_written

    def check_written(core_scene, wire, node_index):
        asked.append(core_scene)
        return real(core_scene, wire, node_index)

    monkeypatch.setattr(constant_points, "check_written", check_written)
    timeline, still, core = _scene(), Scene(fps=10), Scene(fps=10)
    still.add(P.Line(P.LEFT, P.RIGHT))
    core.core.add(P.Line(P.LEFT, P.RIGHT).node)
    timeline.to_wire()
    still.to_wire()
    core.core.to_wire()
    assert asked == [timeline.core, still.core, core.core]
