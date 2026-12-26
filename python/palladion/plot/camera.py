"""`scene.camera.frame`: the 2D camera under Manim's names (C3 V7, M3; AD6), over the camera's
content group (`palladion.timeline.view`, `V3`'s, whose module docstring is the contract).

Ported in its names from `manim/camera/moving_camera.py` of Manim CE 0.20.1 (MIT: the licences
of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; NOTICE.md).

The frame is the camera's centre and height and nothing else: the content group's scale is the
magnification `H / height` (one number for x and y) and its translation `-scale · centre`. Each
call reaches one of `view.py`'s three sites:

- **A stated value** (`view.set_frame`): `move_to`, `shift`, `scale`, `set(width=|height=)`,
  `set_width`, `set_height`, `scale_to_fit_width`, `scale_to_fit_height`, `set_x`, `set_y`, and
  assigning `width` or `height`. Before the first play it is where the frame begins; at a line after
  one it cuts there. The centre and the size are each a number or a value that they follow
  (`frame.move_to(dot.live.get_center())`, `frame.set(width=w.get_value())`), from that line on.
- **An animation** (`view.prepare`, `view.frame_changes`): `frame.animate(...)` followed by `move_to`,
  `shift`, `scale(k)`, `set(width=|height=)`, `set_width`, `set_height`, `scale_to_fit_width`,
  `scale_to_fit_height`. The chain reduces to an end height (stated, or a factor of what it is) and an end
  centre (stated, or so far from where it is). An end that is a value is followed from then on. A frame
  that follows a value leaves it on the way to a stated end, and goes on following it, so much larger or
  so far beside, after `scale` or `shift`.

  **The pace differs from Manim's on purpose.** A size goes by ratio, each halving in the same time, and the
  centre by the share of its way that the size has come. The views passed are Manim's own, which interpolates the
  frame's points, so its size goes evenly in units and a zoom in looks ever faster towards its end:
  from 8 high to 2 it is 5 high halfway, and 4 here. For Manim's own sizes let the frame follow a tracker,
  `frame.set(height=h.get_value())`, and play `h.animate.set_value(2)`.
- **A read** (`view.frame_of`): `width`, `height`, `get_width`, `get_height`, `get_center`,
  `get_x`, `get_y`, and the camera's `frame_width`, `frame_height`, `frame_center`: the frame
  before the timeline, or, in a script of `scene.play`, as the plays so far leave it, as every
  object's reads (`timeline/script_state.py`). `frame.copy()` keeps those values, and
  `Transform(frame, saved)` plays the frame back to them. `frame.live.width` and `frame.live.height` are expressions of the zoom at
  each instant (`view.zoom_of`), for a value that keeps its size on screen.

**Refused at the author's line.** A turn (`rotate`, `rotate_about_origin`, `flip`): the pinned
Manim's 2D camera reads its frame by its bounding box (`MovingCamera.frame_width`, and
`Camera.get_cairo_context` builds an axis-aligned matrix), so a turned frame zooms the picture
unevenly and never turns it. A stretch (`stretch`, `stretch_to_fit_*`, and Manim's
`camera.frame_width = w`, which stretches): the zoom is one number. Manim's per-frame and
saved-state methods raise as on every mobject (MANIM_IDIOM), `save_state` and `restore` with the
frame's own form. A size of 0 or below: a number at the line, and a value that comes to one in the film
at that frame, by the engine (`FRAME_SIZE_INVALID`).

**A frame updater** (`frame.add_updater(fn)`, `fn` without `dt`) is read once, at its line:
what it sets is recorded, a centre and a size, and followed from that line on where it is a value.
`m.move_to(dot)` records the dot's live centre, so the camera follows the dot;
`m.move_to(dot.get_center())` records the number `get_center()` returns at the line, so the camera
stays where the dot was (Manim's calls it every frame and follows): write `m.move_to(dot)` or
`dot.live.get_center()`. `clear_updaters()` leaves the frame as it is at its line. `scene.add(frame)` and
`scene.remove(frame)` do nothing: Manim's frame draws nothing (`MovingCamera.default_frame_stroke_width` is 0).

**A trap, named.** `frame.width` and `frame.height` are numbers, the frame where the line is
read: a size written from them (Manim's `base * frame.width / config.frame_width` inside
an updater) holds that number however the camera zooms. Write it from `frame.live.width`.
"""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.compat import idioms
from palladion.compat.table import SAVE_STATE_FRAME
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import at_line
from palladion.mobject import stepping as _stepping
from palladion.timeline import view as V
from palladion.timeline.animation import Animation

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())

def _is_expr(v) -> bool:
    return isinstance(v, X.Expr)


def _size(v):
    """A size of the frame, a factor of one or a coordinate: a number, or the value it follows."""
    from palladion.mobject.values import fold

    v = fold(v) if _is_expr(v) else v
    return v if _is_expr(v) else float(v)


def _factor(f):
    """A factor of the frame's size."""
    f = _size(f)
    return f if _is_expr(f) else V._factor(f)


def _center_of(target) -> tuple:
    """The point `move_to` aims at: a point (2 or 3 components, numbers or expressions) or a
    mobject's centre (as Manim's `move_to` takes it)."""
    from palladion.mobject.handle import Mobject

    if isinstance(target, Mobject):
        target = target.get_center()
    seq = list(target)
    if len(seq) not in (2, 3):
        raise ValueError(f"camera.frame.move_to: a point of 2 or 3 components, not {len(seq)}")
    return seq[0], seq[1]


def _turn(name: str):
    def refused(self, *args, **kwargs):
        raise NotImplementedError(
            f"camera.frame.{name}: the pinned Manim's 2D camera never turns the picture for a turned frame; it reads "
            "the frame by its bounding box (MovingCamera.frame_width and frame_height), so a turn zooms the picture "
            "unevenly. Drop the call")
    refused.__name__ = name
    return refused


_STRETCH_REMEDY = {"stretch": "frame.scale(k)", "stretch_about_point": "frame.scale(k)",
                   "stretch_to_fit_width": "frame.set(width=w)", "stretch_to_fit_height": "frame.set(height=h)",
                   "rescale_to_fit": "frame.set(width=w)"}


def _stretch(name: str):
    def refused(self, *args, **kwargs):
        raise NotImplementedError(
            f"camera.frame.{name} stretches the frame, and the 2D camera's zoom is one number for x and y, so the "
            f"frame keeps the scene's aspect: write {_STRETCH_REMEDY[name]}")
    refused.__name__ = name
    return refused


def _saved_state():
    from palladion.expr import call_site

    file, line = call_site()
    raise idioms.IdiomError("MANIM_IDIOM", SAVE_STATE_FRAME, file, line)


class _Live:
    """`frame.live`: the frame's size at each instant, as expressions of the zoom."""

    def __init__(self, scene):
        self._scene = scene

    @property
    def width(self):
        return float(self._scene.core.frame_size[0]) / V.zoom_of(self._scene)

    @property
    def height(self):
        return V.frame_height(self._scene) / V.zoom_of(self._scene)


class _FrameReads:
    """The reads of a frame: its centre `(x, y)` and height (`_now`), its width by the scene's
    aspect."""

    def _aspect(self) -> float:
        w, h = self._scene.core.frame_size
        return float(w) / float(h)

    def get_center(self) -> np.ndarray:
        (x, y), _ = self._now()
        return np.array([x, y, 0.0], dtype=object if _is_expr(x) or _is_expr(y) else float)

    def get_x(self):
        return self.get_center()[0]

    def get_y(self):
        return self.get_center()[1]

    def get_height(self):
        """A number; the value it follows, as an expression, where it follows one."""
        return self._now()[1]

    def get_width(self) -> float:
        return self.get_height() * self._aspect()

    @property
    def height(self) -> float:
        return self.get_height()

    @property
    def width(self) -> float:
        return self.get_width()


class SavedFrame(_FrameReads):
    """`frame.copy()`: the frame's centre and size where the copy was made. `Transform(frame,
    saved)` plays the frame back to them."""

    def __init__(self, scene, center, height):
        self._scene, self._at = scene, (center, height)

    def __repr__(self) -> str:
        return "camera.frame.copy()"

    def _now(self) -> tuple:
        return self._at

    def copy(self) -> SavedFrame:
        return SavedFrame(self._scene, *self._at)


class CameraFrame(_FrameReads):
    """Manim's `camera.frame`: the 2D camera's frame, its centre and height (the module's
    docstring). Not drawn, and not content of the scene."""

    _idiom_restore = SAVE_STATE_FRAME  # `Restore(frame)` raises it (compat/idioms.py)

    def __init__(self, scene):
        self._scene = scene

    def __repr__(self) -> str:
        return "camera.frame"

    # -- reads --------------------------------------------------------------------------
    def _now(self) -> tuple:
        """The centre and height as authored, or as the script's plays so far leave them."""
        from palladion.timeline.script_state import current

        state = self._scene.__dict__.get("_script")
        if state is None or state is not current() or _IN_CALL and _stepping.CALL.get() is not None:
            return V.frame_of(self._scene)
        if state.frame_unknown is not None:
            item, why = state.frame_unknown
            raise DiagnosticError(
                "PLAY_READ_UNKNOWN", f"where the camera's frame is here is not known: its animation at "
                f"{item.site[0]}:{item.site[1]} {why}. Write the centre and the size wanted as numbers", *X.call_site())
        return state.frame or V.frame_of(self._scene)

    def copy(self) -> SavedFrame:
        """The frame's place and size now, to come back to: `saved = frame.copy()`, then
        `Transform(frame, saved)`."""
        return SavedFrame(self._scene, *self._now())

    @property
    def height(self) -> float:
        return self.get_height()

    @height.setter
    def height(self, h) -> None:
        self.set_height(h)

    @property
    def width(self) -> float:
        return self.get_width()

    @width.setter
    def width(self, w) -> None:
        self.set_width(w)

    @property
    def live(self) -> _Live:
        """The frame's width and height at each instant, as expressions (`frame.live.width`)."""
        return _Live(self._scene)

    # -- stated values --------------------------------------------------------------------
    def _cut(self, center=None, height=None) -> bool:
        """After a play: cuts to it at this line. `center` and `height` as a `FrameAnimation` has them."""
        state = self._scene.__dict__.get("_script")
        if state is None or not state.plays:
            return False
        if at_line.script() is not state:
            raise DiagnosticError(
                "SCENE_EDIT_AFTER_PLAY", "the camera's frame is changed after the script handed its film over: change it "
                "before `P.run(scene)`, at the line where it is to change", *X.call_site())
        cut = self.animate(run_time=0)
        cut._center, cut._height = center, height
        self._scene._at_line(cut._chain())
        return True

    def _place(self, center=None, height=None) -> CameraFrame:
        for what, given in (("center", center), ("height", None if height is None else (height,))):  # what an updater had it follow is let go
            if given is not None and not any(map(_is_expr, given)):
                self.__dict__.get("_updater_follows", set()).discard(what)
        if self._cut(None if center is None else ("center", center), None if height is None else ("height", height)):
            return self
        V.set_frame(self._scene, center=center, height=height)
        return self

    def move_to(self, point_or_mobject, aligned_edge=None, coor_mask=None) -> CameraFrame:
        if aligned_edge is not None or coor_mask is not None:
            raise NotImplementedError("camera.frame.move_to centres the frame on the point: drop aligned_edge and "
                                      "coor_mask")
        return self._place(center=_center_of(point_or_mobject))

    def shift(self, *vectors) -> CameraFrame:
        if vectors and self._cut(("by", tuple(sum(v[i] for v in vectors) for i in (0, 1)))):
            return self
        x, y = self.get_center()[:2]
        for v in vectors:
            x, y = x + v[0], y + v[1]
        return self._place(center=(x, y))

    def set_x(self, x) -> CameraFrame:
        return self._place(center=(x, self.get_center()[1]))

    def set_y(self, y) -> CameraFrame:
        return self._place(center=(self.get_center()[0], y))

    def set_height(self, height, stretch: bool = False) -> CameraFrame:
        if stretch:
            _stretch("stretch_to_fit_height")(self)
        return self._place(height=_size(height))

    def set_width(self, width, stretch: bool = False) -> CameraFrame:
        if stretch:
            _stretch("stretch_to_fit_width")(self)
        return self._place(height=_size(width) / self._aspect())

    def scale_to_fit_height(self, height, **kwargs) -> CameraFrame:
        return self.set_height(height, **kwargs)

    def scale_to_fit_width(self, width, **kwargs) -> CameraFrame:
        return self.set_width(width, **kwargs)

    def set(self, **kwargs) -> CameraFrame:
        """Manim's `set(width=w)` or `set(height=h)` (each keeps the aspect; given both, as
        Manim applies them in order, the last decides)."""
        for k, v in kwargs.items():
            if k == "width":
                self.set_width(v)
            elif k == "height":
                self.set_height(v)
            else:
                raise NotImplementedError(f"camera.frame.set({k}=...): the frame is its centre and its size; set "
                                          "width or height, and move it with move_to")
        return self

    def scale(self, scale_factor, about_point=None, about_edge=None) -> CameraFrame:
        if about_edge is not None:
            raise NotImplementedError("camera.frame.scale about an edge moves the frame's centre: scale it, then "
                                      "move_to the centre wanted")
        k = _factor(scale_factor)
        if about_point is None and self._cut(height=("factor", k)):
            return self
        (cx, cy), h = self._now()
        center = None
        if about_point is not None:
            px, py = about_point[0], about_point[1]
            center = (px + k * (cx - px), py + k * (cy - py))
        return self._place(center=center, height=h * k)

    def add(self, *mobjects) -> None:
        raise NotImplementedError("camera.frame.add(mob): to hold an object where it stands on screen while the camera "
                                  "moves, write `mob.fix_in_frame()` where it is made, and add or play it as any other")

    # -- the timeline ---------------------------------------------------------------------
    @property
    def animate(self) -> FrameAnimation:
        """`frame.animate.scale(0.5).move_to(p)`: one animation of the camera's frame, from
        the frame as it is when the animation starts; `frame.animate(run_time=2, rate_func=...)`
        gives its arguments first."""
        return FrameAnimation(self)

    def add_updater(self, update_function, index=None, call_updater: bool = False) -> CameraFrame:
        """Manim's frame updater, read once here: what it sets is recorded (as `.always`
        records), and a centre it sets is the frame's, a camera that follows the value
        where the centre is an expression of one, and so is a size. An updater that takes the time
        step `dt` is Manim's per-frame Python, refused as on every mobject."""
        import inspect

        try:
            params = [p for p in inspect.signature(update_function).parameters.values()
                      if p.kind in (p.POSITIONAL_ONLY, p.POSITIONAL_OR_KEYWORD) and p.default is p.empty]
        except (TypeError, ValueError):
            params = []
        if len(params) >= 2:
            idioms.raise_idiom(idioms.row("Mobject", "add_updater"), idioms.IdiomError)
        rec = _Recorder(self)
        update_function(rec)
        center, height = rec._center, rec._height
        if height is not None:
            height = _size(height[1]) / (self._aspect() if height[0] == "width" else 1.0)
        if center is not None or height is not None:
            self._place(center=center, height=height)
        self._updater_follows = {  # what `clear_updaters` stops
            *(["center"] if center is not None and any(map(_is_expr, center)) else ()), *(["height"] if _is_expr(height) else ())}
        return self

    def save_state(self, *args, **kwargs):
        _saved_state()

    def restore(self, *args, **kwargs):
        _saved_state()

    def clear_updaters(self, recursive: bool = True) -> CameraFrame:
        """The frame no longer follows what an updater had it follow, and stays as it is at this line."""
        follows = self.__dict__.pop("_updater_follows", ())
        if not follows:
            return self
        center, height = (("here", None) if what in follows else None for what in ("center", "height"))
        if not self._cut(center, height):
            from palladion.three_d.camera import _at_start

            (x, y), h = V.frame_of(self._scene)
            V.set_frame(self._scene, center=(_at_start(x), _at_start(y)) if center else None, height=_at_start(h) if height else None)
        return self

    rotate = _turn("rotate")
    rotate_about_origin = _turn("rotate_about_origin")
    flip = _turn("flip")
    stretch = _stretch("stretch")
    stretch_about_point = _stretch("stretch_about_point")
    stretch_to_fit_width = _stretch("stretch_to_fit_width")
    stretch_to_fit_height = _stretch("stretch_to_fit_height")
    rescale_to_fit = _stretch("rescale_to_fit")


idioms.install(CameraFrame, "Mobject")  # Manim's per-frame and saved-state names raise as on any mobject


class _Recorder:
    """The frame as a frame updater sees it (`CameraFrame.add_updater`): its reads are the
    frame's; its centre and size setters are recorded, the last of each kept."""

    def __init__(self, frame: CameraFrame):
        self._frame = frame
        self._center = None  # (x, y), numbers or expressions
        self._height = None  # ("width" | "height", value)

    def __getattr__(self, name: str):
        return getattr(self._frame, name)  # reads; anything else raises as on the frame

    @property
    def width(self):
        return self._frame.width

    @property
    def height(self):
        return self._frame.height

    def get_center(self):
        if self._center is None:
            return self._frame.get_center()
        x, y = self._center
        return np.array([x, y, 0.0], dtype=object if _is_expr(x) or _is_expr(y) else float)

    def move_to(self, point_or_mobject, aligned_edge=None, coor_mask=None) -> _Recorder:
        if aligned_edge is not None or coor_mask is not None:
            raise NotImplementedError("camera.frame.move_to centres the frame on the point: drop aligned_edge and "
                                      "coor_mask")
        from palladion.mobject.handle import Mobject

        # a mobject: its centre at each instant, as Manim's updater reads it every frame
        target = point_or_mobject.live.get_center() if isinstance(point_or_mobject, Mobject) else point_or_mobject
        self._center = _center_of(target)
        return self

    def shift(self, *vectors) -> _Recorder:
        x, y = self.get_center()[:2]
        for v in vectors:
            x, y = x + v[0], y + v[1]
        self._center = (x, y)
        return self

    def set_x(self, x) -> _Recorder:
        self._center = (x, self.get_center()[1])
        return self

    def set_y(self, y) -> _Recorder:
        self._center = (self.get_center()[0], y)
        return self

    def set_width(self, width, stretch: bool = False) -> _Recorder:
        if stretch:
            _stretch("stretch_to_fit_width")(self._frame)
        self._height = ("width", width)
        return self

    def set_height(self, height, stretch: bool = False) -> _Recorder:
        if stretch:
            _stretch("stretch_to_fit_height")(self._frame)
        self._height = ("height", height)
        return self

    def scale_to_fit_width(self, width, **kwargs) -> _Recorder:
        return self.set_width(width, **kwargs)

    def scale_to_fit_height(self, height, **kwargs) -> _Recorder:
        return self.set_height(height, **kwargs)

    def set(self, **kwargs) -> _Recorder:
        for k, v in kwargs.items():
            if k == "width":
                self.set_width(v)
            elif k == "height":
                self.set_height(v)
            else:
                raise NotImplementedError(f"camera.frame.set({k}=...): the frame is its centre and its size; set "
                                          "width or height, and move it with move_to")
        return self

    def scale(self, scale_factor, about_point=None, about_edge=None) -> _Recorder:
        if about_point is not None or about_edge is not None:
            raise NotImplementedError("camera.frame.scale in an updater scales the frame about its centre: drop "
                                      "about_point and about_edge, and move_to the centre wanted")
        kind, h = self._height if self._height is not None else ("height", self._frame.height)
        self._height = (kind, h * scale_factor)
        return self


class _NotAFrameMethod(NotImplementedError, AttributeError):
    """A name the frame's animation does not have: refused, and absent to `hasattr`."""


class FrameAnimation(Animation):
    """`camera.frame.animate...`: the frame's chain reduced to an end height (stated, or a
    factor of the height when the animation starts) and an end centre (stated, or an offset
    from the centre then), played as `view.frame_changes`."""

    _ARGS = ("run_time", "rate_func", "key")

    def __init__(self, frame: CameraFrame, **kwargs):
        super().__init__(**kwargs)
        self._frame = frame
        # What it states, each a number or a value that it goes on following; "here": as it is when this starts.
        self._height = None  # ("height", h) | ("factor", f) | ("here", None)
        self._center = None  # ("center", (x, y)) | ("by", (dx, dy)) | ("here", None)
        self._share, self._held = None, []  # its tracker while a scene is compiled, and those of "here" (`view.prepare`)
        self._sealed = False

    def __call__(self, **kwargs) -> FrameAnimation:
        self._guard_recording("__call__")
        if self._sealed:
            raise TypeError("camera.frame.animate(...) takes its arguments once, before its first method")
        bad = [k for k in kwargs if k not in self._ARGS]
        if bad:
            raise TypeError(f"camera.frame.animate() got unexpected arguments {bad}: it takes {list(self._ARGS)}")
        if "run_time" in kwargs:
            Animation.__init__(self, run_time=kwargs["run_time"], rate_func=kwargs.get("rate_func", self.rate_func),
                               key=kwargs.get("key", self.key))
        else:
            self.rate_func = kwargs.get("rate_func", self.rate_func)
            self.key = kwargs.get("key", self.key)
        return self

    def _chain(self) -> FrameAnimation:
        self._sealed = True
        return self

    def _tall(self, height):
        height = _size(height)
        if not _is_expr(height):
            V._magnification(self._frame._scene, height)
        return height

    # -- the chain ------------------------------------------------------------------------
    def move_to(self, point_or_mobject, aligned_edge=None, coor_mask=None) -> FrameAnimation:
        self._guard_recording("move_to")
        if aligned_edge is not None or coor_mask is not None:
            raise NotImplementedError("camera.frame.animate.move_to centres the frame on the point: drop "
                                      "aligned_edge and coor_mask")
        self._center = ("center", tuple(map(_size, _center_of(point_or_mobject))))
        return self._chain()

    def shift(self, *vectors) -> FrameAnimation:
        self._guard_recording("shift")
        dx, dy = (sum(v) if any(map(_is_expr, v)) else math.fsum(v) for v in (
            [_size(vector[i]) for vector in vectors] for i in (0, 1)))
        if self._center is None:
            self._center = ("by", (dx, dy))
        else:
            kind, (x, y) = self._center
            self._center = (kind, (x + dx, y + dy))
        return self._chain()

    def scale(self, scale_factor, about_point=None, about_edge=None) -> FrameAnimation:
        self._guard_recording("scale")
        if about_point is not None or about_edge is not None:
            raise NotImplementedError("camera.frame.animate.scale about a point moves the frame's centre by an amount "
                                      "its start decides: scale it about its centre, and move_to the centre wanted")
        k = _factor(scale_factor)
        if self._height is None:
            self._height = ("factor", k)
        else:
            kind, v = self._height
            self._height = (kind, v * k)
        return self._chain()

    def set_height(self, height, stretch: bool = False) -> FrameAnimation:
        self._guard_recording("set_height")
        if stretch:
            _stretch("stretch_to_fit_height")(self._frame)
        self._height = ("height", self._tall(height))
        return self._chain()

    def set_width(self, width, stretch: bool = False) -> FrameAnimation:
        self._guard_recording("set_width")
        if stretch:
            _stretch("stretch_to_fit_width")(self._frame)
        self._height = ("height", self._tall(_size(width) / self._frame._aspect()))
        return self._chain()

    def scale_to_fit_height(self, height, **kwargs) -> FrameAnimation:
        return self.set_height(height, **kwargs)

    def scale_to_fit_width(self, width, **kwargs) -> FrameAnimation:
        return self.set_width(width, **kwargs)

    def set(self, **kwargs) -> FrameAnimation:
        for k, v in kwargs.items():
            if k == "width":
                self.set_width(v)
            elif k == "height":
                self.set_height(v)
            else:
                raise NotImplementedError(f"camera.frame.animate.set({k}=...): the frame is its centre and its size; "
                                          "set width or height, and move it with move_to")
        return self

    def __getattr__(self, name: str):
        if name.startswith("_"):
            raise AttributeError(name)
        if name in ("rotate", "rotate_about_origin", "flip"):
            return lambda *a, **k: _turn(name)(self._frame)
        if name in _STRETCH_REMEDY:
            return lambda *a, **k: _stretch(name)(self._frame)
        raise _NotAFrameMethod(
            f"camera.frame.animate.{name}: the frame's animation moves its centre and its size: write it with "
            "move_to, shift, scale, set(width=...), set(height=...)")

    def back_to(self, saved: SavedFrame) -> FrameAnimation:
        """The frame as `frame.copy()` found it (`Transform(frame, saved)`). What it still follows it goes on following."""
        (x, y), h = saved._now()
        (now_x, now_y), now_h = self._frame._now()
        if not ((_is_expr(x) or _is_expr(y)) and x is now_x and y is now_y):
            self.move_to((x, y))
        return self._chain() if _is_expr(h) and h is now_h else self.set_height(h)

    def pans_by_numbers(self) -> bool:
        return self._center is None or self._center[0] != "here" and not any(map(_is_expr, self._center[1]))

    def ends_at(self, center, height, r) -> tuple:
        """The centre and height this leaves, from those it starts at, where its rate function ends at `r`
        (`view.prepare`): numbers, or expressions of the values that they follow."""
        from palladion.three_d.place import by_ratio, left_by_ratio, nearing

        if r == 0:
            return center, height
        share, to = r, height
        if self._height is not None:
            how, to = self._height
            to = height if how == "here" else to * height if how == "factor" else to
            if r != 1:
                times = nearing(height, to)
                share, to = 1.0 - left_by_ratio(r, times), by_ratio(to, times, r)
        x, y = center
        if self._center is not None and self._center[0] != "here":
            how, (a, b) = self._center
            x, y = (x + share * a, y + share * b) if how == "by" else (a, b) if r == 1 and any(map(_is_expr, (x, y, a, b))) else (
                x + share * (a - x), y + share * (b - y))
        return (x, y), to

    # -- the compile ----------------------------------------------------------------------
    def changes(self):
        return V.frame_changes(self._frame._scene, self)


class Camera:
    """Manim's `scene.camera` for a 2D scene: its `frame`, and `MovingCamera`'s reads and
    `auto_zoom`."""

    def __init__(self, scene):
        self._scene = scene
        self.frame = CameraFrame(scene)

    def __repr__(self) -> str:
        return "scene.camera"

    @property
    def frame_width(self) -> float:
        return self.frame.get_width()

    @frame_width.setter
    def frame_width(self, w) -> None:
        _stretch("stretch_to_fit_width")(self.frame)

    @property
    def frame_height(self) -> float:
        return self.frame.get_height()

    @frame_height.setter
    def frame_height(self, h) -> None:
        _stretch("stretch_to_fit_height")(self.frame)

    @property
    def frame_center(self) -> np.ndarray:
        return self.frame.get_center()

    @frame_center.setter
    def frame_center(self, point) -> None:
        self.frame.move_to(point)

    def add_effects(self, *effects) -> Camera:
        """Does each `ShaderEffect` to the whole picture, in the order they are added: before the first play from the
        first frame on, after one from that moment. One put back on after a play takes its old place."""
        from palladion.shader.effects import turn

        turn(self._scene, effects, True)
        return self

    def remove_effects(self, *effects) -> Camera:
        """Leaves each out from here on, as `add_effects` puts it in."""
        from palladion.shader.effects import turn

        turn(self._scene, effects, False)
        return self

    def auto_zoom(self, mobjects, margin: float = 0, only_mobjects_in_frame: bool = False, animate: bool = True):
        """Manim's: the frame centred on the mobjects' box and sized to it (plus `margin`) along
        the side that fills it first; `animate=False` places the frame, else the animation."""
        from palladion.mobject.handle import Mobject
        from palladion.theme.constants import DOWN, LEFT, RIGHT, UP

        if only_mobjects_in_frame:
            raise NotImplementedError("camera.auto_zoom(only_mobjects_in_frame=True): pass the mobjects to frame")
        if isinstance(mobjects, Mobject):
            mobjects = [mobjects]
        box = None
        for m in mobjects:
            if m is self.frame:
                continue
            b = (m.get_critical_point(LEFT)[0], m.get_critical_point(RIGHT)[0], m.get_critical_point(UP)[1],
                 m.get_critical_point(DOWN)[1])
            box = b if box is None else (min(box[0], b[0]), max(box[1], b[1]), max(box[2], b[2]), min(box[3], b[3]))
        if box is None:
            raise ValueError("Could not determine bounding box of the mobjects given to 'auto_zoom'.")
        left, right, up, down = (float(v) for v in box)
        x, y = (left + right) / 2, (up + down) / 2
        w, h = abs(left - right), abs(up - down)
        target = self.frame.animate if animate else self.frame
        target.move_to((x, y))
        if w / self.frame.width > h / self.frame.height:
            return target.set(width=w + margin)
        return target.set(height=h + margin)


__all__ = ["Camera", "CameraFrame", "FrameAnimation"]
