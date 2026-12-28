"""The scene, and its emission as the wire form (C1 FD3, FD4).

`Scene.to_wire()` writes the container `pld-ir` builds into a package: per-node calls
for structure, arrays as resources (FD4), every default stored. Python computes no
hash, solves nothing and lays nothing out (FD3): node ids, resource hashes and every
baked result are the build's.
"""

from __future__ import annotations

import contextlib
import functools
import math
import os
import struct
import re
import sys
import unicodedata
import weakref
from collections.abc import Callable, Iterable, Mapping
from dataclasses import replace
from fractions import Fraction
from typing import NamedTuple
from pathlib import Path as FsPath

import numpy as np

from palladion import ir
from palladion.claims import write as write_claims
from palladion.expr import Expr, Graph, call_site, lift, sampled_function_bytes, trace
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.builder import builder
from palladion.ir.diagnostics import DiagnosticError

from . import bakes, finish, forms, lighting
from . import meshes
from . import nodes as N
from . import fields as grids
from . import footage
from . import rigs, scales, shaders, shapes, stored, tables
from . import timing as T
from .invocation import scene_script
from .pictures import File, Unread, looked_at, trimmed
from .pictures import together as read_together

SDK = "palladion-sdk/0"
_DIGEST = re.compile(r"^[0-9a-f]{64}$")
_FILE = re.compile("sha256:([0-9a-f]{64})")  # a font file in a text's style
_NONE = 0xFFFFFFFF  # GeneratedClip.first and last without a picture


class ClipMedia(NamedTuple):
    """What a clip's file is (package.fbs `ClipFile`): its frames, their rate and size as they lie in the file, and its
    colour as H.273 code points, never 2 (unspecified). `turned`: the quarter turns clockwise after which its picture is
    upright; `uneven`: its frames have times of their own, and these are the nearest at `rate`. `alpha`: a `fb.ClipAlpha`;
    `matte`: the SHA-256, the size in bytes and the `ClipMedia` of the file whose brightness it is, where it isn't the file's own."""
    frames: int
    rate: Fraction
    width: int
    height: int
    primaries: int
    transfer: int
    matrix: int
    chroma_location: int = 0
    full_range: bool = False
    sound: bool = False
    turned: int = 0
    uneven: bool = False
    alpha: int = 0
    matte: tuple | None = None


class Blob(NamedTuple):
    """An external blob a scene names (`Scene.blob`): its SHA-256 as 64 hex digits, its
    size in bytes (0 where none was stated), and its role ("" or the role given, as a
    narration's "narration")."""
    sha256: str
    size: int
    role: str


# The code the wire's refusals of what the scene names or holds are raised under: until a code of
# their own is registered (SCENE_INVALID, with c3.toml's next batch), the closest registered one,
# whose fix (write the form the message names) each of these messages gives. The switch is this line.
SCENE_INVALID = "MANIM_FORM_UNSUPPORTED"


class SceneInvalid(DiagnosticError, ValueError):
    """What the scene names or holds that its wire cannot carry (`SCENE_INVALID`): a node,
    interval or cue that is not this scene's or not on it, or a trail, pose or
    set of updaters the build cannot take. Raised at the line of what names it, with the form
    that builds; a ValueError, as the wire's refusals were."""

    def __init__(self, message: str, site=None):
        known = site is not None and len(site) >= 2 and isinstance(site[1], int) and site[1] > 0
        super().__init__(SCENE_INVALID, message, *(tuple(site[:2]) if known else (None, None)))


def _named(n) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


# The scenes this process made, for the exit hook `import palladion` installs: weak references,
# so a dropped scene leaves; appended as `__init__`'s last statement, so a scene whose
# construction raised is not here.
_made: list = []


def scenes() -> list:
    """The live scenes this process made, in the order they were made (not exported)."""
    return [s for s in (r() for r in _made) if s is not None]


def _gravity(given) -> tuple[float, float, float]:
    try:
        out = (0.0, 0.0, -float(given)) if isinstance(given, (int, float)) and not isinstance(given, bool) else tuple(float(v) for v in given)
    except (TypeError, ValueError):
        out = ()
    if len(out) != 3 or not all(map(math.isfinite, out)):
        raise ValueError(f"Scene(gravity={given!r}): metres a second squared, a number downward (9.81 on the earth, 1.62 on the moon, 0 far from both) or three, x, y, z")
    return out


class Scene:
    """A scene: a root group, its timing, cues and blobs."""

    def __init__(self, fps=60, *, background=(0.0, 0.0, 0.0), frame_height: float = 8.0,
                 aspect=Fraction(16, 9), key: str | None = None, default_lights: bool = True,
                 look: str | None = None, fill_light: float | None = None, light: str | None = None, gravity=9.81, reflections=True, _register: bool = True):
        rate = Fraction(*fps) if isinstance(fps, tuple) else Fraction(fps)
        if not 1 <= rate <= 1000:
            raise ValueError(f"the frame rate is between 1 and 1000 fps, got {rate}")
        self._frame = T.frame_flicks(rate)  # Flicks per frame
        self._frame_rate = rate
        bg = N.coerce(background, 3, "Scene.background")
        if not all(isinstance(c, float) for c in bg):
            raise TypeError("Scene.background: the background is one constant colour for the scene (FD9)")
        self.background = bg
        self.gravity = _gravity(gravity)  # metres a second squared: what pulls at all that is simulated
        self.background_of = None  # the node whose fill colour is the background at each instant, where that changes
        self.frame_size = (float(frame_height) * float(aspect), float(frame_height))
        self.look = lighting.look(look)  # None: the film's, else "film"
        if fill_light is not None and (isinstance(fill_light, (bool, str)) or not math.isfinite(fill_light) or fill_light < 0):
            raise ValueError(f"Scene(fill_light={fill_light!r}): how many times as strong the light from all round is, 1 as it is and 0 for none")
        self.light = lighting.light(light)  # a set of `default_light`'s, or None: what `default_lamps` finds
        from . import reflections as mirrored
        self.reflections = mirrored.said(reflections)  # what polished things mirror where nothing stands; True: what the scene has by itself
        self.film_light: str | None = None  # its film's, which it has where it states neither that nor a lamp
        self.clean = False  # whether it is mathematics on a bare page, whose light is even
        self.fill_light = None if fill_light is None else float(fill_light)  # None: `lighting.DEFAULT_FILL`'s, where a lamp and nothing from all round is stated
        self.default_lights = bool(default_lights)  # `lighting.default_lamps` where no Light is stated
        self.default_camera = None  # `f(tree)`: the camera to write for a tree of 3D content without one, or None
        self._default_lamps: list[N.Node] | None = None  # with that camera, once settled (`settle_light`)
        self._fills: dict[int, tuple] | None = None  # the automatic fills by id, each with what it reads, once settled
        self.root = N.Group(key=key, type_name="Scene")
        self.timeline: T.Interval | None = None
        self._intervals: list[T.Interval] = []
        self._grouped: set[int] = set()
        self._constraints: list[T.Constraint] = []
        self._cues: list[T.Cue] = []
        self._blobs: dict[bytes, tuple[int, str]] = {}
        self._compiling = False
        self._saved = None  # the transaction's saved state while compiling() runs (`enroll`)
        self._broken: str | None = None  # why a failed compiling() left the scene unusable
        self._narrations: list[tuple] = []  # digest, leaf, duration, key, text, words, cue_grade (`narration`)
        self._generated: list[tuple] = []  # key, leaf, duration, file, interpolated, first, last (`generated_clip`)
        self._sounds: list[tuple] = []  # what `sound` was given
        self._claims: list[tuple] = []  # what the script claims, each with (node, column, name) of what shows it (`palladion/claims.py`)
        self._layout_poses: list[N.LayoutPose] = []
        self._names: list[N.Names] = []
        self._view_group: N.Node | None = None
        self.shutter_angle = 0  # for how many degrees a run opens the shutter that isn't told: what its nodes say (`Node.smears`), once it is written
        self.effects: list[shaders.Shader] = []  # done to the whole picture, in this order
        self.finish: finish.FrameFinish | None = None  # and before them (`finish.say`), by what the scene says and its film
        self.own_finish, self.film_finish, self.lit_finish = {}, {}, {}
        self.camera: N.Camera | None = None  # the scene's own, where views have others (package.fbs Composition.camera)
        self.in_frame: list[N.Node] = []  # the root's children that are fixed to the frame, and lie over the finish
        if _register:  # a private measurement wire is never a script to report or materialize
            _made.append(weakref.ref(self, _made.remove))

    @property
    def frame_rate(self) -> Fraction:
        """Frames per second, fixed for the scene's lifetime: its beats' windows are
        whole frames at this rate."""
        return self._frame_rate

    @property
    def frame(self) -> int:
        """Flicks per frame."""
        return self._frame

    # -- content ---------------------------------------------------------------
    def add(self, *nodes: N.Node) -> Scene:
        self.root.add(*nodes)
        return self

    def blob(self, sha256: str, *, size: int = 0, role: str = "") -> None:
        """Names an external blob by its SHA-256 digest (C6's blob store) in the
        package's blob table. A URL is never stored (root I2)."""
        if not isinstance(sha256, str) or not _DIGEST.match(sha256):
            raise ValueError(f"a blob is named by its 64-hex-digit SHA-256 digest, not {sha256!r}; "
                             "a package never holds a URL")
        digest = bytes.fromhex(sha256)
        if not role and digest in self._blobs:
            role = self._blobs[digest][1]  # a role already given (a narration's) is kept
        self._blobs[digest] = (int(size), role)

    @property
    def blobs(self) -> tuple[Blob, ...]:
        """The external blobs the scene names, one each, in the order of the package's
        blob table (by digest, as `to_wire` writes it, which adds the font files its texts
        name, role "font"). A copy: changing it changes nothing in the scene."""
        return tuple(Blob(d.hex(), *self._blobs[d]) for d in sorted(self._blobs))

    def narration(self, sha256: str, *, size: int, duration_flicks: int, key: str | None = None, text: str = "",
                  words=(), cue_grade: bool = False,
                  label: str = "", site=None) -> T.Interval:
        """A narration's audio on the timeline (package.fbs `NarrationClip`): names the blob
        (role "narration") and returns the leaf it plays from, fixed at `duration_flicks` (the
        audio's exact length, in Flicks as the lock entry's `media.duration_flicks` gives it)
        rounded up to the frame grid; place it like any interval. `text` is what is spoken and
        `words` its words, each `(c0, c1, t0, t1)`: code points of `text` and Flicks into the audio
        (the lock entry's `speech.words`); captions are made from them. `cue_grade`: the times
        are good enough to place a visual event at. Pin a word at
        `offset_flicks` into the audio with `constrain(leaf.start, item.start, lo=o, hi=o)`,
        `o = scene.frame_offset(offset_flicks)` (a `Flicks`, so `constrain` reads it as such)."""
        site = T.site_of(site)  # checked before anything changes
        duration = duration_flicks
        if isinstance(duration, bool) or not isinstance(duration, int) or duration <= 0:
            raise ValueError(f"a narration's duration_flicks is a positive whole number of Flicks, got {duration!r}")
        held = self._blobs.get(bytes.fromhex(sha256)) if _DIGEST.match(str(sha256)) else None
        if held is not None and held[1] not in ("", "narration"):
            raise ValueError(f"blob {sha256} is already named with role {held[1]!r}, not narration")
        self.blob(sha256, size=size, role="narration")
        f = self.frame
        length = -(-duration // f) * f
        iv = T.make_interval(T.Flicks(length), label=label or (key or "narration"), frame=f, site=site)
        self._intervals.append(iv)
        self._narrations.append((bytes.fromhex(sha256), iv, duration, key, text, tuple(words), cue_grade))
        return iv

    def sound(self, sha256: str, interval: T.Interval, *, size: int = 0, at_end: bool = False, offset_flicks: int = 0,
              delay_flicks: int = 0, gain_db: float = 0., name: str = "", from_flicks: int = 0, duration_flicks: int = 0,
              levels: tuple[tuple[int, float], ...] = (), with_picture: bool = False,
              until: tuple[T.Interval, bool, int] | None = None, loop_flicks: int | None = None,
              fade_flicks: tuple[int, int] = (0, 0), gain_of=None, under_speech: float | None = None, speech: bool = False) -> None:
        """A sound effect on the timeline (package.fbs `SoundClip`): its event is the solved start of
        `interval`, or its end with `at_end`, plus `offset_flicks`, and the blob plays from `delay_flicks` after
        that. It reads the timeline and is no part of it. A blob the scene names already keeps its role. Of the file
        `duration_flicks` are played from `from_flicks` on, as loud at each moment as `levels` say, `(flicks since it
        started, 0 to 1)`; `with_picture` is a video's own, which is heard while the picture is. `until`, an interval,
        whether its end is meant, and Flicks from there, is where it is over. With `loop_flicks` the file goes round
        till then, each round having so many in common with the next. `gain_of` is a `Tracker` of the scene whose value
        is added to `gain_db` at each moment. `under_speech` is how many LU it stays quieter than speech while that is
        heard; and `speech` says that it is speech itself."""
        for flicks in (offset_flicks, delay_flicks, from_flicks, duration_flicks, *fade_flicks, loop_flicks or 0,
                       0 if until is None else until[2]):
            if isinstance(flicks, bool) or not isinstance(flicks, int):
                raise TypeError(f"a sound's times are whole numbers of Flicks, not {flicks!r}")
        if not -100 <= gain_db <= 40:
            raise ValueError(f"a sound's gain is from -100 to 40 dB, got {gain_db!r}")
        held = self._blobs.get(bytes.fromhex(sha256)) if _DIGEST.match(str(sha256)) else None
        self.blob(sha256, size=size, role="sound" if held is None else "")
        self._sounds.append((bytes.fromhex(sha256), interval, at_end, offset_flicks, delay_flicks, float(gain_db), name,
                             from_flicks, duration_flicks, tuple(levels), with_picture, until, loop_flicks, fade_flicks, gain_of,
                             under_speech, speech))

    def generated_clip(self, key: str, interval: T.Interval, *, duration_flicks: int, sha256: str | None = None,
                       size: int = 0, media: ClipMedia | None = None,
                       interpolated: tuple[str, int, ClipMedia] | None = None, first: tuple[str, int] | None = None,
                       last: tuple[str, int] | None = None, site=None) -> None:
        """A generated video's slot on the timeline (package.fbs `GeneratedClip`), one record in
        Composition.generated per call, in call order. `key` is the request's asset id;
        `interval` is the caller's leaf of this scene, which the member binds to `duration_flicks`
        (the clip's length in Flicks) rounded up to the frame grid; `sha256` names the bound
        output (role "generated-video") with its `size` in bytes, None while unbound, and
        `media` says what that file is. `interpolated` is the same clip at more frames a second,
        shown in its place (role "interpolated-video"), and `first` and `last` the pictures its
        first and last frames were conditioned on (role "conditioning-frame"), each a digest and
        a size. Only the arguments' types and shapes are refused here, naming `site`: the
        member's rules (the id grammar, a unique key, the leaf's length, a positive duration,
        what a file must state) are the build's (PACKAGE_INVALID). Draws nothing."""
        site = T.site_of(site)  # checked before anything changes
        where = f"generated clip {key!r} at {site[0]}:{site[1]}"
        if not isinstance(key, str):
            raise TypeError(f"{where}: the key is a str (an asset id), not {type(key).__name__}")
        if not isinstance(interval, T.Interval):
            raise TypeError(f"{where}: the interval is a timing interval of this scene, not "
                            f"{type(interval).__name__}")
        if not any(interval is x for x in self._intervals):
            raise ValueError(f"{where}: the interval is not one of this scene's")
        duration = duration_flicks
        if isinstance(duration, bool) or not isinstance(duration, int):
            raise TypeError(f"{where}: duration_flicks is a whole number of Flicks, not {duration!r}")
        if not T.INT64_MIN <= duration <= T.INT64_MAX:
            raise ValueError(f"{where}: duration_flicks is a whole number of Flicks in int64, not {duration}")

        # Each blob checked before any is named, so a refused call changes nothing.
        named: list[tuple[str, int, str]] = []

        def check(sha256, size, role) -> bytes:
            if isinstance(size, bool) or not isinstance(size, int):
                raise TypeError(f"{where}: size is a whole number of bytes, not {size!r}")
            if not 0 <= size < 1 << 64:
                raise ValueError(f"{where}: size is a whole number of bytes in uint64, not {size}")
            if not isinstance(sha256, str) or not _DIGEST.fullmatch(sha256):
                raise ValueError(f"{where}: its output is named by its 64-hex-digit SHA-256 digest, not {sha256!r}")
            held = self._blobs.get(bytes.fromhex(sha256))
            if held is not None and held[1] not in ("", role):
                raise ValueError(f"{where}: blob {sha256} is already named with role {held[1]!r}, not {role}")
            if held is not None and held[0] and size and held[0] != size:
                raise ValueError(f"{where}: blob {sha256} is already named with size {held[0]}, not {size}")
            # A size left unstated (0) keeps the one the table already holds for the digest; that
            # one came through `Scene.blob`, which takes any int, so it is checked here too.
            effective = size or (held[0] if held else 0)
            if not 0 <= effective < 1 << 64:
                raise ValueError(f"{where}: size is a whole number of bytes in uint64, not {effective} (the size "
                                 f"blob {sha256} is already named with)")
            named.append((sha256, effective, role))
            return bytes.fromhex(sha256)

        file = None if sha256 is None else (check(sha256, size, "generated-video"), media)
        faster = None if interpolated is None else (check(*interpolated[:2], "interpolated-video"), interpolated[2])
        ends = [None if x is None else check(*x, "conditioning-frame") for x in (first, last)]
        for digest, size_, role in named:
            self.blob(digest, size=size_, role=role)
        self._generated.append((key, interval, duration, file, faster, *ends))

    def frame_offset(self, offset_flicks: int) -> T.Flicks:
        """`offset_flicks` (Flicks) rounded to the nearest whole frame, ties to the later frame,
        as `Flicks`: how a word's offset into a narration becomes a bound the frame grid can
        hold. Being `Flicks`, it passes to `constrain` as it is (a plain int there is seconds)."""
        f = self.frame
        return T.Flicks((2 * int(offset_flicks) + f) // (2 * f) * f)

    # -- time ------------------------------------------------------------------
    def beat(self, duration=None, *, min=None, max=None, weight: float = 1.0, label: str = "",
             site=None) -> T.Interval:
        """An interval of `duration` seconds. Fixed when that is a whole number of
        frames; otherwise free between the frames either side of it, preferring the
        exact duration. `min`/`max` replace either bound (hard, exact). `weight` is
        what a second off the preferred duration costs, relative to other beats."""
        iv = T.make_interval(duration, min=min, max=max, weight=weight, label=label, frame=self.frame,
                             site=site)
        self._intervals.append(iv)
        return iv

    def _group(self, kind: int, items, label: str, site) -> T.Interval:
        site = T.site_of(site)  # checked before anything changes
        if len({id(it) for it in items}) != len(items):
            raise ValueError("an interval appears twice in one group")
        for it in items:
            if not isinstance(it, T.Interval) or not any(it is x for x in reversed(self._intervals)):
                raise ValueError("a group's children are intervals of this scene")
            if id(it) in self._grouped:
                raise ValueError(f"interval {it.label or ''} is already in a group")
        for it in items:
            self._grouped.add(id(it))
        # A group's own duration has no preference: its children's set it (weight 0).
        iv = T.make_interval(None, weight=0.0, label=label, group=kind, children=items, site=site)
        self._intervals.append(iv)
        return iv

    def seq(self, *items: T.Interval, label: str = "", site=None) -> T.Interval:
        """Runs `items` back to back. The sequence ends with the last, or later if a
        constraint holds it, and only when none of `items` can stretch to meet it."""
        return self._group(T.SEQUENTIAL, items, label, site)

    def par(self, *items: T.Interval, label: str = "", site=None) -> T.Interval:
        """Starts `items` together. The group ends with the item of the latest preferred
        end (the first such), which stretches before the group holds; the others
        finish when they finish."""
        return self._group(T.PARALLEL, items, label, site)

    def cue(self, name: str, time, *, site=None) -> T.Cue:
        c = T.Cue(name, T.to_flicks(time), T.site_of(site))
        self._cues.append(c)
        return c

    def constrain(self, a, b, *, lo=None, hi=None, label: str = "", site=None) -> T.Constraint:
        """Requires `b - a` in [lo, hi] (seconds or Flicks; None is unbounded)."""
        pa, pb = (x.point if isinstance(x, T.Cue) else x for x in (a, b))
        c = T.Constraint(pa, pb, T.INT64_MIN if lo is None else T.to_flicks(lo),
                         T.INT64_MAX if hi is None else T.to_flicks(hi), label, T.site_of(site))
        self._constraints.append(c)
        return c

    # -- the 2D camera's view group (C3 AD4) --------------------------------------------
    @property
    def view_group(self) -> N.Node | None:
        """The 2D camera's view group (package.fbs Composition.view_group), or None (the
        default: the world is the scene). Its transform is the camera's: a draw under it
        reaches scene units through the transforms below it, and the stroke's test of
        coincident ends reads those. Which node may be the group (a Group of Screen content
        with only Screen 2D content under it, ...) is the engine's to check, when the package
        is built. At None the package holds no field for it."""
        return self._view_group

    @view_group.setter
    def view_group(self, node: N.Node | None) -> None:
        if node is not None and not isinstance(node, N.Node):
            raise TypeError(f"the view group is a node of the scene or None, not {type(node).__name__}")
        self._view_group = node

    # -- layout (C3 Z6) ------------------------------------------------------------
    def layout_pose(self, container: N.Node, sets: Mapping, *, during: T.Interval, rate: Callable | None = None,
                    site=None) -> N.LayoutPose:
        """Declares a key pose of `container`, a Flex or a Grid, and its span (package.fbs
        LayoutPose). From the solved end of `during` on, each node of `sets` has the members
        given set and every other member keeps the value in force. `sets` maps a node to
        its members, `{node: {member: value}}`: the container takes its own (as
        `set_layout`), a child of it its item's (as `set_layout_item`), and a member given
        None (`width=None`, `gap=None`: any value member) becomes absent. With positive length `during` is the span over
        which the nodes the pose moves travel to their new slots, by `rate` (a function of
        progress in [0, 1], traced, as a tween's; None is linear); with zero length the pose
        steps. Poses apply in the order of their ends, and at one end in the order declared
        here."""
        site = T.site_of(site)  # checked before anything changes
        if not isinstance(container, N._Container):
            raise TypeError(f"a layout pose's container is a Flex or a Grid, not {type(container).__name__}")
        if not isinstance(during, T.Interval) or not any(during is x for x in self._intervals):
            raise ValueError("a layout pose runs during an interval of this scene")
        if not isinstance(sets, Mapping):
            raise TypeError(f"a layout pose's sets map a node to its members, not a {type(sets).__name__}")
        out = []
        for node, members in sets.items():
            if node is container:
                table = container.TABLE
            elif isinstance(node, N.Node) and node.parent is container:
                table = "LayoutItem"
            else:
                raise ValueError(f"a layout pose of {container.type_name} sets members of the container or of its "
                                 f"children, and {getattr(node, 'type_name', node)!r} is neither")
            if not isinstance(members, Mapping):
                raise TypeError(f"a layout pose's members of {node.type_name} map a member to its value, not a "
                                f"{type(members).__name__}")
            named = N.layout_members(table, members, node, pose=True)
            out.append((node, table, tuple(sorted(named.items(), key=lambda m: N.field_id(table, m[0])))))
        traced = self._pose_rate(rate, "a layout pose's")
        pose = N.LayoutPose(container, during, traced, tuple(out), site)
        self._layout_poses.append(pose)
        return pose

    def place_names(self, names: N.Names) -> N.Names:
        """Has the build place `names` (package.fbs Names), clear of those handed over before."""
        self._names.append(names)
        return names

    def rechoice(self, node: N.Node, *, during: T.Interval, rate: Callable | None = None, site=None) -> N.LayoutPose:
        """Declares a re-choice of `node`, which states avoid (`Node.set_avoid`): a layout
        pose with no sets (package.fbs LayoutPose). At the solved end of `during` the build
        chooses the node's place again, the first of its candidates proven clear from then
        on; with positive length `during` is the span over which it travels there, by `rate`
        (a function of progress in [0, 1], traced, as a tween's; None is linear), and with
        zero length it steps."""
        site = T.site_of(site)
        if not isinstance(node, N.Node) or node.avoid is None:
            raise ValueError(f"a re-choice is of a node that states avoid, and {getattr(node, 'type_name', node)!r} "
                             "states no avoid")
        if not isinstance(during, T.Interval) or not any(during is x for x in self._intervals):
            raise ValueError("a re-choice runs during an interval of this scene")
        pose = N.LayoutPose(node, during, self._pose_rate(rate, "a re-choice's"), (), site)
        self._layout_poses.append(pose)
        return pose

    def stand_in(self, groups: Mapping[int, N.Node]) -> None:
        """The layout poses of an item go to the group that now stands in its container for it, by the item's id."""
        self._layout_poses = [replace(p, sets=tuple((groups.get(id(n), n), *rest) for n, *rest in p.sets))
                              for p in self._layout_poses]

    @staticmethod
    def _pose_rate(rate: Callable | None, what: str):
        if rate is None:
            return None
        outputs = trace(rate)
        if len(outputs) != 1:
            raise ValueError(f"{what} rate returns one value, the shaped progress, not {len(outputs)}")
        return outputs[0]

    # -- default lamps -----------------------------------------------------------
    def _lamps_to_write(self, order=None) -> list[N.Light]:
        """The camera and the lamps the wire adds to those stated: as settled, else by the whole tree (`order`, where it was
        walked)."""
        if self._default_lamps is not None:
            return self._default_lamps
        order = lighting.preorder(self.root) if order is None else list(order)
        (_, own), *rooms = lighting.rooms(order)
        camera = None if self.default_camera is None else self.default_camera(own)
        if camera is not None:
            own = [*own, (camera, 0)]
        when, mirrored = self._when(), self.reflections
        lamps = lighting.default_lamps(own, self.fill_light, when, self.light, self.film_light, self.clean, mirrored, self.background, self.default_lights)
        for space, nodes in rooms:
            # A stage's own lamps are its light, the sun of a sky among them: the light that the scene is named is for one that has none.
            named = None if any(isinstance(n, N.Light) and n.light_kind in lighting.LAMPS for n, _ in nodes) else self.light
            its = mirrored.copy() if isinstance(mirrored, N.Node) else mirrored
            for lamp in lighting.default_lamps(nodes, self.fill_light, when, named, self.film_light, self.clean, its, self.background, self.default_lights):
                lamp._stands_on = space  # a node of its own, `_emit` puts it there
                lamps.append(lamp)
        return lamps if camera is None else [camera, *lamps]

    def _when(self) -> Callable:
        """A function that gives where each interval of the timeline lies, by its id, and how long the scene is, in seconds:
        worked out at the first call."""
        @functools.cache
        def when() -> tuple[dict, float]:
            from palladion.timeline.solve import SolverMissing, solved_frames

            from .reach import interval_frames
            if self.timeline is None:  # one instant
                return {}, 0.0
            try:
                spans, end = interval_frames(self, lambda: solved_frames(self.timing_wire()))
            except (DiagnosticError, SolverMissing) as e:  # which the build says
                raise lighting._Unknown from e
            rate = float(self.frame_rate)
            return {k: (a / rate, b / rate) for k, (a, b) in spans.items()}, end / rate
        return when

    def lamps_beside(self, order) -> list[N.Node]:
        """The camera and the lamps that the wire adds to those stated in `order`, for who reads them before it is written: these are
        then the ones."""
        self._default_lamps = self._lamps_to_write(order)
        return self._default_lamps

    def _fill_reads(self, lamp: N.Light) -> tuple | None:
        """What `lamp` reads of the scene's surfaces (`lighting.surfaces`) where it is an automatic fill: as settled."""
        if self._fills is not None:
            return self._fills.get(id(lamp))
        return self._surfaces_about([lamp]).get(id(lamp)) if lamp.automatic else None

    def _surfaces_about(self, fills: list, order=None) -> dict:
        """By fill, what it reads of the surfaces that stand where it does."""
        if not fills:
            return {}
        rooms = {id(n): nodes for n, nodes in lighting.rooms(lighting.preorder(self.root) if order is None else order)}
        reads = {k: lighting.surfaces(rooms[k]) for k in {id(_stands_in(f)) for f in fills}}
        return {id(f): reads[id(_stands_in(f))] for f in fills}

    def settle_light(self) -> None:
        """Decides both on the tree as it stands: called before a compile of one frame takes the rest out of it, the
        clip that gives a fill its colour among it."""
        order = lighting.preorder(self.root)
        self._default_lamps = self._lamps_to_write(order)
        fills = [n for n in (*(n for n, _ in order), *self._default_lamps) if isinstance(n, N.Light) and n.automatic]
        self._fills = self._surfaces_about(fills, order)

    # -- transactions ------------------------------------------------------------
    # The scene's own state a compile may change, restored by `compiling()`; the rest
    # of its attributes are fixed at construction (tests enumerate both).
    _RESTORED = ("timeline", "background", "background_of", "frame_size", "_intervals", "_grouped", "_constraints", "_cues",
                 "_blobs", "_narrations", "_generated", "_sounds", "_claims", "_layout_poses", "_names", "_view_group", "effects",
                 "finish", "own_finish", "film_finish", "lit_finish", "in_frame", "camera",
                 "_default_lamps", "_fills")
    _FIXED = ("_frame", "_frame_rate", "root", "default_lights", "look", "light", "reflections", "film_light", "clean", "fill_light", "default_camera", "_compiling", "_saved", "_broken",
              "shutter_angle", "gravity")  # what the last write found, for the run that asked for it

    @property
    def is_compiling(self) -> bool:
        """Whether a `compiling()` block is open: its package is being written, and no line of the script runs."""
        return self._compiling

    @contextlib.contextmanager
    def compiling(self, also=(), *, last: bool = False):
        """A transaction over the scene: when the block raises, the scene and every node
        in its tree are as they were before it (nodes it attached are detached again),
        and the exception propagates. `also` names nodes outside the tree the block may
        change or attach (a timeline's own nodes): they and their subtrees are restored
        the same way. What enters a held tree joins the transaction as of the moment before
        it enters: a node `Node.add` links under a node the transaction holds, and that is
        not itself held, is saved first with its subtree, so a failure gives it back that
        state (detached, its own clips and their fields); `enroll` takes in a detached tree
        the block writes on. Not re-entrant. If restoring itself fails, the scene is
        unusable: `to_wire()` raises, naming that failure. Costs nothing unless used (an
        `add` outside it makes one check); on entry it copies each node's state once.
        `last`: the block's is the last use of the scene (a process that ends with it), so nothing is saved, and
        nothing put back: the scene is unusable after it."""
        if self._compiling:
            raise RuntimeError("Scene.compiling() is not re-entrant")
        if self._broken:
            raise RuntimeError(f"the scene is unusable: {self._broken}")
        self._compiling = True
        if last:
            self._saved = ()  # `enroll` has nowhere to save to
            try:
                yield self
            finally:
                self._compiling, self._saved = False, None
                self._broken = "its last wire was asked for (`compiling(last=True)`)"
            return
        saved = join = None
        try:
            saved = self._save(also)
            self._saved = saved

            def joining(parent, child):
                if id(parent) in saved[4] and id(child) not in saved[4]:
                    self._walk([child], saved)
                    saved[3].append(child)

            N._JOINS.append(joining)
            join = joining  # registered
            try:
                yield self
            except BaseException as failure:
                try:
                    self._restore(saved)
                except Exception as e:  # noqa: BLE001 - recorded, then the original propagates
                    self._broken = (f"restoring it after {type(failure).__name__} in compiling() failed: "
                                    f"{type(e).__name__}: {e}")
                raise
        finally:
            self._compiling = False
            self._saved = None  # nothing of the transaction outlives the block, even a
            if saved is not None:  # reference a retained traceback of an enroll() still holds
                for part in saved[1:]:
                    part.clear()
            if join is not None:
                N._JOINS.remove(join)

    def enroll(self, *nodes: N.Node) -> None:
        """Takes `nodes` and their subtrees into the transaction in progress
        (`compiling()`), as if `compiling(also=...)` had named them at its entry: their
        state as it is at this call (each node's attributes, its clip list, and every clip's
        fields, the clips keeping their identity) is what an exception leaving the block
        restores, and a node later attached under one of them is detached again. On a normal
        exit nothing is restored, and nothing of the transaction is kept.

        The transaction cannot know a change made before this call: enroll a node before the
        block's first write to it. A node the transaction already holds (in the scene's tree,
        named by `also`, joined through `Node.add`, or enrolled before, itself or through an
        ancestor) is left as it is, after one lookup, so its saved state stays its first;
        enrolling at every write is cheap. A held node linked under an enrolled one during
        the block keeps its own saved place, and the enrolled one's saved children omit it.
        Refused, with none of `nodes` saved: RuntimeError outside `compiling()`; TypeError
        for anything but a Node; ValueError for a node under a held parent that is not held
        itself, which only a link the core did not see makes (`Node.add` joins such a node;
        a snapshot taken now would undo its detach on restore). A snapshot that fails saves
        nothing of the call either."""
        saved = self._saved
        if saved is None:
            raise RuntimeError("Scene.enroll() takes nodes into the transaction of compiling(), and none is in "
                               "progress")
        if not saved:  # `compiling(last=True)`
            return
        held = saved[4]
        late = []
        for n in nodes:
            if not isinstance(n, N.Node):
                raise TypeError(f"Scene.enroll() takes nodes, not {type(n).__name__}")
            if id(n) in held:
                continue
            if n.parent is not None and id(n.parent) in held:
                raise ValueError(f"{type(n).__name__} {n.key!r} is under a node the transaction holds without being "
                                 "held itself: it was linked there by a write the core did not see (Node.add joins "
                                 "such a node), and a snapshot now would undo its detach on restore; link it with "
                                 "Node.add, or enroll it before linking it")
            late.append(n)
        if late:
            self._walk(late, saved)  # staged: nothing is merged unless the whole call is saved
            saved[3].extend(late)

    @staticmethod
    def _copied(v):
        """A container or array copied, nested ones inside tuples included (Surface.mesh)."""
        if isinstance(v, np.ndarray) and not v.flags.writeable:  # shared, and nobody writes to it
            return v
        if isinstance(v, (list, set, dict, np.ndarray)):
            return v.copy()
        if isinstance(v, tuple) and any(isinstance(x, (list, set, dict, np.ndarray, tuple)) for x in v):
            return tuple(Scene._copied(x) for x in v)
        return v

    def _save(self, also=()):
        """The transaction's saved state: (scene, nodes, fields, roots, held). `nodes` and
        `fields` are (object, its attributes) pairs, `roots` the trees walked beside the
        scene's (`also`, then each enrolled node), `held` every node and record saved, by id,
        to its saved attributes, so that `enroll` saves each once."""
        also = list(also)
        scene = {}
        for name in self._RESTORED:
            v = getattr(self, name)
            scene[name] = v.copy() if isinstance(v, (list, set, dict)) else v
        saved = (scene, [], [], list(also), {})
        # The scene's intervals, constraints and cues, and every clip, keep their identity
        # (clips and constraints name intervals by it) and get their fields back.
        self._merge(self._record([x for name in ("_intervals", "_constraints", "_cues") for x in getattr(self, name)],
                                 saved), saved)
        self._walk([self.root, *also], saved)
        return saved

    def _walk(self, roots, saved) -> None:
        """Saves each node under `roots` that is not yet held, and its clips' fields: staged
        first, and merged into `saved` only when every snapshot is made. A held node found
        under a new one other than where it was saved (linked there during the block) keeps
        its own saved place, and the new one's saved children omit it, so that a restore
        leaves the two agreeing."""
        nodes, held = saved[1], saved[4]
        staged: dict[int, tuple] = {}
        omitted: dict[int, set] = {}  # by the new node's id: held children saved elsewhere
        records = []
        stack = [(n, None) for n in roots]
        while stack:
            n, via = stack.pop()
            if not isinstance(n, N.Node):
                raise TypeError(f"compiling(also=...) takes nodes, not {type(n).__name__}")
            if id(n) in held or id(n) in staged:
                state = held[id(n)] if id(n) in held else staged[id(n)][1]
                if via is not None and state.get("parent") is not via:
                    omitted.setdefault(id(via), set()).add(id(n))
                continue
            state = dict(vars(n))
            for k, v in state.items():
                state[k] = self._copied(v)
            staged[id(n)] = (n, state)
            records.extend(n._clips)
            stack.extend((c, n) for c in n.children)
        for key, gone in omitted.items():  # one pass per new node, however many it omits
            kept = staged[key][1]
            kept["children"] = [c for c in kept["children"] if id(c) not in gone]
        fields = self._record(records, saved)
        for key, pair in staged.items():
            held[key] = pair[1]
            nodes.append(pair)
        self._merge(fields, saved)

    def _record(self, records, saved) -> list:
        """The fields of each record not yet held, staged."""
        held = saved[4]
        out, seen = [], set()
        for x in records:
            if id(x) in held or id(x) in seen:
                continue
            seen.add(id(x))
            state = dict(vars(x))
            for k, v in state.items():
                state[k] = self._copied(v)
            out.append((x, state))
        return out

    @staticmethod
    def _merge(fields, saved) -> None:
        for x, state in fields:
            saved[4][id(x)] = state
            saved[2].append((x, state))

    def _restore(self, saved) -> None:
        scene, nodes, fields, also, _ = saved
        before = {id(n) for n, _ in nodes}
        stack, walked = [self.root, *also], set()
        while stack:  # nodes the block attached go back to having no parent
            n = stack.pop()
            if id(n) in walked:
                continue
            walked.add(id(n))
            stack.extend(n.children)
            if id(n) not in before and n.parent is not None and id(n.parent) in before:
                n.parent = None
        for n, state in nodes:
            now = n.parent  # a parent the restore does not reach lets go of a node it puts elsewhere
            if now is not None and now is not state.get("parent") and id(now) not in before:
                now.children[:] = [c for c in now.children if c is not n]
            d = vars(n)
            d.clear()
            d.update(state)
        for x, state in fields:
            d = vars(x)
            d.clear()
            d.update(state)
        for name, v in scene.items():
            setattr(self, name, v)

    # -- output ------------------------------------------------------------------
    def to_wire(self, *, at=None) -> bytes:
        """The wire container for `pld-ir`. `at`: seconds (a `Fraction`), for the wire of the frame on
        screen then and no other (`core/reach.py`)."""
        if self._broken:
            raise RuntimeError(f"the scene is unusable: {self._broken}")
        made = _Emitter(self, at)
        wire = made.emit()
        if made.reads_blobs and made._fonts != made.fonts:  # its nodes named files by their places among those of the fonts, too
            wire = _Emitter(self, at, fonts=made._fonts).emit()
        return wire

    def intervals(self) -> tuple[T.Interval, ...]:
        """The scene's intervals in wire order: element i is interval i of the timing table
        `to_wire` writes. A snapshot of the table as it stands, not a view of later writes."""
        return tuple(self._intervals)

    def constraints(self) -> tuple[T.Constraint, ...]:
        """The scene's constraints in wire order, a snapshot as `intervals` is."""
        return tuple(self._constraints)

    def release(self, kept: int) -> None:
        """Takes back the constraints that came after the first `kept`."""
        del self._constraints[kept:]

    def timing_fork(self, *, omit=()) -> Scene:
        """A timing table for a trial solve. It can add intervals, constraints
        and cues without changing this scene, and omit selected constraints.
        Existing intervals and points keep their identities and are shared."""
        t = Scene(self._frame_rate, _register=False)
        t.timeline = self.timeline
        t._intervals, t._grouped, t._cues = self._intervals.copy(), self._grouped.copy(), self._cues.copy()
        skip = set(omit)
        t._constraints = [x for x in self._constraints if x not in skip]
        return t

    def timing_state(self) -> tuple:
        """All that decides a solve of `timing_wire`, to tell one state of the table from another: equal, the solves
        are. Last the intervals and the constraints, in wire order, each with its id first."""
        return (id(self.timeline), self.frame, [(id(c), c.time) for c in self._cues],
                [(id(v), v.min, v.preferred, v.max, v.weight, v.group, v.node is None, [id(c) for c in v.children])
                 for v in self._intervals],
                [(id(c), c.lo, c.hi, c.a.kind, id(c.a.target), c.b.kind, id(c.b.target)) for c in self._constraints])

    def timing_wire(self) -> bytes:
        """A wire container of this scene's timing alone: its frame rate, and the timing table
        (root, intervals, groups, constraints, weights) and cues `to_wire` writes, in a scene
        of no nodes. `to_wire`'s own code writes it, over this scene's own timing state, so
        the table is the one `to_wire` writes (an interval names no node). Readable while the
        scene is compiling, where the whole wire may not be (what its nodes read is attached
        last); it reads the scene and changes nothing."""
        if self._broken:
            raise RuntimeError(f"the scene is unusable: {self._broken}")
        named = next((iv for iv in self._intervals if iv.node is not None), None)
        if named is not None:  # the carrier has no nodes, so it would write that index as none
            where = f" at {named.site[0]}:{named.site[1]}" if named.site and named.site[1] > 0 else ""
            raise RuntimeError(f"timing_wire: the interval {named.label or '(unlabelled)'}{where} names a node, which "
                               "the timing wire cannot carry (it has no nodes): its table would differ from to_wire's")
        t = Scene(self._frame_rate)  # a carrier, dropped on return (and with it from `scenes`)
        t.timeline, t._intervals, t._grouped = self.timeline, self._intervals, self._grouped
        t._constraints, t._cues = self._constraints, self._cues
        return _Emitter(t).emit()

    def write_wire(self, path) -> None:
        data = self.to_wire()
        tmp = f"{path}.tmp.{os.getpid()}"
        with open(tmp, "wb") as f:
            f.write(data)
        os.replace(tmp, path)


def _picks(node: N.Node | None, choice: int | None) -> int:
    """How the package names the drawing of `node` that its `choice` shows: not at all where it has one alone."""
    several = getattr(node, "drawings", ()) or getattr(node, "switched", False) or isinstance(node, (N.Glyph, N.PathSwitch))
    return int(choice) if several and choice is not None else _NONE


def _site_path(file: str) -> str:
    """A site's file, or the script Python started on, as the package names it: from its root,
    so the same from every working directory and naming no directory above the root (#287).

    The root is the nearest directory above the file's real path that is a repository's: one
    holding `.git` (a checkout's directory or a worktree's file, the runner's project root and
    where C6's project walk stops), or the tree this SDK runs from, which a copy without git
    (`tools/on`'s synced checkouts) still is. A file given by its real path gets the name a build
    started at its root always wrote, as `examples/<scene>/scene.py`; a link inside the root,
    which that name kept, is now named as its target. Being the nearest, a nested checkout's or a
    submodule's file is named from its own root, and a file under no repository but below a
    directory kept in git (a home, say) from that directory. A file under no root is its name
    alone. Names below the root are spelled as their directories list them; where a directory
    can be searched but not listed, as given.

    A relative name is the working directory's, read as the system reads it (a link followed
    before a `..` after it). A name that is no regular file (a directory is none), or a relative
    one when there is no working directory to read, is its last non-empty component exactly as
    given, or the empty string when it has none: a label with no separator (`<string>`,
    call_site's `<unknown>`, `-c`, one a test gives a site) is kept, and no directory, the
    working directory's included, is written. What a name resolves to is kept for the life of
    the process: a link retargeted, or a file made, after its first use is still read as then."""
    here = "" if os.path.isabs(file) else _working_directory()
    if not file or here is None:
        return _last(file)
    return _site_of(os.path.join(here, file)) or _last(file)


def _last(name: str) -> str:
    return next((part for part in reversed(name.split(os.sep)) if part), "")


def _working_directory() -> str | None:
    try:
        return os.getcwd()
    except OSError:
        return None


# The repository this SDK runs from, found as `palladion.ir` finds the schema's version.
_TREE = FsPath(__file__).resolve().parents[3]


@functools.cache
def _site_of(file: str) -> str | None:
    """The name of the regular file (links followed) at the absolute path `file`; None when
    there is none there, a directory being none."""
    if not os.path.isfile(file):
        return None
    # The real path, so a link names its target, and the root found on that path itself, so the
    # two are resolved alike; the names below the root as their directories hold them, so another
    # case (or normalisation) of a name on a file system that folds it names the file one way.
    path = FsPath(os.path.realpath(file))
    root = next((d for d in path.parents if _is_root(d)), path.parent)
    names, d = [], root
    for name in path.relative_to(root).parts:
        names.append(_as_held(d, name))
        d /= name
    return "/".join(names)


def _is_root(d: FsPath) -> bool:
    try:
        return (d / ".git").exists() or os.path.samefile(d, _TREE)
    except OSError:
        return False


def _as_held(directory: FsPath, name: str) -> str:
    """`name` as `directory` lists it: itself; else the entry that is the same file, one equal
    to it under case folding and normalisation first (another hard link of it is the same file
    too); else, as when the directory cannot be listed, `name`."""
    try:
        entries = os.listdir(directory)
        if name in entries:
            return name
        st = os.lstat(directory / name)
    except OSError:
        return name
    folded = _folded(name)
    alike = [e for e in entries if _folded(e) == folded]
    return next((e for e in alike + entries if _same(directory / e, st)), name)


def _folded(name: str) -> str:
    return unicodedata.normalize("NFC", name).casefold()


def _same(path: FsPath, st: os.stat_result) -> bool:
    try:
        return os.path.samestat(os.lstat(path), st)
    except OSError:
        return False


def _script_name() -> str:
    """BuildInfo's script. While `sys.argv[0]` is, as a string, the script as typed (`_typed`),
    the scene script Python was started on (`scene_script`), so a later change of directory
    changes nothing. Any other `sys.argv[0]` (a name a caller set: a driver handing over to
    another script, a label that only ends the started file's path, another spelling), a process
    started on no scene script, or an interpreter without `sys.orig_argv`, is named by the same
    rule from `sys.argv[0]`."""
    argv0 = sys.argv[0] if sys.argv else ""
    if not argv0:
        return ""
    started = scene_script()
    if started is not None and argv0 == _typed(sys.modules["__main__"].__file__):
        return _site_path(str(started))
    return _site_path(argv0)


def _typed(main_file: str) -> str | None:
    """The first argument Python was started with that names `main_file` as a string: equal to
    it, or its tail after a separator (CPython writes `__main__.__file__` as the startup directory
    joined to the name typed)."""
    return next((a for a in getattr(sys, "orig_argv", [])[1:] if a == main_file or main_file.endswith(os.sep + a)),
                None)


def _stands_in(lamp: N.Light) -> N.Node | None:
    """The Space that a lamp stands in, one that the scene adds too, or None for the scene itself."""
    return vars(lamp).get("_stands_on") or lighting.room_of(lamp)


def layout_wire(slots: list[N.Node]) -> tuple[bytes, tuple[int, ...]]:
    """Serialize one projected layout tree for measurement, not publication.

    The inputs are detached nodes. A measurement can happen inside a scene
    check; re-entering authoring checks here would check the wrong scene.
    Return wire indices in slot order, including any gaps due to leaf geometry.
    """
    scene = Scene(fps=30, _register=False)
    scene.root.site = slots[0].site
    scene.timeline = scene.beat(T.Flicks(scene.frame), site=scene.root.site)
    scene.root.children.append(slots[0])
    emitter = _Emitter(scene)
    emitter.gathers = False  # one tree is measured, and nothing beside it
    wire = emitter._emit()
    return wire, tuple(emitter.node_index[id(n)] for n in slots)


# Checks every wire passes, in two stages (`_Emitter.emit`, which `to_wire` and
# `timing_wire` reach). The SDK registers its own (C3 V3: `mobject.constant_points`).
# - `WIRE_CHECKS`: `check(scene)` before anything is written, refusing by raising. It may
#   return a function, called once the wire is written or not, which only disarms what the
#   check armed: it refuses nothing.
# - `WRITTEN_CHECKS`: `check(scene, wire, node_index)` once the wire's bytes are written and
#   before they are returned, with the index each node has in the wire (by `id(node)`),
#   refusing by raising: what it checks is the bytes themselves.
WIRE_CHECKS: list = []
WRITTEN_CHECKS: list = []


def _enlarged(n: N.Node) -> float:
    """How many times as large as by its own numbers `n` stands in the scene, along the three axes in the mean, by the sizes that it
    and what it hangs from are made with; one that follows a value, or is 0, counts as 1."""
    by = 1.0
    while n is not None:
        size = n.base("scale")
        if not any(isinstance(s, Expr) for s in size) and (all_ := abs(float(np.prod(size)))) > 0:
            by *= all_ ** (1 / 3)
        n = n.parent
    return by


class _Emitter:
    gathers = True  # writes the trackers that are worked out at a frame's opening in one group (`_emit`)

    def __init__(self, scene: Scene, at=None, fonts=()):
        self.s, self.at = scene, at
        self.only = None  # what the frame `at` needs (`core/reach.py`), where the wire is that frame's alone
        self.b = builder(1 << 20)
        self.b.ForceDefaults(True)
        # The compiled writer's own way with a property of numbers, None for any other: what `property` does
        # with one, its sharing included.
        self._constant = getattr(self.b, "ConstantProperty", None)
        self.graph = Graph()
        self.resources: list[bytes] = []
        self._images: dict[int, int] = {}
        self._pictures: dict[tuple[int, bool], tuple[int, tuple | None]] = {}
        self._resource_index: dict[bytes, int] = {}
        self._mesh_index: dict[tuple, int] = {}
        self._strings: dict[str, int] = {}
        self._fonts: set[bytes] = set()  # the digests of the font files the styles name
        self.fonts, self.reads_blobs = frozenset(fonts), False  # what they are taken to be, and whether a node named a blob by that
        self._footage: dict[bytes, tuple[int, str]] = {}  # the videos' files its Footages name, with their sizes, and what each is
        self._files: dict[str, File] = {}  # the pictures' files that its ImagePaints name, by their digests in hex
        # Equal tables are written once and shared (a buffer may be a DAG): most
        # nodes repeat the same constants, provenance lines and property lists.
        self._shared: dict[tuple, int] = {}
        self._site_names: dict[str, str] = {}  # a site's file -> its name, for this build
        self.nodes: list[N.Node] = []
        self.node_index: dict[int, int] = {}
        self.together: set[int] = set()  # those trackers: their group in the wire says it for them
        self._bodies: dict[tuple, dict] = {}  # what the surfaces of one skin bound together (`body_of`)
        self.interval_index = {id(iv): i for i, iv in enumerate(scene._intervals)}
        self.cue_index = {id(c): i for i, c in enumerate(scene._cues)}

    def sky(self, n: N.Node) -> N.Light | None:
        """The light whose picture stands behind `n`."""
        skies = [x for x in self.nodes if isinstance(x, N.Light) and x.picture is not None and not x.unseen]
        return next((x for x in skies if lighting.room_of(x) is lighting.room_of(n)), None) if skies else None

    def _own_camera(self) -> N.Camera | None:
        """The scene's camera, where the package must name it: one that stands in a Space comes before it."""
        cameras = [x for x in self.nodes if isinstance(x, N.Camera)]
        own = next((x for x in cameras if lighting.room_of(x) is None), None)
        return own if own is not None and own is not cameras[0] else None

    @functools.cached_property
    def marked(self) -> bool:
        """Whether anything is painted onto surfaces, which then say whether they are closed though both their sides are drawn."""
        return any(isinstance(n, N.SurfaceMark) for n in self.nodes)

    # -- helpers -------------------------------------------------------------------
    def string(self, s: str) -> int:
        off = self._strings.get(s)
        if off is None:
            off = self._strings[s] = self.b.CreateString(s)
        return off

    def resource(self, data: bytes) -> int:
        i = self._resource_index.get(data)
        if i is None:
            i = self._resource_index[data] = len(self.resources)
            self.resources.append(data)
        return i

    def provenance(self, site) -> int:
        # Shared by the name and line written: one file under two spellings is one table, and two
        # files written alike at one line (two repositories' `helper.py`, say) share one, as meant.
        file = self._site_names.get(site[0])
        if file is None:
            file = self._site_names[site[0]] = _site_path(site[0])
        key = ("prov", file, site[1])
        off = self._shared.get(key)
        if off is not None:
            return off
        b = self.b
        f = self.string(file)
        fb.ProvenanceStart(b)
        fb.ProvenanceAddFile(b, f)
        fb.ProvenanceAddLine(b, site[1])
        off = self._shared[key] = fb.ProvenanceEnd(b)
        return off

    def expr_index(self, e: Expr) -> int:
        return self.graph.index(e)

    def value(self, v) -> tuple[int, int]:
        """A Value union: (type, offset)."""
        b = self.b
        if isinstance(v, N.FromCurrent):
            fb.FromCurrentStart(b)
            return fb.Value.FromCurrent, fb.FromCurrentEnd(b)
        if all(isinstance(x, float) for x in v):
            vec = b.CreateNumpyVector(np.asarray(v, dtype=np.float64))
            fb.ConstantStart(b)
            fb.ConstantAddValues(b, vec)
            return fb.Value.Constant, fb.ConstantEnd(b)
        return fb.Value.ExprRef, self.expr_ref(tuple(lift(x) for x in v))

    def expr_ref(self, exprs) -> int:
        return self.graph.write_ref(self.b, exprs)

    @staticmethod
    def _flat_resource(start, fields, end) -> bytes:
        rb = builder(1024 + sum(a.nbytes for _, a in fields if isinstance(a, np.ndarray)))
        rb.ForceDefaults(True)
        offs = [(add, rb.CreateNumpyVector(a) if isinstance(a, np.ndarray) else a) for add, a in fields]
        start(rb)
        for add, off in offs:
            add(rb, off(rb) if callable(off) else off)  # a struct is written where it is
        rb.Finish(end(rb))
        return bytes(rb.Output())

    # -- node kinds --------------------------------------------------------------
    def source(self, n: N.Node) -> tuple[int, int] | None:
        """A path's outline as a PathSource, (type, offset); None for a node whose geometry is not its own points."""
        b = self.b
        # A timeline can settle a Path to ExprPath's tuple of coordinates
        # once clips are known. Keep the node (its key, reads and tracks).
        points = getattr(n, "points_in_numbers", None)  # of an ExprPath whose points all came to numbers
        if points is not None or isinstance(n, N.Path) and not isinstance(n.points, tuple):
            fields = [(fb.PathDataAddVerbs, n.verbs), (fb.PathDataAddPoints, n.points if points is None else points)]
            if getattr(n, "widths", None) is not None:
                if 2 * len(n.widths) != len(n.points):
                    raise SceneInvalid(f"{_named(n)} has {len(n.widths)} widths for {len(n.points) // 2} points", n.site)
                fields.append((fb.PathDataAddWidths, n.widths))
            r = self.resource(self._flat_resource(fb.PathDataStart, fields, fb.PathDataEnd))
            fb.PathResourceStart(b)
            fb.PathResourceAddData(b, fb.CreateResourceRef(b, r))
            return fb.PathSource.PathResource, fb.PathResourceEnd(b)
        if isinstance(n, (N.Path, N.ExprPath)):
            data = self._flat_resource(fb.PathVerbsStart, [(fb.PathVerbsAddVerbs, n.verbs), *self.widths_of(n)], fb.PathVerbsEnd)
            r = self.resource(data)
            points = self.expr_ref(n.points)
            fb.ExprPathStart(b)
            fb.ExprPathAddVerbs(b, fb.CreateResourceRef(b, r))
            fb.ExprPathAddPoints(b, points)
            return fb.PathSource.ExprPath, fb.ExprPathEnd(b)
        if isinstance(n, N.ParametricCurve):
            idx = [self.expr_index(e) for e in n.components]
            if n.cuts:
                fb.ParametricCurveStartCutsVector(b, len(n.cuts))
                for t in reversed(n.cuts):
                    b.PrependFloat64(t)
                cuts = b.EndVector()
            fb.ParametricCurveStart(b)
            fb.ParametricCurveAddX(b, idx[0])
            fb.ParametricCurveAddY(b, idx[1])
            fb.ParametricCurveAddZ(b, idx[2] if len(idx) == 3 else Graph.NONE)
            fb.ParametricCurveAddTMin(b, n.t_range[0])
            fb.ParametricCurveAddTMax(b, n.t_range[1])
            if n.cuts:
                fb.ParametricCurveAddCuts(b, cuts)
            return fb.PathSource.ParametricCurve, fb.ParametricCurveEnd(b)
        if isinstance(n, N.SampledCurve):
            r = self.resource(sampled_function_bytes(n.x_range[0], n.x_range[1], n.values))
            fb.SampledCurveStart(b)
            fb.SampledCurveAddData(b, fb.CreateResourceRef(b, r))
            return fb.PathSource.SampledCurve, fb.SampledCurveEnd(b)
        if isinstance(n, N.LinearPath):
            verbs = [(fb.PathVerbsAddVerbs, n.verbs)]
            if n.pieces is not None:
                verbs.append((fb.PathVerbsAddPieces, n.pieces))
            verbs += self.widths_of(n)
            r = self.resource(self._flat_resource(fb.PathVerbsStart, verbs, fb.PathVerbsEnd))
            terms = self.linear_terms(n.terms, fb.LinearPathStartTermsVector)
            fb.LinearPathStart(b)
            fb.LinearPathAddVerbs(b, fb.CreateResourceRef(b, r))
            fb.LinearPathAddTerms(b, terms)
            return fb.PathSource.LinearPath, fb.LinearPathEnd(b)
        if isinstance(n, N.MappedPath):
            r = self.resource(self._flat_resource(fb.PathVerbsStart, [(fb.PathVerbsAddVerbs, n.verbs)], fb.PathVerbsEnd))
            data = self.resource(self._flat_resource(
                fb.LinearDataStart, [(fb.LinearDataAddRows, n.data.shape[0]), (fb.LinearDataAddColumns, n.data.shape[1]),
                                     (fb.LinearDataAddNarrow if n.data.dtype == np.float32 else fb.LinearDataAddWide,
                                      n.data.T.reshape(-1))], fb.LinearDataEnd))
            ref = self.expr_ref(n.map)
            keep = None if n.keep is None else self.expr_ref((n.keep,))
            fb.MappedPathStart(b)
            fb.MappedPathAddVerbs(b, fb.CreateResourceRef(b, r))
            fb.MappedPathAddData(b, fb.CreateResourceRef(b, data))
            fb.MappedPathAddMap(b, ref)
            if keep is not None:
                fb.MappedPathAddKeep(b, keep)
            return fb.PathSource.MappedPath, fb.MappedPathEnd(b)
        if isinstance(n, N.PathSwitch):
            return self.path_switch([self.alternate(*self.source(a)) for a in n.alternates] + self.captured(n))
        return None

    def alternate(self, kind: int, source: int, look: int | None = None) -> int:
        b = self.b
        fb.PathAlternateStart(b)
        fb.PathAlternateAddSourceType(b, kind)
        fb.PathAlternateAddSource(b, source)
        if look is not None:
            fb.PathAlternateAddLook(b, look)
        return fb.PathAlternateEnd(b)

    def path_switch(self, alternates: list[int]) -> tuple[int, int]:
        b = self.b
        alternates = self.vector(fb.PathSwitchStartAlternatesVector, alternates)
        fb.PathSwitchStart(b)
        fb.PathSwitchAddAlternates(b, alternates)
        return fb.PathSource.PathSwitch, fb.PathSwitchEnd(b)

    def switched(self, n: N.Node, source: tuple[int, int]) -> tuple[int, int]:
        """A path that also draws outlines captured in the build (`nodes.draw`): its own is choice 1."""
        if isinstance(n, N.PathSwitch):
            return source
        return self.path_switch([self.alternate(*source), *self.captured(n)])

    def captured(self, n: N.Node) -> list[int]:
        """The alternates a node draws from outlines the build captures and pairs (package.fbs OutlineCapture)."""
        b, out = self.b, []
        for d in n.drawings:
            what = f"{_named(n)}'s change of shape"
            if id(d.during) not in self.interval_index:
                which = "no interval" if d.during is None else "an interval of another scene"
                raise SceneInvalid(f"{what} runs during {which}", n.site)
            ends = []
            for role, end in (("source", d.source), ("target", d.target)):
                if end.node is not None and id(end.node) not in self.node_index:
                    raise SceneInvalid(self._absent(f"{what}'s {role}", end.node), n.site)
                move = self.expr_ref([lift(x) for x in end.move]) if end.move else None
                fb.OutlineEndStart(b)
                fb.OutlineEndAddNode(b, _NONE if end.node is None else self.node_index[id(end.node)])
                fb.OutlineEndAddChoice(b, _picks(end.node, end.choice))
                fb.OutlineEndAddAtEnd(b, end.at_end)
                fb.OutlineEndAddPoint(b, end.point)
                if move is not None:
                    fb.OutlineEndAddMove(b, move)
                ends.append(fb.OutlineEndEnd(b))
            fb.OutlineCaptureStart(b)
            fb.OutlineCaptureAddSource(b, ends[0])
            fb.OutlineCaptureAddTarget(b, ends[1])
            fb.OutlineCaptureAddInterval(b, self.interval_index[id(d.during)])
            fb.OutlineCaptureAddRule(b, d.rule)
            fb.OutlineCaptureAddTurned(b, d.turned)
            if d.place is not None:
                fb.OutlineCaptureAddPlace(b, self.node_index[id(d.place)])
            captured = fb.OutlineCaptureEnd(b)
            u0, v0, u1, v1 = map(lift, d.mix)
            zero = lift(0.0)
            values = [x for c in ((u0, u1, v0, v1) if d.turned else (u0, u1)) for x in (c, zero, zero, c)]
            ref = self.expr_ref(values)
            fb.LinearTermStart(b)
            fb.LinearTermAddValues(b, ref)
            terms = self.vector(fb.LinearPathStartTermsVector, [fb.LinearTermEnd(b)])
            fb.LinearPathStart(b)
            fb.LinearPathAddTerms(b, terms)
            fb.LinearPathAddCaptured(b, captured)
            path = fb.LinearPathEnd(b)
            look = None
            if d.look is not None:
                fb.PathLookStart(b)
                for add, v in zip((fb.PathLookAddFillRule, fb.PathLookAddJoin, fb.PathLookAddCap,
                                   fb.PathLookAddMiterLimit), d.look, strict=True):
                    add(b, v)
                look = fb.PathLookEnd(b)
            out.append(self.alternate(fb.PathSource.LinearPath, path, look))
        return out

    @staticmethod
    def widths_of(n: N.Node) -> list:
        """The widths of a stroke along an outline whose points move, as a field of its verbs' resource."""
        widths = getattr(n, "widths", None)
        if widths is None:
            return []
        points = N._points_used(n.verbs)
        if len(widths) != points:
            raise SceneInvalid(f"{_named(n)} has {len(widths)} widths for {points} points", n.site)
        return [(fb.PathVerbsAddWidths, widths)]

    def linear_terms(self, terms, start) -> int:
        """The terms of a sum, as the vector that `start` begins."""
        b, out = self.b, []
        for matrix, values in terms:
            entries = fb.LinearDataAddNarrow if matrix.dtype == np.float32 else fb.LinearDataAddWide
            data = self.resource(self._flat_resource(
                fb.LinearDataStart, [(fb.LinearDataAddRows, matrix.shape[0]), (fb.LinearDataAddColumns, matrix.shape[1]),
                                     (entries, matrix.T.reshape(-1))], fb.LinearDataEnd))
            ref = self.expr_ref(values)
            fb.LinearTermStart(b)
            fb.LinearTermAddData(b, fb.CreateResourceRef(b, data))
            fb.LinearTermAddValues(b, ref)
            out.append(fb.LinearTermEnd(b))
        return self.vector(start, out)

    def kind(self, n: N.Node) -> tuple[int, int]:
        b = self.b
        # A locked external equation has its ink already. Only the
        # payload changes: tracks, reads and identity stay on this node.
        equation = n.parent if isinstance(n, N.Glyph) else n
        if isinstance(equation, N.Equation) and (page := vars(equation).get("_tex_page")) is not None:
            n = page.path(equation, n)
        if n is None or isinstance(n, N._Path2D) and n.bare:
            fb.GroupStart(b)
            return fb.NodeKind.Group, fb.GroupEnd(b)
        if (source := self.source(n)) is not None:
            if n.drawings or n.switched:
                source = self.switched(n, source)
            return self.path2d(*source, n)
        if isinstance(n, N.StepTrail):
            track, keep = self.trail(n)
            fb.StepTrailStart(b)
            fb.StepTrailAddTrack(b, track)
            fb.StepTrailAddKeep(b, keep)
            return self.path2d(fb.PathSource.StepTrail, fb.StepTrailEnd(b), n)
        if isinstance(n, N.LatticeLines):  # C3 V7: constants only
            fb.LatticeLinesStartRatiosVector(b, len(n.ratios))
            for r in reversed(n.ratios):
                b.PrependUint32(r)
            ratios = b.EndVector()
            fb.LatticeLinesStart(b)
            fb.LatticeLinesAddOrigin(b, fb.CreateVec2(b, *n.origin))
            fb.LatticeLinesAddStep(b, fb.CreateVec2(b, *n.step))
            fb.LatticeLinesAddXFirst(b, n.first[0])
            fb.LatticeLinesAddXLast(b, n.last[0])
            fb.LatticeLinesAddYFirst(b, n.first[1])
            fb.LatticeLinesAddYLast(b, n.last[1])
            fb.LatticeLinesAddDomainMin(b, fb.CreateVec2(b, *n.domain_min))
            fb.LatticeLinesAddDomainMax(b, fb.CreateVec2(b, *n.domain_max))
            fb.LatticeLinesAddFollowsView(b, n.follows_view)
            fb.LatticeLinesAddPart(b, n.part)
            fb.LatticeLinesAddRatios(b, ratios)
            return self.path2d(fb.PathSource.LatticeLines, fb.LatticeLinesEnd(b), n)
        if isinstance(n, (N.Text, N.Equation)):
            src = self.string(n.source)
            style = self.style(n.style)
            if isinstance(n, N.Text):
                fb.TextStart(b)
                fb.TextAddSource(b, src)
                fb.TextAddStyle(b, style)
                return fb.NodeKind.Text, fb.TextEnd(b)
            # A math equation writes no paragraph field: its bytes are what they were before them.
            paragraph = n.mode != fb.EquationMode.Math
            env = self.string(n.environment) if paragraph and n.environment else None
            markers = (b.CreateNumpyVector(np.asarray(n.markers, dtype=np.uint32))
                       if paragraph and n.markers else None)
            fb.EquationStart(b)
            fb.EquationAddSource(b, src)
            fb.EquationAddStyle(b, style)
            fb.EquationAddEngine(b, n.engine)
            if paragraph:
                fb.EquationAddMode(b, n.mode)
                if env is not None:
                    fb.EquationAddEnvironment(b, env)
                if markers is not None:
                    fb.EquationAddMarkers(b, markers)
            return fb.NodeKind.Equation, fb.EquationEnd(b)
        if isinstance(n, N._Container):
            # Every member the container holds; one left None (an optional member unset,
            # a grid's unset alignment) is not written.
            members = {name: getattr(n, name) for name in N.LAYOUT_TABLES[n.TABLE]}
            return n.KIND, self.layout_table(n.TABLE, members)
        if isinstance(n, N.Surface):
            first, turned = self.body_of(n) if n.skin is not None else (None, False)
            if n.bent is not None:
                if id(n.bent.rig) not in self.node_index:
                    raise SceneInvalid(self._absent("the rig of a surface", n.bent.rig), n.site)
                st, src = rigs.source(self, n)
            elif n.shape is not None:
                st, src = shapes.write(self, n)
            elif n.mesh is None:
                idx = [self.expr_index(e) for e in n.components[:3]]
                patches = lighting.coarsest_patches(n) if n.by_picture else None
                fb.ParametricSurfaceStart(b)
                for add, v in zip((fb.ParametricSurfaceAddX, fb.ParametricSurfaceAddY, fb.ParametricSurfaceAddZ), idx):
                    add(b, v)
                fb.ParametricSurfaceAddUMin(b, n.u_range[0])
                fb.ParametricSurfaceAddUMax(b, n.u_range[1])
                fb.ParametricSurfaceAddVMin(b, n.v_range[0])
                fb.ParametricSurfaceAddVMax(b, n.v_range[1])
                fb.ParametricSurfaceAddUSamples(b, n.samples[0])
                fb.ParametricSurfaceAddVSamples(b, n.samples[1])
                if patches is not None:
                    fb.ParametricSurfaceAddUPatches(b, patches[0])
                    fb.ParametricSurfaceAddVPatches(b, patches[1])
                    fb.ParametricSurfaceAddWideCells(b, n.by_picture == "fast")
                st, src = fb.SurfaceSource.ParametricSurface, fb.ParametricSurfaceEnd(b)
            else:
                # What images and a shader lie by, where there are some: the same mesh without any keeps its bytes.
                sets = [m.uv_set for m in n.maps if m.kind in N.LEANING] or [0] * (n.stored("anisotropy") is not None or bool(n.clips("anisotropy")))  # its tangents are of the first's
                laid = n.maps or sets or n.shader is not None
                skin = (n.uvs, n.uvs2, n.tangents if sets or n.shader is not None else None) if laid else (None, None, None)
                skin += (n.values if n.shader is not None or n.color_by is not None and n.color_by.value == "vertex" else None,
                         None if n.colors is None else n.colors.astype(np.float32))
                made = bool(sets and n.tangents is None and (n.uvs, n.uvs2)[sets[0]] is not None)
                # of arrays that the scene's nodes keep alive
                shared = (*map(id, n.mesh), *(a is not None and id(a) for a in (*skin[:4], n.colors)), made and sets[0] + 1, turned)
                r = self._mesh_index.get(shared)
                if r is None:
                    positions, indices, normals = n.mesh
                    if made:
                        positions, indices, normals, *skin = meshes.with_tangents(n.mesh, skin, sets[0])
                    if turned:
                        indices, normals = indices.reshape(-1, 3)[:, ::-1].reshape(-1).copy(), -normals
                    fields = [(fb.MeshDataAddPositions, positions), (fb.MeshDataAddIndices, indices)]
                    if normals.size:  # none: no field, so a flat mesh's bytes are what they were before it
                        fields.append((fb.MeshDataAddNormals, normals))
                    fields += [(add, a) for add, a in zip((fb.MeshDataAddUvs, fb.MeshDataAddUvs2, fb.MeshDataAddTangents,
                                                           fb.MeshDataAddValues, fb.MeshDataAddColors), skin, strict=True)
                               if a is not None]
                    r = self._mesh_index[shared] = self.resource(self._flat_resource(fb.MeshDataStart, fields,
                                                                                     fb.MeshDataEnd))
                fb.MeshResourceStart(b)
                fb.MeshResourceAddData(b, fb.CreateResourceRef(b, r))
                st, src = fb.SurfaceSource.MeshResource, fb.MeshResourceEnd(b)
            by = self.color_by(n) if n.color_by is not None else None
            if n.color_scale is not None and id(n.color_scale) not in self.node_index:
                raise SceneInvalid(self._absent("the scale that colours a surface", n.color_scale), n.site)
            if n.shader is not None and id(n.shader) not in self.node_index:
                raise SceneInvalid(self._absent("the material of a surface", n.shader), n.site)
            rest = self.at_rest(n)[0]
            inside = None
            if n.inside is not None and (first is n or first is None and n.says_body()):
                inside = self.named(n, n.inside, "is made of inside")
            if rest is not None:
                fb.SurfaceStartAtRestVector(b, 12)
                for v in reversed(np.asarray(rest)[:3].T.reshape(-1)):  # columns
                    b.PrependFloat64(float(v))
                rest = b.EndVector()
            maps = self.maps(n, fb.SurfaceStartMapsVector) if n.maps else None
            lines = None
            if n.lines is not None:
                fb.SurfaceLinesStart(b)
                fb.SurfaceLinesAddU(b, n.lines.u)
                fb.SurfaceLinesAddV(b, n.lines.v)
                fb.SurfaceLinesAddColor(b, fb.CreateVec3(b, *n.lines.color))
                fb.SurfaceLinesAddOpacity(b, n.lines.opacity)
                fb.SurfaceLinesAddWidth(b, n.lines.width)
                lines = fb.SurfaceLinesEnd(b)
            bend = self.expr_ref(n.bend) if n.bend else None
            around = None
            if n.shuts and not n.double_sided and n.closed_box:
                fb.SurfaceStartClosedBoxVector(b, 6)
                for v in reversed(n.closed_box):
                    b.PrependFloat64(float(v))
                around = b.EndVector()
            clear = None
            if n.clear is not None:
                fb.ClearBodyStart(b)
                fb.ClearBodyAddIor(b, float(n.clear.ior))
                fb.ClearBodyAddDepth(b, float(n.clear.depth) * (_enlarged(n) if n.clear.own else 1.0))
                fb.ClearBodyAddThin(b, bool(n.clear.thin))
                clear = fb.ClearBodyEnd(b)
            fb.SurfaceStart(b)
            fb.SurfaceAddSourceType(b, st)
            fb.SurfaceAddSource(b, src)
            fb.SurfaceAddDoubleSided(b, n.double_sided)
            if n.shuts and not n.double_sided or n.double_sided and self.marked and (n.shuts or n.bounds_body()):
                fb.SurfaceAddClosed(b, True)
                if around is not None:
                    fb.SurfaceAddClosedBox(b, around)
            if by is not None:
                fb.SurfaceAddColorBy(b, by)
            if lines is not None:
                fb.SurfaceAddLines(b, lines)
            if not n.casts_shadows:
                fb.SurfaceAddCastsShadows(b, False)
            if n.lights_others != 1:
                fb.SurfaceAddLightsOthers(b, n.lights_others)
            if maps is not None:
                fb.SurfaceAddMaps(b, maps)
                if n.cut:
                    fb.SurfaceAddCut(b, n.cut)
            if first is n or first is None and n.says_body():
                fb.SurfaceAddBody(b, True)
            elif first is not None and id(first) in self.node_index:  # one that is not there leaves sheets
                fb.SurfaceAddBodyWith(b, self.node_index[id(first)])
            if n.shader is not None:
                fb.SurfaceAddShader(b, self.node_index[id(n.shader)])
            if bend is not None:
                fb.SurfaceAddBend(b, bend)
            if clear is not None:
                fb.SurfaceAddClear(b, clear)
            if inside is not None:
                fb.SurfaceAddInside(b, inside)
            if rest is not None:
                fb.SurfaceAddAtRest(b, rest)
            return fb.NodeKind.Surface, fb.SurfaceEnd(b)
        if isinstance(n, N.SurfaceMark):
            return fb.NodeKind.SurfaceMark, self.mark(n)
        if isinstance(n, N.Cutter):
            fb.CutterStart(b)
            fb.CutterAddShape(b, n.shape)
            return fb.NodeKind.Cutter, fb.CutterEnd(b)
        if isinstance(n, N.Camera):
            upright = None
            if (u := n.upright) is not None:
                fb.UprightStart(b)
                for name in ("Azimuth", "Elevation", "Home", "Said", "Lean", *(("Roll",) if u.roll is not None else ())):
                    getattr(fb, "UprightAdd" + name)(b, self.node_index[id(getattr(u, name.lower()))])
                fb.UprightAddTable(b, fb.CreateResourceRef(b, self.resource(u.table.resource_bytes())))
                upright = fb.UprightEnd(b)
            fb.CameraStart(b)
            fb.CameraAddProjection(b, n.projection)
            if n.frame_distance != 20:
                fb.CameraAddFrameDistance(b, float(n.frame_distance))
            if upright is not None:
                fb.CameraAddUpright(b, upright)
            return fb.NodeKind.Camera, fb.CameraEnd(b)
        if isinstance(n, N.Glyph):
            outlines = self.vector(fb.GlyphStartOutlinesVector, self.captured(n)) if n.drawings else None
            alternates = None
            if n.alternates:  # none: no vector, so the node is byte for byte a glyph without them
                fb.GlyphStartAlternatesVector(b, len(n.alternates))
                for start, end, ordinal in reversed(n.alternates):
                    fb.CreateGlyphAlt(b, start, end, ordinal, N.Glyph.UNKNOWN)  # the build binds `item`
                alternates = b.EndVector()
            fb.GlyphStart(b)
            fb.GlyphAddSourceStart(b, n.source_range[0])
            fb.GlyphAddSourceEnd(b, n.source_range[1])
            fb.GlyphAddOrdinal(b, n.ordinal)
            fb.GlyphAddItem(b, N.Glyph.UNKNOWN)
            if alternates is not None:
                fb.GlyphAddAlternates(b, alternates)
            # ForceDefaults is on; don't grow every ordinary glyph.
            if n.trim_mode != fb.TrimMode.Proportion:
                fb.GlyphAddTrimMode(b, n.trim_mode)
            if outlines is not None:
                fb.GlyphAddOutlines(b, outlines)
            return fb.NodeKind.Glyph, fb.GlyphEnd(b)
        if isinstance(n, (shaders.Shader, shaders.ShaderValue, shaders.Inside)):
            return shaders.write(self, n)
        if isinstance(n, grids.SampledField):
            return grids.write(self, n)
        if isinstance(n, scales.ColorScale):
            return scales.write(self, n)
        if isinstance(n, footage.Footage):
            return footage.write(self, n, {g[0]: i for i, g in enumerate(self.s._generated)})
        if isinstance(n, (tables.Table, tables.Copies, tables.Lines)):
            return tables.write(self, n)
        if isinstance(n, rigs.Rig):
            return rigs.write(self, n)
        if isinstance(n, finish.FrameFinish):
            return finish.write(b, sorted(self.node_index[id(x)] for x in self.s.in_frame if id(x) in self.node_index))
        if isinstance(n, (bakes.Wind, bakes.Pin, bakes.Vent, bakes.Bake)):
            return bakes.write(self, n)
        if isinstance(n, N.Tracker):
            fb.TrackerStart(b)
            return fb.NodeKind.Tracker, fb.TrackerEnd(b)
        if isinstance(n, N.Density):
            if n.shader is not None and id(n.shader) not in self.node_index:
                raise SceneInvalid(self._absent("the shader of a thing in space", n.shader), n.site)
            cloud = None
            if n.cloud is not None:
                names, look = [c.name for c in n.table.columns], n.cloud
                fb.CloudOfStart(b)
                fb.CloudOfAddTable(b, self.node_index[id(n.table)])
                for name in N.CloudLook.COLUMNS:
                    if name in names:
                        getattr(fb, f"CloudOfAdd{name.capitalize()}")(b, names.index(name))
                fb.CloudOfAddHeadsWide(b, float(look.heads))
                fb.CloudOfAddEdge(b, float(look.edge))
                fb.CloudOfAddThick(b, float(look.thick))
                fb.CloudOfAddRagged(b, float(look.ragged))
                fb.CloudOfAddBase(b, bool(look.base))
                fb.CloudOfAddWind(b, float(look.wind))
                fb.CloudOfAddSeed(b, fb.CreateVec3(b, *look.seed))
                cloud = fb.CloudOfEnd(b)
            gas = bakes.gas(self, n) if n.smoke is not None else None
            fb.DensityStart(b)
            if gas is not None:
                fb.DensityAddGas(b, gas)
                fb.DensityAddDetail(b, n.detail)
            if cloud is not None:
                fb.DensityAddCloud(b, cloud)
                fb.DensityAddDetail(b, n.detail)
            if n.shader is not None:
                fb.DensityAddShader(b, self.node_index[id(n.shader)])
                fb.DensityAddDetail(b, n.detail)
            if n.box is not None:
                fb.DensityAddLow(b, fb.CreateVec3(b, *n.box[0]))
                fb.DensityAddHigh(b, fb.CreateVec3(b, *n.box[1]))
            fb.DensityAddKind(b, n.density_kind)
            fb.DensityAddCovers(b, n.covers)
            if n.core is not None:
                fb.DensityAddCore(b, n.core)
            if n.height is not None:
                fb.DensityAddHeight(b, n.height)
            return fb.NodeKind.Density, fb.DensityEnd(b)
        if isinstance(n, N.Light):
            surfaces, picture, caps = self.s._fill_reads(n), None, None
            if n.stands_in is not None and id(n.stands_in) not in self.node_index:
                raise SceneInvalid(self._absent("what a lamp stands in", n.stands_in), n.site)
            lights = self.things(n, "what a lamp lights", n.only, n.exclude) if n.only or n.exclude else None
            casts = self.things(n, "what throws a lamp's shadows", n.casters, None) if n.casters is not None else None
            if here := [m for m in n.casts_not if id(m) in self.node_index]:  # a frame's wire holds what the frame needs
                casts = self.things(n, "what throws no shadow of a lamp's", None, here)
            if n.picture is not None:
                picture = self._images.get(id(n.picture))
                if picture is None:
                    height, width, channels = n.picture.shape
                    picture = self._images[id(n.picture)] = self.resource(self._flat_resource(fb.ImageDataStart, [
                        (fb.ImageDataAddWidth, width), (fb.ImageDataAddHeight, height), (fb.ImageDataAddChannels, channels),
                        (fb.ImageDataAddHalves, np.ascontiguousarray(n.picture).view(np.uint16).reshape(-1))], fb.ImageDataEnd))
                if n.caps:
                    fb.LightStartCapsVector(b, len(n.caps))
                    for cap in reversed(n.caps):
                        fb.CreateSkyCap(b, *cap)
                    caps = b.EndVector()
            fb.LightStart(b)
            fb.LightAddKind(b, n.light_kind)
            # Each only where it is stated: the builder stores defaults, and a wire holds what its scene says.
            if n.angular_size != N.SUN_SIZE:
                fb.LightAddAngularSize(b, n.angular_size)
            if n.size is not None:
                fb.LightAddWidth(b, n.size[0])
                fb.LightAddHeight(b, n.size[1])
            if n.two_sided:
                fb.LightAddTwoSided(b, True)
            if not n.casts_shadows:
                fb.LightAddCastsShadows(b, False)
            if n.stands_in is not None:
                fb.LightAddStandsIn(b, self.node_index[id(n.stands_in)])
            if lights is not None:
                fb.LightAddLights(b, lights)
            if casts is not None:
                fb.LightAddCasts(b, casts)
            if surfaces is not None:
                fb.LightAddAutomatic(b, True)
                fb.LightAddMeanColor(b, fb.CreateVec3(b, *surfaces[0]))
                fb.LightAddArea(b, surfaces[1])
                fb.LightAddMiddle(b, fb.CreateVec3(b, *surfaces[2]))
                fb.LightAddReach(b, surfaces[3])
            if picture is not None:
                fb.LightAddPicture(b, fb.CreateResourceRef(b, picture))
                if n.unseen:
                    fb.LightAddUnseen(b, True)
                if caps is not None:
                    fb.LightAddCaps(b, caps)
            return fb.NodeKind.Light, fb.LightEnd(b)
        if isinstance(n, (N.Form, N.FormLamp, N.FormPaint, N.FormLight, N.WideLight, N.Edge, N.EdgePlace)):
            return forms.write(self, n)
        if isinstance(n, N.RestMesh):
            r = self.resource(self._flat_resource(fb.RestPlacesStart, [
                (fb.RestPlacesAddPlaces, n.places.reshape(-1)), (fb.RestPlacesAddTriangles, n.triangles.reshape(-1))], fb.RestPlacesEnd))
            terms = self.linear_terms(n.terms, fb.RestMeshStartTermsVector)
            fb.RestMeshStart(b)
            fb.RestMeshAddMesh(b, fb.CreateResourceRef(b, r))
            fb.RestMeshAddTerms(b, terms)
            return n.KIND, fb.RestMeshEnd(b)
        if isinstance(n, N._Paint):
            return self.paint(n)
        if isinstance(n, N.WholePicture):
            return self.path2d(fb.PathSource.NONE, 0, n)
        if isinstance(n, N.StopList):
            fb.StopListStart(b)
            return fb.NodeKind.StopList, fb.StopListEnd(b)
        if isinstance(n, N.GradientStop):
            fb.GradientStopStart(b)
            return fb.NodeKind.GradientStop, fb.GradientStopEnd(b)
        space = None
        if isinstance(n, N.Group) and n.space is not None:
            fb.SpaceStart(b)
            if n.space.background is not None:
                fb.SpaceAddBackground(b, fb.CreateVec3(b, *map(float, n.space.background)))
            space = fb.SpaceEnd(b)
        fb.GroupStart(b)
        if space is not None:
            fb.GroupAddSpace(b, space)
        return fb.NodeKind.Group, fb.GroupEnd(b)

    def maps(self, n, start) -> int:
        """The images on a surface, or on what is painted onto surfaces; `start` begins their list."""
        b, each = self.b, []
        for m in sorted(n.maps, key=lambda m: N.SURFACE_MAPS[m.kind]):
            use = self.paint_use(n, m.paint)
            fb.SurfaceMapStart(b)
            fb.SurfaceMapAddKind(b, N.SURFACE_MAPS[m.kind])
            fb.SurfaceMapAddPaint(b, use)
            fb.SurfaceMapAddUvSet(b, m.uv_set)
            fb.SurfaceMapAddStrength(b, m.strength)
            fb.SurfaceMapAddAlpha(b, m.alpha)
            each.append(fb.SurfaceMapEnd(b))
        return self.vector(start, each)

    def moment(self, at, n: N.Node, what: str) -> tuple:
        """`(kind, index)` of a point of the timing."""
        if at is None or at.kind == fb.TimeAnchorKind.SceneStart:
            return fb.TimeAnchorKind.SceneStart, 0
        table = self.cue_index if at.kind == fb.TimeAnchorKind.Cue else self.interval_index
        if id(at.target) not in table:
            raise SceneInvalid(f"{_named(n)} is {what} at a moment of another scene", n.site)
        return at.kind, table[id(at.target)]

    def mark(self, n: N.SurfaceMark) -> int:
        """What is painted onto surfaces."""
        b = self.b
        maps = self.maps(n, fb.SurfaceMarkStartMapsVector) if n.maps else None
        on = None if n.on is None else self.things(n, f"what {_named(n)} lies on", n.on, None)
        laid = self.moment(n.laid_at, n, "laid")
        lain, taken = self.laid_on(n), self.taken_along(n)
        fb.ThrownStart(b)
        if n.size is not None:
            fb.ThrownAddSize(b, fb.CreateVec2(b, *n.size))
        fb.ThrownAddNear(b, n.near)
        fb.ThrownAddFar(b, n.far)
        fb.ThrownAddFull(b, n.full)
        fb.ThrownAddNone_(b, n.none)
        source = fb.ThrownEnd(b)
        fb.SurfaceMarkStart(b)
        if on is not None:
            fb.SurfaceMarkAddOn(b, on)
        fb.SurfaceMarkAddSourceType(b, fb.MarkSource.Thrown)
        fb.SurfaceMarkAddSource(b, source)
        if laid[0] != fb.TimeAnchorKind.SceneStart:
            fb.SurfaceMarkAddLaidAt(b, fb.CreateTimeAnchor(b, *laid))
        fb.SurfaceMarkAddSticks(b, n.sticks)
        fb.SurfaceMarkAddSheer(b, n.sheer)
        if n.goes_along:
            fb.SurfaceMarkAddGoesAlong(b, True)
        if maps is not None:
            fb.SurfaceMarkAddMaps(b, maps)
        fb.SurfaceMarkAddSoft(b, n.soft)
        fb.SurfaceMarkAddSides(b, n.SIDES[n.sides])
        if lain is not None:
            fb.SurfaceMarkAddLaid(b, lain)
        if taken is not None:
            fb.SurfaceMarkAddTaken(b, taken)
        return fb.SurfaceMarkEnd(b)

    def laid_on(self, n: N.SurfaceMark):
        """How what it lies on stood as it was laid, where that is said; else None."""
        b, each = self.b, []
        for of in n.laid_on:
            way = b.CreateNumpyVector(np.asarray(of.way, np.float64))
            fb.LaidOnStart(b)
            fb.LaidOnAddOn(b, self.node_index[id(of.on)])
            fb.LaidOnAddWay(b, way)
            each.append(fb.LaidOnEnd(b))
        return self.vector(fb.SurfaceMarkStartLaidVector, each) if each else None

    def taken_along(self, n: N.SurfaceMark):
        """What moves both it and what it lies on; else None."""
        b, each = self.b, []
        for t in n.taken:
            way = None if t.way is None else b.CreateNumpyVector(np.array(t.way[:3].T.reshape(-1), np.float64))
            on = b.CreateNumpyVector(np.asarray([self.node_index[id(m)] for m in t.on], np.uint32))
            start, end = (self.moment(at, n, "taken along") for at in (t.start, t.end))
            fb.TakenAlongStart(b)
            fb.TakenAlongAddSince(b, fb.CreateTimeAnchor(b, *start))
            fb.TakenAlongAddUntil(b, fb.CreateTimeAnchor(b, *end))
            fb.TakenAlongAddOn(b, on)
            if way is not None:
                fb.TakenAlongAddWay(b, way)
            else:
                fb.TakenAlongAddBy(b, self.node_index[id(n if t.by is None else t.by)])
            each.append(fb.TakenAlongEnd(b))
        return self.vector(fb.SurfaceMarkStartTakenVector, each) if each else None

    def things(self, n: N.Node, what: str, *lists) -> int:
        """Of nodes by `only` and by `but`, each None or empty where it has none."""
        for m in (m for nodes in lists for m in nodes or ()):
            if id(m) not in self.node_index:
                raise SceneInvalid(self._absent(what, m), n.site)
        only, but = (self.b.CreateNumpyVector(np.asarray([self.node_index[id(m)] for m in nodes], dtype=np.uint32)) if nodes else None
                     for nodes in lists)
        fb.ThingsStart(self.b)
        if only is not None:
            fb.ThingsAddOnly(self.b, only)
        if but is not None:
            fb.ThingsAddBut(self.b, but)
        return fb.ThingsEnd(self.b)

    def color_by(self, n: N.Surface) -> int:
        b, c = self.b, n.color_by
        formula = self.expr_index(n.components[3]) if c.value == "formula" else None
        if n.color_scale is not None:
            fb.ColorByStart(b)
            fb.ColorByAddValue(b, getattr(fb.SurfaceValue, c.value.capitalize()))
            if formula is not None:
                fb.ColorByAddFormula(b, formula)
            fb.ColorByAddScale(b, self.node_index[id(n.color_scale)])
            if n.shape is not None and c.value == "vertex":
                fb.ColorByAddOf(b, n.shape.names.index(n.shape_value))
            return fb.ColorByEnd(b)
        fb.ColorByStartPaletteVector(b, len(c.stops))
        for (red, green, blue), place in reversed(c.stops):
            fb.CreatePaletteStop(b, place, red, green, blue)
        palette = b.EndVector()
        fb.ColorByStart(b)
        fb.ColorByAddValue(b, getattr(fb.SurfaceValue, c.value.capitalize()))
        if formula is not None:
            fb.ColorByAddFormula(b, formula)
        if n.shape is not None and c.value == "vertex":
            fb.ColorByAddOf(b, n.shape.names.index(n.shape_value))
        fb.ColorByAddPalette(b, palette)
        fb.ColorByAddInterpolation(b, fb.Interpolation.OkLab)
        if c.range is None:
            fb.ColorByAddAutomatic(b, True)
        else:
            fb.ColorByAddLow(b, c.range[0])
            fb.ColorByAddHigh(b, c.range[1])
        return fb.ColorByEnd(b)

    def trail(self, n: N.StepTrail) -> tuple[int, int]:
        """A StepTrail's track (its holder's property's, by index) and keep (its resolver's at the
        scene's frame rate, when it has one)."""
        what = f"{_named(n)} traces {n.holder.type_name}.{n.prop}"
        if id(n.holder) not in self.node_index:
            raise SceneInvalid(self._absent(f"the holder {_named(n)} traces", n.holder, child_of=n), n.site)
        track = (self.node_index[id(n.holder)], n.holder._prop(n.prop).pid)
        k = self.track_index.get(track)
        if k is None:
            raise SceneInvalid(f"{what}, which has no clips: a trail draws the samples of step clips; step it "
                               f"with `holder.step({n.prop!r}, fn, during=...)` (holder being {_named(n.holder)})",
                               n.site)
        kinds = sorted({c.kind for c in self.tracks[track]} - {"step"})
        if kinds:
            first = next(c for c in self.tracks[track] if c.kind != "step")
            raise SceneInvalid(f"{what}, which has {', '.join(kinds)} clips: a trail's track holds only step clips. "
                               f"Write that change as a step clip, `holder.step({n.prop!r}, fn, during=...)` "
                               f"(holder being {_named(n.holder)}), or trace a holder only step clips write",
                               first.site)
        keep = n.keep
        if n.resolver is not None:
            try:
                keep = n.resolver(self.s.frame_rate)
            except ValueError as e:  # its refusal of this frame rate (`dissipation_keep`'s, of no segment), named here
                raise SceneInvalid(f"{what}: {e}", n.site) from e
            if isinstance(keep, bool) or not isinstance(keep, (int, np.integer)) or not 0 <= keep < 2**32:
                raise SceneInvalid(f"{what}: its resolver gave keep {keep!r}, not a whole number from 0 to "
                                   "2**32 - 1: return an `int` in that range (0 keeps every segment)", n.site)
        return k, int(keep)

    def path2d(self, source_type: int, source: int, n: N._Path2D) -> tuple[int, int]:
        b = self.b
        dash = None
        if n.dash is not None:
            pattern = b.CreateNumpyVector(np.asarray(n.dash.pattern, dtype=np.float64))
            fb.DashStart(b)
            fb.DashAddCount(b, int(n.dash.count))
            fb.DashAddRatio(b, float(n.dash.ratio))
            fb.DashAddEqualLengths(b, bool(n.dash.equal_lengths))
            fb.DashAddPattern(b, pattern)
            # Only when set: the builder stores defaults (ForceDefaults), and a dash without
            # one keeps the bytes it had before the field existed.
            if float(n.dash.dash_length) != 0.0:
                fb.DashAddDashLength(b, float(n.dash.dash_length))
            dash = fb.DashEnd(b)
        paints = [self.paint_use(n, use) for use in (n.fill_paint, n.stroke_paint)]
        rest = None if n.rest is None else self.named(n, n.rest, "lies at rest on")
        edge = None if n.edge is None else self.named(n, n.edge, "has the edge")
        fb.Path2DStart(b)
        fb.Path2DAddSourceType(b, source_type)
        if source:
            fb.Path2DAddSource(b, source)
        fb.Path2DAddFillRule(b, n.fill_rule)
        fb.Path2DAddJoin(b, n.join)
        fb.Path2DAddCap(b, n.cap)
        fb.Path2DAddMiterLimit(b, n.miter_limit)
        fb.Path2DAddTrimMode(b, n.trim_mode)
        if dash is not None:
            fb.Path2DAddDash(b, dash)
        for add, use in zip((fb.Path2DAddFillPaint, fb.Path2DAddStrokePaint), paints, strict=True):
            if use is not None:
                add(b, use)
        if rest is not None:
            fb.Path2DAddRest(b, rest)
        if edge is not None:
            fb.Path2DAddEdge(b, edge)
        return fb.NodeKind.Path2D, fb.Path2DEnd(b)

    def paint_use(self, n: N.Node, use: N.PaintUse | None) -> int | None:
        if use is None:
            return None
        b, of, place = self.b, self.named(n, use.node, "is painted with"), use.placed(n)
        if isinstance(use.node, N.ImagePaint) and use.node.trims and (part := self.picture(use.node)[1]) is not None:
            a, b_, c, d, x, y = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0) if place is None else place
            wide, high, left, low = part
            place = a * wide, b_ * wide, c * high, d * high, a * left + c * low + x, b_ * left + d * low + y
        fb.PaintUseStart(b)
        fb.PaintUseAddNode(b, of)
        if place is not None:
            fb.PaintUseAddPlace(b, fb.CreateAffine2d(b, place))
        fb.PaintUseAddUnit(b, N.UNITS[use.unit])
        return fb.PaintUseEnd(b)

    def named(self, n: N.Node, other: N.Node, how: str) -> int:
        """The index of `other`, which `n` names."""
        i = self.node_index.get(id(other))
        if i is None:
            raise SceneInvalid(self._absent(f"what {_named(n)} {how}", other), n.site)
        return i

    def paint(self, n: N._Paint) -> tuple[int, int]:
        b = self.b
        if isinstance(n, N._Gradient):
            name = type(n).__name__
            stops = n.stop_list()
            stops = None if stops is None else self.named(n, stops, "takes its colours from")
            grain = self.paint_use(n, n.grain)
            getattr(fb, f"{name}Start")(b)
            if grain is not None:
                getattr(fb, f"{name}AddGrain")(b, grain)
            if stops is not None:
                getattr(fb, f"{name}AddStops")(b, stops)
            getattr(fb, f"{name}AddSpread")(b, n.spread)
            getattr(fb, f"{name}AddInterpolation")(b, n.mix)
            getattr(fb, f"{name}AddPremultiplied")(b, n.premultiplied)
            return n.KIND, getattr(fb, f"{name}End")(b)
        if isinstance(n, N.SoftPicture):
            source = self.named(n, n.source, "is the picture of")
            fb.SoftPictureStart(b)
            fb.SoftPictureAddSource(b, source)
            fb.SoftPictureAddTinted(b, n.tinted)
            fb.SoftPictureAddInverse(b, n.inverse)
            fb.SoftPictureAddInterpolation(b, n.mix)
            return n.KIND, fb.SoftPictureEnd(b)
        seen = None if n.footage is None else self.named(n, n.footage, "shows")
        r = self.picture(n)[0] if seen is None else None
        fb.ImagePaintStart(b)
        if seen is None:
            fb.ImagePaintAddData(b, fb.CreateResourceRef(b, r))
        else:
            fb.ImagePaintAddFootage(b, seen)
        fb.ImagePaintAddPixelated(b, n.pixelated)
        fb.ImagePaintAddTinted(b, n.tinted)
        fb.ImagePaintAddWrapU(b, n.wrap[0])
        fb.ImagePaintAddWrapV(b, n.wrap[1])
        return n.KIND, fb.ImagePaintEnd(b)

    def picture(self, n: N.ImagePaint) -> tuple[int, tuple[float, float, float, float] | None]:
        """The resource of its pixels, and which part of the whole picture that has where it isn't all: its width, height, left and
        lower side, the picture being 1 by 1."""
        key = id(n.unread or n.pixels), n.trims
        if key not in self._pictures:  # one may paint many
            file, part = None, None
            if n.unread is not None:
                shown, box = self._shown[key]
                (high, wide, _), file = n.unread.shape, shown.file if shown.file is not None and shown.file.digest in self._files else None
            else:
                (high, wide, _), shown = n.pixels.shape, n
                box = trimmed(n.pixels[:, :, 3]) if n.trims else None
            if box is not None:
                left, top, right, bottom = box
                part = (right - left) / wide, (bottom - top) / high, left / wide, 1 - bottom / high
                wide, high = right - left, bottom - top
            fields = [(fb.ImageDataAddWidth, wide), (fb.ImageDataAddHeight, high)]
            if file is not None:
                fields += [(fb.ImageDataAddFile, lambda b: fb.CreateBlobDigest(b, fb.BlobHashAlgorithm.Sha256, bytes.fromhex(file.digest))),
                           (fb.ImageDataAddOpaque, n.unread.look.opaque), (fb.ImageDataAddLeft, file.left), (fb.ImageDataAddTop, file.top)]
            else:
                pixels = shown.pixels if box is None or n.unread is not None else np.ascontiguousarray(n.pixels[box[1]:box[3], box[0]:box[2]])
                fields += [(fb.ImageDataAddPixels, pixels.reshape(-1))]
            self._pictures[key] = self.resource(self._flat_resource(fb.ImageDataStart, fields, fb.ImageDataEnd)), part
        return self._pictures[key]

    @staticmethod
    def _parts_shown(paints: list[N.ImagePaint]) -> tuple[dict[tuple[int, bool], tuple[Unread, tuple | None]], dict[str, File]]:
        """What the package has of each picture that isn't read yet, and which box of the whole that is where it isn't all; and the files, by
        their digests, that it names for them: those that are smaller than the pixels of all that is shown from them. The pixels of the
        others are read, several at once."""
        pictures = list({id(n.unread): n.unread for n in paints}.values())

        def smaller(shown: Iterable[Unread]) -> dict[str, File]:
            parts: dict[str, set] = {}
            files = {}
            for p in shown:
                if (f := p.file) is not None:
                    files[f.digest] = f
                    parts.setdefault(f.digest, set()).add((f.left, f.top, *p.shape[:2]))
            return {d: f for d, f in files.items() if len(f.data) < sum(4 * w * h for _, _, h, w in parts[d])}

        files = smaller(pictures)
        looked_at(pictures, read=[p for p in pictures if p.file is None or p.file.digest not in files])
        out = {}
        for n in paints:
            box = n.unread.look.box if n.trims else None
            out.setdefault((id(n.unread), n.trims), (n.unread if box is None else n.unread.part(*box), box))
        files = {d: f for d, f in smaller([p for p, _ in out.values()]).items() if d in files}
        read_together([p for p, _ in out.values() if p.file is None or p.file.digest not in files])
        return out, files

    def layout_table(self, table: str, members: dict) -> int:
        """A FlexContainer, GridContainer or LayoutItem holding `members` (as
        `N.layout_members` gives them) in field order; a member that is None is not
        written, so it reads as absent."""
        b, spec = self.b, N.LAYOUT_TABLES[table]
        order = sorted((m for m, v in members.items() if v is not None), key=lambda m: N.field_id(table, m))
        made = {}  # nested objects first, in field order
        for m in order:
            kind, v = spec[m][0], members[m]
            if kind == "value":
                made[m] = self.value(v)
            elif kind == "string":
                made[m] = self.string(v)
            elif kind == "strings":
                made[m] = self.vector(getattr(fb, f"{table}Start{N._camel(m)}Vector"), [self.string(x) for x in v])
            elif kind == "tracks":
                tracks = []
                for t in v:
                    fb.GridTrackStart(b)
                    fb.GridTrackAddSizing(b, N.TRACK_SIZING[t.sizing])
                    fb.GridTrackAddValue(b, t.value)
                    tracks.append(fb.GridTrackEnd(b))
                made[m] = self.vector(getattr(fb, f"{table}Start{N._camel(m)}Vector"), tracks)
        getattr(fb, f"{table}Start")(b)
        for m in order:
            add = getattr(fb, f"{table}Add{N._camel(m)}")
            if spec[m][0] == "value":
                getattr(fb, f"{table}Add{N._camel(m)}Type")(b, made[m][0])
                add(b, made[m][1])
            else:
                add(b, made.get(m, members[m]))
        return getattr(fb, f"{table}End")(b)

    def layout_pose(self, p: N.LayoutPose) -> int:
        b = self.b
        where = f"the layout pose at {p.site[0]}:{p.site[1]}"
        if id(p.container) not in self.node_index:
            raise SceneInvalid(self._absent(f"{where}'s node", p.container), p.site)
        if id(p.during) not in self.interval_index:
            raise SceneInvalid(f"{where} runs during an interval of another scene: declare it with `during=` an "
                               "interval of this scene (`scene.beat(...)`, placed on its timeline)", p.site)
        if not p.sets and not isinstance(p.container, N._Container) and p.container.avoid is None:
            raise SceneInvalid(f"{where}: {_named(p.container)} states no avoid, and a re-choice is of a node that "
                               "does: state its avoidance first, `node.set_avoid(candidates, obstacles, "
                               f"clearance=...)` (node being {_named(p.container)})", p.site)
        sets = []
        for node, table, members in p.sets:
            if not (node is p.container or node.parent is p.container):
                raise SceneInvalid(f"{where}: {_named(node)} is no longer a child of {_named(p.container)}: "
                                   "declare the pose after the container's children last change, or keep "
                                   f"{_named(node)} in it until then", p.site)
            state = self.layout_table(table, dict(members))
            fields = b.CreateNumpyVector(np.asarray([N.field_id(table, m) for m, _ in members], dtype=np.uint16))
            fb.LayoutSetStart(b)
            fb.LayoutSetAddNode(b, self.node_index[id(node)])
            fb.LayoutSetAddStateType(b, getattr(fb.LayoutState, table))
            fb.LayoutSetAddState(b, state)
            fb.LayoutSetAddFields(b, fields)
            sets.append(fb.LayoutSetEnd(b))
        sets_vec = self.vector(fb.LayoutPoseStartSetsVector, sets)
        prov = self.provenance(p.site)
        fb.LayoutPoseStart(b)
        fb.LayoutPoseAddNode(b, self.node_index[id(p.container)])
        fb.LayoutPoseAddInterval(b, self.interval_index[id(p.during)])
        fb.LayoutPoseAddRate(b, Graph.NONE if p.rate is None else self.expr_index(p.rate))
        fb.LayoutPoseAddSets(b, sets_vec)
        fb.LayoutPoseAddProvenance(b, prov)
        return fb.LayoutPoseEnd(b)

    def style(self, st: N.TextStyle) -> int:
        b = self.b
        family = self.string(st.font_family)
        self._fonts.update(map(bytes.fromhex, _FILE.findall(st.font_family)))
        fb.TextStyleStart(b)
        fb.TextStyleAddFontFamily(b, family)
        fb.TextStyleAddFontSize(b, float(st.font_size))
        fb.TextStyleAddWeight(b, int(st.weight))
        fb.TextStyleAddItalic(b, bool(st.italic))
        return fb.TextStyleEnd(b)

    def node(self, n: N.Node, parent: int) -> int:
        b = self.b
        stated = n._props
        if isinstance(n, N.Light) and n.light_kind == fb.LightKind.Sky:
            stated = {p.pid: p.followed(n) for p in (N.Light.horizon, N.Light.ground)} | stated
        elif isinstance(n, N.Light) and isinstance(aimed := stated.get(N.Light.power.pid), lighting.AimedPower):
            stated = stated | {N.Light.power.pid: lighting.power_under(n, aimed)}
        elif N.P.CutColor in stated and self.no_face(n):
            stated = {pid: v for pid, v in stated.items() if pid != N.P.CutColor}
        if isinstance(n, N.Surface) and (sizes := self.at_rest(n)[1]) is not None:
            stated = stated | {N.P.RestSize: sizes}
        stated = n.written(stated)
        domain = n.domain
        if isinstance(n, N.Density) and n.of_background:
            sky, space = None if domain == fb.RadiometricDomain.DisplayReferred else self.sky(n), lighting.room_of(n)
            stated = n.over(self.s.background if space is None or space.space.background is None else space.space.background, sky)
            domain = fb.RadiometricDomain.DisplayReferred if domain == fb.RadiometricDomain.Inherit and sky is None else domain
        props = tuple(self.property(pid, stated[pid]) for pid in sorted(stated))
        props_vec = self._shared.get(("props", props))
        if props_vec is None:
            props_vec = self._shared[("props", props)] = self.vector(fb.NodeStartPropertiesVector, list(props))
        kt, ko = self.kind(n)
        key = self.string(n.key) if n.key is not None else None
        type_name = self.string(n.type_name)
        label = self.string(n.label) if n.label else None
        prov = self.provenance(n.site)
        item = self.layout_table("LayoutItem", n.layout_item) if n.layout_item else None
        avoid = self.avoid(n) if n.avoid is not None else None
        world = self.world(n) if n.world else None
        order_by = self.order_by(n) if n.order_by else None
        cut_by = self.cut_by(n) if n.cut_by else None
        shown, own = (None if e is None else self.expr_ref([e]) for e in (n.shown_frame, n.own_time))
        fb.NodeStart(b)
        fb.NodeAddId(b, 0)
        fb.NodeAddParent(b, parent)
        if key is not None:
            fb.NodeAddKey(b, key)
        fb.NodeAddTypeName(b, type_name)
        fb.NodeAddKindType(b, kt)
        fb.NodeAddKind(b, ko)
        fb.NodeAddEmbedding(b, n.embedding)
        fb.NodeAddDomain(b, domain)
        fb.NodeAddProperties(b, props_vec)
        fb.NodeAddProvenance(b, prov)
        if label is not None:
            fb.NodeAddLabel(b, label)
        if item is not None:
            fb.NodeAddLayoutItem(b, item)
        if avoid is not None:
            fb.NodeAddAvoid(b, avoid)
        # Each only where it is stated: the builder stores defaults.
        if n.blend != fb.BlendMode.Normal:
            fb.NodeAddBlend(b, n.blend)
        if n.group_part != fb.Part.Content:
            fb.NodeAddPart(b, n.group_part)
        if n.isolate if self.only is None else self.only.isolated(n):
            fb.NodeAddIsolate(b, True)
        if n.mask_kind != fb.MaskKind.Alpha:
            fb.NodeAddMaskKind(b, n.mask_kind)
        if order_by is not None:
            fb.NodeAddOrderBy(b, order_by)
        if world is not None:
            fb.NodeAddWorld(b, world)
        if cut_by is not None:
            fb.NodeAddCutBy(b, cut_by)
        if shown is not None:
            fb.NodeAddShownFrame(b, shown)
        if n.at_opening and id(n) not in self.together:
            fb.NodeAddAtOpening(b, True)
        if own is not None:
            fb.NodeAddOwnTime(b, own)
        return fb.NodeEnd(b)

    def order_by(self, n: N.Node) -> int:
        """The nodes `n` can be drawn beside, by node index, and which side of each."""
        for o, _ in n.order_by:
            if id(o) not in self.node_index:
                raise SceneInvalid(self._absent(f"a node {_named(n)} is drawn beside", o), n.site)
        fb.NodeStartOrderByVector(self.b, len(n.order_by))
        for o, behind in reversed(n.order_by):
            fb.CreateOrderBy(self.b, self.node_index[id(o)], fb.OrderSide.Behind if behind else fb.OrderSide.InFront)
        return self.b.EndVector()

    def body_of(self, n: N.Surface) -> tuple:
        """`(the first of the surfaces that bound a body with `n`, whether its triangles are written the other way round)`."""
        from .bodies import said

        at = id(n.parent), id(n.skin)
        if at not in self._bodies:
            self._bodies[at] = said(n, self.s)
        return self._bodies[at].get(id(n), (None, False))

    def at_rest(self, n: N.Surface) -> tuple:
        """`bodies.at_rest`, of a surface that is asked for it: one of a body that says what it is made of inside, or is carved out
        of that."""
        from .bodies import at_rest

        first = self.body_of(n)[0] if n.skin is not None else None
        if not any(m.inside is not None or m.shader is not None and m.shader.matter for m in (n, first or n)):
            return None, None
        try:
            return at_rest(n)
        except ValueError as e:
            raise SceneInvalid(f"{_named(n)} says what it is made of inside, in metres of the solid as it was made, and has none: {e}. "
                               "Make it with numbers, and scale it by the value", n.site) from None

    def no_face(self, n: N.Node) -> bool:
        """Whether what `n` states of its cut faces goes unsaid: it is no body, as one it bounds a body with goes its own way,
        or another says how they look."""
        return isinstance(n, N.Surface) and n.skin is not None and not n.alone() and self.body_of(n)[0] is not n

    def cut_by(self, n: N.Node) -> int:
        """The Cutters that take part of `n` and of what it holds away, by node index."""
        for o in n.cut_by:
            if id(o) not in self.node_index:
                raise SceneInvalid(self._absent(f"a shape that cuts {_named(n)}", o), n.site)
        fb.NodeStartCutByVector(self.b, len(n.cut_by))
        for o in reversed(n.cut_by):
            self.b.PrependUint32(self.node_index[id(o)])
        return self.b.EndVector()

    def world(self, n: N.Node) -> int:
        """Node `n`'s ways to stand before the camera (Node.world)."""
        b, out = self.b, []
        for e in n.world:
            moment = self.moment(e.moment, n, "laid out")
            if e.on is not None and id(e.on) not in self.node_index:
                raise SceneInvalid(self._absent(f"the ground of {_named(n)}", e.on), n.site)
            fb.WorldLayerStart(b)
            fb.WorldLayerAddStands(b, N.STANDS[e.stands])
            fb.WorldLayerAddLaidOutAt(b, fb.CreateTimeAnchor(b, *moment))
            fb.WorldLayerAddAsSeen(b, e.as_seen)
            if tuple(e.anchor) != (0, 0):
                fb.WorldLayerAddAnchor(b, fb.CreateVec2(b, *map(float, e.anchor)))
            fb.WorldLayerAddShutter(b, fb.LayerShutter.Blurred if e.blurred else fb.LayerShutter.Sharp)
            fb.WorldLayerAddPlane(b, N.PLANES[e.plane])
            if e.on is not None:
                fb.WorldLayerAddOn(b, self.node_index[id(e.on)])
                fb.WorldLayerAddOnAs(b, fb.OnLayer.Lies if e.lies else fb.OnLayer.Stands)
            out.append(fb.WorldLayerEnd(b))
        return self.vector(fb.NodeStartWorldVector, out)

    def avoid(self, n: N.Node) -> int:
        """Node `n`'s Avoid: its candidates, its obstacles by node index, its clearance."""
        b, a = self.b, n.avoid
        for o in a.obstacles:
            if id(o) not in self.node_index:
                raise SceneInvalid(self._absent(f"an obstacle {_named(n)} avoids", o), n.site)
        fb.AvoidStartCandidatesVector(b, len(a.candidates))
        for x, y in reversed(a.candidates):
            fb.CreateVec2(b, x, y)
        candidates = b.EndVector()
        obstacles = b.CreateNumpyVector(np.asarray([self.node_index[id(o)] for o in a.obstacles], dtype=np.uint32))
        fb.AvoidStart(b)
        fb.AvoidAddCandidates(b, candidates)
        fb.AvoidAddObstacles(b, obstacles)
        fb.AvoidAddClearance(b, a.clearance)
        return fb.AvoidEnd(b)

    def property(self, pid: int, v) -> int:
        if self._constant is not None and (off := self._constant(pid, v, fb.Value.Constant)) is not None:
            return off
        key = None
        if not isinstance(v, N.FromCurrent) and all(isinstance(x, float) for x in v):
            key = ("prop", pid, struct.pack(f"<{len(v)}d", *v))  # exact bits: -0.0 is not 0.0
            off = self._shared.get(key)
            if off is not None:
                return off
        b = self.b
        vt, vo = self.value(v)
        fb.PropertyStart(b)
        fb.PropertyAddId(b, pid)
        fb.PropertyAddValueType(b, vt)
        fb.PropertyAddValue(b, vo)
        off = fb.PropertyEnd(b)
        if key is not None:
            self._shared[key] = off
        return off

    def _absent(self, what: str, node, child_of=None) -> str:
        """The refusal's words for `what`, which names `node`, a node this wire does not hold:
        a copy made for this scene where another scene holds it, else adding what holds it
        (hidden where it should not be drawn), or making it `child_of`'s child."""
        top = node
        while top.parent is not None:
            top = top.parent
        if top.parent is None and top.type_name == "Scene" and top is not self.s.root and child_of is not None:
            prop = child_of.prop
            return (f"{what} is {_named(node)}, which is on another scene: a trail traces a holder stepped on its own "
                    "scene, and a copy keeps the holder's values but none of its clips. Make one for this scene and "
                    f"step it over an interval of this scene: `holder = node.copy()`, `holder.step({prop!r}, fn, "
                    f"during=...)`, traced as `StepTrail(holder, holder, prop={prop!r}, ...)` (node being "
                    f"{_named(node)}; `holder.visible = 0.0` where it should not be drawn)")
        if top.parent is None and top.type_name == "Scene" and top is not self.s.root:
            return (f"{what} is {_named(node)}, which is on another scene: a scene's nodes are its own. Name in its "
                    "place a copy made for this scene, `node.copy()`, added with `scene.add(...)` (with "
                    f"`visible = 0.0` where it should not be drawn) (node being {_named(node)})")
        held = "" if top is node else f", held by {_named(top)}"
        if child_of is not None and top is node:
            return (f"{what} is {_named(node)}, which is not on this scene: make it {_named(child_of)}'s child, as "
                    "`TracedPath` does (`StepTrail(holder, holder, ...)`), or add it with "
                    "`scene.add(holder)`")
        return (f"{what} is {_named(node)}, which is not on this scene{held}: add it, `scene.add(node)` (node being "
                f"{_named(top)}), with `node.visible = 0.0` where it should not be drawn")

    def _holder_site(self, leaf) -> tuple | None:
        """The site of what holds an expression reaching `leaf` (a ReadTarget, or an Expr
        leaf): the first node, in the wire's order, whose property or geometry does, else
        whose layout does, else the first clip that does, else the first layout pose; None
        where none does."""
        from palladion.expr import Expr

        def reaches(values) -> bool:
            stack, seen = [v for v in values if isinstance(v, Expr)], set()
            while stack:
                e = stack.pop()
                if id(e) in seen:
                    continue
                seen.add(id(e))
                if e is leaf or (e.op == fb.ExprOp.Read and e.owner == leaf):
                    return True
                stack.extend(e.args)
            return False

        def flat(v) -> list:
            return list(v) if isinstance(v, tuple) else [v]

        def deep(v) -> list:  # a layout member's values: numbers or expressions, nested in tuples and lists
            if isinstance(v, (tuple, list)):
                return [x for y in v for x in deep(y)]
            if isinstance(v, dict):
                return [x for y in v.values() for x in deep(y)]
            return [v]

        nodes = [n for n in (self.nodes or [])]
        for n in nodes:
            values = [x for v in n.written(n._props).values() if not isinstance(v, N.FromCurrent) for x in flat(v)]
            values += N.outline_exprs(n)
            values += [e for e in (n.shown_frame, n.own_time) if e is not None]
            if reaches(values):
                return n.site
        for n in nodes:
            values = deep(n.layout_item or {})
            if isinstance(n, N._Container):
                values += deep([getattr(n, m) for m in N.LAYOUT_TABLES[n.TABLE]])
            if reaches(values):
                return n.site
        for n in nodes:
            for c in n._clips:
                if reaches([*flat(c.start), *flat(c.end), c.rate, *c.expr]):
                    return c.site
        for p in self.s._layout_poses:
            if reaches([p.rate, *deep([members for _, _, members in p.sets])]):
                return p.site
        return None

    def vector(self, start, offsets: list[int]) -> int:
        start(self.b, len(offsets))
        if self._constant is not None:
            self.b.PrependUOffsetTRelatives(offsets)  # the last first, as below
        else:
            for o in reversed(offsets):
                self.b.PrependUOffsetTRelative(o)
        return self.b.EndVector()

    def anchor_index(self, p: T.TimePoint, c: T.Constraint | N.Node) -> int:
        if p.kind == 0:
            return 0
        table = self.cue_index if p.kind == 3 else self.interval_index
        if id(p.target) not in table:
            what = "cue" if p.kind == 3 else "interval"
            who = "a constraint" if isinstance(c, T.Constraint) else _named(c)
            raise SceneInvalid(f"{who} names {'a' if p.kind == 3 else 'an'} {what} of another scene: name "
                               f"this scene's (`scene.{'cue' if p.kind == 3 else 'beat'}(...)`)", c.site)
        return table[id(p.target)]

    # -- the package ---------------------------------------------------------------
    def emit(self) -> bytes:
        """The wire: the one place one is written. Every check of `WIRE_CHECKS` passes over
        the scene first, and every check of `WRITTEN_CHECKS` over the bytes written before
        they are returned. What a `WIRE_CHECKS` check returns only disarms what it armed: it
        is called once the wire is written or not, each one whatever another raises. The wire
        of one frame alone (`at`) leaves the checks of its bytes, which only refuse, to the whole
        scene's."""
        with contextlib.ExitStack() as stack:
            for check in WIRE_CHECKS:
                done = check(self.s)
                if done is not None:
                    stack.callback(done)
            if self.at is not None:
                from .reach import of_frame

                self.only = of_frame(self.s, self.at)
                return self._emit()
            wire = self._emit()
            for check in WRITTEN_CHECKS:
                check(self.s, wire, self.node_index)
            return wire

    def _emit(self) -> bytes:
        s, b, only = self.s, self.b, self.only
        stack = [(s.root, -1, 0)]
        order: list[tuple[N.Node, int]] = []
        at_opening: dict[int, list[N.Tracker]] = {}  # by the node whose time is around them, its place in the order
        while stack:  # preorder: parents before children, children in order
            n, parent, around = stack.pop()
            if n.keeps_time():
                around = len(order)
            elif self.gathers and n.at_opening and isinstance(n, N.Tracker) and not n.children and isinstance(order[around][0], N.Group):
                at_opening.setdefault(around, []).append(n)
                continue
            self.node_index[id(n)] = len(order)
            idx = len(order)
            order.append((n, parent))
            stack.extend((c, idx, around) for c in reversed(n.children if only is None else only.children(n)))
        # A tracker has no place, so where it stands says only whose time is around it. Those worked out at a frame's
        # opening, a counting number's registers, are written in one group that says so for all of them: each node that says
        # it costs the evaluator an array over the scene's reads. The group is the wire's alone; nothing of the scene knows it.
        for around, trackers in at_opening.items():
            together = N.Group(type_name="Numbers")
            together.site, together.at_opening = trackers[0].site, True
            order.append((together, around))
            self.node_index[id(together)] = idx = len(order) - 1
            for n in trackers:
                self.node_index[id(n)] = len(order)
                order.append((n, idx))
        self.together = {id(n) for trackers in at_opening.values() for n in trackers}
        for lamp in s._lamps_to_write(order if only is None else None):
            self.node_index[id(lamp)] = len(order)
            space = vars(lamp).get("_stands_on")
            order.append((lamp, 0 if space is None else self.node_index[id(space)]))
        moments = [m for n, _ in order if getattr(n, "shape", None) is not None and isinstance(n, N.Surface) for m in n.shape.samples]
        self._shapes = {bytes.fromhex(m.digest): (m.size, "shape") for m in moments}
        self._shapes |= {bytes.fromhex(m.faces[0]): (m.faces[1], "faces") for m in moments if m.faces is not None}
        if any(isinstance(n, N.Density) and n.smoke is not None for n, _ in order):
            digest, size = bakes.no_smoke()
            self._shapes[digest] = size, "field"
        self.nodes = [n for n, _ in order]  # holds the lamps too, so that no other object takes one's id
        # The tracks, grouped before the nodes are written: a StepTrail names its holder's track by
        # its index among them (sorted by node, then property). Written after the nodes, as before.
        tracks: dict[tuple[int, int], list[N.Clip]] = {}
        for n, _ in order:
            for c in n._clips if only is None else only.written(n):
                if c.prop.pid == N.P.CutColor and self.no_face(n):
                    continue
                tracks.setdefault((self.node_index[id(n)], c.prop.pid), []).append(c)
        self.tracks = tracks
        self.track_index = {k: i for i, k in enumerate(sorted(tracks))}
        # A video's file last, when every blob is known: it is written by its place among them.
        shown = [n for n, _ in order if isinstance(n, footage.Footage)]
        self._footage = {bytes.fromhex(n.file[0]): (n.file[1], "footage") for n in shown if n.file}
        mattes = [n.file[2].matte for n in shown if n.file and n.file[2].matte is not None]
        self._footage.update((bytes.fromhex(digest), (size, "footage")) for digest, size, _ in mattes)
        within = [b for n in shown if n.view is not None for b in n.view.blobs]
        self._footage.update((digest, (size, role)) for digest, size, role, _ in within)
        self._shown, self._files = self._parts_shown([n for n, _ in order if isinstance(n, N.ImagePaint) and n.unread is not None])
        stored.put_all({d: (f.data, f.path) for d, f in self._files.items()})
        called = {digest.hex(): name for digest, _, _, name in within if name} | {d: f.name for d, f in self._files.items()}
        node_offsets = [None if isinstance(n, footage.Footage) else self.node(n, parent) for n, parent in order]
        node_offsets = [self.node(*order[i]) if at is None else at for i, at in enumerate(node_offsets)]

        # Step clips (C3 AD13): their updaters' order (by key when keyed, else as made),
        # numbered densely per scene; one updater's clips share it.
        ups = {id(c.updater): c.updater for clips in tracks.values() for c in clips if c.kind == "step"}
        keyed = [u for u in ups.values() if u.key is not None]
        def site_of(pick) -> tuple:  # the first step clip, in the wire's order, of an updater `pick` names
            return next(c.site for _, clips in sorted(tracks.items()) for c in clips if c.kind == "step"
                        and pick(c.updater))

        if keyed and len(keyed) != len(ups):
            raise SceneInvalid(f"{len(keyed)} of the scene's {len(ups)} step-clip updaters have a key, and the "
                               "others have none: a scene's updaters are all keyed or none. Give every step() of the "
                               "scene an updater=Updater(key=...).", site_of(lambda u: u.key is None))
        if len({u.key for u in keyed}) != len(keyed):
            dup = sorted(u.key for u in keyed)
            dup = next(a for a, b in zip(dup, dup[1:]) if a == b)
            raise SceneInvalid(f"two updaters of the scene have the key {dup}, so neither stands before the other. "
                               "Give one of them another key; for writes that tie on purpose, name one Updater in "
                               "both step() calls.", site_of(lambda u: u.key == dup))
        ranks = {u: k for k, u in enumerate(sorted(ups, key=lambda u: ups[u].key if keyed else ups[u].seq))}
        self.step_order = {id(c): ranks[id(c.updater)] for clips in tracks.values() for c in clips
                           if c.kind == "step"}
        track_offsets = [self.track(ni, pid, clips) for (ni, pid), clips in sorted(tracks.items())]
        pose_offsets = [self.layout_pose(p) for p in (s._layout_poses if only is None else only.poses())]

        timing = self.timing()
        cue_offsets = []
        for c in s._cues:
            name = self.string(c.name)
            fb.CueStart(b)
            fb.CueAddName(b, name)
            fb.CueAddTime(b, c.time)
            cue_offsets.append(fb.CueEnd(b))

        named = self._blob_table()
        digests = sorted(named)
        clip_offsets = []
        for digest, iv, duration, key, text, words, cue_grade in s._narrations:
            if id(iv) not in self.interval_index:
                raise ValueError("a narration's interval is not one of this scene's")
            k_off = self.string(key) if key else None
            t_off = self.string(text) if text else None
            if words:
                fb.NarrationClipStartWordsVector(b, len(words))
                for c0, c1, t0, t1 in reversed(words):
                    fb.CreateSpokenWord(b, c0, c1, t0, t1)
                w_off = b.EndVector()
            fb.NarrationClipStart(b)
            fb.NarrationClipAddBlob(b, digests.index(digest))
            fb.NarrationClipAddInterval(b, self.interval_index[id(iv)])
            fb.NarrationClipAddDuration(b, duration)
            if k_off is not None:
                fb.NarrationClipAddKey(b, k_off)
            if t_off is not None:
                fb.NarrationClipAddText(b, t_off)
            if words:
                fb.NarrationClipAddWords(b, w_off)
            fb.NarrationClipAddCueGrade(b, cue_grade)
            clip_offsets.append(fb.NarrationClipEnd(b))

        generated = []
        for key, iv, duration, file, faster, first, last in s._generated:
            if id(iv) not in self.interval_index:
                raise ValueError(f"generated clip {key!r}: its interval is not one of this scene's")
            k_off = self.string(key)
            files = [None if f is None else self.clip_file(*f) for f in (file, faster)]
            fb.GeneratedClipStart(b)
            fb.GeneratedClipAddKey(b, k_off)
            fb.GeneratedClipAddInterval(b, self.interval_index[id(iv)])
            fb.GeneratedClipAddDuration(b, duration)
            if files[0] is not None:
                fb.GeneratedClipAddFile(b, files[0])
            if files[1] is not None:
                fb.GeneratedClipAddInterpolated(b, files[1])
            fb.GeneratedClipAddFirst(b, _NONE if first is None else digests.index(first))
            fb.GeneratedClipAddLast(b, _NONE if last is None else digests.index(last))
            generated.append(fb.GeneratedClipEnd(b))

        sounds = []
        for digest, iv, at_end, offset, delay, gain_db, name, passed, lasts, levels, with_picture, until, loop, fades, gain_of, under, speech in s._sounds:
            if any(id(x) not in self.interval_index for x in (iv, *(until or ())[:1])):
                raise ValueError(f"sound {name!r}: its interval is not one of this scene's")
            n_off = self.string(name) if name else None
            levels_vec = None
            if levels:
                fb.SoundClipStartLevelsVector(b, len(levels))
                for flicks, level in reversed(levels):
                    fb.CreateSoundLevel(b, flicks, level)
                levels_vec = b.EndVector()
            fb.SoundClipStart(b)
            fb.SoundClipAddBlob(b, digests.index(digest))
            fb.SoundClipAddInterval(b, self.interval_index[id(iv)])
            fb.SoundClipAddAtEnd(b, at_end)
            fb.SoundClipAddOffset(b, offset)
            fb.SoundClipAddDelay(b, delay)
            fb.SoundClipAddGainDb(b, gain_db)
            fb.SoundClipAddFrom(b, passed)
            fb.SoundClipAddDuration(b, lasts)
            fb.SoundClipAddWithPicture(b, with_picture)
            if levels_vec is not None:
                fb.SoundClipAddLevels(b, levels_vec)
            if until is not None:
                fb.SoundClipAddUntil(b, fb.CreateSoundEnd(b, self.interval_index[id(until[0])], until[1], until[2]))
            if loop is not None:
                fb.SoundClipAddLoops(b, True)
                fb.SoundClipAddOverlap(b, loop)
            fb.SoundClipAddFadeIn(b, fades[0])
            fb.SoundClipAddFadeOut(b, fades[1])
            if gain_of is not None:
                fb.SoundClipAddGainOf(b, self.node_index[id(gain_of)])
            if under is not None:
                fb.SoundClipAddUnderSpeech(b, under)
            fb.SoundClipAddSpeech(b, speech)
            if n_off is not None:
                fb.SoundClipAddName(b, n_off)
            sounds.append(fb.SoundClipEnd(b))

        expr = self.expr_graph()  # after every value has been indexed
        reads = []
        for r in self.graph.reads:
            if id(r.node) not in self.node_index:
                raise SceneInvalid(self._absent(f"a read, {r!r},", r.node), self._holder_site(r))
            if r.channel == "place_in" and id(r.frame) not in self.node_index:
                raise SceneInvalid(self._absent(f"the part of a read, {r!r},", r.frame), self._holder_site(r))
            if r.frame is not None and id(r.frame) not in self.node_index:
                # its parent, where the author made it so (the root and the camera's group are the scene's)
                above = all(r.node.parent is not x for x in (None, self.s.root, self.s._view_group))
                raise SceneInvalid(f"a read, {r!r}, answers in {_named(r.frame)}, which is not on this scene: a read "
                                   f"answers in its node or one of the node's ancestors. Leave out `frame=` for "
                                   "world coordinates" + (f", or name one of {_named(r.node)}'s ancestors as `frame=` "
                                                          f"(its parent, {_named(r.node.parent)})" if above else ""),
                                   self._holder_site(r))
            fb.ReadStart(b)
            fb.ReadAddNode(b, self.node_index[id(r.node)])
            fb.ReadAddChannel(b, N.READ_CHANNELS[r.channel])
            fb.ReadAddProperty(b, r.property)
            fb.ReadAddComponent(b, r.component)
            fb.ReadAddCaptured(b, r.captured)
            if r.frame is not None:
                fb.ReadAddFrame(b, self.node_index[id(r.frame)])
            fb.ReadAddDrawing(b, _picks(r.node, r.drawing))
            reads.append(fb.ReadEnd(b))
        column_reads = []
        for c in self.graph.columns:
            if id(c.table) not in self.node_index:
                raise SceneInvalid(self._absent(f"a value of a table, {c!r},", c.table), c.table.site)
            fb.ColumnReadStart(b)
            fb.ColumnReadAddTable(b, self.node_index[id(c.table)])
            fb.ColumnReadAddColumn(b, c.column)
            fb.ColumnReadAddComponent(b, c.component)
            column_reads.append(fb.ColumnReadEnd(b))
        column_reads = self.vector(fb.CompositionStartColumnReadsVector, column_reads) if column_reads else None
        view_group = None
        if s._view_group is not None:
            if id(s._view_group) not in self.node_index:
                raise SceneInvalid(self._absent("the view group", s._view_group), s._view_group.site)
            view_group = self.node_index[id(s._view_group)]
        effects = []
        for e in s.effects:
            if id(e) in self.node_index:
                effects.append(self.node_index[id(e)])
            elif only is None:
                raise SceneInvalid(self._absent("an effect of the picture", e), e.site)
        effects_vec = b.CreateNumpyVector(np.asarray(effects, np.uint32)) if effects else None
        claims_vec = None
        if only is None and (claims := write_claims(self, s)):
            claims_vec = self.vector(fb.CompositionStartClaimsVector, claims)
        reads_vec = self.vector(fb.CompositionStartReadsVector, reads)
        nodes_vec = self.vector(fb.CompositionStartNodesVector, node_offsets)
        tracks_vec = self.vector(fb.CompositionStartTracksVector, track_offsets)
        cues_vec = self.vector(fb.CompositionStartCuesVector, cue_offsets)
        clips_vec = self.vector(fb.CompositionStartNarrationsVector, clip_offsets) if clip_offsets else None
        poses_vec = self.vector(fb.CompositionStartLayoutPosesVector, pose_offsets) if pose_offsets else None
        generated_vec = self.vector(fb.CompositionStartGeneratedVector, generated) if generated else None
        # Of one frame alone, those whose words are in it: `of_frame` has then taken all that they need.
        names = [self.names(n) for n in s._names if any(id(x.words) in self.node_index for x in n.names)]
        names_vec = self.vector(fb.CompositionStartNamesVector, names) if names else None
        sounds_vec = self.vector(fb.CompositionStartSoundsVector, sounds) if sounds else None
        fb.CompositionStart(b)
        fb.CompositionAddNodes(b, nodes_vec)
        fb.CompositionAddExpr(b, expr)
        fb.CompositionAddTracks(b, tracks_vec)
        fb.CompositionAddTiming(b, timing)
        fb.CompositionAddCues(b, cues_vec)
        fb.CompositionAddBackground(b, fb.CreateVec3(b, *s.background))
        if s.background_of is not None:
            fb.CompositionAddBackgroundOf(b, self.node_index[id(s.background_of)])
        fb.CompositionAddFrameSize(b, fb.CreateVec2(b, *s.frame_size))
        if clips_vec is not None:
            fb.CompositionAddNarrations(b, clips_vec)
        fb.CompositionAddReads(b, reads_vec)
        if column_reads is not None:
            fb.CompositionAddColumnReads(b, column_reads)
        if poses_vec is not None:
            fb.CompositionAddLayoutPoses(b, poses_vec)
        if generated_vec is not None:
            fb.CompositionAddGenerated(b, generated_vec)
        if sounds_vec is not None:
            fb.CompositionAddSounds(b, sounds_vec)
        if effects_vec is not None:
            fb.CompositionAddEffects(b, effects_vec)
        if claims_vec is not None:
            fb.CompositionAddClaims(b, claims_vec)
        if s.finish is not None:
            fb.CompositionAddFinish(b, self.node_index[id(s.finish)])
        if names_vec is not None:
            fb.CompositionAddNames(b, names_vec)
        if s._view_group is not None:  # none: no field, as before the member
            fb.CompositionAddViewGroup(b, view_group)
        if (camera := s.camera or self._own_camera()) is not None:
            fb.CompositionAddCamera(b, self.node_index[id(camera)])
        if s.look not in (None, "film"):  # which a wire that states none reads as
            fb.CompositionAddLook(b, lighting.LOOKS[lighting.look(s.look)])
        composition = fb.CompositionEnd(b)

        entries = []
        for r in self.resources:
            fb.ResourceEntryStart(b)
            b.Prep(1, 32)  # Hash256, zero: the build writes it
            b.Pad(32)
            fb.ResourceEntryAddHash(b, b.Offset())
            fb.ResourceEntryAddSize(b, len(r))
            entries.append(fb.ResourceEntryEnd(b))
        blobs = []
        for digest in digests:
            size, role = named[digest]
            r_off = self.string(role) if role else None
            said = self.string(called[digest.hex()]) if digest.hex() in called else None
            fb.BlobStart(b)
            fb.BlobAddDigest(b, fb.CreateBlobDigest(b, fb.BlobHashAlgorithm.Sha256, digest))
            fb.BlobAddSize(b, size)
            if r_off is not None:
                fb.BlobAddRole(b, r_off)
            if said is not None:
                fb.BlobAddName(b, said)
            blobs.append(fb.BlobEnd(b))
        sdk, script = self.string(SDK), self.string(_script_name())
        fb.BuildInfoStart(b)
        fb.BuildInfoAddSdk(b, sdk)
        fb.BuildInfoAddScript(b, script)
        info = fb.BuildInfoEnd(b)
        res_vec = self.vector(fb.ScenePackageStartResourcesVector, entries)
        blobs_vec = self.vector(fb.ScenePackageStartBlobsVector, blobs)

        fb.ScenePackageStart(b)
        fb.ScenePackageAddSchemaVersion(b, ir.SCHEMA_VERSION)
        fb.ScenePackageAddFrameRate(b, fb.CreateRational(b, s.frame_rate.numerator, s.frame_rate.denominator))
        fb.ScenePackageAddComposition(b, composition)
        fb.ScenePackageAddResources(b, res_vec)
        fb.ScenePackageAddBlobs(b, blobs_vec)
        fb.ScenePackageAddBuildInfo(b, info)
        b.Finish(fb.ScenePackageEnd(b), file_identifier=b"PLIR")
        return container.write_wire(bytes(b.Output()), self.resources)

    def blob_of(self, digest: str) -> int:
        """The place of a blob of the scene's in the package's table, which is ordered by the digests of all there are."""
        if not self.reads_blobs:
            self.reads_blobs, self._places = True, {d: k for k, d in enumerate(sorted({*self.fonts, *self._shapes, *self._footage, *map(bytes.fromhex, self._files), *self.s._blobs}))}
        return self._places[bytes.fromhex(digest)]

    def clip_file(self, digest: bytes, media: ClipMedia | None) -> int:
        """A ClipFile: the blob, and what its file is."""
        b = self.b
        matte = None if media is None or media.matte is None else self.clip_file(bytes.fromhex(media.matte[0]), media.matte[2])
        fb.ClipFileStart(b)
        fb.ClipFileAddBlob(b, sorted(self._blob_table()).index(digest))
        if media is not None:
            fb.ClipFileAddFrames(b, media.frames)
            fb.ClipFileAddRate(b, fb.CreateRational(b, media.rate.numerator, media.rate.denominator))
            fb.ClipFileAddWidth(b, media.width)
            fb.ClipFileAddHeight(b, media.height)
            fb.ClipFileAddPrimaries(b, media.primaries)
            fb.ClipFileAddTransfer(b, media.transfer)
            fb.ClipFileAddMatrix(b, media.matrix)
            fb.ClipFileAddChromaLocation(b, media.chroma_location)
            fb.ClipFileAddFullRange(b, media.full_range)
            fb.ClipFileAddSound(b, media.sound)
            fb.ClipFileAddTurned(b, media.turned)
            fb.ClipFileAddUneven(b, media.uneven)
            fb.ClipFileAddAlpha(b, media.alpha)
        if matte is not None:
            fb.ClipFileAddMatte(b, matte)
        return fb.ClipFileEnd(b)

    def _blob_table(self) -> dict[bytes, tuple[int, str]]:
        """The scene's blobs, its shapes' samples, its texts' font files, its pictures' and its videos', which are bytes the package reads like any other."""
        pictures = {bytes.fromhex(d): (len(f.data), "picture") for d, f in self._files.items()}
        if not self._fonts and not self._footage:
            return {**pictures, **self._shapes, **self.s._blobs}
        from palladion import files

        return {**pictures, **{d: (files.size(d.hex()), "font") for d in self._fonts},
                **self._footage, **self._shapes, **self.s._blobs}

    def track(self, node: int, pid: int, clips: list[N.Clip]) -> int:
        b = self.b
        offs = []
        for c in clips:
            if c.kind == "planned":
                fb.StepClipStart(b)
                fb.StepClipAddSource(b, fb.StepSource.Planned)
                offs.append(self._clip(c, self.interval_index[id(self.root_interval())], fb.ClipContent.StepClip, fb.StepClipEnd(b)))
                continue
            if id(c.interval) not in self.interval_index:
                raise SceneInvalid(f"a clip on {c.prop.name} runs during an interval of another scene: give it an "
                                   "interval of this scene (`scene.beat(...)`, placed on its timeline)", c.site)
            if c.kind == "tween":
                ft, fo = self.value(c.start)
                tt, to = self.value(c.end)
                fb.TweenStart(b)
                fb.TweenAddFromType(b, ft)
                fb.TweenAddFrom(b, fo)
                fb.TweenAddToType(b, tt)
                fb.TweenAddTo(b, to)
                fb.TweenAddRate(b, Graph.NONE if c.rate is None else self.expr_index(c.rate))
                ct, co = fb.ClipContent.Tween, fb.TweenEnd(b)
            elif c.kind == "expr":
                ref = self.expr_ref(c.expr)
                fb.ExprClipStart(b)
                fb.ExprClipAddValue(b, ref)
                ct, co = fb.ClipContent.ExprClip, fb.ExprClipEnd(b)
            elif c.kind == "progress":
                ref = self.expr_ref(c.expr)
                fb.ProgressClipStart(b)
                fb.ProgressClipAddValue(b, ref)
                ct, co = fb.ClipContent.ProgressClip, fb.ProgressClipEnd(b)
            elif c.kind == "step":
                ref = self.expr_ref(c.expr)
                fb.StepClipStart(b)
                fb.StepClipAddStep(b, ref)
                fb.StepClipAddOrder(b, self.step_order[id(c)])
                fb.StepClipAddSampleMode(b, fb.SampleMode.Hold if c.hold else fb.SampleMode.Mix)  # stored, as every scalar is (FD4)
                ct, co = fb.ClipContent.StepClip, fb.StepClipEnd(b)
            elif c.kind == "warp":
                ref = self.expr_ref(c.expr)
                fb.WarpClipStart(b)
                fb.WarpClipAddMap(b, ref)
                fb.WarpClipAddSmoothHandles(b, c.smooth_handles)
                ct, co = fb.ClipContent.WarpClip, fb.WarpClipEnd(b)
            else:
                tt, to = self.value(c.end)
                fb.SpringStart(b)
                fb.SpringAddTargetType(b, tt)
                fb.SpringAddTarget(b, to)
                fb.SpringAddStiffness(b, c.spring[0])
                fb.SpringAddDamping(b, c.spring[1])
                fb.SpringAddMass(b, c.spring[2])
                ct, co = fb.ClipContent.Spring, fb.SpringEnd(b)
            offs.append(self._clip(c, self.interval_index[id(c.interval)], ct, co))
        clips_vec = self.vector(fb.TrackStartClipsVector, offs)
        fb.TrackStart(b)
        fb.TrackAddNode(b, node)
        fb.TrackAddProperty(b, pid)
        fb.TrackAddClips(b, clips_vec)
        return fb.TrackEnd(b)

    def _clip(self, c: N.Clip, interval: int, content_type: int, content: int) -> int:
        b = self.b
        prov = self.provenance(c.site)
        fb.ClipStart(b)
        fb.ClipAddInterval(b, interval)
        fb.ClipAddMode(b, fb.ClipMode.Additive if c.additive else fb.ClipMode.Absolute)
        fb.ClipAddBlend(b, fb.ClipBlend.None_)
        fb.ClipAddContentType(b, content_type)
        fb.ClipAddContent(b, content)
        fb.ClipAddProvenance(b, prov)
        if c.release:  # only when set: a scene with no released clip keeps its bytes
            fb.ClipAddRelease(b, True)
        return fb.ClipEnd(b)

    def names(self, names: N.Names) -> int:
        b = self.b

        def at(n, what: str) -> int:
            if id(n) not in self.node_index:
                raise SceneInvalid(self._absent(what, n), names.site)
            return self.node_index[id(n)]

        def place(p: N.NamePlace) -> int:
            fb.NamePlaceStart(b)
            for given, add, what in ((p.node, fb.NamePlaceAddNode, "what a name leads to"), (p.at, fb.NamePlaceAddAt, "a name's place"),
                                     (p.there, fb.NamePlaceAddThere, "a name's place"), (p.end, fb.NamePlaceAddEnd, "a name's tracker"),
                                     (p.seen, fb.NamePlaceAddSeen, "a name's tracker")):
                if given is not None:
                    add(b, at(given, what))
            if p.point is not None:
                fb.NamePlaceAddPoint(b, fb.CreateVec3(b, *map(float, p.point)))
            if p.copy is not None:
                fb.NamePlaceAddCopy(b, p.copy)
            return fb.NamePlaceEnd(b)

        def name(n: N.Name) -> int:
            places = self.vector(fb.NameStartPlacesVector, [place(p) for p in n.places])
            fb.NameStart(b)
            fb.NameAddWords(b, at(n.words, "a name's words"))
            fb.NameAddAt(b, at(n.at, "a name's tracker"))
            fb.NameAddShow(b, at(n.show, "a name's tracker"))
            fb.NameAddPlaces(b, places)
            return fb.NameEnd(b)

        held = self.vector(fb.NamesStartNamesVector, [name(n) for n in names.names])
        around = b.CreateNumpyVector(np.asarray([at(n, "what names keep clear of") for n in names.around], np.uint32))
        area = b.CreateNumpyVector(np.asarray(names.area, np.float64))
        fb.NamesStart(b)
        fb.NamesAddNames(b, held)
        fb.NamesAddAround(b, around)
        fb.NamesAddStand(b, N.Names.STANDS[names.stand])
        fb.NamesAddKeepsHidden(b, names.keeps_hidden)
        fb.NamesAddArea(b, area)
        fb.NamesAddGap(b, names.gap)
        fb.NamesAddBuff(b, names.buff)
        fb.NamesAddFade(b, names.fade)
        return fb.NamesEnd(b)

    def root_interval(self):
        s = self.s
        if s.timeline is not None:
            return s.timeline
        roots = [iv for iv in s._intervals if id(iv) not in s._grouped]
        if not roots:
            raise SceneInvalid("names on things need a timeline: give the scene an interval", s._names[0].site)
        return roots[0]  # that there is one is for `timing` to say

    def timing(self) -> int:
        s, b = self.s, self.b
        roots = [iv for iv in s._intervals if id(iv) not in s._grouped]
        if s.timeline is not None:
            root = s.timeline
        elif len(roots) == 1:
            root = roots[0]
        elif not roots:
            root = None
        else:
            raise SceneInvalid(f"{len(roots)} intervals are in no group and scene.timeline is not set: set it to the "
                               "root interval, `scene.timeline = scene.seq(...)` (or `scene.par(...)`) holding the "
                               "others (this one among them)", roots[0].site)
        if root is not None and id(root) not in self.interval_index:
            raise SceneInvalid("scene.timeline is an interval of another scene: set it to one of this scene's "
                               "(`scene.beat`, `scene.seq`, `scene.par`)", root.site)
        offs = []
        for iv in s._intervals:
            children = b.CreateNumpyVector(np.asarray([self.interval_index[id(c)] for c in iv.children], np.uint32))
            label = self.string(iv.label) if iv.label else None
            prov = self.provenance(iv.site)
            fb.IntervalStart(b)
            fb.IntervalAddMin(b, iv.min)
            fb.IntervalAddPreferred(b, iv.preferred)
            fb.IntervalAddMax(b, iv.max)
            fb.IntervalAddWeight(b, iv.weight)
            fb.IntervalAddGroup(b, iv.group)
            fb.IntervalAddChildren(b, children)
            fb.IntervalAddNode(b, self.node_index.get(id(iv.node), -1) if iv.node is not None else -1)
            if label is not None:
                fb.IntervalAddLabel(b, label)
            fb.IntervalAddProvenance(b, prov)
            offs.append(fb.IntervalEnd(b))
        cons = []
        for c in s._constraints:
            label = self.string(c.label) if c.label else None
            prov = self.provenance(c.site)
            fb.ConstraintStart(b)
            fb.ConstraintAddA(b, fb.CreateTimeAnchor(b, c.a.kind, self.anchor_index(c.a, c)))
            fb.ConstraintAddB(b, fb.CreateTimeAnchor(b, c.b.kind, self.anchor_index(c.b, c)))
            fb.ConstraintAddLo(b, c.lo)
            fb.ConstraintAddHi(b, c.hi)
            if label is not None:
                fb.ConstraintAddLabel(b, label)
            fb.ConstraintAddProvenance(b, prov)
            cons.append(fb.ConstraintEnd(b))
        iv_vec = self.vector(fb.TimingStartIntervalsVector, offs)
        con_vec = self.vector(fb.TimingStartConstraintsVector, cons)
        fb.TimingStart(b)
        fb.TimingAddIntervals(b, iv_vec)
        fb.TimingAddConstraints(b, con_vec)
        fb.TimingAddRoot(b, 0 if root is None else self.interval_index[id(root)])
        return fb.TimingEnd(b)

    def expr_graph(self) -> int:
        b = self.b
        if self.graph.unbound is not None:
            raise SceneInvalid("a loop variable is used outside its loop (kept by the body and used after it): "
                               "use `k` and the state only inside the body, and use what `loop(...)` returns "
                               "after it", self._holder_site(self.graph.unbound))
        # A Sampled node's table is a resource of the package (K1.h): the same bytes as an
        # equal table's, or a SampledCurve's over the same samples, so stored once.
        tables = {t: self.resource(t.resource_bytes()) for t in self.graph.tables}
        return self.graph.write(b, tables)
