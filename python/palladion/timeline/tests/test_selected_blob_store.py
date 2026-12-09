"""`Scene.selected_blob_store`: the store a scene selected, read without selecting one, so
the runner learns where blobs are checked without importing the materializer."""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

from palladion.timeline import Scene

PY = Path(__file__).resolve().parents[3]


def test_a_fresh_scene_selected_none_and_reading_it_imports_nothing() -> None:
    code = ("import sys; from palladion.timeline import Scene; s = Scene(); "
            "assert s.selected_blob_store is None; "
            "assert 'palladion_materializer' not in sys.modules, 'the read imported the materializer'")
    r = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True,
                       env={**os.environ, "PYTHONPATH": str(PY)})
    assert r.returncode == 0, r.stderr


def test_a_store_set_is_the_one_selected() -> None:
    s, store = Scene(), object()
    s.blob_store = store
    assert s.selected_blob_store is store


def test_the_store_a_narrations_binding_read_is_the_one_selected() -> None:
    s = Scene()
    store = s.blob_store  # what a narration's binding reads: C6's default, selected by that read
    assert s.selected_blob_store is store


def test_it_is_read_only() -> None:
    import pytest

    with pytest.raises(AttributeError):
        Scene().selected_blob_store = object()
