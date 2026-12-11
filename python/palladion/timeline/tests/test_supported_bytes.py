"""The supported examples' packages are trunk's (C3 AD17, stage A): the scene-list model runs
in every compile and changes no package byte on the default path.

Each scene of examples/SUPPORTED is compiled as the examples job builds it (from the
repository's root: a wire's sites name files from the working directory) and its wire is
compared with the one trunk e173b4a7 wrote, by digest (a package is `pld-ir build` of the
wire and the blobs it names, so equal wires are equal packages), and with its own wire with
the model never run (`listpresence.TREE_ONLY`). The digests were taken on linux; a platform
without its own is compared with the tree-only wire alone. Measuring needs `pld-measure`
(PALLADION_REQUIRE_TYPESET_TOOL) and a narrated example its speech in the local blob store
(the gate's `ci/blobs/k9.json`); without them the example is skipped, naming why."""

from __future__ import annotations

import hashlib
import os
import runpy
import sys
from pathlib import Path

import pytest

from palladion.mobject import using_measure_provider
from palladion.timeline import listpresence as LP

ROOT = Path(__file__).resolve().parents[4]
NAMES = list(dict.fromkeys(line.split()[0] for line in (ROOT / "examples" / "SUPPORTED").read_text().splitlines()
                           if line.strip() and not line.startswith("#")))
# sha256 of each scene's wire at trunk e173b4a7, compiled from the repository's root
TRUNK = {
    "linux": {
        "foundation_seams": "c2fdacda8063eba90f82682da16dfbd9926423bf007192241e24a790293498da",
        "expr_surface": "9cfe1d47f6ab49c2957d711c5ca2003a4ad20587d009942b434c7cec7e82bbc0",
        "vertex_form": "4ae82a42243d28e520cb3be4a4dc6893717198ce13f4efdaf82a0918df1ef1d8",
        "circle_area": "eb283636cbb261eedd829064874b67f3a859de3a915a0d1a91c96afb1b034350",
    },
}


def _wire(scene, arm):
    return scene._to_wire(arm)  # one line: a wire holds its caller's line in sites


@pytest.fixture
def measured():
    from palladion.tex.structure import TypesetToolProvider, typeset_tool

    exe = typeset_tool()
    if exe is None:
        if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL") == "1":
            pytest.fail("PALLADION_REQUIRE_TYPESET_TOOL=1 and no pld-measure: build it or set PALLADION_TYPESET_TOOL")
        pytest.skip("no pld-measure (build the release preset, or set PALLADION_TYPESET_TOOL)")
    with using_measure_provider(TypesetToolProvider(exe)) as p:
        yield p


def test_every_supported_example_is_listed() -> None:
    assert set(NAMES) == set(TRUNK["linux"]), "a scene added to examples/SUPPORTED needs its trunk digest here"


@pytest.mark.parametrize("name", NAMES)
def test_a_supported_example_compiles_to_trunks_wire(name, measured, monkeypatch) -> None:
    from palladion.narration.narration import UnboundSpeech

    monkeypatch.chdir(ROOT)
    monkeypatch.setattr(sys, "argv", [str(ROOT / "examples" / name / "scene.py")])
    script = Path("examples") / name / "scene.py"
    try:
        default = _wire(runpy.run_path(str(script), run_name="supported_example")["scene"], None)
    except UnboundSpeech as e:
        pytest.skip(f"{name}: its speech is not in the local blob store (ci/blobs/k9.json): {e}")
    tree = _wire(runpy.run_path(str(script), run_name="supported_example")["scene"], LP.TREE_ONLY)
    assert default == tree, f"{name}: the model's run changed the default wire"
    platform = "linux" if sys.platform.startswith("linux") else sys.platform
    want = TRUNK.get(platform, {}).get(name)
    if want is not None:
        assert hashlib.sha256(default).hexdigest() == want, f"{name}: not trunk's wire"
