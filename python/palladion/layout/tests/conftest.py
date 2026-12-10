"""The layout tests' fixtures: a bound narration."""

from __future__ import annotations

import pytest


@pytest.fixture
def narration(tmp_path):
    """A bound narration (C6's speech fixture), for the scenes that cue on one."""
    from palladion.narration.tests.test_narration import FIXTURE, REQUEST, SPEC, fake_store

    def make(scene):
        scene.lock_dir, scene.blob_store = FIXTURE / "riemann.lock", fake_store(tmp_path / "blobs")
        return scene.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)

    return make
