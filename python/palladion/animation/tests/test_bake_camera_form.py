"""An updater that reads the camera's frame (Manim's stroke or dot held on screen as the
camera zooms: `base * self.camera.frame.width / config.frame_width`) makes a Python stepped
bake, which one process cannot build (BAKE_NEEDS_RUNNER). Where every updater that runs sets
a size from the frame alone (one edit, arithmetic of numbers and the frame's size, no read of
its own last value) over its object's whole time in the scene, with nothing else on the
timeline editing the object, the refusal names the form that needs no updater: the
updater's own edit written where the object is made, the frame's size made live
(`frame.live.width`); and that form, applied as worded, builds in one process and draws
what the edit set (a colour among its arguments too). Anywhere else (an updater attached or
taken off on the timeline, an animation of its object, one removed before it runs, a
formula that clamps or reads its own value, an edit that moves, another updater beside it)
it names none: the form would change frames, or the scene would still bake."""

from __future__ import annotations

import functools

import numpy as np
import pytest

from palladion import (AddUpdater, AnnotationDot, Circle, ClearUpdaters, Dot, FadeOut, Indicate, LabeledDot,
                       RemoveUpdater, Square, config)
from palladion import expr as X
from palladion.animation.bake import _sized_from_camera
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential, Wait

BASE, R = 4.0, 0.08
STROKE = "`m.set_stroke(width=base * scene.camera.frame.live.width / config.frame_width)`"
DOT = "`Dot(point, radius=w / 2)`"


class Beat:
    """An author's scene object, as the owner's scripts keep one (`self.camera`)."""

    def __init__(self, **kw):
        self.scene = Scene(fps=30, **kw)
        self.camera = self.scene.camera
        self.k = BASE


def _zoom(scene) -> None:
    scene.timeline = Sequential(scene.camera.frame.animate.set(width=2.0), Wait(1))


def _refusal(scene) -> str:
    with pytest.raises(DiagnosticError) as info:
        scene.to_wire()
    assert info.value.code == "BAKE_NEEDS_RUNNER", str(info.value)
    return str(info.value)


def _named(self, read: str):
    """The updater `read` names, and the object it is attached to."""
    frame = self.camera.frame
    m = Dot(radius=R) if read == "a dot's width" else Circle()

    def held(m):
        m.set_stroke(width=BASE * self.camera.frame.width / config.frame_width)

    fn = {"frame.width": lambda m: m.set_stroke(width=BASE * self.camera.frame.width / config.frame_width),
          "frame.live.width": lambda m: m.set_stroke(width=BASE * self.camera.frame.live.width / config.frame_width),
          "a held frame": lambda m: m.set_stroke(width=BASE * frame.width / config.frame_width),
          "camera.frame_width": lambda m: m.set_stroke(width=BASE * self.camera.frame_width / config.frame_width),
          "a default": lambda m, live=frame.live: m.set_stroke(width=BASE * live.width / config.frame_width),
          "a def": held,
          "a colour by position": lambda m: m.set_stroke("#FF0000", width=BASE * frame.width / config.frame_width),
          "a colour by keyword": lambda m: m.set_stroke(color="#FF0000",
                                                        width=BASE * frame.width / config.frame_width),
          "a dot's width": lambda m: m.set(width=2 * R * self.camera.frame.width / config.frame_width)}[read]
    return m, fn


NAMED = ["frame.width", "frame.live.width", "a held frame", "camera.frame_width", "a default", "a def",
         "a colour by position", "a colour by keyword", "a dot's width"]


@pytest.mark.parametrize("clock", [None, "manim"])
@pytest.mark.parametrize("read", NAMED)
def test_an_updater_that_sets_a_size_from_the_camera_alone_names_its_live_form(clock, read) -> None:
    self = Beat(**({"frame_clock": clock} if clock else {}))
    m, fn = _named(self, read)
    m.add_updater(fn)
    self.scene.add(m)
    _zoom(self.scene)
    text = _refusal(self.scene)
    assert "sets a size from the camera's frame alone" in text and "`scene.camera.frame.live.width`" in text, text
    form, other = (DOT, STROKE) if read == "a dot's width" else (STROKE, DOT)
    assert form in text and other not in text, text


@pytest.mark.parametrize("clock", [None, "manim"])
def test_the_live_form_builds_in_one_process_and_keeps_what_the_edit_set(clock) -> None:
    scene = Scene(fps=30, **({"frame_clock": clock} if clock else {}))
    m = Circle()
    base, r, point = BASE, R, (1.0, 0.0, 0.0)
    # The updater's own call, `m.set_stroke("#FF0000", width=base * frame.width / config.frame_width)`,
    # written where the object is made with the frame's size made live: its colour stays.
    m.set_stroke("#FF0000", width=base * scene.camera.frame.live.width / config.frame_width)  # as worded
    w = 2 * r * scene.camera.frame.live.width / config.frame_width  # the width the dot's updater sets, live
    dot = Dot(point, radius=w / 2)  # as worded
    scene.add(m, dot)
    _zoom(scene)
    scene.to_wire()
    assert tuple(float(c) for c in m.get_stroke_color())[:3] == pytest.approx((1.0, 0.0, 0.0))
    # What each updater sets from the frame's width at a frame, the live form draws there. The frame's
    # width at a zoom z is Manim's: the unzoomed width, `config.frame_width`, over z (the zoom to a
    # frame 2 wide among them); the remedy is read at the camera's magnification z.
    from palladion.timeline import view as V

    zoom = next(v for v in X.leaves(V.zoom_of(scene)) if v.op == X.Op.Read)
    stroke = np.asarray(m.get_stroke_width(), dtype=object).reshape(-1)[0]
    for z in (1.0, 0.5, config.frame_width / 2.0):
        width = config.frame_width / z
        drawn, dot_width = (float(e) for e in X.replace_leaves([stroke, dot.width],
                                                               lambda leaf: z if leaf is zoom else None))
        assert drawn == pytest.approx(base * width / config.frame_width), z  # the stroke updater's at z
        assert dot_width == pytest.approx(2 * r * width / config.frame_width), z  # the dot updater's at z


NOT_NAMED = {
    "a clamp": lambda self: (Circle(), lambda m: m.set_stroke(
        width=max(2, BASE * self.camera.frame.width / config.frame_width))),
    "its own last width": lambda self: (Dot(radius=R), lambda m: setattr(
        m, "width", m.width * self.camera.frame.width / config.frame_width)),
    "its own last width, assigned": lambda self: (Dot(radius=R), _own_width(self)),
    "a move": lambda self: (Circle(), lambda m: m.move_to(self.camera.frame.get_center())),
    "a step": lambda self: (Circle(), lambda m, dt: m.set_stroke(
        width=BASE * dt * self.camera.frame.width / config.frame_width)),
    "a Python attribute": lambda self: (Circle(), lambda m: m.set_stroke(
        width=self.k * self.camera.frame.width / config.frame_width)),
    "a partial": lambda self: (Circle(), functools.partial(_set_width, f=self.camera.frame)),
    "a circle's width": lambda self: (Circle(), lambda m: m.set(width=2 * self.camera.frame.width)),
    "a LabeledDot's width": lambda self: (LabeledDot(Square(side_length=0.2)), lambda m: m.set_width(
        self.camera.frame.width / 20)),  # its label scales with it, which a radius does not
    "a dot with a member's width": lambda self: (Dot().add(Square(side_length=0.05)), lambda m: m.set_width(
        self.camera.frame.width / 20)),
    "an AnnotationDot's width": lambda self: (AnnotationDot(), lambda m: m.set_width(self.camera.frame.width / 20)),
}


def _own_width(self):
    def grow(m):
        m.width = m.width * self.camera.frame.width / config.frame_width

    return grow


def _two_edits(frame):
    def both(m):
        m.set_stroke(width=BASE * frame.width)
        m.set_stroke(width=BASE * frame.height)

    return both


def _set_width(m, f):
    m.set_stroke(width=BASE * f.width / config.frame_width)


@pytest.mark.parametrize("case", sorted(NOT_NAMED))
def test_an_updater_that_does_more_than_set_a_size_from_the_camera_names_no_form(case) -> None:
    self = Beat()
    m, fn = NOT_NAMED[case](self)
    m.add_updater(fn)
    self.scene.add(m)
    _zoom(self.scene)
    text = _refusal(self.scene)
    assert "live.width" not in text and "camera's frame alone" not in text, text


@pytest.mark.parametrize("case", ["attached on the timeline", "removed on the timeline", "cleared on the timeline",
                                  "suspended by an animation of it", "animated, its updaters running"])
def test_an_updater_over_part_of_its_objects_time_or_beside_an_animation_of_it_names_no_form(case) -> None:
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
        after = {"removed on the timeline": lambda: RemoveUpdater(c, held),
                 "cleared on the timeline": lambda: ClearUpdaters(c),
                 "suspended by an animation of it": lambda: Indicate(c),
                 "animated, its updaters running": lambda: FadeOut(c, suspend_mobject_updating=False)}[case]()
        self.scene.timeline = Sequential(zoom, after, Wait(1))  # drawn after at the width it was left
    text = _refusal(self.scene)
    assert "camera's frame alone" not in text and "live.width" not in text, text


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
        assert "camera's frame alone" not in text and "live.width" not in text, (removed, text)


def test_what_sets_a_size_from_the_camera_alone() -> None:
    """The bytecode reading, directly: what it takes, and why the rest is not."""
    self = Beat()
    frame = self.camera.frame
    c, d = Circle(), Dot()
    for read in NAMED:
        m, fn = _named(self, read)
        assert _sized_from_camera(fn, m) == ("dot" if read == "a dot's width" else "stroke"), read
    assert _sized_from_camera(lambda m: m.set_stroke(width=-BASE * frame.height ** 2 // 3), c) == "stroke"
    assert _sized_from_camera(lambda m: m.scale_to_fit_width(2 * R * frame.width), d) == "dot"
    assert _sized_from_camera(lambda m: m.set_width(2 * R * frame.width), d) == "dot"
    assert _sized_from_camera(lambda m: m.set_width(2 * R * frame.width), LabeledDot(Square(side_length=0.2))) is None
    for fn, m in ((lambda m: m.set_stroke(width=2.0), c),  # no read of the frame
                  (lambda m: m.set(width=R * frame.width, color="#FF0000"), d),  # a dot's edit beside its width
                  (_two_edits(frame), c),
                  (lambda m: m.set_stroke(width=BASE * frame.width) or m.shift(frame.width), c),  # a branch
                  (lambda m: m.set_stroke(width=BASE * frame.width if frame.width > 1 else 1.0), c),  # a branch
                  (lambda m: m.set_stroke(width=d.width * frame.width), c),  # another object's value
                  (lambda m: m.set_stroke(width=m.stroke_width * frame.width), c),  # its own
                  (lambda m: m.set_stroke(width=abs(frame.width)), c),  # a call
                  (lambda m: m.camera_angle, c), (print, c)):
        assert _sized_from_camera(fn, m) is None
