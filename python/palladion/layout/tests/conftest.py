"""The layout tests' fixtures: the seam V3's `.animate` builder will have, and a bound narration."""

from __future__ import annotations

import pytest


@pytest.fixture
def seam(monkeypatch):
    """V3's `AnimationBuilder.emit` with the scene handed to the container's pose."""
    from palladion.mobject.animate import AnimationBuilder
    from palladion.timeline.animation import Animation

    def emit(self, compiler, interval):
        if self._layout_calls:
            self.mobjects[0]._layout_pose(list(self._layout_calls), interval=interval, rate_func=self.rate_func,
                                          site=self.site, scene=compiler.core)
        Animation.emit(self, compiler, interval)

    monkeypatch.setattr(AnimationBuilder, "emit", emit)


@pytest.fixture
def narration(tmp_path):
    """A bound narration (C6's speech fixture), for the scenes that cue on one."""
    from palladion.narration.tests.test_narration import FIXTURE, REQUEST, SPEC, fake_store

    def make(scene):
        scene.lock_dir, scene.blob_store = FIXTURE / "riemann.lock", fake_store(tmp_path / "blobs")
        return scene.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)

    return make
