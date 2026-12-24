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
# All of them, here and in MODEL, were retaken at schema 36, which has no runtime inputs: the
# expression ops after the third have lower numbers and the package has no table of inputs. Each
# wire dumps (`pld-ir dump`, its ops by name) equal to the wire before it.
# foundation_seams' and circle_area's were retaken at schema 37, which puts a narration's text and
# words in its clip; the other scenes' did not move.
# foundation_seams' was retaken when its sun got casts_shadows=False.
# birthday's and ranked_dice's were retaken when the arrow in their captions ("23 → 30 people"), which
# Noto Serif lacks, came from Noto Sans Math, as heavy as the letters, and no longer from Palladion Math.
TRUNK = {
    "linux": {
        "foundation_seams": "8716ac1364e8e59df2d1b8b2ab70b6811e95e2cc4fbded7f690f1726c3b2d257",
        "expr_surface": None,  # its wire follows the host's BLAS kernel (the note above TRUNK)
        # Native expressions stay live through the fades. Compared with the previous wire, the
        # only tracks removed were the released translation holds for vertex and rider and the
        # identity warps for drop and tangent. No other track changed on either arm.
        "vertex_form": "97a1cff67de434a57348ba0806e8e2f67bb28a3d41d2f45860439ffb8d7fd347",
        "circle_area": "4f3f717732933ea9db9e56059324ae9c4f1c1322c001e8729df1535e38931cb5",
        "camera_pixels": "d7bf87e478b208a85473e9c366c2c501a83e260f273172e4467490a5db6d0947",
        # The comparison's independent wait and capture add two timing intervals;
        # all 207 default frames keep their snapshot hashes on both arms.
        "live_tangent": "b2a67cf864e958ffb2de11eab1b96b762003e29c80010ac460592c435072c776",
        "like_terms": "f74490ebe20fc597cf589eb703c0637497710f81b03019efd919de0631bf4e27",
        "matrix_slot": "2aae195ab228567bdebda52e69a5390be04f39219cb295d8abc8a4a2afd261f8",
        "ranked_dice": "4d0ca65eb9672532da73e9028c6fb4b3658686273e0641b04b04f2a01d621070",
        "line_pencil": "c42725002d230a9d4ccf270a4dd261d9220b122fcdb06dd00f651fd474422d27",
        "birthday": "ecebf2519123bc4f4f29d2b86b5be64146e5d001e2819e839c5e8635cc56e45c",
        "one_stroke": "d467c44d208dea255bff7d2fba2ba8bff8666ac2d11a8e326fbe536dc6fb769e",
        "orbit": "164fb0e363bd32c3e3d633439d37b10a4e433fb4461105ba2fb5eb5e1599ef45",
        "tangent_zoom": "3a25e993a3bbb0a5e6c3f3694b4f7f4b90b5fdfde1473297cfc8037f806c1d58",
        "routes": "290a88134dd6f7d7731f78f0e1c6b809a23e6d1b74372b4eca9e0b4846b6e9e6",
        "shear": "0d798d70af169a9f7654c7f6b625febbc857068067242a2e06bffd45d2629e8a",
        # A strip takes its width from the partition, not the sampled point.
        # This changes its corner expressions; all 160 frame keys on both
        # arms match the previous wires (20a1e6614).
        "midpoint": "4f3eef401af32468f4fab1446cb47124b7c1c89822b082f239a32ffbfa024437",
        "odd_sum": "584d3fc8f5ddcf27822b0b60f00a72406573cbc125a6eed32283c9645c9b56d6",
        "disc_method": None,  # its solids' points are NumPy's sines, whose last bits follow the host's CPU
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
        "foundation_seams": "8716ac1364e8e59df2d1b8b2ab70b6811e95e2cc4fbded7f690f1726c3b2d257",
        "expr_surface": None,  # follows the host's BLAS kernel (the note above TRUNK)
        "vertex_form": "dab1652465887d6b4de96f90be08b6ed22dbb9f5ffc9aae4a1b247c4c926ca0a",  # moved as TRUNK's
        "circle_area": "4717778b0ac04672345715af85f75de78364607a29c00452372cb356af099ec8",
        "camera_pixels": "52e4c3d7eea364401e4b45c9aa4ccda7d37996d5f81ab953d21c7b47d8f58149",
        # Sequential under Parallel takes the tree arm, dropping redundant PaintRank properties.
        "live_tangent": "b2a67cf864e958ffb2de11eab1b96b762003e29c80010ac460592c435072c776",
        "like_terms": "f74490ebe20fc597cf589eb703c0637497710f81b03019efd919de0631bf4e27",
        "matrix_slot": "2aae195ab228567bdebda52e69a5390be04f39219cb295d8abc8a4a2afd261f8",
        "ranked_dice": "1e33cab65c797c8403081a0c452a25f4b22791e17479739fe71df953456e308e",
        "line_pencil": "50674451cfe367dc57c5c21406caf03e4240c8ec8046e7a3d53f2a965b753ae2",
        "birthday": "ecebf2519123bc4f4f29d2b86b5be64146e5d001e2819e839c5e8635cc56e45c",
        "one_stroke": "5fc32c94ac28d600705990534d65d77d330e14dc56e528f388ab5c1f296311df",
        "orbit": "a57f037225a169b88c4f14ffd38770d6bcbfff7f7412399d512a5a66e83dd598",
        "tangent_zoom": "3a25e993a3bbb0a5e6c3f3694b4f7f4b90b5fdfde1473297cfc8037f806c1d58",
        "routes": "577867940ddaf4407aaebd8e26ba302c08ba1aea8ce9437d0d034c8897876606",
        "shear": "0d798d70af169a9f7654c7f6b625febbc857068067242a2e06bffd45d2629e8a",
        "midpoint": "5587ef0bbfd24ae9581c725613c0efc654921ba205cac6c27ba65f0b582286a4",
        "odd_sum": "584d3fc8f5ddcf27822b0b60f00a72406573cbc125a6eed32283c9645c9b56d6",
        "disc_method": None,  # its solids' points are NumPy's sines, whose last bits follow the host's CPU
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
