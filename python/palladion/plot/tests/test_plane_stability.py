"""V7 M3's registered stability test (`cpp/eval/tests/lattice_lines_test.cpp`) builds its packages
by hand: a C++ test does not run the SDK. Its SDK-SPECS block holds the LatticeLines constants
the SDK writes for the registration's planes A, B, E, H and I, and its GOLDEN block the pinned
Manim's lines (printed by `m3_manim_lines.py`). These tests hold both blocks to their sources:
the specs to the SDK's lattice nodes, bit for bit; the golden to the SDK's fixed lines (Manim's,
ported operation for operation) and, for the planes it holds, to `v7_number_plane.json`."""

from __future__ import annotations

import base64
import importlib.util
import json
import re
from pathlib import Path

import numpy as np
import pytest

from palladion.plot import LADDER, NumberPlane

ROOT = Path(__file__).resolve().parents[4]
CPP = ROOT / "cpp" / "eval" / "tests" / "lattice_lines_test.cpp"
_spec = importlib.util.spec_from_file_location("m3_manim_lines", Path(__file__).with_name("m3_manim_lines.py"))
_mod = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_mod)
PLANES = _mod.PLANES
NUMBER = re.compile(r"-?0x[0-9a-fA-F.]+p[-+]?\d+|-?\d+")
# The golden's cases (tests/parity/generators/v7_planes.py) of the registration's planes.
JSON_CASE = {"A": "NumberPlane default", "B": "NumberPlane ranges about zero", "H": "NumberPlane ranges without zero"}


def _block(name: str) -> dict:
    text = CPP.read_text()
    body = text[text.index(f"// {name} BEGIN"):text.index(f"// {name} END")]
    out = {}
    for line in body.splitlines()[1:]:
        m = re.match(r'\s*\{"(\w+)", (.*)\},\s*$', line)
        if m:
            out[m.group(1)] = [float.fromhex(v) if "x" in v else int(v) for v in NUMBER.findall(m.group(2))]
    return out


def test_the_blocks_name_the_registered_planes():
    assert sorted(_block("SDK-SPECS")) == sorted(PLANES)
    assert sorted(_block("GOLDEN")) == sorted(PLANES)


@pytest.mark.parametrize("name", sorted(PLANES))
def test_the_specs_are_the_sdks(name):
    v = _block("SDK-SPECS")[name]
    plane = NumberPlane(**PLANES[name])
    for lat in plane._lattices.values():  # the grid and both axis lines carry the same constants
        n = lat.node
        got = [*n.origin, *n.step, *n.first, *n.last, *n.domain_min, *n.domain_max, int(n.follows_view)]
        assert [float(x).hex() for x in got[:4]] == [float(x).hex() for x in v[:4]]
        assert got[4:8] == v[4:8]
        assert [float(x).hex() for x in got[8:12]] == [float(x).hex() for x in v[8:12]]
        assert got[12] == v[12]
        assert n.ratios == tuple(LADDER)


@pytest.mark.parametrize("name", sorted(PLANES))
def test_the_golden_is_the_sdks_fixed_lines(name):
    v = _block("GOLDEN")[name]
    x_axis, y_axis, lines = v[0:4], v[4:8], np.array(v[8:]).reshape(-1, 4)
    plane = NumberPlane(**PLANES[name])

    def ends(m):
        s, e = m.get_start(), m.get_end()
        return [s[0], s[1], e[0], e[1]]

    assert len(plane.background_lines) == len(lines)
    np.testing.assert_allclose([ends(m) for m in plane.background_lines], lines, rtol=0, atol=1e-9)
    np.testing.assert_allclose(ends(plane.x_axis), x_axis, rtol=0, atol=1e-9)
    np.testing.assert_allclose(ends(plane.y_axis), y_axis, rtol=0, atol=1e-9)


@pytest.mark.parametrize("name", sorted(JSON_CASE))
def test_the_golden_is_v7_number_plane(name):
    lines = np.array(_block("GOLDEN")[name][8:]).reshape(-1, 4)
    cases = json.loads((ROOT / "tests" / "parity" / "goldens" / "v7_number_plane.json").read_text())["cases"]
    case = next(c for c in cases if c["name"] == JSON_CASE[name])
    got = []
    for rec in case["shapes"]["m"]["list"]:
        if rec["class"] != "Line":
            continue
        pts = np.frombuffer(base64.b64decode(rec["points"]["f64le"]), "<f8").reshape(rec["points"]["shape"])
        got.append([pts[0][0], pts[0][1], pts[-1][0], pts[-1][1]])
    np.testing.assert_allclose(got[:len(lines)], lines, rtol=0, atol=1e-9)
