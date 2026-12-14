"""The two stages every wire passes where it is written (`core.scene._Emitter.emit`):
`WIRE_CHECKS` before anything is written, whose returned functions only disarm, and
`WRITTEN_CHECKS` over the bytes written, before they are returned."""

from __future__ import annotations

import pytest

from palladion.core import Group, Scene
from palladion.core import scene as core_scene
from palladion.ir import container


@pytest.fixture
def checks(monkeypatch):
    monkeypatch.setattr(core_scene, "WIRE_CHECKS", list(core_scene.WIRE_CHECKS))
    monkeypatch.setattr(core_scene, "WRITTEN_CHECKS", list(core_scene.WRITTEN_CHECKS))
    return core_scene


def test_every_disarm_runs_and_a_writing_error_stays_the_context(checks, monkeypatch) -> None:
    ran = []

    def first(_s):
        return lambda: ran.append("first")

    def second(_s):
        def disarm():
            ran.append("second")
            raise RuntimeError("disarm")

        return disarm

    checks.WIRE_CHECKS[:] = [first, second]
    monkeypatch.setattr(core_scene._Emitter, "_emit", lambda self: (_ for _ in ()).throw(ValueError("writing")))
    with pytest.raises(RuntimeError, match="disarm") as raised:
        Scene().to_wire()
    assert isinstance(raised.value.__context__, ValueError) and str(raised.value.__context__) == "writing"
    assert ran == ["second", "first"]


def test_the_written_stage_reads_the_bytes_returned_with_each_nodes_index(checks) -> None:
    seen = []
    s = Scene()
    g = Group()
    s.add(g)

    def written(scene, wire, node_index):
        seen.append((scene, wire, dict(node_index)))

    checks.WRITTEN_CHECKS[:] = [written]
    wire = s.to_wire()
    (scene, got, index), = seen
    assert scene is s and got == wire and container.read(got).ir
    assert index[id(s.root)] == 0 and id(g) in index


def test_a_written_check_refuses_the_wire_and_its_disarms_still_run(checks) -> None:
    ran = []
    checks.WIRE_CHECKS[:] = [lambda _s: (lambda: ran.append("disarm"))]

    def written(*_):
        raise ValueError("refused")

    checks.WRITTEN_CHECKS[:] = [written]
    with pytest.raises(ValueError, match="refused"):
        Scene().to_wire()
    assert ran == ["disarm"]
