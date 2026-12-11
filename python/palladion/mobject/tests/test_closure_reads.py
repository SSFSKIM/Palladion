"""The SDK states no Close (C3 AD4), and every closure read answers as trunk's own predicate
answers it: a differential of the shape vocabulary against trunk's recorded answers
(`closure_reads.py`, one record per platform in `closure_reads.<platform>.json`), and every
shape's package read for a Close.

On an expression path trunk's reads test coincidence in the path's own units where Manim
tests the scene's, so a gap within tolerance before a scale and beyond it after still reads
as closed (a constant path's `is_closed` reads its points with the node's constant transform
applied: the fixture's `r1 node-scaled seam (constant)`). The head keeps every read; what
changed is drawn: the stroke's join (the engine's, in scene units), the joining of a pattern's
dashes across an expression path's seam, and the chord count `EMITTED` names."""

from __future__ import annotations

import importlib.util
import json
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion import timeline as TL
from palladion.ir import container
from palladion.ir import schema_fb as fb

_spec = importlib.util.spec_from_file_location("closure_reads", Path(__file__).with_name("closure_reads.py"))
C = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(C)

if not C.FIXTURE.is_file():
    pytest.skip(f"no record of trunk's reads for {C.PLATFORM} (closure_reads.py makes one)", allow_module_level=True)
FIXTURE = json.loads(C.FIXTURE.read_text())
CASES = C.cases()

# The one read that differs from trunk, as (trunk's answer, the head's), C3's ruling: trunk's
# 2 came from the SDK's own Close, which no package states now (the engine draws 4, and the
# pinned Manim's `_calculate_num_dashes()` gives 4).
EMITTED = {("dashed line near, counted from its chord", 0, "dashes"): (2, 4)}


def test_the_fixture_is_trunks_record_of_these_cases() -> None:
    assert FIXTURE["values"] == list(C.VALUES) and FIXTURE["platform"] == C.PLATFORM
    assert sorted(FIXTURE["cases"]) == sorted(CASES)


@pytest.mark.parametrize("name", sorted(CASES))
def test_every_closure_read_answers_as_trunk(name) -> None:
    shape = C._guard(CASES[name])
    got = shape if isinstance(shape, str) else [C.reads(p) for p in C._paths(shape)]
    want = FIXTURE["cases"][name]
    if isinstance(want, list) and isinstance(got, list):
        assert len(got) == len(want)
        for i, (g, w) in enumerate(zip(got, want, strict=True)):
            for read in sorted(set(g) | set(w)):
                if (name, i, read) in EMITTED:
                    assert (w.get(read), g.get(read)) == EMITTED[(name, i, read)]
                else:
                    assert g.get(read) == w.get(read), f"{name}: path {i}, {read}"
    else:
        assert got == want


def _built(name):
    """The case's paths in a scene that declares their runtime inputs."""
    shape = CASES[name]()
    paths = C._paths(shape) if not isinstance(shape, str) else []
    from palladion.geometry.tests.test_expression_goldens import SCENE as V4

    for scene in (C._SCENE, V4):
        scene.clear()
        scene.add(*paths)
        scene.timeline = TL.Sequential(TL.Wait(0.1))
        try:
            return paths, scene.to_wire()
        except ValueError as e:
            if "runtime input" not in str(e):
                raise
            scene.clear()
    raise AssertionError(f"{name}: no scene declares its runtime inputs")


@pytest.mark.parametrize("name", sorted(CASES))
def test_no_shape_states_a_close(name) -> None:
    paths, _ = _built(name)
    for p in paths:
        assert fb.PathVerb.Close not in [int(v) for v in p.node.verbs], name


def test_no_package_of_the_shapes_states_a_close(pld_ir) -> None:
    # The packages as built: each path's verbs, inline or a resource, read from frame 0.
    checked, with_paths = set(), set()
    for name in sorted(CASES):
        paths, wire = _built(name)
        if paths:
            with_paths.add(name)
        wire_path = pld_ir.tmp / "case.wire"
        wire_path.write_bytes(wire)
        package = pld_ir.tmp / "case.pldn"
        built = subprocess.run([pld_ir.exe, "build", str(wire_path), "-o", str(package)], capture_output=True,
                               text=True)
        assert built.returncode == 0, (name, built.stderr)
        out = subprocess.run([pld_ir.exe, "evaluate", str(package), "--frames", "0:1"], capture_output=True,
                             text=True)
        assert out.returncode == 0, (name, out.stderr)
        resources = {h.hex(): data for h, data in container.read(package.read_bytes()).resources}
        for node in json.loads(out.stdout.splitlines()[0])["nodes"].values():
            g = node.get("geometry")
            if g is None:
                continue
            if g["kind"] == "PathResource":
                verbs = [int(v) for v in np.asarray(fb.PathData.GetRootAs(resources[g["resource"]], 0)
                                                    .VerbsAsNumpy())]
                checked.add(name)
                assert fb.PathVerb.Close not in verbs, name
            elif "verbs" in g:
                checked.add(name)
                assert "Close" not in g["verbs"], name
    assert checked == with_paths  # every shape's package was read
