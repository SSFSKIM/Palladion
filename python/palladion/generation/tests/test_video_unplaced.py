"""A generated video declared and never placed (C3 V3; main's ruling): declaring it still orders
it, so the build warns, naming the asset and its declaring line, before the draft is bought."""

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
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        s.to_wire()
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
            s.to_wire()
