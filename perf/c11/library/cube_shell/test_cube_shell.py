"""A light-only edit and entity renumbering are different kinds of change."""
import json
import os
import subprocess

import pytest


def test_mesh_lesson_isolates_lighting_camera_and_id_changes(tmp_path):
    from perf.c11 import suite
    from perf.c11.library.cube_shell.scene import lesson

    if not suite.IR.is_file() and not os.getenv("PALLADION_GATE_JOB"):
        pytest.skip("requires release pld-ir")

    def keys(tag, **kwargs):
        wire = tmp_path / f"{tag}.wire"
        package = wire.with_suffix(".pldn")
        lesson(**kwargs).write_wire(wire)
        subprocess.run([suite.IR, "build", wire, "-o", package], check=True)
        lines = subprocess.check_output([suite.IR, "keys", package, "--steps", "1"])
        return [json.loads(line) for line in lines.splitlines()]

    base, edit, ids = keys("original"), keys("light", revised=True), keys("ids", renumber=True)
    assert len(base) == len(edit) == len(ids) == 180
    assert [s["frame_key"] for s in base] == [s["frame_key"] for s in ids]
    assert base[0]["snapshot"] != ids[0]["snapshot"]
    assert all(a["view"] == b["view"] and a["overlay"] == b["overlay"] for a, b in zip(base, edit))
    assert base[0]["frame_key"] == edit[0]["frame_key"]
    assert base[50]["tier1"] != edit[50]["tier1"]
    assert len({s["view"] for s in base[:120]}) == 1
    assert len({s["view"] for s in base[120:150]}) > 24
