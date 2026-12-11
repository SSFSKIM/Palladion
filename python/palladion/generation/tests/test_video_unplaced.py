"""A generated video declared and never placed (C3 V3; main's ruling): declaring it still orders
it, so when the runner writes the scene's requests (`Scene._check_requests`, before anything is
built or bought) it is warned of, naming the asset and its declaring line, with the timeline as
authored. The runner's report and lint carry it (runner/tests/test_builder_diagnostics.py)."""

from __future__ import annotations

import warnings
from pathlib import Path

import pytest

from palladion.generation import GenerationWarning
from palladion.generation.tests.test_generation import IMAGE_MODEL, here
from palladion.timeline import Scene, Sequential, Wait
from palladion_materializer.blobstore.local import BlobStore


def scene(tmp_path: Path) -> Scene:
    s = Scene(fps=30)
    s.lock_dir, s.blob_store = tmp_path / "scene.lock", BlobStore(tmp_path / "blobs")
    return s


def built(s: Scene) -> list[GenerationWarning]:
    """The warnings of the scene's requests as the runner writes them."""
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        s._check_requests()
    return [w for w in got if issubclass(w.category, GenerationWarning)]


def test_a_video_on_no_timeline_warns_at_its_declaring_line(tmp_path) -> None:
    s = scene(tmp_path)
    placed = s.video("gen/placed", "push in", duration_s=2)
    line = here()
    s.video("gen/forgotten", "pull out", duration_s=2)
    s.image("gen/still", "a still", model=IMAGE_MODEL)  # a handle: never placed, never warned of
    s.timeline = Sequential(Wait(1), placed)
    [w] = built(s)
    assert w.message.code == "GENERATED_VIDEO_UNPLACED" and w.message.asset_id == "gen/forgotten"
    assert (Path(w.filename).name, w.lineno) == ("test_video_unplaced.py", line)
    assert "is on no timeline" in str(w.message) and "still orders it" in str(w.message)
    s.timeline = Sequential(Wait(1), placed, s.generated[1])  # the remedy: place it
    assert built(s) == []


def test_a_still_scene_warns_of_every_declared_video(tmp_path) -> None:
    s = scene(tmp_path)
    s.video("gen/a", "push in", duration_s=2)
    assert [w.message.asset_id for w in built(s)] == ["gen/a"]


def test_a_copy_placed_instead_of_its_video_is_placed(tmp_path) -> None:
    s = scene(tmp_path)
    vid = s.video("gen/a", "push in", duration_s=2)
    s.timeline = Sequential(Wait(1), vid.copy())
    assert built(s) == []


def test_the_warning_is_an_error_where_the_author_asks(tmp_path) -> None:
    s = scene(tmp_path)
    s.video("gen/a", "push in", duration_s=2)
    s.timeline = Wait(1)
    with warnings.catch_warnings():
        warnings.simplefilter("error", GenerationWarning)
        with pytest.raises(GenerationWarning, match="GENERATED_VIDEO_UNPLACED"):
            s._check_requests()


def test_building_does_not_warn_again(tmp_path) -> None:
    """The warning is the requests', given once by the runner; a build of the scene gives none."""
    s = scene(tmp_path)
    s.video("gen/a", "push in", duration_s=2)
    s.timeline = Wait(1)
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        s.to_wire()
    assert [w for w in got if issubclass(w.category, GenerationWarning)] == []


def test_a_declarations_warning_is_given_again_with_the_requests(tmp_path) -> None:
    """DRAFT_ASSET_BOUND, given at the declaration, is given again at its line when the runner
    writes the requests, so the run's report carries it."""
    from palladion.generation.tests.test_generation import _bind, _entries, _request

    s = scene(tmp_path)
    req = _request("video", "gen/clip", "final", prompt="push in", duration_s=5)
    draft = {**_entries().video_entry()["media"], "width": 854, "height": 480}
    _bind(s, s.blob_store, req, tier="draft", rendition={"resolution": "480p"}, media=draft)
    line = here(2)
    with pytest.warns(GenerationWarning, match="DRAFT_ASSET_BOUND"):
        vid = s.video("gen/clip", "push in", duration_s=5, tier="final")
    s.timeline = vid
    [w] = built(s)
    assert (w.message.code, Path(w.filename).name, w.lineno) == ("DRAFT_ASSET_BOUND", "test_video_unplaced.py", line)


def test_a_warning_is_made_whatever_the_registry_says(monkeypatch) -> None:
    """Making a warning never consults the registry: an unregistered code, or a registry that
    does not load, reaches the runner, which records it (runner/tests/test_builder_diagnostics.py)."""
    import palladion.ir.diagnostics as D

    assert GenerationWarning("NOT_A_CODE", "gen/a", "x").code == "NOT_A_CODE"

    def broken():
        raise D.RegistryError("no registry here")

    monkeypatch.setattr(D, "registry", broken)
    assert GenerationWarning("GENERATED_VIDEO_UNPLACED", "gen/a", "x").text == "x"


def test_another_scenes_video_of_the_same_id_does_not_place_this_ones(tmp_path) -> None:
    s, other = scene(tmp_path / "one"), scene(tmp_path / "two")
    line = here()
    s.video("gen/a", "push in", duration_s=2)
    theirs = other.video("gen/a", "push in", duration_s=2)
    s.timeline = Sequential(Wait(1), theirs)  # refused at the compile; the requests are written before
    [w] = built(s)
    assert (w.message.code, w.message.asset_id, w.lineno) == ("GENERATED_VIDEO_UNPLACED", "gen/a", line)
