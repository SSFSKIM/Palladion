"""Manim's indications (C3 V5): `FocusOn`, `Indicate`, `Flash`, `ShowPassingFlash`,
`ShowPassingFlashWithThinningStrokeWidth`, `Wiggle`, `Circumscribe`, `Blink`.

Ported from `manim/animation/indication.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). `ApplyWave` is a warp (M4) and is not here.

**The mobjects an animation makes.** `FocusOn`'s dot, `Flash`'s lines, `Circumscribe`'s
frame and the copies of `ShowPassingFlashWithThinningStrokeWidth` are handles the
animation constructs when it is written, as Manim's constructor does; the animation
names them (`_handles`), so the hand-over puts their nodes in the scene, and it
introduces them at its start and removes them at its end, as Manim's play adds and
cleans them up. Before and after, they are off screen. Their nodes are keyed under the
animation's `key=` given to the constructor (`<key>.dot`, `<key>.line<i>`,
`<key>.frame`, `<key>.segment<i>`: Z4's `child_key`), so they keep their identity when
the scene around them changes; without a key they are unkeyed nodes at the scene's root.

**What they read of another mobject** is read when the animation starts (AD7's
capture: Manim reads it when the line runs): the centre `Flash` is drawn about and the
box `Circumscribe` frames are captured reads that place the animation's own mobjects,
so a subject moved earlier on the timeline is framed where it then is. `FocusOn`
follows its mobject while it plays (Manim's target has an updater). The reads are made
at the hand-over (`_prepare`), never at the author's line, so nothing asks a typeset
subject's measures before the hand-over's batch (`prepared`).

Forms: `Indicate` is recorded on the subject's `.animate` chain (`recorded.py`); the
flashes are reveals with both ends moving (`creation.py`'s `ShowPartial`); `Wiggle`
writes each node's translation, angle and scale directly (a scale and a turn that are
different functions of progress, one map per frame); `Circumscribe` and `Blink` are
`Succession`s, `Flash` and `ShowPassingFlashWithThinningStrokeWidth` `AnimationGroup`s.
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.compat import idioms
from palladion.geometry.arc import Circle, Dot
from palladion.geometry.line import Line
from palladion.geometry.polygram import Rectangle, RoundedRectangle
from palladion.mobject import VGroup, as_point
from palladion.mobject.handle import Mobject, family_nodes
from palladion.rate import smooth, there_and_back, wiggle
from palladion.theme import constants as C
from palladion.theme.colors import GREY, PURE_YELLOW
from palladion.theme.default import current_theme
from palladion.timeline.animation import Animation, Change, _handles_only
from palladion.timeline.composition import AnimationGroup, Succession

from .creation import Create, ShowPartial
from .fading import FadeIn, FadeOut
from .recorded import Recorded
from .reveal import reveal


def child_key(key: str | None, role: str) -> str | None:
    """The key of a mobject an animation keyed `key` makes (Z4's `child_key`)."""
    return None if key is None else f"{key}.{role}"


def key_copy(copy, key: str | None):
    """Keys the nodes of `copy`, a copy an animation made, under `key`: its one node
    `key`, else each of its family's nodes `key.<j>` in order. Returns `copy`."""
    if key is not None:
        nodes = family_nodes([copy], "key_copy")
        for j, n in enumerate(nodes):
            n.key = key if len(nodes) == 1 else f"{key}.{j}"
    return copy


def at_start(handle):
    """`handle` as it stands when the animation starts: its reads (`get_center()`,
    `width`, ...) are captured reads of the engine's state then (AD7), as Manim reads a
    mobject when the animation's line runs."""
    from palladion.mobject.animate import _Views

    return _Views(captured=True).view(handle)


def prepared(anim, name: str, read):
    """What `anim._prepare()` read at the hand-over into `name`, where the kernel asked it;
    else `read()` now, while the clips are written (a kernel that does not ask yet)."""
    return anim.__dict__[name] if name in anim.__dict__ else read()


def _num(v) -> bool:
    return not isinstance(v, X.Expr)


def _min(a, b):
    return min(a, b) if _num(a) else X.minimum(a, b)


def _max(a, b):
    return max(a, b) if _num(a) else X.maximum(a, b)


def _top_level(node, what: str) -> None:
    """Refuses a node drawn inside another's (a part of an equation, a member under an
    owner): a move, scale or turn of it in the scene's coordinates goes through its
    owner's transform, which V3's lowering of member moves gives (not on this base)."""
    from palladion.mobject.membership import _is_root

    if node.parent is not None and not _is_root(node.parent):
        name = node.type_name if node.key is None else f"{node.type_name} {node.key!r}"
        raise NotImplementedError(f"{what} moves {name}, whose node is drawn inside another's "
                                  f"({node.parent.type_name}): a move in the scene's coordinates through its owner's "
                                  "transform is not available yet; animate the owner, or a member of a plain group at "
                                  "the scene's root")


# -- FocusOn ---------------------------------------------------------------------------------
class FocusOn(Animation):
    """Shrinks a spotlight onto `focus_point` (a point, or a mobject's centre, followed
    while it plays): a disc of `color` that covers the frame and is clear becomes a dot
    of no size at `opacity`, and leaves the scene.

    A mobject focus is read at each frame as it is drawn. Manim moves the dot's target
    before an animation listed after `FocusOn` (or a scene updater) moves the focus, so
    where one does, Manim's dot is one frame behind it."""

    def __init__(self, focus_point, opacity: float = 0.2, color=GREY, run_time=2, *, rate_func=smooth,
                 lag_ratio: float = 0.0, key: str | None = None):
        theme = current_theme()
        dot = Dot(radius=theme.frame_x_radius + theme.frame_y_radius, stroke_width=0, fill_color=color,
                  fill_opacity=0, key=child_key(key, "dot"))
        super().__init__(dot, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        if not isinstance(focus_point, Mobject):
            focus_point = as_point(focus_point, "FocusOn.focus_point")
        self.focus_point, self.opacity, self.color = focus_point, opacity, color

    def introduces(self):
        return self.mobjects

    def removes(self):
        return self.mobjects

    def _handles(self) -> list:
        return [*self.mobjects, *([self.focus_point] if isinstance(self.focus_point, Mobject) else [])]

    def _prepare(self) -> None:
        self._target = self._read_target()

    def _read_target(self):
        return self.focus_point.live.get_center() if isinstance(self.focus_point, Mobject) else self.focus_point

    def changes(self) -> list[Change]:
        """Manim interpolates the disc's points toward the dot's, every one of which is
        the focus: the node's translation goes to the focus and its scale to 0."""
        target = prepared(self, "_target", self._read_target)
        node = self.mobject.node

        def translation(p, cur):
            r = self.alpha(p)
            return tuple((1 - r) * cur[i] + r * target[i] for i in range(3))

        def scale(p, cur):
            r = self.alpha(p)
            return tuple((1 - r) * c for c in cur)

        def fill(p, cur):
            r = self.alpha(p)
            return ((1 - r) * cur[0] + r * self.opacity,)

        return [Change(node, "translation", translation), Change(node, "scale", scale),
                Change(node, "fill_opacity", fill)]


# -- Indicate --------------------------------------------------------------------------------
class Indicate(Recorded):
    """Scales `mobject` by `scale_factor` about its centre and turns it `color`, there
    and back (Manim's `Transform` to that copy under `there_and_back`)."""

    def __init__(self, mobject, scale_factor: float = 1.2, color=PURE_YELLOW, rate_func=there_and_back, *,
                 run_time=1.0, lag_ratio: float = 0.0, key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.scale_factor, self.color = scale_factor, color
        if not (isinstance(scale_factor, (int, float)) and scale_factor == 1):  # Manim's scale(1) moves nothing
            self.target.scale(scale_factor)
        self.target.set_color(color)


# -- the passing flashes ---------------------------------------------------------------------
class ShowPassingFlash(ShowPartial):
    """Shows a sliver `time_width` long of each of `mobject`'s paths travelling from its
    start to its end, puts it on screen for that, and takes it off whole."""

    def __init__(self, mobject, time_width: float = 0.1, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.time_width = time_width

    def introduces(self):
        return self.mobjects

    def removes(self):
        return self.mobjects

    def _bounds(self, a) -> tuple:
        tw = self.time_width
        upper = a * (1 + tw)  # Manim's interpolate(0, 1 + tw, a)
        return (_max(upper - tw, 0.0), _min(upper, 1.0))

    def _prepare(self) -> None:
        """Each member's range, and what it is left with: Manim's `clean_up_from_scene`
        makes each path whole again (`pointwise_become_partial(start, 0, 1)`), which the
        member's answer for the range [0, 1] says."""
        super()._prepare()
        whole = {}
        for m in self.mobjects[0].family_members_with_points():
            for c in reveal(m, lambda p: 0.0, lambda p: 1.0):
                whole[(id(c.node), c.prop)] = c
        self._revealed = [Change(c.node, c.prop, c.value, stretches=c.stretches,
                                 finish=lambda cur, w=whole[(id(c.node), c.prop)]: tuple(w.value(1.0, cur)))
                          for c in self._revealed]


class ShowPassingFlashWithThinningStrokeWidth(AnimationGroup):
    """`n_segments` passing flashes of copies of `vmobject`, from no stroke and the
    whole `time_width` to its own stroke width and no length: a flash that thins toward
    its tail. The other keywords are the flashes' (`run_time`, `rate_func`, ...).

    The copies are of `vmobject` as it was before the timeline, where Manim copies it as
    it stands when the line runs: a move, scale, turn or change of paint it was given on
    the timeline before is not in them."""

    def __init__(self, vmobject, n_segments: int = 10, time_width: float = 0.1, remover: bool = True, *,
                 key: str | None = None, **kwargs):
        _handles_only([vmobject], type(self).__name__)
        self.n_segments, self.time_width, self.remover = n_segments, time_width, remover
        max_stroke_width = vmobject.get_stroke_width()
        flashes = []
        for i, (width, tw) in enumerate(zip(np.linspace(0, max_stroke_width, n_segments),
                                            np.linspace(time_width, 0, n_segments), strict=True)):
            copy = key_copy(vmobject.copy().set_stroke(width=float(width)), child_key(key, f"segment{i}"))
            flashes.append(ShowPassingFlash(copy, time_width=float(tw), **kwargs))
        super().__init__(*flashes, key=key)


class Flash(AnimationGroup):
    """`num_lines` lines of `color` sent out from `point` (a point, or a mobject's centre
    when the flash starts), each a passing flash of `time_width`. The other keywords are
    the lines' flashes' (`rate_func`, ...), as in Manim."""

    def __init__(self, point, line_length: float = 0.2, num_lines: int = 12, flash_radius: float = 0.1,
                 line_stroke_width: float = 3, color=PURE_YELLOW, time_width: float = 1, run_time=1.0, *,
                 key: str | None = None, **kwargs):
        # A mobject's centre is read when the flash starts: the lines are drawn about the
        # origin and carried there (their translation).
        self.focus = point if isinstance(point, Mobject) else None
        self.point = C.ORIGIN if self.focus is not None else as_point(point, "Flash.point")
        self.color, self.line_length, self.num_lines = color, line_length, num_lines
        self.flash_radius, self.line_stroke_width, self.time_width = flash_radius, line_stroke_width, time_width
        self.animation_config = kwargs
        self.lines = self._create_lines(key)
        super().__init__(*self._create_line_anims(run_time), group=self.lines, key=key)

    def _create_lines(self, key: str | None) -> VGroup:
        lines = VGroup()
        for i, angle in enumerate(np.arange(0, C.TAU, C.TAU / self.num_lines)):
            line = Line(self.point, self.point + self.line_length * C.RIGHT, key=child_key(key, f"line{i}"))
            line.shift(self.flash_radius * C.RIGHT)
            line.rotate(angle, about_point=self.point)
            lines.add(line)
        lines.set_color(self.color)
        lines.set_stroke(width=self.line_stroke_width)
        return lines

    def _create_line_anims(self, run_time) -> list:
        return [ShowPassingFlash(line, time_width=self.time_width, run_time=run_time, **self.animation_config)
                for line in self.lines]

    def _handles(self) -> list:
        return [*super()._handles(), *([self.focus] if self.focus is not None else [])]

    def _prepare(self) -> None:
        if self.focus is not None:
            self._focus_centre = at_start(self.focus).get_center()

    def changes(self) -> list[Change]:
        out = super().changes()
        if self.focus is not None:
            centre = prepared(self, "_focus_centre", lambda: at_start(self.focus).get_center())
            out.extend(Change(line.node, "translation",
                              lambda p, cur: tuple(cur[i] + centre[i] for i in range(3))) for line in self.lines)
        return out


# -- Wiggle ----------------------------------------------------------------------------------
class Wiggle(Animation):
    """Scales `mobject` by up to `scale_value` and back (`there_and_back`) about
    `scale_about_point`, and turns it `n_wiggles` times by up to `rotation_angle` either
    way (`wiggle`) about `rotate_about_point`; a point not given is the centre (for the
    turn, the centre the scale leaves), as the mobject stands when the wiggle starts.

    Named difference: under a collection, Manim reads a centre not given from the whole
    collection while it moves each member in turn, so a member's pivot depends on where
    the others were left in the frame before; here it is the collection's centre at the
    start, scaled with the rest. A single shape, and points given, are Manim's exactly."""

    def __init__(self, mobject, scale_value: float = 1.1, rotation_angle: float = 0.01 * C.TAU, n_wiggles: int = 6,
                 scale_about_point=None, rotate_about_point=None, run_time=2, *, rate_func=smooth,
                 lag_ratio: float = 0.0, key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.scale_value, self.rotation_angle, self.n_wiggles = scale_value, rotation_angle, n_wiggles
        self.scale_about_point = None if scale_about_point is None else as_point(scale_about_point, "scale_about_point")
        self.rotate_about_point = None if rotate_about_point is None else as_point(rotate_about_point,
                                                                                   "rotate_about_point")

    def _units(self) -> list[tuple]:
        """`(node, index, count)`: what each member's progress moves. Without a lag every
        member moves alike, so each node of the subjects' families takes the map (an
        owner carries its members) and no member is asked for; under one, each drawn
        member at its own progress, asked at the hand-over (`_prepare`)."""
        if not self.lag_ratio:
            return [(n, 0, 1) for n in self.subjects()]
        members = prepared(self, "_members", self.mobjects[0].family_members_with_points)
        if len(members) <= 1:
            return [(n, 0, 1) for n in self.subjects()]
        return [(m.node, i, len(members)) for i, m in enumerate(members)]

    def _prepare(self) -> None:
        self._pivot_centre = self._read_centre()
        if self.lag_ratio:  # the drawn members, in Manim's order (an equation declares its glyphs here)
            self._members = self.mobjects[0].family_members_with_points()

    def _read_centre(self):
        if self.scale_about_point is None or self.rotate_about_point is None:
            return at_start(self.mobjects[0]).get_center()
        return None

    def changes(self) -> list[Change]:
        centre = prepared(self, "_pivot_centre", self._read_centre)
        q = centre if self.scale_about_point is None else self.scale_about_point
        out = []
        for node, i, n in self._units():
            _top_level(node, "Wiggle")
            out.extend(self._node_changes(node, i, n, q, centre))
        return out

    def _node_changes(self, node, i: int, n: int, q, centre) -> list[Change]:
        """Manim's map of each point at member progress `a`, `x -> R(θ)(s (x - q) + q - r) + r`,
        on the node's transform `T · Rz(angle) · S`: `T -> R(θ)(s (T - q) + q - r) + r`,
        the angle turned by θ, the scale times s."""
        def shape(p):
            a = self.alpha(p, i, n)
            t = there_and_back(a)
            s = (1 - t) * 1 + t * self.scale_value  # Manim's interpolate(1, scale_value, t)
            theta = wiggle(a, self.n_wiggles) * self.rotation_angle
            r = self.rotate_about_point if self.rotate_about_point is not None else \
                [q[k] + s * (centre[k] - q[k]) for k in range(3)]  # the centre after the scale
            return s, theta, r

        def translation(p, cur):
            s, theta, r = shape(p)
            v = [s * (cur[k] - q[k]) + q[k] - r[k] for k in range(3)]
            cs, sn = _cos(theta), _sin(theta)
            return (cs * v[0] - sn * v[1] + r[0], sn * v[0] + cs * v[1] + r[1], v[2] + r[2])

        def angle(p, cur):
            return (cur[0] + shape(p)[1],)

        def scale(p, cur):
            s = shape(p)[0]
            return tuple(s * c for c in cur)

        return [Change(node, "translation", translation), Change(node, "angle", angle),
                Change(node, "scale", scale)]


def _cos(v):
    return float(np.cos(v)) if _num(v) else X.cos(v)


def _sin(v):
    return float(np.sin(v)) if _num(v) else X.sin(v)


# -- Circumscribe ----------------------------------------------------------------------------
class _Placed:
    """The first member of a `Circumscribe`: its own changes and the frame's place,
    written with them (a clip held after it, through the members that follow)."""

    def changes(self) -> list[Change]:
        return [*super().changes(), *self._placement()]


_PLACED: dict[type, type] = {}


def _placed(cls: type) -> type:
    """`cls` writing the frame's place beside its own changes (`_Placed`)."""
    out = _PLACED.get(cls)
    if out is None:
        out = _PLACED[cls] = type(cls.__name__, (_Placed, cls), {"__module__": cls.__module__,
                                                                 "__qualname__": cls.__qualname__})
    return out


class Circumscribe(Succession):
    """Draws a frame around `mobject` for a moment: a `Rectangle` (`buff` from its box,
    or `(x_buff, y_buff)` along each axis) or a `Circle` (through its box's corners,
    `buff` wider), `color`, `stroke_width`;
    a passing flash of `time_width` by default, faded in or out (drawn or undrawn
    otherwise) when `fade_in` or `fade_out` says so. The other keywords are the
    `Succession`'s.

    The frame is placed from `mobject`'s box when the animation starts (captured reads,
    AD7): it is drawn at a unit size and carried to the box by its node's translation
    and scale, which are exact for a rectangle and a circle."""

    def __init__(self, mobject, shape=Rectangle, fade_in: bool = False, fade_out: bool = False,
                 time_width: float = 0.3, buff: float | tuple[float, float] = C.SMALL_BUFF, color=PURE_YELLOW,
                 run_time=1,
                 stroke_width: float = C.DEFAULT_STROKE_WIDTH, *, key: str | None = None, **kwargs):
        _handles_only([mobject], type(self).__name__)
        if shape is Rectangle:  # Manim's SurroundingRectangle, of a unit box
            frame = RoundedRectangle(width=1.0, height=1.0, corner_radius=0.0, color=color, stroke_width=stroke_width,
                                     key=child_key(key, "frame"))
        elif shape is Circle:  # a unit circle
            frame = Circle(color=color, stroke_width=stroke_width, key=child_key(key, "frame"))
        else:
            raise ValueError("shape should be either Rectangle or Circle.")
        if shape is Circle and isinstance(buff, tuple):  # Manim's scale by `(radius + buff) / radius` fails on it
            raise ValueError("Circumscribe with a Circle takes one buff, not (x_buff, y_buff): the circle is scaled "
                             "evenly")
        self.subject, self.frame, self.shape, self.buff = mobject, frame, shape, buff
        half = run_time / 2
        if fade_in and fade_out:
            members = [_placed(FadeIn)(frame, run_time=half), FadeOut(frame, run_time=half)]
        elif fade_in:
            from .creation import Uncreate

            frame.reverse_direction()
            members = [_placed(FadeIn)(frame, run_time=half), Uncreate(frame, run_time=half)]
        elif fade_out:
            members = [_placed(Create)(frame, run_time=half), FadeOut(frame, run_time=half)]
        else:
            members = [_placed(ShowPassingFlash)(frame, time_width, run_time=run_time)]
        members[0]._placement = self._placement
        super().__init__(*members, key=key, **kwargs)

    def _handles(self) -> list:
        return [*super()._handles(), self.subject]

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new.animations[0]._placement = new._placement  # the copy's first member places from the copy's reads
        return new

    def _prepare(self) -> None:
        self._box = self._read_box()

    def _read_box(self) -> tuple:
        v = at_start(self.subject)
        return v.width, v.height, v.get_center()

    def _placement(self) -> list[Change]:
        """The frame's translation and scale from the subject's box at the start: Manim's
        frame is `SurroundingRectangle(m, buff)` (its points' width and height plus
        twice the buffer along each, centred on its anchors' centre) or
        `Circle().surround(m)` scaled by `(radius + buff) / radius`, `radius` half the
        diagonal of that box."""
        w, h, c = prepared(self, "_box", self._read_box)
        if self.shape is Rectangle:
            bx, by = self.buff if isinstance(self.buff, tuple) else (self.buff, self.buff)
            k = (w + 2 * bx, h + 2 * by, 1.0)
        else:
            radius = X.sqrt(w * w + h * h) / 2
            k = (radius + self.buff, radius + self.buff, 1.0)
        node = self.frame.node
        return [Change(node, "translation", lambda p, cur: tuple(c[i] + k[i] * cur[i] for i in range(3))),
                Change(node, "scale", lambda p, cur: tuple(k[i] * cur[i] for i in range(3)),
                       stretches=self.shape is Rectangle)]


# -- Blink -----------------------------------------------------------------------------------
class _SetOpacity(Recorded):
    """Manim's `UpdateFromFunc(mob, lambda m: m.set_opacity(v))` inside `Blink`: the
    opacity of the fill and the stroke set to `v` outright for the whole run."""

    suspend_mobject_updating = False  # UpdateFromFunc's

    def __init__(self, mobject, opacity: float, run_time, key: str | None = None):
        super().__init__(mobject, run_time=run_time, key=key)
        self.opacity = opacity
        self.target.set_opacity(opacity)

    def _shape(self, t):
        return 1.0

    def changes(self) -> list[Change]:
        return [Change(c.node, c.prop, c.value, stretches=c.stretches) for c in super().changes()]


class Blink(Succession):
    """Shows `mobject` (its fill and stroke at opacity 1) for `time_on` and hides it (at
    0) for `time_off`, `blinks` times, then shows it again unless `hide_at_end`. As in
    Manim, showing sets the opacity outright: a shape with no fill is shown filled. The
    other keywords are the `Succession`'s."""

    def __init__(self, mobject, time_on: float = 0.5, time_off: float = 0.5, blinks: int = 1,
                 hide_at_end: bool = False, *, key: str | None = None, **kwargs):
        _handles_only([mobject], type(self).__name__)
        members = []  # Manim repeats two animations; a timeline item has one place, so each blink has its own
        for i in range(blinks):
            members += [_SetOpacity(mobject, 1.0, time_on, child_key(key, f"on{i}")),
                        _SetOpacity(mobject, 0.0, time_off, child_key(key, f"off{i}"))]
        if not hide_at_end:
            members.append(_SetOpacity(mobject, 1.0, time_on, child_key(key, f"on{blinks}")))
        super().__init__(*members, key=key, **kwargs)


# Manim's set-up hooks of these classes (`Flash.create_lines`, `Wiggle.get_scale_about_point`,
# ...) raise MANIM_IDIOM, naming the form (compat/): here a pivot is read when the animation
# starts, and the lines are made when it is written.
idioms.install(Flash, "class:Flash")
idioms.install(Wiggle, "class:Wiggle")

__all__ = ["FocusOn", "Indicate", "Flash", "ShowPassingFlash", "ShowPassingFlashWithThinningStrokeWidth", "Wiggle",
           "Circumscribe", "Blink"]
