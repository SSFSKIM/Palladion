"""The supported examples' packages (C3 AD17): each scene of examples/SUPPORTED is compiled as the
examples job builds it (from the repository's root: a wire's sites name files from the working
directory). Its wire on the tree's presence (`listpresence.TREE`, the default before stage C) is
byte-equal to its wire with the model never run (`listpresence.TREE_ONLY`) and, by digest, to
TRUNK's (the base f5d13d3a0's, retaken when Tex glyphs became LaTeX's Computer Modern outlines
and when Text's default face became Noto Serif; a package is `pld-ir build` of the wire and the
blobs it names, so equal wires are equal packages); its explicit model wire is compared with the
digest stage C took. Native builds use the tree. The digests were taken on linux; a
platform without its own is compared with the tree-only wire alone. Measuring needs
`pld-measure` (PALLADION_REQUIRE_TYPESET_TOOL) and a narrated example its speech in the local
blob store (the gate's `ci/blobs/k9.json`); without them the example is skipped, naming why.
(The docstring's length keeps `_wire`'s call on WIRE_LINE.)"""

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
# (OPENBLAS_CORETYPE), and the other four examples' wires do not move. All four digests here and
# in MODEL were retaken when MathTex's glyphs became LaTeX's own Computer Modern outlines
# (rust/palladion_typeset/src/cm.rs), which moved the glyph shapes and ink boxes the wires carry.
# foundation_seams', vertex_form's and circle_area's were retaken again when Text's default face
# became Noto Serif (the theme's `font`, written into each Text node): their titles and labels
# carry the family and Noto Serif's outlines and advances. With no family written, as before, the
# composed tree gives the digests these replaced, so nothing else moved them.
TRUNK = {
    "linux": {
        "foundation_seams": "3d4194b5cc039d593992489e4f221e9c3ed0651a0caa590b418710bf8b7417b6",
        "expr_surface": None,  # its wire follows the host's BLAS kernel (the note above TRUNK)
        # Native expressions stay live through the fades. Compared with the previous wire, the
        # only tracks removed were the released translation holds for vertex and rider and the
        # identity warps for drop and tangent. No other track changed on either arm.
        "vertex_form": "b4848cdb3167648074d9316a89e0594444fc66928c3c7e50ce20af8b914252b1",
        "circle_area": "2e84b02b00279a28adf6e5107f0bac435e6fcecee0b75d019fb43a88d92eda8f",
        "camera_pixels": "675fc99d8a9eef1dc9a8458fcfac33976f60bc3bb627c86d77c78c8ca31971a6",
        # The comparison's independent wait and capture add two timing intervals;
        # all 207 default frames keep their snapshot hashes on both arms.
        "live_tangent": "6d98253622af723adbf34e552afda7bd5d64573b797f3cfe1fb787582d695fbc",
        "like_terms": "a2cbf32aa6ce9d8edb137f2bbdb5a7cc9b9c6e8a5251f4651190a40091385d5e",
        "matrix_slot": "1bdfe70a4fdab11410988b7c13642a56cc876e24e5fb9614d5dc4f8a461fc8e5",
        "ranked_dice": "45fb97c4ba2453edee704d03425087dbf905282f61410b1c6c90678d2beab49d",
        "line_pencil": "ee825d096c889c6079c1b6d646949f4e0375b357c2863b220f43790c760f01d5",
        "birthday": "73473b2e05cc62d5f801eb19229efdebf5b04d166a2b660d14e2e6dcdb854764",
        "one_stroke": "cbfff4c5ed3fd714bf24832bd888d2ca984da98348ee03679e97733994d6335b",
        "orbit": "51af3e7fc60fb63f1c35756c9b89213f22f755d01ff84a581198176024ea428b",
        "tangent_zoom": "90fe4e48731763cbe86d859d911db6c361b8ad363df0ee87e406f4264a083ef2",
        "routes": "959b204bd764f01e49bbe43bc3520afaf83508023420f30bd59de17ff29206b0",
        "shear": "9f95ff8716eaea22c1679e39763acab00e9729c9e350fe11d010581c511cafbd",
        # A strip takes its width from the partition, not the sampled point.
        # This changes its corner expressions; all 160 frame keys on both
        # arms match the previous wires (20a1e6614).
        "midpoint": "7040a5c84b83ce8d87c2f8260f005d56c9fa4e33d5028fa86c2c6cc7cf95cd9c",
        "odd_sum": "c2324a4c5b1bcd70472c856db4f43f72bcb760f6d535fb30c95aebec8ab97f2b",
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
        "foundation_seams": "3d4194b5cc039d593992489e4f221e9c3ed0651a0caa590b418710bf8b7417b6",
        "expr_surface": None,  # follows the host's BLAS kernel (the note above TRUNK)
        "vertex_form": "d95429da0283f156dd161f7e63d7d5a380172d575c80aa74347b3aa250e34037",  # moved as TRUNK's
        "circle_area": "06c43f13f3a4bf87a3895d9fb984ae11e46f2b5aa30246b7215b2bb03c2bf63d",
        "camera_pixels": "d304086212fb9911dfbddff5f170fc0e423177f921463e61e104db6c5db48832",
        # Sequential under Parallel takes the tree arm, dropping redundant PaintRank properties.
        "live_tangent": "6d98253622af723adbf34e552afda7bd5d64573b797f3cfe1fb787582d695fbc",
        "like_terms": "a2cbf32aa6ce9d8edb137f2bbdb5a7cc9b9c6e8a5251f4651190a40091385d5e",
        "matrix_slot": "1bdfe70a4fdab11410988b7c13642a56cc876e24e5fb9614d5dc4f8a461fc8e5",
        "ranked_dice": "ea809a8bc569b221dab6c776d3b4d3c4240381d0f0bdbe2425465f4db66e4a9e",
        "line_pencil": "46f23bcdc9bbbd9190fd8fe24242fbfc7d9dfab1644af3bca57d0b9f1824bc35",
        "birthday": "73473b2e05cc62d5f801eb19229efdebf5b04d166a2b660d14e2e6dcdb854764",
        "one_stroke": "184af2b4786341d96878d26191ccbce9ccb93d65775a80c6141eeb60f19be280",
        "orbit": "9181ffdcf2cbb7b535566f071cd480a484e70cfa641c2a2a2d0ab7d346d42a30",
        "tangent_zoom": "90fe4e48731763cbe86d859d911db6c361b8ad363df0ee87e406f4264a083ef2",
        "routes": "34cd07c9a341795ea18a4db56165c7ed17fc209da4b9cb7dcffcc0561df08671",
        "shear": "9f95ff8716eaea22c1679e39763acab00e9729c9e350fe11d010581c511cafbd",
        "midpoint": "56fe32765e1c88574c6c659054791b61fd09b1fe2e88d285be1768c8f8d5b743",
        "odd_sum": "c2324a4c5b1bcd70472c856db4f43f72bcb760f6d535fb30c95aebec8ab97f2b",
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
    assert default == only, f"{name}: a historical replay changed the native wire"
    assert tree == only, f"{name}: the model's run changed the tree's wire"
    platform = "linux" if sys.platform.startswith("linux") else sys.platform
    from .base_outcomes import versionless

    want = TRUNK.get(platform, {}).get(name)
    if want is not None:
        assert hashlib.sha256(versionless(tree)).hexdigest() == want, f"{name}: the tree's wire is not trunk's"
    want = MODEL.get(platform, {}).get(name)
    if want is not None:
        model = _wire(_scene(script), LP.MODEL)
        assert hashlib.sha256(versionless(model)).hexdigest() == want, f"{name}: not the model's wire at stage C"
