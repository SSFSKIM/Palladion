"""The scene: its content, its narration and its timeline tree, compiled to the core
scene when it is handed over (C3 AD5, AD12; owner V3).

`Scene(fps, background=BLACK, frame_height=8.0, aspect=16/9)` (the current theme's,
when not given) lowers to the core scene (`scene.core`). `scene.add(*mobjects)` puts
handles' nodes on screen from frame 0; `scene.timeline` is the root of the timeline tree. `to_wire()` compiles the tree into
the core's intervals, groups, constraints, cues and clips, emits the wire, and leaves
the scene as it was, so it can be emitted again. The solve stays the build's.

`Scene.remove` and `Scene.replace` are ported from `manim/scene/scene.py` of Manim CE
0.20.1 (MIT: the licences of 3Blue1Brown and of the Manim Community developers,
MANIM-LICENSE.txt and MANIM-LICENSE.community.txt beside this file). Changed from
Manim's code: they edit the handles the scene was given and settle its root, as one
edit that changes nothing when it fails; one renderer, so no OpenGL branch or
foreground list; and `remove` keeps an owner, taking what is removed out of its
family, where Manim dissolves a group.
"""

from __future__ import annotations

import contextlib
import difflib
import functools
import inspect
import os
import sys
import tempfile
import weakref
from fractions import Fraction
from pathlib import Path

from palladion.compat import idioms
from palladion.core import Node
from palladion.core import Scene as CoreScene
from palladion.core.invocation import named, scene_scope, scene_script, script_frames
from palladion.expr import _internal, call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads, turn_to
from palladion.mobject import stepping as _stepping
from palladion.mobject.named_order import HELD
from palladion.mobject.style import drawn, refuse_solids
from palladion.theme.colors import color
from palladion.theme.default import Theme, current_theme, make_current
from palladion.theme.tokens import asked_for, for_scene

from . import delays
from .animation import Item, _ScoreList, _guard_score

_IN_CALL = False
_stepping.register(globals())


# The scenes this process made, for the exit hook `import palladion` installs: weak references,
# so a dropped scene leaves; appended as `__init__`'s last statement, so a scene whose
# construction raised is not here.
_made: list = []


_PLANE_LINES = ("lattice", "manim")  # `Scene(plane_lines=)`'s values
_BY_ITSELF = object()  # `Scene(light=)` where nobody says it


def scenes() -> list:
    """The live scenes this process made, in the order they were made (not exported)."""
    return [s for s in (r() for r in _made) if s is not None]


_SIZE = ("how large the picture is drawn is said to the command, `--size 1920x1080`, and another shape of the frame before the "
         "scene, `P.set_theme(pixel_width=1080, pixel_height=1920)`")
_LENGTH = "a scene lasts as long as what it plays, and `scene.wait(3)` holds it for 3 seconds"
_VIEW = "write camera=P.Camera(look_at=..., azimuth=...)"
# Words an author may try for a scene, and what says the same here.
_WORDS = {
    **dict.fromkeys(("background_color", "background_colour", "bg", "bg_color", "color"), "write background="),
    **dict.fromkeys(("name", "title", "id"), "write key="),
    **dict.fromkeys(("frame_rate", "framerate", "frames_per_second", "rate"), "write fps="),
    **dict.fromkeys(("width", "height", "size", "resolution", "pixel_width", "pixel_height"), _SIZE),
    "frame_width": "the frame's height says how much is in view, before the scene: `P.set_theme(frame_height=10)`",
    **dict.fromkeys(("duration", "length", "run_time"), _LENGTH),
    **dict.fromkeys(("camera_class", "camera_config"), _VIEW),
    **dict.fromkeys(("light", "lights"), "write default_lights=False, and add lamps of your own"),
    "font": "it is the theme's: `P.set_theme(font=\"sans-serif\")` before the first scene",
}


def _mirrored(said, sky):
    """What the core's scene is given for `Scene(reflections=)`: its word, or the light of a picture that is only mirrored."""
    if said is _BY_ITSELF or said is None:
        return said is _BY_ITSELF or None
    if sky is not None:
        raise ValueError(f"Scene(reflections={said!r}): polished things mirror the scene's sky, and it has one: say one of them. "
                         "`sky=P.SkyPicture(..., specular=0)` is not mirrored")
    from palladion.core.lighting import KEY
    from palladion.core.reflections import SAID, said as word
    from palladion.three_d.sky import SkyPicture

    if isinstance(said, str) and (said in SAID or "." not in said):
        return word(said)
    sky = said if isinstance(said, SkyPicture) else SkyPicture(said, seen=False, most_suns=0, key=KEY + "mirrored")
    light = sky.node
    light.unseen, light.diffuse = True, 0.0
    return light


def _refuse_words(given: dict) -> None:
    """Refuses the keywords a `Scene` does not take, by what says the same."""
    for name in given.keys() - idioms.GONE:
        takes = [p for p in inspect.signature(Scene.__init__).parameters if p not in ("self", "gone")]
        near = difflib.get_close_matches(name, takes, 1, .65)
        raise TypeError(f"Scene takes no {name}=: " + (
            _WORDS.get(name) or (f"write {near[0]}=" if near else f"it takes {', '.join(f'{p}=' for p in takes)}")))
    idioms.refuse_arguments("Scene", given)


class Scene:
    """What a script fills and `P.run(scene)` renders.

        scene = P.Scene(fps=30, background="#0f1622")
        scene.add(title)                                  # there from the first frame
        scene.play(P.Create(curve), P.FadeIn(note))       # together
        scene.wait(1)
        P.run(scene)

    A line between two plays acts at its moment: `scene.add(mob)`, `mob.set_color(RED)`, `mob.next_to(other)`.
    `scene.camera.frame` is what is in view, `P.config.frame_width` by `P.config.frame_height`
    units at first. In place of `play` and `wait` a scene may set `scene.timeline`."""

    # The SDK's declarations and settings are part of the score. A scene subclass
    # can still carry its author's own Python state between callbacks.
    _SETTINGS = ("plane_lines", "core", "lock_dir", "blob_store", "rehearse", "narrations", "generated")

    def __setattr__(self, name, value):
        if name in self._SETTINGS:
            _guard_score(f"Scene.{name}")
        super().__setattr__(name, value)

    def __delattr__(self, name):
        if name in self._SETTINGS:
            _guard_score(f"Scene.{name}")
        super().__delattr__(name)

    def __init__(self, fps=60, *, theme=None, background=None, frame_height: float | None = None, aspect=None,
                 key: str | None = None, plane_lines: str = "lattice", default_lights: bool = True,
                 look: str | None = None, fill_light: float | None = None, gravity=9.81, camera=None, sky=None, light=_BY_ITSELF, reflections=_BY_ITSELF, **gone):
        """`theme=` is a `P.Theme`, which is the current one from here on (`P.set_theme`).
        `background`, `frame_height` and `aspect` not given are the current theme's
        (in the default theme BLACK, 8.0 and 16:9). The frame is the theme's, which
        placement reads (`to_edge`, ...): a frame given here must be the theme's, and
        another one is refused, naming how to set it on the theme. `plane_lines` is how
        the scene's NumberPlanes draw their lines (`plot/plane.py`, which reads it):
        "lattice", lines generated for the camera's view where a plane can be, or "manim",
        Manim's fixed lines for every plane. `light` is how its 3D content is lit, by a
        name: "day", one strong warm lamp from the side and a cool edge, which a scene that adds no `Light` has without a
        word; "portrait", for faces, which a scene with a solid figure (`P.Figure`) has instead, from its first frame to its
        last, whenever the figure comes; "clean", even and nearly white, which a mathematical surface on a bare page has; "evening", "backlit" or "night" (`core/default_light.py`). A name holds beside lamps of your own; with None, or `default_lights=False`, there
        are none but those. `look` is how the light of its
        3D content becomes colour: "film" (contrast), "vivid" (surface colours nearly as written) or
        "soft"; not given, its film's, else "film". `fill_light` multiplies the light
        that things throw back at one another, after all its bounces, and the light from all round that the scene adds by itself:
        1 is what the lamps really give, more a painter's choice, 0 none. It leaves alone the lamps, what glows, a sky or
        surroundings of your own, and what a mirror shows, where each thing is seen as it is lit itself. Beside lamps of your own that
        light is there where you say it, or where they are all `P.Lamp`s. `camera` is a `Camera` to see it by; without one it has its own.
        `gravity` pulls at cloth, smoke and what is loose: metres a second squared downward, or a direction with that length, `(1, 0, -9.7)`.
        `sky` is what lights the scene from all round and stands behind it: "clear" or "sunset" (`ClearSky`, whose words say
        more), a `SkyPicture`, the name of its file, or a colour, which gives light alone: `scene.sky`, there throughout and no part of `scene.mobjects`.
        `reflections` is what polished things mirror where nothing of the scene stands, and nothing else sees: "room", a room of
        the light's own colours, which a scene without lamps and sky has by itself unless it has walls of its own (over a ground
        that goes on for 20 units and more it has "open"); "strips", a dark studio with long strips of light; "open", a plain sky;
        a picture of all directions, as `SkyPicture` takes one, `reflections="street.hdr"`; or None, nothing."""
        _refuse_words(gone)
        if plane_lines not in _PLANE_LINES:
            raise ValueError(f"Scene(plane_lines={plane_lines!r}): plane_lines is one of "
                             f"{', '.join(repr(v) for v in _PLANE_LINES)}")
        self.plane_lines = plane_lines
        # The play form (`play`, `wait`): the plays in script order, the root they make at the
        # hand-over (kept while no play is added), and the state each object is in at the
        # script's line, which a plain read after a play answers (`script_state`).
        self._plays: list = []
        self._play_root = None
        self._script = None
        self._early = None  # what starts `--at`'s frame once the plays reach it (`runner/early.py`)
        self._made_site = call_site()
        self.made_in = script_frames()
        _drop_script(self)  # a new scene is a new script: another scene's script state answers none of it
        theme = asked_for(theme)
        given = theme is not None
        if given:
            make_current(theme)
        theme = current_theme()
        self._tokens = for_scene(self, theme, given)
        self._own_background = background is not None  # said for this scene, whatever its theme has
        theme_aspect = Fraction(theme.pixel_width, theme.pixel_height)
        if frame_height is not None and float(frame_height) != theme.frame_height:
            raise ValueError(f"Scene(frame_height={frame_height}): the frame is the theme's, which placement reads, "
                             f"and the current theme's is {theme.frame_height}: set it there first, "
                             f"set_theme(dataclasses.replace(current_theme(), frame_height={frame_height}))")
        if aspect is not None and abs(float(aspect) - float(theme_aspect)) > 1e-12 * float(theme_aspect):
            raise ValueError(f"Scene(aspect={aspect}): the frame is the theme's, which placement reads, and the "
                             f"current theme's aspect is {theme.pixel_width}:{theme.pixel_height}: set it there "
                             "first, set_theme(dataclasses.replace(current_theme(), pixel_width=..., "
                             "pixel_height=...))")
        background = theme["background"] if background is None else background
        frame_height = theme.frame_height
        aspect = theme_aspect
        self.core = CoreScene(fps, background=color(background), frame_height=frame_height, aspect=aspect,
                              key=key, default_lights=default_lights and light is not None, look=look, fill_light=fill_light, gravity=gravity,
                              light=None if light is _BY_ITSELF else light, reflections=_mirrored(reflections, sky))
        from palladion.three_d.camera import Camera, default_pose

        self.core.default_camera = default_pose
        if camera is not None:
            if not isinstance(camera, Camera):
                raise TypeError(f"Scene(camera={camera!r}): a Camera, as Camera(look_at=..., azimuth=...)")
            self._camera_handle = camera._give(self)
        self.sky = None
        if sky is not None:
            from palladion.three_d.sky import sky_of

            self.sky = sky_of(sky, None if light is _BY_ITSELF else light)
        self._pixel_aspect = theme_aspect  # the frame's pixel aspect, reduced: a generated asset's default
        self._timeline: Item | None = None
        self.narrations: list = _ScoreList()
        self.generated: list = _ScoreList()  # images and videos (`image`, `video`), in declaration order
        self._sounds: list = _ScoreList()  # `add_sound`, in script order
        self._claims: list = _ScoreList()  # `claim`, in script order
        self._declared: list = []  # narrations and generated assets, in declaration order
        self._handles: list = []  # what `add` was given, in Manim's order of `scene.mobjects`
        # Manim's own lists and the members its replace edits (`_ManimLists`), kept apart from
        # the SDK's drawing lists: Manim dissolves an owner that a later `add` or `remove`
        # reaches into, which `_handles` keeps whole (its node draws its members). Only the
        # owners' table reads it (`owners.table`).
        self._manim = _ManimLists()
        self._foreground: list = []  # Manim's foreground mobjects: painted above the rest of their z_index
        self._placed: set[int] = set()  # the root's children those handles put there
        self._beside = None  # what the last `add` left settled (`_Beside`)
        self._view = None  # the 2D camera's view group, once the camera is touched (`view.py`)
        script = scene_script()  # the scene script, as the runner and the materializer name it
        file = str(script) if script is not None else call_site()[0]
        # The scene's lock directory, read when a narration is declared (C6: `<stem>.lock/`
        # beside the scene's script, the one the runner and the materializer name); set it
        # before `narrate` to read another.
        self._lock_read = False
        self._explicit_lock = False
        self._lock_dir = named(Path(file)).with_suffix(".lock") if file != "<unknown>" else Path("scene.lock")
        self._dir = Path(file).absolute().parent if file != "<unknown>" else Path.cwd()  # where lock paths are named from
        # Where a bound narration's audio must be (C6's local store); set it before `narrate`.
        # The materializer is imported only by a scene that narrates, so core-only callers
        # of `palladion` need nothing beyond `python/` on their path.
        self._blob_store = None
        # Whether an unbound narration gets estimated words over silence (`--rehearse`). None:
        # as this process's command line says; set it before `narrate`, as a caller of `run(argv)` does.
        self.rehearse: bool | None = None
        self._tex_measurements: dict = {}  # construct runs once; its measured literals survive every hand-over
        _made.append(weakref.ref(self, _made.remove))

    @property
    def camera(self):
        """What the scene is seen by (`three_d/camera.py`): its `frame` is the 2D view, Manim's (`plot/camera.py`)."""
        from palladion.three_d.camera import camera_of
        return camera_of(self)

    # -- its theme (`theme.tokens`) ----------------------------------------------------------------
    @property
    def theme(self) -> Theme:
        """The theme it has at this line."""
        return self._tokens.now

    def set_theme(self, theme: Theme | None = None, **changes) -> Scene:
        """Another theme for all that names its tokens, or the one it has with some of it otherwise, `scene.set_theme(coat="#6a3357")`: from
        its first frame on, and after a play from this line on. `scene.animate.set_theme(NIGHT)` goes there over a time."""
        _guard_score("Scene.set_theme")
        if self._plays:
            self._at_line(self.animate.set_theme(theme, **changes), "scene.set_theme")
            return self
        theme = self._tokens.turned_into(theme, changes)
        self._tokens.given = True
        self._begins_with(theme)
        return self

    def _begins_with(self, theme: Theme) -> None:
        self._tokens.begins_with(theme)
        if not self._own_background:
            self.core.background = tuple(theme["background"])

    @property
    def animate(self):
        """`scene.play(scene.animate.set_theme(NIGHT), run_time=4)`: the scene goes over into another theme."""
        if "_look" not in self.__dict__:
            from .look import Look

            self._look = Look(self)
        return self._look.animate

    @property
    def lock_dir(self):
        return self._lock_dir

    @lock_dir.setter
    def lock_dir(self, value) -> None:
        """Fixed once a narration has read it: every narration of a scene reads one lock
        directory, the one the runner checks (another directory set again after is refused
        at its line; the same one again is not a change)."""
        if self._lock_read:
            if os.path.realpath(value) == os.path.realpath(self._lock_dir):
                return  # the directory the narrations read, as they named it
            raise ValueError(f"scene.lock_dir = {os.fspath(value)!r}: a narration of this scene has read its lock "
                             f"directory, {os.fspath(self._lock_dir)!r}; every narration of a scene reads one: set "
                             "lock_dir before the first narrate")
        self._explicit_lock = True
        self._lock_dir = value

    def _lock_dir_read(self):
        """The lock directory, for a narration: fixed from now on, as an absolute path (a
        later change of the working directory does not move it)."""
        if not self._lock_read:
            self._lock_dir, self._lock_read = Path(self._lock_dir).absolute(), True  # `..` kept: looked up as written
        return self._lock_dir

    def _rehearsing(self) -> bool:
        if self.rehearse is None:
            from palladion.narration.rehearsal import asked_for

            return asked_for()
        return bool(self.rehearse)

    def _lock_sources(self):
        """`(lock_dir, store)` as `_lock_dir_read()` and `blob_store` would give them, changing
        nothing: what a generated asset's declaration reads its binding from before it may still
        be refused. `_lock_sources_read` records them once it is not."""
        lock_dir = self._lock_dir if self._lock_read else Path(self._lock_dir).absolute()
        store = self._blob_store
        if store is None:
            from palladion_materializer.blobstore.local import BlobStore

            store = BlobStore.default()
        return lock_dir, store

    def _lock_sources_read(self, lock_dir, store) -> None:
        """Records what `_lock_sources` gave, as reading them through `_lock_dir_read()` and
        `blob_store` would have: the lock directory fixed, the store selected."""
        if not self._lock_read:
            self._lock_dir, self._lock_read = lock_dir, True
        if self._blob_store is None:
            self._blob_store = store

    @property
    def blob_store(self):
        if self._blob_store is None:
            from palladion_materializer.blobstore.local import BlobStore

            self._blob_store = BlobStore.default()
        return self._blob_store

    @blob_store.setter
    def blob_store(self, store) -> None:
        self._blob_store = store

    @property
    def selected_blob_store(self):
        """The store this scene selected (set through `blob_store`, or read by a narration's
        binding), else None, where C6's default rule applies. Reading it selects nothing and
        imports nothing (the runner reads it to know where blobs are checked)."""
        return self._blob_store

    @property
    def timeline(self) -> Item | None:
        """The root of the timeline tree. An edit of what it holds once it is set raises
        BASE_EDIT_AFTER_TIMELINE: no line of such a script is a moment of the film. In the play
        form, the `Sequential` of the plays and of the lines between them, in script order."""
        if self._plays:
            if self._play_root is None or len(self._play_root.items) != len(self._plays):
                from .animation import Sequential

                self._play_root = Sequential(*self._plays)
                self._play_root.site = self._plays[0]._play_site
                self._play_root._mark_played(self._play_root.site)
            return self._play_root
        return self._timeline

    @timeline.setter
    def timeline(self, item) -> None:
        _guard_score("Scene.timeline")
        if item is not None and not isinstance(item, Item):
            raise TypeError(f"scene.timeline is a Sequential, Parallel or animation, not {type(item).__name__}")
        if self._plays:
            _refuse_both(self._plays[0]._play_site, call_site(), played_first=True)
        if item is not None:
            from .animation import Sequential, _take_tree, played_again

            item = played_again(item, played=False)
            if item._delay is not None:
                item = Sequential(item)
            with delays.settled(item, self.core.frame):
                turn_to.beside(item, self.core)
            _take_tree(item)
        self._timeline = item

    @property
    def is_still(self) -> bool:
        """Whether it plays and waits for nothing so far: a picture, of which there is no video. A `scene.wait(1)` makes it a film."""
        from .later import lasts

        return self._timeline is None and not lasts(self)

    @property
    def root(self) -> Node:
        return self.core.root

    @property
    def frame_rate(self) -> Fraction:
        return self.core.frame_rate

    # -- the play form (root I1 as narrowed for build-time `play`; AD15's play-form rule) ----
    def play(self, *animations, run_time=None, rate_func=None, **kwargs) -> Item:
        """Append one item to the scene's `Sequential` timeline. Multiple arguments
        make a `Parallel`; `run_time` and `rate_func` override each animation's own.
        Returns what it appended, with the items as they were given to it, whose `.start` and `.end` later actions can
        hang from: `intro = scene.play(...)`, then `.at(intro.start + 1.2)`.
        A scene plays or sets `timeline`, never both (PLAY_AND_TIMELINE). An edit on a
        line after a play happens there, as a play of no length (`mobject.at_line`). An animation
        that has been played plays again."""
        _guard_score("Scene.play")  # before overriding even the first argument's length or rate
        from palladion.mobject.handle import Mobject

        from .animation import Animation, Parallel, Sequential, _length, played_again, refuse_passage

        self._require_active_script("play")  # before applying overrides to the arguments
        site = call_site()
        if self._timeline is not None:
            _refuse_both(site, None, played_first=False)
        if kwargs:
            name = next(iter(kwargs))
            raise TypeError(f"s.play({name}=...): play takes run_time= and rate_func=, which it sets on each "
                            f"animation; give {name} to the animation itself (`FadeIn(x, {name}=...)`, "
                            f"`AnimationGroup(..., {name}=...)`)")
        if not animations:
            raise ValueError("Called Scene.play with no animations")
        for a in animations:
            if isinstance(a, Mobject):
                raise TypeError(f"s.play({a!r}): play takes animations; to change {a!r}, write `{a!r}.animate.<method>(...)`")
            if not isinstance(a, Item):
                refuse_passage(a)
                raise TypeError(f"s.play takes animations, Sequential and Parallel, not {type(a).__name__}")
        seen: set = set()
        animations = [played_again(a, seen) for a in animations]
        for a in animations:
            if (run_time is not None or rate_func is not None) and not isinstance(a, Animation):
                given = "run_time=" if run_time is not None else "rate_func="
                inner = ", ".join(type(x).__name__ + "(...)" for x in getattr(a, "items", ()))
                form = "Succession" if isinstance(a, Sequential) else "AnimationGroup"
                raise TypeError(f"s.play({type(a).__name__}(...), {given}...): a {type(a).__name__} is a group of the "
                                f"timeline and takes no {given}; to scale it as one animation, write "
                                f"`s.play({form}({inner}), {given}...)`")
            if run_time is not None or rate_func is not None:
                a._guard_recording("play overrides")
        for a in animations:
            if run_time is not None:
                a.length = _length(run_time, "s.play(run_time=)")
            if rate_func is not None:
                a.rate_func = rate_func
            if hasattr(a, "_takes"):
                a.length  # noqa: B018 -- of a camera's move by its pace: what is wrong with that is said at this line
        item = animations[0] if len(animations) == 1 else Parallel(*animations)
        if item._delay is not None:
            item = Sequential(item)
        vars(item)["_a_play"] = True
        with delays.settled(item, self.core.frame):
            self._append(item, site)
        return item

    def wait(self, duration=1.0, stop_condition=None, **gone) -> Item:
        """Append a `Wait` to the same timeline as `play`, and return it.
        A `stop_condition` is Python asked each frame, which a package does not run: refused,
        naming its form."""
        _guard_score("Scene.wait")

        from .animation import Wait

        idioms.refuse_arguments("scene.wait", gone)
        self._require_active_script("wait")
        if stop_condition is not None:
            form = idioms.row("Scene", "wait_until").form
            raise DiagnosticError("MANIM_IDIOM", f"`scene.wait(stop_condition=...)`: {form}.", *call_site())
        if self._timeline is not None:
            _refuse_both(call_site(), None, played_first=False)
        item = Wait(duration)
        self._append(item, call_site())
        return item

    def _require_active_script(self, method: str) -> None:
        # Reinstalling a dropped hook here is too late: the arguments may
        # already contain a pose taken from the base rather than the last cut.
        if self._script is not None and plain_reads.HOOK[0] is not self._script:
            raise DiagnosticError(
                "PLAY_SCRIPT_ENDED",
                f"Scene.{method} cannot extend this script after hand-over (to_wire or run) "
                "or after another scene took over its reads. Its played poses are no longer available.",
                *call_site())

    def _at_line(self, item, call: str = "") -> None:
        """Plays `item`, what a line after a play does (`mobject.at_line`): the author's `call(...)`."""
        item.__dict__["_line"] = True
        if call:
            item.__dict__["_written_as"] = f"{call}(...)"
        self._append(item, call_site())

    def _append(self, item, site) -> None:
        from palladion.mobject.handle import take
        from palladion.timeline.animation import _take_tree
        from palladion.timeline.script_state import ScriptState

        if self._script is not None and self._script.facts.unlisted:
            from palladion.timeline.regroup import list_anew

            for named in list_anew(self._script, item):
                self._at_line(named)
        turn_to.beside(item, self.core)
        stack = [item]
        while stack:  # each item of the play names it: an edit of what it took says so
            it = stack.pop()
            it._mark_played(site)
            stack.extend(getattr(it, "items", ()))
            stack.extend(getattr(it, "animations", ()))
        _take_tree(item)
        if not self._plays:  # what is on screen plays too: an edit after this is the timeline's
            take([*self._handles, *self._effect_handles()], item)
        if self._script is None:
            self._script = ScriptState(self)
        if plain_reads.HOOK[0] is not self._script:  # this scene's script takes over: another's is dropped, named
            _drop_script(self, site)
        plain_reads.HOOK[0] = self._script  # this scene's script state answers reads from now on
        self._script.played(item)
        self._plays.append(item)
        if len(self._plays) == 1 and any(a.startswith("--at") for a in sys.argv[1:]):
            from palladion.runner.early import of

            self._early = of(self)
        if self._early is not None and not self._early.played(item):
            self._early = None

    def add(self, *mobjects) -> Scene:
        """Puts `mobjects` (each with its family; a collection's members) on screen from
        frame 0, painted in this order after what is there. As Manim's
        `restructure_mobjects(to_remove=mobjects)` before it appends them, what the scene
        holds loses the new families: a handle among them leaves (one added again moves
        to the top), and a collection holding one of them is dissolved into its other
        members, in its place; an owner is not dissolved (its node draws its members).
        The scene keeps the handles, so its root's children follow their families: now,
        and again at the hand-over."""
        from palladion.mobject.handle import family_nodes
        from palladion.plot.camera import CameraFrame

        mobjects = tuple(m for m in mobjects if not isinstance(m, CameraFrame))  # Manim's frame draws nothing (V7)
        if self._line_plays("add", mobjects):
            return self
        family_nodes(mobjects, "Scene.add")  # handles only, at the author's line
        # Manim's `add`: the foreground mobjects go back on top with them, after the list is
        # restructured without the families of all of them.
        if self._beside is not None and self._beside.add(self, mobjects):
            return self
        moved = [m for m in mobjects if not any(m is f for f in self._foreground)] + list(self._foreground)
        manim = self._manim.copy()
        manim.add(*mobjects)
        here, reached = _families(self._handles), []
        self._edit(_restructured(self._handles, _families(moved)) + moved, "Scene.add", reached=reached,
                   moved=[x for m in mobjects for x in drawn(m) if id(x) in here])
        manim.settle()
        self._manim = manim
        self._beside = _Beside.of(self, reached)
        return self

    # -- layers (Manim's `Scene` methods, ported from Manim CE 0.20.1, `scene/scene.py`) ----
    def bring_to_front(self, *mobjects) -> Scene:
        """Puts `mobjects` in front of the scene's other objects of their `z_index` (behind the
        foreground mobjects), as Manim's: an `add` again."""
        for m in mobjects:
            refuse_solids(m, "Scene.bring_to_front")
        if self._line_plays("bring_to_front", mobjects):
            return self
        self.add(*mobjects)
        _unsaid(mobjects, HELD)
        return self

    def bring_to_back(self, *mobjects) -> Scene:
        """Puts `mobjects`, in their order, at the bottom of the paint order: Manim's
        `remove` (out of the foreground too) and then a prepend. Its remove is by identity
        at the top level, as `remove`'s: a collection not on the lists that holds listed
        objects takes none of them off."""
        from palladion.mobject.handle import family_nodes

        family_nodes(mobjects, "Scene.bring_to_back")
        for m in mobjects:
            refuse_solids(m, "Scene.bring_to_back")
        if self._line_plays("bring_to_back", mobjects):
            return self
        gone = {id(m) for m in mobjects}  # by identity, as Manim's `remove`
        manim = self._manim.copy()
        manim.bring_to_back(*mobjects)
        self._edit(list(mobjects) + _restructured(self._handles, gone), "Scene.bring_to_back",
                   foreground=_restructured(self._foreground, gone), moved=mobjects)
        _unsaid(mobjects, HELD)
        manim.settle()
        self._manim = manim
        return self

    def add_foreground_mobjects(self, *mobjects) -> Scene:
        """Adds `mobjects` above everything of their `z_index`, staying there whatever is
        added or introduced later (Manim's foreground mobjects)."""
        for m in mobjects:
            refuse_solids(m, "Scene.add_foreground_mobjects")
        if self._line_plays("add_foreground_mobjects", mobjects):
            return self
        old, old_manim = list(self._foreground), self._manim
        self._foreground = [f for f in self._foreground if not any(f is m for m in mobjects)] + list(mobjects)
        self._manim = self._manim.copy()
        self._manim.foreground = [f for f in self._manim.foreground if not any(f is m for m in mobjects)] + \
            list(mobjects)
        try:
            return self.add(*mobjects)
        except BaseException:
            self._foreground, self._manim = old, old_manim
            raise

    def add_foreground_mobject(self, mobject) -> Scene:
        return self.add_foreground_mobjects(mobject)

    def remove_foreground_mobjects(self, *to_remove) -> Scene:
        """Takes `to_remove` (and their families) out of the foreground, a foreground
        collection holding one dissolving into its other members: they stay on screen
        where they are, as in Manim, which restructures its foreground list only."""
        if self._line_plays("remove_foreground_mobjects", to_remove):
            return self
        self._foreground = _restructured(self._foreground, _families(to_remove))
        manim = self._manim.copy()
        manim.foreground = manim.restructured(manim.foreground, manim.families(to_remove))
        manim.settle()
        self._manim = manim
        return self

    def remove_foreground_mobject(self, mobject) -> Scene:
        return self.remove_foreground_mobjects(mobject)

    @property
    def foreground_mobjects(self) -> list:
        return list(self._foreground) if self._script is None or plain_reads._OFF else self._script.facts.foreground()

    def remove(self, *mobjects) -> Scene:
        """Takes `mobjects` off the lists as Manim's `Scene.remove` does (its
        `restructure_mobjects` with `extract_families=False`, ported from Manim CE 0.20.1,
        `scene/scene.py`; licences and notice beside this file): by identity, a subject is
        taken off only where it is an entry of a list or held under one, and a collection
        whose family holds one is dissolved into its other members, in its place; a
        collection not on the lists that holds listed objects takes nothing off. An owner
        is not dissolved, a named difference (its node draws its members): it stays, and
        what is removed is pruned out of its tree with its family, so an alias of the
        removed branch stays in no owner's tree. Manim's own lists (`_ManimLists`) dissolve
        it as Manim does."""
        from palladion.plot.camera import CameraFrame

        mobjects = tuple(m for m in mobjects if not isinstance(m, CameraFrame))  # Manim's frame draws nothing (V7)
        if self._line_plays("remove", mobjects):
            return self
        gone = {id(m) for m in mobjects}  # the lists: by identity, as Manim's
        fam = _families(mobjects)  # an owner's tree: what is removed, with its family
        edits: list = []

        def take_out(owner) -> None:
            """Prunes the surviving graph's links to what is removed, following only links
            that survive, so a removed branch (reached through any alias) stays whole and
            reusable."""
            seen, stack = set(), [owner]
            while stack:
                h = stack.pop()
                if id(h) in seen:
                    continue
                seen.add(id(h))
                if any(id(m) in fam for m in h._submobjects):
                    edits.append((h, h._submobjects))
                stack.extend(m for m in h._submobjects if id(m) not in fam)

        manim = self._manim.copy()
        manim.remove(*mobjects)
        handles = _restructured(self._handles, gone, take_out)
        new_members = [(h, [m for m in old if id(m) not in fam]) for h, old in edits]
        manim.keep(h for h, _ in new_members)  # Manim's remove changes no member list
        # Manim restructures its foreground list the same way, in the same edit.
        self._edit(handles, "Scene.remove", new_members, foreground=_restructured(self._foreground, gone))
        manim.settle()
        self._manim = manim
        return self

    def replace(self, old_mobject, new_mobject) -> None:
        """Puts `new_mobject` where `old_mobject` is, as Manim's `Scene.replace` does
        (ported from Manim CE 0.20.1, `scene/scene.py`; licences and notice beside this
        file): each list visited (the scene's, then each member list it descends into)
        first loses `new_mobject`'s first occurrence if it holds it; then the list's own entries are
        searched, then each entry's members in full before the next entry's; the scene's
        list first, then the foreground list. The first slot found takes `new_mobject`.
        Nothing changes when it fails."""
        if old_mobject is None or new_mobject is None:
            raise ValueError("Specified mobjects cannot be None")
        if old_mobject is new_mobject:
            return
        if self._line_plays("replace", (old_mobject, new_mobject)):
            return
        edits: dict[int, tuple] = {}  # id(handle) -> (handle, its members as edited)

        def members(h) -> list:
            return list(edits[id(h)][1]) if id(h) in edits else list(h._submobjects)

        def search(entries: list, put) -> bool:
            at = next((i for i, e in enumerate(entries) if e is new_mobject), None)
            if at is not None:  # Manim's `list.remove`: its first occurrence
                entries = entries[:at] + entries[at + 1:]
                put(entries)
            for i, e in enumerate(entries):
                if e is old_mobject:
                    put(entries[:i] + [new_mobject] + entries[i + 1:])
                    return True
            for e in entries:
                if search(members(e), lambda new, e=e: edits.__setitem__(id(e), (e, new))):
                    return True
            return False

        manim = self._manim.copy()
        if not manim.replace(old_mobject, new_mobject):  # Manim raises here; its lists stay as they are
            manim = self._manim.copy()
        lists = {"handles": list(self._handles), "foreground": list(self._foreground)}

        def keep(name):
            return lambda new: lists.__setitem__(name, new)

        if not (search(lists["handles"], keep("handles")) or search(lists["foreground"], keep("foreground"))):
            raise ValueError(f"Could not find {old_mobject} in scene")
        manim.keep(h for h, _ in edits.values())  # the SDK's search edits these; Manim's has its own
        self._edit(lists["handles"], "Scene.replace", list(edits.values()), foreground=lists["foreground"])
        manim.settle()
        self._manim = manim

    def clear(self) -> Scene:
        """Takes everything off the scene, the foreground mobjects too."""
        if self._line_plays("clear", ()):
            return self
        self._edit([], "Scene.clear", foreground=[])
        manim = self._manim.copy()
        manim.mobjects, manim.foreground = [], []
        manim.settle()
        self._manim = manim
        return self

    def _line_plays(self, method: str, mobjects) -> bool:
        """An edit of the scene's lists: before the first play, of where the film starts, and this answers
        False. After one it happens at its line, as a play of no length that does it (True)."""
        if _IN_CALL and (call := _stepping.CALL.get()) is not None:
            call.refuse_scene_edit(method, mobjects)
        _guard_score(f"Scene.{method}")
        from palladion.shader.effects import refuse_as_object

        refuse_as_object(f"scene.{method}", mobjects)
        if not self._plays or plain_reads._OFF:
            return False
        self._require_active_script(method)
        if (item := self._list_item(method, mobjects)) is not None:
            self._at_line(item, f"scene.{method}")
        return True

    _LISTS = frozenset(("add", "remove", "replace", "clear", "bring_to_front", "bring_to_back", "add_foreground_mobjects",
                        "add_foreground_mobject", "remove_foreground_mobjects", "remove_foreground_mobject"))

    def _list_item(self, method: str, mobjects):
        """What `scene.<method>(*mobjects)` does at a moment of the timeline (`animation.add.listed`)."""
        from palladion.animation.add import listed

        if method == "clear":  # whatever the film has shown so far
            shown = [*self._handles, *(h for it in self._timeline_items() if hasattr(it, "mobjects")
                                       for h in (*it.mobjects, getattr(it, "target_mobject", None)) if h is not None)]
            mobjects = list({id(h): h for h in shown if h.node is not None or h._submobjects}.values())
        return listed(method, *mobjects)

    @property
    def _manim_list(self) -> list:
        """Manim's `scene.mobjects` (`_ManimLists`)."""
        return list(self._manim.mobjects)

    @property
    def _manim_foreground(self) -> list:
        """Manim's `scene.foreground_mobjects` (`_ManimLists`)."""
        return list(self._manim.foreground)

    def _edit(self, handles: list, what: str, members=(), *, foreground: list | None = None, moved=(),
              reached: list | None = None) -> Scene:
        """One edit of the scene: the handles' members (`members`, pairs of a handle and
        its new members), the scene's own handles and its foreground list (`foreground`,
        when given), applied together or not at all. What it moves in the order (`moved`)
        is where the list has it, whatever `set_order` said before."""
        old_handles, old_foreground, done = self._handles, self._foreground, []
        try:
            for h, new in members:
                old = h._submobjects
                h.submobjects = new
                done.append((h, old))  # journalled once it took: a refused edit changed nothing to undo
            self._handles = handles
            if foreground is not None:
                self._foreground = foreground
            self._sync_root(what, reached)
        except BaseException:
            self._handles, self._foreground = old_handles, old_foreground
            for h, old in reversed(done):
                h.submobjects = old
            raise
        _unsaid(moved)
        return self

    def _sync_root(self, what: str = "Scene.add", reached: list | None = None) -> None:
        from palladion.mobject.membership import settle

        self._beside = None
        self._placed = settle(self._handles, root=self.core.root, placed=self._placed, also=self._timeline_handles(),
                              what=what, reached=reached)

    def _effect_handles(self) -> list:
        """The effects of the camera, on or not at the script's line, and the textures they read."""
        return [h for at in self.__dict__.get("_effects", {}).values() for h in at.effect._with_textures()]

    def _timeline_handles(self) -> list:
        """What the timeline's items animate, and the groups given to animation groups
        (`AnimationGroup(group=...)`), which the compile writes too: all settled (and a lazy
        one resolved) at the hand-over, before any clip is written."""
        items = self._timeline_items()
        from palladion.mobject.handle import Mobject

        from .composition import AnimationGroup

        groups = [g for it in items if isinstance(it, AnimationGroup) and isinstance(g := it.group, Mobject)]
        return [m for it in items for m in it._handles()] + groups

    def materialize_tex(self, *equations) -> None:
        """Bind external equations in this scene before reading their concrete sizes."""
        _guard_score("Scene.materialize_tex")
        from palladion.tex.external import bind_scene

        if not all(vars(eq).get("_external_tex") for eq in equations):
            raise TypeError('materialize_tex takes external equations (engine="tex")')
        bind_scene(self, equations, compile_missing=True)

    def narrate(self, asset_id: str, text: str, *, key: str | None = None, **spec):
        """Declares a speech request (`spec` is the provider's: voice, model, ...) and
        returns its `Narration`, a timeline leaf. `key` labels it in the scene and is not
        part of the request."""
        from palladion.narration.narration import Narration

        self._unique(asset_id)
        n = Narration(self, asset_id, text, spec, key=key)
        self.narrations.append(n)
        self._declared.append(n)
        return n

    def image(self, /, asset_id: str, prompt: str, *, model="openai/gpt-image-2.6-flare", aspect=None, background=None, seed=None, references=(),
              tier="draft", quality=None, attempt_cap=None, **extra):
        """Declares a generated image request (C6's `palladion.requests/1`, kind `image`,
        provider openrouter) and returns its `GeneratedImage`: a handle, not a drawn node
        (`P.ImageMobject(image, height=5)` draws it, `P.ImagePaint(image)` paints with it). An unbound one carries C6's placeholder plate and does
        not stop the build. `references` are images of this scene or blob ids
        ("sha256:..."), each a `reference` input. `quality` (low, medium or high) is the
        final rendition's; the draft's is C6's. C6's validator refuses a request at this line.
        `.size` is the final rendition's declared size at either tier, so nothing moves when
        the author switches tier or an asset binds. `model`: this one or "openai/gpt-image-2.6-sunburst". Either costs about
        $0.02 a draft and up to $0.10 a final picture of high quality, and a cent for each reference.

        The spec written is the request's identity, so the rule that writes it is frozen:
        changing it later marks every asset bound under it stale. `aspect` is always written,
        the author's or else the scene's frame (pixel_width:pixel_height, reduced), so
        changing the scene's aspect marks stale every asset whose author gave none (intended:
        it would be regenerated anyway). `seed` and `background` are written only when given;
        a keyword not given leaves its key out, never null; any other keyword goes into the
        spec unchanged (C6 refuses one the model does not take). `tier`, `quality` and
        `attempt_cap` (`{"draft": n, "final": n}`, either optional) are outside the identity."""
        from palladion.generation.generation import GeneratedImage

        return GeneratedImage(self, asset_id, prompt, model=model, aspect=aspect, background=background, seed=seed,
                              references=references, tier=tier, quality=quality, attempt_cap=attempt_cap, **extra)

    def video(self, /, asset_id: str, prompt: str, *, duration_s, model="alibaba/wan-3.0", aspect=None, audio=False,
              seed=None, first=None, last=None, references=(), reference_video=None, tier="draft", resolution=None,
              attempt_cap=None, **extra):
        """Declares a generated video request (C6's `palladion.requests/1`, kind `video`,
        provider openrouter; `duration_s` whole seconds, 2 to 30) and returns its
        `GeneratedVideo`: a timeline leaf, placed like any leaf (an animation group or a
        wrapper that would absorb or retime it is refused), lasting `duration_s`
        rounded up to the frame grid whether or not it is bound. An unbound one carries
        C6's placeholder plate and does not stop the build. `references` are images or blob
        ids (`reference` inputs), `reference_video` a video of this scene or a blob id; C6's
        validator checks the combination at this line. `resolution` ("720p" or "1080p") is
        the final rendition's; `.size` is that final size at either tier, so nothing moves
        when the author switches tier or an asset binds.

        `first=` and `last=` (roles first_frame and last_frame; a last needs a first) each take
        `True`, a frame (`scene.frame`), a `GeneratedImage` of this scene or a blob id. `True`
        is the scene's frame just outside the clip: `first=True` the one before it starts
        (`scene.frame(asset_id, "start", -1)`), `last=True` the one after it ends (`"end", 0`),
        so neither shows the clip's own plate. With neither, the clip is text-only. A request
        conditioned on a frame within another clip waits for that clip to be bound (C6-D10);
        two clips each conditioned on a frame of the other are a ring, refused (condition
        forward only: B takes A's last frame, not A B's first). Refused at this line: a frame
        inside the clip's own span; at the hand-over, naming this line: an anchor that is no
        video on the timeline, a frame off the scene, and a ring the timeline proves.

        The spec written is the request's identity, so the rule that writes it is frozen:
        changing it later marks every asset bound under it stale. `aspect` and `audio` are
        always written, `aspect` the author's or else the scene's frame
        (pixel_width:pixel_height, reduced), so changing the scene's aspect marks stale every
        video whose author gave none (intended: it would be regenerated anyway). `seed` is
        written only when given; a keyword not given leaves its key out, never null; any
        other keyword goes into the spec unchanged (C6 refuses one the model does not take).
        `tier`, `resolution` and `attempt_cap` (`{"draft": n, "final": n}`, either optional)
        are outside the identity."""
        from palladion.generation.generation import GeneratedVideo

        return GeneratedVideo(self, asset_id, prompt, duration_s=duration_s, model=model, aspect=aspect, audio=audio,
                              seed=seed, first=first, last=last, references=references,
                              reference_video=reference_video, tier=tier, resolution=resolution,
                              attempt_cap=attempt_cap, **extra)

    def person(self, asset_id: str, words: str | None = None, **more):
        """Asks for a person by what they are: `scene.person("clerk", "a tall clerk of thirty in a grey suit", height=1.85)`, who
        acts as `P.Figure(clerk)`. One who returns in other scenes is declared for the whole film: `P.project.person(...)`.
        The same one changed is another: `P.project.person("clerk-winter", "in a long grey coat", based_on=clerk)`.
        The other arguments are `thing`'s."""
        from palladion.assets import Asset

        return Asset(self, "person", asset_id, words, **more)

    def creature(self, asset_id: str, words: str | None = None, **more):
        """Asks for an animal, or a being of fancy, by what it is: `scene.creature("heron", "a grey heron", body="bird",
        height=.95)`, which acts as `P.Figure(heron)`. `body`: "four-legged", "bird" (long neck and legs), "songbird" (short
        ones: a sparrow, an owl, a bat), "upright", "fish" or "snake", which its stand-in acts with before it is there. `wings=2`:
        what opens its wings and flies, a bird, a bat or a dragon alike. The other arguments are `thing`'s."""
        from palladion.assets import Asset

        return Asset(self, "creature", asset_id, words, **more)

    def thing(self, asset_id: str, words: str | None = None, **more):
        """Asks for a thing by what it is, and gives a `P.Asset`, which goes where a file goes:

            kettle = scene.thing("kettle", "an old cream enamel kettle, chipped at the spout", width=.24)
            scene.add(P.Model(kettle).shift(...))

        One of `height`, `width` and `depth`, in metres, is met exactly, and the other two sides are a guess until it is there;
        `size=(width, depth, height)` is the room that it is to fit into, which it never outgrows and touches on one side. It stands on its
        `origin`, "ground", or "middle", "top" or the name of a part or a place for what hangs, and looks to -y; `front="spout"` says
        which side that is. `places={"hook": (0, 0, .3)}` are points that something hangs on, and `made_of="enamel"` says what it is of.
        What is made from words or a picture comes as one piece: what moves by itself is a thing of its own. Of a `mesh` or a piece from
        a `library`, `parts=("lid", "knob")` are the nodes that are moved or coloured by their names, and `made_of={"kettle": "enamel",
        "knob": "wood"}` tells them apart.

        `references`: pictures to go by. `picture`: the picture itself, and nothing is drawn; `mesh`: a GLB or glTF file that you have,
        or `library="polyhaven/ArmChair_01"` a finished piece by its name there, and nothing is made but mended and fitted; `turned=90` says that it looks so many degrees to its left of the front. `based_on`:
        another one that this is a state of, `"dented on one side", based_on=kettle`: what isn't said is as that one has it.
        `style`: a sentence on how it looks, in place of a photograph's. `near`: how near a camera comes, in metres, from which
        follows how fine it is; or `limits={"triangles": 60000, "picture": 2048}`, which one near the camera has when nothing is
        said. `takes`: how many pictures there are to choose from, 4 (3 at the final tier, which tries no more) and with a `seed` 1;
        `seed`, `tier` and `attempt_cap` as an image has them."""
        from palladion.assets import Asset

        return Asset(self, "thing", asset_id, words, **more)

    def frame(self, anchor, edge: str = "start", offset: int = 0):
        """A frame of this scene for conditioning a generated request (`first=`, `last=`, or an
        image's `references=`): `offset` whole frames from the `edge` ("start" or "end") of the
        anchor clip's span, which is half-open, so `("start", -1)` is the frame before the
        clip, `("end", -1)` its last frame and `("end", 0)` the frame after it. `anchor` is a
        generated video of this scene or its asset id (it may be declared later in the script);
        narrations and other items are not anchors. The daemon resolves it after the solve; it
        is outside the request's identity, so moving it changes no request."""
        from palladion.generation.generation import ConditioningFrame

        return ConditioningFrame(self, anchor, edge, offset)

    def add_sound(self, sound_file, time_offset=0, gain=None, *, at=None) -> None:
        """A sound effect: `sound_file`, a path from the script's directory, is heard from the current point of the
        script, or from `at`, plus `time_offset` seconds, which may be negative (so that a sound's hit, not its first
        sample, meets the event). `gain` is in dB, from -100 to 40, as `P.Music`'s `gain_db`.

        `at` is what an item's `.at()` takes, `fade.start`, `fade.end - .1`, `voice.cue("falls")`, seconds of the
        scene, or an item for its start; a scene with a declared timeline has no current point, so it says one. The
        sound goes along when an edit moves that. It is there exactly: it waits for nothing, nothing waits for it, and
        it may sound over other sounds, speech and the cut to a film's next shot. It adds no time to the scene."""
        from palladion.sound import Sound, sound_path

        from .animation import TimePoint, _point, _seconds

        _guard_score("Scene.add_sound")
        path = sound_path(sound_file, "add_sound's first argument")
        gain = 0. if gain is None else gain
        if isinstance(gain, bool) or not isinstance(gain, (int, float)) or not -100 <= gain <= 40:
            raise ValueError(f"add_sound({path!r}): gain is a number of decibels from -100 to 40, not {gain!r}")
        if isinstance(time_offset, bool) or not isinstance(time_offset, (int, float, Fraction)):
            raise TypeError(f"add_sound({path!r}): time_offset is a number of seconds, not {time_offset!r}")
        _seconds(abs(time_offset), f"add_sound({path!r}): time_offset")
        if isinstance(at, Item):
            at = at.start
        elif at is not None:
            _point(at, None, f"add_sound({path!r}, at=)")
        elif self._plays:
            at = TimePoint(self._plays[-1], "end")
        self.blob_store  # selected here, as by a narration, so the run looks for the file where this puts it
        self._sounds.append(Sound(path, at, time_offset, float(gain), call_site()))

    def claim(self, says: str, kind: str, *, about=None, source=None, model=None, valid_for=None, outside=None, value=None,
              unit=None, checked=None, changed=None) -> None:
        """Something that a viewer will take as true, and how it is known:
        `scene.claim("The aurora stands on this oval tonight.", "computed", model="T96, IGRF-14", about=oval, changed="height x 2.5")`.

        `kind` is "measured", "computed", "interpolated" (staged between two measured ends), "staged", "not established" or
        "left out" (really there, and not shown), as the thing is before what the film changes. `source`: a name or a
        `P.Source`, or a list of them. `model`: what computed it, `valid_for` the range in which that is good and `outside`
        where this film leaves that range. `value` and its `unit`; `checked`, the check that was made and its figure.
        `changed`: what the film alters on purpose, and by how much, one or a list. `about` is what shows it: something of
        the scene, a list, or a column of rows or of a field, `rows["depth"]`. One thing may stand on two grounds, its place computed and its look staged:
        two claims about it.

        The storyboard lists the claims, a measured or a computed one without a source or a model first. Nothing drawn
        depends on them, and nobody but a reviewer judges them."""
        from palladion import claims

        _guard_score("Scene.claim")
        claims.claim(self, says, kind, about=about, source=source, model=model, valid_for=valid_for, outside=outside,
                     value=value, unit=unit, checked=checked, changed=changed)

    def sources(self) -> list:
        """The `P.Source`s of what has been claimed and of the data and pictures made so far, each once, for the film's credits:
        `P.Text("\n".join(s.name for s in scene.sources()))`."""
        from palladion import claims

        return claims.sources(self)

    def _unique(self, asset_id: str) -> None:
        """Asset ids are unique across every kind of request in a scene: a second one is C6's
        MANIFEST_INVALID, raised at the author's line (the runner's diagnostic exit)."""
        _guard_score("the scene's asset declarations")
        if any(d.asset_id == asset_id for d in self._declared):
            from palladion.generation.generation import RequestRefused

            file, line = call_site()
            raise RequestRefused("MANIFEST_INVALID", f"asset {asset_id!r} is declared twice in this scene: an id "
                                 "names one request of any kind: give each its own id", file, line)

    @property
    def requests(self) -> list[dict]:
        """The scene's requests of every kind (speech, image, video), in declaration order,
        for the request manifest (C1 FD3; C6-D6)."""
        return [d.request for d in self._declared]

    def _check_requests(self) -> None:
        """Called by the runner as it writes the request manifest (before anything is built or
        bought): warns at the declaring lines of what the requests would buy for nothing, or
        bind with a caveat (`generation.check_requests`)."""
        if self.generated:
            from palladion.generation.generation import check_requests

            check_requests(self)

    @property
    def speech_requests(self) -> list[dict]:
        """The scene's speech requests: `requests`' speech view."""
        return [n.request for n in self.narrations]

    @property
    def unbound(self) -> list[str]:
        """Ids of the speech requests the lock directory does not bind, or binds to a
        blob that is not honoured (C6-D7: approval and local blob)."""
        return [n.asset_id for n in self.narrations if not n.bound]

    def to_wire(self, *, for_build: bool = False, at=None, last: bool = False) -> bytes:
        """The scene's wire. `for_build=True` (the runner's build): a compile whose order the
        build's solve must give and that finds no solver to answer is refused
        (`solve.NoSolverAnswered`), where a compile for a test answers from the tree.
        Only the build materializes missing external TeX at hand-over.
        This ends the active play script. Serializing again is fine; append
        all plays and waits before the first hand-over.
        `at` (a `Fraction` of seconds) asks for the wire of the frame on screen then and
        nothing else, sooner (`timeline/oneframe.py`). What refuses or warns is left to the
        whole wire, and what the script gives once (its random draws, a take of `bake.provide`,
        the edits it is warned of) is spent: ask in a copy of the process (`runner/first.py`).
        `last=True`, of such a copy: nothing asks the scene for anything after it, so it is not put
        back as it was."""
        with scene_scope(self):
            return self._to_wire(for_build=for_build, at=at, **({"last": True} if last else {}))

    def _to_wire(self, *, for_build: bool = False, at=None, last: bool = False) -> bytes:
        self._refuse_incomplete()
        self._run_construct()
        from palladion.layout.fitting import refuse_misfits
        from palladion.layout.moving_in import check_timeline
        from .script_state import follow_timeline
        try:
            # the hand-over and the compile read bases, never the script's state
            with self._held_still(), plain_reads.Off(), delays.settled(self.timeline, self.core.frame):
                refuse_misfits(lambda: [*self._handles, *self._timeline_handles()])
                if self._timeline is not None:
                    check_timeline(self)
                    follow_timeline(self)
                return self._handed_over(for_build=for_build, at=at, last=last)
        finally:  # the script is over: another scene's reads are its own
            self._let_script_go()

    @contextlib.contextmanager
    def _held_still(self):
        """A script that plays and waits for nothing is a picture, as in Manim: the scene it hands over lasts one frame,
        which is the first frame of the same script with a wait at its end."""
        if not self.is_still or self._sounds:  # a sound has no time to be heard in: the compile says so
            yield
            return
        from .animation import Wait

        frame = Wait(1 / self.frame_rate)
        frame._mark_played(self._plays[0]._play_site if self._plays else self._made_site)
        plays, self._plays, self._play_root = self._plays, [*self._plays, frame], None
        try:
            yield
        finally:
            self._plays, self._play_root = plays, None

    def _handed_over(self, *, for_build: bool, at=None, last: bool = False) -> bytes:
        from palladion.narration.narration import MalformedLockEntry, UnboundSpeech

        shares = assets.project.shown() if (assets := sys.modules.get("palladion.assets")) is not None else []
        malformed = [d for d in [*self._declared, *shares] if d.malformed is not None]
        if malformed:
            raise MalformedLockEntry(malformed)
        unbound = [n for n in self.narrations if n.entry is None]
        if unbound:
            raise UnboundSpeech(unbound)
        rejected = [g for g in [*self.generated, *shares] if g.rejected]
        if rejected:  # an unbound image or video does not stop the build; an unhonoured entry does
            from palladion.generation.generation import RejectedAssetBlob

            raise RejectedAssetBlob(rejected)
        from palladion.mobject import edits
        from palladion.mobject.handle import emitting

        from .compile import wire

        if at is None:
            edits.check(self)  # names a base edit made after an animation of its family that the timeline plays

        from palladion.morph.matching import COMPILE

        adopted: list = []
        compiling = COMPILE.set(object())  # a matching transform's shape maps: once per compile
        try:
            self._hand_over(adopted, for_build=for_build)
            with emitting():
                out = wire(self, for_build=for_build, at=at, last=last)
        except BaseException as e:  # a failed compile changes nothing: what this hand-over adopted is let go
            for err in self._let_go(adopted):
                e.add_note(f"and undoing an adoption after it failed raised {err!r}")
            raise
        finally:
            COMPILE.reset(compiling)
        for item in adopted:  # kept: an adoption's undo is for a compile that fails
            item.__dict__.pop("_layout_undo", None)
            item.__dict__.pop("_members_before", None)
        if not last:
            edits.handed_over(self)
        return out

    # -- Manim's scene class: `construct` as the body, run at the hand-over -----------------
    def __init_subclass__(cls, **kwargs) -> None:
        """A subclass's `construct` (Manim's body of a scene) notes that it ran, so the
        hand-over runs it once, and only where it did not run (`_run_construct`)."""
        super().__init_subclass__(**kwargs)
        fn = cls.__dict__.get("construct")
        if callable(fn) and not getattr(fn, "_palladion_construct", False):
            @functools.wraps(fn)
            def construct(self, *args, **kw):
                self.__dict__["_constructed"] = True  # first: a body that raises has still run
                try:
                    with scene_scope(self, constructing=True):  # also covers a manual construct()
                        return fn(self, *args, **kw)
                except BaseException as e:
                    self._construct_failed(e)
                    raise

            construct._palladion_construct = True
            cls.construct = construct

    def _run_construct(self) -> None:
        """Manim's render of a scene class: `setup()`, `construct()`, `tear_down()`, each the
        subclass's where it defines one, run once at the first hand-over of a scene whose
        `construct` has not run. Beside an assigned timeline the body could not run without
        playing into it, and it is never dropped: refused (CONSTRUCT_NOT_RUN)."""
        cls = type(self)
        if not callable(getattr(cls, "construct", None)) or self.__dict__.get("_constructed"):
            return
        if self._timeline is not None:
            file, line = call_site()
            body = cls.construct.__wrapped__ if hasattr(cls.construct, "__wrapped__") else cls.construct
            code = getattr(body, "__code__", None)
            at = f" at {_short(code.co_filename)}:{code.co_firstlineno}" if code is not None else ""
            raise DiagnosticError(
                "CONSTRUCT_NOT_RUN",
                f"{cls.__name__} defines construct(){at}, and the scene handed over has a timeline set "
                "(scene.timeline = ...): construct is Manim's body of the scene, which the hand-over runs where "
                "it has not run, and beside a timeline it would play into it. Write the scene in one form: put "
                "its plays in construct and set no timeline, or build the timeline and rename construct",
                file, line)
        with scene_scope(self, constructing=True):
            for name in ("setup", "construct", "tear_down"):
                hook = getattr(cls, name, None)
                if name == "construct" or callable(hook) and name in _defined_below(cls, name):
                    try:
                        getattr(self, name)()
                    except BaseException as e:
                        self.__dict__["_constructed"] = True  # a setup that raises has run its part too
                        self._construct_failed(e, name)
                        raise

    def _construct_failed(self, e: BaseException, name: str = "construct") -> None:
        """A body (or its setup or tear_down) that raised: the scene holds only what it did
        before the raise, so it is refused for export (`_refuse_incomplete`), and its script
        state answers no read after this (nothing hands it over)."""
        if "_construct_raised" not in self.__dict__:
            site = None
            tb = e.__traceback__
            while tb is not None:  # the author's line that raised: the innermost frame of the body's file
                if not _internal(tb.tb_frame.f_code.co_filename):
                    site = (tb.tb_frame.f_code.co_filename, tb.tb_lineno)
                tb = tb.tb_next
            self.__dict__["_construct_raised"] = (name, type(e).__name__, str(e).split("\n", 1)[0], site)
        self._let_script_go()

    def _let_script_go(self) -> None:
        """This scene's script state answers no further read (a body that raised, a run that
        stops before the hand-over)."""
        if self._script is not None and plain_reads.HOOK[0] is self._script:
            plain_reads.HOOK[0] = None

    def _refuse_incomplete(self) -> None:
        failed = self.__dict__.get("_construct_raised")
        if failed is None:
            return
        name, kind, said, site = failed
        file, line = call_site()
        at = f" at {_short(site[0])}:{site[1]}" if site is not None else ""
        raise DiagnosticError(
            "CONSTRUCT_INCOMPLETE",
            f"{type(self).__name__}.{name}() raised{at} ({kind}: {said}), so this scene holds only what its body did "
            "before the raise; it is not run again, which would repeat its plays and edits. Fix what raised and build "
            f"a new {type(self).__name__}", file, line)

    def _let_go(self, adopted: list) -> list:
        """Undoes every adoption of a failed hand-over, latest first, each whatever an
        earlier one raised; returns what they raised, for the compile's own error."""
        from palladion.mobject.handle import settling

        errors = []
        with settling():
            for item in reversed(adopted):
                try:
                    item._unadopt()
                except Exception as err:
                    errors.append(err)
            if adopted:
                self._sync_root()
        return errors

    def _hand_over(self, adopted: list | None = None, *, for_build: bool = False) -> None:
        """Declares the members every item of the timeline needs (`Item._members_needed`),
        settles the scene's tree (every owner's members and the root's children, from
        the handles as they stand now), then what a handle leaves until it is needed (a
        typeset node's centring on its ink box), for every handle the scene was given
        or the timeline names and every owner whose node is emitted above one (`_emitted`:
        a part introduced alone hands its whole over, as adding the whole would); then
        refuses a depth an in-world plane would not draw, over the same handles."""
        from palladion.mobject.effects import tie
        from palladion.mobject.embed import refuse_off_plane
        from palladion.mobject.handle import settling
        from palladion.mobject.membership import reachable
        from palladion.mobject.spin import stand_apart

        from palladion.mobject import inset
        from palladion.mobject.world import wanted

        from . import whole

        whole.begin(self)
        layers = wanted(self)
        if layers:
            from palladion.mobject.planes import grounds

            there = set(map(id, reachable(list(self._handles))))  # a move that names one has not put it there
            self._handles[:0] = [g for g in grounds(reachable([*self._handles, *self._timeline_handles()]), self) if id(g) not in there]
        camera = self.camera if layers else self.__dict__.get("_camera_handle")
        if camera is not None:
            camera._begin(layers)
        if camera is not None and camera._posed and not any(m is camera for m in self._handles):
            self._handles.append(camera)  # there from the first frame, as the scene's own camera is
        views = inset.settle(self, layers)
        from palladion.mobject.cuts import standing

        self._handles += standing(self._handles, self._timeline_handles())  # as is what cuts from where it stands
        if (sky := self.__dict__.get("sky")) is not None:
            from palladion.three_d.sky import Sky

            if isinstance(sky, Sky) and not any(m is sky for m in self._handles):  # else it is an author's own `self.sky`
                self._handles.insert(0, sky)
            if (stand := getattr(sky, "_stand", None)) is not None:
                stand(self.camera)
        with settling():
            if "palladion.tex.external" in sys.modules:
                from palladion.tex.external import prepare

                prepare(self, [*self._handles, *self._timeline_handles()], for_build=for_build)
            on_scene = frozenset(id(h) for h in reachable(list(self._handles)))
            for item in self._timeline_items():
                adopt = getattr(item, "_adopt", None)
                if adopt is not None:
                    fresh = item._adopted is None
                    adopt(on_scene)
                    if fresh and item._adopted is not None and adopted is not None:
                        adopted.append(item)
            # decided once, from the whole timeline, before any item prepares: each handle is
            # declared before its members are read, so a view's members are its handle's now
            stack = [h for item in self._timeline_items() for h in item._members_needed()][::-1]
            seen: set[int] = set()
            while stack:
                m = stack.pop()
                if id(m) in seen:
                    continue
                seen.add(id(m))
                declare = getattr(m, "_resolve_for_view", None)
                if declare is not None:
                    declare()
                stack.extend(m._placed_members()[::-1])
            self._sync_root()
            handles = _emitted(list(self._handles) + self._timeline_handles())
            for m in handles:
                m._hand_over()
            stand_apart(handles, self._timeline_items())
            for m in handles:
                if (seen := getattr(m, "_seen_by", None)) is not None:  # words that face the camera
                    seen(inset.faced(m, views, camera if camera is not None and camera._posed else None))
            from .lens import prepare_items

            prepare_items(self._timeline_items())
            handles = _emitted(list(self._handles) + self._timeline_handles())  # with what a prepare declared
            for m in handles:
                if "_casts" in m.__dict__:
                    tie(m)
            from palladion.three_d.finish import hand_over

            hand_over(self, camera)
        for m in handles:
            refuse_off_plane(m)

    def _timeline_items(self) -> list:
        """The timeline's items in authored order (preorder, left to right): the order the
        hand-over applies adoptions in."""
        from .animation import held

        out, items = [], [self.timeline] if self.timeline is not None else []
        while items:
            it = items.pop()
            out.append(it)
            items.extend(reversed(held(it)))
        return out

    def write_wire(self, path) -> None:
        """Writes the scene's wire to `path` for a build (`pld-ir build`, here or on another
        host): compiled as the runner's build compiles it (`to_wire(for_build=True)`), so a
        compile whose order or checks need the build's solve and finds no solver is refused
        (`solve.NoSolverAnswered`), not written unchecked. `to_wire()` is the inspection path."""
        data = self.to_wire(for_build=True)
        fd, tmp = tempfile.mkstemp(prefix=Path(path).name + ".", suffix=".tmp", dir=Path(path).parent)
        try:
            with os.fdopen(fd, "wb") as f:
                f.write(data)
            os.replace(tmp, path)
        except BaseException:
            Path(tmp).unlink(missing_ok=True)
            raise


SCRIPT_DROPPED = "SCENE_SCRIPT_DROPPED"


class ScriptDroppedWarning(UserWarning):
    """SCENE_SCRIPT_DROPPED: `code`, and the message."""

    def __init__(self, message: str):
        self.code, self.text = SCRIPT_DROPPED, message
        super().__init__(message)  # the args rebuild it (`type(w)(*w.args)`, as pytest-xdist does)

    def __str__(self) -> str:
        return f"{self.code}: {self.text}"


def _drop_script(new, site=None) -> None:
    """Clears the play form's script state as `new` is made, or (`site`, the line of a play
    of `new`) as `new`'s script takes over the reads at that play. Where a scene that played
    and was not handed over still answers reads (`plain_reads.HOOK`), its reads after this
    line answer the bases, not where its plays leave its objects: named once, at that line."""
    from palladion.ir.diagnostics import warn_at

    state = plain_reads.HOOK[0]
    plain_reads.HOOK[0] = None
    first = state._scene() if state is not None else None
    if first is None or first is new:
        return
    file, line = new._made_site if site is None else site
    made = getattr(first, "_made_site", None)
    at = f" made at {_short(made[0])}:{made[1]}" if made is not None and made[1] > 0 else ""
    played = first._plays[0]._play_site if first._plays else None
    play = f", which plays from {_short(played[0])}:{played[1]}" if played is not None and played[1] > 0 else ""
    if site is None:
        what = f"a {type(new).__name__} is made"
    else:
        mine = getattr(new, "_made_site", None)
        of = f" made at {_short(mine[0])}:{mine[1]}" if mine is not None and mine[1] > 0 else ""
        what = f"a play of the {type(new).__name__}{of} takes the script's reads"
    message = (f"{what} while the {type(first).__name__}{at}{play} has played and was not "
               f"handed over: from here, a plain read of that scene's objects answers where they are before its "
               f"timeline, not where its plays leave them, as one scene's script is read at a time. Build one scene "
               f"per script, or hand the first over (first.to_wire(), or run it) before making the next")
    warn_at(ScriptDroppedWarning(message), file, line)


def run_construct(scene) -> bool:
    """Runs the body of a scene class (Manim's `construct`, with `setup` and `tear_down`)
    where it has not run, as the hand-over does: True when it ran. The runner's, before
    anything of its run reads what the scene declares; not the author's (not exported). A
    body that raised before (a run of the same scene again) is refused here
    (CONSTRUCT_INCOMPLETE), before anything publishes what it declared as complete."""
    if not isinstance(scene, Scene):
        return False
    if scene.__dict__.get("_constructed"):
        scene._refuse_incomplete()
        return False
    scene._run_construct()
    return bool(scene.__dict__.get("_constructed"))


def let_script_go(scene) -> None:
    """Has a play-form scene's script state answer no further read: the runner's, for a run
    that stops before the hand-over (not the author's; not exported)."""
    if isinstance(scene, Scene):
        scene._let_script_go()


def _short(file: str) -> str:
    return file.rsplit("/", 1)[-1]


def _defined_below(cls, name: str) -> set:
    """`{name}` when a class below `Scene` in `cls`'s MRO defines `name`, else empty."""
    for b in cls.__mro__:
        if b is Scene:
            return set()
        if name in b.__dict__:
            return {name}
    return set()


def _refuse_both(first, second, *, played_first: bool) -> None:
    """PLAY_AND_TIMELINE: a scene that plays and sets `timeline` (either first)."""
    file, line = second if second is not None else call_site()
    if played_first:
        what = (f"scene.timeline is set after the scene played (its first play at {_short(first[0])}:{first[1]})")
    else:
        what = "s.play(...) or s.wait(...) is called on a scene whose timeline is set (scene.timeline = ...)"
    raise DiagnosticError(
        "PLAY_AND_TIMELINE",
        f"{what}: the plays are the timeline's root, in script order, and an assigned tree is another root. Write "
        "the scene in one form: every animation through s.play(...) and s.wait(...) in order, or one tree set as "
        "scene.timeline", file, line)


# Manim's `play`, `wait`, scene updaters and the rest of its stateful scene: each raises
# MANIM_IDIOM, naming the timeline form (compat/).
idioms.install(Scene, "Scene")

__all__ = ["Scene"]


def _unsaid(mobjects, *more) -> None:
    for x in (x for m in mobjects for x in drawn(m)):
        for name in ("_order_said", *more):
            x.node.__dict__.pop(name, None)


def _families(mobjects) -> set[int]:
    return {id(f) for m in mobjects for f in m.get_family()}


class _Beside:
    """What an `add` left settled, so that the next one costs what it adds and not what the scene holds.

    An `add` of handles that share nothing with what the scene holds, neither a handle nor a node, changes nothing
    of that: no collection is dissolved, and the root's children stay and get the new ones after them. This is so
    while what the scene holds is as it was left: `_set_members` tells of a change (`handle.CHANGED`) of every handle
    whose members are its own list (`membership.followed`), the others are asked, and a glance at the end of the
    root's children tells of a node put there or taken away. Anything else goes the long way, which looks at
    everything, refuses what is to be refused, and leaves a new one of these."""

    __slots__ = ("known", "asked", "changed", "at", "children", "last")

    def __init__(self):
        self.known: set = set()  # the ids of the handles the scene reaches: alive while this holds
        self.asked: list = []  # (a handle whose changes nothing tells of, what it placed)

    @staticmethod
    def of(scene, reached: list) -> _Beside | None:
        manim = scene._manim
        if (scene._timeline is not None or scene._plays or scene._foreground or manim.foreground or manim.members
                or len(manim.mobjects) != len(scene._handles)
                or not all(a is b for a, b in zip(manim.mobjects, scene._handles, strict=True))
                or any(map(_external, reached))):
            return None
        out = _Beside()
        out.take(scene, reached)
        return out

    def take(self, scene, reached: list) -> None:
        from palladion.mobject.handle import CHANGED
        from palladion.mobject.membership import followed

        self.known.update(map(id, reached))
        self.asked += [(h, list(h._placed_members())) for h in reached if not followed(h)]
        children = scene.core.root.children
        self.changed, self.at = CHANGED[0], len(CHANGED[0])
        self.children, self.last = len(children), children[-1] if children else None

    def holds(self, scene) -> bool:
        from palladion.mobject.handle import CHANGED

        children = scene.core.root.children
        return (scene._timeline is None and not scene._plays and not scene._foreground and self.changed is CHANGED[0]
                and self.known.isdisjoint(self.changed[self.at:]) and len(children) == self.children
                and (not children or children[-1] is self.last)
                and all([h._placed_members() == placed for h, placed in self.asked]))

    def add(self, scene, mobjects: tuple) -> bool:
        """Whether `mobjects` went on `scene` beside what it holds; if not, nothing changed."""
        from palladion.mobject.membership import reachable, settle

        try:
            if not self.holds(scene):
                return False
            reached = reachable(mobjects)
            nodes = {id(h.node) for h in reached if h.node is not None}
            if not self.known.isdisjoint(map(id, reached)) or any(  # or a node of them is on the root, or under what is
                    [_external(h) or h.node is not None and h.node.parent is not None and id(h.node.parent) not in nodes
                     for h in reached]):
                return False
            placed = settle(mobjects, root=scene.core.root, what="Scene.add", beside=True)
        except Exception:  # said by the long way, which looks at everything
            return False
        scene._handles.extend(mobjects)
        scene._manim.mobjects.extend(mobjects)
        scene._placed |= placed
        self.take(scene, reached)
        return True


def _external(h) -> bool:
    """Whether `h` is an equation of an external TeX or of its glyphs, whose page every look at its family checks."""
    return bool((getattr(h, "_equation", None) or h).__dict__.get("_external_tex"))


class _ManimLists:
    """Manim's own `scene.mobjects`, `scene.foreground_mobjects` and the members its
    `Scene.replace` edits, as the script's `add`, `remove`, `replace` and the rest before
    the timeline leave them (ported from Manim CE 0.20.1, `scene/scene.py`; licences and
    notice beside this file). It answers Manim's ownership questions only (the owners'
    table seeds its model with it), so it is kept apart from the SDK's drawing lists:
    Manim dissolves an owner the SDK keeps whole, appends the foreground again on every
    `add` (one foreground mobject added is on the list twice), removes by identity, and
    searches its own lists to replace. Members are the handles' own, except those Manim's
    replace edited, or the SDK edited where Manim's did not (`members`): those are kept
    here, and the author's later edits of the handle's members (`add`, `add_to_back`,
    `insert`, `remove`: the handle's `_member_log`) are made on them as Manim makes them.
    Any other edit of such a handle's members cannot be followed: `unfollowed` names the
    handle (the owners' table refuses then)."""

    def __init__(self):
        self.mobjects: list = []
        self.foreground: list = []
        # id(owner) -> (owner, its members as kept, its `_member_log`'s length when kept; None
        # until the scene's edit that kept it is done, `settle`)
        self.members: dict[int, tuple] = {}
        self.unfollowed: dict[int, object] = {}

    def copy(self) -> _ManimLists:
        out = _ManimLists()
        out.mobjects, out.foreground, out.members = list(self.mobjects), list(self.foreground), dict(self.members)
        out.unfollowed = dict(self.unfollowed)
        return out

    def rebound(self, new: dict) -> _ManimLists:
        """These lists with `new[id(h)]` for each handle `h` it names."""
        out = self.copy()
        out.mobjects, out.foreground = ([new.get(id(h), h) for h in hs] for hs in (self.mobjects, self.foreground))
        out.members = {id(new.get(k, h)): (new.get(k, h), tuple(new.get(id(m), m) for m in ms), since)
                       for k, (h, ms, since) in self.members.items()}
        return out

    def keep(self, handles) -> None:
        """The SDK is about to edit `handles`' members where Manim does not: Manim's stay
        as they are now."""
        for h in handles:
            self.members[id(h)] = (h, tuple(self.of(h)), None)

    def settle(self) -> None:
        """The scene's edit is done: the author's edits of a kept handle's members from here
        on are followed (`of`)."""
        for key, (h, members, since) in list(self.members.items()):
            if since is None:
                self.members[key] = (h, members, len(h.__dict__.setdefault("_member_log", [])))

    def of(self, h) -> list:
        got = self.members.get(id(h))
        if got is None:
            return list(h._submobjects)
        members, since = list(got[1]), got[2]
        log = h.__dict__.get("_member_log", ()) if since is not None else ()
        if since is None or len(log) <= since:
            return members
        from palladion.mobject import manim_math as mm
        from palladion.mobject.handle import _without

        for op in log[since:]:
            if op[0] == "add":
                members = mm.list_update(members, mm.remove_list_redundancies(list(op[1])))
            elif op[0] == "add_to_back":
                members = list(dict.fromkeys(op[1])) + _without(members, op[1])
            elif op[0] == "insert":
                members.insert(op[1], op[2])
            elif op[0] == "remove":
                members = _without(members, op[1])
            else:
                self.unfollowed[id(h)] = h
                return list(h._submobjects)
        return members

    def family(self, h) -> set[int]:
        out, stack = set(), [h]
        while stack:
            x = stack.pop()
            if id(x) not in out:
                out.add(id(x))
                stack.extend(self.of(x))
        return out

    def families(self, mobjects) -> set[int]:
        return set().union(*(self.family(m) for m in mobjects)) if mobjects else set()

    def restructured(self, entries: list, to_remove: set) -> list:
        """Manim's `get_restructured_mobject_list`: an entry in `to_remove` leaves, one whose
        family meets it is replaced by its members, restructured the same way."""
        out: list = []

        def walk(lst, gone):
            for m in lst:
                if id(m) in gone:
                    continue
                meet = gone & self.family(m)
                if meet:
                    walk(self.of(m), meet)
                else:
                    out.append(m)

        walk(entries, set(to_remove))
        return out

    def add(self, *mobjects) -> None:
        moved = [*mobjects, *self.foreground]
        self.mobjects = self.restructured(self.mobjects, self.families(moved)) + moved

    def remove(self, *mobjects) -> None:
        """Manim's `remove`: by identity (`extract_families=False`), from both lists."""
        ids = {id(m) for m in mobjects}
        self.mobjects = self.restructured(self.mobjects, ids)
        self.foreground = self.restructured(self.foreground, ids)

    def bring_to_back(self, *mobjects) -> None:
        self.remove(*mobjects)
        self.mobjects = list(mobjects) + self.mobjects

    def replace(self, old, new) -> bool:
        """Manim's `Scene.replace` on these lists: each list visited first loses `new`'s
        first occurrence, then its entries are searched, then each entry's members in
        full before the next's; the first slot found takes `new`. False where none is
        found (Manim raises; the caller keeps the lists as they were)."""
        def search(lst: list, put) -> bool:
            if any(x is new for x in lst):
                if old is new:
                    return True
                k = next(i for i, x in enumerate(lst) if x is new)
                lst = lst[:k] + lst[k + 1:]
                put(lst)
            for i, x in enumerate(lst):
                if x is old:
                    put(lst[:i] + [new] + lst[i + 1:])
                    return True
            for x in lst:
                if search(self.of(x), lambda ms, x=x: self.members.__setitem__(id(x), (x, tuple(ms), None))):
                    return True
            return False

        return search(self.mobjects, lambda lst: setattr(self, "mobjects", lst)) or \
            search(self.foreground, lambda lst: setattr(self, "foreground", lst))


def _restructured(handles: list, gone: set, on_owner=None) -> list:
    """Manim's `get_restructured_mobject_list` over `handles`: those in `gone` (ids) are
    dropped, and a collection whose family holds one of them is replaced, in its place,
    by its members restructured the same way. An owner is kept whole (`on_owner` is
    told of it: its node draws its members); Manim's own lists are `_ManimLists`'."""
    out = []
    for h in handles:
        if id(h) in gone:
            continue
        if not any(id(f) in gone for f in h.get_family()):
            out.append(h)
        elif h._owns_members():
            if on_owner is not None:
                on_owner(h)
            out.append(h)
        else:
            out.extend(_restructured(h._submobjects, gone, on_owner))
    return out


def _emitted(handles: list) -> list:
    """The handles a hand-over settles: each owner whose node holds one of `handles`'
    reach, up to the root (`membership.owner_of`), outermost first, then what they and
    `handles` reach (`membership.reachable`), each once. The compile emits an owner's
    node above any member it emits, so the owner is handed over as if it had been
    added: a part of an equation introduced alone gets its whole's centring and guards."""
    from palladion.mobject.membership import owner_of, reachable

    reach = reachable(handles)
    owners, seen = [], set()
    for h in reach:
        chain, o = [], owner_of(h) if getattr(h, "node", None) is not None else None
        while o is not None and id(o) not in seen:
            seen.add(id(o))
            chain.append(o)
            o = owner_of(o)
        owners.extend(reversed(chain))  # outermost first, as each chain was walked up
    return reachable(owners + reach) if owners else reach  # owners before their members, each once
