"""Drawings on planes in the world (C4; docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md): floors, walls and turned
cards beside the upright ones of `world.py`, whose entries these are (package.fbs WorldLayer.plane, on, on_as).

- **What an author says stays on the object** (`OnPlane`) until the timeline is compiled, and is worked out there from how the
  camera first stands (`Eye`): so a `fov`, a shifted lens or a height that a later line gives counts as well.
- **A plan keeps its own coordinates.** What takes it to its place is the transform of a group that is put round it (`Laid`), so
  what lies on it is drawn in the same numbers, a place `at=` is one of them, and what moves in it moves in units of the world.
  So it is with one that stands `at=` a place: it is drawn in units of the world, about its foot.
- **As seen, nothing is moved:** the plane alone is found, by the places of the drawing in the frame and how far they are said
  to be.
- **Where its edges and its foot are is taken as the words are said:** what is moved after that has moved there."""

from __future__ import annotations

import math
from dataclasses import dataclass, field, replace

import numpy as np

from palladion import expr as X
from palladion.core import Group
from palladion.expr import call_site

from . import at_line, in_frame
from .frame import add, mul
from .handle import Mobject
from .tracker import ValueTracker
from .values import Vector, fold, is_expr

_SIDES = {"left": ("left", "right"), "bottom": ("bottom", "top")}


@dataclass(eq=False)
class OnPlane:
    """How an object is on a plane or on a ground, as its author said it. `how`: "plan" or "seen", on a plane, its own or that
    of `on`; "stands", upright on `on`; "card", at its distance and turned."""

    how: str
    site: tuple
    on: Mobject | None = None
    height: float | None = None  # of a level plane, over the eye
    surface: object = None  # of one that is found by places of a picture, the `P.Ground` or the surface of one (palladion/ground.py)
    near: float = 0.0  # how far ahead of the eye a plan's (0, 0) is
    ends: tuple | None = None  # of one seen by two distances: "left" or "bottom", and of each the place in the layout and how far it is
    places: tuple = ()  # of one that is seen: in the layout, those by which it may stand
    foot: tuple | None = None
    at: tuple | None = None  # the trackers of a place of the ground's plan, and of a height over it
    hangs: bool = False  # it was given a height over the ground, and is no part of that: the ground hides what of it is lower
    turns: tuple | None = None  # of a card: the axis, the point it goes round, and the tracker of the angle
    went: list = field(default_factory=list)  # where it was sent: of each the place, the height, None as it was, and the line
    laid: tuple = field(default_factory=lambda: tuple(ValueTracker(v) for v in (0.0, 0.0, 1.0)))  # of its group: the shift, the size

    @property
    def flat(self) -> bool:
        return self.how in ("plan", "seen")


def of(h) -> OnPlane | None:
    return vars(vars(h).get("_real", h)).get("_on_plane")


def named(h) -> str:
    """It, in a message: what it is, and of how many."""
    said = repr(h)
    return said if len(said) < 60 else f"<{type(h).__name__} of {len(h.get_family()) - 1} things>"


class _Level(Mobject):
    """What a `P.Ground(below=...)` is in the scene, or a wall or a level of a painted one: a plan without a drawing, whose (0, 0) is under where the
    camera first stands, or where that surface begins."""

    def __init__(self, ground):
        from palladion.ground import Ground

        super().__init__(Group(type_name="Ground"))
        self.ground, self.homes = ground, {}  # by the id of a scene, the one that is there
        level = isinstance(ground, Ground)
        self._of = f"P.Ground({'below' if ground.below > 0 else 'above'}={abs(ground.below):g})" if level else repr(ground)
        _lay(self, OnPlane("plan", call_site(), height=-ground.below if level else None, surface=ground if ground.ground.is_painted else None), None, "Ground")

    def __repr__(self) -> str:
        return self._of


def _painted(ground) -> bool:
    """Whether it is of a painted `P.Ground`, which its painter's eye sees and not the scene's camera."""
    from palladion.ground import Surface

    return isinstance(ground, Surface) and ground.ground.below is None


def level(ground, word: str):
    """The object of the scene that a ground of the world is; anything else as it is."""
    from palladion.ground import Ground, Surface

    if not isinstance(ground, Surface):
        return ground
    if _painted(ground):
        raise ValueError(f"{word}: a painted ground is seen by its painter's eye, and has no place before the scene's camera. For what lies or stands in "
                         "the world, take `P.Ground(below=1.6)`, 1.6 under the camera, or a drawing by `x.lay_flat(below=1.6)`")
    if not isinstance(ground, Ground) and not ground.ground.is_painted:
        raise NotImplementedError(f"{word}: a wall is found by the places of a picture, on a ground that is painted, `P.Ground(below=1.6, horizon=.9)`. A drawing "
                                  "gets a wall's place by the distances of its two edges too, `x.at_distance(left=6, right=60)`")
    if "_level" not in ground.__dict__:
        ground._level = _Level(ground)
    return ground._level


def space_of(ground, scene):
    """A ground of the world as a painter's `Space` has it (palladion/ground.py), for the camera as it first stands: the picture's own plane is
    as far as a unit of the world is one of the picture."""
    return _space(ground, Eye.of(scene))


def _space(ground, eye: Eye):
    from palladion.ground import Eye as Painter, Space

    far = eye.lens / eye.zoom
    foot = -ground.below * eye.up
    x, y = foot[:2] - eye.middle + eye.horizon
    return Space(Painter(*map(float, eye.horizon), 1 / far), eye.up * (1, 1, -1), eye.level * (-1, -1, 1), np.array([x, y, far - (foot[2] - eye.on)]))


# -- what an author says ---------------------------------------------------------------------------
def _number(v, what: str, above: float | None = None) -> float:
    v = fold(v)
    if is_expr(v) or isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v) or above is not None and v <= above:
        raise ValueError(f"{what}: a number" + (f" above {above:g}" if above is not None else "") + f", in units, not {v!r}")
    return float(v)


def _height(word: str, below, above) -> float:
    if (below is None) == (above is None):
        raise TypeError(f"{word}(below=1.6) is a floor, 1.6 under the eye where the camera first stands, and {word}(above=3) a ceiling: "
                        "say one of the two")
    return -_number(below, f"{word}(below=...)", 0) if above is None else _number(above, f"{word}(above=...)", 0)


def _sides(h, word: str, *sides) -> list:
    """The middles of these sides of the box of `h`, in numbers, as it is on the first frame."""
    from palladion.three_d.facing import starts

    from .layer import Layer

    if isinstance(h, Layer) and h.clip is not None:  # what shows of it, not what it holds
        h = h.clip
    over = vars(h).get("_over", 0.0)  # a part of a painting is cut so much wider than it is
    out = [starts(h.get_critical_point(np.array([*d, 0.0]))[:2]) for d in sides]
    if any(p is None or not np.isfinite(p).all() for p in out):
        raise ValueError(f"{word}: {named(h)} is put there by the edges of its drawing, and the script does not know where they are on the first "
                         "frame: place it by numbers before this")
    return [tuple(float(v - over * w) for v, w in zip(p, d)) for p, d in zip(out, sides)]


def _lay(h, said: OnPlane, motion_blur, word: str) -> Mobject:
    """`h` stands so from its first frame on."""
    from . import world
    from .handle import family_nodes, guard_family

    if motion_blur is not None and not isinstance(motion_blur, bool):
        raise TypeError(f"{word}(motion_blur={motion_blur!r}): True blurs it as it or the camera moves, False keeps it sharp")
    world._drawing(h, word)
    guard_family(h)
    world._whole(h, word)
    if said.on is not None:
        _is_ground(h, said, word)
    if said.flat:
        refuse_paints(h, word, said.site)
    world._ANY[0] = True
    in_frame.release(h)
    h._stands = world.Standing(None, motion_blur, said.site)
    world._forget(h)
    h._distance, h._on_plane = None, said
    for n in family_nodes([h], word):
        n.__dict__.pop("stood", None)  # where it stood in a flat picture
    if (painting := vars(h).get("_of_painting")) is not None:
        painting._laid(h)
    return h


def _is_ground(h, said: OnPlane, word: str) -> None:
    from .world import _holder

    ground = said.on
    if not isinstance(ground, Mobject):
        raise TypeError(f"{word}({ground!r}): a drawing stands or lies on a `P.Ground(...)`, or on an object that lies on a plane, as `lay_flat` "
                        "gives one")
    if of(ground) is None or not of(ground).flat:
        whole = _holder(ground)
        raise ValueError(f"{word}(...): {named(ground)} is no ground. " + (
            f"It is a part of {named(whole)}: name that" if whole is not None and of(whole) is not None else
            "Lay it down first, `ground.lay_flat(below=1.6)`, or take `P.Ground(below=1.6)`; what belongs to a card goes into one "
            "group with it"))
    up = ground
    while up is not None:
        if up is h:
            raise ValueError(f"{word}(...): {named(h)} would be on itself")
        up = of(up).on
    if said.how == "stands" and getattr(of(ground).surface, "is_wall", False):
        raise ValueError(f"{word}(...): nobody stands on a wall, {named(ground)}: name the ground, or a level of it. What is painted at an angle, a cart along a "
                         "wall, is laid as it is seen on an upright plane through its foot, `cart.at_distance(on=ground.wall(back_wheel, to=front_wheel))`")
    if of(ground).how == "seen":
        if said.how == "plan":
            raise ValueError(f"{word}(...): {named(ground)} is painted as it is seen, so it has no plan to draw on. Paint this as it is seen too, "
                             "`x.at_distance(on=floor)`, or lay it on a plan under that")
        if said.at is not None:
            raise ValueError(f"{word}(..., at=...): {named(ground)} is painted as it is seen, and has no plan to count in. Leave `at` out, for one who "
                             "is drawn where he stands, or name `P.Ground(below=...)` at the same height")


def _root(ground):
    """The one whose plane it is."""
    while (up := of(ground).on) is not None:
        ground = up
    return ground


# What the engine does not lay on a plane yet (cpp/render/world2d/src/planes.cpp), by what it is a use of, and what is there instead.
# This is the one place that says so: when a paint is drawn there, its line goes.
_NOT_YET = {
    "Shader": ("a shader's paint", "draw the picture it makes once and lay that, `P.ImageMobject(\"floor.png\")`"),
    "brightness": ("a part that is brighter than white", "let the whole of it shine, `P.Layer(*parts).set_brightness(2)`, or lay that part beside "
                   "the others on its own"),
}


def refuse_paints(h, word: str, site) -> None:
    """Refuses, at the author's line, a drawing with a paint that no plane shows yet."""
    from .handle import family_nodes

    from .world import _below

    tops = [] if isinstance(h, _Level) else family_nodes([h], word)
    only = tops[0] if len(tops) == 1 else None  # whose light and blend are the layer's
    for n in [n for top in tops for n in _below(top)]:
        part = next((m for m in h.get_family()[1:] if m.node is n), None)
        light = [fold(v) for v in (n.base("brightness"), *(c.end[0] for c in n.clips("brightness") if isinstance(c.end, tuple)))
                 ] if n is not only and hasattr(type(n), "brightness") else []
        shines = "brightness" if any(is_expr(v) or v > 1 for v in light) else None
        for use in (getattr(n, "fill_paint", None), getattr(n, "stroke_paint", None), getattr(n, "shader", None), getattr(n, "edge", None), shines):
            if use is None:
                continue
            kind = use if use == "brightness" else type(getattr(use, "node", use)).__name__
            what, instead = _NOT_YET.get(kind, (None, None))
            if what is not None:
                from .world import _refuse

                _refuse(f"{word}(...): {named(h)}{'' if part is None else f', by {named(part)} in it,'} is drawn with {what}, which is not drawn on a plane yet: {instead}. "
                        "Upright, `x.at_distance(d)` and `x.stand_on(ground)`, it is drawn as it is", site)


def _first_camera(what: str) -> None:
    """Refuses what counts from the picture of a camera that has moved."""
    from palladion.plot.camera import CameraFrame
    from palladion.three_d.camera import Camera, CameraMove

    def moves(it) -> bool:
        view = getattr(it, "_view", None)
        if isinstance(it, CameraMove) and (it._by, it._way, it._to_place, it._to_turn, it._to_up) == (None,) * 5:
            return not it._ends.keys() <= {t for n, t in view._lens.items() if n in ("focus", "aperture")}  # these move nothing
        return isinstance(view, Camera) or isinstance(getattr(it, "_frame", None), CameraFrame) or any(
            map(moves, (*getattr(it, "items", ()), *getattr(it, "animations", ()))))

    if (state := at_line.script()) is not None and any(map(moves, state._scene()._timeline_items())):
        raise NotImplementedError(f"{what} goes by where it is seen, and the camera has moved by this line: for planes that is not built "
                                  "yet. Say it before the first move of the camera, and bring it in later, `scene.play(P.FadeIn(x))`")


def _no_view(h, word: str) -> None:
    from .handle import is_view

    if is_view(h):
        raise NotImplementedError(f"`.animate.{word}(...)`: it says where a drawing is from the first frame on. What lies there moves in its "
                                  "own drawing, `x.animate.shift(...)`, and who stands on a ground walks by `x.animate.stand_on(ground, at=(x, y))`")


def seen_on_plane(h, given: dict, motion_blur) -> Mobject:
    """`at_distance` with `left` and `right`, `bottom` and `top`, `below`, `above` or `on`."""
    _no_view(h, "at_distance")
    said, site = [n for n, v in given.items() if v is not None], call_site()
    word = f"at_distance({', '.join(f'{n}=...' for n in said)})"
    if set(said) not in ({"left", "right"}, {"bottom", "top"}, {"below"}, {"above"}, {"on"}):
        raise TypeError(f"{word}: a plane is said by one of these: left= and right=, a wall, by how far its two edges are; bottom= and top=, "
                        "a floor or a ramp, by its; below= or above=, level, by how far under or over the eye; on=, the plane of a ground")
    _first_camera(word)
    middle, = _sides(h, word, (0, 0))
    if said[0] == "on":
        return _lay(h, OnPlane("seen", site, on=level(given["on"], word), places=(middle,)), motion_blur, word)
    if said[0] in ("below", "above"):
        height = _height("at_distance", given["below"], given["above"])
        return _lay(h, OnPlane("seen", site, height=height, places=(*_sides(h, word, (0, -1 if height < 0 else 1)), middle)), motion_blur, word)
    side = "left" if "left" in said else "bottom"
    ends = tuple(_number(given[n], f"at_distance({n}=...)", 0) for n in _SIDES[side])
    if ends[0] == ends[1]:
        raise ValueError(f"{word}: both are {ends[0]:g} away, so it leans nowhere: write x.at_distance({ends[0]:g})")
    at = _sides(h, word, *((-1, 0), (1, 0)) if side == "left" else ((0, -1), (0, 1)))
    return _lay(h, OnPlane("seen", site, ends=(side, *zip(at, ends, strict=True)), places=(middle,)), motion_blur, word)


def lay_flat(h, below=None, above=None, near=0.0, motion_blur=None) -> Mobject:
    _no_view(h, "lay_flat")
    height, near = _height("lay_flat", below, above), _number(near, "lay_flat(near=...)")
    return _lay(h, OnPlane("plan", call_site(), height=height, near=near - _sides(h, "lay_flat(...)", (0, -1))[0][1]), motion_blur, "lay_flat")


def lay_on(h, ground, motion_blur=None) -> Mobject:
    _no_view(h, "lay_on")
    return _lay(h, OnPlane("plan", call_site(), on=level(ground, "lay_on(...)")), motion_blur, "lay_on")


def stand_on(h, ground, at=None, foot=None, above=None, motion_blur=None) -> Mobject:
    from .handle import is_view

    if _painted(ground):
        from palladion.ground import stand

        if is_view(h) or above is not None or motion_blur is not None:
            raise NotImplementedError("stand_on: on a painted ground a drawing stands where it is drawn from the first frame on, `girl.stand_on(ground, "
                                      "foot=shoe)`, and goes as it is moved: no above=, no motion_blur= and no `.animate`")
        at_line.stop(h)
        return stand(h, ground, at, foot)
    ground = level(ground, "stand_on(...)")
    if is_view(h):
        if not _goes_there(h, ground, foot, motion_blur):
            raise NotImplementedError("`.animate.stand_on(ground, at=(x, y))` walks on the ground on which one stands `at=` a place already: say that "
                                      "before, `boy.stand_on(square, at=(3, 12))`, with its foot and its motion_blur")
        for tracker, value in _goes(of(h), at, above, call_site()):
            h._vs.view(tracker).set_value(value)
        return h
    at_line.stop(h)
    place = None
    if at is not None:
        place = tuple(ValueTracker(v) for v in (*_place(at), _value(0.0 if above is None else above, "above")))
    elif above is not None:
        raise TypeError("stand_on(ground, above=...): how high over the ground is said of a place on it, with `at=(x, y)`")
    else:
        _first_camera("stand_on(...) without `at=`")
    if isinstance(foot, Mobject):  # a shoe
        foot, = _sides(foot, "stand_on(foot=...)", (0, 0))
    elif foot is not None:
        if any(isinstance(p, (Mobject, tuple, list, np.ndarray)) for p in tuple(foot)):
            raise NotImplementedError("stand_on(foot=(left, right)): one point of the drawing is on the ground yet, a place or an object of it, "
                                      "`foot=shoe`")
        foot = tuple(_number(v, "stand_on(foot=...)") for v in np.asarray(foot, dtype=object).reshape(-1)[:2])
        if len(foot) != 2:
            raise ValueError(f"stand_on(foot={foot!r}): the point of the drawing that is on the ground")
    else:
        foot, = _sides(h, "stand_on(...)", (0, -1))
    return _lay(h, OnPlane("stands", call_site(), on=ground, foot=foot, at=place, hangs=above is not None), motion_blur, "stand_on")


def _value(v, name: str):
    v = fold(v)
    if not is_expr(v) and (isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v)):
        raise ValueError(f"stand_on({name}=...): numbers, or values that change, not {v!r}")
    return v if is_expr(v) else float(v)


def _place(at) -> tuple:
    if not isinstance(at, (tuple, list, np.ndarray)) or not 2 <= len(at) <= 3:
        raise TypeError(f"stand_on(at={at!r}): a place of the ground's own drawing, (x, y)")
    return tuple(_value(v, "at") for v in at[:2])


def _goes_there(h, ground, foot, motion_blur) -> bool:
    said = of(h)
    return said is not None and said.how == "stands" and _same(said.on, vars(ground).get("_real", ground)) and said.at is not None and (
        foot is None and motion_blur is None)


def _same(a, b) -> bool:
    return a is b or isinstance(a, _Level) and isinstance(b, _Level) and a.ground is b.ground


def _goes(said: OnPlane, at, above, site) -> list:
    """The trackers that change, and what to."""
    if at is None and above is None:
        raise TypeError("stand_on(ground, at=(x, y)): where on it")
    said.went.append((None if at is None else _place(at), None if above is None else _value(above, "above"), site))
    return [*zip(said.at, _place(at) if at is not None else ()), *([(said.at[2], _value(above, "above"))] if above is not None else [])]


def line(h, ground, at=None, foot=None, above=None, motion_blur=None):
    """What `stand_on` on a line after a play does."""
    from palladion.timeline.animation import Parallel

    if _painted(ground):
        raise NotImplementedError(f"stand_on(...) after a play: {named(h)} is on the film already, and what stands on a painted ground does from the first "
                                  "frame on. Say it before a play shows it")
    ground = level(ground, "stand_on(...)")
    if not _goes_there(h, ground, foot, motion_blur):
        raise NotImplementedError(f"stand_on(...) after a play: {named(h)} is on the film already. One that stands `at=` a place of this ground goes to "
                                  "another by it; else say it before a play shows it")
    return Parallel(*(at_line.change(t, "set_value", (v,)) for t, v in _goes(of(h), at, above, call_site())))


def is_card(h) -> bool:
    """Whether `rotate` about an axis across the picture turns it in the world, in place of squashing the drawing."""
    real = vars(h).get("_real", h)
    if at_line.is_shadow(real):
        return False
    if (now := vars(real).get("_restood")) is not None:
        if now == "world":
            raise NotImplementedError(f"rotate(..., axis=...) of {named(real)}, which was given its distance after a play: a card turns in the world where "
                                      "it has stood at one distance from its first frame on. Say `x.at_distance(d)` before a play shows it, or turn "
                                      "the drawing before it gets its distance")
        return False
    return vars(real).get("_stands") is not None


def turned(h, angle, axis, about_point, about_edge) -> tuple:
    """That turn: the tracker of the angle, and how much is added to it. `h` may be a view."""
    from palladion.three_d.facing import starts

    real = vars(h).get("_real", h)
    said, word = of(real), f"rotate(..., axis=...) of {named(real)}"
    if said is not None and said.flat:
        raise NotImplementedError(f"{word}, which lies on a plane: it turns in that plane, `x.rotate(angle)`; a plane that tips over is not built "
                                  "yet, but for a card, `door.at_distance(12).rotate(angle, axis=P.UP)`")
    if said is not None and said.how == "stands" and said.at is None:
        raise NotImplementedError(f"{word}, which stands on a ground as it is seen: give it a place there, `stand_on(ground, at=(x, y))`, and it "
                                  "turns there in its own size")
    axis = np.asarray(axis, float) / np.linalg.norm(axis)
    about = about_point
    if about is None and (about_edge is not None or said is None or said.turns is None):
        about = said.foot if about_edge is None and said is not None else _sides(
            real, word, (0, 0) if about_edge is None else np.asarray(about_edge, float)[:2])[0]
    if about is not None:
        about = starts(tuple(about)[:2])
        if about is None or not np.isfinite(about).all():
            raise NotImplementedError(f"{word} at a distance: the script does not know where the line is that it turns about; give about_point=, a "
                                      "point in numbers")
        about = tuple(map(float, about))
    if said is None:
        said = real._on_plane = OnPlane("card", call_site())
    if said.turns is None:
        refuse_paints(real, "rotate", call_site())
        said.turns = tuple(map(float, axis)), about, ValueTracker(0.0)
    was, there, tracker = said.turns
    if np.linalg.norm(np.cross(was, axis)) > 1e-9 or about is not None and np.linalg.norm(np.subtract(there, about)) > 1e-6:
        raise NotImplementedError(f"{word}, which turns about another line already: a card turns about one. Keep the axis and the edge, or put the "
                                  "second turn into the drawing before it gets its distance")
    return tracker, mul(1.0 if np.dot(was, axis) > 0 else -1.0, angle)


def copied(new, memo: dict) -> None:
    """After a copy: it has values of its own."""
    if (said := vars(new).get("_on_plane")) is None:
        return

    state = at_line.script()

    def mine(trackers) -> tuple:  # as they are at this line
        return tuple(memo.get(id(t)) or ValueTracker((t if state is None else state.state(t)).base) for t in trackers)

    new._on_plane = replace(said, went=list(said.went), at=said.at and mine(said.at), turns=said.turns and (*said.turns[:2], *mine(said.turns[2:])), laid=mine(said.laid))


def rotate(h, angle, axis, about_point, about_edge) -> Mobject:
    """`x.rotate(...)`, and under `.animate`."""
    from .handle import is_view

    tracker, by = turned(h, angle, axis, about_point, about_edge)
    if not is_view(h):
        at_line.stop(h)
    (h._vs.view(tracker) if is_view(h) else tracker).increment_value(by)
    return h


def part_of(whole, new) -> None:
    """`new`, the copy of a part of `whole`, is where that part is."""
    said = of(whole)
    if said.flat:
        new._on_plane = OnPlane(said.how, said.site, on=whole, places=said.places)
    else:
        new._on_plane = said
        copied(new, {})


def companions(h) -> tuple:
    """Its values, which a copy has of its own."""
    said = vars(h).get("_on_plane")
    return () if said is None else (*(said.at or ()), *(said.turns[2:] if said.turns else ()))


# -- what is read of them --------------------------------------------------------------------------
class Spot(Vector):
    """A place of the frame, and how far ahead of the eye what is seen there lies."""

    ahead = None


def point_at(h, place) -> Vector:
    from . import world

    said = of(h)
    if said is None or said.how in ("seen", "card"):
        raise ValueError(f"point_at({place!r}): {named(h)} has no plan of its own. That is what `lay_flat`, `lay_on` and `P.Ground` give, and one that "
                         "stands `at=` a place; where the middle of anything is seen says `scene.camera.project(x)`")
    x, y = (fold(v) for v in tuple(place)[:2])
    tx, ty, size = (t.value for t in said.laid)
    real = vars(h).get("_real", h)
    node = world.seen_node(real)
    node.__dict__["_spot"] = real, call_site()  # refused where it is in no scene
    seen = seen_at(node, add(mul(size, x), tx), add(mul(size, y), ty))
    out = Spot([*world.on_glass(None, seen[0], seen[1]), 0.0])
    out.ahead = seen.ahead
    if said.how == "stands" and said.turns is None:  # upright: all of it is as far
        out.ahead = node.read_seen(6)
        world.note_turn(real, (out.ahead,), lambda: (seen.ahead,))
    return out


def seen_at(node, x, y) -> Spot:
    """Where the point of the layout is seen that a drawing on a plane, `node`, has there."""
    a, b, c, d, e, f, _, g, h, i = (node.read_seen(k) for k in range(10))
    ahead = g * x + h * y + i
    out = Spot([(a * x + c * y + e) / ahead, (b * x + d * y + f) / ahead, 0.0])
    out.ahead = ahead
    return out


# -- in the compile --------------------------------------------------------------------------------
@dataclass(frozen=True)
class Eye:
    """The camera on the first frame, in its own axes: right, up and ahead of where it stands. A place `p` there is seen where the
    layout has `layout(p)`, the camera's own frame counted in."""

    lens: float  # how far ahead a unit is one of the frame
    shift: np.ndarray
    on: float  # how far `camera.frame` has the eye ahead of the camera
    zoom: float
    middle: np.ndarray  # of the frame, in the layout; the eye is as far across
    right: np.ndarray  # level; the way it looks, level; and up
    level: np.ndarray
    up: np.ndarray

    @staticmethod
    def of(scene) -> Eye:
        from palladion.core.lighting import _Unknown
        from palladion.three_d.camera import _at_start, _axes
        from palladion.timeline.view import frame_height, frame_of

        camera = scene.camera
        try:
            pose = camera._pose(camera._stated_base)
            back, right, up = (np.array([float(fold(c)) for c in a]) for a in _axes(*(
                _at_start(v) for v in (pose.azimuth, pose.elevation, add(pose.roll, pose.lean)))))
            shift = np.array([_at_start(v) for v in camera.node.base("lens_shift")])
            lens = 0.5 * frame_height(scene) / math.tan(0.5 * _at_start(pose.fov))
            middle, height = frame_of(scene)
            middle, zoom = np.array([_at_start(v) for v in middle]), frame_height(scene) / _at_start(height)
        except _Unknown:
            from .world import _refuse

            _refuse("what lies on a plane is laid out for the camera of the first frame, and here that follows a value which is known only as "
                    "the film plays: give the camera's place, its fov and its lens_shift in numbers there")
        way = np.array([-back[0], -back[1], 0.0])
        way = way if np.linalg.norm(way) > 1e-6 else np.array([up[0], up[1], 0.0])  # it looks straight down
        way = way / np.linalg.norm(way)
        axes, plane = np.array([right, up, -back]), camera._plane()
        return Eye(lens, shift, plane - plane / zoom, zoom, middle, axes @ np.cross(way, [0.0, 0.0, 1.0]), axes @ way, axes @ [0.0, 0.0, 1.0])

    def size(self, far: float) -> float:
        """How large in the layout a unit is that stands `far` ahead of the camera."""
        return self.lens / (far - self.on) / self.zoom

    @property
    def horizon(self) -> np.ndarray:
        """Where the layout has what is straight ahead."""
        return self.middle + self.shift / self.zoom

    def layout(self, p) -> np.ndarray:
        """Where the layout has what is seen of the place `p`."""
        return (np.asarray(p[:2]) - self.middle) * self.size(p[2]) + self.horizon

    def ray(self, at) -> tuple[np.ndarray, np.ndarray]:
        """The eye, and from it to what is seen at the layout's point `at`, a unit ahead."""
        return np.array([*self.middle, self.on]), np.array([*((np.asarray(at, float)[:2] - self.horizon) * self.zoom / self.lens), 1.0])

    def place(self, at, far: float) -> np.ndarray:
        """What is seen there, `far` ahead of the camera."""
        o, way = self.ray(at)
        return o + way * (far - self.on)


@dataclass(frozen=True)
class Flat:
    """A plane before the first camera, in its axes: a point of it and two of its ways; of a plan, that of its (0, 0)."""

    at: np.ndarray
    u: np.ndarray
    v: np.ndarray

    def meets(self, eye: Eye, at) -> float | None:
        """How far ahead of the camera it is where the layout's point `at` sees it."""
        n, (o, way) = np.cross(self.u, self.v), eye.ray(at)
        along = np.dot(n, way)
        t = np.dot(n, self.at - o) / along if abs(along) > 1e-12 else -1.0
        return float(eye.on + t) if t > 1e-9 and eye.on + t > 1e-9 else None  # before the eye, and before the camera, that counts it

    def turn(self) -> tuple:
        """The turn that takes a card before the camera there, x, y, z and w, in the camera's right, up and back."""
        u, v = (w * [1, 1, -1] for w in (self.u, self.v))
        m = np.stack([u, v, np.cross(u, v)], 1)
        k = np.array([[m[0, 0] - m[1, 1] - m[2, 2], 0, 0, 0], [m[1, 0] + m[0, 1], m[1, 1] - m[0, 0] - m[2, 2], 0, 0],
                      [m[2, 0] + m[0, 2], m[2, 1] + m[1, 2], m[2, 2] - m[0, 0] - m[1, 1], 0],
                      [m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1], m[0, 0] + m[1, 1] + m[2, 2]]])
        q = np.linalg.eigh(k)[1][:, -1]  # that of the largest; eigh reads the lower half
        return tuple(float(c) for c in (q if q[3] >= 0 else -q))


@dataclass
class Laid:
    """What the record says of one."""

    plane: str = "upright"
    on: Mobject | None = None
    lies: bool = False
    anchor: tuple = (0.0, 0.0)
    shift: tuple | None = None  # of the group round it, and its size
    size: float = 1.0
    distance: object = None  # None: its own
    turn: tuple | None = None


class Planes:
    """Those of one compile."""

    def __init__(self, scene):
        self.scene, self._eye, self.flats = scene, None, {}

    @property
    def eye(self) -> Eye:
        if self._eye is None:
            self._eye = Eye.of(self.scene)
        return self._eye

    def refuse(self, said: OnPlane, message: str) -> None:
        from .world import _refuse

        _refuse(message, said.site)

    def flat(self, ground) -> Flat:
        """The plane of what lies on it."""
        ground = _root(ground)
        if id(ground) not in self.flats:
            self.flats[id(ground)] = self._flat(ground, of(ground))
        return self.flats[id(ground)]

    def _flat(self, h, said: OnPlane) -> Flat:
        eye = self.eye
        if said.surface is not None:
            self._painted_from(h, said)
        if said.surface is not None and said.height is None:
            return self._found(h, said)
        if said.ends is None:
            return Flat(said.height * eye.up + said.near * eye.level, eye.right, eye.level)
        side, *ends = said.ends
        if min(far for _, far in ends) <= eye.on:
            self.refuse(said, f"{named(h)} has an edge behind the eye, which camera.frame has {eye.on:g} ahead of the camera on the first frame")
        a, b = (eye.place(*end) for end in ends)
        along = eye.up if side == "left" else eye.right
        across = b - a - np.dot(b - a, along) * along
        across = across / np.linalg.norm(across)
        return Flat(a, *(across, along) if side == "left" else (along, across))

    def _painted_from(self, h, said: OnPlane) -> None:
        """Refuses a painted surface that is seen by another eye than its painter's: there it is laid where it is drawn (`Eye`), and so the camera has
        to stand first where that was."""
        eye, painter = self.eye, said.surface.ground.space().eye
        far = eye.lens / eye.zoom
        level = eye.horizon + eye.level[:2] / eye.level[2] * far if eye.level[2] > 1e-6 else np.array([np.inf, np.inf])
        if max(abs(level[0] - painter.x), abs(level[1] - painter.y), abs(far * painter.k - 1)) < 2e-3:
            return
        one = f"stand_where_painted(horizon=({painter.x:g}, {painter.y:g}), eye={1 / painter.k:g})"
        self.refuse(said, f"{named(h)} is painted by an eye that looks level at ({painter.x:g}, {painter.y:g}) from {1 / painter.k:g} before the picture, and the camera first looks level at "
                          f"({level[0]:.3g}, {level[1]:.3g}) from {far:.3g}. A painting is laid in the world from where the camera first stands: say "
                          f"`scene.camera.{one}`. A second painter's eye in one scene is not built yet")

    def _found(self, h, said: OnPlane) -> Flat:
        """The plane of a wall, a roof or a level of a painted ground, and how a plan lies on it: read as such from the side that the eye sees."""
        eye, on = self.eye, said.surface
        space = _space(on.ground, eye)
        try:
            at, u, v = (np.asarray(w, float) for w in on.ways(space))
        except ValueError as e:
            self.refuse(said, f"{on!r}: {e}")
        if np.cross(u, v) @ (np.array([space.eye.x, space.eye.y, 1 / space.eye.k]) - at) < 0:
            u = -u
        far = eye.lens / eye.zoom
        at = np.array([*(at[:2] + eye.middle - eye.horizon), eye.on + far - at[2]])
        return Flat(at, *(w * (1, 1, -1) for w in (u, v)))

    def laid(self, h, said: OnPlane) -> Laid:
        """Where `h` is, and what takes it there."""
        up = h
        while (on := of(up).on) is not None:
            if of(on) is None or not of(on).flat:
                self.refuse(said, f"{named(h)} is on {named(on)}, which has been taken off its plane since: lay that down again, `ground.lay_flat(below=1.6)`, "
                                  "or name another ground")
            if of(up).how == "plan" and of(on).how == "seen":
                self.refuse(of(up), f"{named(up)} is a plan, and {named(on)} on which it was laid has been painted as it is seen since: lay it on another ground, or "
                                    "say `x.at_distance(on=floor)`")
            up = on
        out = self._stands(h, said) if said.how == "stands" else Laid(
            "in_plan", anchor=said.turns[1], turn=_about(said.turns)) if said.how == "card" else self._lies(h, said)
        if out.plane != "upright":
            refuse_paints(h, {"plan": "lay_flat", "seen": "at_distance"}.get(said.how, "rotate"), said.site)
        if out.shift is not None:
            for tracker, v in zip(said.laid, (*out.shift, out.size), strict=True):
                tracker.node.value = v, 0.0
        return out

    def _lies(self, h, said: OnPlane) -> Laid:
        eye, flat = self.eye, self.flat(h)
        if said.how == "seen":
            if said.on is not None:
                return Laid("as_seen", said.on, True, said.places[0])
            at, far = next(((p, d) for p in said.places if (d := flat.meets(eye, p)) is not None), (None, None))
            if at is None:
                self.refuse(said, f"{named(h)} is painted as a plane {'over' if (said.height or 0) > 0 else 'under'} the eye, and lies wholly on the other "
                                  f"side of the horizon, at {eye.horizon[1]:g}, where no such plane is seen: move it, or shift the lens")
            return Laid("as_seen", anchor=at, distance=far, turn=flat.turn())
        # Where it is as far as the frame a unit of it is one of the frame, and its group is a shift alone.
        far = eye.on + eye.lens / eye.zoom
        if far <= 1e-9:  # zoomed out so far that this is behind the camera
            far = eye.lens
        if (root := of(_root(h))).surface is not None and root.height is None and flat.at[2] > max(eye.on, 0.0) + 1e-6:  # that begins where it is seen
            at, far = np.zeros(2), float(flat.at[2])
        elif abs(flat.v[2]) > 1e-3:
            at = np.array([0.0, (far - flat.at[2]) / flat.v[2]])
        elif (far := flat.meets(eye, eye.horizon)) is not None:  # the camera looks straight down
            by = eye.place(eye.horizon, far) - flat.at
            at = np.array([np.dot(by, flat.u), np.dot(by, flat.v)])
        else:
            self.refuse(said, f"{named(h)} lies where the camera does not look on the first frame")
        size, there = eye.size(far), eye.layout(flat.at + at[0] * flat.u + at[1] * flat.v)
        shift, anchor = tuple((there - size * at).tolist()), tuple(there.tolist())
        if said.on is not None:
            return Laid("in_plan", said.on, True, anchor, shift, size)
        return Laid("in_plan", None, False, anchor, shift, size, far, flat.turn())

    def _stands(self, h, said: OnPlane) -> Laid:
        eye, flat = self.eye, self.flat(said.on)
        foot = np.array(said.foot)
        if said.at is None:
            far = flat.meets(eye, foot)
            if far is None:
                self.refuse(said, f"stand_on(...): {named(h)} has its foot at {foot[1]:g} in the frame, where {named(said.on)} is not seen, since its horizon is at "
                                  f"{eye.horizon[1]:g}. Move it, or say `foot=` or `at=`")
            return Laid("upright", said.on, False, tuple(foot.tolist()), distance=far)
        from palladion.core.lighting import _Unknown
        from palladion.three_d.camera import _at_start

        values = [t.node.base("value")[0] for t in said.at]
        try:
            begins = np.array([_at_start(v) for v in values])
        except _Unknown:
            self.refuse(said, f"stand_on(..., at=...): {named(h)} begins at a place that is known only as the film plays: let it begin at one in numbers")
        ways = np.stack([flat.u, flat.v, eye.up])
        first = flat.at + begins @ ways
        if first[2] - max(eye.on, 0.0) <= 1e-9:
            self.refuse(said, f"stand_on(..., at=({begins[0]:g}, {begins[1]:g})): that is not ahead of the eye on the first frame, where {named(h)} is laid "
                              "out: let it begin farther on")
        now = list(begins)
        for at, above, site in said.went:
            now = [*(at or now[:2]), now[2] if above is None else above]
            if not any(map(is_expr, now)) and (flat.at + np.array(now) @ ways)[2] <= 1e-9:
                from .world import _refuse

                _refuse(f"stand_on(..., at=({now[0]:g}, {now[1]:g})) goes behind where the camera first stands, and no place there is drawn yet: let {named(h)} "
                        "end before it, or start the camera farther back", site)
        size, there = eye.size(first[2]), eye.layout(first)
        off = [0.0, 0.0, 0.0]  # how far from there it is at each moment: across, up and ahead
        for tracker, value, begin, way in zip(said.at, values, begins, ways, strict=True):
            stays = all(isinstance(c.end, tuple) and not is_expr(end := fold(c.end[0])) and abs(end - begin) < 1e-9 for c in tracker.node.clips())
            if not stays or is_expr(value):
                by = add(tracker.value, -float(begin))
                off = [add(o, mul(float(w), by)) if abs(w) > 1e-12 else o for o, w in zip(off, way, strict=True)]
        shift = tuple(add(float(a), mul(size, o)) for a, o in zip(there - size * foot, off, strict=False))
        distance = add(float(first[2]), off[2])
        if said.turns is None:
            return Laid("upright", None if said.hangs else said.on, False, tuple(there.tolist()), shift, size, distance)
        if any(map(is_expr, off[:2])):
            self.refuse(said, f"{named(h)} is turned in the world and walks to a side: one that is turned goes only straight on, away from the camera or "
                              "towards it, yet. Draw it as it looks from there, `x.flip()` for the other side, in place of the turn")
        hinge = there + size * (np.array(said.turns[1]) - foot)
        return Laid("in_plan", None, False, tuple(hinge.tolist()), shift, size, distance, _about(said.turns))


def _about(turns: tuple) -> tuple:
    axis, _, tracker = turns
    base = fold(tracker.node.base("value")[0])
    a = tracker.value if tracker.node.clips() or is_expr(base) else float(base)
    s, c = (f(0.5 * a) for f in ((X.sin, X.cos) if is_expr(a) else (math.sin, math.cos)))
    return (*(mul(v, s) for v in axis), c)


def in_one_plan(x, y) -> bool | None:
    """Whether what `x` and `y` read of each other in the layout is as it is on the ground; None where neither is on a plane."""
    a, b = of(x), of(y)
    if a is None and b is None:
        return None
    return a is not None and b is not None and a.how == b.how == "plan" and _root(x) is _root(y)


def grounds(handles, scene) -> list:
    """Each ground without a drawing that something stands or lies on. Of one that several scenes of a film use, each has its own."""
    out = {}
    for h in handles:
        said = vars(h).get("_on_plane")
        while said is not None and said.on is not None:
            if isinstance(said.on, _Level):
                homes = said.on.homes
                if (mine := homes.get(id(scene))) is None:
                    mine = homes[id(scene)] = said.on if not homes else _Level(said.on.ground)
                    mine.homes, mine.home = homes, scene  # which that keeps, and so its id
                said.on = mine
                out[id(said.on)] = said.on
            said = of(said.on)
    return list(out.values())


__all__ = ["OnPlane", "Planes", "grounds"]
