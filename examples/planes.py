"""The words for drawings on planes, as docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md has them, until the SDK
has them itself (`c4/planes-words`): `import planes` beside `import palladion as P`, and

    square = paving.lay_flat(below=1.6)                # a plan: its bottom edge at our feet, its up away from us
    cover.lay_on(square)                               # a plan, in the square's own drawing
    boy.stand_on(square, at=(3, 12), foot=heel)        # at a place of the plan, in his own size
    houses.at_distance(left=6, right=60)               # as seen: a wall. Or bottom=, top=; below=, above=; on=square
    door.at_distance(12).rotate(80*P.DEGREES, axis=P.UP)

It fills the package's record (`core.WorldLayer`) once the timeline is compiled and does nothing else. Say the camera's `fov`
and `lens_shift` before the first of these words. When the SDK has them, a scene drops the import and stays as it is."""

import math
from dataclasses import dataclass, replace

import palladion as P
from palladion import expr as X
from palladion.mobject import world
from palladion.mobject.handle import Mobject
from palladion.mobject.values import fold

_scene = [None]
_plain = {n: getattr(Mobject, n) for n in ("at_distance", "rotate")}


@dataclass
class Plane:
    kind: str = "upright"  # or "as_seen", "in_plan"
    turn: tuple = (0.0, 0.0, 0.0, 1.0)
    on: object = None  # its ground
    lies: bool = False
    anchor: tuple | None = None  # in the layout
    # Of a level ground: its height from the eye, and how far ahead of the eye the plan's y = 0 is.
    height: float | None = None
    ahead: float = 0.0
    shift: tuple = (0.0, 0.0)  # from the plan to where the layout has it


def _eye():
    """How far ahead of the eye the frame's units are true, and where in the frame the eye looks level."""
    camera = _scene[0].camera
    lens = [camera._lens[n].base if n in camera._lens else 0.0 for n in ("shift_x", "shift_y")]
    return 4 / math.tan(float(fold(camera._values["fov"].base)) / 2), -float(fold(lens[0])), -float(fold(lens[1]))


def _about(axis, angle):
    s = math.sin(angle / 2)
    return tuple(s * a for a in axis) + (math.cos(angle / 2),)


def _first(value):
    return float(fold(value))


def _shows(h):
    """What says how large it is: a layer's clip, where it has one, for all it holds may reach far past it."""
    return getattr(h, "clip", None) or h


def lay_flat(h, below=None, above=None, near=0.0, motion_blur=None):
    if (below is None) == (above is None):
        raise ValueError("lay_flat(below=1.6) for a floor, or lay_flat(above=3) for a ceiling: how far from the eye it is")
    K, hx, hy = _eye()
    height, bottom = -below if above is None else above, _shows(h).get_bottom()[1]
    # It is anchored where a unit of the plane is a unit of the frame: K ahead of the eye.
    shift = hx, height + hy - (bottom + K - near)
    h.shift((*shift, 0))
    _plain["at_distance"](h, K, motion_blur=motion_blur)
    h._plane = Plane("in_plan", _about((1, 0, 0), -math.pi / 2), anchor=(hx, height + hy), height=height, ahead=near - bottom, shift=shift)
    return h


def lay_on(h, ground, motion_blur=None):
    g = ground._plane
    h.shift((*g.shift, 0))
    _plain["at_distance"](h, _eye()[0], motion_blur=motion_blur)
    h._plane = replace(g, on=ground, lies=True)
    return h


def stand_on(h, ground, at=None, foot=None, above=None, motion_blur=None):
    """`at` may be a function of the seconds, for one who walks, and so may `above`. `foot`: the point of the drawing that is
    on the ground, its bottom where nothing is said. `above=1.4`: it doesn't stand there but is that high over the place, a
    lamp or a bird, in its own size too."""
    g, (K, hx, hy) = ground._plane, _eye()
    foot = (h.get_bottom() if foot is None else foot)[:2]
    if at is None:
        ahead = K * g.height / (foot[1] - hy)
        if ahead <= 0:
            raise ValueError("stand_on: the foot is above the horizon, where there is no ground")
        _plain["at_distance"](h, ahead, motion_blur=motion_blur)
        h._plane = Plane(on=ground)
        return h
    x, y = map(_first, at(0.0) if callable(at) else at)
    up = 0.0 if above is None else _first(above(0.0) if callable(above) else above)
    ahead = g.ahead + y
    k = K / ahead
    here = x * k + hx, (g.height + up) * k + hy
    h.scale(k, about_point=(*foot, 0)).shift((here[0] - foot[0], here[1] - foot[1], 0))
    if callable(at) or callable(above):
        xt, yt = at(X.time()) if callable(at) else at
        ut = above(X.time()) if callable(above) else up
        _plain["at_distance"](h, g.ahead + yt, motion_blur=motion_blur)
        h.shift(((xt - x) * k, (ut - up) * k, 0))
    else:
        _plain["at_distance"](h, ahead, motion_blur=motion_blur)
    h._plane = Plane(on=ground if above is None else None, anchor=here)
    return h


def at_distance(h, distance=None, *args, left=None, right=None, bottom=None, top=None, below=None, above=None, on=None,
                motion_blur=None, **rest):
    if (left, right, bottom, top, below, above, on) == (None,) * 7:
        return _plain["at_distance"](h, distance, *args, motion_blur=motion_blur, **rest)
    K, hx, hy = _eye()
    x, y = h.get_center()[:2]
    if on is not None:
        _plain["at_distance"](h, K, motion_blur=motion_blur)
        h._plane = replace(on._plane, kind="as_seen", on=on, lies=True)
        return h
    if left is not None:
        ends = h.get_left()[0] - hx, h.get_right()[0] - hx
        turn = _about((0, 1, 0), math.atan2(right - left, (ends[1] * right - ends[0] * left) / K))
        ahead = 2 / (1 / left + 1 / right)
    elif bottom is not None:
        ends = h.get_bottom()[1] - hy, h.get_top()[1] - hy
        turn = _about((1, 0, 0), math.atan2(bottom - top, (ends[1] * top - ends[0] * bottom) / K))
        ahead = 2 / (1 / bottom + 1 / top)
    else:
        height = -below if above is None else above
        turn, ahead = _about((1, 0, 0), -math.pi / 2), K * height / (y - hy)
    _plain["at_distance"](h, ahead, motion_blur=motion_blur)
    h._plane = Plane("as_seen", turn, anchor=(x, y))
    if below is not None or above is not None:
        h._plane.height = height
    return h


def rotate(h, angle, axis=P.OUT, **how):
    if h.__dict__.get("_distance") is None or abs(axis[2]) > .5:
        return _plain["rotate"](h, angle, axis=axis, **how)
    was = h.__dict__.get("_plane")  # it turns about the point it stands by, else about its middle
    x, y = was.anchor if was is not None and was.anchor is not None else h.get_center()[:2]
    h._plane = Plane("in_plan", _about(tuple(map(float, axis)), float(angle)), anchor=(float(x), float(y)))
    return h


def _fill(layers):
    node_of = {id(x.handle): x.node for x in layers}
    for x in layers:
        plane = x.handle.__dict__.get("_plane")
        if plane is None or x.node is None:
            continue
        first, *later = x.node.world
        ground = None if plane.on is None else node_of[id(plane.on)]
        x.node.world = (replace(first, plane=plane.kind, on=ground, lies=plane.lies, anchor=plane.anchor or first.anchor), *later)
        if plane.kind != "upright" and not plane.lies:
            x.node.plane_turn = plane.turn


def _install():
    write, see, init, done = world._write, world._see, P.Scene.__init__, []

    def _write(compiler, x, moves):
        write(compiler, x, moves)
        done.append(x)

    def _see(compiler, of, camera):
        _fill(done)
        done.clear()
        see(compiler, of, camera)

    def __init__(self, *args, **kwargs):
        init(self, *args, **kwargs)
        _scene[0] = self

    world._write, world._see, P.Scene.__init__ = _write, _see, __init__
    for word in (lay_flat, lay_on, stand_on, at_distance, rotate):
        setattr(Mobject, word.__name__, word)


_install()
