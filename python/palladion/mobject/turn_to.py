"""`thing.turn_to(turn)`: turned as the turn says, counted from how the thing was made, whatever has turned it since.

How far that is so far, `_turn`, is noted of each edit that turns a thing, before the film (`note`), since the points of a
drawing keep no turn. A play turns its node: how it lies in the scene, and what is left of the note beside how the node was
authored, say where it is then (`_Lead`). The middle it turns about is that of the thing as it was made, so that it stands where
it stood however often it is turned. Of a group, a part that nothing has turned by itself says how the whole stands."""

from __future__ import annotations

import math
import sys
from dataclasses import replace
from types import SimpleNamespace
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.theme import constants as C

from . import at_line, plain_reads
from . import stepping as _stepping
from .frame import (Turned, _quaternion_of, _turn_in_space, _unit, add, affine_vector, along_axes, in_plane, inverse, is_live, less, linear_of,
                    matmul3, matrix, matrix_quaternion, mul, multiplied, quaternion_matrix, solid, turned)
from .membership import owner_of, scene_affine, scene_linear
from .stepping import CALL, TRACING
from .values import as_point, fold, is_expr

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())

_TOL = 1e-12
_ALWAYS = "write `x.always.turn_to(value)` at a line, which turns it as the value says at each instant"
_WIDE = {"rotation": 4, "angle": 1, "skew": 3, "scale": 3}  # how many numbers each part of a node's own map has
_HALF = 1e-9  # of a whole turn: within it a half turn goes counterclockwise


class Way(NamedTuple):
    """A turn: by `angle` about OUT, and then as the quaternion `q` says, None where that turns nothing."""

    q: tuple | None = None
    angle: object = 0.0


def _whole(way) -> tuple:
    """`way` as a quaternion."""
    half = mul(0.5, way.angle)
    s, c = (X.sin(half), X.cos(half)) if is_expr(half) else (math.sin(half), math.cos(half))
    return (0.0, 0.0, s, c) if way.q is None else tuple(multiplied(way.q, (0.0, 0.0, s, c)))


def _way(q) -> Way:
    """The quaternion `q` as a `Way`: an angle, where it is about OUT."""
    q = [fold(c) for c in q]
    if all(not is_expr(c) and abs(c) <= _TOL for c in q[:2]):
        return Way(None, 2 * X.arctan2(q[2], q[3]) if is_live(*q) else 2 * math.atan2(q[2], q[3]))
    return Way(tuple(q))


def _back(q) -> tuple:
    return (*(mul(-1.0, c) for c in q[:3]), q[3])


def _live(way) -> bool:
    return is_live(way.angle, *(way.q or ()))


# -- what is noted before the film ----------------------------------------------------------------
def so_far(h) -> Way:
    """How `h` is turned as it stands authored, counted from how it was made. What an owner draws, and nothing has turned by itself,
    is turned as that is."""
    while (way := h.__dict__.get("_turn")) is None:
        if (why := h.__dict__.get("_turn_unknown")) is not None:
            raise NotImplementedError(*why)
        if (h := owner_of(h)) is None:
            return Way()
    return way


def _known(h) -> Way | None:
    """`so_far(h)`, None where that isn't known: turned by so much more, it stays unknown."""
    try:
        return so_far(h)
    except NotImplementedError:
        return None


def note(h, L) -> None:
    """An edit has mapped `h` and all it holds by `L`. A mirror, as of `flip`, is no turn of a drawing: that is turned the other way
    from then on, and stays mirrored."""
    if (plane := _turns(L)) is None:
        along = along_axes(L) if not isinstance(L, Turned) else None
        if along is not None and (is_live(*along) or min(along) >= 0):
            return
        plane = in_plane(L)
    family, stack = {}, [h]
    while stack:
        m = stack.pop()
        if id(m) not in family:
            family[id(m)] = m
            if not m.__dict__.get("_lazy"):  # parts that nobody has asked for are drawn, and turned, by the whole
                stack.extend(m._submobjects)
    made, frame = set(), sys._getframe(1)
    while frame is not None:  # what a constructor does to its own object is how that is made
        code = frame.f_code
        if code.co_name == "__init__" and code.co_argcount:
            made.add(id(frame.f_locals.get(code.co_varnames[0])))
        frame = frame.f_back
    had = [(m, _known(m)) for i, m in family.items() if i not in made and (
        "_turn" in m.__dict__ or (o := owner_of(m)) is None or id(o) not in family)]
    for m, way in had:
        if way is not None and (now := _after(m, way, L, plane)) is not way:
            m._turn = now


def _turns(L) -> tuple | None:
    """`in_plane(L)` of what `rotate(angle)` gives, which most edits that turn a thing are; None for another."""
    if type(L) is not np.ndarray or L.dtype != np.float64:
        return None
    (a, b, u), (c, d, v), (x, y, z) = L.tolist()
    return (math.atan2(c, a), 1.0, None, 1.0) if not (u or v or x or y) and z == 1.0 and a == d and b == -c and (
        abs(math.hypot(a, c) - 1.0) <= _TOL) else None


def _after(h, way, L, plane) -> Way:
    if way.q is None and plane is not None and (plane[2] is None and plane[3] > 0 or _flat(h)):
        return Way(None, add(plane[0], way.angle if plane[2] is None else mul(-1.0, way.angle)))
    if (spun := _turn_in_space(L)) is None:
        return way  # a stretch, or a lean
    return Way(tuple(multiplied(spun[0], way.q or (0.0, 0.0, 0.0, 1.0))), way.angle)


def _flat(h) -> bool:
    return not any(solid(c.node) for c in h._carriers() if c.node is not None)


def detached(real, new) -> None:
    """`new`, a copy of `real`, leaves what holds that, and is turned as it was in there."""
    while real is not None and not real.__dict__.keys() & {"_turn", "_turn_unknown"}:
        real = owner_of(real)
    if real is not None:
        new.__dict__.update({k: v for k, v in real.__dict__.items() if k in ("_turn", "_turn_unknown")})


def copied(state, family, memo) -> None:
    """Of the copies that `memo` has of `family`, which stand as the plays before this line have left it: how each is turned so far."""
    for real in family if state.turned else ():
        new = memo.get(id(real))
        if new is None or new is real or id(real) in state.redrawn:
            continue
        above, turned = real, False
        while above is not None and not turned:
            turned, above = id(above) in state.turned, owner_of(above)
        if turned or real.node is None and any(id(c) in state.turned for c in real._carriers()):
            try:
                new._turn = now(real, state)
            except NotImplementedError as e:  # said where it is asked for
                new._turn, new._turn_unknown = None, e.args


# -- where a thing stands ----------------------------------------------------------------------------
class _Lead(NamedTuple):
    """The part of a thing by which its turn is known, a handle with a node: that is turned as the node lies in the scene, once `rest` is
    turned before."""

    part: object
    rest: Way


def _lies(h) -> Way:
    """How the node of `h`, a handle or what stands for it at the script's line, is turned in the scene."""
    if owner_of(h) is None:
        return _own_turn(h.node)
    M, A = linear_of(h.node), scene_linear(h)
    return _read(M if A is None else matmul3(A, M))


def _own_turn(node) -> Way:
    q, angle = [fold(c) for c in node.current("rotation")], node.current("angle")
    angle = fold(angle[0] if isinstance(angle, tuple) else angle)
    return Way(None if all(not is_expr(c) and abs(c) <= _TOL for c in q[:3]) else tuple(q), angle)


def _read(M) -> Way:
    """The turn in a linear map, read off its first two columns."""
    M = np.asarray(M)
    if all(not is_expr(v := fold(M[i, j])) and abs(v) <= _TOL for i, j in ((2, 0), (2, 1))):
        a, b = fold(M[1, 0]), fold(M[0, 0])
        return Way(None, X.arctan2(a, b) if is_live(a, b) else math.atan2(a, b))
    first, _ = _unit(list(M[:, 0]))
    along = sum((mul(a, b) for a, b in zip(first, M[:, 1], strict=True)), 0.0)
    second, _ = _unit([less(b, mul(along, a)) for a, b in zip(first, M[:, 1], strict=True)])
    third = [less(mul(first[i - 2], second[i - 1]), mul(first[i - 1], second[i - 2])) for i in range(3)]
    R = np.array([first, second, third], dtype=object).T
    return Way(tuple(_quaternion_of(R)) if is_live(*R.reshape(-1)) else tuple(matrix_quaternion(R.astype(float))))


def _between(whole, part) -> Way:
    """What `part` has to be turned by before it is turned as `whole` is: `part^-1 whole`."""
    if whole.q is None and part.q is None:
        return Way(None, less(whole.angle, part.angle))
    return _way(multiplied(_back(_whole(part)), _whole(whole)))


def _then(first, way) -> Way:
    """Turned as `first` says, and then as `way`."""
    if first.q is None and way.q is None:
        return Way(None, add(way.angle, first.angle))
    return _way(multiplied(_whole(way), _whole(first)))


def _lead(h, state=None) -> _Lead | None:
    parts = [m for m in h._carriers() if m.node is not None]
    if state is not None and any(id(x) in state.redrawn for x in (h, *parts)):
        raise NotImplementedError(f"turn_to(...) of {h!r}: an earlier play drew it as another shape, and what its turn is counted "
                                  "from is not known then. Turn it by an angle, `rotate(angle)`, or write "
                                  "ReplacementTransform(x, y) for that play and turn y")
    if not parts:
        return None
    if state is not None:
        whole = [m for m in parts if m is h or all(_moves(item, h, made=state.made_for) for item in state.turned.get(id(m), ()))]
        # What came later was not turned with the whole, and what has gone is not what turns.
        times, members = {id(m): sum(len(state.turned.get(id(x), ())) for x in _up(m)) for m in whole}, state.facts.members
        gone = [m for m in whole if m is not h and members.name(m, state.facts) is not m]
        if whole and not (left := [m for m in whole if times[id(m)] == max(times.values()) and all(m is not x for x in gone)]):
            raise NotImplementedError(f"turn_to(...) of {h!r}: what it has now came into it after it had been turned, and how far the whole "
                                      "is turned is not known by that: turn it by an angle, `rotate(angle)`")
        whole = whole and left
        if not whole:
            raise NotImplementedError(f"turn_to(...) of {h!r}: each part of it has been turned by itself since it was made, and how far the "
                                      "whole is turned is not known then: turn it by an angle, `rotate(angle)`")
        parts = whole
    part = h if any(m is h for m in parts) else parts[0]
    if part is h and _changed(h, state):  # a play moves each part of it: one that it was made with, and that nothing else has turned
        its = state.facts.members.acts(h, state.facts)
        part = next((m for m in its if owner_of(m) is h and all(
            _moves(item, h, made=state.made_for) for item in state.turned.get(id(m), ()))), None)
        if part is None:
            raise NotImplementedError(f"turn_to(...) of {h!r}: each part it has now came into it later, or has been turned by itself, and how "
                                      "far the whole is turned is not known by that: turn it by an angle, `rotate(angle)`")
    return _Lead(part, _between(so_far(h), _lies(part)))


def _changed(h, state) -> bool:
    """Whether `h`, drawn as one, has other parts at this line than it was made with."""
    return state is not None and h._owns_members() and state.facts.members.touches(h)


def _up(h) -> list:
    """`h` and what holds it."""
    out = []
    while h is not None:
        out.append(h)
        h = owner_of(h)
    return out


def _moves(item, *wholes, made=lambda x: x) -> bool:
    """Whether what `item` turns, it turns with all of a thing, which `wholes` are, or what stood for it before a line gave it other
    members (`timeline.regroup`). `made`: the author's object, of one that stands for it."""
    its = {id(x) for h in wholes for x in (h, *vars(h).get("_stood", ()))}
    return any(any(id(m) in its or id(made(m)) in its for m in x.get_family()) for x in getattr(item, "mobjects", ()) or ())


def _mirrored(h):
    """Whether `h`, or what holds it, is drawn as in a mirror, whichever way it is turned; None where that follows a value."""
    out = False
    while h is not None:
        if h.node is not None:
            way, M = _own_turn(h.node), np.asarray(linear_of(h.node))
            if _live(way) or is_live(*M.reshape(-1)):
                return None
            size = quaternion_matrix([float(c) for c in _whole(way)]).T @ M.astype(float)
            out ^= bool(np.linalg.det(size[:2, :2]) < 0)
        h = owner_of(h)
    return out


def _stands(part, state):
    """What stands for `part` at this line of the script: itself, where no play has changed it or what holds it."""
    if state is None or (at := state.state(part)) is not part:
        return part if state is None else at
    o = owner_of(part)  # one asked for after a play, as a letter: it stands in what holds it as that does by now
    return part if o is None or state.state(o) is o else state._temporary(part)


def now(h, state=None) -> Way:
    """How `h` is turned at this line of the script."""
    if state is None or (lead := _lead(h, state)) is None or (stands := _stands(lead.part, state)) is lead.part:
        return so_far(h)
    if None not in (sides := (_mirrored(stands), _mirrored(lead.part))) and sides[0] != sides[1]:
        raise NotImplementedError(f"turn_to(...) of {h!r}: a play has mirrored it since it was made, and which way round it was made is not "
                                  "known then: turn it by an angle, `rotate(angle)`")
    return _then(lead.rest, _lies(stands))


# -- turning it --------------------------------------------------------------------------------------
def _asked(turn) -> Way:
    """What an author gives as a turn."""
    from palladion.turns import as_turn

    def refuse(why):
        raise ValueError(why)

    turn = fold(turn)
    if is_expr(turn):
        return Way(None, turn)
    if isinstance(turn, (int, float, np.integer, np.floating)) and not isinstance(turn, bool):
        return Way(None, float(turn))
    q = as_turn(turn, "turn_to(...)", refuse)
    if q is None or isinstance(q, np.ndarray) and q.ndim != 1:
        raise TypeError("turn_to(turn): an angle about z, what `P.turn` gives, or a 3 by 3 rotation matrix, not " + (
            type(turn).__name__ if q is None else f"{len(q)} turns"))
    if not is_live(*q):
        if (long := float(np.linalg.norm(np.asarray(q, float)))) < 1e-9:
            raise ValueError("turn_to(...): four numbers that say no turn: all of them are 0")
        q = [float(c) / long for c in q]
    return _way(q)


def _ready(h) -> None:
    if (why := getattr(h, "_no_turn", None)) is not None:
        raise NotImplementedError(why)


def _middle(h, way, edge, state):
    """Where the middle of `h` is at this line, or its `edge`, both as it was made: `way` is how it is turned."""
    if _live(way) or way.q is None and abs(math.remainder(way.angle, math.tau)) <= _TOL:
        return h.get_critical_point(edge)
    back = _matrix(_back(_whole(way)))
    if _changed(h, state):
        from .collection import VGroup

        x = VGroup(*(state.copy_for(m, "turn_to", placing=True) for m in state.facts.members.acts(h, state.facts)))
    else:
        x = h.copy() if state is None else state.copy_for(h, "turn_to", placing=True)
    with plain_reads.Off():
        x.apply_points_function_about_point(lambda points: points @ back.T, C.ORIGIN, linear=back)
        return as_point(affine_vector(back.T, x.get_critical_point(edge), (0.0, 0.0, 0.0)))


def _matrix(q) -> np.ndarray:
    if not is_live(*q):
        return quaternion_matrix([float(c) for c in q])
    out = matrix(q).view(Turned)
    out.quaternion = tuple(q)
    return out


def turn(h, to, about_point=None, about_edge=None):
    """`h.turn_to(...)` at a line of the script."""
    if _IN_CALL and (call := CALL.get()) is not None:
        call.refuse_edit(h, "the turn", f"Write {_ALWAYS[6:]}.")
    _ready(h)
    to, state = _asked(to), at_line.script()
    way = now(h, state)
    if about_point is None:
        about_point = _middle(h, way, C.ORIGIN if about_edge is None else about_edge, state)
    if to.q is None and way.q is None:
        by = less(to.angle, way.angle)
        return h if not is_expr(by) and abs(by) <= _TOL else h.rotate(by, about_point=about_point)
    by = multiplied(_whole(to), _back(_whole(way)))
    if is_live(*by):
        return h.apply_points_function_about_point(None, about_point, linear=_matrix(by))
    long = math.hypot(*by[:3])
    return h if long <= _TOL else h.rotate(2 * math.atan2(long, by[3]), np.array(by[:3]) / long, about_point=about_point)


# -- as an animation ----------------------------------------------------------------------------------
class _Told(NamedTuple):
    """What a chain's `turn_to` goes by, found at its line and kept for whenever its calls are recorded again."""

    wholes: tuple  # the thing; and what the film draws by then in its place
    lead: _Lead
    flat: bool  # whether it turns in the picture's plane
    alone: bool  # whether nothing stands above what draws the lead, in the film too
    own: list | None  # the middle, in the coordinates of the lead's node; None where the box in the scene says it as it starts
    edge: object  # which edge of that box it is, where it is turned by quarters and so has the middle of what was made
    follows: bool  # whether the middle, or what the lead stands by, goes by a value


def _told(h, to, edge) -> _Told | None:
    from . import spin

    named, state = h, at_line.script()
    if state is not None:
        h = state.facts.members.name(named, state.facts)  # what has taken its place, which was made otherwise
    if (lead := _lead(h, state)) is None:
        return None
    part = lead.part
    stands = _stands(part, state)
    if _live(lead.rest) or _live(_lies(stands)) or _live(way := now(h, state)):
        raise NotImplementedError(f"`.animate.turn_to` of {h!r}, whose turn follows a value: play what that follows "
                                  "(`tracker.animate.set_value(...)`)")
    drawn = [m for m in h._carriers() if m.node is not None]
    flat = to.q is None and way.q is None and lead.rest.q is None and not any(
        solid(m.node) or spin._deep(m) or spin.tilted(m.node) for m in drawn)
    middle = None if edge is None else _middle(h, way, edge, state)
    quarter = way.q is None and abs(math.remainder(way.angle, math.tau / 4)) <= _TOL
    shown = _matrix(_whole(way)) @ np.asarray(edge, float) if edge is not None and quarter else None
    if edge is not None and _changed(h, state):
        if (M := state.along.where(part)) is None:
            raise NotImplementedError(f"turn_to(...) of {h!r}: where it stands is not known at this line: turn it by an angle, "
                                      "`rotate(angle)`")
        if is_live(*middle):
            within = _in_part(stands, middle)
            middle = [fold(v) for v in state.resolve_controls(tuple(middle))]  # by the values at this line, as `M` is
            if within is None or is_live(*within, *middle):  # and by the start of the turn it may be elsewhere in the part
                raise NotImplementedError(f"`.animate.turn_to(...)` of {h!r}, whose parts have changed: where its middle is goes by a "
                                          "value. Give the point to turn it about, `about_point=`")
        own = np.linalg.solve(M[:, :3], np.asarray(middle, float) - M[:, 3]).tolist()
        return _Told((named, h), lead, flat, False, own, shown, False)
    own = None if edge is None else _in_part(stands, middle)
    follows = edge is not None and is_live(*middle, *place_of(stands), *np.asarray(linear_of(stands.node)).reshape(-1), *(
        v for x in scene_affine(stands) or () for v in np.asarray(x, dtype=object).reshape(-1)))
    was = linear_of(part.node), place_of(part)
    if not flat:
        for m in drawn:
            spin.lie_flat(m)  # a path that numbers had tilted: its node is turned then
        lead = _lead(h, state)
    if own is not None:  # in the coordinates that the part has by now
        own = _in_part(part, [add(a, b) for a, b in zip(affine_vector(was[0], own, (0.0, 0.0, 0.0)), was[1])], inside=True)
    alone = owner_of(part) is None and not (state is not None and (state.along.ever or state.along.came))
    return _Told((named, h), lead, flat, alone, own, shown, follows)


def beside(item, core) -> None:
    """Before `item` is played: a group's `turn_to` in it, before which something else in it moves a part of the group by itself,
    turns about the middle that the group has by then, or is refused where the box it has then does not say that."""
    from palladion.timeline.animation import Parallel, Sequential, held
    from palladion.timeline.order import Order, _chain
    from palladion.timeline.script_state import _NOOP, ScriptState, _paints_only, _touched

    leaves, stack = [], [(item, None)]  # each with the group on whose clock it is, or itself
    while stack:
        x, on = stack.pop()
        if not (inner := held(x)):
            leaves.append((x, on or x))
        on = on if on is not None or isinstance(x, (Sequential, Parallel)) or _chain(x) is not None else x
        stack.extend((y, on) for y in inner)
    order = None
    for chain, on in leaves:
        out = [*chain.__dict__.get("_turned_to", ())]
        for k, told in enumerate(out):
            if told.own is None or any(told.lead.part is h for h in told.wholes):
                continue
            parts, before = {id(m) for h in told.wholes for m in h._carriers()}, []
            for x, begins in leaves:
                if x is chain or parts.isdisjoint(id(m) for h in _touched(x) for m in h.get_family()):
                    continue
                order = order or Order(item, core)
                if not order.no_sooner(on, begins) and not _paints_only(x) and ScriptState._decide(x, None).kind != _NOOP:
                    before.append(x)
            if (alone := next((x for x in before if not _moves(x, *told.wholes)), None)) is None:
                continue
            if not told.follows and (told.edge is None or any(_moves(x, *told.wholes) and _turning(x) for x in before)):
                raise NotImplementedError(
                    f"`.animate.turn_to(...)` of {told.wholes[-1]!r}, a part of which {type(alone).__name__} at {alone.site[0]}:{alone.site[1]} "
                    "moves by itself before it in the same play: where the middle of the whole is by then is not known where that is "
                    "turned otherwise than by quarters. Play one after the other, or give `about_point=`")
            out[k] = told._replace(own=None)
        if any(a is not b for a, b in zip(out, chain.__dict__.get("_turned_to", ()))):
            chain._turned_to = out
            chain._replay_views({})


def _turning(x) -> bool:
    """Whether `x` may leave what it moves turned otherwise than it was."""
    views = getattr(x, "_views", None)
    return views is None or any(getattr(v, "_turned", False) for v in views.views.values())


def record(view, to, about_point=None, about_edge=None) -> None:
    """`h.animate.turn_to(...)`: what is left to that turn as the animation starts, the nearest way round, half a turn
    counterclockwise."""
    from . import spin

    h, views = view._real, view._vs
    _ready(h)
    to = _asked(to)
    if TRACING.traces:
        raise TypeError(f"`turn_to` in an updater's function: {_ALWAYS}")
    if _live(to):
        raise TypeError("`.animate.turn_to` by a value that follows something: an animation ends at a turn that stands. Write "
                        "`x.always.turn_to(value)` at a line, and play what the value follows (`tracker.animate.set_value(...)`)")
    given = views.builder.__dict__.setdefault("_turned_to", [])
    edge = None if about_point is not None else C.ORIGIN if about_edge is None else about_edge
    again, told = views.builder.__dict__.get("_turned_again", ()), None
    if len(again) > len(given):  # on what the film draws by then in the place of the author's objects
        told = again[len(given)]._replace(wholes=(*again[len(given)].wholes, h))
        if not any(m is told.lead.part for m in h.get_family()):
            told = None
    if told is None and (told := _told(h, to, edge)) is None:
        return
    given.append(told)
    part, rest = told.lead
    before = [op for v in views.views.values() if v._real is part for op in v._ops]
    if told.own is not None and not before and any(v._ops for v in views.views.values()):  # it moves what holds the part
        raise NotImplementedError(f"`.animate` moves {h!r} before `turn_to(...)` in one chain, and what is in it has changed since it was "
                                  "made: play one after the other")
    if any(op[0] == "affine" and op[3] is not None for op in before):
        raise NotImplementedError(f"`.animate` turns {h!r} before `turn_to(...)` in one chain, which says how it is turned in the "
                                  "end: leave the other turn out, or write it as an animation of its own")
    if edge is not None:
        about_point = view.get_critical_point(edge if told.edge is None else told.edge) if told.own is None else _goes(part, told.own, before, views.captured)
    if told.flat:
        off = less(to.angle, add(_angle(part, views.captured, told.alone), rest.angle))
        by = add(off, mul(math.tau, X.floor(add(.5 + _HALF, mul(-1.0 / math.tau, off)))))
        _edit(view, turned((0.0, 0.0, 1.0), by), about_point, by)
        return
    by = multiplied(multiplied(_whole(to), _back(_whole(rest))), _back(_whole(_starts(part, views.captured, told.alone))))
    side = X.where(X.lift(by[3]) < -_HALF, -1.0, 1.0)
    long = X.sqrt(add(add(mul(by[0], by[0]), mul(by[1], by[1])), mul(by[2], by[2])))
    axis = tuple(fold(mul(side, x) / X.maximum(long, 1e-30)) for x in by[:3])
    _edit(view, _matrix(by), about_point, spin.Turn(axis, 2 * X.arctan2(long, mul(side, by[3]))))


def _edit(view, L, about, turn) -> None:
    view._vs.turning.append(turn)
    try:
        view.apply_points_function_about_point(None, about, linear=L)
    finally:
        view._vs.turning.pop()


def _angle(part, captured, alone):
    """How far `part` is turned in the picture as the animation starts."""
    node = part.node
    if alone:
        return node.read("angle", 0, captured=captured)
    return X.arctan2(node.read_world(1, captured=captured), node.read_world(0, captured=captured))


def _starts(part, captured, alone) -> Way:
    node = part.node
    if alone:
        return Way(tuple(node.read("rotation", i, captured=captured) for i in range(4)), node.read("angle", 0, captured=captured))
    return _read(np.array([[node.read_world(4 * j + i, captured=captured) for j in range(3)] for i in range(3)], dtype=object))


def place_of(h) -> tuple:
    """Where the origin of the node of `h` is, in the coordinates that it lies in: of a letter, from where its text sets it."""
    at = h.node.base("translation")
    return tuple(add(a, b) for a, b in zip(at, h._set_at(), strict=True)) if hasattr(type(h), "_set_at") else at


def _in_part(h, at, *, inside=False) -> list | None:
    """The point `at` of the scene in the coordinates of the node of `h`, or, `inside`, one in the coordinates that node lies in.
    What moves both leaves it out there, as it is written (`_Sum`). What is left may follow values, which the start of the
    animation has; None where it follows anything else."""
    from palladion.core import Tracker
    from palladion.timeline.mapped import _Sum

    sums = _Sum()
    for A, b in ([] if inside or (held := scene_affine(h)) is None else [held]) + [(linear_of(h.node), place_of(h))]:
        if not is_live(*np.asarray(A).reshape(-1)) and abs(np.linalg.det(np.asarray(A, float))) < 1e-9:
            return None
        at = affine_vector(inverse(A), [less(p, q) for p, q in zip(at, b, strict=True)], (0.0, 0.0, 0.0))
    at = [sums.left(fold(v)) for v in at]
    if any(e.op != X.Op.Const and not (e.op == X.Op.Read and e.owner.channel == "property" and isinstance(e.owner.node, Tracker))
           for v in at if is_expr(v) for e in X.leaves(v)):
        return None
    return [v if is_expr(v) else 0.0 if abs(v) < _TOL else float(v) for v in at]


def _goes(h, own, before, captured) -> list:
    """Where the point `own` of the node of `h` is as the animation starts, once the chain's edits `before` have taken it along."""
    node = h.node
    own = [v if not is_expr(v) else X.replace_leaves((v,), lambda e: X.read(replace(e.owner, captured=captured)) if e.op == X.Op.Read else None)[0]
           for v in own]
    if hasattr(type(h), "_set_at"):  # the font's own scale is in the world matrix of a letter: so by its text's

        def starts(name):
            v = tuple(node.read(name, i, captured=captured) for i in range(_WIDE[name]))
            return v if len(v) > 1 else v[0]

        M = linear_of(SimpleNamespace(current=starts))
        at = zip(affine_vector(M, own, (0.0, 0.0, 0.0)), h._set_at(), strict=True)
        own = [add(add(a, b), h.node.read("translation", i, captured=captured)) for i, (a, b) in enumerate(at)]
        node = owner_of(h).node
    p = [add(sum((mul(node.read_world(4 * j + i, captured=captured), v) for j, v in enumerate(own) if is_expr(v) or v), 0.0),
             node.read_world(12 + i, captured=captured)) for i in range(3)]
    for op in before:
        p = [add(a, b) for a, b in zip(p, op[1])] if op[0] == "shift" else affine_vector(op[1], p, op[2])
    return p


def check(chain, compiler) -> None:
    """Of a chain with `turn_to`, once every clip is written: whether anything turned the thing in the same play otherwise than its
    line knew."""
    for wholes, (part, _), flat, *_ in chain._turned_to:
        node = part.node
        others = [w for prop in ("rotation", "angle") for w in compiler.writers(node, prop) if w is not chain and (
            compiler.stands.play(w) == compiler.stands.play(chain)) and not compiler.before(chain, w)]
        if apart := next((w for w in others if not _moves(w, *wholes)), None):
            raise NotImplementedError(f"`.animate.turn_to(...)` of {wholes[-1]!r}, a part of which {type(apart).__name__} at {apart.site[0]}:"
                                      f"{apart.site[1]} turns by itself in the same play: play one after the other")
        if flat and any(w in others for w in compiler.writers(node, "rotation")) and (
                (held := compiler.held(node, "rotation", at=chain)) is None or max(map(abs, held[:2])) > 1e-9):
            raise NotImplementedError(f"`.animate.turn_to(angle)` of {wholes[-1]!r}, which an animation of the same play turns out of the "
                                      "picture's plane: play one after the other")
