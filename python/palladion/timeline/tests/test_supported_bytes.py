"""The supported examples' packages are trunk's (C3 AD17, stage A): the scene-list model runs
in every compile and changes no package byte on the default path.

Each scene of examples/SUPPORTED is compiled as the examples job builds it (from the
repository's root: a wire's sites name files from the working directory) and its wire is
compared with the one the base f5d13d3a0 wrote (trunk 3e7931fa, which it merged, writes the
same five but foundation_seams, retaken after the tick head, as its digest's comment says), by digest (a package
is `pld-ir build` of the wire and the blobs it names, so equal wires are equal packages), and with its own wire with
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


def _wire(scene, arm):
    return scene._to_wire(arm)  # WIRE_LINE: a morph made at compile names this line in its site


# The line of `_wire`'s call the digests were taken with: camera_pixels' morph, made at compile,
# names its caller's line in a site, so its digest holds for this line alone.
WIRE_LINE = 29
ROOT = Path(__file__).resolve().parents[4]
NAMES = list(dict.fromkeys(line.split()[0] for line in (ROOT / "examples" / "SUPPORTED").read_text().splitlines()
                           if line.strip() and not line.startswith("#")))
# sha256 of each scene's wire at the base f5d13d3a0, compiled from the repository's root;
# None: compared with its tree-only wire alone. Each digest is of the wire with schema_version's
# four bytes zeroed (`base_outcomes.versionless`): a bump of the version moves no digest.
# expr_surface's wire depends on the host's CPU:
# the hosted unit runs 48851809391 (at 796e15bd) and 48875346196 (at a6d5d2c5), with no change
# between the two under python/, examples/, rust/, deps.lock, tools/env or tools/bootstrap,
# wrote 1a347eee… and d8fd8ada… for it; on one host its wire is 1a347eee… under OpenBLAS's
# SkylakeX kernel and d8fd8ada… under its Haswell, Zen, Sandybridge or Prescott one
# (OPENBLAS_CORETYPE), and the other four examples' wires do not move.
TRUNK = {
    "linux": {
        # foundation_seams' was retaken for the tick placement head (C3 V7), whose last code change is
        # fbf82fefc; this digest is in the commit after it. On main's word that head moves float bytes
        # of the scene's axes and nothing else. The evidence: the wire is 31296 bytes, as trunk's
        # (b0a4784a…1b) was, and differs from it in 17 bytes, each inside a float; and its frames
        # 0 to 1200, every 50th (the 2D ones), drawn by Tier 0's CPU path, are identical.
        "foundation_seams": "a74cda68e475b4355debd7c96dc8cd390190aea0535c3771d66c3997841c32c7",
        "expr_surface": None,  # its wire follows the host's BLAS kernel (the note above TRUNK)
        "vertex_form": "79286ebe3bf819973c54d9c741fde84a927687661cd528813858c215cab07144",
        "circle_area": "f82fcaa82b602ea68a6c02a5e69d3ce990e77d5a87f86f701706413aa80a93f0",
        "camera_pixels": "1b191fa008d84f75f0efe3561d396dbc22df8dbb753c4c29f1ad13210208780d",
    },
}


def _scene(script: Path):
    """The example's scene: its module's `scene`, else what its `build()` returns."""
    ns = runpy.run_path(str(script), run_name="supported_example")
    return ns["scene"] if "scene" in ns else ns["build"]()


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


def test_the_wire_is_taken_on_the_line_the_digests_were() -> None:
    assert _wire.__code__.co_firstlineno + 1 == WIRE_LINE, (
        "_wire's call moved: camera_pixels' wire names its line, so retake the digests at the base "
        "with the call on its new line and set WIRE_LINE to it")


def test_every_supported_example_is_listed() -> None:
    assert set(NAMES) == set(TRUNK["linux"]), "a scene added to examples/SUPPORTED needs its trunk digest here"


@pytest.mark.parametrize("name", NAMES)
def test_a_supported_example_compiles_to_trunks_wire(name, measured, monkeypatch) -> None:
    from palladion.narration.narration import UnboundSpeech

    monkeypatch.chdir(ROOT)
    monkeypatch.setattr(sys, "argv", [str(ROOT / "examples" / name / "scene.py")])
    script = Path("examples") / name / "scene.py"
    try:
        default = _wire(_scene(script), None)
    except UnboundSpeech as e:
        pytest.skip(f"{name}: its speech is not in the local blob store (ci/blobs/k9.json): {e}")
    tree = _wire(_scene(script), LP.TREE_ONLY)
    assert default == tree, f"{name}: the model's run changed the default wire"
    platform = "linux" if sys.platform.startswith("linux") else sys.platform
    want = TRUNK.get(platform, {}).get(name)
    if want is not None:
        from .base_outcomes import versionless

        assert hashlib.sha256(versionless(default)).hexdigest() == want, f"{name}: not trunk's wire"
