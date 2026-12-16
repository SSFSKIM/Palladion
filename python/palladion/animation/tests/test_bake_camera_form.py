"""An updater that reads the camera's frame (Manim's stroke or dot held on screen as the
camera zooms: `base * self.camera.frame.width / config.frame_width`) makes a Python stepped
bake, which one process cannot build (BAKE_NEEDS_RUNNER). The refusal names the form that
needs no updater, the width written where the object is made from `frame.live.width`, and
that form, applied as worded, builds in one process."""

from __future__ import annotations

import functools

import pytest

from palladion import AddUpdater, Circle, Dot, config
from palladion.animation.bake import _reads_camera
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential, Wait

BASE, R = 4.0, 0.08
FORMS = ("`m.set_stroke(width=base * scene.camera.frame.live.width / config.frame_width)`",
         "`Dot(point, radius=r * scene.camera.frame.live.width / config.frame_width)`")


class Beat:
    """An author's scene object, as the owner's scripts keep one (`self.camera`)."""

    def __init__(self, **kw):
        self.scene = Scene(fps=30, **kw)
        self.camera = self.scene.camera


def _zoom(scene) -> None:
    scene.timeline = Sequential(scene.camera.frame.animate.set(width=2.0), Wait(1))


@pytest.mark.parametrize("clock", [None, "manim"])
@pytest.mark.parametrize("read", ["frame.width", "frame.live.width", "a held frame", "during the scene"])
def test_a_camera_reading_updater_names_the_live_width_form(clock, read) -> None:
    self = Beat(**({"frame_clock": clock} if clock else {}))
    c = Circle()
    frame = self.camera.frame
    if read == "frame.width":
        c.add_updater(lambda m: m.set_stroke(width=BASE * self.camera.frame.width / config.frame_width))
    elif read == "frame.live.width":
        c.add_updater(lambda m: m.set_stroke(width=BASE * self.camera.frame.live.width / config.frame_width))
    elif read == "a held frame":
        c.add_updater(lambda m: m.set_stroke(width=BASE * frame.width / config.frame_width))
    self.scene.add(c)
    _zoom(self.scene)
    if read == "during the scene":
        self.scene.timeline = Sequential(
            AddUpdater(c, lambda m: m.set_stroke(width=BASE * self.camera.frame.width / config.frame_width)),
            self.scene.camera.frame.animate.set(width=2.0), Wait(1))
    with pytest.raises(DiagnosticError) as info:
        self.scene.to_wire()
    text = str(info.value)
    assert info.value.code == "BAKE_NEEDS_RUNNER", text
    assert "reads the camera's frame" in text and all(f in text for f in FORMS), text


@pytest.mark.parametrize("clock", [None, "manim"])
def test_the_live_width_form_builds_in_one_process(clock) -> None:
    scene = Scene(fps=30, **({"frame_clock": clock} if clock else {}))
    m = Circle()
    base, r, point = BASE, R, (1.0, 0.0, 0.0)
    m.set_stroke(width=base * scene.camera.frame.live.width / config.frame_width)  # as worded
    dot = Dot(point, radius=r * scene.camera.frame.live.width / config.frame_width)  # as worded
    scene.add(m, dot)
    _zoom(scene)
    scene.to_wire()


def test_an_updater_that_does_not_read_the_camera_names_no_form() -> None:
    scene = Scene(fps=30)
    box = {"width": 2.0}
    c = Circle()
    c.add_updater(lambda m: m.set_stroke(width=box["width"]))  # Python state, not the camera
    scene.add(c)
    _zoom(scene)
    with pytest.raises(DiagnosticError) as info:
        scene.to_wire()
    assert info.value.code == "BAKE_NEEDS_RUNNER" and "camera's frame" not in str(info.value), str(info.value)


def test_what_counts_as_a_read_of_the_camera() -> None:
    scene = Scene(fps=30)
    frame = scene.camera.frame

    def set_width(m, f):
        m.set_stroke(width=f.width)

    assert _reads_camera(lambda m: m.set_stroke(width=scene.camera.frame_width))
    assert _reads_camera(functools.partial(set_width, f=frame))
    assert _reads_camera(lambda m, live=frame.live: m.set_stroke(width=live.width))
    assert not _reads_camera(lambda m: m.set_stroke(width=2.0))
    assert not _reads_camera(lambda m: m.camera_angle)  # `camera` alone, no frame
    assert not _reads_camera(None) and not _reads_camera(print)
