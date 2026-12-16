"""The supported examples' packages (C3 AD17): each scene of examples/SUPPORTED is compiled as
the examples job builds it (from the repository's root: a wire's sites name files from the
working directory). Its wire on the tree's presence (`listpresence.TREE`, the default before
stage C) is byte-equal to its wire with the model never run (`listpresence.TREE_ONLY`) and,
by digest, to the one the base f5d13d3a0 wrote (trunk 3e7931fa, which it merged, writes the
same five; a package is `pld-ir build` of the wire and the blobs it names, so equal wires are
equal packages); its default wire (the scene-list model's arm since stage C) is compared with
the digest stage C took. The digests were taken on linux; a platform without its own is
compared with the tree-only wire alone. Measuring needs `pld-measure`
(PALLADION_REQUIRE_TYPESET_TOOL) and a narrated example its speech in the local blob store
(the gate's `ci/blobs/k9.json`); without them the example is skipped, naming why. (The
docstring's length keeps `_wire`'s call on WIRE_LINE.)"""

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
        "foundation_seams": "b0a4784a24710e1941c2d449154ea69113d0cd70ff93dbb319be4f7555b17f1b",
        "expr_surface": None,  # its wire follows the host's BLAS kernel (the note above TRUNK)
        # moved by the freeze's hold of a path's following points (its wire at the base, with that
        # hold left out, is 79286ebe…): two released identity warps over `stretch_in`, on `drop`
        # and `tangent`, held as the FadeIn starts beside `rider`, whose place was held already
        "vertex_form": "5d5f81f0b6b3ca590d140550c1991b1b2aae3ce7efa280307fad5dfb56cb728c",
        "circle_area": "f82fcaa82b602ea68a6c02a5e69d3ce990e77d5a87f86f701706413aa80a93f0",
        "camera_pixels": "1b191fa008d84f75f0efe3561d396dbc22df8dbb753c4c29f1ad13210208780d",
    },
}


# sha256 of each scene's default wire since C3 AD17's stage C (the scene-list model's arm draws
# four; foundation_seams is the tree's, its wire trunk's: under the model's fail-closed rule,
# `listpresence._unproved`, its Sequential beside a SpringTo under a Parallel is a group shape
# the model does not prove), taken on linux with the same rule; every frame of all five
# evaluates equal to the tree's (`pld-ir keys`: view, tier1 and overlay at every frame), so no
# picture of a supported example moved.
MODEL = {
    "linux": {
        "foundation_seams": "b0a4784a24710e1941c2d449154ea69113d0cd70ff93dbb319be4f7555b17f1b",
        "expr_surface": None,  # follows the host's BLAS kernel (the note above TRUNK)
        "vertex_form": "7b3f43aec66ff010ad30b7bc8511eb0ef2e2f7283af3c9f8c413a8be44f1ac86",  # moved as TRUNK's
        "circle_area": "80927385dd9917f335c5c4ecaf33cce15d5d19a7934a453c9bcd1597cbb03271",
        "camera_pixels": "7cde636d02c34eb37b0b2cf2042c8cf36e07054afab04fbadb86525610a1b083",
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
    assert set(NAMES) == set(TRUNK["linux"]) == set(MODEL["linux"]), \
        "a scene added to examples/SUPPORTED needs its trunk digest here"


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
    tree, only = _wire(_scene(script), LP.TREE), _wire(_scene(script), LP.TREE_ONLY)
    assert tree == only, f"{name}: the model's run changed the tree's wire"
    platform = "linux" if sys.platform.startswith("linux") else sys.platform
    from .base_outcomes import versionless

    want = TRUNK.get(platform, {}).get(name)
    if want is not None:
        assert hashlib.sha256(versionless(tree)).hexdigest() == want, f"{name}: the tree's wire is not trunk's"
    want = MODEL.get(platform, {}).get(name)
    if want is not None:
        assert hashlib.sha256(versionless(default)).hexdigest() == want, f"{name}: not the model's wire at stage C"
