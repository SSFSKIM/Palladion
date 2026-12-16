"""An updater that reads the camera's frame (Manim's stroke or dot held on screen as the
camera zooms: `base * self.camera.frame.width / config.frame_width`) makes a Python stepped
bake, which one process cannot build (BAKE_NEEDS_RUNNER). Where every updater that runs only
sizes what it draws from the frame, over its object's whole time in the scene, the refusal
names the form that needs no updater, the size written where the object is made from
`frame.live.width`, and that form, applied as worded, builds in one process. Anywhere else
(an updater attached or taken off on the timeline, one removed before it runs, one that
moves or paints, another updater beside it) it names none: the form would change frames, or
the scene would still bake."""

from __future__ import annotations

import functools

import pytest

from palladion import AddUpdater, Circle, ClearUpdaters, Dot, Indicate, RemoveUpdater, config
from palladion.animation.bake import _reads_camera
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential, Wait

BASE, R = 4.0, 0.08
STROKE = "`m.set_stroke(width=base * scene.camera.frame.live.width / config.frame_width)`"
DOT = "`Dot(point, radius=r * scene.camera.frame.live.width / config.frame_width)`"


class Beat:
    """An author's scene object, as the owner's scripts keep one (`self.camera`)."""

    def __init__(self, **kw):
        self.scene = Scene(fps=30, **kw)
        self.camera = self.scene.camera


def _zoom(scene) -> None:
    scene.timeline = Sequential(scene.camera.frame.animate.set(width=2.0), Wait(1))


def _refusal(scene) -> str:
    with pytest.raises(DiagnosticError) as info:
        scene.to_wire()
    assert info.value.code == "BAKE_NEEDS_RUNNER", str(info.value)
    return str(info.value)


@pytest.mark.parametrize("clock", [None, "manim"])
@pytest.mark.parametrize("read", ["frame.width", "frame.live.width", "a held frame", "a dot's width"])
def test_an_updater_that_only_sizes_from_the_camera_names_the_live_width_form(clock, read) -> None:
    self = Beat(**({"frame_clock": clock} if clock else {}))
    frame = self.camera.frame
    m = Dot(radius=R) if read == "a dot's width" else Circle()
    if read == "frame.width":
        m.add_updater(lambda m: m.set_stroke(width=BASE * self.camera.frame.width / config.frame_width))
    elif read == "frame.live.width":
        m.add_updater(lambda m: m.set_stroke(width=BASE * self.camera.frame.live.width / config.frame_width))
    elif read == "a held frame":
        m.add_updater(lambda m: m.set_stroke(width=BASE * frame.width / config.frame_width))
    else:
        m.add_updater(lambda m: m.set(width=2 * R * self.camera.frame.width / config.frame_width))
    self.scene.add(m)
    _zoom(self.scene)
    text = _refusal(self.scene)
    assert "sets only a size from the camera's frame" in text, text
    form, other = (DOT, STROKE) if read == "a dot's width" else (STROKE, DOT)
    assert form in text and other not in text, text


@pytest.mark.parametrize("case", ["attached on the timeline", "removed on the timeline", "cleared on the timeline",
                                  "suspended by an animation of it"])
def test_an_updater_over_part_of_its_objects_time_names_no_form(case) -> None:
    self = Beat()
    c = Circle()

    def held(m):
        m.set_stroke(width=BASE * self.camera.frame.width / config.frame_width)

    self.scene.add(c)
    zoom = self.camera.frame.animate.set(width=2.0)
    if case == "attached on the timeline":  # drawn before at its own width
        self.scene.timeline = Sequential(Wait(1), AddUpdater(c, held), zoom, Wait(1))
    else:
        c.add_updater(held)
        after = {"removed on the timeline": lambda: RemoveUpdater(c, held), "cleared on the timeline":
                 lambda: ClearUpdaters(c), "suspended by an animation of it": lambda: Indicate(c)}[case]()
        self.scene.timeline = Sequential(zoom, after, Wait(1))  # drawn after at the width it was left
    text = _refusal(self.scene)
    assert "camera's frame" not in text and "live.width" not in text, text


def test_an_updater_removed_before_it_runs_or_beside_another_names_no_form() -> None:
    for removed in (True, False):
        self = Beat()
        box = {"width": 2.0}
        c, d = Circle(), Circle()

        def held(m):
            m.set_stroke(width=BASE * self.camera.frame.width / config.frame_width)

        c.add_updater(held)
        if removed:
            c.remove_updater(held)
        d.add_updater(lambda m: m.set_stroke(width=box["width"]))  # Python state: still a bake
        self.scene.add(c, d)
        _zoom(self.scene)
        text = _refusal(self.scene)
        assert "camera's frame" not in text and "live.width" not in text, (removed, text)


@pytest.mark.parametrize("edit", ["move_to", "a colour", "a step"])
def test_an_updater_that_does_more_than_size_from_the_camera_names_no_form(edit) -> None:
    self = Beat()
    c = Circle()
    if edit == "move_to":
        c.add_updater(lambda m: m.move_to(self.camera.frame.get_center()))
    elif edit == "a colour":
        c.add_updater(lambda m: m.set_stroke(color="#FF0000",
                                             width=BASE * self.camera.frame.width / config.frame_width))
    else:
        c.add_updater(lambda m, dt: m.set_stroke(width=BASE * dt * self.camera.frame.width / config.frame_width))
    self.scene.add(c)
    _zoom(self.scene)
    text = _refusal(self.scene)
    assert "live.width" not in text, text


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
    assert "camera's frame" not in _refusal(scene)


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
