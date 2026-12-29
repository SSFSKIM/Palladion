"""`Camera`: where a scene is seen from, as an author thinks of it (C5, C4): `scene.camera`.

It looks at a point, from a distance, at two angles, and each of these is a value of its own that a script sets,
animates or lets follow another. The camera's place and turn are expressions of them, so a move from one view to
another goes round what it looks at and never through it.

One camera sees everything (docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md): 3D content, and the
drawings that stand at a distance (`mobject/world.py`). For drawings the engine has the arithmetic, and what follows one
reads where it is seen (`Node.read_seen`); a point of the scene, which is no node, is worked out here (`_seen_at`). What an
author doesn't state is written so that a scene that says nothing of it emits what it did before the words existed."""

from __future__ import annotations

import math
from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core import Camera as CameraNode
from palladion.core import timing as T
from palladion.core.nodes import Upright
from palladion.expr import call_site
from palladion.expr.containers import expressions, mapped
from palladion.mobject import at_line, world
from palladion.mobject.frame import add, mul
from palladion.mobject.handle import Mobject, _guard_edit, is_view
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point, fold, is_expr, point
from palladion.plot.camera import Camera as FrameCamera
from palladion.plot.camera import CameraFrame
from palladion.theme import constants as C
from palladion.theme.default import current_theme
from palladion.timeline.animation import Animation, Change
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import smooth, smootherstep
from palladion.turns import as_turn

from . import finish
from . import pace as P
from . import place as L
from .copies import Copy
from .course import Course, Pose, aimed, held_up, turned
from .solids import _refuse

_NEAREST = 1e-3  # of what lies beside or behind the camera, so that it is drawn far outside the frame
_LINES = 1080  # of the picture in which `sharp_between` leaves its ends one pixel soft
_WIDEST = 0.32  # of the frame's height: no blur is wider (cpp/eval/src/world_layers.cpp, lens_disc)
_NEAR_BY = 5.0  # from what is looked at: so near, or farther, what a camera draws as it is made is near enough
_PASSING = 40  # px, how wide a far light may grow while two things that are to be sharp pass each other


def _seen_point(of):
    """A point of the scene, as numbers or as it is at each moment: a point, or an object's centre."""
    if isinstance(of, Mobject):
        if of.__dict__.get("_stands") is not None:
            raise NotImplementedError(f"look_at={of!r}: the camera looks at a place in the world, and a drawing at a distance "
                                      "faces it wherever it looks. To move the picture over it, write `camera.frame.animate."
                                      "move_to(...)`; to go towards it, `camera.animate.travel(...)`; to have it sharp, focus=it")
        of = of._seen_middle() if hasattr(type(of), "_seen_middle") and not is_view(of) else of.get_center() if is_view(of) else of.live.get_center()
    elif isinstance(of, Copy):
        of = of.get_center()
    return as_point(of, "point")


def _on_frame(of) -> tuple:
    """A place in the frame: a point, or the middle of an area or of a thing drawn there."""
    if isinstance(of, Mobject):
        of = of.get_center() if is_view(of) else of.live.get_center()
    elif hasattr(of, "get_center"):
        of = of.get_center()
    return tuple(_changing(v, "Camera(seen_at=...)") for v in map(fold, as_point(of, "Camera(seen_at=...)")[:2]))


def _axes(azimuth, elevation, roll=0.0) -> tuple:
    """Towards the camera, to the right and up in its picture, as directions of the scene."""
    ca, sa, ce, se = X.cos(azimuth), X.sin(azimuth), X.cos(elevation), X.sin(elevation)
    back, right, up = (ce * ca, ce * sa, se), (-sa, ca, 0.0), (-se * ca, -se * sa, ce)
    if not is_expr(roll) and roll == 0:
        return back, right, up
    c, s = X.cos(roll), X.sin(roll)
    return (back, tuple(add(mul(c, r), mul(-1.0, mul(s, u))) for r, u in zip(right, up)),
            tuple(add(mul(s, r), mul(c, u)) for r, u in zip(right, up)))


def _changing(value, what: str):
    """`value` as a number, or as a value that changes."""
    v = fold(value)
    if not is_expr(v) and (isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v)):
        _refuse(f"{what}: a number, or a value that changes")
    return v if is_expr(v) else float(v)


def _same(a, b) -> bool:
    a = fold(a)
    return not is_expr(a) and a == b


def _with(value, nodes: dict, by):
    """`value`, a number, a point or any other that a word of the camera takes, each read of one of `nodes` (trackers, by the
    id of their node) made what `by` gives for it."""
    if not nodes or not (exprs := expressions([value], [])):
        return value

    def leaf(e):
        t = nodes.get(id(getattr(e.owner, "node", None))) if e.op == X.Op.Read and not e.owner.captured else None
        return None if t is None else X.lift(by(t))

    return mapped(value, {id(a): b for a, b in zip(exprs, X.replace_leaves(exprs, leaf), strict=True) if a is not b})


def _is_distance(of) -> bool:
    """Whether `of` is one number, or a value: neither a point nor an object."""
    if isinstance(of, Mobject):
        return False
    return is_expr(fold(of)) or np.ndim(of) == 0


def _way(forward, aside, up) -> tuple:
    if isinstance(forward, (tuple, list, np.ndarray)):
        _refuse(f"camera.travel({forward!r}): how far forward, aside and up, `travel(12, aside=2)`. To go where a point of the "
                "world is in the middle, set look_at to it")
    return tuple(_changing(v, f"camera.travel({n}={v!r})") for n, v in (("forward", forward), ("aside", aside), ("up", up)))


def _between(a, b, share):
    return add(a, mul(share, add(b, mul(-1.0, a))))


def _going(axes, by) -> list:
    """The way `by` (forward, aside, up) goes, along the scene's axes."""
    back, right, up = axes
    return [add(add(mul(-1.0, mul(b, by[0])), mul(r, by[1])), mul(u, by[2])) for b, r, u in zip(back, right, up)]


def _drawn(of) -> bool:
    """Whether `of` is a flat drawing, which is seen where the engine lays it, and no point of the world."""
    from palladion.core import Node
    from palladion.mobject.style import drawn, is_solid

    if not isinstance(of, Mobject) or getattr(vars(of).get("_real", of), "in_world", False):
        return False
    planar, curve = Node.EMBEDDINGS["planar_in_world"], Node.EMBEDDINGS["curve_3d"]
    parts = drawn(vars(of).get("_real", of))
    for m in parts:
        n = m.node
        if n.in_space:
            return False
        while n is not None:
            if n.embedding in (planar, curve):
                return False
            n = n.parent
    return bool(parts) and not any(map(is_solid, parts))


class Camera(FrameCamera, Mobject):
    """What a scene is seen by. Every scene has one, `scene.camera`; `Scene(camera=Camera(look_at=..., azimuth=...))` gives
    it one of your own. Its `frame` is the 2D view, as in Manim: over drawings at a distance (`x.at_distance(40)`) it moves
    the camera too, so that near ones pass faster than far ones.

    `travel(forward, aside, up)` moves the camera through the world, in units: `scene.camera.animate.travel(12)`. Flat things
    stay where they are on the screen. `aperture` opens the lens: what is not in `focus` is soft, the more the farther it is
    from there. 0 is all sharp, 0.1 is gentle, 0.4 strong: it is how large, in units of the frame, a far point of light
    becomes while the focus is at 20, and twice that at 10.
    `focus` is what is sharp: an object, which is then followed, a point of the world, or a distance, counted as
    `x.at_distance`'s is: 24 is where a thing `at_distance(24)` stands, however far the camera has travelled.
    `sharp_between(near, far)` sets both, so that all from the one to the other is sharp and the rest as soft as it can be.
    `lens_shift=(0, 1)` shows what is 1 unit higher without turning, so that what stands upright stays so. In a scene of
    drawings the camera looks level along +y, and up is +z.

    What its lens, its film and the developing do to the whole picture: `bloom` (bright light glows round itself), `halation`
    (a red rim round what is brighter than white), `glare` (a veil over everything from a blinding light), `vignette` (darker corners), `contrast`, `saturation`, `tint_darks` and `tint_lights` (a colour for the
    dark and for the light parts), `grain` and `exposure` (in stops: -1 is half the light). `scene.camera.set(bloom=1, grain=1)`
    are the natural amounts, 0 is none and 2 twice that. What `fix_in_frame()` holds is under none of them. A film takes
    them for all its scenes, `P.Film(..., grain=1)`.

    For 3D content:

    It looks at `look_at` (a point, an object to keep in the middle as it moves, or a point that follows a value) from
    `distance` away. `azimuth` is where it stands round the vertical: 0 on the side of +x, `90*P.DEGREES` on that of
    +y, `-90*P.DEGREES` in front, where x runs to the right and y away. `elevation` is how high: 0 level with what it
    looks at, `90*P.DEGREES` straight above. So `Camera(distance=10, azimuth=-90*P.DEGREES, elevation=0)` stands at
    (0, -10, 0). `fov` is the angle from the bottom of the picture to its top. Angles are in radians. As it is made, a
    thing at the point it looks at is as large as a 2D one of the same size; a smaller distance with a wider angle
    (`distance=10, fov=45*P.DEGREES`) makes near things larger beside far ones.

    `at` puts it at a place of the world instead: `Camera(at=(0, -10, 2), look_at=ship)`. There it stays and turns after what
    it looks at. `scene.camera.animate.set(at=(4, -6, 3))` goes there straight, a move of the angles goes round, and each
    goes on from where the one before it ended. A move that comes nearer, by `at` or by `distance`, does so by ratio: from
    1000 to 1 it is at 32 halfway, so that a flight through powers of ten takes as long for each. Straight above, the azimuth stated last says which way is up, as if the
    camera had come from that side: with none stated x runs to the right. On its way over the top the picture turns
    gradually, as long as no other move of the camera goes on there at the same time. `roll` turns the picture
    counterclockwise, on top of all else. `seen_at=2*P.LEFT + P.UP` is where in the frame what it looks at is, in place of the
    middle, and stays as either moves; `up=` in its place says which way of the world is up in it. For a camera that was
    flown or tracked, `Camera(at=motion[3].place, turn=motion[3].turn)` stands and is turned as the data has it (`turn`), and
    `Camera(at=p, look_at=p + forward, up=up)` by the ways it looks and holds its head.

    All of these are read and set, and may follow a value:
    `scene.camera.azimuth = P.expr.time() * 0.1` goes slowly round. `scene.camera.animate.orbit(60*P.DEGREES)` and
    `scene.camera.animate.set(distance=12, look_at=ball)` move it. `scene.camera.project(point_or_object)` is where a
    thing of the scene is in the frame, for 2D words and arrows; `scene.camera.label(words, at=ball)` keeps words
    beside it."""

    _QUANTITIES = ("distance", "azimuth", "elevation", "fov")
    _LENS = ("focus", "aperture", "lens_shift")
    _FINISH = tuple(finish.WORDS)
    _LEVEL = {"azimuth": (-60 * C.DEGREES, -90 * C.DEGREES), "elevation": (25 * C.DEGREES, 0.0)}  # as made; for drawings

    def __init__(self, look_at=C.ORIGIN, distance=20, azimuth=_LEVEL["azimuth"][0], elevation=_LEVEL["elevation"][0],
                 fov=2 * math.atan(4 / 20), *, at=None, roll=None, up=None, turn=None, seen_at=None, focus=None, aperture=None, lens_shift=None,
                 near: float = 0.1, far: float | None = None, key: str | None = None, **of_the_picture):
        Mobject.__init__(self, CameraNode(key=key, type_name="Camera"))
        self.node._palladion_camera = self
        self._lens = {}  # what is said of the lens: its trackers, by name
        self._finish = finish.Said()
        self._came = None  # how far it has come at each moment, for a focus given as a distance (`_coming`)
        self._given = {"azimuth": azimuth != self._LEVEL["azimuth"][0], "elevation": elevation != self._LEVEL["elevation"][0]}
        self._to_go = None  # how far it travels before the first frame, and the line that says so
        self._joined = {}  # per tracker whose moves are made one: what the author stated, and what stands for it
        self._said = {}  # the words that need a layer in the world, each with its line
        self._scene = None  # the scene it is given to
        self._posed = False  # whether its 3D pose was used: a scene of 2D things alone holds no 3D camera
        # Where it stands from the first frame, if that is said, and its turn, if that comes as data; which way is up then
        # (`course.Pose`), and the value that holds what that adds to its roll.
        self._stands = self._turns = self._home = None
        self._up = None  # what of the world is up in the picture, while that is said in place of a roll
        self._lean, self._leans = 0.0, None
        self._north = None  # the azimuth stated last at each moment, and whether the angles are what is said (`_upright`)
        self._target = [ValueTracker() for _ in range(3)]
        self._values = {name: ValueTracker() for name in self._QUANTITIES}
        self.set(look_at=look_at, distance=distance, fov=fov)
        for name, value in (("azimuth", azimuth), ("elevation", elevation)):
            (tracker, value), = self._stated({name: value})
            tracker.set_value(value)
        node = self.node
        node.near, node.far = near, CameraNode.UNENDING if far is None else far
        self._ends = far is not None
        node.vertical_fov = self.fov
        back = self._back()
        node.translation = tuple(add(t.value, mul(self.distance, b)) for t, b in zip(self._target, back))
        node.rotation = L.quaternion(self.azimuth, self.elevation, 0.0)
        self._posed = True  # stated by an author who made it; `_of_scene` makes a scene's own
        if at is not None or turn is not None:
            made = dict(distance=(distance, 20), azimuth=(azimuth, self._LEVEL["azimuth"][0]),
                        elevation=(elevation, self._LEVEL["elevation"][0]))
            said = {k: v for k, (v, unsaid) in made.items() if not _same(v, unsaid)}
            if look_at is not C.ORIGIN:
                said["look_at"] = look_at
            self._said_together({**said, **{k: v for k, v in (("at", at), ("roll", roll), ("up", up), ("turn", turn), ("seen_at", seen_at)) if v is not None}})
        stated = at is not None and turn is None and azimuth is not self._LEVEL["azimuth"][0]
        home = {"azimuth": azimuth} if stated else {}
        self.set(**home, **{k: v for k, v in (("at", at), ("roll", roll), ("up", up), ("turn", turn), ("seen_at", seen_at), ("focus", focus), ("aperture", aperture),
                                      ("lens_shift", lens_shift)) if v is not None}, **of_the_picture)

    def _give(self, scene) -> Camera:
        if self._scene is not None and self._scene is not scene:
            raise ValueError("this Camera is another scene's: a scene has a camera of its own")
        self._scene, self.frame = scene, CameraFrame(scene)
        return self

    __repr__ = Mobject.__repr__

    def _axes(self):
        """Back, right and up of the camera, as it looks."""
        axes, aside = _axes(self.azimuth, self.elevation, self._rolled()), self._aside()
        return axes if aside is None else L.turned_aside(_axes(self.azimuth, self.elevation, add(self._rolled(), L.level(self.elevation, aside[0]))), aside)

    def _back(self):
        """From what it looks at towards it."""
        return _axes(self.azimuth, self.elevation)[0]

    def _shifted(self) -> tuple:
        return tuple(self._lens[n].value if n in self._lens else 0.0 for n in ("shift_x", "shift_y"))

    def _aside(self):
        """How far it is turned aside of what it looks at (`place.beside`); None where nothing is said of that."""
        if "seen_x" not in self._values:
            return None
        ahead = self._half() / X.tan(0.5 * self._values["fov"].value)
        return L.beside(*(L.sub(self._values[n].value, by) for n, by in zip(("seen_x", "seen_y"), self._shifted(), strict=True)), ahead)

    @staticmethod
    def _half() -> float:
        return float(current_theme().frame_y_radius)

    def _looks_by(self):
        """What its picture is turned by beside its angles."""
        roll = self._rolled()
        return roll if "seen_x" not in self._values else add(roll, self._values["seen_x"].value)

    def _of_seen(self) -> tuple[ValueTracker, ValueTracker]:
        """The trackers of where in the frame what it looks at is seen, made when that is first said or asked for."""
        self._posed = True
        if "seen_x" not in self._values:
            self._values["seen_x"], self._values["seen_y"] = ValueTracker(0.0), ValueTracker(0.0)
            self._aim()
        return self._values["seen_x"], self._values["seen_y"]

    def _rolled(self):
        """How far the picture is rolled: 0 where nothing of it is said."""
        return add(self._values["roll"].value if "roll" in self._values else 0.0, 0.0 if self._leans is None else self._leans.value)

    def _aim(self) -> None:
        """Has the node go by its roll too, and by where in the frame it sees what it looks at."""
        self.node.rotation = L.quaternion(self.azimuth, self.elevation, self._rolled(), self._aside())

    def _of_roll(self) -> ValueTracker:
        """The tracker of its roll, made when that is first said or asked for."""
        self._posed = True
        if "roll" not in self._values:
            self._values["roll"] = ValueTracker(0.0)
            self._aim()
        return self._values["roll"]

    def _looked_at(self) -> tuple:
        """What of it a figure looks at that is told to (`{"gaze": scene.camera}`): the lens, wherever that goes. The same expressions each time it is asked, so that two poses that say it say one thing."""
        by = tuple(map(id, self._makes("at")))
        if self.__dict__.get("_lens_place", (None,))[0] != by:
            self.__dict__["_lens_place"] = by, tuple(self.at)
        return self.__dict__["_lens_place"][1]

    # -- what it is made of ------------------------------------------------------------------
    @property
    def look_at(self):
        """The point it looks at."""
        self._posed = True
        return point([t.value for t in self._target])

    @look_at.setter
    def look_at(self, of) -> None:
        self.set(look_at=of)

    distance = property(lambda self: self._quantity("distance"), lambda self, v: self.set(distance=v))
    azimuth = property(lambda self: self._quantity("azimuth"), lambda self, v: self.set(azimuth=v))
    elevation = property(lambda self: self._quantity("elevation"), lambda self, v: self.set(elevation=v))
    seen_at = property(lambda self: point([t.value for t in self._of_seen()] + [0.0]), lambda self, v: self.set(seen_at=v), doc="""
        Where in the frame what it looks at is seen: a point of the frame, its middle unless said. The camera turns so that it
        stays there however the camera or the thing moves, `camera.set(look_at=ship, seen_at=2*P.LEFT + P.UP)`, and the horizon
        stays level.""")
    fov = property(lambda self: self._quantity("fov"), lambda self, v: self.set(fov=v))
    roll = property(lambda self: self._of_roll().value, lambda self, v: self.set(roll=v), doc="""
        How far the camera is rolled about the direction it looks in, in radians, on top of all else. By a positive angle
        the picture turns counterclockwise, as by Manim's `gamma`: the right end of the horizon rises.""")
    at = property(lambda self: point([add(t.value, mul(self.distance, b)) for t, b in zip(self._target, self._back())]),
                  lambda self, v: self.set(at=v), doc="""
        Where it stands: a point of the world, or one that follows a value. It goes on looking at `look_at`, and `distance`,
        `azimuth` and `elevation` are what follows. `camera.animate.set(at=...)` goes there straight through the world. To set
        one of the three later goes on from where it stands then, round what it looks at.""")
    turn = property(lambda self: tuple(self.node.base("rotation")), lambda self, v: self.set(turn=v), doc="""
        Its turn as data has it, for a camera that was flown or tracked: four numbers x, y, z, w, or a 3 by 3 rotation
        matrix, that turn a camera which looks along its own -z with y up. It stands in place of `look_at` and `roll`.""")
    up = property(lambda self: point(self._axes()[2]), lambda self, v: self.set(up=v), doc="""
        Which way of the world is up in the picture. Set, it is held to as near as the way the camera looks allows, wherever
        that turns, and in place of `roll`, until a roll is stated: `camera.set(at=p, look_at=p + forward, up=up)`.""")

    focus = property(lambda self: self._of_lens("focus").value + self._coming(), lambda self, v: self.set(focus=v), doc="""
        The distance at which it is sharp, counted from where the camera first stood, as `x.at_distance`'s is. Set to a
        distance, a point of the world, or an object, which it follows. A distance stays that place while the camera
        travels. Until it is set, it is as far ahead of the camera as what is flat, and goes with it.""")
    aperture = property(lambda self: self._of_lens("aperture").value, lambda self, v: self.set(aperture=v), doc="""
        How much what is out of focus blurs: how large, in units of the frame, a far point of light becomes while the focus
        is at 20. 0: all is sharp.""")
    lens_shift = property(lambda self: tuple(self._of_lens(n).value for n in ("shift_x", "shift_y")),
                          lambda self, v: self.set(lens_shift=v), doc="""
        (aside, up): shows what is so many units farther there, without turning.""")

    # What is done to the whole picture, all but what `fix_in_frame()` holds.
    bloom = finish.word("bloom", """
        How much of what is brighter than `bloom_from` glows round itself, as in a real lens: 1 is natural, 2 twice that.""")
    bloom_from = finish.word("bloom_from", """
        The light above which `bloom` acts: 1 is white, so that paper does not glow and a lamp does. 0 is all light, a haze.""")
    halation = finish.word("halation", """
        A red rim round what is brighter than white, as film has it: 1 is natural.""")
    glare = finish.word("glare", """
        The veil that a light far brighter than white lays over all of the picture, as in an eye: a flash, a star, a welding arc.
        1 is what an eye sees. It goes by how bright the light is and how large, so a lamp's is hardly there.""")
    vignette = finish.word("vignette", """
        Darker corners, as a lens has them, which lead the eye to the middle: 1 takes four tenths of the light in the corners,
        a seventh in the middle of a side, and nothing from the inner half. Over 1.5 it is plainly an effect.""")
    contrast = finish.word("contrast", """
        1 leaves it. More darkens what is darker than `contrast_around` and lightens what is lighter, but nothing to white.""")
    contrast_around = finish.word("contrast_around", """
        The light that keeps its place under `contrast`: 0.18, a middle grey. Near 1 white paper stays white, and every colour
        below it deepens.""")
    saturation = finish.word("saturation", """How strong all colours are: 1 leaves them, 0 is grey.""")
    tint_darks = finish.word("tint_darks", """
        A colour towards which the dark parts lean, `P.TEAL`; None for none. Only its hue and how strong it is count: it
        makes nothing lighter or darker. Read, it is what is added at a `tint` of 1.""")
    tint_lights = finish.word("tint_lights", """The same for the light parts, `P.ORANGE`.""")
    tint = finish.word("tint", """
        How much of `tint_darks` and `tint_lights` is added. It starts at 0.15, a lean that is plainly seen: under an orange
        white paper turns slightly cream and a pale blue nearly neutral. 0.08 moves them half as far, 0.3 is a strong look.""")
    grain = finish.word("grain", """The grain of film, another on each frame: 1 is natural.""")
    exposure = finish.word("exposure", """
        How much light the whole picture gets, in stops: 1 is twice the light, -1 half of it, and
        `scene.camera.animate.set(exposure=-12)` is a fade to black. What is fixed to the frame, as a caption, stays as it is.
        A run with `--at 4 --measure-exposure=clock` prints the exposure that brings `clock` to a middle grey. While none
        is stated, `--at` says so of a lit frame more than two stops from one; stating 0 ends that.
        `P.measured_exposure(clock)` is that number, measured by each run while the scene is built.""")
    finish = property(lambda self: self._finish.name, lambda self, v: self.set(finish=v), doc="""
        All of these words at once, by a name: "film" is a soft glow, a little more contrast
        and colour, darker corners and grain, for a lit 3D scene. A word said with it or after it goes by what it says. None: no finish.""")

    def _quantity(self, name: str):
        self._posed = True
        return self._values[name].value

    def _of_lens(self, name: str) -> ValueTracker:
        """The tracker of a value of the lens, made when first asked for. The camera goes by it once something is said of it
        (`_opened`)."""
        got = self._lens.get(name)
        if got is None:
            got = self._lens[name] = ValueTracker(self._plane() if name == "focus" else 0.0)
        return got

    def _opened(self, name: str) -> ValueTracker:
        """The same, which the camera goes by from here on."""
        self._posed = True
        got, node = self._of_lens(name), self.node
        if name == "focus":
            node.focus_distance = got.value
        elif name == "aperture":
            node.aperture = got.value
        else:
            x, y = self._of_lens("shift_x"), self._of_lens("shift_y")
            node.lens_shift = mul(-1.0, x.value), mul(-1.0, y.value)  # as the lens moves the picture
        return got

    def _coming(self):
        """How far it has come at each moment: what a distance, counted from where it first stood, is more than what is ahead
        of the lens. What that is made of is known when the scene is handed over (`_count`)."""
        if self._came is None:
            self._came = ValueTracker(0.0)
        return self._came.value

    def _count(self, steps: list) -> None:
        """Says how far it has come (`_coming`): how much nearer it is to what it looks at, and how far that has gone ahead.
        `steps`: that by each move of what it looks at, once these are made one; none where it never turns."""
        moves = self._own_moves()

        def went(t, value):
            base = self._stated_base(t)
            if not is_expr(base) and not any(m._moves(t) for m in moves):
                return 0.0
            return self._since(value, base)

        came = mul(-1.0, went(self._values["distance"], self._values["distance"].value))
        ahead = _axes(*map(self._stated_base, self._turning()))[0]
        for t, b in zip(self._target, ahead, strict=True):
            came = add(came, mul(-1.0, mul(went(t, self._stated_base(t) if steps else t.value), b)))
        for step in steps:
            came = add(came, step)
        self._have_come(came)

    def _have_come(self, came) -> None:
        from palladion.timeline.view import frame_height, frame_of

        first = _at_start(frame_of(self._scene)[1]) / frame_height(self._scene)
        self._came.node.value = add(came, self._plane() * (first - 1.0 / self._glass().read("scale", 0))), 0.0

    def _stated_base(self, t):
        """What its author gave the tracker `t` before the first play."""
        stated, made = self._joined.get(id(t), (None, None))
        base = t.node.base("value")[0]
        return stated if base is made else base

    def _own_moves(self) -> list:
        return [m for m in self._scene._timeline_items() if isinstance(m, CameraMove) and m._view is self]

    def _told_of_focus(self) -> None:
        """Warns of a focus given as a distance that is behind the lens as the play that gives it ends."""
        from palladion.timeline.animation import Sequential

        whole = self._scene.timeline
        plays, so_far = whole.items if isinstance(whole, Sequential) else [whole], []
        for play in plays:
            mine = [m for m in _all(play) if isinstance(m, CameraMove) and m._view is self]
            so_far += mine
            for m in mine:
                (said, farthest), m._focus = m._focus or (None, None), None  # said once
                if said is None or (came := self._came_by(so_far)) is None or farthest > (came := came + m._zoomed):
                    continue
                world.told_behind(f"{said} is", came, m.site)

    def _plane(self) -> float:
        """How far ahead of the camera the frame lies, on whose plane its units are true and what is flat stands."""
        from palladion.core.lighting import _Unknown

        height = current_theme().frame_y_radius * 2 if self._scene is None else self._scene.core.frame_size[1]
        try:
            angle = _at_start(self._values["fov"].base)
        except _Unknown as why:
            _refuse("camera.fov: how far ahead of the camera the frame lies goes by the fov that the film starts with, which is known here "
                    f"only as it plays. {str(why) or 'Give it a value that is known at 0 s'}")
        ahead = 0.5 * float(height) / math.tan(0.5 * angle)
        return 20.0 if math.isclose(ahead, 20.0, rel_tol=1e-9) else ahead

    def _trackers(self) -> list[ValueTracker]:
        return [*self._target, *self._values.values(), *self._lens.values()]

    def _moving(self) -> list[ValueTracker]:
        """Those by which things are seen elsewhere."""
        return [*self._target, *self._values.values(), *(t for n, t in self._lens.items() if n.startswith("shift"))]

    def _turning(self) -> list[ValueTracker]:
        return [self._values[n] for n in ("azimuth", "elevation", "roll") if n in self._values]

    def _line_item(self, name: str, args=(), kwargs=None) -> CameraMove:
        """What a line after a play that calls `name` does."""
        chain, kwargs = self.animate(run_time=0), kwargs or {}
        if name in ("set", "travel", "orbit", "sharp_between"):
            return getattr(chain, name)(*args, **kwargs)
        return chain.set(**{name: args[0]})

    def _played(self, name: str, *args, **kwargs) -> bool:
        """Whether the call is a line after a play, and is played: a scene's camera is there from the first frame, so
        that a line is a moment of it whether or not a play has used it."""
        at_line.stop(self)
        state = at_line.script()
        if state is None or self._scene is None or state._scene() is not self._scene:
            return False
        self._scene._at_line(self._line_item(name, args, kwargs), name)
        return True

    def _stated(self, values: dict) -> list[tuple[ValueTracker, object]]:
        """Each tracker and what it is given, checked."""
        self._posed = self._posed or any(name not in self._FINISH for name in values)
        out = []
        for name, value in values.items():
            if name == "roll":
                out.append((self._of_roll(), _changing(value, f"Camera(roll={value!r})")))
                continue
            if name in self._FINISH:
                out += self._finish.stated(name, value)
                continue
            if name == "seen_at":
                out += zip(self._of_seen(), _on_frame(value), strict=False)
                continue
            if name == "look_at":
                out += zip(self._target, _seen_point(value), strict=True)
                continue
            if name in self._LENS:
                self._said.setdefault(name, call_site())
                out += self._stated_lens(name, value)
                continue
            if name not in self._QUANTITIES:
                names = "at", "look_at", "seen_at", *self._QUANTITIES, "roll", "up", "turn", *self._LENS, *self._FINISH
                raise TypeError(f"Camera has no {name!r}: {', '.join(names)}" + (
                    ". travel(...) is a method, `camera.travel(12)`" if name == "travel" else ""))
            v = fold(value)
            if not is_expr(v):
                if not isinstance(v, float) or not math.isfinite(v):
                    _refuse(f"Camera({name}={value!r}): a number, or a value that changes")
                if name == "distance" and v <= 0:
                    _refuse(f"Camera(distance={v:g}): how far it stands from what it looks at, above 0")
                if name == "fov" and not 0 < v < math.pi:
                    _refuse(f"Camera(fov={v:g}): the angle from the bottom of the picture to its top, in radians, between "
                            "0 and pi: write it as 35*P.DEGREES")
            out.append((self._values[name], v))
        return out

    def _stated_lens(self, name: str, value) -> list[tuple[ValueTracker, object]]:
        if name == "lens_shift":
            try:
                across, up = value
            except (TypeError, ValueError):
                _refuse(f"Camera(lens_shift={value!r}): how far aside and how far up it shows, (x, y)")
            return [(self._opened(n), _changing(v, f"Camera(lens_shift={value!r})")) for n, v in (
                ("shift_x", across), ("shift_y", up))]
        tracker = self._opened(name)
        if name == "focus":
            return [(tracker, self._ahead(value, f"Camera(focus={value!r})"))]
        v = _changing(value, f"Camera(aperture={value!r})")
        if not is_expr(v) and v < 0:
            _refuse(f"Camera(aperture={v:g}): how much what is out of focus blurs, 0 or more")
        return [(tracker, v)]

    def _ahead(self, of, said: str):
        """How far ahead of the camera `of` stands: a distance, a point of the world, or an object. `said`: what gives it."""
        if (ahead := getattr(of, "ahead", None)) is not None and isinstance(of, world.planes.Spot):
            self._glass()
            return ahead
        if (on := world.planes.of(of) if isinstance(of, Mobject) else None) is not None and on.flat:
            _refuse(f"{said}: a plane is near at one side and far at the other: name a place of it, `x.point_at((3, 12))`, or what stands on it")
        if _drawn(of):
            self._glass()
            return world.seen_node(vars(of).get("_real", of)).read_seen(6)
        if _is_distance(of):
            v = _changing(of, said)
            if not is_expr(v) and v <= 0:
                _refuse(f"{said}: the distance at which it is sharp, above 0; or an object, to have it sharp")
            return X.maximum(v - self._coming(), self.node.near)
        return self._across(_seen_point(of))[2]

    def _between_ends(self, near, far) -> list[tuple[ValueTracker, object]]:
        """What `sharp_between` gives the lens. By 1 / distance the focus is midway between the ends, and the blur of a point
        grows evenly from there: at an end to one pixel, and of a far light to as many as the depth between the ends goes into
        their sum. Things that pass each other count as a fortieth of that apart, or the lens would fly open for a moment; two
        distances are as close as they are written, up to where no blur is wider."""
        said = f"camera.sharp_between({', '.join(f'{x:g}' if isinstance(x, (int, float)) else repr(x) for x in (near, far))})"
        self._posed = True
        if near is far or _is_distance(near) and _is_distance(far) and not is_expr(fold(near)) and fold(near) == fold(far):
            _refuse(f"{said}: nothing lies between the two. To have one place sharp, write `camera.focus = x`, and `camera.aperture` "
                    "for how soft the rest is")
        self._said.setdefault("sharp_between", call_site())
        a, b = (1.0 / X.maximum(self._ahead(x, said), self.node.near) for x in (near, far))
        most = _WIDEST * _LINES if _is_distance(near) and _is_distance(far) else _PASSING
        apart = X.maximum(abs(a - b), (a + b) / most)
        return [(self._opened("focus"), 2.0 / (a + b)),
                (self._opened("aperture"), 4.0 / _LINES * X.tan(0.5 * self._values["fov"].value) / apart)]

    def sharp_between(self, near, far) -> Camera:
        """Has all from `near` to `far` sharp, and the rest as soft as that allows: `camera.sharp_between(girl, 40)`. Each is what
        `focus` takes: an object, which is then followed, a point of the world, or a distance. It sets `focus` and `aperture`,
        so that what stands at either end is one pixel soft in a picture of 1080 lines. The closer the two, the softer all else;
        while two things pass each other the rest stays gently soft, and `camera.aperture` opens the lens further.
        `scene.camera.animate.sharp_between(...)` goes there."""
        if self._played("sharp_between", near, far):
            return self
        for tracker, value in self._between_ends(near, far):
            tracker.set_value(value)
        self._given["focus"] = self._given["aperture"] = True
        return self

    # -- the place where it stands ---------------------------------------------------------------
    def _said_together(self, values: dict) -> None:
        """Refuses what says one thing twice."""
        def two(a: str, why: str):
            b = next(n for n in names if n in values)
            _refuse(f"camera: {a}=... and {b}=... in one statement: {why}")

        names = ("distance", "elevation")
        if "at" in values and any(n in values for n in names):
            two("at", "`at` says where it stands, and its distance and elevation follow from that. (An azimuth beside it says which way "
                "is up straight above what it looks at.)")
        if "up" in values and "roll" in values:
            _refuse("camera: up=... and roll=... in one statement: each says how the picture is turned. State one")
        names = ("look_at", "seen_at", "roll", "up", *names, "azimuth")
        if "turn" in values and any(n in values for n in names):
            two("turn", "the turn says which way the camera looks and which way is up. State it, or the others")

    def _placing(self, values: dict) -> tuple:
        """`values` without what says where it stands, and that: (the rest, the place, the turn, the azimuth that says which
        way is up)."""
        if "at" not in values and "turn" not in values:
            return values, None, None, None
        self._said_together(values)
        self._posed = True
        rest, at, turn, home = dict(values), None, None, None
        if "at" in rest:
            at = tuple(map(fold, _seen_point(rest.pop("at"))))
            home = fold(rest.pop("azimuth", None))
            if home is not None:
                home = _changing(home, f"Camera(azimuth={home!r})")
        if "turn" in rest:
            given = rest.pop("turn")
            turn = as_turn(given, "Camera(turn=...)", _refuse)
            turn = tuple(map(fold, turn)) if turn is not None and np.ndim(turn) == 1 else ()
            if len(turn) != 4 or not any(is_expr(v) or v for v in turn):
                _refuse(f"Camera(turn={given!r}): one turn, as the four numbers x, y, z, w that a row of data has, a 3 by 3 "
                        "rotation matrix, or what P.turn gives")
            turn = tuple(_changing(v, "Camera(turn=...)") for v in turn)
            self._of_roll()
        return rest, at, turn, home

    def _upward(self, up) -> tuple:
        """What is up in the picture, checked."""
        up = tuple(_changing(v, "Camera(up=...)") for v in map(fold, as_point(up, "Camera(up=...)")))
        if not any(is_expr(v) or v for v in up):
            _refuse("Camera(up=(0, 0, 0)): the direction of the world that is up in the picture, of some length")
        self._of_roll()
        return up

    def _pose(self, base) -> Pose:
        """How it is on the first frame, `base(tracker)` being what each quantity starts as."""
        of = {n: base(t) for n, t in self._values.items()}
        s = Pose(tuple(map(base, self._target)), roll=of.pop("roll", 0.0), lean=self._lean, home=of["azimuth"], north=of["azimuth"],
                 shifted=self._shifted() if "seen_x" in of else (0.0, 0.0), half=self._half(), **of)
        if self._stands is not None:
            s = replace(s, place=self._stands, home=self._home, north=self._home, said=0.0 if self._turns is None else 1.0)
            s = aimed(s) if self._turns is None else turned(replace(s, azimuth=self._home), self._turns)
        return s if self._up is None else held_up(replace(s, up=self._up))

    def _lean_at_first(self) -> float:
        """What is added to its roll near straight above on the first frame."""
        return 0.0 if self._leans is None else _at_start(self._pose(self._stated_base).lean)

    def _write_place(self) -> None:
        """What it goes by, where it stands from the first frame on."""
        if self._stands is None:
            if self._up is not None:
                of = {n: t.value for n, t in self._values.items() if n != "roll"}
                self._of_roll().set_value(held_up(Pose((), up=self._up, shifted=self._shifted(), half=self._half(), **of)).roll)
            if self._leans is not None:
                self._leans.node.value = 0.0 if self._up is not None else self._lean, 0.0
            return
        s = self._pose(lambda t: fold(t.base))
        if not is_expr(s.distance) and s.distance < 1e-9:
            _refuse("camera: `at` is the point that it looks at. Set `look_at` to another, or stand elsewhere")
        self._write(s, lambda t, v: t.set_value(v))

    def _write(self, s: Pose, give) -> None:
        for t, v in zip(self._target, s.target):
            if s.turned:
                give(t, v)
        for name, t in self._values.items():
            give(t, getattr(s, name))
        if self._leans is None and (is_expr(s.lean) or s.lean):
            self._leans = ValueTracker(0.0)
            self._aim()
        if self._leans is not None:
            self._leans.node.value = s.lean, 0.0

    def _let_go(self, target: bool) -> None:
        """It no longer stands where it was put, before the first frame: it is as far and at the angles that this came to;
        `target`: the turn alone goes, and it looks where that had it look."""
        from palladion.core.lighting import _Unknown

        of = [t for n, t in self._values.items() if n not in ("fov", "seen_x", "seen_y")] + self._target
        try:
            kept = [(t, _at_start(t.base)) for t in of]
        except _Unknown:
            _refuse("camera: how far it stands from what it looks at follows a value here that is known only as the film plays. State "
                    "where it stands anew, `camera.at = ...`, or all of `distance`, `azimuth` and `elevation` before `at`")
        lean = self._lean_at_first()
        if self._turns is not None:
            for t, v in kept:
                t.set_value(v)
            self._turns = None
        if not target:
            for t, v in kept[:len(of) - 3]:
                t.set_value(v)
            self._stands, self._lean = None, lean

    def _keep_roll(self) -> None:
        """What is up in its picture is no longer said, before the first frame: the picture stays as it was, by its roll."""
        from palladion.core.lighting import _Unknown

        try:
            self._of_roll().set_value(_at_start(self._values["roll"].base))
        except _Unknown:
            self._of_roll().set_value(0.0)
        self._up = None

    def _makes(self, name: str) -> list[ValueTracker]:
        """What `name` is made of, and all that what it is given changes: a value for it that is worked out from one of these
        (`camera.at + (0, 0, 3)`) takes it as it is."""
        if name in self._FINISH:
            return self._finish.of(name)
        if name in self._LENS:
            of = [self._lens.get(n) for n in (("shift_x", "shift_y") if name == "lens_shift" else (name,))]
            of += [self._came] if name == "focus" else []
        elif name == "fov":
            of = [self._values[name]]
        else:
            of = [*self._target, *(t for n, t in self._values.items() if n != "fov"), self._leans]
        return [t for t in of if t is not None]

    def set(self, **values) -> Camera:
        if self._played("set", **values):
            return self
        values = self._finish.opened(values)
        values = {n: _with(v, {id(t.node): t for t in self._makes(n)}, lambda t: fold(t.base)) for n, v in values.items()}
        up = None if "up" not in values else self._upward(values["up"])
        if up is not None and "roll" in values:
            self._said_together(values)
        rest, at, turn, home = self._placing(values)
        rest.pop("up", None)
        around = [n for n in ("distance", "azimuth", "elevation") if n in rest]
        if self._stands is not None and around:
            self._let_go(target=False)
        elif self._turns is not None and turn is None and ("look_at" in rest or "seen_at" in rest or "roll" in rest or up is not None):
            self._let_go(target=True)
        if self._up is not None and (turn is not None or "roll" in rest):
            self._keep_roll()
        self._up = up or self._up
        if around and around != ["distance"]:
            self._lean = 0.0
        if (at is not None or turn is not None) and self._to_go is not None:
            _refuse("camera.travel(...) before the first play, and then a place: say the place first, or leave the travel out",
                    self._said.get("travel"))
        for tracker, value in self._stated(rest):
            tracker.set_value(value)
        if at is not None or turn is not None:
            if self._stands is None:
                before = self._pose(lambda t: fold(t.base))
                self._home = before.azimuth if self._given["azimuth"] else self._LEVEL["azimuth"][1]
                self._stands = before.stands
            self._stands, self._turns = at or self._stands, turn or self._turns
            self._home = self._home if home is None else home
            self._given.update(azimuth=True, elevation=True)
        self._write_place()
        for name in rest:
            self._given[name] = True
        if "look_at" in values:
            self._to_go = None
        return self

    def stand_where_painted(self, picture=None, *, horizon=None, eye=None) -> Camera:
        """Has the camera first stand where a painter did, so that a painting is seen from there as it is painted, and then goes into its space:
        `scene.camera.stand_where_painted(street)`, a `P.Painting` or a `P.Ground(below=1.6, horizon=.8)`, or by numbers, `horizon=.8, eye=10`. It is the
        lens's shift and its angle: the camera looks level, and what is upright stays so."""
        from palladion.ground import Ground, _painter
        from palladion.timeline.view import frame_height

        ground = picture if isinstance(picture, Ground) else getattr(picture, "ground", None)
        if picture is not None and (horizon is not None or eye is not None):
            raise TypeError("stand_where_painted(...): the painting, or its horizon= and eye=, not both")
        if ground is not None and ground.is_painted:
            painter = ground.space().eye
        elif picture is None and horizon is not None:
            painter = _painter(horizon, eye, -1.0).eye
        else:
            raise ValueError("stand_where_painted(...): where its painter stood, by a `P.Painting(..., horizon=.8, below=1.6)`, a `P.Ground(below=1.6, horizon=.8)`, or in numbers, "
                             f"`horizon=.8, eye=10`{'' if picture is None else f'; {picture!r} does not say it'}")
        if not painter.k:
            raise ValueError("stand_where_painted(...): a ground seen from above at an angle, tilt=, is seen from infinitely far, and no camera stands there")
        return self.set(fov=2 * math.atan(.5 * frame_height(self._scene) * painter.k), lens_shift=(-painter.x, -painter.y))

    def travel(self, forward=0.0, aside=0.0, up=0.0) -> Camera:
        """Moves the camera through the world by so many units, the way it looks, to its right and upwards, and what it
        looks at with it. `scene.camera.animate.travel(12)` goes there; after a play, a line of its own jumps."""
        if self._played("travel", forward, aside, up):
            return self
        by = _way(forward, aside, up)
        _guard_edit(self)
        self._said.setdefault("travel", call_site())
        self._posed = True
        had = (0.0, 0.0, 0.0) if self._to_go is None else self._to_go
        self._to_go = tuple(map(add, had, by))  # which way that is is known when the scene is handed over
        return self

    def _before(self, at) -> list:
        """The place `at` of the camera, with the way it is told to travel before the first frame."""
        if self._to_go is None:
            return list(at)
        way = _going(_axes(*(_at_start(t.base) for t in self._turning())), self._to_go)
        return [_at_start(add(float(a), b)) for a, b in zip(at, way, strict=True)]

    def orbit(self, azimuth=0.0, elevation=0.0) -> Camera:
        """Further round what it looks at, and higher, by these angles."""
        if self._played("orbit", azimuth, elevation):
            return self
        self._posed = True
        if self._stands is not None:
            self._let_go(target=False)
            self._lean = 0.0
        for name, by in (("azimuth", azimuth), ("elevation", elevation)):
            tracker = self._values[name]
            tracker.set_value(add(tracker.base, fold(by)))
        return self

    @property
    def animate(self) -> CameraMove:
        """`scene.camera.animate.travel(forward, aside, up)`, `.orbit(azimuth, elevation)` and `.set(focus=, aperture=,
        lens_shift=, look_at=, distance=, azimuth=, elevation=, fov=)` or of `bloom=`, `exposure=` and the others that are
        done to the picture, and `.sharp_between(near, far)`, together or alone: each quantity goes from where it is then to
        what is stated, so that the camera swings round. What is said by what the camera has, `set(at=camera.at + (0, 0, 3))`, is
        that as it is when the animation starts. `scene.camera.animate(run_time=4)` gives the timing, or
        `scene.camera.animate(picture_speed=.25)`: as long as it takes for the picture to go no faster than a quarter of the
        frame's width a second. With neither, a move takes 2 seconds for each time that the picture grows or shrinks e-fold, or a
        second for each 20 degrees that it turns, whichever is longer; from 1 to 6 seconds."""
        return CameraMove(self)

    # -- the scene it is handed over with --------------------------------------------------------
    def _begin(self, layers: bool) -> None:
        """Before the scene is handed over. `layers`: some of it stands in the world, so that the scene needs it."""
        if layers and not self.__dict__.get("_levelled"):
            self._posed = self._levelled = True
            for name, (made, level) in self._LEVEL.items():
                if not self._given.get(name):
                    node = self._values[name].node
                    node.value = add(node.base("value")[0], level - made), 0.0
            if self._plane() != 20.0:
                self.node.frame_distance = self._plane()
        if not self._given.get("focus"):  # the frame's plane, whichever fov the script has come to
            if "focus" in self._lens and id(self._lens["focus"]) not in self._joined:
                self._lens["focus"].node.value = self._plane(), 0.0
            if layers and self._plane() != 20.0 and "focus_distance" not in self.node.stated_properties():
                self.node.focus_distance = self._plane()
        if self._to_go is not None:
            from palladion.core.lighting import _Unknown

            try:
                angles = [_at_start(t.base) for t in self._turning()]
                if self._leans is not None:
                    angles[2:] = [self._lean_at_first() + (angles[2] if len(angles) > 2 else 0.0)]
            except _Unknown as why:
                _refuse("camera.travel(...) before the first play goes the way the camera looks as the film starts, which is known here only as "
                        f"it plays. {str(why) or 'Give the angles as numbers'}")
            starts = self._starts(angles)
            if self._stands is not None:
                self._stands = tuple(add(p, L.sub(b, a)) for p, a, b in zip(
                    self._stands, [t.node.base("value")[0] for t in self._target], starts))
            self._to_go = None
            for tracker, at in zip(self._target, starts, strict=True):
                tracker.node.value = at, 0.0
        if self._scene.timeline is not None:
            self._told_of_focus()
        self._reach_out()
        steps = self._join()
        if self._came is not None and steps is not None:
            self._count(steps)

    def _reach_out(self) -> None:
        """What is drawn is no nearer than `near` and no farther than `far`. Where none of them is said, nothing is too far, and
        the near end leaves room for how near the camera comes to what it looks at, as far as the script tells; and to any
        solid else that it passes and would cut, unless it goes through one, which it is to cut (`nearest.nearest`)."""
        node, far = self.node, self._values["distance"]
        if node.near != 0.1 or self._ends:
            return
        moves = self._own_moves()
        known = [self._stated_base(far), *(m._ends[far][0] for m in moves if far in m._ends)]
        for m in moves:
            if m._to_place is not None:
                to = [m._ends[t][0] if t in m._ends else self._stated_base(t) for t in self._target]
                known.append(L.ratio(X.sqrt, L.dot(*[tuple(map(L.sub, m._to_place, to))] * 2)))
                if m._way is not None and not any(map(is_expr, to)):
                    off = np.linalg.norm(P.points_of(m._way, _refuse) - np.array(to, float), axis=1)
                    known += [float(off.min()), float(off.max())]
        known = [v for v in map(fold, known) if not is_expr(v) and v > 0]
        if min(known, default=20) < _NEAR_BY:
            node.near = 0.1 * min(known) / _NEAR_BY
        if 4.0 * max(known, default=20) > CameraNode.UNENDING:
            node.far = 4.0 * max(known)
        if ways := self._whole_way(moves):
            from .nearest import nearest, solids

            # What is so near aside in the picture is nearer ahead: 0.4 of it in the corner of a wide one.
            least = nearest(ways, solids(self._scene.core.root, self._animated()), node.near / 0.4)
            node.near = min(node.near, least / _NEAR_BY if least < math.inf else node.near)

    def _whole_way(self, moves) -> list:
        """The ways it goes, one of each of `moves` (`nearest.Way`). None at all where the script doesn't tell: where it follows what
        is known only as the film plays, or the time, and where moves overlap."""
        from .nearest import Way

        pose = [*self._turning(), self._values["distance"], self._values["fov"], *self._target]
        moves, order = _as_they_start([m for m in moves if any(map(m._moves, pose))], self._scene) if moves else ([], None)
        if order is not None:
            return []
        moved, at = self._animated(), ValueTracker(0.0)

        def way(s: Pose, shares) -> Way | None:
            def places(at_shares):
                return L.over_time(s.stands, None, moved, self._box_at_rest, {id(at.node): at_shares})
            return None if places(shares) is None else Way(places, shares)

        s = self._pose(self._stated_base)
        ways = [way(s, np.zeros(1))]
        for m in moves:
            course = Course(self, s, [m], None)
            on_way, s = course._step(s, m, at.value), course.settled()
            goes = np.array([float(m.rate_func(p)) for p in np.linspace(0, 1, 129).tolist()] if m.run_time else [m.rate_func(1.0)], float)
            low, high = goes.min(), goes.max()
            most = np.abs(np.diff(goes, 2)).max(initial=0.0)  # it may turn back between two of them, that much farther out
            low, high = low - most * (low not in goes[[0, -1]]), high + most * (high not in goes[[0, -1]])
            knots = np.linspace(low, high, 65) if m._way is None else np.linspace(0, 1, len(m._evened[1]))
            ways += way(on_way, np.unique(np.clip([low, *knots, high], low, high))), way(s, np.zeros(1))
        return [] if None in ways else ways

    def _box_at_rest(self, read) -> float:
        """What a read of a thing's box gives where the thing stands still for the whole film."""
        from palladion.mobject.membership import reachable
        from palladion.mobject.plain_reads import _base_box, _NotNumbers

        moved, n = self._animated(), read.node
        thing = next((h for h in reachable(list(self._scene._handles)) if h.node is n), None)
        if thing is None or any(h.node is not None and id(h.node) in moved for h in reachable([thing])):
            raise LookupError
        while n is not None:
            if id(n) in moved:
                raise LookupError
            n = n.parent
        try:
            return _base_box(thing, read.channel, read.component)
        except _NotNumbers as e:
            raise LookupError from e

    def _begin_beside(self, scene, layers: bool) -> None:
        """The same of one that views see `scene` through, for whose own picture nothing is said by it."""
        self._scene = scene
        try:
            self._begin(layers)
        finally:
            self._scene = None  # what it is asked in the script is answered as of any camera that is no scene's

    def _starts(self, angles) -> list:
        """Where the point it looks at is on the first frame, what it travels before that included, the way it looks then."""
        at = [t.node.base("value")[0] for t in self._target]
        if self._to_go is None:
            return at
        axes = _axes(*angles)
        if (aside := self._aside()) is not None:
            axes = L.turned_aside(axes, tuple(map(_at_start, aside)))
        return [add(a, way) for a, way in zip(at, _going(axes, self._to_go), strict=True)]

    def _come(self) -> float | None:
        """How far it has come forward since the first frame by what is played so far, or None where the script does not
        know."""
        return self._came_by(self._own_moves())

    def _came_by(self, moves) -> float | None:
        """How far ahead `moves` take it: how much nearer to what it looks at, and how much farther that is, the way it
        looks at each move. An orbit takes it no farther."""
        if self._is_placed(moves):
            return self._came_to(moves)
        values = {name: fold(self._levelled_base(t)) for name, t in self._values.items()}
        angles = [values[n] for n in ("azimuth", "elevation", "roll") if n in values]
        starts = [None] * 3 if self._to_go is not None and any(map(is_expr, angles)) else map(fold, self._starts(angles))
        now = {id(t): None if is_expr(v) else v for t, v in zip(
            [*self._values.values(), *self._target], [*values.values(), *starts], strict=True)}
        came = 0.0
        moves, order = _as_they_start(moves, self._scene)
        for i, m in enumerate(moves):
            if order is not None and any(not by and any(k._moves(t) and not order.ends_by(k, m) for k in moves[:i])
                                         for t, (_, by) in m._ends.items()):
                return None  # what a move that was still running did after this one ended
            share, before, far = float(m.rate_func(1.0)), dict(now), self._values["distance"]
            was = lambda t: t.value if (v := before.get(id(t))) is None else v  # noqa: B023, E731
            turning = [before[id(t)] for t in self._turning()]
            for t, (end, by) in m._ends.items():
                if id(t) not in now or is_expr(end := fold(m._filled(end, was))) or before[id(t)] is None and (by or share != 1.0):
                    now[id(t)] = None
                elif not by and share != 1.0 and (far in m._ends and (t is far or any(t is x for x in self._target))):
                    a, b = before[id(far)], fold(m._filled(m._ends[far][0], was))
                    times = None if a is None or is_expr(b) else L.nearing(a, b)
                    now[id(t)] = None if times is None else L.by_ratio(end, times, share) if t is far else (
                        end + L.left_by_ratio(share, times) * (before[id(t)] - end))
                else:
                    now[id(t)] = end if share == 1.0 and not by else before[id(t)] + share * (end if by else end - before[id(t)])
            if m._by:
                goes = [fold(m._filled(v, was)) for v in m._by]
                ways = _going(_axes(*turning), goes) if None not in turning else [None] * 3
                for t, way in zip(self._target, ways, strict=True):
                    now[id(t)] = None if way is None or is_expr(way) or before[id(t)] is None else before[id(t)] + share * way
                if is_expr(goes[0]):
                    return None
                came += share * goes[0]
            elif any(t in m._ends for t in self._target):
                pairs = [(now[id(t)], before[id(t)]) for t in self._target]
                if None in turning or any(None in p for p in pairs):
                    return None
                came -= sum((a - b) * k for (a, b), k in zip(pairs, _axes(*turning)[0], strict=True))
            if far in m._ends:
                if now[id(far)] is None or before[id(far)] is None:
                    return None
                came -= now[id(far)] - before[id(far)]
        return came

    def _levelled_base(self, t):
        """What the tracker `t` starts as in a scene of drawings (`_begin`)."""
        for name, (made, level) in self._LEVEL.items():
            if t is self._values[name] and not self._given.get(name) and not self.__dict__.get("_levelled"):
                return add(t.base, level - made)
        return fold(t.base)

    # -- of a camera that is put at a place (`course.py`) ------------------------------------------
    def _is_placed(self, moves) -> bool:
        return self._stands is not None or self._up is not None or "seen_x" in self._values or any(
            m._to_place is not None or m._to_turn is not None or m._to_up is not None for m in moves)

    def _came_to(self, moves) -> float | None:
        """`_came_by` of one."""
        moves, order = _as_they_start(moves, self._scene)
        if order is not None and any(not order.ends_by(k, m) for i, m in enumerate(moves) for k in moves[:i]):
            return None
        first = self._pose(self._levelled_base)
        s = Course(self, first, moves, order).settled()
        moving = [s.came, *first.stands] if self._stands is not None else [s.came, first.distance, *first.target]
        return None if any(map(is_expr, moving)) else float(s.came)

    def _animated(self) -> set:
        """The nodes that animations of the scene move, by their ids."""
        return {id(h.node) for it in self._scene._timeline_items() for h in getattr(it, "mobjects", ()) if h.node is not None}

    def _box_now(self, read) -> float:
        """What a read of a thing's box gives as the script has it at this point: where it stands as the next play starts."""
        from palladion.mobject.membership import reachable

        thing = next((h for h in reachable(list(self._scene._handles)) if h.node is read.node), None)
        if thing is None:
            raise LookupError
        try:
            return float(thing.get_bounding_box()[0 if read.component < 3 else 2][read.component % 3])
        except (TypeError, ValueError, NotImplementedError, DiagnosticError) as e:  # it follows a value, or has no one place
            raise LookupError from e

    def _times(self) -> np.ndarray:
        """The moments of the film's frames, up to some while after it can be over."""
        from palladion.timeline.order import Order

        core = self._scene.core
        lasts = 0 if self._scene.timeline is None else Order(self._scene.timeline, core).at_least(self._scene.timeline)[1]
        return np.arange((3 * lasts + 60 * T.FLICKS_PER_SECOND) // core.frame) * (core.frame / T.FLICKS_PER_SECOND)

    def _when(self, m) -> tuple[float, float]:
        """When the move `m` starts and how long it lasts, in seconds, as far as the script tells: no less."""
        from palladion.timeline.order import Order

        return tuple(v / T.FLICKS_PER_SECOND for v in Order(self._scene.timeline, self._scene.core).at_least(m))

    def _now(self) -> float:
        """How long the film is so far, in seconds, as far as the script tells: no less."""
        from palladion.timeline.order import Order

        whole = self._scene.timeline
        return 0.0 if whole is None else Order(whole, self._scene.core).at_least(whole)[1] / T.FLICKS_PER_SECOND

    def _stands_now(self) -> np.ndarray:
        """Where the lens is at this line of the script, after its moves so far, as three numbers."""
        from palladion.ir.diagnostics import DiagnosticError
        from palladion.rig.reads import now

        try:
            return now(tuple(self.at), "where the camera stands")
        except DiagnosticError:  # that goes by its moves
            if self._scene is None or not (moves := self._own_moves()):
                raise
            stands = Course(self, self._pose(self._levelled_base), moves, None).settled().stands
            if (found := L.over_time(list(stands), np.array([self._now()]), self._animated())) is None:
                raise
            return found.reshape(3)

    def _along(self, way, **timing) -> CameraMove:
        """`MoveAlongPath(camera, way)`: it stands on the way, from its start to its end, and goes on looking where it looks."""
        self._posed = True
        move = CameraMove(self, **timing)
        move._way = way
        move._to_place = tuple(P.points_of(way, _refuse)[-1].tolist())
        return move

    def _go_by_course(self, moves, order) -> None:
        """Writes what it goes by over the whole scene."""
        first = self._pose(self._stated_base)
        if self._came is not None:
            first = replace(first, came=self._first_came(first))
        course = Course(self, first, moves, order)
        s = course.poses()
        found = course.above and is_expr(s.lean)
        if found:  # the build finds it, which has the whole way before it
            for m in moves:
                m._held, m._kept = [], {}
                m._shares.pop("progress", None)
            s = Course(self, first, moves, order, leans=False).poses()
        self._write(replace(s, turned=True), self._join_to)
        if found:
            self._upright(s)
        if self._came is not None:
            self._have_come(s.came)

    def _upright(self, s: Pose) -> None:
        """Has the build find what is added to its roll near straight above (`core.nodes.Upright`)."""
        if self._leans is None:
            self._leans = ValueTracker(0.0)
            self._aim()
        self._north = self._north or (ValueTracker(0.0), ValueTracker(0.0))
        for t, value in zip(self._north, (s.north, s.said), strict=True):
            t.node.value = value, 0.0
        azimuth, elevation = self._values["azimuth"], self._values["elevation"]
        self._leans.node.value = L.lean_to_come(azimuth.value, elevation.value), 0.0
        self.node.upright = Upright(*(t.node for t in (azimuth, elevation, *self._north, self._leans)), L.to_come(),
                                    self._values["roll"].node if "roll" in self._values else None)

    def _join_to(self, t, value) -> None:
        """Has the tracker `t` hold `value`, which moves are in."""
        stated = self._stated_base(t)
        t.node.value = value, 0.0
        self._joined[id(t)] = stated, t.node.base("value")[0]

    def _first_came(self, s: Pose):
        """How far it has come by what it follows from the first frame on."""
        at = s.stands if self._stands is not None else s.target
        by = L.dot([self._since(v, v) for v in at], s.back)
        return mul(-1.0, by if self._stands is not None else add(self._since(s.distance, s.distance), by))

    def _since(self, value, base):
        """How much more `value` is than `base` on the first frame."""
        from palladion.core.lighting import _Unknown

        try:
            return add(value, -_at_start(base))
        except _Unknown:
            _refuse("a distance that is to be sharp is counted from where the camera first stood, which follows a value here that "
                    "is known only as the film plays: give the camera the thing itself, `camera.focus = x`",
                    self._said.get("focus", self._said.get("sharp_between")))

    def _join(self) -> list:
        """Has moves of the camera that overlap go together as those of any object do (`timeline/moves.py` on it), and a value
        of the lens that goes over to a value which changes go on following it.

        A clip holds what it ends on, and a tracker takes one at a time. So each such move is a tracker of its own that goes
        from 0 to 1, its share, and what the camera goes by is worked out from all of them, in the order they start. A travel
        goes so far the way that the moves before it have the camera look at that moment, an orbit adds its angles. A `set`
        ends at what it states: it goes there from what the moves before it give, and one of them that is still running then
        goes on from there by what it has left.

        Gives how far ahead each takes what it looks at, where that is asked for (`_coming`) and the camera turns; None where
        it is put at a place, whose course has counted that already."""
        moves, own = self._own_moves(), set()
        for m in moves:  # one played again is a copy, which has its own
            if id(m._shares) in own:
                m._shares = {}
            own.add(id(m._shares))
            m._held, m._kept = [], {}
        moves, order = _as_they_start(moves, self._scene)
        self.node.upright = None
        if placed := self._is_placed(moves):
            self._go_by_course(moves, order)
        far, nearing = self._values["distance"], {}  # by the move: how it brings the camera nearer (`place.nearing`)
        pose = [] if placed else [*self._turning(), far, self._values["fov"], *self._target]
        together = order is not None and any(
            not (order.before(a, b) or order.before(b, a)) for i, b in enumerate(moves) if any(map(b._moves, pose))
            for a in moves[:i] if any(map(a._moves, pose)))
        turns = any(m._moves(t) or is_expr(self._stated_base(t)) for t in self._turning() for m in moves)
        together = together or not placed and self._came is not None and turns and any(m._moves(t) for t in self._target for m in moves)

        def as_it_is(m, i):
            """What stands in for a tracker as it is when `m` starts, which is known once all of them are gone through."""
            def of(t):
                base = self._stated_base(t)
                if not is_expr(base) and not any(k._moves(t) for k in moves[:i]):
                    return base
                return m._kept.setdefault(id(t), (t, ValueTracker(0.0)))[1].value
            return of

        went = {}  # by the move: how far ahead it takes what it looks at
        looks = {}  # by the move, and which angle: that before it
        alone = [*self._lens.values(), *self._finish.trackers()]  # each goes by itself, whatever the pose does
        for t in (*pose, *alone):
            lens = any(t is x for x in alone)
            mine = [m for m in moves if m._moves(t)]
            if not (lens and (self._overlap(mine) or any(m._changes_by_itself(m._ends[t][0]) for m in mine)) or together and not lens):
                continue
            stated = value = self._stated_base(t)
            for i, m in enumerate(moves):
                looks[id(m), id(t)] = value
                if not m._moves(t):
                    continue
                if t not in m._ends:  # it travels
                    angles = [looks[id(m), id(a)] for a in self._turning()]
                    by = [m._filled(v, as_it_is(m, i)) for v in m._by]
                    way = _going(_axes(*angles), by)[next(k for k, x in enumerate(self._target) if x is t)]
                    value = add(value, mul(m._share("travel"), way))
                    went[id(m)] = mul(m._share("travel"), by[0])
                    continue
                before = value
                own, (end, by) = m._share(t), m._ends[t]
                end = m._filled(end, as_it_is(m, i))
                if by:
                    value = add(value, mul(own, end))
                elif t is self._lens.get("focus"):
                    value = 1.0 / _between(1.0 / value, 1.0 / end, own)
                else:
                    running = [] if lens or order is None else [k for k in moves[:i] if not order.before(k, m)]
                    then = m._when_it_ends(value, running)
                    left = 0.0 if then is value else add(value, mul(-1.0, then))
                    if t is far:
                        nearing[id(m)] = times = L.nearing(then, end)
                        value = add(L.from_by_ratio(then, end, times, own), left)
                    elif id(m) in nearing and any(t is x for x in self._target):
                        value = add(add(end, mul(L.left_by_ratio(own, nearing[id(m)]), add(then, mul(-1.0, end)))), left)
                    else:
                        value = add(_between(then, end, own), left)
                    if any(t is x for x in self._target):
                        back = _axes(*(looks[id(m), id(a)] for a in self._turning()))[0]
                        way = mul(add(value, mul(-1.0, before)), -back[next(k for k, x in enumerate(self._target) if x is t)])
                        went[id(m)] = add(went.get(id(m), 0.0), way)
            t.node.value = value, 0.0
            self._joined[id(t)] = stated, t.node.base("value")[0]
        if not placed:
            for m in moves:
                for t, kept in m._kept.values():
                    kept.node.value = looks.get((id(m), id(t)), t.value), 0.0
        return None if placed else [*went.values()]

    def _overlap(self, moves) -> bool:
        from palladion.timeline.order import may_overlap

        return may_overlap(moves, self._scene.timeline)

    def _without_layers(self, root) -> None:
        """Refuses what acts on nothing in a scene none of which stands in the world."""
        from palladion.timeline.view import in_world

        solid = in_world(root, cameras=False) is not None
        for name, site in self._said.items():
            if name == "travel" and solid:
                continue
            word = f"camera.{name}(...)" if name in ("travel", "sharp_between") else f"camera.{name}"
            if solid and name in ("aperture", "focus", "sharp_between"):
                _refuse(f"{word} acts on drawings that have a distance, and this scene holds solids, which have no lens yet. Put a "
                        "picture that is soft already behind them: `P.Box(16, .1, 9, color=P.ImagePaint(\"soft.png\"))`", site)
            _refuse(f"{word} acts on what stands in the world, and " + (
                "of a 3D scene it is not built yet: it acts on drawings that have a distance" if solid else
                "nothing in this scene does: give the drawings it is for a distance, `hills.at_distance(60)`; to move over a "
                "flat picture, write `camera.frame.animate.move_to(...)` or `.scale(...)`"), site)

    # -- the picture -------------------------------------------------------------------------
    def _in_frame(self, p) -> tuple:
        """Where `p` is drawn, (across, up), and how many units of the frame one of the scene takes there."""
        right, up, ahead = self._from_eye(p)
        deep = X.maximum(ahead, _NEAREST)
        k = float(current_theme().frame_y_radius) / (X.tan(0.5 * self.fov) * deep)
        return right * k, up * k, k

    def _glass(self):
        if self._scene is None:
            raise ValueError("this Camera is no scene's yet: give it to one, `Scene(camera=...)`, and ask `scene.camera`")
        return world.glass(self._scene)

    def _from_eye(self, p) -> tuple:
        """How far across, up and ahead of it `p` is."""
        v = [add(p[k], mul(-1.0, self._target[k].value)) for k in range(3)]
        back, right, up = (add(add(mul(v[0], a[0]), mul(v[1], a[1])), mul(v[2], a[2])) for a in self._axes())
        if (aside := self._aside()) is None:
            return right, up, self.distance - back
        x, y, z = L.towards(aside)
        return add(right, mul(self.distance, x)), add(up, mul(self.distance, y)), -1.0 * self.distance * z - back

    def _across(self, p) -> tuple:
        """How far across, up and ahead of the eye `p` is, the eye being where `camera.frame` moves it."""
        glass, (right, up, ahead) = self._glass(), self._from_eye(p)
        zoom = glass.read("scale", 0)
        nearer = glass.read("distance") * (1.0 - 1.0 / zoom)
        return add(right, glass.read("translation", 0) / zoom), add(up, glass.read("translation", 1) / zoom), ahead - nearer

    def _seen_at(self, p) -> tuple:
        """`_in_frame` of a scene whose frame moves, whose lens is shifted, or of which some stands in the world."""
        x, y, ahead = self._across(p)
        k = float(current_theme().frame_y_radius) / (X.tan(0.5 * self.fov) * X.maximum(ahead, _NEAREST))
        glass = self._glass()
        return x * k + glass.read("lens_shift", 0), y * k + glass.read("lens_shift", 1), k

    def _sight(self, p, on=lambda x, y, k: (x, y)):
        """Where `p` is seen, and what `on` makes of it, as a point of the layout."""
        def whole():
            return world.on_glass(self._scene, *on(*self._seen_at(p)))

        if used := self._scene is not None and world.in_use():
            x, y = whole()
        else:
            x, y = on(*self._in_frame(p))
        if self._scene is not None:  # the camera may be rolled by a line that comes later
            world.note_sight(self._scene, (x, y), whole, whole=used, rolled=self._looks_by())
        return point([x, y, 0.0])

    def _drawing_at(self, of, p):
        """Where the point `p` of the layout is seen, `of`, a flat drawing, being laid out there."""
        self._glass()
        node = world.seen_node(vars(of).get("_real", of))
        if world.on_plane(vars(of).get("_real", of)):
            seen = world.planes.seen_at(node, p[0], p[1])
            return point([*world.on_glass(self._scene, seen[0], seen[1]), 0.0])
        a, b, c, d, e, f = (node.read_seen(i) for i in range(6))
        x, y = world.on_glass(self._scene, a * p[0] + c * p[1] + e, b * p[0] + d * p[1] + f)

        def when_turned():
            seen = world.planes.seen_at(node, p[0], p[1])
            return world.on_glass(self._scene, seen[0], seen[1])

        world.note_turn(vars(of).get("_real", of), (x, y), when_turned)
        return point([x, y, 0.0])

    def project(self, of) -> np.ndarray:
        """The point of the frame where an object's centre, or a point of the world, is seen at each moment. A 2D object
        placed by it stays there: `label.always.next_to(scene.camera.project(ball), P.UP)`."""
        if _drawn(of):
            return self._drawing_at(of, of.live.get_center())
        return self._sight(_seen_point(of))

    def label(self, words, at, side=C.UP, buff: float = 0.2):
        """`words` (any 2D object) beside a thing of the world, on the `side` of the frame named, `buff` away from its
        edge there; returns them. They stay upright, at one size and in front of the scene while the camera or the thing
        moves."""
        side = np.sign(np.asarray(side, float)[:2])
        if _drawn(at):
            edge = self._drawing_at(at, at.live.get_critical_point(np.array([*side, 0.0])))
            words.always.next_to(edge, np.array([*side, 0.0]), buff=buff)
            return words
        p, reaches = _seen_point(at), [None, None]
        if isinstance(at, Mobject):  # to the edge of its box, as far as that reaches over the frame
            live = at if is_view(at) else at.live
            half = [0.5 * (live.get_critical_point(d)[i] - live.get_critical_point(-np.asarray(d))[i])
                    for i, d in enumerate((C.RIGHT, C.UP, C.OUT))]

        def edge(x, y, k):
            if isinstance(at, Mobject):
                for i, axis in enumerate(self._axes()[1:]):
                    if side[i]:
                        reaches[i] = add(add(mul(half[0], abs(axis[0])), mul(half[1], abs(axis[1]))),
                                         mul(half[2], abs(axis[2]) if is_expr(axis[2]) else abs(float(axis[2]))))
            return tuple(v + float(s) * k * reach if reach is not None else v
                         for v, s, reach in zip((x, y), side, reaches))

        words.always.next_to(self._sight(p, edge), np.array([*side, 0.0]), buff=buff)
        return words

    def labels(self, names, *, around=None, within=None, beside: bool = False, on: bool = False, hidden_opacity: float = 0.0,
               font_size: float | None = None, color=None, gap: float = .14, buff: float = .35, edge: bool = True,
               key: str | None = None):
        """Names on things in space, which stand clear of one another and of the thing, move calmly while the camera and the
        things move, and go while their part is hidden:

            names = scene.camera.labels({heart["aorta"]: "Aorta", heart["apex"]: "Apex"})
            scene.play(P.FadeIn(names))                     # one after another; or names["Aorta"], as the voice comes to it
            scene.play(heart.animate.rotate(200 * P.DEGREES, axis=P.OUT), run_time=8)

        `names` is `{part: words}`, or a list of such pairs. A part is a thing of the scene, or a part of one, whose leader the
        build ends on a point of it that is seen; a point of a thing, `skull.point_at((x, y, z))`; a point of the world, which
        may follow what moves; a place that says itself when it is seen; or several of these in a tuple, for a leader to each.
        Words are text, or any flat object. The first ones have the first choice where there isn't room for all.

        They stand in two columns left and right of `around` (what is named, whole, unless it is given), each about level with
        its part; where that has no room, or with `beside=True`, each stands beside its part; with `on=True` on it, with no
        leader. `within` is the area they stay in, `gap` the least room between two, `buff` that between a column and the thing.
        A name whose part is hidden goes, and comes back with it; with `hidden_opacity=.35` it stays, that faint.
        `names["Aorta"].seen` is a value, 1 while the part is seen and 0 while it is hidden. `edge=False` leaves out the dark
        (behind dark words, light) edge that keeps them readable on the thing.

        All of a shot is planned when the scene is built: of an edit of the camera's way comes a new plan, in which a name may
        stand elsewhere. Of two calls the later one's names keep clear of the earlier one's."""
        from .labels import FONT_SIZE, Labels

        return Labels(self, names, around=around, within=within, beside=beside, on=on, hidden_opacity=hidden_opacity,
                      font_size=FONT_SIZE if font_size is None else font_size, color=color, gap=gap, buff=buff, edge=edge, key=key)


def _as_they_start(moves, scene) -> tuple:
    from palladion.timeline.order import as_they_start  # with it comes the narration, which only a scene handed over needs

    return as_they_start(moves, scene.timeline, scene.core)


def _all(it) -> list:
    """`it`, and all that it holds."""
    from palladion.timeline.animation import held

    return [it, *(x for i in held(it) for x in _all(i))]


def _before(item, m) -> tuple:
    """(whether the move `m` is in `item`, the camera's moves there that are over before it starts)."""
    from palladion.timeline.animation import Sequential, held
    from palladion.timeline.composition import Succession

    if item is m:
        return True, []
    out = [item] if isinstance(item, CameraMove) else []
    for it in held(item):
        found, moves = _before(it, m)
        if found:
            return True, out + moves if isinstance(item, (Sequential, Succession)) else moves
        out += moves
    return False, out


class CameraMove(Animation):
    """`view.animate`: each quantity of the camera from where it is when the animation starts to what the chain
    states."""

    def __init__(self, view: Camera, picture_speed=None, **timing):
        self._pace, self._found = None, None  # how fast the picture goes, in place of a run time; and that time, by what is before it
        if picture_speed is not None:
            speed = fold(picture_speed)
            if "run_time" in timing:
                _refuse("camera.animate(run_time=..., picture_speed=...): each says how long it takes. State one")
            if is_expr(speed) or isinstance(speed, bool) or not isinstance(speed, (int, float)) or not 0 < speed < math.inf:
                _refuse(f"camera.animate(picture_speed={picture_speed!r}): how many widths of the frame the picture goes in a second where "
                        "it goes fastest, above 0: .25 is a quarter")
        super().__init__(*view._target, *view._values.values(), **timing)
        self._view, self._ends, self._by = view, {}, None
        self._pace = None if picture_speed is None else float(speed)
        # What nobody stated, nor made every animation's (`Animation.set_default`): how long it takes, then by how far it goes
        # (`pace.natural`), and its ease.
        said = {*timing, *getattr(Animation.__dict__["__init__"], "keywords", ())}
        self._unsaid = "run_time" not in said and picture_speed is None and self._length == ("fixed", 1.0)
        self._own_ease = "rate_func" not in said and self._rate_func is smooth
        self._way = self._evened = None  # what it goes along, in place of straight to `_to_place`; and that evenly for the eye
        # The place it goes to, the turn, and the azimuth that says which way is up straight above (`Camera._placing`).
        self._to_place = self._to_turn = self._to_home = None
        self._to_up = None  # which way of the world is up in the picture then
        # Where moves are made one (`Camera._join`): by the camera's tracker, or "travel", how far this has come; and what
        # holds the shares of those that are still running as this ends, each with what it holds.
        self._shares, self._held = {}, []
        self._kept = {}  # by the id of a value: it, and what holds it as it is when this starts (`course.py`)
        # By the id of its node: what stands in a value for one of the camera's own as that is when this starts, and that one.
        self._own = {}
        # What gives the focus by a distance, with the farthest of these; and how much nearer `camera.frame` is by then.
        self._focus, self._zoomed = None, 0.0

    @property
    def length(self):
        by_itself = self._pace is not None or self._unsaid and self._until is None and self._view._scene is not None and self._turns_or_goes()
        return ("fixed", self._takes()) if by_itself else self._length

    @length.setter
    def length(self, value) -> None:
        self._length, self._pace, self._unsaid = value, None, False

    @property
    def rate_func(self):
        """The camera's own ease, Manim's for what is done to the picture alone; or the one that is stated."""
        return smootherstep if self._own_ease and self._turns_or_goes() else self._rate_func

    @rate_func.setter
    def rate_func(self, value) -> None:
        self._rate_func, self._own_ease = value, False

    def _turns_or_goes(self) -> bool:
        """Whether it moves the camera, and not the lens or the picture alone."""
        view = self._view
        return bool(self._by or self._to_place or self._to_turn or self._to_up) or any(
            t in self._ends for t in (*view._target, *view._values.values()))

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new._found = new._evened = None
        return new

    def _takes(self) -> float:
        """How many seconds it takes for the picture to go as fast as `picture_speed` says where it goes fastest, in whole frames."""
        view, scene = self._view, self._view._scene
        if scene is None:
            _refuse("camera.animate(picture_speed=...): this Camera is no scene's yet: give it to one, `Scene(camera=...)`")
        whole = scene.timeline
        if self._found is not None and self._found[1]:
            return self._found[2]
        placed, before = (False, []) if whole is None else _before(whole, self)
        before = [m for m in before if m._view is view]
        by = [*map(id, before)], len(self._ends), self.rate_func, *map(id, (self._to_place, self._to_turn, self._to_up, self._by))
        if self._found is not None and self._found[0] == by:
            self._found = by, placed, self._found[2]
            return self._found[2]
        if self._found is not None and placed and self._unsaid:  # in a group, which has counted with it
            self._found = by, placed, self._found[2]
            return self._found[2]
        if self._found is not None and placed:
            _refuse("camera.animate(picture_speed=...) after another move of the camera in one play: how long it takes goes by where that "
                    "leaves the camera. Play them one after the other, or state its run_time", self.site)
        self._found = by, True, 1.0  # as long as any, while it is found out
        try:
            took = self._timed(before, view._when(self)[0] if placed else view._now())
        except BaseException:
            self._found = None
            raise
        frame = scene.core.frame
        self._found = by, placed, max(1, math.ceil(took * T.FLICKS_PER_SECOND / frame - 1e-6)) * frame / T.FLICKS_PER_SECOND
        return self._found[2]

    def _timed(self, before: list, starts: float) -> float:
        view, fine = self._view, np.linspace(0, 1, 49 if self._unsaid else 241)
        course = Course(view, view._pose(view._levelled_base), before, None)
        s, of = course.settled(), []
        for p in fine.tolist():
            n = course._step(s, self, float(self.rate_func(p)))
            axes, aside = _axes(n.azimuth, n.elevation, add(n.roll, n.lean)), n.aside
            back, right, up = axes if aside is None else L.turned_aside(axes, aside)
            of += [*n.stands, *n.target, n.fov, *right, *up, *back]
        found = L.over_time(of, np.array([starts]), view._animated(), view._box_now if self._unsaid else None)
        if found is None and self._unsaid:
            return 1.0
        if found is None:
            _refuse("camera.animate(picture_speed=...): where this goes from or to is known only as the film plays, and so is how long it "
                    "takes. State its run_time", self.site)
        found = found.reshape(len(fine), 16)
        turned = self._to_turn is not None or self._to_up is not None or any(
            view._values[n] in self._ends for n in ("roll", "seen_x") if n in view._values)
        turns = found[:, 7:].reshape(-1, 3, 3).transpose(0, 2, 1) if turned else None
        if self._unsaid:
            return P.natural(found[:, :3], found[:, 3:6], found[:, 6], turns)
        wide, high = view._scene.core.frame_size
        took = P.lasts(self._pace, fine, found[:, :3], found[:, 3:6], found[:, 6], turns, float(wide) / float(high))
        if took is None:
            _refuse("camera.animate(picture_speed=...): this moves no picture, so that says nothing of how long it takes. State its run_time",
                    self.site)
        return took

    def __call__(self, **timing) -> CameraMove:
        self._guard_recording("__call__")
        if self._ends or self._by or self._to_place or self._to_turn or self._to_up:
            raise TypeError("view.animate(...) takes its timing once, before its first method")
        return CameraMove(self._view, **timing)

    def set(self, **values) -> CameraMove:
        self._guard_recording("set")
        if self._by and ("look_at" in values or "at" in values):
            self._refuse_two()
        view = self._view
        values = view._finish.opened(values, played=True)
        values = {n: self._as_it_is(v, view._makes(n)) for n, v in values.items()}
        if values.get("focus") is not None:
            self._note_focus("camera.focus = {:g}", values["focus"])
        if "up" in values:
            view._said_together(values)
            self._to_up = view._upward(values.pop("up"))
        values, at, turn, home = view._placing(values)
        self._to_place, self._to_turn = at or self._to_place, turn or self._to_turn
        self._to_home = self._to_home if home is None else home
        self._to(view._stated(values))
        self._one_way()
        return self

    def _as_it_is(self, value, of: list):
        """`value`, with a stand-in for what it has of the trackers `of`: that is as it is when this starts."""
        def stand_in(t):
            node, got = next(((n, g) for n, (g, own) in self._own.items() if own is t), (None, None))
            if node is None:
                got = ValueTracker(0.0)
                self._own[id(got.node)] = got, t
            return got.value

        return _with(value, {id(t.node): t for t in of}, stand_in)

    def _filled(self, value, by):
        """`value`, what stands in it for one of the camera's own being `by` of that."""
        return fold(_with(value, {n: t for n, (_, t) in self._own.items()}, by)) if self._own and is_expr(value) else value

    def _changes_by_itself(self, value) -> bool:
        """Whether `value` goes on changing once this has started."""
        value = fold(value)
        return is_expr(value) and any(e.op != X.Op.Const and id(getattr(e.owner, "node", None)) not in self._own for e in X.leaves(value))

    def _one_way(self) -> None:
        """Refuses what says where it goes, or how it turns, twice in one animation."""
        view = self._view
        said = {"seen_at" if n == "seen_x" else n: True for n, t in view._values.items() if t in self._ends and n not in ("fov", "seen_y")}
        if view._target[0] in self._ends:
            said["look_at"] = True
        if self._to_place is not None:
            said["at"] = True
        if self._to_turn is not None:
            said["turn"] = True
        if self._to_up is not None:
            said["up"] = True
        view._said_together(said)
        if self._to_place is not None and "azimuth" in said:
            _refuse("camera.animate: `at` goes straight to a place, and an angle goes round. State one, or play them one after the other")

    def _to(self, ends: list) -> CameraMove:
        for tracker, value in ends:
            self._ends[tracker] = value, False
            if not any(tracker is m for m in self.mobjects):  # the lens's, which few cameras have
                self.mobjects = (*self.mobjects, tracker)
        return self

    def _note_focus(self, said: str, *given) -> None:
        """Keeps what gives the focus by numbers, for `Camera._told_of_focus`."""
        self._focus = None
        if self._view._scene is not None and all(_is_distance(x) and isinstance(fold(x), float) for x in given):
            self._focus = said.format(*map(fold, given)), max(map(fold, given))
            self._zoomed = world.zoomed(self._view._scene) or 0.0

    def sharp_between(self, near, far) -> CameraMove:
        """The lens goes to where all from `near` to `far` is sharp (`Camera.sharp_between`)."""
        self._guard_recording("sharp_between")
        self._note_focus("camera.sharp_between({:g}, {:g})", near, far)
        return self._to(self._view._between_ends(near, far))

    def travel(self, forward=0.0, aside=0.0, up=0.0) -> CameraMove:
        """The camera goes so many units forward, to its right and upwards, as it looks when the animation starts, or as an
        animation that started before it and goes on turns it meanwhile."""
        self._guard_recording("travel")
        view = self._view
        by = tuple(self._as_it_is(v, view._makes("at")) for v in _way(forward, aside, up))
        if self._to_place is not None or any(t in self._ends for t in view._target):
            self._refuse_two()
        view._posed = True
        view._said.setdefault("travel", call_site())
        self._by = by if self._by is None else tuple(map(add, self._by, by))
        return self

    def _moves(self, tracker) -> bool:
        if tracker in self._ends or bool(self._by) and any(tracker is t for t in self._view._target):
            return True
        if self._to_up is not None and tracker is self._view._values["roll"]:
            return True
        placed = self._to_place is not None or self._to_turn is not None
        return placed and any(tracker is t for t in (*self._view._target, *self._view._values.values()))

    def _share(self, of):
        return self._shares.setdefault(of, ValueTracker(0.0)).value

    def _when_it_ends(self, value, running: list):
        """`value`, with the shares of the moves `running` held from this one's end on."""
        shares = {id(t.node): t for k in running for t in k._shares.values()}
        kept = {}

        def leaf(e):
            if e.op != X.Op.Read or (t := shares.get(id(getattr(e.owner, "node", None)))) is None:
                return None
            if id(t) not in kept:
                kept[id(t)] = ValueTracker(t.value)
                self._held.append((kept[id(t)], t))
            return kept[id(t)].value

        return X.replace_leaves([value], leaf)[0] if shares and is_expr(value) else value

    @staticmethod
    def _refuse_two() -> None:
        _refuse("camera.animate: travel(...) and set(look_at=...), or set(at=...), in one animation both move the camera: state one, "
                "or play them one after the other")

    def orbit(self, azimuth=0.0, elevation=0.0) -> CameraMove:
        self._guard_recording("orbit")
        self._view._posed = True
        for name, more in (("azimuth", azimuth), ("elevation", elevation)):
            tracker, more = self._view._values[name], self._as_it_is(fold(more), self._view._makes(name))
            if is_expr(more) or more:
                value, by = self._ends.get(tracker, (0.0, True))
                self._ends[tracker] = add(value, more), by
        self._one_way()
        return self

    def changes(self) -> list[Change]:
        def at_its_start(t):
            return t.node.read("value", 0, captured=True)

        def moved(end, by):
            def value(p, cur):
                r = self.rate_func(p)
                return add(cur[0], mul(r, end if by else add(end, mul(-1.0, cur[0])))), 0.0
            return value

        view = self._view
        far = view._values["distance"]

        def nearer(end):  # by ratio, each power of ten in the same time
            return lambda p, cur: (L.from_by_ratio(cur[0], end, L.nearing(cur[0], end), self.rate_func(p)), 0.0)

        def beside(end):  # what it looks at, on the straight way that this makes
            times = L.nearing(far.node.read("value", 0, captured=True), self._filled(self._ends[far][0], at_its_start)) if far in self._ends else None
            return moved(end, False) if times is None else (
                lambda p, cur: (add(end, mul(L.left_by_ratio(self.rate_func(p), times), add(cur[0], mul(-1.0, end)))), 0.0))

        def going(t, end, by):
            return focused(end) if t is view._lens.get("focus") else moved(end, by) if by else nearer(end) if t is far else (
                beside(end) if any(t is x for x in view._target) else moved(end, by))

        def focused(end):  # evenly in how soft things are, which goes by 1 / distance
            return lambda p, cur: (1.0 / _between(1.0 / cur[0], 1.0 / end, self.rate_func(p)), 0.0)

        def share(p, cur):
            return self.rate_func(p), 0.0

        whole = "pose" in self._shares  # what the camera goes by goes by one share (`course.py`)
        pose = {*view._target, *view._values.values()} if whole else ()
        out = [Change(self._shares[t].node, "value", share) if t in self._shares else
               Change(t.node, "value", going(t, end, by))
               for t, (end, by) in ((t, (self._filled(e, at_its_start), by)) for t, (e, by) in self._ends.items()) if t not in pose]
        out += [Change(kept.node, "value", lambda p, cur, t=t: (t.value, 0.0)) for kept, t in self._held]
        if whole:
            out.append(Change(self._shares["pose"].node, "value", share))
            if "progress" in self._shares:
                out.append(Change(self._shares["progress"].node, "value", lambda p, cur: (p, 0.0)))
        out += [Change(t.node, "value", lambda p, cur: (cur[0], 0.0)) for _, t in self._kept.values()]
        if "travel" in self._shares:
            out.append(Change(self._shares["travel"].node, "value", share))
        elif self._by and not whole:
            angles = [t.node.read("value", 0, captured=True) for t in view._turning()]
            out += [Change(t.node, "value", moved(way, True))
                    for t, way in zip(view._target, _going(_axes(*angles), [self._filled(v, at_its_start) for v in self._by]), strict=True)]
        return out


def camera_of(scene) -> Camera:
    """`scene.camera`: the one the scene was given, or its own, made when first asked for."""
    held = scene.__dict__.get("_camera_handle")
    if held is None:
        held = scene._camera_handle = Camera()._give(scene)
        held._posed = False
    return held


def default_pose(tree) -> CameraNode | None:
    """The camera written for a scene that shows 3D content and poses none: `tree` is its nodes, each with its parent's
    place among them."""
    from palladion.core import Light, Lines, Node, Surface

    nodes = [n for n, _ in tree]
    if any(isinstance(n, CameraNode) for n in nodes):
        return None
    of = next((n for n in nodes if isinstance(n, (Surface, Lines)) or n.embedding == Node.EMBEDDINGS["planar_in_world"]),
              next((n for n in nodes if isinstance(n, Light) and n.picture is not None and not n.unseen), None))
    if of is None:
        return None
    made = (Camera(elevation=0) if isinstance(of, Light) else Camera()).node  # a sky alone is seen as one looks at it: level
    camera = CameraNode(key="palladion.default_camera")
    for name in ("translation", "rotation", "vertical_fov"):
        setattr(camera, name, tuple(_at_start(c) for c in made.current(name)) if name != "vertical_fov" else
                _at_start(made.current(name)))
    camera.site = of.site  # a report on it names what it is there for
    return camera


def _at_start(e) -> float:
    from palladion.core.lighting import _Start

    return float(_Start().at_start(e)) if is_expr(e) else float(e)


__all__ = ["Camera"]
