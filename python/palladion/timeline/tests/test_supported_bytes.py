"""The supported examples' packages (C3 AD17): each scene of examples/SUPPORTED is compiled as the
examples job builds it (from the repository's root: a wire's sites name files from the working
directory), and its wire is byte-equal, by digest, to the one recorded here (from the base
f5d13d3a0, retaken where the comments below say so; a package is `pld-ir build` of the wire and
the blobs it names, so equal wires are equal packages). The digests were taken on linux; on a
platform without its own the example is compiled alone. Measuring needs
`pld-measure` (PALLADION_REQUIRE_TYPESET_TOOL) and a narrated example its speech in the local
blob store (the gate's `ci/blobs/k9.json`); without them the example is skipped, naming why."""

from __future__ import annotations

import hashlib
import os
import runpy
import sys
from pathlib import Path

import pytest

from palladion.mobject import using_measure_provider

# The line of `_wire`'s call the digests were taken with: camera_pixels' morph, made at compile,
# names its caller's line in a site, so its digest holds for this line alone (which these three
# lines of comment keep).
WIRE_LINE = 29


def _wire(scene):
    return scene.to_wire()  # WIRE_LINE


ROOT = Path(__file__).resolve().parents[4]
NAMES = list(dict.fromkeys(line.split()[0] for line in (ROOT / "examples" / "SUPPORTED").read_text().splitlines()
                           if line.strip() and not line.startswith("#")))
# sha256 of each scene's wire at the base f5d13d3a0, compiled from the repository's root;
# None: compiled alone. Each digest is of the wire with schema_version's
# four bytes zeroed (`base_outcomes.versionless`): a bump of the version moves no digest.
# expr_surface's wire depends on the host's CPU:
# the hosted unit runs 48851809391 (at 796e15bd) and 48875346196 (at a6d5d2c5), with no change
# between the two under python/, examples/, rust/, deps.lock, tools/env or tools/bootstrap,
# wrote 1a347eee… and d8fd8ada… for it; on one host its wire is 1a347eee… under OpenBLAS's
# SkylakeX kernel and d8fd8ada… under its Haswell, Zen, Sandybridge or Prescott one
# (OPENBLAS_CORETYPE), and the other four examples' wires do not move. All four digests here
# were retaken when MathTex's glyphs became LaTeX's own Computer Modern outlines
# (rust/palladion_typeset/src/cm.rs), which moved the glyph shapes and ink boxes the wires carry.
# foundation_seams', vertex_form's and circle_area's were retaken again when Text's default face
# became Noto Serif (the theme's `font`, written into each Text node): their titles and labels
# carry the family and Noto Serif's outlines and advances. With no family written, as before, the
# composed tree gives the digests these replaced, so nothing else moved them.
# All of them were retaken at schema 36, which has no runtime inputs: the
# expression ops after the third have lower numbers and the package has no table of inputs. Each
# wire dumps (`pld-ir dump`, its ops by name) equal to the wire before it.
# foundation_seams' and circle_area's were retaken at schema 37, which puts a narration's text and
# words in its clip; the other scenes' did not move.
# foundation_seams' was retaken when its sun got casts_shadows=False, when an environment that states
# none came to say so in its wire, and when the sun was said with P.Lamp, whose light has the lamp's
# place, a bare group, beside it.
# And again when a camera in perspective came to see to any distance: its far end is stated, and nothing else moved.
# ranked_dice's and birthday's were retaken when a text took the arrow its face lacks from Noto Sans Math,
# whose strokes are as heavy as its letters, and no longer from the equations' face.
# live_tangent's, orbit's and tangent_zoom's were retaken when the registers of a number that counts came to be worked out
# at a frame's opening (tex/following.py), in one group of their own; without that each gives the digest this replaced.
# tangent_zoom's again when the camera's frame came to move evenly.
DIGESTS = {
    "linux": {
        "foundation_seams": "781d623d675d1f9501cdb8e7fa5325f92fb7322da77649a20304324264df9c42",
        "expr_surface": None,  # its wire follows the host's BLAS kernel (the note above)
        # Native expressions stay live through the fades. Compared with the previous wire, the
        # only tracks removed were the released translation holds for vertex and rider and the
        # identity warps for drop and tangent. No other track changed.
        "vertex_form": "97a1cff67de434a57348ba0806e8e2f67bb28a3d41d2f45860439ffb8d7fd347",
        "circle_area": "4f3f717732933ea9db9e56059324ae9c4f1c1322c001e8729df1535e38931cb5",
        "camera_pixels": "c11452da82c324919dd5c6f1a5099f7dd1cead536c1df7e920cff1bf4f10e412",
        # The comparison's independent wait and capture add two timing intervals;
        # all 207 default frames keep their snapshot hashes.
        "live_tangent": "90876550e66f921f01173a4be8db1f341900400af3d4a87a453452527fcf303f",
        "like_terms": "f74490ebe20fc597cf589eb703c0637497710f81b03019efd919de0631bf4e27",
        "matrix_slot": "2aae195ab228567bdebda52e69a5390be04f39219cb295d8abc8a4a2afd261f8",
        "ranked_dice": "4d0ca65eb9672532da73e9028c6fb4b3658686273e0641b04b04f2a01d621070",
        "line_pencil": "c42725002d230a9d4ccf270a4dd261d9220b122fcdb06dd00f651fd474422d27",
        "birthday": "ecebf2519123bc4f4f29d2b86b5be64146e5d001e2819e839c5e8635cc56e45c",
        "one_stroke": "d467c44d208dea255bff7d2fba2ba8bff8666ac2d11a8e326fbe536dc6fb769e",
        "orbit": "b56c4942a2e761ab3ea2814ddd32ce0361e4b7ab4db174e78ac4f926c714a44f",
        "tangent_zoom": "62a13f16c8a645cb632f488f27d7fcd7b4bd9c9a63348afacc64a53e5d94f74a",
        "routes": "290a88134dd6f7d7731f78f0e1c6b809a23e6d1b74372b4eca9e0b4846b6e9e6",
        "shear": "0d798d70af169a9f7654c7f6b625febbc857068067242a2e06bffd45d2629e8a",
        # A strip takes its width from the partition, not the sampled point.
        # This changes its corner expressions; all 160 frame keys
        # match the previous wire's (20a1e6614).
        "midpoint": "4f3eef401af32468f4fab1446cb47124b7c1c89822b082f239a32ffbfa024437",
        # The cells that come on after the formula are over it by their paint ranks; they share no pixel.
        "odd_sum": "39d174919237849a083736d6b2ad4647be4296a3ee60082cdc62733ef9d0e710",
        "plate": None, "open_sea": None,  # their shaders' code, which follows the interface, is in the wire, and numpy's transforms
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
    assert set(NAMES) == set(DIGESTS["linux"]), "a scene added to examples/SUPPORTED needs its digest here"


@pytest.mark.parametrize("name", NAMES)
def test_a_supported_example_compiles_to_the_recorded_wire(name, measured, monkeypatch) -> None:
    from palladion.narration.narration import UnboundSpeech

    from .base_outcomes import versionless

    monkeypatch.chdir(ROOT)
    monkeypatch.setattr(sys, "argv", [str(ROOT / "examples" / name / "scene.py")])
    try:
        wire = _wire(_scene(Path("examples") / name / "scene.py"))
    except UnboundSpeech as e:
        pytest.skip(f"{name}: its speech is not in the local blob store (ci/blobs/k9.json): {e}")
    platform = "linux" if sys.platform.startswith("linux") else sys.platform
    want = DIGESTS.get(platform, {}).get(name)
    if want is not None:
        assert hashlib.sha256(versionless(wire)).hexdigest() == want, f"{name}: the wire moved"
