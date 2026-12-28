"""A scene that uses no dash length builds the bytes it built before `Dash.dash_length`
existed (C3 AD8, field id 4), shown on a scene with dashes and on the same scene without:

- the wire the SDK writes is the wire of 33d77ccf (the commit the field was added on),
  byte for byte, apart from the number in `schema_version`;
- the package `pld-ir` builds from it holds what 33d77ccf's held, apart from that number
  and, in each Dash table, the field stored at its default (a built package stores every
  default): `"dash_length": 0.0`. Without a dash nothing differs.

Recorded with the SDK and the `pld-ir` of 33d77ccf, by this file:

    PYTHONPATH=<33d77ccf>/python python3 test_dash_bytes.py <33d77ccf's pld-ir> fixtures

which prints the two wire digests below and writes the two dumps. A change that alters
these scenes' bytes on purpose records them again at its own base; a later schema field a
built package stores by default joins STORED_BY_DEFAULT with its table and its default.
"""

from __future__ import annotations

import hashlib
import json
import os
import struct
import subprocess
import sys
from pathlib import Path as File

import pytest

from palladion.core import Dash, Group, Path, Scene
from palladion.ir import container
from palladion.ir import schema_fb as fb

ROOT = File(__file__).resolve().parents[4]
FIXTURES = File(__file__).resolve().parent / "fixtures"
SITE = ("dash_fixture.py", 1)
# sha256 of the wire with the four bytes of schema_version zeroed: 33d77ccf's, retaken at schema 36,
# which has no runtime-input table (the wire dumps equal to the one before it).
WIRE = {
    "dashed": "7bb12c53d7d2a9a8726672c1d7fc0abbb5c0df7a262700f0288c95c6d80f1392",
    "plain": "1d77f83c981fc18958e2de5ab8ea069b4eb82ea3791c791a68d459c98cbc3110",
}
# What a built package of this schema stores at its default that 33d77ccf's schema did not
# have: (table, field) -> the default as `pld-ir dump` writes it.
STORED_BY_DEFAULT = {("Dash", "dash_length"): "f64:0000000000000000", ("Composition", "view_group"): 4294967295,
                     ("Node", "blend"): 0, ("Node", "part"): 0, ("Node", "isolate"): 0, ("Node", "mask_kind"): 1, ("Node", "at_opening"): 0, ("Node", "card_shadow"): 0,
                     ("Composition", "look"): 0, ("Composition", "finish"): 4294967295,
                     ("Composition", "background_of"): 4294967295, ("Composition", "camera"): 4294967295,
                     ("Path2D", "rest"): 4294967295, ("Path2D", "edge"): 4294967295}


def scene(dashed: bool) -> Scene:
    """A line with Manim's dash and a trim, its dash offset animated, and a ring with a
    general pattern; or the same two paths with no dash. Every site is given, so the bytes
    do not hold this file's lines."""
    s = Scene(fps=30)
    a = s.beat(1, site=SITE)
    s.timeline = s.seq(a, site=SITE)
    line = Path([0, 1], [[0, 0], [3, 0]], key="line", dash=Dash(count=7, ratio=0.4) if dashed else None)
    ring = Path([0, 1, 1, 1, 4], [[0, 0], [1, 0], [1, 1], [0, 1]], key="ring",
                dash=Dash(pattern=(0.5, 0.25)) if dashed else None)
    s.add(Group(line, ring, key="g"))
    line.trim_end = 0.75
    line.tween("dash_offset", to=1.0, during=a, site=SITE)
    todo = [s.root]
    while todo:
        n = todo.pop()
        n.site = SITE
        todo.extend(n.children)
    return s


def wire_of(dashed: bool) -> bytes:
    argv, sys.argv = sys.argv, [""]  # BuildInfo.script names the running script
    try:
        return scene(dashed).to_wire()
    finally:
        sys.argv = argv


def versionless(wire: bytes) -> bytes:
    """The wire with its schema_version zeroed: the one number a schema change moves."""
    ir_offset = struct.unpack_from("<4sIIIQQQQ", wire, 0)[4]
    pkg = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0)
    at = ir_offset + pkg._tab.Pos + pkg._tab.Offset(4)
    assert struct.unpack_from("<I", wire, at)[0] == pkg.SchemaVersion()
    return wire[:at] + bytes(4) + wire[at + 4:]


def built_dump(pld_ir: str, wire: bytes, tmp: File) -> dict:
    (tmp / "scene.wire").write_bytes(wire)
    p = subprocess.run([pld_ir, "build", str(tmp / "scene.wire"), "-o", str(tmp / "scene.pldn")],
                       capture_output=True, text=True)
    assert p.returncode == 0, p.stdout + p.stderr
    # The dump prints the hashes the IR records, not the resources' own: verify the bytes first.
    v = subprocess.run([pld_ir, "verify", str(tmp / "scene.pldn")], capture_output=True, text=True)
    assert v.returncode == 0, v.stdout + v.stderr
    return json.loads(subprocess.run([pld_ir, "dump", str(tmp / "scene.pldn")], capture_output=True, text=True,
                                     check=True).stdout)


def as_recorded(dump, stored=STORED_BY_DEFAULT):
    """A built package's dump without its version, and without the fields `stored` (by default
    STORED_BY_DEFAULT) names where they hold their default."""
    if isinstance(dump, list):
        return [as_recorded(v, stored) for v in dump]
    if not isinstance(dump, dict):
        return dump
    return {k: as_recorded(v, stored) for k, v in dump.items()
            if not (dump.get("_type") == "ScenePackage" and k == "schema_version")
            and stored.get((dump.get("_type"), k), object()) != v}


def tables(dump, name: str) -> list[dict]:
    if isinstance(dump, list):
        return [t for v in dump for t in tables(v, name)]
    if not isinstance(dump, dict):
        return []
    return ([dump] if dump.get("_type") == name else []) + [t for v in dump.values() for t in tables(v, name)]


@pytest.fixture(scope="module")
def pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.exists(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir built")
    return exe


@pytest.mark.parametrize("name", ["dashed", "plain"])
def test_the_wire_without_a_dash_length_is_the_wire_it_was(name) -> None:
    assert hashlib.sha256(versionless(wire_of(name == "dashed"))).hexdigest() == WIRE[name]


@pytest.mark.parametrize("name", ["dashed", "plain"])
def test_the_built_package_differs_only_by_the_default_it_stores(name, pld_ir, tmp_path) -> None:
    dump = built_dump(pld_ir, wire_of(name == "dashed"), tmp_path)
    recorded = json.loads((FIXTURES / f"dash_built_33d77ccf_{name}.json").read_text())
    assert as_recorded(dump) == recorded
    # And the difference is there, where there is a dash: each Dash table holds the default.
    dashes = tables(dump, "Dash")
    assert len(dashes) == (2 if name == "dashed" else 0)
    assert [d["dash_length"] for d in dashes] == ["f64:0000000000000000"] * len(dashes)
    assert not tables(recorded, "Dash") or all("dash_length" not in d for d in tables(recorded, "Dash"))
    if name == "plain":  # nothing of the field anywhere: the version and later fields' defaults are the whole difference
        assert as_recorded(dump, {k: v for k, v in STORED_BY_DEFAULT.items() if k[0] != "Dash"}) == recorded


if __name__ == "__main__":  # record, with the SDK on PYTHONPATH: <pld-ir> <directory>
    import tempfile

    tool, out = sys.argv[1], File(sys.argv[2])
    for which in ("dashed", "plain"):
        data = wire_of(which == "dashed")
        print(which, hashlib.sha256(versionless(data)).hexdigest())
        with tempfile.TemporaryDirectory() as d:
            record = as_recorded(built_dump(tool, data, File(d)))
        (out / f"dash_built_33d77ccf_{which}.json").write_text(json.dumps(record, indent=1) + "\n")
