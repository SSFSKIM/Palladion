"""Generated images and videos declared from a scene (C3 V3; C6-D6, C6-D10): the request
each verb writes, its refusals at the author's line, its binding read back through C6's
formats, and the video's fixed leaf on the timeline."""

from __future__ import annotations

import dataclasses
import importlib.util
import inspect
import json
import math
import warnings
from fractions import Fraction
from pathlib import Path

import pytest

from palladion.core.timing import to_flicks
from palladion.generation import GeneratedImage, GeneratedVideo, GenerationWarning
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.default import current_theme, set_theme
from palladion.timeline import Scene
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.codes import LOCK_KIND_MISMATCH
from palladion_materializer.formats import LockDirectory, binding_status, request_hash, request_identity
from palladion_materializer.plates import plate

MATERIALIZER = Path(__file__).resolve().parents[3] / "palladion_materializer"
FIXTURE = MATERIALIZER / "fixtures" / "s4-narration"
SPEECH = json.loads((FIXTURE / "riemann.requests.json").read_text())["requests"][0]
SPEECH_SPEC = {k: v for k, v in SPEECH["spec"].items() if k != "text"}
IMAGE_MODEL = "openai/gpt-image-2.6-flare"
FLICKS = 705_600_000
BLOB = "sha256:" + "ab" * 32


def _entries():
    """The materializer's own builders of valid lock entries (its tests' `entries.py`)."""
    spec = importlib.util.spec_from_file_location("_c6_entries", MATERIALIZER / "tests" / "entries.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def here(after: int = 1) -> int:
    """The caller's line plus `after`: where the call a test makes next is written."""
    return inspect.currentframe().f_back.f_lineno + after


@pytest.fixture
def store(tmp_path: Path) -> BlobStore:
    return BlobStore(tmp_path / "blobs")


@pytest.fixture
def scene(tmp_path: Path, store: BlobStore) -> Scene:
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", store
    s._dir = tmp_path
    return s


def without_origin(request: dict) -> dict:
    return {k: v for k, v in request.items() if k != "origin"}


# -- the written request ---------------------------------------------------------------------
def test_an_image_writes_exactly_its_frozen_spec(scene) -> None:
    line = here()
    img = scene.image("gen/sky", "a nebula", model=IMAGE_MODEL)
    assert isinstance(img, GeneratedImage)
    assert without_origin(img.request) == {
        "id": "gen/sky", "kind": "image", "tier": "draft",
        "spec": {"provider": "openrouter", "model": IMAGE_MODEL, "prompt": "a nebula", "aspect": [16, 9]},
    }
    assert img.request["origin"]["line"] == line and img.request["origin"]["file"].endswith("test_generation.py")


def test_a_video_writes_exactly_its_frozen_spec(scene) -> None:
    vid = scene.video("gen/clip", "push in", duration_s=5)
    assert isinstance(vid, GeneratedVideo)
    assert without_origin(vid.request) == {
        "id": "gen/clip", "kind": "video", "tier": "draft",
        "spec": {"provider": "openrouter", "model": "alibaba/wan-3.0", "prompt": "push in", "duration_s": 5,
                 "aspect": [16, 9], "audio": False},
    }


def test_every_keyword_given_lands_where_c6_reads_it(scene) -> None:
    ref = scene.image("gen/ref", "a style", model=IMAGE_MODEL)
    img = scene.image("gen/sky", "a nebula", model="openai/gpt-image-2.6-sunburst", aspect=(1, 1),
                      background="transparent", seed=7, references=(ref, BLOB), tier="final", quality="medium",
                      attempt_cap={"final": 2})
    assert without_origin(img.request) == {
        "id": "gen/sky", "kind": "image", "tier": "final",
        "spec": {"provider": "openrouter", "model": "openai/gpt-image-2.6-sunburst", "prompt": "a nebula",
                 "aspect": [1, 1], "background": "transparent", "seed": 7},
        "conditioning": [{"role": "reference", "source": {"kind": "asset", "id": "gen/ref"}},
                         {"role": "reference", "source": {"kind": "blob", "blob": BLOB}}],
        "renditions": {"final": {"quality": "medium"}},
        "attempt_cap": {"final": 2},
    }
    base = scene.video("gen/base", "a drone shot", duration_s=4)
    vid = scene.video("gen/clip", "push in", duration_s=5, aspect=[9, 16], audio=True, seed=3,
                      reference_video=base, tier="final", resolution="720p", attempt_cap={"draft": 4, "final": 1})
    assert without_origin(vid.request) == {
        "id": "gen/clip", "kind": "video", "tier": "final",
        "spec": {"provider": "openrouter", "model": "alibaba/wan-3.0", "prompt": "push in", "duration_s": 5,
                 "aspect": [9, 16], "audio": True, "seed": 3},
        "conditioning": [{"role": "reference_video", "source": {"kind": "asset", "id": "gen/base"}}],
        "renditions": {"final": {"resolution": "720p"}},
        "attempt_cap": {"draft": 4, "final": 1},
    }


def test_a_keyword_not_given_leaves_its_key_out(scene) -> None:
    img = scene.image("gen/sky", "a nebula", model=IMAGE_MODEL, seed=None, background=None)
    vid = scene.video("gen/clip", "push in", duration_s=5, seed=None)
    for r in (img.request, vid.request):
        assert not {"conditioning", "renditions", "attempt_cap"} & set(r)
        assert not {"seed", "background"} & set(r["spec"])
        assert None not in r["spec"].values()


def test_the_aspect_not_given_is_the_scenes_frame_reduced(tmp_path, store) -> None:
    old = set_theme(dataclasses.replace(current_theme(), pixel_width=1080, pixel_height=1920))
    try:
        s = Scene(fps=30)
    finally:
        set_theme(old)
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", store
    assert s.image("gen/tall", "a tower", model=IMAGE_MODEL).request["spec"]["aspect"] == [9, 16]
    assert s.video("gen/tall-clip", "a tower", duration_s=2).request["spec"]["aspect"] == [9, 16]


def test_extra_keywords_go_into_the_spec_unchanged_and_c6_refuses_an_unknown_one(scene) -> None:
    line = here(2)
    with pytest.raises(DiagnosticError) as e:
        scene.image("gen/sky", "a nebula", model=IMAGE_MODEL, style="oil")
    assert e.value.code == "MANIFEST_INVALID" and "style" in str(e.value) and e.value.line == line


# -- refusals at the author's line -----------------------------------------------------------
@pytest.mark.parametrize("kw, code, says", [
    ({"audio": None}, "MANIFEST_INVALID", "audio"),  # a null: always written, so refused, never dropped
    ({"attempt_cap": 3}, "MANIFEST_INVALID", "attempt_cap"),  # the speech form
    ({"resolution": "480p", "tier": "final"}, "MANIFEST_INVALID", "resolution"),  # not a final rendition
    ({"tier": "preview"}, "MANIFEST_INVALID", "tier"),
    ({"duration_s": 31}, "MANIFEST_INVALID", "duration_s"),
    ({"references": (BLOB,), "reference_video": "sha256:" + "cd" * 32}, "CONDITIONING_UNSUPPORTED", "reference"),
])
def test_a_video_c6_refuses_raises_at_the_authors_line(scene, kw, code, says) -> None:
    kw = {"duration_s": 5, **kw}
    line = here(2)
    with pytest.raises(DiagnosticError) as e:
        scene.video("gen/clip", "push in", **kw)
    assert e.value.code == code and says in str(e.value)
    assert (Path(e.value.file).name, e.value.line) == ("test_generation.py", line)
    assert "gen/clip" in str(e.value)
    assert scene.requests == [] and scene.video("gen/clip", "push in", duration_s=5)  # nothing was declared


@pytest.mark.parametrize("kw, code", [
    ({"quality": "ultra"}, "MANIFEST_INVALID"),
    ({"background": "clear"}, "MANIFEST_INVALID"),
    ({"seed": "7"}, "MANIFEST_INVALID"),
    ({"references": ("not-a-blob",)}, "MANIFEST_INVALID"),
    ({"references": (BLOB,) * 17}, "CONDITIONING_UNSUPPORTED"),
])
def test_an_image_c6_refuses_raises_at_the_authors_line(scene, kw, code) -> None:
    line = here(2)
    with pytest.raises(DiagnosticError) as e:
        scene.image("gen/sky", "a nebula", model=IMAGE_MODEL, **kw)
    assert e.value.code == code and e.value.line == line


def test_an_asset_reference_must_be_of_the_kind_its_role_takes(scene) -> None:
    img = scene.image("gen/still", "a still", model=IMAGE_MODEL)
    with pytest.raises(DiagnosticError) as e:
        scene.video("gen/clip", "push in", duration_s=5, reference_video=img)
    assert e.value.code == "CONDITIONING_UNSUPPORTED"
    vid = scene.video("gen/base", "push in", duration_s=5)
    with pytest.raises(DiagnosticError) as e:
        scene.image("gen/sky", "a nebula", model=IMAGE_MODEL, references=(vid,))
    assert e.value.code == "CONDITIONING_UNSUPPORTED"


def test_a_reference_is_an_asset_of_this_scene_or_a_blob(scene, tmp_path, store) -> None:
    other = Scene(fps=30)
    other.lock_dir, other.blob_store = tmp_path / "other.lock", store
    foreign = other.image("gen/ref", "a style", model=IMAGE_MODEL)
    with pytest.raises(ValueError, match="another scene"):
        scene.image("gen/sky", "a nebula", model=IMAGE_MODEL, references=(foreign,))
    with pytest.raises(TypeError, match="reference"):
        scene.image("gen/sky", "a nebula", model=IMAGE_MODEL, references=(tmp_path / "ref.png",))
    one = scene.image("gen/one", "a style", model=IMAGE_MODEL, references=BLOB)  # one, not a sequence of letters
    assert one.request["conditioning"] == [{"role": "reference", "source": {"kind": "blob", "blob": BLOB}}]


# -- the scene's requests -------------------------------------------------------------------
def test_requests_are_every_kind_in_declaration_order_and_ids_are_unique_across_kinds(scene) -> None:
    scene.video("gen/clip", "push in", duration_s=5)
    n = scene.narrate("narr/intro", SPEECH["spec"]["text"], **SPEECH_SPEC)
    scene.image("gen/sky", "a nebula", model=IMAGE_MODEL)
    assert [(r["id"], r["kind"]) for r in scene.requests] == [
        ("gen/clip", "video"), ("narr/intro", "speech"), ("gen/sky", "image")]
    assert scene.speech_requests == [n.request]
    lines, errors = [], []
    with pytest.raises(DiagnosticError, match="declared twice") as e:  # the runner's diagnostic exit
        lines.append(here()), scene.image("narr/intro", "a nebula", model=IMAGE_MODEL)
    errors.append(e.value)
    with pytest.raises(DiagnosticError, match="declared twice") as e:
        lines.append(here()), scene.video("gen/sky", "push in", duration_s=5)
    errors.append(e.value)
    with pytest.raises(DiagnosticError, match="declared twice") as e:
        lines.append(here()), scene.narrate("gen/clip", SPEECH["spec"]["text"], **SPEECH_SPEC)
    errors.append(e.value)
    assert [(err.code, Path(err.file).name, err.line) for err in errors] == [
        ("MANIFEST_INVALID", "test_generation.py", line - 1) for line in lines]
    assert len(scene.requests) == 3


# -- binding ----------------------------------------------------------------------------------
def test_an_unbound_asset_carries_its_plate_and_the_final_declared_size(scene, store) -> None:
    img = scene.image("gen/sky", "a nebula", model=IMAGE_MODEL)
    vid = scene.video("gen/clip", "push in", duration_s=5)
    final = scene.video("gen/final", "push in", duration_s=5, tier="final")
    for h in (img, vid, final):
        assert h.status.status == "PLACEHOLDER" and not h.bound
        assert h.entry is None and h.blob is None and h.media is None
        assert h.plate == plate(h.request, store) and store.has(h.plate.blob)
        assert h.size == plate({**h.request, "tier": "final"}, store).size  # the final's, at either tier
    assert img.size == (1536, 864) and vid.size == (1920, 1080) and final.size == (1920, 1080)
    assert vid.plate.size == (1920, 1080)  # a plate's size is the final rendition's too (C6's plates.declared_size)
    assert vid.plate.duration_flicks == 5 * FLICKS
    scene.to_wire()  # an unbound image or video does not stop the build
    assert scene.unbound == []


def _bind(scene, store, handle_request: dict, *, tier: str = "final", media: dict | None = None,
          rendition: dict | None = None, request: dict | None = None, pins: list | None = None) -> dict:
    """Writes a valid lock entry for `request` (by default the handle's) under its id, its
    blob in `store`, built with the materializer's own entry builder."""
    blob = store.put_bytes(b"delivered " + handle_request["id"].encode())
    request = request or handle_request
    entry = _entries().video_entry(blob, request)
    size = len(b"delivered " + handle_request["id"].encode())
    entry.update(kind=request["kind"], tier=tier, size=size, conditioning=pins or [],
                 rendition=rendition or entry["rendition"])
    entry["request"] = request_identity(request)
    entry["provenance"]["generated_rendition"] = entry["rendition"]
    if media is not None:
        entry["media"] = media
    if tier == "draft":
        entry["go_ahead"] = None
    LockDirectory.create(scene.lock_dir, "p", "scene").write_asset(handle_request["id"], entry)
    return entry


IMAGE_MEDIA = {"container": "png", "width": 1536, "height": 864}


def _request(kind: str, asset_id: str, tier: str, **spec) -> dict:
    """The request a verb writes, for writing its entry before the scene declares it."""
    base = {"provider": "openrouter", "aspect": [16, 9]}
    if kind == "video":
        base.update(model="alibaba/wan-3.0", audio=False)
    return {"id": asset_id, "kind": kind, "tier": tier, "spec": {**base, **spec}}


def test_a_bound_image_gives_its_blob_and_media_and_keeps_its_declared_size(scene, store) -> None:
    req = _request("image", "gen/sky", "final", model=IMAGE_MODEL, prompt="a nebula")
    entry = _bind(scene, store, req, rendition={"quality": "high"},
                  media={**IMAGE_MEDIA, "width": 1500, "height": 850})
    with warnings.catch_warnings():
        warnings.simplefilter("error")  # nothing to warn of
        img = scene.image("gen/sky", "a nebula", model=IMAGE_MODEL, tier="final")
    assert request_hash(img.request) == entry["request_hash"]
    assert img.bound and img.status.status == "LOCKED" and img.plate is None
    assert img.entry == entry and img.blob == entry["blob"] and img.media == entry["media"]
    assert img.size == (1536, 864)  # declared, never the delivered media's


def test_a_bound_video_gives_its_blob_and_media(scene, store) -> None:
    req = _request("video", "gen/clip", "final", prompt="push in", duration_s=5)
    entry = _bind(scene, store, req)
    vid = scene.video("gen/clip", "push in", duration_s=5, tier="final")
    assert vid.bound and vid.blob == entry["blob"] and vid.media["duration_flicks"] == 5 * FLICKS
    assert vid.size == (1920, 1080) and vid.plate is None


def test_a_draft_bound_where_final_is_wanted_warns_and_keeps_the_final_size(scene, store) -> None:
    req = _request("video", "gen/clip", "final", prompt="push in", duration_s=5)
    draft_media = {**_entries().video_entry()["media"], "width": 854, "height": 480}
    _bind(scene, store, req, tier="draft", rendition={"resolution": "480p"}, media=draft_media)
    line = here(2)
    with pytest.warns(UserWarning, match="DRAFT_ASSET_BOUND.*gen/clip") as w:
        vid = scene.video("gen/clip", "push in", duration_s=5, tier="final")
    assert vid.bound and vid.status.draft_bound and vid.media["width"] == 854
    assert vid.size == (1920, 1080)
    assert (Path(w[0].filename).name, w[0].lineno) == ("test_generation.py", line)
    assert w[0].message.code == "DRAFT_ASSET_BOUND" and w[0].message.asset_id == "gen/clip"


def test_a_changed_request_stays_bound_and_warns_stale(scene, store) -> None:
    req = _request("image", "gen/sky", "draft", model=IMAGE_MODEL, prompt="a nebula")
    entry = _bind(scene, store, req, tier="draft", rendition={"quality": "low"}, media=IMAGE_MEDIA)
    with pytest.warns(UserWarning, match="STALE_CONDITIONING.*gen/sky"):
        img = scene.image("gen/sky", "a brighter nebula", model=IMAGE_MODEL)
    assert img.bound and img.blob == entry["blob"] and img.status.status == "STALE_CONDITIONING"
    scene.to_wire()  # a warning, not a refusal


def test_an_entry_whose_blob_is_missing_is_refused_at_the_hand_over(scene, store, tmp_path) -> None:
    req = _request("image", "gen/sky", "draft", model=IMAGE_MODEL, prompt="a nebula")
    entry = _bind(scene, store, req, tier="draft", rendition={"quality": "low"}, media=IMAGE_MEDIA)
    store.path(entry["blob"]).unlink()
    img = scene.image("gen/sky", "a nebula", model=IMAGE_MODEL)  # the script runs on, with its plate
    assert not img.bound and img.status.status == "LOCK_BLOB_MISSING" and img.plate is not None
    with pytest.raises(DiagnosticError) as e:
        scene.to_wire()
    assert e.value.code == "LOCK_BLOB_MISSING" and "gen/sky" in str(e.value)


def test_an_entry_whose_approval_names_another_blob_is_refused(scene, store) -> None:
    req = _request("image", "gen/sky", "draft", model=IMAGE_MODEL, prompt="a nebula")
    entry = _bind(scene, store, req, tier="draft", rendition={"quality": "low"}, media=IMAGE_MEDIA)
    path = Path(scene.lock_dir) / "assets" / "gen" / "sky.json"
    entry["approval"]["blob"] = "sha256:" + "0" * 64
    path.write_text(json.dumps(entry))
    img = scene.image("gen/sky", "a nebula", model=IMAGE_MODEL)
    assert img.status.status == "LOCK_BLOB_MISMATCH" and not img.bound
    with pytest.raises(DiagnosticError) as e:
        scene.to_wire()
    assert e.value.code == "LOCK_BLOB_MISMATCH"


def test_a_malformed_entry_is_refused_at_the_hand_over(scene, store, tmp_path) -> None:
    path = Path(scene.lock_dir) / "assets" / "gen" / "sky.json"
    path.parent.mkdir(parents=True)
    path.write_text("{ not json")
    img = scene.image("gen/sky", "a nebula", model=IMAGE_MODEL)
    assert not img.bound and img.status.status == "malformed" and img.plate is not None
    with pytest.raises(DiagnosticError) as e:
        scene.to_wire()
    assert e.value.code == "LOCK_INVALID" and "scene.lock/assets/gen/sky.json" in str(e.value)
    assert str(tmp_path) not in str(e.value)


@pytest.mark.parametrize("held", ["speech", "image"])
def test_an_entry_of_another_kind_at_a_declared_id_is_refused_through_c6s_binding_status(scene, store,
                                                                                         held) -> None:
    """A valid entry of another kind at the id is C6's LOCK_KIND_MISMATCH: the status is the one
    `binding_status` gives, the script runs on with its plate, and the hand-over refuses it."""
    if held == "speech":  # a narration's entry where the scene declares an image
        entry = _entries().speech_entry(store)
        LockDirectory.create(scene.lock_dir, "p", "scene").write_asset("gen/sky", entry)
        h = scene.image("gen/sky", "a nebula", model=IMAGE_MODEL)
        says = "holds a speech entry at 'gen/sky' and the scene declares an image there"
    else:  # an image's entry where the scene declares a video
        entry = _bind(scene, store, _request("image", "gen/sky", "final", model=IMAGE_MODEL, prompt="a nebula"),
                      rendition={"quality": "high"}, media=IMAGE_MEDIA)
        h = scene.video("gen/sky", "push in", duration_s=5)
        says = "holds an image entry at 'gen/sky' and the scene declares a video there"
    assert h.status == binding_status(h.request, entry, store)  # C6's call, its status unchanged
    assert h.status.status == LOCK_KIND_MISMATCH and says in h.status.reason
    assert not h.bound and h.entry is None and h.plate == plate(h.request, store) and h.rejected
    with pytest.raises(DiagnosticError) as e:
        scene.to_wire()
    assert e.value.code == LOCK_KIND_MISMATCH and "gen/sky" in str(e.value) and says in str(e.value)


# -- the video's leaf -----------------------------------------------------------------------
@pytest.mark.parametrize("fps, duration_s, frames", [
    (30, 5, 150), (24, 7, 168), (Fraction(30000, 1001), 5, 150), (Fraction(30000, 1001), 2, 60),
    (Fraction(24000, 1001), 30, 720),
])
def test_the_video_leaf_lasts_its_duration_rounded_up_to_the_frame_grid(tmp_path, store, fps, duration_s,
                                                                         frames) -> None:
    s = Scene(fps=fps)
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", store
    vid = s.video("gen/clip", "push in", duration_s=duration_s)
    assert frames == math.ceil(duration_s * fps)
    assert vid.length[0] == "fixed" and to_flicks(vid.length[1]) == frames * s.core.frame
    assert to_flicks(vid.length[1]) >= duration_s * FLICKS


# -- review fixes ---------------------------------------------------------------------------
@pytest.mark.parametrize("extra", [{"scene": "x"}, {"self": 1}, {"provider": "elsewhere"}])
def test_any_unknown_keyword_reaches_the_spec_and_c6s_refusal(scene, extra) -> None:
    for declare in (lambda: scene.video("gen/clip", "push in", duration_s=5, **extra),
                    lambda: scene.image("gen/sky", "a nebula", model=IMAGE_MODEL, **extra)):
        with pytest.raises(DiagnosticError) as e:
            declare()
        assert e.value.code == "MANIFEST_INVALID" and next(iter(extra)) in str(e.value)


def _reference_video_bound(scene, store, pinned: str) -> None:
    """A final video entry made with `pinned` as its reference video."""
    req = _request("video", "gen/clip", "final", prompt="push in", duration_s=5)
    req["conditioning"] = [{"role": "reference_video", "source": {"kind": "blob", "blob": pinned}}]
    _bind(scene, store, req, pins=[{"role": "reference_video", "kind": "blob", "key": pinned, "blob": pinned}])


def test_a_changed_reference_video_blob_is_stale(scene, store) -> None:
    a, b = "sha256:" + "a1" * 32, "sha256:" + "b2" * 32
    _reference_video_bound(scene, store, a)
    with pytest.warns(GenerationWarning, match="STALE_CONDITIONING.*gen/clip"):
        vid = scene.video("gen/clip", "push in", duration_s=5, tier="final", reference_video=b)
    assert vid.bound and vid.status.status == "STALE_CONDITIONING"


def test_an_unchanged_reference_video_blob_is_locked_and_checked(scene, store) -> None:
    a = "sha256:" + "a1" * 32
    _reference_video_bound(scene, store, a)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        vid = scene.video("gen/clip", "push in", duration_s=5, tier="final", reference_video=a)
    assert vid.status.status == "LOCKED" and not vid.status.inputs_unchecked


def test_a_reference_whose_asset_is_not_bound_yet_stays_unchecked(scene, store) -> None:
    ref = scene.image("gen/ref", "a style", model=IMAGE_MODEL)  # unbound
    req = _request("image", "gen/sky", "draft", model=IMAGE_MODEL, prompt="a nebula")
    req["conditioning"] = [{"role": "reference", "source": {"kind": "asset", "id": "gen/ref"}}]
    pin = {"role": "reference", "kind": "asset", "key": BLOB, "blob": BLOB, "width": 1536, "height": 864}
    _bind(scene, store, req, tier="draft", rendition={"quality": "low"}, media=IMAGE_MEDIA, pins=[pin])
    img = scene.image("gen/sky", "a nebula", model=IMAGE_MODEL, references=(ref,))
    assert img.bound and img.status.status == "LOCKED" and img.status.inputs_unchecked


def test_declaring_a_video_does_not_import_narration(tmp_path) -> None:
    """The speech guard keeps the registration of whichever copy of narration ran last, and
    pytest's importlib mode imports a second copy while collecting; declaring a generated
    asset must not run the SDK's copy first."""
    import subprocess
    import sys

    root = Path(__file__).resolve().parents[4]
    code = f"""
import sys
from pathlib import Path
from palladion.timeline import Scene
from palladion_materializer.blobstore.local import BlobStore
s = Scene(fps=30)
s.lock_dir, s.blob_store = Path({str(tmp_path / "scene.lock")!r}), BlobStore(Path({str(tmp_path / "blobs")!r}))
s.video("gen/clip", "push in", duration_s=5)
s.image("gen/sky", "a nebula", model={IMAGE_MODEL!r})
assert "palladion.narration.narration" not in sys.modules, "declaring imported narration"
sys.path.insert(0, {str(root)!r})
import python.palladion.narration.narration  # pytest's second copy, collected later
from palladion.mobject import guards
n = s.narrate("narr/absent", "Nothing is bound here.", voice="v")
assert guards.CASES["UNMATERIALIZED_SPEECH_DURATION"].applies(n)
"""
    p = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr


def test_the_asset_id_and_prompt_may_be_given_by_keyword(scene) -> None:
    vid = scene.video(asset_id="gen/clip", prompt="a pan", duration_s=5)
    img = scene.image("gen/sky", prompt="a nebula", model=IMAGE_MODEL)
    assert (vid.asset_id, vid.request["spec"]["prompt"]) == ("gen/clip", "a pan")
    assert (img.asset_id, img.request["spec"]["prompt"]) == ("gen/sky", "a nebula")


def _with_text(png: bytes, text: bytes) -> bytes:
    """`png` with a tEXt chunk after its header: other bytes, the same pixels."""
    import struct
    import zlib

    body = b"tEXt" + text
    chunk = struct.pack(">I", len(text)) + body + struct.pack(">I", zlib.crc32(body))
    return png[:33] + chunk + png[33:]


def test_a_changed_reference_image_the_sdk_cannot_compare_is_unchecked_not_stale(scene, store) -> None:
    from palladion_materializer.pngio import pattern

    png = pattern(64, 36, b"a seed of six bytes")
    a = store.put_bytes(_with_text(png, b"Comment\x00first"))
    b = store.put_bytes(_with_text(png, b"Comment\x00second"))
    req = _request("image", "gen/sky", "draft", model=IMAGE_MODEL, prompt="a nebula")
    req["conditioning"] = [{"role": "reference", "source": {"kind": "blob", "blob": a}}]
    pin = {"role": "reference", "kind": "blob", "key": a, "blob": a, "width": 64, "height": 36}
    _bind(scene, store, req, tier="draft", rendition={"quality": "low"}, media=IMAGE_MEDIA, pins=[pin])
    with warnings.catch_warnings():
        warnings.simplefilter("error")  # the pixels are the same: never stale
        img = scene.image("gen/sky", "a nebula", model=IMAGE_MODEL, references=(b,))
    assert img.bound and img.status.status == "LOCKED"
    if importlib.util.find_spec("PIL") is None:  # no comparison here: unchecked, as an unreadable input
        assert img.status.inputs_unchecked


def test_an_image_is_drawn_and_painted_with(scene) -> None:
    import palladion as P

    img = scene.image("gen/dawn", "a pale dawn")
    assert img.request["spec"]["model"] == IMAGE_MODEL
    shown, wall = P.ImageMobject(img), P.Square(fill_color=P.ImagePaint(img), fill_opacity=1)
    wide, high = img.size
    assert shown.get_pixel_array().shape[2] == 4 and wall.node.fill_paint is not None
    assert abs(shown.height - 8 * high / 1080) < 1e-6 and abs(shown.width / shown.height - wide / high) < .01
    assert P.ImageMobject(img, height=5).height == pytest.approx(5)
