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
NAMES = list(dict.fromkeys(line.split()[0] for listing in ("SUPPORTED", "SUPPORTED_VULKAN")
                           for line in (ROOT / "examples" / listing).read_text().splitlines()
                           if line.strip() and not line.startswith("#")))
# sha256 of each scene's wire at the base f5d13d3a0, compiled from the repository's root;
# None: compiled alone. Each digest is of the wire with schema_version's
# four bytes zeroed (`versionless`): a bump of the version moves no digest.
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
# And again when surfaces came to send light on in a scene that says nothing of it: an automatic fill of 1 is written, and its sky says
# that it casts no shadows, as one that is silent now does.
# ranked_dice's and birthday's were retaken when a text took the arrow its face lacks from Noto Sans Math,
# whose strokes are as heavy as its letters, and no longer from the equations' face.
# live_tangent's, orbit's and tangent_zoom's were retaken when the registers of a number that counts came to be worked out
# at a frame's opening (tex/following.py), in one group of their own; without that each gives the digest this replaced.
# Every one but foundation_seams', circle_area's and odd_sum's was retaken when a change of shape came into the object itself
# (docs/doperpowers/specs/2026-12-24-c3-change-of-shape.md): the wire says a change another way, and each scene draws the outlines,
# paint and order it drew.
# camera_pixels' and tangent_zoom's again when the camera's frame came to zoom by ratio (its script says the height with a tracker); nothing but the frame moved.
DIGESTS = {
    "linux": {
        "foundation_seams": "b0f026ea1a7bd0cb5efa5e5a2bd6b494696c4e8c9612e2ede0a35b1285104535",
        "expr_surface": None,  # its wire follows the host's BLAS kernel (the note above)
        # Native expressions stay live through the fades. Compared with the previous wire, the
        # only tracks removed were the released translation holds for vertex and rider and the
        # identity warps for drop and tangent. No other track changed.
        "vertex_form": "117e2b6844491eeca1f8e66b50ed0614df550a56a0b5eae67ab76794e59d3e7b",
        "circle_area": "4f3f717732933ea9db9e56059324ae9c4f1c1322c001e8729df1535e38931cb5",
        "camera_pixels": "ae5d6007207fd8d54d709432682ec89a9b41788996225366d71e11cd37ea895f",
        # The comparison's independent wait and capture add two timing intervals;
        # all 207 default frames keep their snapshot hashes.
        "live_tangent": "0c9dfb214b85c55fb3fa4945f5680d25c3e3083d405c77e90c3348e9b07dcbe5",
        "like_terms": "e974760f4fa51079243bd2f835934eec6fe19ce2c5c357f2c2523ffd83044ac5",
        "matrix_slot": "6f9903d58f3f099ef826d142375f3f18d933a66c76539f06487e380fc4b32c74",
        "ranked_dice": "5695e43d8d6d2dea9df64f0a211bda4af4a46ac3b71158e36e2f912a5bf8d292",
        "line_pencil": "8322044c759cf4365a20f14b4a31ffe1f644e96f21348d01ecdba6cdc621ee63",
        "birthday": "bc7cddf1bb0d64eede3488da938be77ee466efe7c45908e40adea9a70fce19a9",
        "one_stroke": "d7befaab9fe2ea1c79a928b66e1a0bb6e04e2a87caac7976a5d9cb85903bf3ae",
        "orbit": "f88801c00ec5a168a342ccb365f978fc12a0f9ec4f00c56c47903a0c15fc3cf1",
        "tangent_zoom": "752afae9694bc1e778b3fdcdfc5751ca81d5e7ab0b964a00063f3a4c8e2b07fa",
        "routes": "eeadd8d60bc2d8391f7e17f1898494aa4e0432816f9f511cce73fb4a98cc4cd0",
        "shear": "9027cdc7c1b062bb47ce5b170bd809e3aa880549ec44afc264d1d10ced39d0df",
        # A strip takes its width from the partition, not the sampled point.
        # This changes its corner expressions; all 160 frame keys
        # match the previous wire's (20a1e6614).
        "midpoint": "be59c2eed1287650ddaa6db2ecea8f7427b193174c77dd0fca508ec0a8c04068",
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


def versionless(wire: bytes) -> bytes:
    """`wire` with `schema_version`'s four bytes zeroed (in the ScenePackage table, as
    `core/tests/test_dash_bytes.versionless` locates them)."""
    import struct

    from palladion.ir import container, schema_fb as fb

    ir_offset = struct.unpack_from("<4sIIIQQQQ", wire, 0)[4]
    pkg = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0)
    at = ir_offset + pkg._tab.Pos + pkg._tab.Offset(4)
    assert struct.unpack_from("<I", wire, at)[0] == pkg.SchemaVersion()
    return wire[:at] + bytes(4) + wire[at + 4:]


def test_every_supported_example_is_listed() -> None:
    assert set(NAMES) == set(DIGESTS["linux"]), "a scene added to examples/SUPPORTED needs its digest here"


@pytest.mark.parametrize("name", NAMES)
def test_a_supported_example_compiles_to_the_recorded_wire(name, measured, monkeypatch) -> None:
    from palladion.narration.narration import UnboundSpeech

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
